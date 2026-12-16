// compactor.cpp — see compactor.hpp for the crash-safety protocol.
#include "compactor.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <fstream>
#include <map>
#include <stdexcept>

#include "index_files.hpp"
#include "json.hpp"
#include "tokenizer.hpp"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace dsa {
namespace {

constexpr const char* kJournal = "compaction.journal";
constexpr const char* kCommit = "compaction.commit";

// Files that only ever grow: undoing an append = cutting back to the old size.
constexpr const char* kAppendFiles[] = {"docs_text.bin", "docs_meta.bin",
                                        "forward.bin", "ingested_docs.jsonl"};

// New postings of one word, in ascending doc_id order.
using NewPostings = std::vector<std::pair<std::uint32_t, TermRec>>;

// Forces a file (or, on Linux, a directory's renames) onto the physical disk.
// Without this a power cut could keep the commit but lose the data behind it.
void sync_path(const fs::path& p) {
#ifdef _WIN32
    if (fs::is_directory(p)) return;  // Windows cannot sync a directory
    const int fd = _wopen(p.c_str(), _O_RDWR | _O_BINARY);
    const bool ok = fd >= 0 && _commit(fd) == 0;
    if (fd >= 0) _close(fd);
#else
    const int fd = ::open(p.c_str(), O_RDONLY);
    const bool ok = fd >= 0 && ::fsync(fd) == 0;
    if (fd >= 0) ::close(fd);
#endif
    if (!ok) throw std::runtime_error("cannot sync " + p.string());
}

std::ofstream open_out(const fs::path& p, std::ios::openmode mode) {
    std::ofstream os(p, std::ios::binary | mode);
    if (!os) throw std::runtime_error("cannot write " + p.string());
    return os;
}

// A full disk only shows up as a failed stream, so check before trusting it.
void close_and_sync(std::ofstream& os, const fs::path& p) {
    os.close();
    if (!os) throw std::runtime_error("write failed: " + p.string());
    sync_path(p);
}

fs::path new_name(const fs::path& p) { return fs::path(p).concat(".new"); }

std::vector<fs::path> find_new_files(const fs::path& dir) {
    std::vector<fs::path> found;
    for (const fs::path& d : {dir, dir / "barrels"}) {
        if (!fs::is_directory(d)) continue;
        for (const auto& f : fs::directory_iterator(d))
            if (f.path().extension() == ".new") found.push_back(f.path());
    }
    return found;
}

void write_journal(const fs::path& dir) {
    nlohmann::json sizes;
    for (const char* name : kAppendFiles)
        sizes[name] = fs::exists(dir / name) ? fs::file_size(dir / name) : 0;
    // Written under a temporary name first: a half-written journal must never
    // be mistaken for a real one.
    const fs::path tmp = dir / "compaction.journal.new";
    std::ofstream os = open_out(tmp, std::ios::trunc);
    os << sizes.dump();
    close_and_sync(os, tmp);
    fs::rename(tmp, dir / kJournal);
    sync_path(dir);
}

void undo_compaction(const fs::path& dir) {
    for (const fs::path& p : find_new_files(dir)) fs::remove(p);
    if (!fs::exists(dir / kJournal)) return;

    nlohmann::json sizes;
    {
        std::ifstream in(dir / kJournal);
        sizes = nlohmann::json::parse(in);
    }
    for (const char* name : kAppendFiles)
        if (fs::exists(dir / name))
            fs::resize_file(dir / name, sizes.at(name).get<std::uint64_t>());
    fs::remove(dir / kJournal);
}

// Tokenizes the new documents exactly like the indexer does and appends them
// to the document files. Unknown words get the next free word_id.
std::map<std::uint32_t, NewPostings> append_documents(
    const fs::path& dir, const LexiconMap& lex,
    const std::vector<DeltaDoc>& docs, IndexUpdate& up) {
    std::ofstream text = open_out(dir / "docs_text.bin", std::ios::app);
    std::ofstream meta = open_out(dir / "docs_meta.bin", std::ios::app);
    std::ofstream fwd = open_out(dir / "forward.bin", std::ios::app);
    std::ofstream archive = open_out(dir / "ingested_docs.jsonl", std::ios::app);
    std::uint64_t text_off =
        fs::file_size(dir / "docs_text.bin") - sizeof(FileHeader);

    std::unordered_map<std::string, std::uint32_t> new_ids;
    std::map<std::uint32_t, NewPostings> postings;

    for (const DeltaDoc& d : docs) {
        const std::string blob = d.title + "\n" + d.body;
        if (text_off + blob.size() > 0xFFFFFFFFull)
            throw std::runtime_error("docs_text.bin would exceed 4 GB");

        const std::vector<std::string> tokens = tokenize(blob);
        std::map<std::uint32_t, TermRec> terms;  // sorted by word_id
        for (std::uint32_t pos = 0; pos < tokens.size(); ++pos) {
            const std::string& w = tokens[pos];
            std::uint32_t id = 0;
            if (auto it = lex.by_word.find(w); it != lex.by_word.end()) {
                id = it->second.word_id;
            } else {
                const auto next = static_cast<std::uint32_t>(
                    lex.by_word.size() + up.new_words.size());
                const auto [slot, inserted] = new_ids.try_emplace(w, next);
                if (inserted) up.new_words.push_back(w);
                id = slot->second;
            }
            TermRec& t = terms[id];
            t.word_id = id;
            if (t.positions.size() < 0xFFFF) t.positions.push_back(pos);  // u16 tf
        }

        DocMeta m{};
        m.doc_id = d.doc_id;
        m.text_off = static_cast<std::uint32_t>(text_off);
        m.text_len = static_cast<std::uint32_t>(blob.size());
        m.score = d.score;
        m.views = d.views;
        m.timestamp = d.timestamp;
        m.doc_len = static_cast<std::uint32_t>(tokens.size());
        m.src_flag = d.src_flag;
        m.flags = kDocIngested;
        write_pod(meta, m);
        up.metas.push_back(m);

        text.write(blob.data(), static_cast<std::streamsize>(blob.size()));
        text_off += blob.size();

        write_pod(fwd, ForwardRecordHeader{
                           d.doc_id, static_cast<std::uint32_t>(terms.size())});
        for (auto& [id, t] : terms) {
            const auto tf = static_cast<std::uint16_t>(t.positions.size());
            write_pod(fwd, id);
            write_pod(fwd, tf);
            write_pod(fwd, tf);  // pos_count == tf
            write_vec(fwd, t.positions.data(), tf);
            postings[id].emplace_back(d.doc_id, std::move(t));
        }

        archive << delta_record(d).dump(
                       -1, ' ', false, nlohmann::json::error_handler_t::replace)
                << '\n';

        ++up.stats.doc_count;
        up.stats.total_tokens += tokens.size();
    }
    up.stats.avgdl =
        static_cast<double>(up.stats.total_tokens) / up.stats.doc_count;

    close_and_sync(text, dir / "docs_text.bin");
    close_and_sync(meta, dir / "docs_meta.bin");
    close_and_sync(fwd, dir / "forward.bin");
    close_and_sync(archive, dir / "ingested_docs.jsonl");
    return postings;
}

// Copies one barrel to "<barrel>.new", extending the words that gained
// postings. New doc_ids are larger than all old ones, so appending them keeps
// each list sorted. Only one segment is in RAM at a time, never the barrel.
void rewrite_barrel(const fs::path& path, const std::vector<std::uint32_t>& ids,
                    const std::map<std::uint32_t, NewPostings>& postings,
                    std::vector<LexiconEntry>& entries) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path.string());
    read_header(in, kMagicBarrel, "barrel");

    std::ofstream out = open_out(new_name(path), std::ios::trunc);
    write_pod(out, FileHeader{kMagicBarrel, kFormatVersion,
                              static_cast<std::uint32_t>(ids.size())});
    std::uint64_t offset = sizeof(FileHeader);
    std::vector<char> old;

    for (const std::uint32_t id : ids) {
        LexiconEntry& e = entries[id];
        old.clear();
        if (e.df > 0) {  // df == 0 marks a brand-new word: nothing to copy
            old.resize(e.seg_len);
            in.seekg(static_cast<std::streamoff>(e.offset));
            in.read(old.data(), static_cast<std::streamsize>(old.size()));
            if (!in) throw std::runtime_error("truncated " + path.string());
        }

        const auto added = postings.find(id);
        if (added != postings.end())
            e.df += static_cast<std::uint32_t>(added->second.size());

        std::uint64_t len = sizeof(BarrelSegmentHeader);
        write_pod(out, BarrelSegmentHeader{id, e.df});
        if (!old.empty()) {
            const std::size_t body = old.size() - sizeof(BarrelSegmentHeader);
            write_vec(out, old.data() + sizeof(BarrelSegmentHeader), body);
            len += body;
        }
        if (added != postings.end()) {
            for (const auto& [doc_id, t] : added->second) {
                const auto tf = static_cast<std::uint16_t>(t.positions.size());
                write_pod(out, PostingDisk{doc_id, tf, tf});
                write_vec(out, t.positions.data(), tf);
                len += sizeof(PostingDisk) + std::uint64_t(tf) * 4;
            }
        }
        e.offset = offset;
        e.seg_len = static_cast<std::uint32_t>(len);
        offset += len;
    }
    close_and_sync(out, new_name(path));
}

