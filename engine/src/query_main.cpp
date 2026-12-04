// query_main.cpp — selective barrel loading: the Dec-6 milestone demo.
//
//   query <index_dir> <word...>
//
// For each term: lexicon -> (barrel file, byte offset, seg_len) -> read ONLY
// that segment via seekg. The summary line reports which files were touched
// and how many bytes were read vs. the total inverted-index size — the
// direct evidence for "efficiently load up the relevant barrels".
// Multiple words => AND query (documents containing every term).

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <string>
#include <unordered_set>
#include <vector>

#include "formats.hpp"
#include "index_files.hpp"
#include "lexicon.hpp"
#include "tokenizer.hpp"

namespace fs = std::filesystem;
using namespace dsa;
using Clock = std::chrono::steady_clock;

namespace {

// Resolves where a lexicon entry's segment physically lives.
fs::path segment_file(const fs::path& dir, const LexiconEntry& e) {
    if (fs::exists(dir / "inverted.bin")) return dir / "inverted.bin";
    char name[48];
    std::snprintf(name, sizeof(name), "barrel_%03u.bin", e.barrel);
    return dir / "barrels" / name;
}

// Total bytes of inverted-index data on disk (one monolith or N barrels).
std::uint64_t total_index_bytes(const fs::path& dir) {
    if (fs::exists(dir / "inverted.bin")) return fs::file_size(dir / "inverted.bin");
    std::uint64_t bytes = 0;
    for (const auto& f : fs::directory_iterator(dir / "barrels"))
        bytes += f.file_size();
    return bytes;
}

struct TermResult {
    std::string word;
    LexiconEntry entry;
    fs::path file;
    std::vector<Posting> postings;
    double read_ms = 0.0;
};

// AND-intersection: probe every other list for each doc of the shortest.
// Postings arrive doc_id-sorted from disk, so lower_bound suffices at this
// scale (galloping probes are the Dec-16 optimization).
std::vector<std::uint32_t> intersect(std::vector<TermResult>& terms) {
    auto shortest = std::min_element(terms.begin(), terms.end(),
        [](const TermResult& a, const TermResult& b) {
            return a.postings.size() < b.postings.size();
        });
    std::vector<std::uint32_t> out;
    for (const Posting& cand : shortest->postings) {
        bool in_all = true;
        for (const TermResult& t : terms) {
            if (&t == &*shortest) continue;
            auto lb = std::lower_bound(
                t.postings.begin(), t.postings.end(), cand.doc_id,
                [](const Posting& p, std::uint32_t id) { return p.doc_id < id; });
            in_all = lb != t.postings.end() && lb->doc_id == cand.doc_id;
            if (!in_all) break;
        }
        if (in_all) out.push_back(cand.doc_id);
    }
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "usage: query <index_dir> <word...>\n";
        return 2;
    }
    const fs::path dir = argv[1];

    // Normalize the query through the SAME tokenizer used at index time —
    // "PS3" only matches because it folds to "ps3".
    std::string raw;
    for (int i = 2; i < argc; ++i) { raw += argv[i]; raw += ' '; }
    std::vector<std::string> terms = tokenize(raw);
    if (terms.empty()) {
        std::cerr << "query: no valid terms\n";
        return 2;
    }

    try {
        LexiconMap lex = LexiconMap::load((dir / "lexicon.bin").string());
        const std::uint64_t index_bytes = total_index_bytes(dir);

        // Load exactly one segment per unique term — nothing else is read.
        std::unordered_set<std::string> seen;
        std::vector<TermResult> loaded;
        for (const std::string& w : terms) {
            if (!seen.insert(w).second) continue;      // duplicate query term
            auto it = lex.by_word.find(w);
            if (it == lex.by_word.end()) {
                std::cout << "  '" << w << "'  not in lexicon\n";
                continue;
            }
            TermResult r;
            r.word = w;
            r.entry = it->second;
            r.file = segment_file(dir, r.entry);
            const auto t0 = Clock::now();
            r.postings = read_segment(r.file, r.entry.offset, r.entry.seg_len);
            r.read_ms = std::chrono::duration<double, std::milli>(
                            Clock::now() - t0).count();
            loaded.push_back(std::move(r));
        }

        std::unordered_set<std::string> touched;
        std::uint64_t bytes_read = 0;
        for (const TermResult& r : loaded) {
            touched.insert(r.file.filename().string());
            bytes_read += r.entry.seg_len;
            std::printf("  '%s'  wid=%u  df=%u  %s @%llu (%u B)  %.3f ms\n",
                        r.word.c_str(), r.entry.word_id, r.entry.df,
                        r.file.filename().string().c_str(),
                        (unsigned long long)r.entry.offset, r.entry.seg_len,
                        r.read_ms);
        }
        if (loaded.empty()) { std::cout << "no matches\n"; return 0; }

        std::printf("segments read: %zu  |  files touched: %zu  |  "
                    "bytes read: %llu of %llu total\n",
                    loaded.size(), touched.size(),
                    (unsigned long long)bytes_read,
                    (unsigned long long)index_bytes);

        // AND-intersect and rank-ish display: sum of tf across terms.
        std::vector<std::uint32_t> docs =
            loaded.size() == 1
                ? std::vector<std::uint32_t>{}
                : intersect(loaded);
        std::vector<std::pair<std::uint32_t, std::uint32_t>> scored;  // (tf_sum, doc)
        if (loaded.size() == 1) {
            for (const Posting& p : loaded[0].postings)
                scored.emplace_back(p.tf, p.doc_id);
        } else {
            for (std::uint32_t id : docs) {
                std::uint32_t tf_sum = 0;
                for (const TermResult& t : loaded)
                    tf_sum += std::lower_bound(t.postings.begin(), t.postings.end(),
                        id, [](const Posting& p, std::uint32_t d) {
                            return p.doc_id < d;
                        })->tf;
                scored.emplace_back(tf_sum, id);
            }
        }
        std::sort(scored.begin(), scored.end(),
                  [](const auto& a, const auto& b) {
                      return a.first != b.first ? a.first > b.first
                                                : a.second < b.second;
                  });

        std::cout << "matched docs: " << scored.size() << "\n";
        const std::size_t show = std::min<std::size_t>(10, scored.size());
        for (std::size_t i = 0; i < show; ++i) {
            DocMeta m = read_doc_meta(dir / "docs_meta.bin", scored[i].second);
            std::string text = read_doc_text(dir / "docs_text.bin", m);
            std::printf("  doc %-6u tf_sum=%-3u score=%-4d views=%-7u  %s\n",
                        scored[i].second, scored[i].first, m.score, m.views,
                        text.substr(0, text.find('\n')).substr(0, 70).c_str());
        }
    } catch (const std::exception& e) {
        std::cerr << "query: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
