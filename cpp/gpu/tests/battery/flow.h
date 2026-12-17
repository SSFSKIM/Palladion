// The M3 cases' helpers: a delayed workload, recording a list or a segment, a submission's outcome, csWrite's words.
#pragma once
#include <cstdio>

#include "battery.h"

namespace palladion::gpu::battery {

// A delayed GPU workload (the plan's M3: work submitted behind it waits on the queue): one frame of its own, one
// compute pass of `iters` rounds per thread over n words (csWrite: its bounds from the pushed block, the hang rule).
// Held until released; its serial. `hook`, when given, is its recording's onSegment hook, set before it is submitted
// (delivery is in serial order: a hook that holds the delivering thread holds the delivery of everything after it).
struct Busy {
    std::shared_ptr<Frame> frame;
    std::shared_ptr<Recording> rec;
    Serial serial = 0;
};
inline Busy submitBusy(Device& d, Pipeline& write, uint32_t n = 1u << 18, uint32_t iters = 20000,
                       std::function<void(SegmentEvent&)> hook = {}) {
    Builder b;
    const uint32_t S = b.scratch(uint64_t(n) * 4);
    b.compute({{S, W, kStageCompute}});
    const PassGraph g = b.build();
    Busy x;
    x.frame = testkit::admit(d, g);
    if (!x.frame) return x;
    x.rec = d.record(x.frame, g);
    if (hook) x.rec->onSegment(std::move(hook));
    List* l = x.rec->list(0);
    PassEncoder* e = l->compute(0);
    if (!e) return x;
    WritePush w;
    w.dst = e->address(0), w.n = n, w.iters = iters;
    e->dispatch(&write, &w, sizeof w, n / 64);
    e->end();
    l->end();
    const SegmentRef ref{x.rec, 0};
    x.serial = d.submit({&ref, 1});
    x.frame->release();
    return x;
}

// Records every pass of list `l` of `r` with `record`, and ends it.
inline bool recordList(Recording& r, const PassGraph& g, uint32_t l, Frame& f, const RecordFn& record) {
    List* list = r.list(l);
    if (!list) return false;
    for (uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p)
        if (!record(*list, p, f)) return false;
    return list->end();
}
// Records every list of segment `seg` and submits it alone; its serial (0: refused).
inline Serial recordAndSubmit(Device& d, const std::shared_ptr<Recording>& r, const PassGraph& g, uint32_t seg, Frame& f,
                              const RecordFn& record) {
    const SegmentDecl& sd = g.segments[seg];
    for (uint32_t l = sd.firstList; l < sd.firstList + sd.listCount; ++l)
        if (!recordList(*r, g, l, f, record)) return 0;
    const SegmentRef ref{r, seg};
    return d.submit({&ref, 1});
}

// The outcome of a submission, waited for (Completed, or the outcome wait() threw).
inline Outcome outcomeOf(Device& d, Serial s) {
    try {
        return d.wait(s).outcome;
    } catch (const SubmissionFailed& e) {
        return e.outcome;
    }
}

// The same, and when it is not Completed, the submission's text printed (Completion::what, as wait() throws it), which
// outcomeOf discards: a case's diagnostic for a failure it did not expect.
inline Outcome outcomeSaying(Device& d, Serial s, const char* where) {
    try {
        return d.wait(s).outcome;
    } catch (const SubmissionFailed& e) {
        std::printf("[gpu-battery] %s: submission %llu %s: %s\n", where, (unsigned long long)s, outcomeName(e.outcome),
                    e.what());
        std::fflush(stdout);
        return e.outcome;
    }
}

// csWrite's words for `salt` (no work rounds).
inline std::vector<uint32_t> written(uint32_t n, uint32_t salt) {
    std::vector<uint32_t> v(n);
    for (uint32_t i = 0; i < n; ++i) v[i] = mix(i, 0, salt, i);
    return v;
}

// A frame of no memory held admitted, so the device has a frame in flight and no idle point comes due on its reclaim
// thread (gpu.h, "Release": the idle step runs once no frame has been in flight for reclaimIdleMs). A case whose
// steady counts or pool figures must not depend on when that step comes due holds one across them; its release (or
// the holder's end) is the idle point.
inline std::shared_ptr<Frame> holdOpen(Device& d) {
    Admission a = d.admit(d.frameBudget(), Reservation{});
    if (!a.frame) ADD_FAILURE() << "a frame of no memory was not admitted: " << a.what;
    return a.frame;
}

}  // namespace palladion::gpu::battery
