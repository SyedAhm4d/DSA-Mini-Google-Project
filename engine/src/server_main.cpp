// server_main.cpp — C++20 HTTP API server (Contract 3, Rafay).
// Usage: server <index_dir> [--port 18080] [--compact-docs 500]
//                           [--compact-secs 600]
// Uploads are merged into the permanent index in the background once
// --compact-docs of them are waiting, or after --compact-secs seconds.
//
// Routes:
//   GET  /autocomplete?q=<prefix>
//   GET  /search?q=<query>&page=<n>&src=all|gaming|nust&semantic=1|0
//   GET  /popular
//   GET  /doc?id=<doc_id>
//   POST /ingest   (application/json | text/plain | multipart/form-data)

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <thread>
#include <vector>

#include "compactor.hpp"
#include "delta_index.hpp"
#include "glove.hpp"
#include "httplib.h"
#include "ingest_parser.hpp"
#include "json.hpp"
#include "lexicon.hpp"
#include "query_engine.hpp"
#include "snippets.hpp"
#include "tokenizer.hpp"

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

constexpr int kDefaultPort = 18080;
constexpr std::size_t kResultsPerPage = 10;
constexpr std::size_t kPopularCount = 6;
constexpr std::size_t kCompactDocs = 500;
constexpr int kCompactSecs = 600;
constexpr int kCompactRetrySecs = 60;  // pause after a failed attempt

void add_cors_headers(httplib::Response& res) {
    res.set_header("Access-Control-Allow-Origin", "*");
    res.set_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
    res.set_header("Access-Control-Allow-Headers", "Content-Type");
}

void send_json(httplib::Response& res, int status, const json& body) {
    add_cors_headers(res);
    res.status = status;
    // Replace invalid UTF-8 (possible in uploaded .txt files) instead of
    // throwing, so one bad document cannot break every search that finds it.
    res.set_content(body.dump(-1, ' ', false, json::error_handler_t::replace),
                    "application/json; charset=utf-8");
}

