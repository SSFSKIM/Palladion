// Whether what is drawn shows a value that nobody wrote: drawn under two fills of every slot's memory
// (DeviceOptions::fillLives), it gives the same bytes, or one slot's contents show and this names it. For tests and
// tools; on Vulkan, which alone fills.
#pragma once

#include "palladion/gpu/gpu.h"

#include <algorithm>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace palladion::gpu {

struct FillsJudged {
    bool equal = false;     // the same bytes under both fills
    bool steady = true;     // two draws under one fill are the same; else what differs isn't only the memory, and no slot is named
    std::size_t slots = 0;  // how many slots were filled, by name; 0: the draw filled none, and nothing is judged
    std::string slot;       // where not equal: one whose contents show, by its graph's label
    std::string failure;    // why there is no answer: what `draw` threw
    std::string text() const {
        if (!failure.empty()) return failure;
        if (!slots) return "no slot was filled";
        if (equal) return {};
        if (!steady) return "two draws under one fill are not the same";
        return "slot '" + slot + "' shows what nobody wrote";
    }
};

// `draw` draws on a device it opens with these options, and answers the bytes that it made or a digest of them; it throws
// where it can't. Drawn twice where all is well, else some ten times.
inline FillsJudged judgeFills(const DeviceOptions& base, const std::function<std::string(const DeviceOptions&)>& draw) {
    // As a float out of all bounds, as a half none, as an integer large; and one, small.
    constexpr uint32_t kOne = 0x7f7f7f7fu, kOther = 0x3f800000u;
    FillsJudged out;
    std::mutex m;
    std::set<std::string> seen;
    const auto with = [&](const std::set<std::string>* other, bool all) {
        DeviceOptions o = base;
        o.fillLives = kOne;
        o.fillOf = [&, other, all](const std::string& slot) {
            if (other) return other->contains(slot) ? kOther : kOne;
            const std::lock_guard<std::mutex> l(m);
            seen.insert(slot);
            return all ? kOther : kOne;
        };
        return draw(o);
    };
    try {
        const std::string one = with(nullptr, false);
        out.equal = with(nullptr, true) == one;
        out.slots = seen.size();
        if (out.equal) return out;
        out.steady = with(nullptr, false) == one;
        if (!out.steady) return out;
        // The first by name that changes what is drawn, those before it filled with the other pattern too.
        const std::vector<std::string> names(seen.begin(), seen.end());
        std::size_t same = 0, differs = names.size();
        while (differs - same > 1) {
            const std::size_t at = (same + differs) / 2;
            const std::set<std::string> other(names.begin(), names.begin() + std::ptrdiff_t(at));
            (with(&other, false) == one ? same : differs) = at;
        }
        if (differs) out.slot = names[differs - 1];
    } catch (const std::exception& e) {
        out.failure = e.what();
    }
    return out;
}

}  // namespace palladion::gpu
