// query_engine.cpp — see query_engine.hpp for the contract.
#include "query_engine.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace dsa {
namespace {

// One term resolved through the lexicon with its segment already read.
struct TermSeg {
    std::string word;
    LexiconEntry entry;
    std::vector<Posting> postings;
    double read_ms = 0.0;
};

// ── Galloping search ──────────────────────────────────────────────────
// First index >= lo where v[i].doc_id >= target (v.size() if none).
// Instead of binary-searching the whole list, we take exponentially
// growing steps from `lo` (probe +1, +2, +4, +8, ...) until we bracket
// the target, then lower_bound only that window. Because successive
// probes start from the previous cursor, a sparse candidate list skips
// a dense one in O(log gap) per step instead of O(log N) every time.
std::size_t gallop(const std::vector<Posting>& v, std::size_t lo,
                   std::uint32_t target) {
    if (lo >= v.size() || v[lo].doc_id >= target) return lo;
    std::size_t step = 1, hi = lo + 1;
    while (hi < v.size() && v[hi].doc_id < target) {
        lo = hi;
        hi += step;
        step <<= 1;
    }
    if (hi > v.size()) hi = v.size();
    return static_cast<std::size_t>(std::lower_bound(
        v.begin() + static_cast<std::ptrdiff_t>(lo + 1),
        v.begin() + static_cast<std::ptrdiff_t>(hi), target,
        [](const Posting& p, std::uint32_t id) { return p.doc_id < id; }) -
        v.begin());
}

// ── AND-intersection over loaded segments ─────────────────────────────
// The shortest posting list drives; every other list is gallop-probed
// from a forward-moving cursor (lists are doc_id-sorted on disk, so a
// cursor never needs to look back). When any list exhausts, no further
// candidate can match — early exit.
std::vector<DocResult> intersect_and(std::vector<TermSeg>& terms) {
    std::size_t shortest = 0;
    for (std::size_t i = 1; i < terms.size(); ++i)
        if (terms[i].postings.size() < terms[shortest].postings.size())
            shortest = i;

    std::vector<std::size_t> cursor(terms.size(), 0);
    std::vector<std::uint32_t> hit_tf(terms.size(), 0);
    std::vector<DocResult> out;
    for (const Posting& cand : terms[shortest].postings) {
        bool in_all = true;
        std::uint32_t tf_sum = cand.tf;
        hit_tf[shortest] = cand.tf;
        for (std::size_t i = 0; i < terms.size(); ++i) {
            if (i == shortest) continue;
            const std::vector<Posting>& v = terms[i].postings;
            std::size_t pos = gallop(v, cursor[i], cand.doc_id);
            cursor[i] = pos;
            if (pos == v.size()) return out;      // list exhausted: done
            if (v[pos].doc_id != cand.doc_id) { in_all = false; break; }
            tf_sum += v[pos].tf;
            hit_tf[i] = v[pos].tf;
        }
        if (in_all) {
            DocResult r{cand.doc_id, tf_sum, true, 0.0, {}};
            r.hits.reserve(terms.size());
            for (std::size_t i = 0; i < terms.size(); ++i)
                r.hits.push_back({terms[i].entry.word_id, hit_tf[i],
                                  terms[i].entry.df});
            out.push_back(std::move(r));
        }
    }
    return out;
}

}  // namespace

Engine::Engine(const fs::path& index_dir) : dir_(index_dir) {
    lex_ = LexiconMap::load((dir_ / "lexicon.bin").string());
    monolithic_ = fs::exists(dir_ / "inverted.bin");
    measure_barrels();

    // stats.bin (v0.2+): field-wise read — the on-disk record is 20 bytes
    // while the struct is padded in memory.
    if (fs::exists(dir_ / "stats.bin")) {
        std::ifstream sf(dir_ / "stats.bin", std::ios::binary);
        (void)read_header(sf, kMagicStats, "stats");
        sf.read(reinterpret_cast<char*>(&stats_.doc_count),    4);
        sf.read(reinterpret_cast<char*>(&stats_.total_tokens), 8);
        sf.read(reinterpret_cast<char*>(&stats_.avgdl),        8);
        has_stats_ = static_cast<bool>(sf);
    }

    // docs_meta.bin → RAM once (~3 MB for 103K docs). Ranking and per-doc
    // filters then cost an array index instead of an open+seek+read each.
    const fs::path meta_path = dir_ / "docs_meta.bin";
    if (fs::exists(meta_path)) {
        std::ifstream is(meta_path, std::ios::binary);
        const FileHeader h = read_header(is, kMagicMeta, "docs_meta");
        metas_.resize(h.payload_count);
        is.read(reinterpret_cast<char*>(metas_.data()),
                static_cast<std::streamsize>(metas_.size() * sizeof(DocMeta)));
    }
}

void Engine::measure_barrels() {
    if (monolithic_) {
        barrel_count_ = 1;
        index_bytes_ = fs::file_size(dir_ / "inverted.bin");
        return;
    }
    barrel_count_ = 0;
    index_bytes_ = 0;
    for (const auto& f : fs::directory_iterator(dir_ / "barrels")) {
        ++barrel_count_;
        index_bytes_ += f.file_size();
    }
}

void Engine::apply_update(IndexUpdate update) {
    // Entries are addressed by word_id, so existing words need no lookups.
    for (auto& [word, entry] : lex_.by_word) entry = update.entries[entry.word_id];
    for (std::string& w : update.new_words) {
        const LexiconEntry& e = update.entries[lex_.by_word.size()];
        lex_.by_word.emplace(std::move(w), e);
    }
    lex_.word_count = static_cast<std::uint32_t>(lex_.by_word.size());
    metas_.insert(metas_.end(), update.metas.begin(), update.metas.end());
    stats_ = update.stats;
    measure_barrels();
}

