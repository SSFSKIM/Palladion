// AAC in ADTS, a packet at a time.
#pragma once

#include <cstddef>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace palladion::media {

struct Adts {
    static constexpr size_t kHeader = 7;  // before each packet: no checksum
    std::string bytes;
    std::vector<size_t> at;  // where each frame starts, and the end

    size_t frames() const { return at.size() - 1; }
    std::string_view frame(size_t i) const { return std::string_view(bytes).substr(at[i], at[i + 1] - at[i]); }
    bool read(const std::string& file) {
        std::ifstream in(file, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in), {});
        at = {0};
        while (at.back() < bytes.size()) {
            const size_t p = at.back();
            if (bytes.size() - p < 9) return false;
            const auto b = [&](size_t i) { return size_t(static_cast<unsigned char>(bytes[p + i])); };
            const size_t length = (b(3) & 3) << 11 | b(4) << 3 | b(5) >> 5;
            if (b(0) != 0xff || (b(1) & 0xf7) != 0xf1 || length < 9 || p + length > bytes.size()) return false;
            at.push_back(p + length);
        }
        return frames() > 0;
    }
};

}  // namespace palladion::media
