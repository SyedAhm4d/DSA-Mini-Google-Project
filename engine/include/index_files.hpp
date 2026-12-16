// index_files.hpp — streaming writers + readers for the binary index files.
// Byte layouts are Contract 2 (docs/CONTRACTS.md) via formats.hpp.
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <vector>

#include "formats.hpp"

namespace dsa {

// ── Shared term/posting records ───────────────────────────────────────

// One term inside a document (forward index + doc-term map).
struct TermRec {
    std::uint32_t word_id;
    std::vector<std::uint32_t> positions;  // ascending token positions
};

// Compact build-time posting: positions live in a shared flat array,
// this just points into it. 16 bytes, sortable by (word_id, doc_id).
struct BuildPosting {
    std::uint32_t word_id;
    std::uint32_t doc_id;
    std::uint32_t pos_off;    // index into the shared positions array
    std::uint32_t pos_count;  // == tf
};
static_assert(sizeof(BuildPosting) == 16);

// Decoded posting (inspect tool / query engine read path).
struct Posting {
    std::uint32_t doc_id;
    std::uint16_t tf;
    std::vector<std::uint32_t> positions;
};

// ── DocStoreWriter — forward.bin + docs_meta.bin + docs_text.bin ──────
// Streams all three files as documents arrive. payload_count in each
// header is backpatched on finalize().

struct DocInput {
    std::uint8_t  src_flag;   // 0 gaming, 1 nust
    std::int32_t  score;
    std::uint32_t views;
    std::uint32_t timestamp;
    std::uint32_t doc_len;    // token count
    std::string_view title;
    std::string_view body;
};

class DocStoreWriter {
public:
    explicit DocStoreWriter(const std::filesystem::path& out_dir);
    ~DocStoreWriter();

    // Appends text blob, 32-byte meta record, and forward record for doc
    // `doc_id` (must equal internal counter — dense ids keep the
    // meta index arithmetic valid).
    void write_doc(std::uint32_t doc_id, const DocInput& d,
                   const std::vector<TermRec>& terms);

    void finalize();  // backpatch headers; idempotent, called by dtor

private:
    std::ofstream fwd_, meta_, text_;
    std::uint64_t text_off_ = 0;
    std::uint32_t doc_count_ = 0;
    bool finalized_ = false;

    void patch_count(std::ofstream& os);
};

// ── BarrelWriter — N partitioned inverted-index files ─────────────────
// Each write_segment appends one word's posting list and reports where
// it landed so the caller can fill the lexicon entry.
// n_barrels > 1: writes out_dir/barrels/barrel_%03u.bin (the 64-barrel mode).
// n_barrels == 1: writes a single out_dir/inverted.bin — the degenerate
// case; a monolithic inverted index IS a 1-barrel partition.

class BarrelWriter {
public:
    struct SegRef {
        std::uint64_t offset;
        std::uint32_t length;
    };

    BarrelWriter(const std::filesystem::path& out_dir,
                 std::uint32_t n_barrels = kNumBarrels);
    ~BarrelWriter();

    // postings must be ascending by doc_id (guaranteed by the sort).
    SegRef write_segment(std::uint32_t word_id,
                         const BuildPosting* postings, std::uint32_t n,
                         const std::uint32_t* all_positions);

    void finalize();  // backpatch segment counts into each header

private:
    std::vector<std::ofstream> files_;
    std::vector<std::uint32_t> seg_counts_;
    std::uint32_t n_barrels_ = kNumBarrels;
    bool finalized_ = false;
};

// ── Read path (inspect tool now, query engine later) ──────────────────

// Reads and validates a FileHeader; throws on bad magic or newer version.
FileHeader read_header(std::istream& is, std::uint32_t expected_magic,
                       const char* what);

// Seeks to (offset) in `barrel_path` and decodes exactly one segment:
// {word_id, posting_count, postings...} — returns postings sorted by doc_id.
std::vector<Posting> read_segment(const std::filesystem::path& barrel_path,
                                  std::uint64_t offset, std::uint32_t seg_len,
                                  std::uint32_t* out_word_id = nullptr);

// Same segment without the word positions (Posting::positions stays empty).
// Ranking only needs doc_id and tf; skipping positions avoids one small memory
// allocation per posting, which dominated the time for very common words.
std::vector<Posting> read_postings(const std::filesystem::path& barrel_path,
                                   std::uint64_t offset, std::uint32_t seg_len);

// Reads DocMeta for doc `doc_id` (array indexing — O(1)).
DocMeta read_doc_meta(const std::filesystem::path& meta_path,
                      std::uint32_t doc_id);

// Reads the title/body blob for a doc given its meta.
std::string read_doc_text(const std::filesystem::path& text_path,
                          const DocMeta& meta);

}  // namespace dsa
