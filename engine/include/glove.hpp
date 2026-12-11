// glove.hpp - GloVe word vectors for semantic query expansion (Alisha).
// Loads glove_50d.bin + glove_50d.vocab (Contract 2, section 2f) and finds a
// word's nearest neighbours by cosine similarity.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

#include "lexicon.hpp"

namespace dsa {

struct Neighbor {
    std::string word;
    float similarity;  // cosine similarity: 1 = same meaning, 0 = unrelated
};

class Glove {
public:
    // Reads glove_50d.bin and glove_50d.vocab from index_dir. Throws on errors.
    explicit Glove(const std::filesystem::path& index_dir);

    // Up to k words most similar to `word` with similarity >= min_sim, best first.
    // Empty if the word is not in the GloVe vocabulary.
    std::vector<Neighbor> nearest(const std::string& word, std::size_t k,
                                  float min_sim) const;

    std::size_t word_count() const { return words_.size(); }
    std::uint32_t dim() const { return dim_; }

private:
    std::uint32_t dim_ = 0;
    std::vector<float> matrix_;                        // row i = vector of words_[i]
    std::vector<std::string> words_;                   // row number -> word
    std::unordered_map<std::string, std::uint32_t> row_of_;  // word -> row number
};

// Query expansion policy: the extra words to search for `word`.
// Skips very common words, keeps only neighbours that exist in our lexicon
// (a word no document contains cannot find anything), at most 2 of them.
std::vector<std::string> expand_term(const Glove& glove, const LexiconMap& lex,
                                     const std::string& word, std::uint32_t n_docs);

}  // namespace dsa