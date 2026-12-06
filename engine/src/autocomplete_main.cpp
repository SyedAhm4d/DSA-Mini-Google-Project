// autocomplete_main.cpp - build the Trie from lexicon.bin and try prefixes.
// usage: autocomplete <index_dir>      then type prefixes, one per line.
#include <chrono>
#include <iostream>
#include <string>
#include <vector>

#include "lexicon.hpp"
#include "trie.hpp"

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: autocomplete <index_dir>\n";
        return 1;
    }

    using clock = std::chrono::steady_clock;

    // 1. Load the lexicon (Ahmad's loader) and build the Trie from it.
    auto t0 = clock::now();
    dsa::LexiconMap lex = dsa::LexiconMap::load(std::string(argv[1]) + "/lexicon.bin");

    dsa::Trie trie;
    for (const auto& [word, entry] : lex.by_word) {
        trie.insert(word, entry.df);
    }
    auto t1 = clock::now();

    std::cout << "trie built: " << trie.word_count() << " words, "
              << trie.node_count() << " nodes, "
              << std::chrono::duration<double, std::milli>(t1 - t0).count()
              << " ms\n";
    std::cout << "type a prefix (empty line to quit)\n";

    // 2. Read prefixes and print suggestions + how long each lookup took.
    std::string prefix;
    while (true) {
        std::cout << "> ";
        if (!std::getline(std::cin, prefix) || prefix.empty()) break;

        auto q0 = clock::now();
        std::vector<std::string> s = trie.suggest(prefix);
        auto q1 = clock::now();

        for (const std::string& w : s) std::cout << "   " << w << "\n";
        if (s.empty()) std::cout << "   (no suggestions)\n";
        std::cout << "   [" << std::chrono::duration<double, std::milli>(q1 - q0).count()
                  << " ms]\n";
    }
    return 0;
}