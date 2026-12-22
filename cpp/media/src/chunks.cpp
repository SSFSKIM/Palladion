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

    // A boundary a frame or two after another opens nothing of its own (a one-frame step, the end of a set-up).
    std::vector<bool> trails(at.size());
    for (size_t i = 0; i < at.size(); ++i) trails[i] = at[i] - (i ? at[i - 1] : 0) <= 2;
    const auto wins = [&](size_t a, size_t b) {
        if (trails[a] != trails[b]) return !trails[a];
        // Beats often open on the same still, so what follows decides between equal keys.
        for (int64_t k = 0; k <= rule.window && std::max(at[a], at[b]) + k < n; ++k)
            if (const auto order = keys[size_t(at[a] + k)] <=> keys[size_t(at[b] + k)]; order != 0) return order < 0;
        return a < b;
    };
    std::vector<int64_t> cuts{0};
    for (size_t i = 0; i < at.size(); ++i) {
        bool cut = at[i] > rule.window && n - at[i] > rule.window;
        for (size_t j = i; cut && j-- > 0 && at[i] - at[j] <= rule.window;) cut = !wins(j, i);
        for (size_t j = i + 1; cut && j < at.size() && at[j] - at[i] <= rule.window; ++j) cut = !wins(j, i);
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
