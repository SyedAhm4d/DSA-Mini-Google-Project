#include "index_files.hpp"

#include <cstring>
#include <stdexcept>

namespace dsa {

// ── DocStoreWriter ────────────────────────────────────────────────────

DocStoreWriter::DocStoreWriter(const std::filesystem::path& out_dir) {
    std::filesystem::create_directories(out_dir);
    auto open = [&](const char* name) {
        std::ofstream os(out_dir / name,
                         std::ios::binary | std::ios::trunc);
        if (!os) throw std::runtime_error(std::string("cannot open ") + name);
        return os;
    };
    fwd_  = open("forward.bin");
    meta_ = open("docs_meta.bin");
    text_ = open("docs_text.bin");

    // Placeholder headers; payload_count backpatched in finalize().
    write_pod(fwd_,  FileHeader{kMagicForward, kFormatVersion, 0});
    write_pod(meta_, FileHeader{kMagicMeta,    kFormatVersion, 0});
    write_pod(text_, FileHeader{kMagicText,    kFormatVersion, 0});
}

DocStoreWriter::~DocStoreWriter() {
    try { finalize(); } catch (...) {}
}

void DocStoreWriter::patch_count(std::ofstream& os) {
    os.seekp(offsetof(FileHeader, payload_count));
    write_pod(os, doc_count_);
    os.flush();
}

void DocStoreWriter::finalize() {
    if (finalized_) return;
    patch_count(fwd_);
    patch_count(meta_);
    patch_count(text_);
    finalized_ = true;
}

void DocStoreWriter::write_doc(std::uint32_t doc_id, const DocInput& d,
                               const std::vector<TermRec>& terms) {
    if (doc_id != doc_count_)
        throw std::runtime_error("doc ids must be dense/sequential");

    // docs_text.bin: "title\nbody" blob.
    const std::uint64_t off = text_off_;
    text_.write(d.title.data(), static_cast<std::streamsize>(d.title.size()));
    text_.put('\n');
    text_.write(d.body.data(), static_cast<std::streamsize>(d.body.size()));
    const std::uint64_t len =
        d.title.size() + 1 + d.body.size();
    text_off_ += len;

    // docs_meta.bin: fixed 32-byte record.
    DocMeta m{};
    m.doc_id    = doc_id;
    m.text_off  = static_cast<std::uint32_t>(off);
    m.text_len  = static_cast<std::uint32_t>(len);
    m.score     = d.score;
    m.views     = d.views;
    m.timestamp = d.timestamp;
    m.doc_len   = d.doc_len;
    m.src_flag  = d.src_flag;
    write_pod(meta_, m);

    // forward.bin: record header + term entries (positions inline).
    write_pod(fwd_, ForwardRecordHeader{doc_id,
                static_cast<std::uint32_t>(terms.size())});
    for (const TermRec& t : terms) {
        write_pod(fwd_, t.word_id);
        const std::uint16_t tf  = static_cast<std::uint16_t>(t.positions.size());
        const std::uint16_t npc = static_cast<std::uint16_t>(t.positions.size());
        write_pod(fwd_, tf);
        write_pod(fwd_, npc);
        if (npc) write_vec(fwd_, t.positions.data(), npc);
    }

    ++doc_count_;
}

// ── BarrelWriter ──────────────────────────────────────────────────────

BarrelWriter::BarrelWriter(const std::filesystem::path& out_dir,
                           std::uint32_t n_barrels) {
    if (n_barrels == 0 || n_barrels > kNumBarrels)
        throw std::runtime_error("n_barrels must be in [1, 64]");
    n_barrels_ = n_barrels;
    files_.reserve(n_barrels_);
    seg_counts_.assign(n_barrels_, 0);

    if (n_barrels_ == 1) {
        // Monolithic mode: the whole inverted index is one file.
        std::ofstream os(out_dir / "inverted.bin",
                         std::ios::binary | std::ios::trunc);
        if (!os) throw std::runtime_error("cannot open inverted.bin");
        write_pod(os, FileHeader{kMagicBarrel, kFormatVersion, 0});
        files_.push_back(std::move(os));
        return;
    }

    const std::filesystem::path barrels_dir = out_dir / "barrels";
    std::filesystem::create_directories(barrels_dir);
    for (std::uint32_t i = 0; i < n_barrels_; ++i) {
        char name[32];
        std::snprintf(name, sizeof(name), "barrel_%03u.bin", i);
        std::ofstream os(barrels_dir / name,
                         std::ios::binary | std::ios::trunc);
        if (!os) throw std::runtime_error(std::string("cannot open ") + name);
        write_pod(os, FileHeader{kMagicBarrel, kFormatVersion, 0});
        files_.push_back(std::move(os));
    }
}

BarrelWriter::~BarrelWriter() {
    try { finalize(); } catch (...) {}
}

BarrelWriter::SegRef
BarrelWriter::write_segment(std::uint32_t word_id,
                            const BuildPosting* postings, std::uint32_t n,
                            const std::uint32_t* all_positions) {
    const std::uint32_t b = word_id % n_barrels_;
    std::ofstream& os = files_[b];

    const std::uint64_t offset =
        static_cast<std::uint64_t>(os.tellp());
    write_pod(os, BarrelSegmentHeader{word_id, n});

    std::uint64_t len = sizeof(BarrelSegmentHeader);
    for (std::uint32_t i = 0; i < n; ++i) {
        const BuildPosting& p = postings[i];
        const std::uint16_t npc = static_cast<std::uint16_t>(p.pos_count);
        write_pod(os, p.doc_id);
        write_pod(os, npc);   // tf == pos_count
        write_pod(os, npc);   // pos_count
        if (npc)
            write_vec(os, all_positions + p.pos_off, npc);
        len += 8 + std::uint64_t(npc) * 4;
    }

    ++seg_counts_[b];
    return SegRef{offset, static_cast<std::uint32_t>(len)};
}

void BarrelWriter::finalize() {
    if (finalized_) return;
    for (std::uint32_t i = 0; i < n_barrels_; ++i) {
        files_[i].seekp(offsetof(FileHeader, payload_count));
        write_pod(files_[i], seg_counts_[i]);
        files_[i].flush();
    }
    finalized_ = true;
}

// ── Read path ─────────────────────────────────────────────────────────

FileHeader read_header(std::istream& is, std::uint32_t expected_magic,
                       const char* what) {
    FileHeader h{};
    is.read(reinterpret_cast<char*>(&h), sizeof(h));
    if (!is) throw std::runtime_error(std::string(what) + ": truncated header");
    if (h.magic != expected_magic)
        throw std::runtime_error(std::string(what) + ": bad magic");
    if (h.version > kFormatVersion)
        throw std::runtime_error(std::string(what) + ": newer format version");
    return h;
}

std::vector<Posting> read_segment(const std::filesystem::path& barrel_path,
                                  std::uint64_t offset, std::uint32_t seg_len,
                                  std::uint32_t* out_word_id) {
    std::ifstream is(barrel_path, std::ios::binary);
    if (!is) throw std::runtime_error("cannot open " + barrel_path.string());
    read_header(is, kMagicBarrel, "barrel");

    is.seekg(static_cast<std::streamoff>(offset));
    BarrelSegmentHeader sh{};
    is.read(reinterpret_cast<char*>(&sh), sizeof(sh));
    if (!is) throw std::runtime_error("segment: truncated header");

    std::vector<Posting> out;
    out.reserve(sh.posting_count);
    std::uint64_t consumed = sizeof(sh);
    for (std::uint32_t i = 0; i < sh.posting_count; ++i) {
        Posting p{};
        std::uint16_t npc = 0;
        is.read(reinterpret_cast<char*>(&p.doc_id), 4);
        is.read(reinterpret_cast<char*>(&p.tf), 2);
        is.read(reinterpret_cast<char*>(&npc), 2);
        p.positions.resize(npc);
        if (npc) is.read(reinterpret_cast<char*>(p.positions.data()), npc * 4);
        if (!is) throw std::runtime_error("segment: truncated postings");
        consumed += 8 + std::uint64_t(npc) * 4;
        out.push_back(std::move(p));
    }
    if (consumed > seg_len)
        throw std::runtime_error("segment: overran declared length");
    if (out_word_id) *out_word_id = sh.word_id;
    return out;
}

std::vector<Posting> read_postings(const std::filesystem::path& barrel_path,
                                   std::uint64_t offset, std::uint32_t seg_len) {
    std::ifstream is(barrel_path, std::ios::binary);
    if (!is) throw std::runtime_error("cannot open " + barrel_path.string());
    read_header(is, kMagicBarrel, "barrel");

    // One read for this word's segment (never the whole barrel).
    std::vector<char> buf(seg_len);
    is.seekg(static_cast<std::streamoff>(offset));
    is.read(buf.data(), static_cast<std::streamsize>(buf.size()));
    BarrelSegmentHeader sh{};
    if (!is || buf.size() < sizeof(sh))
        throw std::runtime_error("segment: truncated");
    std::memcpy(&sh, buf.data(), sizeof(sh));

    std::vector<Posting> out;
    out.reserve(sh.posting_count);
    std::size_t at = sizeof(sh);
    for (std::uint32_t i = 0; i < sh.posting_count; ++i) {
        PostingDisk p{};
        if (buf.size() - at < sizeof(p))
            throw std::runtime_error("segment: truncated postings");
        std::memcpy(&p, buf.data() + at, sizeof(p));
        at += sizeof(p);
        const std::size_t positions_bytes = std::size_t(p.pos_count) * 4;
        if (buf.size() - at < positions_bytes)
            throw std::runtime_error("segment: truncated postings");
        at += positions_bytes;  // jump over the positions
        out.push_back(Posting{p.doc_id, p.tf, {}});
    }
    return out;
}

DocMeta read_doc_meta(const std::filesystem::path& meta_path,
                      std::uint32_t doc_id) {
    std::ifstream is(meta_path, std::ios::binary);
    if (!is) throw std::runtime_error("cannot open " + meta_path.string());
    FileHeader h = read_header(is, kMagicMeta, "docs_meta");
    if (doc_id >= h.payload_count)
        throw std::runtime_error("doc_id out of range");

    DocMeta m{};
    is.seekg(sizeof(FileHeader) + std::uint64_t(doc_id) * sizeof(DocMeta));
    is.read(reinterpret_cast<char*>(&m), sizeof(m));
    if (!is) throw std::runtime_error("docs_meta: truncated record");
    return m;
}

std::string read_doc_text(const std::filesystem::path& text_path,
                          const DocMeta& meta) {
    std::ifstream is(text_path, std::ios::binary);
    if (!is) throw std::runtime_error("cannot open " + text_path.string());
    read_header(is, kMagicText, "docs_text");
    std::string buf(meta.text_len, '\0');
    is.seekg(sizeof(FileHeader) + meta.text_off);
    is.read(buf.data(), meta.text_len);
    if (!is) throw std::runtime_error("docs_text: truncated blob");
    return buf;
}

}  // namespace dsa
