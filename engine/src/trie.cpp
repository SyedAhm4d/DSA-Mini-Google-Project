#include "trie.hpp"

#include <algorithm>
#include <cctype>

namespace dsa {

Trie::Trie() {
    nodes_.emplace_back();  // the root
}

// Word a ranks above word b if it is more frequent; ties -> alphabetical.
bool Trie::better(std::uint32_t a, std::uint32_t b) const {
    if (freqs_[a] != freqs_[b]) return freqs_[a] > freqs_[b];
    return words_[a] < words_[b];
}

// Put `word` into this node's top list, keep it sorted, keep only kTop.
void Trie::add_to_top(std::uint32_t node, std::uint32_t word) {
    std::vector<std::uint32_t>& top = nodes_[node].top;
    top.push_back(word);
    std::sort(top.begin(), top.end(),
              [this](std::uint32_t a, std::uint32_t b) { return better(a, b); });
    if (top.size() > kTop) top.pop_back();
}

void Trie::insert(const std::string& word, std::uint32_t freq) {
    if (word.empty()) return;

    std::uint32_t w = static_cast<std::uint32_t>(words_.size());
    words_.push_back(word);
    freqs_.push_back(freq);

    std::uint32_t cur = 0;  // start at the root
    add_to_top(cur, w);
    for (char c : word) {
        auto it = nodes_[cur].children.find(c);
        if (it == nodes_[cur].children.end()) {
            std::uint32_t next = static_cast<std::uint32_t>(nodes_.size());
            nodes_.emplace_back();             // create the missing node
            nodes_[cur].children[c] = next;
            cur = next;
        } else {
            cur = it->second;                  // follow the existing node
        }
        add_to_top(cur, w);
    }
}

std::vector<std::string> Trie::suggest(const std::string& prefix,
                                       std::size_t k) const {
    std::uint32_t cur = 0;
    for (char raw : prefix) {
        char c = static_cast<char>(std::tolower(static_cast<unsigned char>(raw)));
        auto it = nodes_[cur].children.find(c);
        if (it == nodes_[cur].children.end()) return {};  // no word has this prefix
        cur = it->second;
    }

    std::vector<std::string> out;
    for (std::uint32_t w : nodes_[cur].top) {
        if (out.size() == k) break;
        out.push_back(words_[w]);
    }
    return out;
}

}  // namespace dsa