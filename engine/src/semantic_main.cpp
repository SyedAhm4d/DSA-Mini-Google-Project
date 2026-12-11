// semantic_main.cpp - try GloVe query expansion on single words.
// usage: semantic <index_dir>      then type words, one per line.
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>

#include "formats.hpp"
#include "glove.hpp"
#include "lexicon.hpp"

// Number of documents, from stats.bin (Contract 2, section 2g).
static std::uint32_t read_doc_count(const std::string& index_dir) {
    std::ifstream in(index_dir + "/stats.bin", std::ios::binary);
    dsa::FileHeader h{};
    std::uint32_t doc_count = 0;
    in.read(reinterpret_cast<char*>(&h), sizeof(h));
    in.read(reinterpret_cast<char*>(&doc_count), sizeof(doc_count));
    if (!in || h.magic != dsa::kMagicStats) {
        std::cerr << "stats.bin missing or invalid - rebuild the index\n";
        return 0;
    }
    return doc_count;
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: semantic <index_dir>\n";
        return 1;
    }
    using clock = std::chrono::steady_clock;
    const std::string dir = argv[1];

    auto t0 = clock::now();
    dsa::Glove glove(dir);
    dsa::LexiconMap lex = dsa::LexiconMap::load(dir + "/lexicon.bin");
    std::uint32_t n_docs = read_doc_count(dir);
    auto t1 = clock::now();

    std::cout << "loaded " << glove.word_count() << " GloVe words (dim " << glove.dim()
              << "), lexicon " << lex.word_count << " words, " << n_docs << " docs in "
              << std::chrono::duration<double, std::milli>(t1 - t0).count() << " ms\n";
    std::cout << "type a word (empty line to quit)\n";

    std::string word;
    while (true) {
        std::cout << "> ";
        if (!std::getline(std::cin, word) || word.empty()) break;

        auto q0 = clock::now();
        auto near = glove.nearest(word, 5, 0.0f);
        auto expansion = dsa::expand_term(glove, lex, word, n_docs);
        auto q1 = clock::now();

        if (near.empty()) std::cout << "   (not in GloVe vocabulary)\n";
        for (const auto& n : near) {
            std::cout << "   " << std::left << std::setw(16) << n.word << std::fixed
                      << std::setprecision(3) << n.similarity << "\n";
        }
        std::cout << "   expansion:";
        if (expansion.empty()) std::cout << " (none)";
        for (const auto& e : expansion) std::cout << " " << e;
        std::cout << "\n   [" << std::chrono::duration<double, std::milli>(q1 - q0).count()
                  << " ms]\n";
    }
    return 0;
}