std::string to_lower_ascii(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::size_t parse_page(const std::string& raw) {
    if (raw.empty()) return 1;
    try {
        long long v = std::stoll(raw);
        return v >= 1 ? static_cast<std::size_t>(v) : 1;
    } catch (...) {
        return 1;
    }
}

// Strict doc_id parsing: the whole string must be one unsigned number, so
// "", "-1", "12abc" and values too big for u32 are all rejected.
bool parse_doc_id(const std::string& raw, std::uint32_t& out) {
    const char* end = raw.data() + raw.size();
    const auto [ptr, ec] = std::from_chars(raw.data(), end, out);
    return ec == std::errc{} && ptr == end;
}

struct Article {
    std::string question;
    std::vector<std::string> answers;
};

// Splits a docs_text.bin blob ("title\nquestion\n\nanswer\n\nanswer...").
// Safe because the ETL collapses all whitespace inside each post, so "\n\n"
// only ever appears where it joined two posts together.
Article split_article(const std::string& text) {
    Article article;
    const std::size_t title_end = text.find('\n');
    if (title_end == std::string::npos) return article;

    std::size_t start = title_end + 1;
    std::size_t sep = text.find("\n\n", start);
    article.question = text.substr(start, sep - start);
    while (sep != std::string::npos) {
        start = sep + 2;
        sep = text.find("\n\n", start);
        article.answers.push_back(text.substr(start, sep - start));
    }
    return article;
}

struct RenderedDoc {
    std::uint32_t doc_id;
    std::string title;
    std::string snippet;
    std::int32_t score;
    std::uint32_t views;
    std::uint32_t timestamp;
    std::vector<std::string> tags;
    std::string source;
    double rank;
};

// Everything a compaction changes. Requests hold `mu` shared; the compactor
// takes it unique only to swap in finished files.
struct IndexState {
    std::shared_mutex mu;
    dsa::Engine& engine;
    dsa::DeltaIndex& delta;
    dsa::TagMap tags;  // tags of compacted uploads
};

void compact_once(IndexState& state) {
    const auto t0 = std::chrono::steady_clock::now();
    const std::vector<dsa::DeltaDoc> docs = state.delta.snapshot();
    const fs::path& dir = state.engine.dir();

    // The slow part: no lock held, searches and uploads continue as normal.
    dsa::IndexUpdate update = dsa::prepare_compaction(state.engine, docs);

    const auto t1 = std::chrono::steady_clock::now();
    try {
        dsa::commit_compaction(dir);
        std::unique_lock lock(state.mu);
        dsa::finish_compaction(dir);
        state.engine.apply_update(std::move(update));
        for (const dsa::DeltaDoc& d : docs) state.tags[d.doc_id] = d.tags;
        state.delta.drop_compacted(docs.size());
    } catch (const std::exception& e) {
        // Disk and RAM may now disagree. Stop: recover_index() repairs the
        // files on the next start (systemd restarts the service).
        std::cerr << "compaction: swap failed, stopping: " << e.what() << std::endl;
        std::_Exit(1);
    }
    const auto t2 = std::chrono::steady_clock::now();
    state.delta.trim_log();

    using ms = std::chrono::milliseconds;
    std::cout << "compaction: merged " << docs.size() << " docs | prepare "
              << std::chrono::duration_cast<ms>(t1 - t0).count() << " ms | swap "
              << std::chrono::duration_cast<ms>(t2 - t1).count() << " ms"
              << std::endl;
}

// Background thread: wakes once a second and compacts when it is due.
void compaction_loop(std::stop_token stop, IndexState& state,
                     std::size_t max_docs, std::chrono::seconds max_age) {
    using clock = std::chrono::steady_clock;
    auto oldest = clock::now();     // roughly when the first waiting doc came in
    auto not_before = clock::now();
    while (!stop.stop_requested()) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        const auto now = clock::now();
        const std::size_t waiting = state.delta.doc_count();
        if (waiting == 0) {
            oldest = now;
            continue;
        }
        const bool due = waiting >= max_docs || now - oldest >= max_age;
        if (!due || now < not_before) continue;
        try {
            compact_once(state);
            oldest = clock::now();
        } catch (const std::exception& e) {
            std::cerr << "compaction failed, will retry: " << e.what() << std::endl;
            not_before = clock::now() + std::chrono::seconds(kCompactRetrySecs);
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: server <index_dir> [--port 18080] "
                     "[--compact-docs 500] [--compact-secs 600]\n";
        return 1;
    }

    const fs::path index_dir = argv[1];
    int port = kDefaultPort;
    std::size_t compact_docs = kCompactDocs;
    int compact_secs = kCompactSecs;
    for (int i = 2; i + 1 < argc; ++i) {
        const std::string flag = argv[i];
        if (flag == "--port") port = std::stoi(argv[i + 1]);
        if (flag == "--compact-docs") compact_docs = std::stoul(argv[i + 1]);
        if (flag == "--compact-secs") compact_secs = std::stoi(argv[i + 1]);
    }

    // Repair a compaction that a crash or power cut interrupted.
    dsa::recover_index(index_dir);

    // Load Ahmad's query engine and require Contract 2 §2g stats.bin.
    dsa::Engine engine(index_dir);
    if (!engine.stats()) {
        std::cerr << "error: stats.bin missing or unreadable in "
                  << index_dir.string() << " — reindex needed\n";
        return 1;
    }

    // Optional GloVe expansion (Contract 3 `expanded`): absent or unreadable
    // glove files just turn the feature off — the engine still ranks.
    std::unique_ptr<dsa::Glove> glove;
    if (fs::exists(index_dir / "glove_50d.bin")) {
        try {
            glove = std::make_unique<dsa::Glove>(index_dir);
            engine.set_glove(glove.get());
            std::cout << "glove: " << glove->word_count()
                      << " words loaded (expansion on)\n";
        } catch (const std::exception& e) {
            std::cerr << "glove load failed, expansion off: " << e.what()
                      << "\n";
        }
    }

    dsa::DeltaIndex delta(engine.stats()->doc_count,
                          index_dir / "delta_docs.jsonl");
    delta.seed_trie(engine.lexicon());
    const std::size_t restored = delta.load_persisted();
    IndexState state{{}, engine, delta, dsa::load_ingested_tags(index_dir)};

    std::cout << "DSA Search API starting on http://localhost:" << port
              << " | index=" << index_dir.string()
              << " | docs=" << engine.stats()->doc_count
              << " | delta_restored=" << restored
              << " | trie_words=" << delta.trie_word_count() << std::endl;

    httplib::Server svr;

    // Handle CORS preflight requests from deployed static UIs.
    svr.Options(R"(.*)", [](const httplib::Request&, httplib::Response& res) {
        add_cors_headers(res);
        res.status = 204;
    });

    svr.set_exception_handler(
        [](const httplib::Request&, httplib::Response& res,
           std::exception_ptr ep) {
            std::string msg = "internal server error";
            try {
                if (ep) std::rethrow_exception(ep);
            } catch (const std::exception& e) {
                msg = e.what();
            } catch (...) {
            }
            send_json(res, 500, json{{"error", msg}});
        });

    // GET /autocomplete?q=<prefix>
    svr.Get("/autocomplete", [&](const httplib::Request& req,
                                 httplib::Response& res) {
        const std::string raw =
            req.has_param("q") ? req.get_param_value("q") : std::string{};
        const std::string lower = to_lower_ascii(raw);

        // Trim leading/trailing spaces on single-token lookup, or complete
        // the trailing word while preserving earlier query words.
        std::size_t last_space = lower.find_last_of(" \t\r\n");
        std::vector<std::string> suggestions;
        if (last_space == std::string::npos) {
            if (!lower.empty()) {
                suggestions = delta.suggest(lower, 5);
            }
        } else {
            const std::string head = lower.substr(0, last_space + 1);
            const std::string tail = lower.substr(last_space + 1);
            if (!tail.empty()) {
                for (const std::string& s : delta.suggest(tail, 5)) {
                    suggestions.push_back(head + s);
                }
            }
        }

        send_json(res, 200, json{{"suggestions", suggestions}});
    });

    // GET /search?q=<query>&page=<n>&src=all|gaming|nust&semantic=1|0
    svr.Get("/search", [&](const httplib::Request& req,
                           httplib::Response& res) {
        using clock = std::chrono::steady_clock;
        const auto t0 = clock::now();

        const std::string q =
            req.has_param("q") ? req.get_param_value("q") : std::string{};
        if (q.empty()) {
            send_json(res, 400, json{{"error", "bad query"}});
            return;
        }

        const std::string src = req.has_param("src")
                                    ? to_lower_ascii(req.get_param_value("src"))
                                    : std::string("all");
        if (src != "all" && src != "gaming" && src != "nust") {
            send_json(res, 400, json{{"error", "bad src filter"}});
            return;
        }

        // Semantic search (GloVe expansion) is on unless the user turns it off.
        const std::string semantic =
            req.has_param("semantic") ? req.get_param_value("semantic") : "1";
        if (semantic != "0" && semantic != "1") {
            send_json(res, 400, json{{"error", "bad semantic flag"}});
            return;
        }

        const std::size_t page =
            req.has_param("page") ? parse_page(req.get_param_value("page")) : 1;

        const std::vector<std::string> terms = dsa::tokenize(q);
        if (terms.empty()) {
            const auto ms =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    clock::now() - t0)
                    .count();
            send_json(res, 200,
                      json{{"took_ms", ms},
                           {"total", 0},
                           {"page", page},
                           {"pages", 0},
                           {"expanded", json::array()},
                           {"results", json::array()}});
            return;
        }

        // Held until the response is built: a compaction must not move
        // documents between the two indexes halfway through a search.
        std::shared_lock index_lock(state.mu);
        const std::uint32_t base_docs = engine.stats()->doc_count;

        // Combine on-disk barrel results + in-memory delta results.
        dsa::QueryReport report = engine.query(terms, {}, semantic == "1");
        std::vector<dsa::DocResult> candidates = std::move(report.docs);
        std::vector<dsa::DocResult> delta_hits = delta.query_and(terms);
        candidates.insert(candidates.end(), delta_hits.begin(), delta_hits.end());

        // Filter by source (all / gaming / nust) before pagination.
        std::vector<dsa::DocResult> filtered;
        if (src == "all") {
            filtered = std::move(candidates);
        } else {
            const std::uint8_t want_flag = (src == "nust") ? 1 : 0;
            filtered.reserve(candidates.size());
            for (const auto& c : candidates) {
                if (c.doc_id < base_docs) {
                    const dsa::DocMeta m = engine.doc_meta(c.doc_id);
                    if (m.src_flag == want_flag) filtered.push_back(c);
                } else if (auto d = delta.get_doc(c.doc_id)) {
                    if (d->src_flag == want_flag) filtered.push_back(c);
                }
            }
        }

        // Sort: hard matches first, then BM25 rank desc (delta docs carry
        // score=0 and order among themselves by tf_sum), then doc_id.
        std::sort(filtered.begin(), filtered.end(),
                  [](const dsa::DocResult& a, const dsa::DocResult& b) {
                      if (a.hard != b.hard) return a.hard > b.hard;
                      if (a.score != b.score) return a.score > b.score;
                      if (a.tf_sum != b.tf_sum) return a.tf_sum > b.tf_sum;
                      return a.doc_id < b.doc_id;
                  });

        const std::size_t total = filtered.size();
        const std::size_t pages =
            total == 0 ? 0 : (total + kResultsPerPage - 1) / kResultsPerPage;
        // Guard against size_t multiplication overflow on huge page values.
        const std::size_t start =
            (pages == 0 || page > pages) ? total : (page - 1) * kResultsPerPage;
        const std::size_t end = std::min(start + kResultsPerPage, total);

        json results_json = json::array();
        for (std::size_t i = start; i < end; ++i) {
            const dsa::DocResult& hit = filtered[i];
            if (hit.doc_id < base_docs) {
                const dsa::DocMeta m = engine.doc_meta(hit.doc_id);
                const std::string text = engine.doc_text(m);
                json tags = json::array();
                if (m.flags & dsa::kDocIngested) {
                    if (auto it = state.tags.find(hit.doc_id); it != state.tags.end())
                        tags = it->second;
                }
                results_json.push_back(json{
                    {"doc_id", hit.doc_id},
                    {"title", dsa::doc_title(text)},
                    {"snippet", dsa::make_snippet(text, terms, 240)},
                    {"score", m.score},
                    {"views", m.views},
                    {"timestamp", m.timestamp},
                    {"tags", tags},
                    {"source", m.src_flag == 1 ? "nust" : "gaming"},
                    {"rank", hit.score},
                });
            } else if (auto d = delta.get_doc(hit.doc_id)) {
                const std::string text = d->title + "\n" + d->body;
                results_json.push_back(json{
                    {"doc_id", d->doc_id},
                    {"title", d->title},
                    {"snippet", dsa::make_snippet(text, terms, 240)},
                    {"score", d->score},
                    {"views", d->views},
                    {"timestamp", d->timestamp},
                    {"tags", d->tags},
                    {"source", d->src_flag == 1 ? "nust" : "gaming"},
                    {"rank", static_cast<double>(hit.tf_sum)},
                });
            }
        }

        json expanded_json = json::array();
        for (const auto& [term, ex] : report.expanded)
            expanded_json.push_back(json::array({term, ex}));

        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            clock::now() - t0)
                            .count();

        send_json(res, 200,
                  json{{"took_ms", ms},
                       {"total", total},
                       {"page", page},
                       {"pages", pages},
                       {"expanded", expanded_json},
                       {"results", results_json}});
    });

    // GET /popular — the most viewed articles, for the home page.
    svr.Get("/popular", [&](const httplib::Request&, httplib::Response& res) {
        std::shared_lock index_lock(state.mu);
        std::vector<dsa::DocMeta> docs;
        docs.reserve(engine.stats()->doc_count);
        for (std::uint32_t id = 0; id < engine.stats()->doc_count; ++id) {
            const dsa::DocMeta m = engine.doc_meta(id);
            // Uploads choose their own view count, so they are left out:
            // otherwise anyone could put a document on the home page.
            if (!(m.flags & dsa::kDocIngested)) docs.push_back(m);
        }
        // Only the top few need to be in order: O(N log k), not O(N log N).
        const std::size_t k = std::min(kPopularCount, docs.size());
        std::partial_sort(docs.begin(), docs.begin() + static_cast<std::ptrdiff_t>(k),
                          docs.end(), [](const dsa::DocMeta& a, const dsa::DocMeta& b) {
                              if (a.views != b.views) return a.views > b.views;
                              return a.doc_id < b.doc_id;
                          });

        json results = json::array();
        for (std::size_t i = 0; i < k; ++i) {
            const dsa::DocMeta& m = docs[i];
            const std::string text = engine.doc_text(m);
            results.push_back(json{
                {"doc_id", m.doc_id},
                {"title", dsa::doc_title(text)},
                {"snippet", dsa::make_snippet(text, {}, 240)},
                {"score", m.score},
                {"views", m.views},
                {"timestamp", m.timestamp},
                {"tags", json::array()},
                {"source", m.src_flag == 1 ? "nust" : "gaming"},
            });
        }
        send_json(res, 200, json{{"results", results}});
    });

    // GET /doc?id=<doc_id> — full text of one document, fetched on click so
    // /search responses stay small.
    svr.Get("/doc", [&](const httplib::Request& req, httplib::Response& res) {
        std::uint32_t doc_id = 0;
        if (!parse_doc_id(req.get_param_value("id"), doc_id)) {
            send_json(res, 400, json{{"error", "bad id"}});
            return;
        }

        std::shared_lock index_lock(state.mu);
        if (doc_id < engine.stats()->doc_count) {
            const dsa::DocMeta m = engine.doc_meta(doc_id);
            const std::string text = engine.doc_text(m);
            // Uploads are free-form: a blank line there is just a paragraph
            // break, so their body is never split into answers.
            const bool ingested = (m.flags & dsa::kDocIngested) != 0;
            const Article article =
                ingested ? Article{text.substr(text.find('\n') + 1), {}}
                         : split_article(text);
            send_json(res, 200,
                      json{{"doc_id", doc_id},
                           {"title", dsa::doc_title(text)},
                           {"question", article.question},
                           {"answers", article.answers},
                           {"ingested", ingested}});
            return;
        }

        if (auto d = delta.get_doc(doc_id)) {
            send_json(res, 200,
                      json{{"doc_id", d->doc_id},
                           {"title", d->title},
                           {"question", d->body},
                           {"answers", json::array()},
                           {"ingested", true}});
            return;
        }
        send_json(res, 404, json{{"error", "document not found"}});
    });

    // POST /ingest
    svr.Post("/ingest", [&](const httplib::Request& req,
                            httplib::Response& res) {
        using clock = std::chrono::steady_clock;
        const auto t0 = clock::now();

        dsa::ParseIngestResult parsed = dsa::parse_ingest_request(req);
        if (!parsed.ok) {
            send_json(res, 400, json{{"error", parsed.error}});
            return;
        }

        const std::uint32_t doc_id = delta.ingest(std::move(parsed.doc));
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            clock::now() - t0)
                            .count();

        send_json(res, 200,
                  json{{"doc_id", doc_id},
                       {"status", "indexed"},
                       {"took_ms", ms}});
    });

    std::jthread compactor(compaction_loop, std::ref(state), compact_docs,
                           std::chrono::seconds(compact_secs));

    if (!svr.listen("0.0.0.0", port)) {
        std::cerr << "Failed to bind port " << port << "\n";
        return 1;
    }
    return 0;
}
