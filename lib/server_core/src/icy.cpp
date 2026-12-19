#include "icy.h"

namespace mr {

void IcyDemux::feed(const uint8_t* data, size_t len, const Sink& audio) {
    if (metaint_ == 0) {
        if (len) audio(data, len);
        return;
    }
    size_t i = 0;
    while (i < len) {
        switch (state_) {
            case Audio: {
                size_t n = len - i < untilBlock_ ? len - i : untilBlock_;
                audio(data + i, n);
                i += n;
                untilBlock_ -= n;
                if (untilBlock_ == 0) state_ = Length;
                break;
            }
            case Length:
                blockLeft_ = (size_t)data[i++] * 16;
                block_.clear();
                if (blockLeft_ == 0) {
                    state_ = Audio;
                    untilBlock_ = metaint_;
                } else {
                    state_ = Block;
                }
                break;
            case Block: {
                size_t n = len - i < blockLeft_ ? len - i : blockLeft_;
                block_.append((const char*)data + i, n);
                i += n;
                blockLeft_ -= n;
                if (blockLeft_ == 0) {
                    std::string t = titleOf(block_);
                    if (t != title_) {
                        title_ = t;
                        changed_ = true;
                    }
                    state_ = Audio;
                    untilBlock_ = metaint_;
                }
                break;
            }
        }
    }
}

std::string IcyDemux::titleOf(const std::string& block) {
    static const std::string key = "StreamTitle='";
    size_t at = block.find(key);
    if (at == std::string::npos) return std::string();
    size_t start = at + key.size();
    // the title ends at the quote that is followed by ';' (titles may have quotes inside)
    size_t end = start;
    for (; end < block.size(); end++) {
        if (block[end] == '\'' && (end + 1 >= block.size() || block[end + 1] == ';' || block[end + 1] == '\0')) break;
    }
    std::string t = block.substr(start, end - start);
    while (!t.empty() && t.back() == '\0') t.pop_back();
    if (t.size() > 200) t.resize(200);
    return t;
}

}  // namespace mr
