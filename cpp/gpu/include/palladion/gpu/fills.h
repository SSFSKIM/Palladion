// Whether what is drawn shows memory that nobody wrote: drawn under two fills of every slot (DeviceOptions::fillLives) it is
// the same bytes, or what some slot held shows, and this names one that does. For tests and tools, on Vulkan, which alone
// fills. Not covered: Stream and Readback slots, surfaces, resident ranges, and a product's memory after its first producer.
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
    bool equal = false;     // the same bytes under both fills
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
        o.fillLives = kOne, o.shareMemory = false;
        o.fillOf = [s = state_](const std::string& slot) {
            const std::lock_guard<std::mutex> l(s->m);
            s->seen.insert(slot);
            return s->all || s->other.contains(slot) ? kOther : kOne;
        };
        return o;
    }

    // `draw` answers the bytes that it made, or a digest of them, once the device has done all of it; it throws where it can't.
    // Two draws where all is well, else some ten. What it keeps from one draw to the next isn't made again, and so not judged.
    FillsJudged judge(const std::function<std::string()>& draw) const {
        FillsJudged out;
        const auto with = [&](bool all, std::set<std::string> other) {
            {
                const std::lock_guard<std::mutex> l(state_->m);
                state_->all = all, state_->other = std::move(other);
            }
            return draw();
        };
        {
            const std::lock_guard<std::mutex> l(state_->m);
            state_->seen.clear();  // what another drawing had
        }
        try {
            const std::string one = with(false, {});
            out.equal = with(true, {}) == one;
            std::vector<std::string> names;
            {
                const std::lock_guard<std::mutex> l(state_->m);
                names.assign(state_->seen.begin(), state_->seen.end());
            }
            out.slots = names.size();
            if (out.equal || names.empty()) return out;
            // The first by name that changes what is drawn, those before it filled with the other pattern too.
            const auto differs = [&](std::size_t many) { return with(false, {names.begin(), names.begin() + std::ptrdiff_t(many)}) != one; };
            std::size_t same = 0, off = names.size();
            out.steady = !differs(0);
            while (out.steady && off - same > 1) {
                const std::size_t at = (same + off) / 2;
                (differs(at) ? off : same) = at;
            }
            // What changes from draw to draw by itself leads anywhere.
            out.steady = out.steady && differs(off) && !differs(same);
            if (out.steady) out.slot = names[off - 1];
        } catch (const std::exception& e) {
            out.failure = e.what();
        }
        return out;
    }

private:
    // As a float out of all bounds, as a half none, as an integer large; and one, small.
    static constexpr uint32_t kOne = 0x7f7f7f7fu, kOther = 0x3f800000u;
    struct State {
        std::mutex m;
        std::set<std::string> seen, other;
        bool all = false;
    };
    std::shared_ptr<State> state_ = std::make_shared<State>();
};

}  // namespace palladion::gpu
