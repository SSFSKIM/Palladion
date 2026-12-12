// The steady-frame loop (steady_test.cpp, rate_test.cpp): frames that each carry a staged upload, a texture slot and a
// readback, admitted, recorded and submitted with a bounded depth in flight, after a burst.
#pragma once
#include "flow.h"

#include <atomic>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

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
    std::atomic<uint32_t> salt{1};
    std::atomic<bool> failed{false};
    std::string why;  // the first failure's (under failM)
    std::mutex failM;

    void fail(std::string w) {
        std::lock_guard<std::mutex> l(failM);
        if (!failed) why = std::move(w);
        failed = true;
    }
    // A frame of `s` before its submission: admitted, its upload's range allocated and its staging taken and written.
    struct Pending {
        PassGraph g;
        Admission a;
        std::shared_ptr<ResidentRange> range;
        std::shared_ptr<Staged> staged;
    };
    bool prepare(const Shape& s, Pending& f) {
        f.g = frameGraph(s);
        f.a = d.admit(d.frameBudget(), d.need(f.g));
        if (!f.a.frame) return fail("a frame was not admitted: " + f.a.what), false;
        // The upload: a range of its own, staged and committed.
        f.range = d.allocate(d.residentBudget(), kN * 4, "upload");
        f.staged = d.stage(f.range);
        if (!f.staged || f.staged->bytes().empty()) return fail("no staging memory"), false;
        std::memset(f.staged->bytes().data(), int(salt.load() & 0xFF), f.staged->bytes().size());
        return true;
    }
    // Its copy committed, its graph recorded and submitted.
    Serial submit(const Shape& s, Pending& f) {
        if (!f.staged->commit()) return fail("the staged copy was not committed"), 0;
        auto rec = d.record(f.a.frame, f.g);
        const Pin pin = rec->pin(f.range);
        List* l = rec->list(0);
        PassEncoder* e = l ? l->compute(0) : nullptr;
        if (!e) return fail("the pass did not open: " + rec->refusal()), 0;
        DiffPush p;
        p.n = uint32_t(s.scratchWords), p.width = s.width, p.salt = salt.fetch_add(1);
        p.src0 = pin.address, p.dst = e->address(0), p.texOut = e->handle(1);
        p.flags = kReadSrc0 | kWriteDst | kWriteTex;
        e->dispatch(&mix, &p, sizeof p, (p.n + 63) / 64);
        e->end();
        if (!l->copy(1, 0, 0, s.scratchWords * 4) || !l->end()) return fail("the copy failed: " + rec->refusal()), 0;
        const SegmentRef ref{rec, 0};
        const Serial serial = d.submit({&ref, 1});
        if (!serial) return fail("not submitted: " + rec->refusal()), 0;
        return serial;
    }
    // One frame of `s`, submitted; its frame released as soon as it is (it finishes when its recording is done).
    Serial frame(const Shape& s) {
        Pending f;
        if (!prepare(s, f)) return 0;
        const Serial serial = submit(s, f);
        if (f.a.frame) f.a.frame->release();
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
    // `n` frames, cycling through `shapes`, recorded and submitted by `workers` threads at once, with at most `depth` in
    // flight between them (a frame's slot comes back when its completion is delivered). One worker is run().
    void runWorkers(const std::vector<Shape>& shapes, uint32_t n, uint32_t depth, uint32_t workers) {
        if (workers <= 1) return run(shapes, n, depth);
        struct Slots {  // outlives the callbacks that give a slot back
            std::mutex m;
            std::condition_variable cv;
            uint32_t out = 0, bad = 0;
        };
        auto slots = std::make_shared<Slots>();
        std::atomic<uint32_t> next{0};
        std::vector<std::thread> ts;
        for (uint32_t w = 0; w < workers; ++w)
            ts.emplace_back([&, slots] {
                for (uint32_t i; (i = next.fetch_add(1)) < n && !failed;) {
                    {
                        std::unique_lock<std::mutex> l(slots->m);
                        slots->cv.wait(l, [&] { return slots->out < depth; });
                        ++slots->out;
                    }
                    const Serial s = frame(shapes[i % shapes.size()]);
                    if (!s) {
                        std::lock_guard<std::mutex> l(slots->m);
                        --slots->out;
                        slots->cv.notify_all();
                        continue;
                    }
                    d.onComplete(s, [slots](const Completion& c) {
                        std::lock_guard<std::mutex> l(slots->m);
                        --slots->out;
                        if (c.outcome != Outcome::Completed) ++slots->bad;
                        slots->cv.notify_all();
                    });
                }
            });
        for (std::thread& t : ts) t.join();
        std::unique_lock<std::mutex> l(slots->m);
        slots->cv.wait(l, [&] { return slots->out == 0; });
        if (slots->bad) fail("a frame did not complete");
    }
    // `n` frames at once (a burst), then every one waited for. The burst is the loop's peak whatever the device's
    // speed, and without holding the completion thread: every frame is admitted and its staging taken before any copy
    // is committed, and every frame and range is held until the last is submitted, so nothing of one comes back for a
    // later frame of the burst to reuse.
    void burst(const Shape& s, uint32_t n) {
        std::vector<Pending> fs(n);
        uint32_t ready = 0;
        while (ready < n && prepare(s, fs[ready])) ++ready;
        for (uint32_t i = 0; i < ready && !failed; ++i)
            if (const Serial x = submit(s, fs[i])) inFlight.push_back(x);
        for (Pending& f : fs)
            if (f.a.frame) f.a.frame->release();
        fs.clear();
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
