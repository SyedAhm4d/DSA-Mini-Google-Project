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

#include "glove.hpp"
#include "index_files.hpp"
#include "lexicon.hpp"
#include "ranker.hpp"

namespace dsa {

// One candidate document in a query result.
struct DocResult {
    std::uint32_t doc_id;
    std::uint32_t tf_sum;   // evidence metric; ranking uses score
    bool hard;              // true = matched ALL required terms;
                            // false = reached via soft/expansion terms only
    double score = 0.0;     // dsa_rank_doc output; 0 when stats.bin absent
    std::vector<TermStat> hits;  // per-term tf/df for this doc — feeds ranker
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
    // (query term, GloVe expansion) pairs actually used — Contract 3 shape.
    std::vector<std::pair<std::string, std::string>> expanded;
};

// In-memory result of a compaction: everything Engine must change to match
// the rewritten index files.
struct IndexUpdate {
    std::vector<DocMeta> metas;           // the added documents
    std::vector<LexiconEntry> entries;    // every word's entry, by word_id
    std::vector<std::string> new_words;   // words that were not in the lexicon
    StatsRec stats{};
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
    // expand = false skips the GloVe expansion for this query only.
    QueryReport query(const std::vector<std::string>& hard_terms,
                      const std::vector<std::string>& soft_terms = {},
                      bool expand = true);

    // Presentation helpers for callers that render results (CLI now,
    // /search later). Thin wrappers over the Contract-2 readers.
    DocMeta doc_meta(std::uint32_t doc_id) const;
    std::string doc_text(const DocMeta& m) const;

    // Corpus stats for ranking (Contract 2 §2g). nullptr on pre-v0.2
    // indexes that predate stats.bin — callers treat it as "no stats".
    const StatsRec* stats() const { return has_stats_ ? &stats_ : nullptr; }

    // Optional GloVe expansion: when set (and stats.bin is present), query()
    // expands each hard term via expand_term() and unions the extras in as
    // soft terms, recording the pairs in QueryReport::expanded. The Glove
    // object must outlive the Engine.
    void set_glove(const Glove* g) { glove_ = g; }

    const std::filesystem::path& dir() const { return dir_; }

    // ── Compaction support ────────────────────────────────────────────
    const LexiconMap& lexicon() const { return lex_; }
    std::uint32_t barrel_count() const { return barrel_count_; }
    std::filesystem::path barrel_path(std::uint32_t barrel) const;
    // Switches to the compacted index. No query may run at the same time.
    void apply_update(IndexUpdate update);

private:
    std::filesystem::path dir_;
    LexiconMap lex_;
    std::uint64_t index_bytes_ = 0;
    bool monolithic_ = false;
    std::uint32_t barrel_count_ = 0;
    StatsRec stats_{};
    bool has_stats_ = false;
    const Glove* glove_ = nullptr;
    std::vector<DocMeta> metas_;   // docs_meta.bin preloaded (~3 MB for 103K docs)

    void measure_barrels();
};

}  // namespace dsa
