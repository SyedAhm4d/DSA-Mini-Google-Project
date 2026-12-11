// server_main.cpp — C++20 HTTP API server (Contract 3, Rafay).
// Usage: server <index_dir> [--port 18080]
//
// Routes:
//   GET  /autocomplete?q=<prefix>
//   GET  /search?q=<query>&page=<n>&src=all|gaming|nust
//   POST /ingest   (application/json | text/plain | multipart/form-data)

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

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

void add_cors_headers(httplib::Response& res) {
    res.set_header("Access-Control-Allow-Origin", "*");
    res.set_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
    res.set_header("Access-Control-Allow-Headers", "Content-Type");
}

void send_json(httplib::Response& res, int status, const json& body) {
    add_cors_headers(res);
    res.status = status;
    res.set_content(body.dump(), "application/json; charset=utf-8");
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

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: server <index_dir> [--port 18080]\n";
        return 1;
    }

    const fs::path index_dir = argv[1];
    int port = kDefaultPort;
    for (int i = 2; i + 1 < argc; ++i) {
        if (std::string(argv[i]) == "--port") {
            port = std::stoi(argv[i + 1]);
        }
    }

    // Load Ahmad's query engine and require Contract 2 §2g stats.bin.
    dsa::Engine engine(index_dir);
    if (!engine.stats()) {
        std::cerr << "error: stats.bin missing or unreadable in "
                  << index_dir.string() << " — reindex needed\n";
        return 1;
    }
    const std::uint32_t base_docs = engine.stats()->doc_count;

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

    dsa::DeltaIndex delta(base_docs, index_dir / "delta_docs.jsonl");

    const fs::path lex_path = index_dir / "lexicon.bin";
    dsa::LexiconMap lex = dsa::LexiconMap::load(lex_path.string());
    delta.seed_trie(lex);
    const std::size_t restored = delta.load_persisted();

    std::cout << "DSA Search API starting on http://localhost:" << port
              << " | index=" << index_dir.string()
              << " | docs=" << base_docs
              << " | delta_restored=" << restored
              << " | trie_words=" << delta.trie_word_count() << "\n";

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

    // GET /search?q=<query>&page=<n>&src=all|gaming|nust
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

        // Combine on-disk barrel results + in-memory delta results.
        dsa::QueryReport report = engine.query(terms);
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
                results_json.push_back(json{
                    {"doc_id", hit.doc_id},
                    {"title", dsa::doc_title(text)},
                    {"snippet", dsa::make_snippet(text, terms, 240)},
                    {"score", m.score},
                    {"views", m.views},
                    {"timestamp", m.timestamp},
                    {"tags", json::array()},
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

    if (!svr.listen("0.0.0.0", port)) {
        std::cerr << "Failed to bind port " << port << "\n";
        return 1;
    }
    return 0;
}
