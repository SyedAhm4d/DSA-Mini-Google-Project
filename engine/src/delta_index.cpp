// delta_index.cpp — in-memory delta index + thread-safe trie autocomplete
// with append-only JSONL persistence (outside mu_).
#include "delta_index.hpp"

#include <algorithm>
#include <ctime>
#include <fstream>
#include <stdexcept>

#include "tokenizer.hpp"

namespace dsa {

namespace {

std::unordered_map<std::string, std::uint32_t> count_terms(
    const std::string& title, const std::string& body,
    std::uint32_t& out_doc_len) {
    std::string combined;
    combined.reserve(title.size() + 1 + body.size());
    combined.append(title).append("\n").append(body);

    std::vector<std::string> tokens = tokenize(combined);
    out_doc_len = static_cast<std::uint32_t>(tokens.size());

    std::unordered_map<std::string, std::uint32_t> tf_map;
    tf_map.reserve(tokens.size() / 2 + 4);
    for (const std::string& tok : tokens) {
        ++tf_map[tok];
    }
    return tf_map;
}

// Uploaded text may contain invalid UTF-8; replace it instead of throwing.
std::string to_line(const nlohmann::json& j) {
    return j.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

}  // namespace

nlohmann::json delta_record(const DeltaDoc& d) {
    return nlohmann::json{
        {"doc_id", d.doc_id},       {"title", d.title}, {"body", d.body},
        {"tags", d.tags},           {"score", d.score}, {"views", d.views},
        {"timestamp", d.timestamp}, {"src_flag", d.src_flag},
    };
}

DeltaIndex::DeltaIndex(std::uint32_t base_doc_count,
                       std::filesystem::path log_path)
    : base_doc_count_(base_doc_count),
      next_doc_id_(base_doc_count),
      log_path_(std::move(log_path)) {}

void DeltaIndex::seed_trie(const LexiconMap& lex) {
    std::unique_lock lock(mu_);
    known_words_.reserve(known_words_.size() + lex.by_word.size());
    for (const auto& [word, entry] : lex.by_word) {
        if (known_words_.insert(word).second) {
            trie_.insert(word, entry.df);
        }
    }
}

std::size_t DeltaIndex::load_persisted() {
    if (log_path_.empty() || !std::filesystem::exists(log_path_)) {
        return 0;
    }

    std::ifstream in(log_path_);
    if (!in) return 0;

    // Two uploads at the same moment may be logged out of order, so restore
    // doc_id order. Records without an id (older logs) keep their file order.
    std::vector<std::pair<std::uint32_t, DeltaDoc>> pending;
    std::vector<std::string> old_lines;
    std::string line;
    while (std::getline(in, line)) {
        old_lines.push_back(line);
        if (line.empty()) continue;
        nlohmann::json j;
        try {
            j = nlohmann::json::parse(line);
        } catch (...) {
            continue;
        }
        if (!j.is_object()) continue;

        const auto next = static_cast<std::uint32_t>(base_doc_count_ + pending.size());
        const std::uint32_t logged_id = j.value("doc_id", next);
        if (logged_id < base_doc_count_) continue;  // already compacted

        DeltaDoc d;
        d.title = j.value("title", std::string{});
        d.body = j.value("body", std::string{});
        if (d.title.empty() || d.body.empty()) continue;

        if (j.contains("tags") && j["tags"].is_array()) {
            for (const auto& t : j["tags"]) {
                if (t.is_string()) d.tags.push_back(t.get<std::string>());
            }
        }
        d.score = j.value("score", 0);
        d.views = j.value("views", std::uint32_t{0});
        d.timestamp = j.value("timestamp", std::uint32_t{0});
        d.src_flag = j.value("src_flag", std::uint8_t{0});

        pending.emplace_back(logged_id, std::move(d));
    }
    in.close();
    std::stable_sort(pending.begin(), pending.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });

