#include "glove.hpp"

#include <algorithm>
#include <fstream>
#include <stdexcept>

#include "formats.hpp"

namespace dsa {

namespace {

constexpr std::size_t kMaxExpansions = 2;      // add at most 2 words per query term
constexpr float kMinSimilarity = 0.70f;        // tuned on real data: 0.65 let in noise (pikachu -> mistletoe)
constexpr std::size_t kCandidates = 10;        // look at the 10 nearest, keep those we index
constexpr double kCommonWordShare = 0.10;      // in > 10% of docs = too common to expand

}  // namespace

Glove::Glove(const std::filesystem::path& index_dir) {
    // 1. The matrix: header, dim, then rows of float32.
    std::ifstream bin(index_dir / "glove_50d.bin", std::ios::binary);
    if (!bin) throw std::runtime_error("glove: cannot open glove_50d.bin");

    FileHeader h{};
    bin.read(reinterpret_cast<char*>(&h), sizeof(h));
    if (h.magic != kMagicGlove) throw std::runtime_error("glove: bad magic");
    bin.read(reinterpret_cast<char*>(&dim_), sizeof(dim_));
    if (!bin || dim_ == 0) throw std::runtime_error("glove: bad dim");

    matrix_.resize(static_cast<std::size_t>(h.payload_count) * dim_);
    bin.read(reinterpret_cast<char*>(matrix_.data()),
             static_cast<std::streamsize>(matrix_.size() * sizeof(float)));
    if (!bin) throw std::runtime_error("glove: matrix truncated");

    // 2. The vocabulary: line i is the word for row i.
    std::ifstream vocab(index_dir / "glove_50d.vocab");
    if (!vocab) throw std::runtime_error("glove: cannot open glove_50d.vocab");

    words_.reserve(h.payload_count);
    row_of_.reserve(h.payload_count);
    std::string w;
    while (std::getline(vocab, w)) {
        row_of_.emplace(w, static_cast<std::uint32_t>(words_.size()));
        words_.push_back(w);
    }
    if (words_.size() != h.payload_count)
        throw std::runtime_error("glove: vocab and matrix sizes differ");
}

std::vector<Neighbor> Glove::nearest(const std::string& word, std::size_t k,
                                     float min_sim) const {
    auto it = row_of_.find(word);
    if (it == row_of_.end()) return {};

    const float* q = &matrix_[static_cast<std::size_t>(it->second) * dim_];
    std::vector<Neighbor> best;  // kept sorted, best first, at most k (like the Trie's top-5)

    for (std::uint32_t r = 0; r < words_.size(); ++r) {
        if (r == it->second) continue;  // skip the word itself

        // Rows are length 1, so cosine similarity = dot product.
        const float* v = &matrix_[static_cast<std::size_t>(r) * dim_];
        float sim = 0.0f;
        for (std::uint32_t d = 0; d < dim_; ++d) sim += q[d] * v[d];

        if (sim < min_sim) continue;
        if (best.size() == k && sim <= best.back().similarity) continue;

        best.push_back({words_[r], sim});
        std::sort(best.begin(), best.end(), [](const Neighbor& a, const Neighbor& b) {
            return a.similarity > b.similarity;
        });
        if (best.size() > k) best.pop_back();
    }
    return best;
}

std::vector<std::string> expand_term(const Glove& glove, const LexiconMap& lex,
                                     const std::string& word, std::uint32_t n_docs) {
    // Very common words ("the", "how") have meaningless neighbours: don't expand.
    auto self = lex.by_word.find(word);
    if (self != lex.by_word.end() && self->second.df > kCommonWordShare * n_docs) {
        return {};
    }

    std::vector<std::string> out;
    for (const Neighbor& n : glove.nearest(word, kCandidates, kMinSimilarity)) {
        if (out.size() == kMaxExpansions) break;
        if (lex.by_word.count(n.word) == 0) continue;  // no document has it
        out.push_back(n.word);
    }
    return out;
}

}  // namespace dsa