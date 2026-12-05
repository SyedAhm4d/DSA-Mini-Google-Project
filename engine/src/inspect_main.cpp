// inspect_main.cpp — reads the binary index back and proves it works.
//
//   inspect <index_dir>                -> stats + integrity checks
//   inspect <index_dir> --word <w>     -> dump a word's posting list
//   inspect <index_dir> --doc <id>     -> dump a doc's meta + text
//
// This is the submission evidence for "the indexes are functional":
// files written by indexer.exe are re-parsed from scratch here.

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "formats.hpp"
#include "index_files.hpp"
#include "lexicon.hpp"

namespace fs = std::filesystem;
using namespace dsa;

namespace {

void print_stats(const fs::path& dir) {
    // File counts straight from headers.
    std::ifstream fwd(dir / "forward.bin", std::ios::binary);
    FileHeader hf = read_header(fwd, kMagicForward, "forward");

    std::ifstream met(dir / "docs_meta.bin", std::ios::binary);
    FileHeader hm = read_header(met, kMagicMeta, "docs_meta");

    std::ifstream txt(dir / "docs_text.bin", std::ios::binary);
    FileHeader ht = read_header(txt, kMagicText, "docs_text");

    std::vector<std::uint32_t> hist;
    LexiconMap lex = LexiconMap::load((dir / "lexicon.bin").string(), &hist);

    if (hf.payload_count != hm.payload_count || hm.payload_count != ht.payload_count) {
        std::cout << "!! MISMATCH: forward=" << hf.payload_count
                  << " meta=" << hm.payload_count
                  << " text=" << ht.payload_count << "\n";
    }

    // top-10 words by document frequency
    std::vector<std::pair<std::uint32_t, std::string>> top;
    top.reserve(lex.by_word.size());
    for (const auto& [w, e] : lex.by_word) top.emplace_back(e.df, w);
    std::partial_sort(top.begin(), top.begin() + std::min<std::size_t>(10, top.size()),
                      top.end(), [](const auto& a, const auto& b) {
                          return a.first > b.first;
                      });

    std::uint32_t bmin = ~0u, bmax = 0;
    std::uint64_t bsum = 0;
    std::uint32_t non_empty = 0;
    for (std::uint32_t c : hist) {
        if (!c) continue;
        bmin = std::min(bmin, c);
        bmax = std::max(bmax, c);
        bsum += c;
        ++non_empty;
    }

    std::cout << "docs:            " << hm.payload_count << "\n"
              << "vocab (lexicon): " << lex.word_count << "\n"
              << "barrel segments: " << bsum << " across " << non_empty
              << " partition file(s) (per-file min " << bmin << ", max "
              << bmax << ")\n";

    std::cout << "top words by df:";
    for (std::size_t i = 0; i < std::min<std::size_t>(10, top.size()); ++i)
        std::cout << "  " << top[i].second << "=" << top[i].first;
    std::cout << "\n";

    if (fs::exists(dir / "stats.bin")) {
        std::ifstream sf(dir / "stats.bin", std::ios::binary);
        FileHeader hs = read_header(sf, kMagicStats, "stats");
        StatsRec rec{};
        sf.read(reinterpret_cast<char*>(&rec.doc_count),     4);
        sf.read(reinterpret_cast<char*>(&rec.total_tokens),  8);
        sf.read(reinterpret_cast<char*>(&rec.avgdl),         8);
        if (!sf) throw std::runtime_error("stats.bin: truncated record");
        std::cout << "stats:           doc_count=" << rec.doc_count
                  << "  total_tokens=" << rec.total_tokens
                  << "  avgdl=" << rec.avgdl
                  << (hs.payload_count != 1 ? "  (!! payload_count != 1)" : "")
                  << "\n";
    } else {
        std::cout << "stats:           stats.bin missing (pre-v0.2 index — "
                     "reindex needed)\n";
    }

    for (const char* f : {"lexicon.bin", "forward.bin", "docs_meta.bin",
                          "docs_text.bin"}) {
        std::cout << "  " << f << "  " << fs::file_size(dir / f) << " B\n";
    }
    if (fs::exists(dir / "inverted.bin")) {
        std::cout << "  inverted.bin  " << fs::file_size(dir / "inverted.bin")
                  << " B (monolithic layout)\n";
    } else if (fs::exists(dir / "barrels")) {
        std::uint64_t barrel_bytes = 0;
        for (const auto& e : fs::directory_iterator(dir / "barrels"))
            barrel_bytes += e.file_size();
        std::cout << "  barrels/ total " << barrel_bytes << " B\n";
    }
}

void dump_word(const fs::path& dir, const std::string& word) {
    LexiconMap lex = LexiconMap::load((dir / "lexicon.bin").string());
    auto it = lex.by_word.find(word);
    if (it == lex.by_word.end()) {
        std::cout << "'" << word << "' not in lexicon\n";
        return;
    }
    const LexiconEntry& e = it->second;

    fs::path seg_file;
    if (fs::exists(dir / "inverted.bin")) {
        seg_file = dir / "inverted.bin";          // monolithic layout
    } else {
        char name[48];
        std::snprintf(name, sizeof(name), "barrel_%03u.bin", e.barrel);
        seg_file = dir / "barrels" / name;
    }
    std::uint32_t seg_word = 0;
    auto postings = read_segment(seg_file, e.offset, e.seg_len, &seg_word);
    if (seg_word != e.word_id)
        std::cout << "!! segment word_id mismatch\n";

    std::cout << "'" << word << "' -> word_id " << e.word_id << ", df " << e.df
              << ", " << seg_file.filename().string() << " @off " << e.offset
              << " (len " << e.seg_len << ")\n";
    const std::size_t show = std::min<std::size_t>(20, postings.size());
    for (std::size_t i = 0; i < show; ++i) {
        const Posting& p = postings[i];
        std::cout << "   doc " << p.doc_id << "  tf=" << p.tf << "  pos=[";
        for (std::size_t k = 0; k < std::min<std::size_t>(8, p.positions.size()); ++k)
            std::cout << (k ? "," : "") << p.positions[k];
        if (p.positions.size() > 8) std::cout << ",...";
        std::cout << "]\n";
    }
    if (postings.size() > show)
        std::cout << "   ... " << postings.size() - show << " more\n";
}

void dump_doc(const fs::path& dir, std::uint32_t doc_id) {
    DocMeta m = read_doc_meta(dir / "docs_meta.bin", doc_id);
    std::string text = read_doc_text(dir / "docs_text.bin", m);
    std::cout << "doc " << m.doc_id << " | score " << m.score << " | views "
              << m.views << " | ts " << m.timestamp << " | len " << m.doc_len
              << " | src " << int(m.src_flag) << "\n";
    const std::size_t nl = text.find('\n');
    std::cout << "title: " << text.substr(0, nl) << "\n";
    std::cout << "body : " << text.substr(nl + 1, 400)
              << (text.size() - nl - 1 > 400 ? "..." : "") << "\n";
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: inspect <index_dir> [--word w | --doc id]\n";
        return 2;
    }
    const fs::path dir = argv[1];
    try {
        if (argc == 2) {
            print_stats(dir);
        } else if (std::string(argv[2]) == "--word" && argc == 4) {
            dump_word(dir, argv[3]);
        } else if (std::string(argv[2]) == "--doc" && argc == 4) {
            dump_doc(dir, static_cast<std::uint32_t>(std::stoul(argv[3])));
        } else {
            std::cerr << "bad args\n";
            return 2;
        }
    } catch (const std::exception& e) {
        std::cerr << "inspect: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