    std::vector<std::string> lines;
    for (auto& [logged_id, d] : pending) {
        const auto tf_map = count_terms(d.title, d.body, d.doc_len);
        d.doc_id = next_doc_id_;  // the id index_in_memory is about to assign
        lines.push_back(to_line(delta_record(d)));
        index_in_memory(std::move(d), tf_map);
    }
    // Every record must carry its final id, or a later restart could not tell
    // compacted documents from pending ones.
    if (lines != old_lines) rewrite_log(lines);
    return pending.size();
}

// Replaces the log in one step, so a crash leaves the old or the new version.
void DeltaIndex::rewrite_log(const std::vector<std::string>& lines) {
    const std::filesystem::path tmp = std::filesystem::path(log_path_).concat(".tmp");
    std::ofstream out(tmp, std::ios::trunc);
    for (const std::string& l : lines) out << l << '\n';
    out.close();
    if (!out) throw std::runtime_error("cannot rewrite " + log_path_.string());
    std::filesystem::rename(tmp, log_path_);
}

std::size_t DeltaIndex::doc_count() const {
    std::shared_lock lock(mu_);
    return docs_.size();
}

std::vector<DeltaDoc> DeltaIndex::snapshot() const {
    std::shared_lock lock(mu_);
    return docs_;
}

void DeltaIndex::drop_compacted(std::size_t n) {
    std::unique_lock lock(mu_);
    docs_.erase(docs_.begin(), docs_.begin() + static_cast<std::ptrdiff_t>(n));
    base_doc_count_ += static_cast<std::uint32_t>(n);
    for (auto it = postings_.begin(); it != postings_.end();) {
        std::erase_if(it->second, [this](const DeltaPosting& p) {
            return p.doc_id < base_doc_count_;
        });
        it = it->second.empty() ? postings_.erase(it) : std::next(it);
    }
}

void DeltaIndex::trim_log() {
    if (log_path_.empty()) return;
    std::uint32_t base = 0;
    {
        std::shared_lock lock(mu_);
        base = base_doc_count_;
    }
    std::lock_guard<std::mutex> disk_lock(disk_mu_);  // no append meanwhile
    std::ifstream in(log_path_);
    std::vector<std::string> keep;
    std::string line;
    while (std::getline(in, line)) {
        const auto j = nlohmann::json::parse(line, nullptr, false);
        if (j.is_object() && j.value("doc_id", base) >= base) keep.push_back(line);
    }
    in.close();
    rewrite_log(keep);
}

std::vector<std::string> DeltaIndex::suggest(const std::string& prefix,
                                             std::size_t k) const {
    std::shared_lock lock(mu_);
    return trie_.suggest(prefix, k);
}

std::size_t DeltaIndex::trie_word_count() const {
    std::shared_lock lock(mu_);
    return trie_.word_count();
}

std::uint32_t DeltaIndex::index_in_memory(
    DeltaDoc d, const std::unordered_map<std::string, std::uint32_t>& tf_map) {
    // Microscopic unique_lock: only in-memory inserts.
    std::unique_lock lock(mu_);
    d.doc_id = next_doc_id_++;
    const std::uint32_t assigned_id = d.doc_id;
    docs_.push_back(std::move(d));

    for (const auto& [term, tf] : tf_map) {
        postings_[term].push_back(DeltaPosting{assigned_id, tf});
        if (known_words_.insert(term).second) {
            trie_.insert(term, 1);
        }
    }
    return assigned_id;
}

std::uint32_t DeltaIndex::ingest(IngestDoc doc) {
    // Tokenize and prepare DeltaDoc outside mu_ so readers are never stalled.
    DeltaDoc d;
    d.title = std::move(doc.title);
    d.body = std::move(doc.body);
    d.tags = std::move(doc.tags);
    d.score = doc.score;
    d.views = doc.views;
    d.timestamp = doc.timestamp != 0
                      ? doc.timestamp
                      : static_cast<std::uint32_t>(std::time(nullptr));
    d.src_flag = doc.src_flag;

    const auto tf_map = count_terms(d.title, d.body, d.doc_len);

    // Snapshot metadata for persistence before moving d into memory.
    nlohmann::json record;
    if (!log_path_.empty()) {
        record = delta_record(d);
    }

    const std::uint32_t assigned_id = index_in_memory(std::move(d), tf_map);

    // The id lets a restart recognise documents that were compacted since.
    if (!log_path_.empty()) record["doc_id"] = assigned_id;

    // Persist outside mu_ under disk_mu_ so queries never wait on disk I/O.
    if (!log_path_.empty()) {
        std::lock_guard<std::mutex> disk_lock(disk_mu_);
        std::ofstream out(log_path_, std::ios::app);
        if (out) {
            out << to_line(record) << '\n';
        }
    }

    return assigned_id;
}

std::vector<DocResult> DeltaIndex::query_and(
    const std::vector<std::string>& terms) const {
    if (terms.empty()) return {};

    std::shared_lock lock(mu_);
    if (docs_.empty()) return {};

    std::vector<const std::vector<DeltaPosting>*> lists;
    lists.reserve(terms.size());
    for (const std::string& t : terms) {
        auto it = postings_.find(t);
        if (it == postings_.end() || it->second.empty()) {
            return {};
        }
        lists.push_back(&it->second);
    }

    std::sort(lists.begin(), lists.end(),
              [](const auto* a, const auto* b) { return a->size() < b->size(); });

    std::vector<DocResult> out;
    for (const DeltaPosting& seed : *lists[0]) {
        std::uint32_t tf_sum = seed.tf;
        bool matched_all = true;

        for (std::size_t i = 1; i < lists.size(); ++i) {
            const auto& vec = *lists[i];
            auto it = std::lower_bound(
                vec.begin(), vec.end(), seed.doc_id,
                [](const DeltaPosting& p, std::uint32_t id) {
                    return p.doc_id < id;
                });
            if (it == vec.end() || it->doc_id != seed.doc_id) {
                matched_all = false;
                break;
            }
            tf_sum += it->tf;
        }

        if (matched_all) {
            out.push_back(DocResult{seed.doc_id, tf_sum, true, 0.0, {}});
        }
    }
    return out;
}

std::optional<DeltaDoc> DeltaIndex::get_doc(std::uint32_t doc_id) const {
    std::shared_lock lock(mu_);
    if (doc_id < base_doc_count_) return std::nullopt;
    const std::size_t idx = static_cast<std::size_t>(doc_id - base_doc_count_);
    if (idx >= docs_.size()) return std::nullopt;
    return docs_[idx];
}

}  // namespace dsa
