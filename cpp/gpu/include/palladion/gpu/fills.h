// Whether what is drawn shows memory that nobody wrote: drawn under three fills of every slot (DeviceOptions::fillLives) it is
// the same bytes, or what some slot held shows, and this names one that does. For tests and tools, on Vulkan, which alone
// fills. Not covered: Stream and Readback slots, surfaces, resident ranges, and a product's memory after its first producer.
// A recording given up before it is submitted counts as that producer: its products are not filled again.
#pragma once

#include "palladion/gpu/gpu.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace palladion::gpu {

struct FillsJudged {
    bool equal = false;     // the same bytes under every fill
    bool steady = true;     // draws under one fill are the same; else what differs isn't only the memory, and no slot is named
    std::size_t slots = 0;  // how many were filled, by name; 0: nothing is judged
    std::string slot;       // where not equal: one whose contents show, by its graph's label
    std::string failure;    // why there is no answer: what `draw` threw
    // Empty where all is well.
    std::string text() const {
        if (!failure.empty()) return failure;
        if (!slots) return "no slot was filled";
        if (!steady) return "draws under one fill are not the same";
        return equal ? std::string() : "slot '" + slot + "' shows what nobody wrote";
    }
};

// One device draws every time, so its pipelines are made once: open it with `on(options)`, then `judge` draws with it. The
// memory of slots isn't shared there, so that what differs is what nobody wrote, and not a slot that another took too early.
class Fills {
public:
    DeviceOptions on(DeviceOptions o) const {
        o.fillLives = kBase, o.shareMemory = false;
        o.fillOf = [s = state_](const std::string& slot) {
            const std::lock_guard<std::mutex> l(s->m);
            s->seen.insert(slot);
            return s->all || s->others.contains(slot) ? s->other : kBase;
        };
        return o;
    }

    // `draw` answers the bytes that it made, or a digest of them, once the device has done all of it; it throws where it can't.
    // Three draws where all is well, else some fifteen. What it keeps from one draw to the next isn't made again, and so not judged.
    FillsJudged judge(const std::function<std::string()>& draw) const {
        FillsJudged out;
        uint32_t other = kBase;
        const auto with = [&](bool all, std::set<std::string> others) {
            {
                const std::lock_guard<std::mutex> l(state_->m);
                state_->all = all, state_->other = other, state_->others = std::move(others);
            }
            return draw();
        };
        {
            const std::lock_guard<std::mutex> l(state_->m);
            state_->seen.clear();  // what another drawing had
        }
        try {
            const std::string base = with(false, {});
            out.equal = true;
            for (const uint32_t pattern : kOthers)
                if (out.equal) other = pattern, out.equal = with(true, {}) == base;
            std::vector<std::string> names;
            {
                const std::lock_guard<std::mutex> l(state_->m);
                names.assign(state_->seen.begin(), state_->seen.end());
            }
            out.slots = names.size();
            if (out.equal || names.empty()) return out;
            // The first by name that changes what is drawn, those before it filled with the other pattern too.
            const auto first = [&](std::size_t many) { return with(false, {names.begin(), names.begin() + std::ptrdiff_t(many)}); };
            const auto differs = [&](std::size_t many) { return first(many) != base; };
            std::size_t same = 0, off = names.size();
            out.steady = !differs(0);
            while (out.steady && off - same > 1) {
                const std::size_t at = (same + off) / 2;
                (differs(at) ? off : same) = at;
            }
            // What changes from draw to draw by itself leads anywhere: each of the two is drawn twice in a row, then in turns.
            if (out.steady) {
                const std::string shows = first(off);
                out.steady = shows != base && first(off) == shows && first(same) == base && first(same) == base && first(off) == shows && first(same) == base;
            }
            if (out.steady) out.slot = names[off - 1];
        } catch (const std::exception& e) {
            out.failure = e.what();
        }
        return out;
    }

private:
    // As a float out of all bounds, as a half none, as an integer large. Beside it one, which is small; and nothing, since what is
    // held to at most 1, or asked whether it is more than 0, is alike under the first two.
    static constexpr uint32_t kBase = 0x7f7f7f7fu, kOthers[] = {0x3f800000u, 0u};
    struct State {
        std::mutex m;
        std::set<std::string> seen, others;  // `others`, or all: filled with `other`, the rest with kBase
        uint32_t other = kBase;
        bool all = false;
    };
    std::shared_ptr<State> state_ = std::make_shared<State>();
};

}  // namespace palladion::gpu