void write_lexicon(const fs::path& path,
                   const std::vector<const std::string*>& words,
                   const std::vector<LexiconEntry>& entries) {
    std::ofstream os = open_out(path, std::ios::trunc);
    write_pod(os, FileHeader{kMagicLexicon, kFormatVersion,
                             static_cast<std::uint32_t>(entries.size())});
    for (const LexiconEntry& e : entries) {
        const std::string& w = *words[e.word_id];
        write_pod(os, static_cast<std::uint8_t>(w.size()));
        write_vec(os, w.data(), w.size());
        write_pod(os, e.word_id);
        write_pod(os, e.df);
        write_pod(os, e.barrel);
        write_pod(os, e.offset);
        write_pod(os, e.seg_len);
    }
    close_and_sync(os, path);
}

void write_stats(const fs::path& path, const StatsRec& s) {
    std::ofstream os = open_out(path, std::ios::trunc);
    write_pod(os, FileHeader{kMagicStats, kFormatVersion, 1});
    write_pod(os, s.doc_count);
    write_pod(os, s.total_tokens);
    write_pod(os, s.avgdl);
    close_and_sync(os, path);
}

void write_new_files(const Engine& engine, const std::vector<DeltaDoc>& docs,
                     IndexUpdate& up) {
    const fs::path& dir = engine.dir();
    const LexiconMap& lex = engine.lexicon();
    const auto postings = append_documents(dir, lex, docs, up);

    // Word and entry tables indexed by word_id: old words, then new ones.
    const std::uint32_t n_files = engine.barrel_count();
    const std::size_t total = lex.by_word.size() + up.new_words.size();
    std::vector<const std::string*> words(total);
    up.entries.resize(total);
    for (const auto& [w, e] : lex.by_word) {
        words.at(e.word_id) = &w;
        up.entries.at(e.word_id) = e;
    }
    for (std::size_t i = 0; i < up.new_words.size(); ++i) {
        const auto id = static_cast<std::uint32_t>(lex.by_word.size() + i);
        words[id] = &up.new_words[i];
        up.entries[id] =
            LexiconEntry{id, 0, static_cast<std::uint8_t>(id % n_files), 0, 0};
    }

    std::vector<std::vector<std::uint32_t>> ids_in(n_files);
    for (const LexiconEntry& e : up.entries) ids_in.at(e.barrel).push_back(e.word_id);
    std::vector<bool> changed(n_files, false);
    for (const auto& [id, list] : postings) changed[up.entries[id].barrel] = true;

    for (std::uint32_t b = 0; b < n_files; ++b)
        if (changed[b])
            rewrite_barrel(engine.barrel_path(b), ids_in[b], postings, up.entries);

    write_lexicon(new_name(dir / "lexicon.bin"), words, up.entries);
    write_stats(new_name(dir / "stats.bin"), up.stats);
}

