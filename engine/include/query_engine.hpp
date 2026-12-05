// query_engine.hpp — reusable query engine over the on-disk index.
// Owns: lexicon map, barrel layout detection, selective segment reads,
// galloping AND-intersection, and soft-term (expansion) union merging.
// Used by the `query` CLI now and by `server_main` later — main() code
// only parses args and prints.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "index_files.hpp"
#include "lexicon.hpp"

namespace dsa {

// One candidate document in a query result.
struct DocResult {
    std::uint32_t doc_id;
    std::uint32_t tf_sum;   // crude score today; Alisha's ranker replaces
    bool hard;              // true = matched ALL required terms;
                            // false = reached via soft/expansion terms only
};

// One term whose segment was read to answer the query.
struct LoadedTerm {
    std::string word;
    std::string file;        // barrel/monolith filename it was read from
    std::uint32_t word_id;
    std::uint32_t df;
    std::uint64_t offset;
    std::uint32_t seg_len;
    double read_ms;
};

// What the engine touched to answer one query — the barrels evidence
// plus everything the CLI needs to print a report.
struct QueryReport {
    std::vector<DocResult> docs;
    std::uint64_t bytes_read = 0;      // segment bytes actually read
    std::uint64_t index_bytes = 0;     // total inverted-index size on disk
    std::uint32_t files_touched = 0;   // distinct barrel/monolith files opened
    double read_ms = 0.0;              // total segment-read time
    std::vector<LoadedTerm> loaded;    // terms actually read from disk
    std::vector<std::string> missing;  // terms not in lexicon
};

class Engine {
public:
    // Loads lexicon.bin and detects the on-disk layout (barrels/ vs
    // monolithic inverted.bin). No barrel data is read here.
    explicit Engine(const std::filesystem::path& index_dir);

    // hard terms: AND semantics (doc must contain every term).
    // soft terms: optional union — they add candidates marked hard=false
    // and boost tf_sum on docs that already qualify via hard terms.
    // A query with only soft terms is a plain OR.
    QueryReport query(const std::vector<std::string>& hard_terms,
                      const std::vector<std::string>& soft_terms = {});

    // Presentation helpers for callers that render results (CLI now,
    // /search later). Thin wrappers over the Contract-2 readers.
    DocMeta doc_meta(std::uint32_t doc_id) const;
    std::string doc_text(const DocMeta& m) const;

    // Corpus stats for ranking (Contract 2 §2g). nullptr on pre-v0.2
    // indexes that predate stats.bin — callers treat it as "no stats".
    const StatsRec* stats() const { return has_stats_ ? &stats_ : nullptr; }

    const std::filesystem::path& dir() const { return dir_; }

private:
    std::filesystem::path dir_;
    LexiconMap lex_;
    std::uint64_t index_bytes_ = 0;
    bool monolithic_ = false;
    StatsRec stats_{};
    bool has_stats_ = false;

    std::filesystem::path segment_file(const LexiconEntry& e) const;
};

}  // namespace dsa
