// What both GPU backends share about not waiting for ever (gpu.h, "Nothing blocks without bound"), carried from
// cpp/rhi (src/common.h, StallClock and stallAbort; written again here, since cpp/gpu links nothing of cpp/rhi).
#pragma once

#include <chrono>
#include <cstdint>

namespace palladion::gpu::detail {

// How long work may be outstanding with no progress before the device aborts the process: a GPU's own watchdog cuts
// off a command buffer that runs too long, so honest work completes something sooner. On Metal it is twice the
// commit-feedback bound, which acts first.
constexpr std::chrono::seconds kStallBound{20};

// The time observed with work outstanding and no progress. A gap between observations longer than kObservedGap (no
// one was observing, or the process was paused) is discounted: it neither counts toward the stall nor resets it.
class StallClock {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr Clock::duration kObservedGap = std::chrono::seconds(2);
    // One observation: `progress` changes whenever work moves; `outstanding`, whether any work is. True once the
    // observed stall has reached `bound`.
    bool observe(uint64_t progress, bool outstanding, Clock::time_point now, Clock::duration bound = kStallBound) {
        const Clock::duration gap = seen_ ? now - last_ : Clock::duration{};
        const bool wasOutstanding = outstanding_;
        seen_ = true;
        last_ = now;
        outstanding_ = outstanding;
        // It accrues only while work is outstanding; it restarts at the transition from idle to outstanding, and when
        // the progress value moves.
        if (!outstanding || !wasOutstanding || progress != progress_) {
            progress_ = progress;
            stalled_ = {};
            return false;
        }
        if (gap <= kObservedGap) stalled_ += gap;
        return stalled_ >= bound;
    }
    Clock::duration stalled() const { return stalled_; }

private:
    bool seen_ = false, outstanding_ = false;
    uint64_t progress_ = 0;
    Clock::time_point last_{};
    Clock::duration stalled_{};
};

// The stall abort: a best-effort diagnostic on stderr that cannot block (a full pipe drops it), then abort(). On an
// Apple GPU an abort does not free a command buffer that loops: the process can stay in its exiting state, holding the
// GPU, for many minutes (gpu.h); the battery's script refuses to start behind such a process.
[[noreturn]] void stallAbort(const char* format, ...) __attribute__((format(printf, 1, 2)));

}  // namespace palladion::gpu::detail
