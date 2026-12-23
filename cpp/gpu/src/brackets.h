// The bracket check of Metal's timestamps (metal/device_mtl.mm; cpp/rhi's rule, rhi.h at writeTimestamp, carried).
// Plain C++ so the CPU tests judge it (tests/brackets_test.cpp).
//
// A Timestamp pass on Metal ends its commit, and a queued event wait after it holds back everything committed later
// until the sample is written. Metal's queued wait times out (measured 3.9 to 4.2 s on the mini, an Apple M2 Pro,
// macOS 27.0, in cpp/rhi's gpu-hang runs) and then releases the work behind it with no error, so a timestamp's bracket
// can break silently: work after it starts before the work before it ended. The commit feedback's GPU start and end
// times show it. A timestamp is good when every commit after it, of its own submission and of every submission
// committed before its own was seen to complete, started on the GPU no earlier than the latest end of the commits up
// to it; a time of 0 (one Metal did not report) refuses the timestamps that need it. When the GPU wrote the
// submission's last timestamp within kQueuedWaitHolds of its first commit, none of its queued waits can have timed out
// yet, so no later submission can have started inside a bracket and only its own commits are checked; past that, the
// later submissions' feedback is needed first.
#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace palladion::gpu::detail::brackets {

// About half the shortest release measured (3.9 s); cpp/rhi's gpu-hang job checks a queued wait still holds at 3 s.
constexpr double kQueuedWaitHolds = 2.0;

struct Submission {
    uint64_t serial = 0;
    double committedAt = 0;      // host seconds, its first commit
    uint64_t doneAtCommit = 0;   // the latest serial seen complete when it was committed
    std::vector<std::pair<double, double>> times;  // per commit: GPU start and end, host seconds (0: not reported)
    std::vector<uint32_t> stampCommits;            // per timestamp: the commit it ends
    bool complete = false;                         // its commit feedback is all in
};

// Whether `s` needs `later`'s feedback for its check: `later` was committed after `s` and before `s` was seen to
// complete.
inline bool concerns(const Submission& s, const Submission& later) {
    return later.serial > s.serial && later.doneAtCommit < s.serial;
}

// Per timestamp of `s` (complete), whether it is refused; none while a submission of `later` it needs is not complete.
// `later`: the submissions that concern it (concerns()).
inline std::optional<std::vector<bool>> refused(const Submission& s, const std::vector<const Submission*>& later) {
    constexpr double inf = std::numeric_limits<double>::infinity();
    const size_t n = s.times.size();
    double lastEnd = 0;
    for (uint32_t k : s.stampCommits)
        if (k < n) lastEnd = std::max(lastEnd, s.times[k].second);
    double after = inf;  // the earliest start of a later submission's commit (0: one is unknown)
    if (!(lastEnd > 0 && lastEnd - s.committedAt < kQueuedWaitHolds))
        for (const Submission* x : later) {
            if (!x->complete) return std::nullopt;
            for (const auto& t : x->times) after = t.first > 0 && after > 0 ? std::min(after, t.first) : 0.0;
        }
    std::vector<bool> out;
    out.reserve(s.stampCommits.size());
    for (uint32_t k : s.stampCommits) {
        bool broken = k >= n;
        double endSoFar = 0;
        for (uint32_t i = 0; i <= k && !broken; ++i)
            if (s.times[i].second > 0) endSoFar = std::max(endSoFar, s.times[i].second);
            else broken = true;
        double laterStart = after;
        for (size_t j = size_t(k) + 1; j < n && !broken && laterStart > 0; ++j)
            laterStart = s.times[j].first > 0 ? std::min(laterStart, s.times[j].first) : 0.0;
        out.push_back(broken || laterStart <= 0 || laterStart < endSoFar);  // a start equal to an end is in order
    }
    return out;
}

// The turns that commits of structure builds take among the Metal 4 queue's, each held to its place by queued waits
// (device_mtl.mm, Rays). A wait that ran out lets a commit start before the work that it follows has ended, and it runs
// out no sooner than kQueuedWaitHolds after it was queued. A start before that is in its turn whatever the reported
// times say: Metal gives those of two queues microseconds apart from the order the GPU kept.
struct Turns {
    double lastEnd = 0, lastBuildEnd = 0;  // of what has completed: on the Metal 4 queue, and of builds

    // Whether a submission's commits kept theirs; `built`, per commit. In the order of the submissions, each once.
    bool kept(double committedAt, const std::vector<std::pair<double, double>>& times, const std::vector<uint8_t>& built) {
        bool all = true;
        for (size_t i = 0; i < times.size(); ++i) {
            const auto [start, end] = times[i];
            if (start - committedAt >= kQueuedWaitHolds && start < (built[i] ? lastEnd : lastBuildEnd)) all = false;
            double& last = built[i] ? lastBuildEnd : lastEnd;
            last = std::max(last, end);
        }
        return all;
    }
};

}  // namespace palladion::gpu::detail::brackets
