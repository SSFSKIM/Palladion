// What both GPU backends share about not waiting for ever (gpu.h, "Nothing blocks without bound"), carried from
// cpp/rhi (src/common.h, StallClock and stallAbort; written again here, since cpp/gpu links nothing of cpp/rhi).
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace palladion::gpu::detail {

// How long work may be outstanding with no progress before the device aborts the process: a GPU's own watchdog cuts
// off a command buffer that runs too long, so honest work completes something sooner. On Metal it is twice the
// commit-feedback bound, which acts first.
constexpr std::chrono::seconds kStallBound{20};

// The CPU time this process has consumed, all its threads (ns).
uint64_t processCpuNs();

// The time observed with work outstanding and no progress. A gap between observations longer than kObservedGap (no
// one was observing, or the process was paused) is discounted: it neither counts toward the stall nor resets it.
class StallClock {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr Clock::duration kObservedGap = std::chrono::seconds(2);
    // One observation: `progress` changes whenever work moves; `outstanding`, whether any work is. True once the
    // observed stall has reached `bound`.
    // `cpuNs` is the process's CPU time now (processCpuNs), sampled with each observation so that a stall's line can say
    // how much CPU the process used over it: near the wall time times the threads working, work or starvation; near
    // zero, a deadlock.
    bool observe(uint64_t progress, bool outstanding, Clock::time_point now, Clock::duration bound = kStallBound,
                 uint64_t cpuNs = processCpuNs()) {
        const Clock::duration gap = seen_ ? now - last_ : Clock::duration{};
        const bool wasOutstanding = outstanding_;
        seen_ = true;
        last_ = now;
        outstanding_ = outstanding;
        cpuNow_ = cpuNs;
        // It accrues only while work is outstanding; it restarts at the transition from idle to outstanding, and when
        // the progress value moves.
        if (!outstanding || !wasOutstanding || progress != progress_) {
            progress_ = progress;
            stalled_ = {};
            cpuAtProgress_ = cpuNs;
            return false;
        }
        if (gap <= kObservedGap) stalled_ += gap;
        return stalled_ >= bound;
    }
    Clock::duration stalled() const { return stalled_; }
    // The process's CPU time from the observation that last saw progress to the latest one (ns).
    uint64_t cpuOverStall() const { return cpuNow_ > cpuAtProgress_ ? cpuNow_ - cpuAtProgress_ : 0; }

private:
    bool seen_ = false, outstanding_ = false;
    uint64_t progress_ = 0, cpuAtProgress_ = 0, cpuNow_ = 0;
    Clock::time_point last_{};
    Clock::duration stalled_{};
};

// What the core publishes for its backend's watchdog: stored by the core as it makes and delivers submissions, loaded by
// the watchdog's thread with no lock (the completion thread, which delivers, may be the thread that is stuck).
struct DeliveryProgress {
    std::atomic<uint64_t> made{0};       // the newest serial made (a submission or a mark)
    std::atomic<uint64_t> delivered{0};  // every serial up to it delivered (its hooks and waiters called)
    std::atomic<uint64_t> count{0};      // submissions delivered since the device opened (delivery's rate)
};

// The bound on delivery (gpu.h, "Nothing blocks without bound"): a submission made and not delivered, with no delivery
// progress for the bound, aborts by name, whether or not the device has ended it. Judged on the backend's watchdog
// thread, one observation per wake, from DeliveryProgress and the device's own count of what it has ended (read with
// no lock: a semaphore's or a shared event's value), so it holds when the completion thread is the one stuck. A user's
// hook gets no exemption: a hook that runs past the bound holds delivery, and the line names that case.
class DeliveryWatch {
public:
    using Clock = StallClock::Clock;
    static constexpr Clock::duration kRateWindow = std::chrono::seconds(60);
    // One observation. `deviceEnded`: the newest serial the device has ended. True once the bound is reached, with the
    // abort's line written to `line`.
    bool observe(const DeliveryProgress& p, uint64_t deviceEnded, Clock::time_point now, char* line, size_t size,
                 const char* api, Clock::duration bound = kStallBound, uint64_t cpuNs = processCpuNs());
    // Delivered in the last whole window of kRateWindow before now (delivery's rate), and since that window ended.
    uint64_t lastWindow() const { return lastWindow_; }
    // The periodic line, from the same wake (only where deliveryLinesAsked()): once `every` has passed since the last
    // line, the count delivered since it, the serial delivered through, and the count outstanding. Nothing while nothing
    // is outstanding and nothing was delivered since the last line, so an idle device stays silent. True with the line
    // written to `line`.
    bool periodic(const DeliveryProgress& p, Clock::time_point now, char* line, size_t size, const char* api,
                  Clock::duration every = kRateWindow);

private:
    StallClock stall_;
    bool marked_ = false;
    Clock::time_point markAt_{};
    uint64_t markCount_ = 0, lastWindow_ = 0;
    bool lined_ = false;
    Clock::time_point lineAt_{};
    uint64_t lineCount_ = 0;
};

// Whether this process asked for the periodic delivery line (PALLADION_GPU_DELIVERY_LINES=1: run_battery.sh and the
// test wrappers set it; a render's output never carries it otherwise).
bool deliveryLinesAsked();
// A watchdog's line on stderr, written only where the write cannot wait on a reader (a regular file, or fd 2 made
// non-blocking for the write): the watchdog's thread never blocks on a full pipe.
void watchdogWrite(const char* text, size_t n);

// The stamps a backend's observer of device ends writes (BackendImpl::observeDeviceEnds: a wait-only thread that takes no
// lock of the layer's and calls nothing of the core) and its delivering thread reads, by serial. The last `N` serials'
// stamps are kept. A stamp is read only if its slot names the serial on both sides of the read (the writer clears the
// slot's serial first), so a stamp overwritten by a serial N later, never written (the observer started late, or lost
// the race to the reader), or being written reads as none (0), never as a wrong time. More than N serials outstanding
// at once lose the oldest ones' stamps that way. Its premise: each serial is put at most once in a ring's lifetime (a
// device never reuses a serial), which is what makes a read right or none.
template <size_t N>
class EndStamps {
public:
    void put(uint64_t serial, uint64_t ns) {
        Slot& e = slots_[serial % N];
        e.serial.store(0);  // being written: a reader in between finds none
        e.ns.store(ns);
        e.serial.store(serial);
    }
    uint64_t get(uint64_t serial) const {
        const Slot& e = slots_[serial % N];
        if (e.serial.load() != serial) return 0;
        const uint64_t ns = e.ns.load();
        return e.serial.load() == serial ? ns : 0;
    }

private:
    struct Slot {
        std::atomic<uint64_t> serial{0}, ns{0};
    };
    std::array<Slot, N> slots_;
};

// The delivery watchdog's line (`api`: "vulkan", "metal" or "trace"), into `out` (snprintf's return).
int deliveryStallLine(char* out, size_t size, const char* api, const StallClock& stall, uint64_t delivered,
                      uint64_t made, uint64_t deviceEnded, uint64_t lastWindow, uint64_t sinceWindow,
                      StallClock::Clock::duration bound);

// The stall abort: a best-effort diagnostic on stderr that cannot block (a full pipe drops it), then abort(). On an
// Apple GPU an abort does not free a command buffer that loops: the process can stay in its exiting state, holding the
// GPU, for many minutes (gpu.h); the battery's script refuses to start behind such a process.
[[noreturn]] void stallAbort(const char* format, ...) __attribute__((format(printf, 1, 2)));


}  // namespace palladion::gpu::detail
