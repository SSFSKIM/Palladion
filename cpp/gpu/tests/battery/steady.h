// The steady-frame loop (steady_test.cpp, rate_test.cpp): frames that each carry a staged upload, a texture slot and a
// readback, admitted, recorded and submitted with a bounded depth in flight, after a burst.
#pragma once
#include "flow.h"

#include <condition_variable>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>

namespace palladion::gpu::battery {

// Words of a frame's upload, and of the larger shape's scratch slot and readback: a burst of eight frames holds more
// than the pools' 16 MiB floors, so the idle point has something to trim.
inline constexpr uint32_t kN = 1u << 20;

struct Shape {
    Format format = Format::R32Uint;
    uint32_t width = 64, height = 64;
    uint64_t scratchWords = kN;
};

// A frame: one compute pass that reads the frame's upload (pinned) and writes a scratch slot and a storage texture,
// then a copy of the scratch slot to a readback slot.
inline PassGraph frameGraph(const Shape& s) {
    Builder b;
    const uint32_t S = b.scratch(s.scratchWords * 4);
    const uint32_t T = b.texture(kTexStorage | kTexSampled, s.format, s.width, s.height);
    const uint32_t R = b.readback(s.scratchWords * 4);
    b.compute({{S, W, kStageCompute}, {T, W, kStageCompute}});
    b.copy(S, R);
    return b.build();
}

struct Loop {
    Loop(Device& d, Pipeline& mix) : d(d), mix(mix) {}
    Device& d;
    Pipeline& mix;
    std::deque<Serial> inFlight;
    uint32_t salt = 1;
    bool failed = false;
    std::string why;

    void fail(std::string w) {
        if (!failed) why = std::move(w);
        failed = true;
    }
    // One frame of `s`, submitted; its frame released as soon as it is (it finishes when its recording is done).
    // `hook`, when given, is its segment's onSegment hook.
    Serial frame(const Shape& s, std::function<void(SegmentEvent&)> hook = {}) {
        const PassGraph g = frameGraph(s);
        Admission a = d.admit(d.frameBudget(), d.need(g));
        if (!a.frame) return fail("a frame was not admitted: " + a.what), 0;
        // The upload: a range of its own, staged and committed.
        auto range = d.allocate(d.residentBudget(), kN * 4, "upload");
        auto staged = d.stage(range);
        if (!staged || staged->bytes().empty()) return fail("no staging memory"), 0;
        std::memset(staged->bytes().data(), int(salt & 0xFF), staged->bytes().size());
        if (!staged->commit()) return fail("the staged copy was not committed"), 0;
        auto rec = d.record(a.frame, g);
        if (hook) rec->onSegment(std::move(hook));
        const Pin pin = rec->pin(range);
        List* l = rec->list(0);
        PassEncoder* e = l ? l->compute(0) : nullptr;
        if (!e) return fail("the pass did not open: " + rec->refusal()), 0;
        DiffPush p;
        p.n = uint32_t(s.scratchWords), p.width = s.width, p.salt = salt++;
        p.src0 = pin.address, p.dst = e->address(0), p.texOut = e->handle(1);
        p.flags = kReadSrc0 | kWriteDst | kWriteTex;
        e->dispatch(&mix, &p, sizeof p, (p.n + 63) / 64);
        e->end();
        if (!l->copy(1, 0, 0, s.scratchWords * 4) || !l->end()) return fail("the copy failed: " + rec->refusal()), 0;
        const SegmentRef ref{rec, 0};
        const Serial serial = d.submit({&ref, 1});
        if (!serial) return fail("not submitted: " + rec->refusal()), 0;
        a.frame->release();
        return serial;
    }
    // `n` frames, cycling through `shapes`, with at most `depth` in flight.
    void run(const std::vector<Shape>& shapes, uint32_t n, uint32_t depth) {
        for (uint32_t i = 0; i < n && !failed; ++i) {
            while (inFlight.size() >= depth) {
                if (outcomeOf(d, inFlight.front()) != Outcome::Completed) fail("a frame did not complete");
                inFlight.pop_front();
            }
            if (const Serial s = frame(shapes[i % shapes.size()])) inFlight.push_back(s);
        }
        drain();
    }
    // `n` frames at once (a burst), then every one waited for. The burst is the loop's peak whatever the device's
    // speed: the first frame's hook holds every delivery (they are in serial order) until the last frame is submitted,
    // so no frame's memory, staging or image comes back for a later frame of the burst to reuse.
    void burst(const Shape& s, uint32_t n) {
        struct Gate {
            std::mutex m;
            std::condition_variable cv;
            bool open = false;
        };
        auto gate = std::make_shared<Gate>();
        for (uint32_t i = 0; i < n && !failed; ++i) {
            std::function<void(SegmentEvent&)> hold;
            if (i == 0 && n > 1)
                hold = [gate](SegmentEvent&) {
                    std::unique_lock<std::mutex> l(gate->m);
                    gate->cv.wait(l, [&] { return gate->open; });
                };
            if (const Serial x = frame(s, std::move(hold))) inFlight.push_back(x);
        }
        {
            std::lock_guard<std::mutex> l(gate->m);
            gate->open = true;
        }
        gate->cv.notify_all();
        drain();
    }
    void drain() {
        while (!inFlight.empty()) {
            if (outcomeOf(d, inFlight.front()) != Outcome::Completed) fail("a frame did not complete");
            inFlight.pop_front();
        }
    }
};

}  // namespace palladion::gpu::battery
