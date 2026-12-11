// ranker.hpp - BM25 + metadata scoring for one candidate document (Alisha).
// Seam agreed with Ahmad (etl/AGENTS.md): the engine finds the candidate
// documents, calls dsa_rank_doc once per document, and sorts by the score.
#pragma once

#include <cstdint>
#include <vector>

#include "formats.hpp"

namespace dsa {

// One matched query term in one document.
struct TermStat {
    std::uint32_t word_id;
    std::uint32_t tf;  // times the term appears in THIS document
    std::uint32_t df;  // number of documents that contain the term
};

// The three building blocks, kept separate so each can be tested and explained.
double bm25_idf(std::uint32_t df, std::uint32_t n_docs);
double bm25_tf(std::uint32_t tf, std::uint32_t doc_len, double avgdl);
double metadata_boost(const DocMeta& meta);  // between 1.0 and 1.3

// Final relevance score = BM25 x metadata boost.
double dsa_rank_doc(const std::vector<TermStat>& terms,
                    const DocMeta& meta,
                    double avgdl,
                    std::uint32_t n_docs);

}  // namespace dsa