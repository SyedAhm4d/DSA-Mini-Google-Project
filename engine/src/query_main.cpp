// query_main.cpp — CLI front-end over the reusable Engine (query_engine.*).
//
//   query <index_dir> <word...>          -> AND query
//   query <index_dir> --soft <w...> -- <w...>  -> hard terms after --, soft
//                                               (expansion) terms after --soft
//   query <index_dir> --glove <w...>     -> also GloVe-expand hard terms
//
// Prints per-term segment loads (file, offset, bytes, ms), the
// files-touched / bytes-read summary — the "efficiently load relevant
// barrels" evidence — and the top docs ranked by dsa_rank_doc (BM25 x
// metadata boost) when stats.bin is present.

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "glove.hpp"
#include "index_files.hpp"
#include "query_engine.hpp"
#include "snippets.hpp"
#include "tokenizer.hpp"

namespace fs = std::filesystem;
using namespace dsa;

namespace {

void split_args(int argc, char** argv, bool& use_glove,
                std::vector<std::string>& hard_raw,
                std::vector<std::string>& soft_raw) {
    use_glove = false;
    std::vector<std::string>* dst = &hard_raw;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--")      { dst = &soft_raw; continue; }
        if (a == "--soft")  { dst = &soft_raw; continue; }
        if (a == "--glove") { use_glove = true; continue; }
        dst->push_back(a);
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "usage: query <index_dir> <word...>   "
                     "(optional: --soft <word...> appended as expansion terms)\n";
        return 2;
    }
    const fs::path dir = argv[1];

    bool use_glove = false;
    std::vector<std::string> hard_raw, soft_raw;
    split_args(argc, argv, use_glove, hard_raw, soft_raw);

    // Normalize through the SAME tokenizer used at index time.
    auto tok = [](const std::vector<std::string>& raw) {
        std::string joined;
        for (const auto& w : raw) { joined += w; joined += ' '; }
        return tokenize(joined);
    };
    const std::vector<std::string> hard = tok(hard_raw);
    const std::vector<std::string> soft = tok(soft_raw);
    if (hard.empty() && soft.empty()) {
        std::cerr << "query: no valid terms\n";
        return 2;
    }

    try {
        const auto t0 = std::chrono::steady_clock::now();
        Engine engine(dir);
        std::unique_ptr<Glove> glove;
        if (use_glove) {
            try {
                glove = std::make_unique<Glove>(dir);
                engine.set_glove(glove.get());
            } catch (const std::exception& e) {
                std::cerr << "query: --glove ignored: " << e.what() << "\n";
            }
        }
        const auto t1 = std::chrono::steady_clock::now();
        QueryReport rep = engine.query(hard, soft);
        const auto t2 = std::chrono::steady_clock::now();
        std::printf("engine open (lexicon+layout): %.1f ms | "
                    "query exec (reads+intersect): %.1f ms\n",
                    std::chrono::duration<double, std::milli>(t1 - t0).count(),
                    std::chrono::duration<double, std::milli>(t2 - t1).count());

        for (const LoadedTerm& t : rep.loaded)
            std::printf("  '%s'  wid=%u  df=%u  %s @%llu (%u B)  %.3f ms\n",
                        t.word.c_str(), t.word_id, t.df, t.file.c_str(),
                        (unsigned long long)t.offset, t.seg_len, t.read_ms);
        for (const std::string& w : rep.missing)
            std::printf("  '%s'  not in lexicon\n", w.c_str());
        for (const auto& [term, ex] : rep.expanded)
            std::printf("  expand '%s' -> '%s'\n", term.c_str(), ex.c_str());
        std::printf("segments read: %zu  |  files touched: %u  |  "
                    "bytes read: %llu of %llu total  |  read %.3f ms\n",
                    rep.loaded.size(), rep.files_touched,
                    (unsigned long long)rep.bytes_read,
                    (unsigned long long)rep.index_bytes, rep.read_ms);

        std::cout << "matched docs: " << rep.docs.size() << "\n";
        const std::size_t show = std::min<std::size_t>(10, rep.docs.size());
        std::vector<std::string> mark_terms = hard;
        mark_terms.insert(mark_terms.end(), soft.begin(), soft.end());
        for (std::size_t i = 0; i < show; ++i) {
            const DocResult& r = rep.docs[i];
            DocMeta m = engine.doc_meta(r.doc_id);
            std::string text = engine.doc_text(m);
            std::printf("  doc %-6u tf_sum=%-3u %s rank=%-8.3f score=%-4d views=%-7u  %s\n",
                        r.doc_id, r.tf_sum, r.hard ? "hard" : "soft",
                        r.score, m.score, m.views, doc_title(text).c_str());
            std::printf("      %s\n",
                        make_snippet(text, mark_terms, 200).c_str());
        }
    } catch (const std::exception& e) {
        std::cerr << "query: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
