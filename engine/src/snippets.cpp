// snippets.cpp — see snippets.hpp for the contract.
#include "snippets.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

namespace dsa {
namespace {

struct Match {
    std::size_t pos;
    std::size_t len;   // term length — actual found text length
    std::size_t term;  // which query term produced it
};

bool word_char(char c) {
    const unsigned char u = static_cast<unsigned char>(c);
    return (u < 128) && std::isalnum(u);
}

std::string lower_ascii(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// All word-bounded occurrences of `term` inside `hay` (already lowered).
void find_term(const std::string& hay, const std::string& term,
               std::size_t term_idx, std::vector<Match>& out) {
    std::size_t pos = 0;
    while ((pos = hay.find(term, pos)) != std::string::npos) {
        const bool left_ok  = pos == 0 || !word_char(hay[pos - 1]);
        const bool right_ok = pos + term.size() >= hay.size() ||
                              !word_char(hay[pos + term.size()]);
        if (left_ok && right_ok)
            out.push_back({pos, term.size(), term_idx});
        pos += 1;   // allow overlapping candidates; boundaries decide
    }
}

}  // namespace

std::string doc_title(const std::string& text) {
    return text.substr(0, text.find('\n'));
}

std::string make_snippet(const std::string& text,
                         const std::vector<std::string>& terms,
                         std::size_t max_len) {
    const std::size_t nl = text.find('\n');
    const std::string_view body =
        nl == std::string::npos
            ? std::string_view(text)
            : std::string_view(text).substr(nl + 1);
    if (body.empty()) return {};
    const std::string hay = lower_ascii(body);

    // Gather every term occurrence in the body.
    std::vector<Match> matches;
    for (std::size_t i = 0; i < terms.size(); ++i) {
        const std::string t = lower_ascii(terms[i]);
        if (!t.empty()) find_term(hay, t, i, matches);
    }
    std::sort(matches.begin(), matches.end(),
              [](const Match& a, const Match& b) { return a.pos < b.pos; });

    // Window choice: each term's first occurrence proposes a start
    // (occurrence - ~1/4 context); the best window contains the most
    // DISTINCT terms. Ties go to the earliest window.
    constexpr std::size_t kContext = 60;
    std::size_t start = 0;
    if (!matches.empty()) {
        std::size_t best_score = 0;
        for (const Match& anchor : matches) {
            const std::size_t cand =
                anchor.pos > kContext ? anchor.pos - kContext : 0;
            const std::size_t end = cand + max_len;
            std::size_t score = 0;
            std::vector<bool> seen(terms.size(), false);
            for (const Match& m : matches) {
                if (m.pos >= cand && m.pos < end && !seen[m.term]) {
                    seen[m.term] = true;
                    ++score;
                }
            }
            if (score > best_score) { best_score = score; start = cand; }
        }
    }
    // Clamp so the window fits, then snap forward to a word boundary.
    if (body.size() > max_len && start + max_len > body.size())
        start = body.size() - max_len;
    while (start > 0 && start < body.size() && word_char(body[start - 1]) &&
           word_char(body[start]))
        ++start;
    const std::size_t end = std::min(body.size(), start + max_len);

    // Emit window with <mark> around every in-window match (first-come on
    // overlaps; a match clipped by the window edge is dropped, not torn).
    std::string out;
    out.reserve(end - start + 64);
    if (start > 0) out += "...";
    std::size_t cursor = start;
    for (const Match& m : matches) {
        if (m.pos >= end) break;
        if (m.pos + m.len > end) continue;         // would tear mid-term
        if (m.pos < cursor) continue;              // overlaps prior mark
        out.append(body.substr(cursor, m.pos - cursor));
        out += "<mark>";
        out.append(body.substr(m.pos, m.len));
        out += "</mark>";
        cursor = m.pos + m.len;
    }
    out.append(body.substr(cursor, end - cursor));
    if (end < body.size()) out += "...";
    return out;
}

}  // namespace dsa
