// rank_test_main.cpp - checks the ranker against the hand-calculated examples.
// usage: rank_test
#include <cmath>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <string>

#include "ranker.hpp"

namespace {

constexpr std::uint32_t kDocs = 103552;   // N for our corpus
constexpr double kAvgdl = 280.76;         // avgdl for our corpus (stats.bin)
constexpr double kYear = 365.25 * 24 * 60 * 60;

int failures = 0;

// Prints one line: what we tested, what we got, what we expected.
void check(const std::string& name, double got, double expected, double tol) {
    bool ok = std::fabs(got - expected) <= tol;
    if (!ok) ++failures;
    std::cout << (ok ? "  PASS  " : "  FAIL  ") << std::left << std::setw(46) << name
              << " got " << std::fixed << std::setprecision(3) << got
              << "   expected " << expected << "\n";
}

// A document's metadata, built from friendly numbers.
dsa::DocMeta make_doc(std::uint32_t len, std::int32_t score,
                      std::uint32_t views, double age_years) {
    dsa::DocMeta m{};
    m.doc_len = len;
    m.score = score;
    m.views = views;
    m.timestamp = static_cast<std::uint32_t>(std::time(nullptr) - age_years * kYear);
    return m;
}

}  // namespace

int main() {
    std::cout << "IDF: rare words weigh more\n";
    check("idf('the', df=102134)", dsa::bm25_idf(102134, kDocs), 0.014, 0.001);
    check("idf('minecraft', df=12430)", dsa::bm25_idf(12430, kDocs), 2.120, 0.001);
    check("idf('ps3', df=2280)", dsa::bm25_idf(2280, kDocs), 3.816, 0.001);

    std::cout << "\nTF part: saturation (doc of average length)\n";
    check("tf=1", dsa::bm25_tf(1, 281, kAvgdl), 1.000, 0.001);
    check("tf=5", dsa::bm25_tf(5, 281, kAvgdl), 1.774, 0.001);
    check("tf=30", dsa::bm25_tf(30, 281, kAvgdl), 2.115, 0.001);

    std::cout << "\nTF part: length fairness (tf=3)\n";
    check("short doc (70 words)", dsa::bm25_tf(3, 70, kAvgdl), 1.873, 0.001);
    check("average doc (281 words)", dsa::bm25_tf(3, 281, kAvgdl), 1.571, 0.001);
    check("long doc (1124 words)", dsa::bm25_tf(3, 1124, kAvgdl), 0.956, 0.001);

    std::cout << "\nWorked example: 'ps3 minecraft', 200-word doc\n";
    double bm25 = dsa::bm25_idf(2280, kDocs) * dsa::bm25_tf(2, 200, kAvgdl)
                + dsa::bm25_idf(12430, kDocs) * dsa::bm25_tf(5, 200, kAvgdl);
    check("BM25 (ps3 x2, minecraft x5)", bm25, 9.633, 0.001);

    std::cout << "\nMetadata boost (between 1.0 and 1.3)\n";
    check("doc X: 50 votes, 502545 views, 11 yrs",
          dsa::metadata_boost(make_doc(200, 50, 502545, 11)), 1.236, 0.001);
    check("doc Y: 0 votes, 100 views, 2 yrs",
          dsa::metadata_boost(make_doc(200, 0, 100, 2)), 1.069, 0.001);
    check("perfect metadata stays <= 1.30",
          dsa::metadata_boost(make_doc(200, 1000000, 4000000000u, 0)), 1.300, 0.001);
    check("downvoted doc (-5) treated as 0 votes",
          dsa::metadata_boost(make_doc(200, -5, 0, 0)), 1.050, 0.001);

    std::cout << "\nFull dsa_rank_doc\n";
    std::vector<dsa::TermStat> terms = {{1, 2, 2280}, {2, 5, 12430}};
    check("doc X final score", dsa::dsa_rank_doc(terms, make_doc(200, 50, 502545, 11),
                                                 kAvgdl, kDocs), 11.903, 0.005);
    std::vector<dsa::TermStat> only_the = {{3, 9, 102134}};
    check("'the' x9 even with perfect metadata", dsa::dsa_rank_doc(only_the,
          make_doc(200, 1000000, 4000000000u, 0), kAvgdl, kDocs), 0.036, 0.002);

    std::cout << "\n" << (failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED")
              << "\n";
    return failures == 0 ? 0 : 1;
}