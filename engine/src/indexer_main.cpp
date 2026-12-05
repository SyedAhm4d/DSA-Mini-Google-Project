// indexer_main.cpp — builds the full binary index from corpus.jsonl.
//
//   indexer <corpus.jsonl> <out_dir>
//
// Pipeline (sort-based inversion — see docs/pipeline.md):
//   Pass 1: stream docs -> forward.bin / docs_meta.bin / docs_text.bin,
//           collecting flat (word_id, doc_id, pos_ptr) tuples in RAM.
//   Pass 2: sort tuples by (word_id, doc_id).
//   Pass 3: single sweep -> write posting segments into 64 barrels,
//           recording each segment's (barrel, offset, len) into lexicon.bin.
//
// RAM stays bounded to ~16B x (#term instances) + vocab hash map.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

#include "formats.hpp"
#include "index_files.hpp"
#include "lexicon.hpp"
#include "tokenizer.hpp"

#include "json.hpp"

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

struct Stats {
    std::uint64_t docs = 0;
    std::uint64_t tokens = 0;
    std::uint64_t term_instances = 0;  // postings emitted
    std::uint64_t positions = 0;
    std::uint64_t skipped_empty = 0;
};

std::uint32_t get_u32(const json& j, const char* key, std::uint32_t dflt = 0) {
    auto it = j.find(key);
    if (it == j.end() || !it->is_number()) return dflt;
    return it->get<std::uint32_t>();
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3 || argc > 5) {
        std::cerr << "usage: indexer <corpus.jsonl> <out_dir> [--barrels N]\n"
                     "  N=64 (default): partitioned index in barrels/barrel_*.bin\n"
                     "  N=1           : monolithic index in inverted.bin\n";
        return 2;
    }
    const fs::path corpus_path = argv[1];
    const fs::path out_dir     = argv[2];

    std::uint32_t n_barrels = dsa::kNumBarrels;
    if (argc == 5 && std::string(argv[3]) == "--barrels") {
        n_barrels = static_cast<std::uint32_t>(std::stoul(argv[4]));
        if (n_barrels < 1 || n_barrels > dsa::kNumBarrels) {
            std::cerr << "--barrels must be in [1, 64]\n";
            return 2;
        }
    } else if (argc > 3) {
        std::cerr << "usage: indexer <corpus.jsonl> <out_dir> [--barrels N]\n";
        return 2;
    }

    const auto t0 = std::chrono::steady_clock::now();
    std::ifstream corpus(corpus_path);
    if (!corpus) {
        std::cerr << "cannot open " << corpus_path << "\n";
        return 1;
    }

    dsa::Lexicon lex;
    dsa::DocStoreWriter docs(out_dir);
    Stats st;

    // Flat build buffers — positions shared by all postings.
    std::vector<dsa::BuildPosting> postings;
    std::vector<std::uint32_t> positions;
    postings.reserve(1 << 22);
    positions.reserve(1 << 22);

    std::string line;
    std::uint32_t doc_id = 0;
    std::string textbuf;

    // ── Pass 1: stream the corpus ─────────────────────────────────────
    while (std::getline(corpus, line)) {
        if (line.empty()) continue;
        json j;
        try {
            j = json::parse(line);
        } catch (const json::exception& e) {
            std::cerr << "bad json at doc " << doc_id << ": " << e.what() << "\n";
            return 1;
        }

        // Contract 1: if corpus carries doc_id it must match our dense ids.
        if (auto it = j.find("doc_id"); it != j.end() && it->is_number()) {
            if (it->get<std::uint32_t>() != doc_id) {
                std::cerr << "non-sequential doc_id at line " << doc_id << "\n";
                return 1;
            }
        }

        const std::string title = j.value("title", std::string{});
        const std::string body  = j.value("body",  std::string{});
        const std::string src   = j.value("source", std::string("gaming"));

        // Tokenize title+body as one stream (positions contiguous).
        textbuf.assign(title).append("\n").append(body);
        std::vector<std::string> toks = dsa::tokenize(textbuf);

        // term map: word_id -> ascending positions
        std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> terms;
        terms.reserve(toks.size() / 2 + 8);
        for (std::uint32_t pos = 0; pos < toks.size(); ++pos)
            terms[lex.intern(toks[pos])].push_back(pos);

        // sorted term records for forward.bin
        std::vector<dsa::TermRec> recs;
        recs.reserve(terms.size());
        for (auto& [wid, pos] : terms) {
            if (pos.size() > 0xFFFF) pos.resize(0xFFFF);  // u16 tf cap
            recs.push_back(dsa::TermRec{wid, std::move(pos)});
        }
        std::sort(recs.begin(), recs.end(),
                  [](const auto& a, const auto& b) { return a.word_id < b.word_id; });

        // emit flat postings + append positions into the shared array
        for (const auto& r : recs) {
            dsa::BuildPosting bp{r.word_id, doc_id,
                                 static_cast<std::uint32_t>(positions.size()),
                                 static_cast<std::uint32_t>(r.positions.size())};
            postings.push_back(bp);
            positions.insert(positions.end(), r.positions.begin(),
                             r.positions.end());
            ++st.term_instances;
            st.positions += r.positions.size();
        }

        dsa::DocInput di;
        di.src_flag  = (src == "nust") ? 1 : 0;
        di.score     = static_cast<std::int32_t>(get_u32(j, "score"));
        di.views     = get_u32(j, "views");
        di.timestamp = get_u32(j, "timestamp");
        di.doc_len   = static_cast<std::uint32_t>(toks.size());
        di.title     = title;
        di.body      = body;
        docs.write_doc(doc_id, di, recs);

        st.tokens += toks.size();
        ++st.docs;
        ++doc_id;
        if (doc_id % 10000 == 0)
            std::cerr << "  ... " << doc_id << " docs\n";
    }

    std::cerr << "[pass1] " << st.docs << " docs, " << lex.size()
              << " unique words, " << st.term_instances << " postings\n";

    // ── Pass 2: sort postings by (word_id, doc_id) ────────────────────
    const auto t1 = std::chrono::steady_clock::now();
    std::sort(postings.begin(), postings.end(),
              [](const auto& a, const auto& b) {
                  return a.word_id != b.word_id ? a.word_id < b.word_id
                                                : a.doc_id < b.doc_id;
              });
    const auto t2 = std::chrono::steady_clock::now();
    std::cerr << "[pass2] sorted " << postings.size() << " postings in "
              << std::chrono::duration_cast<std::chrono::milliseconds>(t2 - t1)
                      .count()
              << " ms\n";

    // ── Pass 3: sweep -> barrel segments + lexicon entries ────────────
    dsa::BarrelWriter barrels(out_dir, n_barrels);
    std::vector<dsa::LexiconEntry> entries(lex.size());

    std::size_t i = 0;
    while (i < postings.size()) {
        const std::uint32_t wid = postings[i].word_id;
        std::size_t j = i + 1;
        while (j < postings.size() && postings[j].word_id == wid) ++j;

        auto seg = barrels.write_segment(
            wid, postings.data() + i, static_cast<std::uint32_t>(j - i),
            positions.data());
        entries[wid] = dsa::LexiconEntry{wid,
                                       static_cast<std::uint32_t>(j - i),
                                       static_cast<std::uint8_t>(wid % n_barrels),
                                       seg.offset, seg.length};
        i = j;
    }
    barrels.finalize();
    docs.finalize();
    lex.write_file((out_dir / "lexicon.bin").string(), entries);

    // stats.bin (Contract 2 §2g): corpus constants for the BM25 ranker.
    {
        const double avgdl =
            st.docs ? static_cast<double>(st.tokens) / st.docs : 0.0;
        std::ofstream sf(out_dir / "stats.bin", std::ios::binary);
        dsa::FileHeader h{dsa::kMagicStats, dsa::kFormatVersion, 1};
        dsa::write_pod(sf, h);
        dsa::write_pod(sf, static_cast<std::uint32_t>(st.docs));
        dsa::write_pod(sf, st.tokens);
        dsa::write_pod(sf, avgdl);
    }

    const auto t3 = std::chrono::steady_clock::now();
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(t3 - t0)
                        .count();
    std::cout << "indexed " << st.docs << " docs | vocab " << lex.size()
              << " | postings " << st.term_instances << " | positions "
              << st.positions << " | avgdl "
              << (st.docs ? static_cast<double>(st.tokens) / st.docs : 0.0)
              << " | " << ms << " ms total\n";
    return 0;
}
