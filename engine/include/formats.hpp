// formats.hpp — on-disk byte layouts for all index files.
// SINGLE SOURCE OF TRUTH in code for Contract 2 (docs/CONTRACTS.md).
// Any change here = contract version bump + team notification.
#pragma once

#include <cstdint>
#include <ostream>
#include <type_traits>

namespace dsa {

// ── File headers ──────────────────────────────────────────────────────
// Every file starts with FileHeader{magic, version, payload_count}.
// magic identifies the file type; version bumps on layout changes.

constexpr std::uint32_t kFormatVersion = 1;

// Little-endian 4-char tag packed into u32 ("DSAL" -> 'D'|'S'<<8|'A'<<16|'L'<<24)
constexpr std::uint32_t tag4(char a, char b, char c, char d) {
    return static_cast<std::uint32_t>(a)        |
           static_cast<std::uint32_t>(b) << 8   |
           static_cast<std::uint32_t>(c) << 16  |
           static_cast<std::uint32_t>(d) << 24;
}

constexpr std::uint32_t kMagicLexicon = tag4('D', 'S', 'A', 'L');
constexpr std::uint32_t kMagicForward = tag4('D', 'S', 'A', 'F');
constexpr std::uint32_t kMagicBarrel  = tag4('D', 'S', 'A', 'B');
constexpr std::uint32_t kMagicMeta    = tag4('D', 'S', 'A', 'M');
constexpr std::uint32_t kMagicText    = tag4('D', 'S', 'A', 'T');
constexpr std::uint32_t kMagicGlove   = tag4('D', 'S', 'A', 'G');
constexpr std::uint32_t kMagicStats   = tag4('D', 'S', 'A', 'S');

struct FileHeader {
    std::uint32_t magic;
    std::uint32_t version;
    std::uint32_t payload_count;  // entries in lexicon.bin / docs in the rest
};
static_assert(sizeof(FileHeader) == 12, "FileHeader must be 12 bytes");

// ── docs_meta.bin — fixed 32-byte records, doc i at offset 12 + i*32 ────
struct DocMeta {
    std::uint32_t doc_id;
    std::uint32_t text_off;    // byte offset of "title\nbody" in docs_text.bin
    std::uint32_t text_len;    // byte length of that blob
    std::int32_t  score;
    std::uint32_t views;
    std::uint32_t timestamp;   // unix epoch seconds
    std::uint32_t doc_len;     // token count, for BM25 length normalization
    std::uint8_t  src_flag;    // 0 = gaming, 1 = nust
    std::uint8_t  flags;       // kDocIngested or 0
    std::uint8_t  _pad[2] = {0, 0};
};
constexpr std::uint8_t kDocIngested = 1;  // uploaded via /ingest, then compacted
static_assert(sizeof(DocMeta) == 32, "DocMeta must be exactly 32 bytes");

// ── Posting — one term's occurrence record inside a barrel segment ──────
// On disk: {doc_id u32, tf u16, pos_count u16, positions u32[pos_count]}
struct PostingDisk {
    std::uint32_t doc_id;
    std::uint16_t tf;
    std::uint16_t pos_count;
    // positions follow inline (pos_count × u32) — not part of the struct
};
static_assert(sizeof(PostingDisk) == 8, "PostingDisk header must be 8 bytes");

// ── Barrel segment header ─────────────────────────────────────────────
// On disk: {word_id u32, posting_count u32, posting_count × PostingDisk+pos}
struct BarrelSegmentHeader {
    std::uint32_t word_id;
    std::uint32_t posting_count;
};
static_assert(sizeof(BarrelSegmentHeader) == 8);

// ── forward.bin record header ─────────────────────────────────────────
// On disk: {doc_id u32, term_count u32, term_count × {word_id u32, tf u16,
//           pos_count u16, positions u32[pos_count]}}
struct ForwardRecordHeader {
    std::uint32_t doc_id;
    std::uint32_t term_count;
};
static_assert(sizeof(ForwardRecordHeader) == 8);

// ── Lexicon entry — variable length ───────────────────────────────────
// On disk: {word_len u8, word bytes, word_id u32, df u32, barrel u8,
//           offset u64, seg_len u32}
struct LexiconEntry {
    std::uint32_t word_id;
    std::uint32_t df;
    std::uint8_t  barrel;      // word_id % 64
    std::uint64_t offset;      // byte offset of segment in its barrel file
    std::uint32_t seg_len;     // byte length of the segment
};

constexpr std::uint32_t kNumBarrels = 64;
constexpr std::uint32_t barrel_of(std::uint32_t word_id) {
    return word_id % kNumBarrels;
}

// ── stats.bin — one record after the 12-byte header (payload_count=1) ───
// Corpus-wide constants the BM25 ranker needs (Contract 2 §2g, v0.2).
// On disk the fields serialize in order as 20 bytes; the in-memory struct
// is padded, so read/write it FIELD-WISE (write_pod per field), never as
// a raw struct blob.
struct StatsRec {
    std::uint32_t doc_count;
    std::uint64_t total_tokens;
    double        avgdl;   // = total_tokens / doc_count
};

// ── Little-endian write helpers ───────────────────────────────────────
// x86/ARM Windows targets are little-endian, so a plain write of a
// fixed-width integer is already LE. The helpers exist so the intent is
// explicit and a single place can be audited for portability.

template <typename T>
inline void write_pod(std::ostream& os, const T& v) {
    static_assert(std::is_trivially_copyable_v<T>);
    os.write(reinterpret_cast<const char*>(&v), sizeof(T));
}

template <typename T>
inline void write_vec(std::ostream& os, const T* data, std::size_t n) {
    static_assert(std::is_trivially_copyable_v<T>);
    os.write(reinterpret_cast<const char*>(data),
             static_cast<std::streamsize>(n * sizeof(T)));
}

}  // namespace dsa
