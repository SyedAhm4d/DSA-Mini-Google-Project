// snippets.hpp — highlighted result excerpts for /search (Contract 3).
// Pure text utility: input is the stored "title\nbody" blob + query terms,
// output is a short excerpt with matched terms wrapped in <mark>.
// React owns escaping of everything else (Contract 3) — we emit raw text
// plus <mark> tags only.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace dsa {

// Returns the doc's title (text up to the first '\n').
std::string doc_title(const std::string& text);

// Builds an excerpt of `text`'s body (after the first '\n') of at most
// `max_len` chars, centered on the window containing the most query-term
// hits, with every query term occurrence wrapped in <mark>…</mark>.
// Matching is case-insensitive on ASCII word boundaries — same rule the
// tokenizer uses — so "ps3" marks "PS3" but never the "ps3" inside "mps3x".
std::string make_snippet(const std::string& text,
                        const std::vector<std::string>& terms,
                        std::size_t max_len = 240);

}  // namespace dsa