// docs_* and forward.bin carry the document count in their header.
void patch_doc_count(const fs::path& path, std::uint32_t count) {
    std::fstream f(path, std::ios::binary | std::ios::in | std::ios::out);
    f.seekp(offsetof(FileHeader, payload_count));
    write_pod(f, count);
    f.close();
    if (!f) throw std::runtime_error("cannot update header of " + path.string());
    sync_path(path);
}

}  // namespace

IndexUpdate prepare_compaction(const Engine& engine,
                               const std::vector<DeltaDoc>& docs) {
    if (docs.empty() || !engine.stats())
        throw std::runtime_error("compaction needs documents and stats.bin");
    for (std::size_t i = 0; i < docs.size(); ++i)
        if (docs[i].doc_id != engine.stats()->doc_count + i)
            throw std::runtime_error("compaction: doc_ids are not consecutive");

    IndexUpdate up;
    up.stats = *engine.stats();
    write_journal(engine.dir());
    try {
        write_new_files(engine, docs, up);
    } catch (...) {
        undo_compaction(engine.dir());
        throw;
    }
    return up;
}

void commit_compaction(const fs::path& dir) {
    if (fs::is_directory(dir / "barrels")) sync_path(dir / "barrels");
    sync_path(dir);
    fs::rename(dir / kJournal, dir / kCommit);
    sync_path(dir);
}

void finish_compaction(const fs::path& dir) {
    for (const fs::path& p : find_new_files(dir))
        fs::rename(p, fs::path(p).replace_extension());  // drops ".new"

    std::ifstream sf(dir / "stats.bin", std::ios::binary);
    read_header(sf, kMagicStats, "stats");
    std::uint32_t doc_count = 0;
    sf.read(reinterpret_cast<char*>(&doc_count), sizeof(doc_count));
    if (!sf) throw std::runtime_error("stats.bin: truncated record");
    for (const char* name : {"docs_text.bin", "docs_meta.bin", "forward.bin"})
        patch_doc_count(dir / name, doc_count);

    if (fs::is_directory(dir / "barrels")) sync_path(dir / "barrels");
    sync_path(dir);
    fs::remove(dir / kCommit);
}

void recover_index(const fs::path& dir) {
    if (fs::exists(dir / kCommit)) {
        finish_compaction(dir);
    } else {
        undo_compaction(dir);
    }
}

TagMap load_ingested_tags(const fs::path& dir) {
    TagMap tags;
    std::ifstream in(dir / "ingested_docs.jsonl");
    std::string line;
    while (std::getline(in, line)) {
        const auto j = nlohmann::json::parse(line, nullptr, false);
        if (!j.is_object() || !j.contains("doc_id") || !j.contains("tags")) continue;
        tags[j["doc_id"].get<std::uint32_t>()] =
            j["tags"].get<std::vector<std::string>>();
    }
    return tags;
}

}  // namespace dsa
