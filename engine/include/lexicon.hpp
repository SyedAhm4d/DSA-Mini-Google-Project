// lexicon.hpp — word <-> word_id mapping + lexicon.bin writer/reader.
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "formats.hpp"

namespace dsa {

// Build-time lexicon: assigns sequential word_ids as new terms appear.
class Lexicon {
public:
    // Returns existing or newly assigned word_id for `w`.
    std::uint32_t intern(const std::string& w);

    std::uint32_t size() const { return static_cast<std::uint32_t>(words_.size()); }
    const std::string& word(std::uint32_t id) const { return words_[id]; }

    // Writes lexicon.bin. entries[word_id] must already carry df/barrel/offset/
    // seg_len filled in during barrel writing.
    void write_file(const std::string& path,
                    const std::vector<LexiconEntry>& entries) const;

private:
    std::unordered_map<std::string, std::uint32_t> id_of_;
    std::vector<std::string> words_;  // index = word_id
};

// Query-time view: word -> where its postings live. Loaded by inspect/server.
struct LexiconMap {
    std::unordered_map<std::string, LexiconEntry> by_word;
    std::uint32_t word_count = 0;

    // Throws on bad magic/version. Also returns per-barrel segment counts
    // for sanity checks.
    static LexiconMap load(const std::string& path,
                           std::vector<std::uint32_t>* barrel_hist = nullptr);
};

}  // namespace dsa
