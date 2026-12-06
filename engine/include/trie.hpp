// trie.hpp - prefix tree for autocomplete (Alisha).
// Each node remembers the 5 most frequent words that start with its prefix,
// so a lookup only walks the prefix: O(length of prefix).
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace dsa {

class Trie {
public:
    Trie();

    // Add a word with its frequency (how many documents contain it).
    void insert(const std::string& word, std::uint32_t freq);

    // Up to `k` most frequent words starting with `prefix`.
    std::vector<std::string> suggest(const std::string& prefix,
                                     std::size_t k = 5) const;

    std::size_t node_count() const { return nodes_.size(); }
    std::size_t word_count() const { return words_.size(); }

private:
    static constexpr std::size_t kTop = 5;

    struct Node {
        std::map<char, std::uint32_t> children;  // next letter -> node number
        std::vector<std::uint32_t> top;          // best word numbers, best first
    };

    std::vector<Node> nodes_;           // node 0 is the root (empty prefix)
    std::vector<std::string> words_;    // word number -> the word
    std::vector<std::uint32_t> freqs_;  // word number -> its frequency

    bool better(std::uint32_t a, std::uint32_t b) const;
    void add_to_top(std::uint32_t node, std::uint32_t word);
};

}  // namespace dsa