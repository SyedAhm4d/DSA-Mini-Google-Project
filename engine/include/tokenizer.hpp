// tokenizer.hpp — text -> normalized token stream.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace dsa {

// Max characters kept per word; longer runs are truncated (garbage control
// against base64 blobs / URLs that would explode the lexicon).
constexpr std::size_t kMaxWordLen = 48;

// Splits on non-[a-z0-9] boundaries, lowercases ASCII. A token's position in
// the document is its index in the returned vector. v1: ASCII only — bytes
// >= 0x80 act as separators (UTF-8 words get split; acceptable for our
// English-dominated corpus; revisit if needed).
std::vector<std::string> tokenize(std::string_view text);

}  // namespace dsa
