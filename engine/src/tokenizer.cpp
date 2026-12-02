#include "tokenizer.hpp"

namespace dsa {

std::vector<std::string> tokenize(std::string_view text) {
    std::vector<std::string> out;
    out.reserve(text.size() / 6);  // ~avg english word+space is ~6 bytes
    std::string cur;
    cur.reserve(kMaxWordLen);

    auto flush = [&]() {
        if (!cur.empty()) {
            out.push_back(std::move(cur));
            cur.clear();
            cur.reserve(kMaxWordLen);
        }
    };

    for (unsigned char ch : text) {
        if (ch >= 'A' && ch <= 'Z') ch += 32;  // ASCII lowercase
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) {
            if (cur.size() < kMaxWordLen) cur.push_back(static_cast<char>(ch));
        } else {
            flush();
        }
    }
    flush();
    return out;
}

}  // namespace dsa
