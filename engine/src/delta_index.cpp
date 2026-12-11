// delta_index.cpp — in-memory delta index + thread-safe trie autocomplete
// with append-only JSONL persistence (outside mu_).
#include "delta_index.hpp"

#include <algorithm>
#include <ctime>
#include <fstream>

#include "json.hpp"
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

}  // namespace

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

    std::size_t loaded = 0;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        nlohmann::json j;
        try {
            j = nlohmann::json::parse(line);
        } catch (...) {
            continue;
        }
        if (!j.is_object()) continue;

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

        const auto tf_map = count_terms(d.title, d.body, d.doc_len);
        index_in_memory(std::move(d), tf_map);
        ++loaded;
    }
    return loaded;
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
        record = nlohmann::json{
            {"title", d.title},
            {"body", d.body},
            {"tags", d.tags},
            {"score", d.score},
            {"views", d.views},
            {"timestamp", d.timestamp},
            {"src_flag", d.src_flag},
        };
    }

    const std::uint32_t assigned_id = index_in_memory(std::move(d), tf_map);

    // Persist outside mu_ under disk_mu_ so queries never wait on disk I/O.
    if (!log_path_.empty()) {
        std::lock_guard<std::mutex> disk_lock(disk_mu_);
        std::ofstream out(log_path_, std::ios::app);
        if (out) {
            out << record.dump() << '\n';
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
