#include "palladion/media/chunks.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace palladion::media {

CutRule CutRule::at(Rate rate) {
    const double fps = double(rate.num) / rate.den;
    CutRule r;
    r.window = std::max<int64_t>(1, std::llround(2 * fps));
    r.longest = 4 * r.window;
    return r;
}

std::vector<ChunkRange> chunkRanges(std::span<const ir::Hash> keys, std::span<const int64_t> boundaries,
                                    const CutRule& rule) {
    const int64_t n = int64_t(keys.size());
    std::vector<int64_t> at;
    for (int64_t b : boundaries)
        if (b > 0 && b < n) at.push_back(b);
    std::sort(at.begin(), at.end());
    at.erase(std::unique(at.begin(), at.end()), at.end());

    std::vector<int64_t> cuts{0};
    const auto smaller = [&](int64_t a, int64_t b) {  // of two boundaries, a wins over b
        const auto order = keys[size_t(a)] <=> keys[size_t(b)];
        return order < 0 || (order == 0 && a < b);
    };
    for (size_t i = 0; i < at.size(); ++i) {
        bool cut = true;
        for (size_t j = i; cut && j-- > 0 && at[i] - at[j] <= rule.window;) cut = !smaller(at[j], at[i]);
        for (size_t j = i + 1; cut && j < at.size() && at[j] - at[i] <= rule.window; ++j) cut = !smaller(at[j], at[i]);
        if (cut) cuts.push_back(at[i]);
    }

    std::vector<ChunkRange> out;
    for (size_t i = 0; i < cuts.size() && n > 0; ++i) {
        int64_t first = cuts[i];
        const int64_t end = i + 1 < cuts.size() ? cuts[i + 1] : n;
        for (; end - first > rule.longest + rule.longest / 2; first += rule.longest) out.push_back({first, rule.longest});
        out.push_back({first, end - first});
    }
    return out;
}

ir::Hash chunkKey(std::string_view settings, const ir::Hash& presetKey, std::span<const ir::Hash> frameKeys) {
    std::vector<uint8_t> b;
    const auto text = [&](std::string_view s) {
        b.insert(b.end(), s.begin(), s.end());
        b.push_back(0);
    };
    text("palladion.chunk.v1");
    text(settings);
    b.insert(b.end(), presetKey.bytes.begin(), presetKey.bytes.end());
    for (const ir::Hash& k : frameKeys) b.insert(b.end(), k.bytes.begin(), k.bytes.end());
    return ir::blake3(b);
}

}  // namespace palladion::media
