#include "palladion/media/chunks.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace palladion::media {

CutRule CutRule::at(Rate rate, bool dear) {
    const double fps = double(rate.num) / rate.den;
    CutRule r;
    r.window = std::max<int64_t>(1, std::llround((dear ? .5 : 2) * fps));
    r.longest = (dear ? 2 : 4) * r.window;
    return r;
}

std::vector<ChunkRange> chunkRanges(std::span<const ir::Hash> keys, std::span<const int64_t> boundaries,
                                    const CutRule& rule) {
    return chunkRangesSoFar(keys, int64_t(keys.size()), boundaries, rule);
}

std::vector<ChunkRange> chunkRangesSoFar(std::span<const ir::Hash> keys, int64_t n, std::span<const int64_t> boundaries,
                                         const CutRule& rule, int64_t from) {
    const int64_t known = std::min(int64_t(keys.size()), n);
    std::vector<int64_t> at;
    for (int64_t b : boundaries)
        if (b > 0 && b < n) at.push_back(b);
    if (!std::is_sorted(at.begin(), at.end())) std::sort(at.begin(), at.end());
    at.erase(std::unique(at.begin(), at.end()), at.end());

    // A boundary a frame or two after another opens nothing of its own (a one-frame step, the end of a set-up).
    std::vector<bool> trails(at.size());
    for (size_t i = 0; i < at.size(); ++i) trails[i] = at[i] - (i ? at[i - 1] : 0) <= 2;
    enum class Is { No, Yes, Unknown };
    const auto wins = [&](size_t a, size_t b) {
        if (trails[a] != trails[b]) return trails[a] ? Is::No : Is::Yes;
        // Beats often open on the same still, so what follows decides between equal keys.
        const int64_t later = std::max(at[a], at[b]);
        for (int64_t k = 0; k <= rule.window && later + k < n; ++k) {
            if (later + k >= known) return Is::Unknown;
            if (const auto order = keys[size_t(at[a] + k)] <=> keys[size_t(at[b] + k)]; order != 0)
                return order < 0 ? Is::Yes : Is::No;
        }
        return a < b ? Is::Yes : Is::No;
    };
    // Whether at[i] is a cut: one win over it settles that it is not.
    const auto is_cut = [&](size_t i) {
        if (at[i] <= rule.window || n - at[i] <= rule.window) return Is::No;
        Is cut = Is::Yes;
        const auto against = [&](size_t j) {
            const Is won = wins(j, i);
            if (won == Is::Yes) cut = Is::No;
            if (won == Is::Unknown) cut = Is::Unknown;
            return cut != Is::No;
        };
        for (size_t j = i; j-- > 0 && at[i] - at[j] <= rule.window;)
            if (!against(j)) return cut;
        for (size_t j = i + 1; j < at.size() && at[j] - at[i] <= rule.window; ++j)
            if (!against(j)) return cut;
        return cut;
    };

    std::vector<ChunkRange> out;
    int64_t first = from;
    // Up to `end`, which is a cut or, not `settled`, the first place where one may be: the frames known give a range as
    // long as nothing that may still come changes it. False: that is as far as they go.
    const auto up_to = [&](int64_t end, bool settled) {
        while (first < end) {
            const bool divided = end - first > rule.longest + rule.longest / 2;
            const int64_t count = divided ? rule.longest : end - first;
            if ((!divided && !settled) || first + count > known) return false;
            out.push_back({first, count});
            first += count;
        }
        return settled;
    };
    for (size_t i = size_t(std::upper_bound(at.begin(), at.end(), from) - at.begin()); i < at.size(); ++i)
        if (const Is cut = is_cut(i); cut != Is::No && !up_to(at[i], cut == Is::Yes)) return out;
    up_to(n, true);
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
