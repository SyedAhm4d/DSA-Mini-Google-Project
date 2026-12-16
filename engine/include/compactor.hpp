// compactor.hpp — merges live-ingested (delta) documents into the permanent
// on-disk index, so the delta index in RAM stays small.
//
// Crash safety (the whole idea in four steps):
//   1. compaction.journal records the current sizes of the append-only files.
//   2. Documents are appended; changed barrels, lexicon and stats are written
//      next to the originals as "*.new". Searches still use the old files.
//   3. Renaming compaction.journal -> compaction.commit is the commit point:
//      one atomic step decides between "never happened" and "happened".
//   4. "*.new" files replace the originals.
// recover_index() runs at startup: a leftover journal is undone, a leftover
// commit is finished. Either way no document is lost or indexed twice.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

#include "delta_index.hpp"
#include "query_engine.hpp"

namespace dsa {

using TagMap = std::unordered_map<std::uint32_t, std::vector<std::string>>;

// Undo or finish a compaction that was interrupted. Call before Engine loads.
void recover_index(const std::filesystem::path& dir);

// Steps 1-2. `docs` must continue the index's doc_ids without gaps. Reads the
// engine but does not change it; on error it undoes its own files and throws.
IndexUpdate prepare_compaction(const Engine& engine,
                               const std::vector<DeltaDoc>& docs);

// Step 3.
void commit_compaction(const std::filesystem::path& dir);

// Step 4. No search may be running: file offsets change here.
void finish_compaction(const std::filesystem::path& dir);

// docs_meta.bin has no room for tags, so compacted uploads keep theirs in
// ingested_docs.jsonl. Returns doc_id -> tags.
TagMap load_ingested_tags(const std::filesystem::path& dir);

}  // namespace dsa
