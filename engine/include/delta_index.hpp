// delta_index.hpp — in-memory index for live /ingest documents (Rafay).
// Protected by std::shared_mutex: queries take shared_lock; ingest takes
// unique_lock ONLY for the fast in-memory map/trie insert (never during I/O).
#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "lexicon.hpp"
#include "query_engine.hpp"
#include "trie.hpp"

namespace dsa {

struct IngestDoc {
    std::string title;
    std::string body;
    std::vector<std::string> tags;
    std::int32_t score = 0;
    std::uint32_t views = 0;
    std::uint32_t timestamp = 0;
    std::uint8_t src_flag = 0;  // 0 = gaming, 1 = nust
};

struct DeltaDoc {
    std::uint32_t doc_id = 0;
    std::string title;
    std::string body;
    std::vector<std::string> tags;
    std::int32_t score = 0;
    std::uint32_t views = 0;
    std::uint32_t timestamp = 0;
    std::uint32_t doc_len = 0;
    std::uint8_t src_flag = 0;
};

struct DeltaPosting {
    std::uint32_t doc_id;
    std::uint32_t tf;
};

class DeltaIndex {
public:
    explicit DeltaIndex(std::uint32_t base_doc_count = 0,
                        std::filesystem::path log_path = {});

    // Populate the autocomplete trie from the on-disk lexicon at startup.
    void seed_trie(const LexiconMap& lex);

    // Replay previously ingested documents from delta_docs.jsonl at startup.
    std::size_t load_persisted();

    // Thread-safe prefix autocomplete (shared_lock).
    std::vector<std::string> suggest(const std::string& prefix,
                                     std::size_t k = 5) const;

    // Tokenizes outside the lock, then inserts doc + postings + trie terms
    // under a brief unique_lock. Returns the assigned doc_id.
    std::uint32_t ingest(IngestDoc doc);

    // AND-query over in-memory delta postings (shared_lock).
    std::vector<DocResult> query_and(const std::vector<std::string>& terms) const;

    // Lookup a delta-indexed document by doc_id (shared_lock).
    std::optional<DeltaDoc> get_doc(std::uint32_t doc_id) const;

    std::uint32_t base_doc_count() const { return base_doc_count_; }
    std::size_t trie_word_count() const;

private:
    mutable std::shared_mutex mu_;
    std::mutex disk_mu_;  // serializes delta_docs.jsonl appends outside mu_
    std::uint32_t base_doc_count_ = 0;
    std::uint32_t next_doc_id_ = 0;
    std::filesystem::path log_path_;
    std::vector<DeltaDoc> docs_;
    std::unordered_map<std::string, std::vector<DeltaPosting>> postings_;
    std::unordered_set<std::string> known_words_;
    Trie trie_;

    std::uint32_t index_in_memory(
        DeltaDoc doc,
        const std::unordered_map<std::string, std::uint32_t>& tf_map);
};

}  // namespace dsa