fs::path Engine::barrel_path(std::uint32_t barrel) const {
    if (monolithic_) return dir_ / "inverted.bin";
    char name[48];
    std::snprintf(name, sizeof(name), "barrel_%03u.bin", barrel);
    return dir_ / "barrels" / name;
}

DocMeta Engine::doc_meta(std::uint32_t doc_id) const {
    if (!metas_.empty()) {
        if (doc_id >= metas_.size())
            throw std::runtime_error("doc_id out of range");
        return metas_[doc_id];
    }
    return read_doc_meta(dir_ / "docs_meta.bin", doc_id);  // fallback
}

std::string Engine::doc_text(const DocMeta& m) const {
    return read_doc_text(dir_ / "docs_text.bin", m);
}

QueryReport Engine::query(const std::vector<std::string>& hard_terms,
                          const std::vector<std::string>& soft_terms,
                          bool expand) {
    QueryReport rep;
    rep.index_bytes = index_bytes_;

    // GloVe expansion (needs a Glove + stats.bin): each hard term may add
    // up to kMaxExpansions neighbours, unioned in as soft terms. Pairs go
    // to QueryReport::expanded for Contract 3's `expanded` field.
    std::vector<std::string> soft_all = soft_terms;
    if (expand && glove_ != nullptr && has_stats_) {
        std::unordered_set<std::string> taken(hard_terms.begin(),
                                              hard_terms.end());
        taken.insert(soft_terms.begin(), soft_terms.end());
        for (const std::string& w : hard_terms) {
            for (const std::string& ex :
                 expand_term(*glove_, lex_, w, stats_.doc_count)) {
                rep.expanded.emplace_back(w, ex);
                if (taken.insert(ex).second) soft_all.push_back(ex);
            }
        }
    }

    // Resolve every unique term to exactly one on-disk segment and read it.
    std::unordered_set<std::string> seen;
    std::vector<TermSeg> hard, soft;
    std::unordered_map<std::string, std::string> file_of;
    auto load = [&](const std::vector<std::string>& terms,
                    std::vector<TermSeg>& dst) {
        for (const std::string& w : terms) {
            if (!seen.insert(w).second) continue;          // dedupe across lists
            auto it = lex_.by_word.find(w);
            if (it == lex_.by_word.end()) { rep.missing.push_back(w); continue; }
            TermSeg seg{w, it->second, {}, 0.0};
            fs::path file = barrel_path(seg.entry.barrel);
            const auto t0 = Clock::now();
            seg.postings = read_postings(file, seg.entry.offset, seg.entry.seg_len);
            seg.read_ms = std::chrono::duration<double, std::milli>(
                              Clock::now() - t0).count();
            rep.bytes_read += seg.entry.seg_len;
            rep.read_ms += seg.read_ms;
            rep.loaded.push_back({w, file.filename().string(),
                                  seg.entry.word_id, seg.entry.df,
                                  seg.entry.offset, seg.entry.seg_len,
                                  seg.read_ms});
            file_of[file.filename().string()] = "";
            dst.push_back(std::move(seg));
        }
    };
    load(hard_terms, hard);
    load(soft_all, soft);
    rep.files_touched = static_cast<std::uint32_t>(file_of.size());

    // Any missing HARD term kills the AND — soft terms still apply.
    std::unordered_map<std::uint32_t, DocResult> by_doc;
    const bool hard_failed = std::any_of(
        hard_terms.begin(), hard_terms.end(),
        [&](const std::string& w) {
            return std::find(rep.missing.begin(), rep.missing.end(), w) !=
                   rep.missing.end();
        });

    if (!hard.empty() && !hard_failed) {
        for (DocResult& r : intersect_and(hard))
            by_doc.emplace(r.doc_id, r);
    }

    // Soft terms union in: boost docs that already matched, or enter as
    // hard=false candidates (expansion hits rank under the real terms).
    for (TermSeg& t : soft) {
        for (const Posting& p : t.postings) {
            TermStat hit{t.entry.word_id, p.tf, t.entry.df};
            auto it = by_doc.find(p.doc_id);
            if (it != by_doc.end()) {
                it->second.tf_sum += p.tf;
                it->second.hits.push_back(hit);
            } else {
                DocResult r{p.doc_id, p.tf, false, 0.0, {}};
                r.hits.push_back(hit);
                by_doc.emplace(p.doc_id, std::move(r));
            }
        }
    }

    // Rank every candidate with Alisha's BM25 × metadata boost when the
    // index carries stats (v0.2+). metas_ is RAM-resident, so this is pure
    // CPU even for six-figure candidate sets.
    if (has_stats_ && !metas_.empty()) {
        for (auto& [id, r] : by_doc) {
            if (id < metas_.size())
                r.score = dsa_rank_doc(r.hits, metas_[id], stats_.avgdl,
                                       stats_.doc_count);
        }
    }

    rep.docs.reserve(by_doc.size());
    for (auto& [id, r] : by_doc) rep.docs.push_back(r);
    std::sort(rep.docs.begin(), rep.docs.end(), [](const DocResult& a,
                                                   const DocResult& b) {
        if (a.hard != b.hard) return a.hard > b.hard;   // real matches first
        if (a.score != b.score) return a.score > b.score;
        if (a.tf_sum != b.tf_sum) return a.tf_sum > b.tf_sum;
        return a.doc_id < b.doc_id;
    });
    return rep;
}

}  // namespace dsa
