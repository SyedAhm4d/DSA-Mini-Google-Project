#include "lexicon.hpp"

#include <fstream>
#include <stdexcept>

namespace dsa {

std::uint32_t Lexicon::intern(const std::string& w) {
    auto [it, inserted] = id_of_.try_emplace(
        w, static_cast<std::uint32_t>(words_.size()));
    if (inserted) words_.push_back(w);
    return it->second;
}

void Lexicon::write_file(const std::string& path,
                         const std::vector<LexiconEntry>& entries) const {
    if (entries.size() != words_.size())
        throw std::runtime_error("lexicon: entries/words size mismatch");

    std::ofstream os(path, std::ios::binary | std::ios::trunc);
    if (!os) throw std::runtime_error("lexicon: cannot open " + path);

    FileHeader h{kMagicLexicon, kFormatVersion, size()};
    write_pod(os, h);

    for (std::uint32_t id = 0; id < size(); ++id) {
        const std::string& w = words_[id];
        const LexiconEntry& e = entries[id];
        if (e.word_id != id)
            throw std::runtime_error("lexicon: entry word_id out of order");

        std::uint8_t wlen = static_cast<std::uint8_t>(w.size());
        write_pod(os, wlen);
        os.write(w.data(), static_cast<std::streamsize>(w.size()));
        write_pod(os, e.word_id);
        write_pod(os, e.df);
        write_pod(os, e.barrel);
        write_pod(os, e.offset);
        write_pod(os, e.seg_len);
    }
}

LexiconMap LexiconMap::load(const std::string& path,
                            std::vector<std::uint32_t>* barrel_hist) {
    std::ifstream is(path, std::ios::binary);
    if (!is) throw std::runtime_error("lexmap: cannot open " + path);

    FileHeader h{};
    is.read(reinterpret_cast<char*>(&h), sizeof(h));
    if (h.magic != kMagicLexicon)
        throw std::runtime_error("lexmap: bad magic");
    if (h.version > kFormatVersion)
        throw std::runtime_error("lexmap: newer format version");

    LexiconMap m;
    m.word_count = h.payload_count;
    m.by_word.reserve(h.payload_count * 2);
    if (barrel_hist) barrel_hist->assign(kNumBarrels, 0);

    for (std::uint32_t i = 0; i < h.payload_count; ++i) {
        std::uint8_t wlen = 0;
        is.read(reinterpret_cast<char*>(&wlen), 1);
        std::string w(wlen, '\0');
        is.read(w.data(), wlen);

        LexiconEntry e{};
        is.read(reinterpret_cast<char*>(&e.word_id), 4);
        is.read(reinterpret_cast<char*>(&e.df), 4);
        is.read(reinterpret_cast<char*>(&e.barrel), 1);
        is.read(reinterpret_cast<char*>(&e.offset), 8);
        is.read(reinterpret_cast<char*>(&e.seg_len), 4);
        if (!is) throw std::runtime_error("lexmap: truncated file");

        if (barrel_hist) (*barrel_hist)[e.barrel]++;
        m.by_word.emplace(std::move(w), e);
    }
    return m;
}

}  // namespace dsa
