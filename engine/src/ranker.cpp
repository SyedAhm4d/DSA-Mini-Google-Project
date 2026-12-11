#include "ranker.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>

namespace dsa {

namespace {

// Standard BM25 defaults (the same values Lucene / Elasticsearch use).
constexpr double kK1 = 1.2;   // tf saturation: the tf part never exceeds k1 + 1
constexpr double kB  = 0.75;  // length normalization: 0 = ignore length, 1 = full

// Metadata weights. Max total boost = 0.15 + 0.10 + 0.05 = +30%, so quality
// can reorder close matches but can never beat a clearly better match.
constexpr double kVotesWeight   = 0.15;
constexpr double kViewsWeight   = 0.10;
constexpr double kRecencyWeight = 0.05;

constexpr double kVotesHalf      = 10.0;  // 10 upvotes   -> votes signal 0.5
constexpr double kViewsDigits    = 6.0;   // 1,000,000 views -> views signal 1.0
constexpr double kRecencyHalfYrs = 5.0;   // 5 years old  -> recency signal 0.5
constexpr double kSecondsPerYear = 365.25 * 24 * 60 * 60;

}  // namespace

// How rare the term is: rare terms get a high weight, common ones almost 0.
double bm25_idf(std::uint32_t df, std::uint32_t n_docs) {
    double n = n_docs;
    double d = std::min(df, n_docs);  // safety: df can never exceed N
    return std::log(1.0 + (n - d + 0.5) / (d + 0.5));
}

// How much this document mentions the term, with saturation (Idea 1)
// and fairness to short/long documents (Idea 3).
double bm25_tf(std::uint32_t tf, std::uint32_t doc_len, double avgdl) {
    if (tf == 0) return 0.0;
    if (avgdl <= 0.0) avgdl = 1.0;  // safety: missing stats must not divide by 0

    double t = tf;
    double length_ratio = doc_len / avgdl;  // 1.0 = average length
    double denom = t + kK1 * (1.0 - kB + kB * length_ratio);
    return t * (kK1 + 1.0) / denom;
}

// Quality bonus from votes, views and age. Each signal is squeezed to 0..1.
double metadata_boost(const DocMeta& meta) {
    double votes = std::max<std::int32_t>(meta.score, 0);  // downvoted -> 0
    double s = votes / (votes + kVotesHalf);

    double v = std::min(std::log10(1.0 + meta.views) / kViewsDigits, 1.0);

    double now = static_cast<double>(std::time(nullptr));
    double age_years = std::max(0.0, (now - meta.timestamp) / kSecondsPerYear);
    double r = 1.0 / (1.0 + age_years / kRecencyHalfYrs);

    return 1.0 + kVotesWeight * s + kViewsWeight * v + kRecencyWeight * r;
}

double dsa_rank_doc(const std::vector<TermStat>& terms,
                    const DocMeta& meta,
                    double avgdl,
                    std::uint32_t n_docs) {
    double bm25 = 0.0;
    for (const TermStat& t : terms) {
        bm25 += bm25_idf(t.df, n_docs) * bm25_tf(t.tf, meta.doc_len, avgdl);
    }
    return bm25 * metadata_boost(meta);
}

}  // namespace dsa