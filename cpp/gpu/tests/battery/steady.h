// The steady-frame loop (steady_test.cpp, rate_test.cpp): frames that each carry a staged upload, a texture slot and a
// readback, admitted, recorded and submitted with a bounded depth in flight, after a burst.
#pragma once
#include "flow.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <thread>
#include <vector>

namespace palladion::gpu::battery {

// Words of a frame's upload, and of the larger shape's scratch slot and readback: a burst of eight frames holds more
// than the pools' 16 MiB floors, so the idle point has something to trim.
inline constexpr uint32_t kN = 1u << 20;

// The driver calls of a steady loop on a frame's path, by class (testkit.h, DriverClass): none of any class but the two
// validation-only ones. Metal under its API validation layer takes a fresh argument table for each encoder and never
// pools it, so there the validation tables made equal the encoders begun exactly; under any validation it takes a fresh
// command buffer for each it records (the layer's defect on a reused one), so there some are made and released; everywhere
// else (Vulkan, an unvalidated Metal device, a trace device) both are zero as well. A trace device counts only memory and textures: no CPU flow can show a
// per-encoder object made on Metal's frame path, only a Metal device's validated and cost passes do.
inline void expectSteadyCounts(Device& d, const testkit::DriverCounts& c, const std::string& where) {
    using testkit::DriverClass;
    const bool metal = testkit::runsKernels(d) && d.facts().backend == Backend::Metal;
    const uint64_t tables = c.madeOnFramePath(DriverClass::ValidationArgumentTable);
    const uint64_t fresh = c.madeOnFramePath(DriverClass::ValidationCommandBuffer);
    EXPECT_EQ(c.onFramePathExceptValidation(), 0u) << where << ": " << c.describe();
    EXPECT_EQ(tables, metal && d.validationState().api ? c.encodersOnFramePath() : 0u) << where << ": " << c.describe();
    if (metal && d.validationState().on()) EXPECT_GT(fresh, 0u) << where << ": no fresh command buffer under validation";
    else EXPECT_EQ(fresh, 0u) << where << ": " << c.describe();
    if (metal) EXPECT_GT(c.encodersOnFramePath(), 0u) << where << ": no encoder counted";
}
// The log's line of the same counts: every class made or released on a frame's path, the validation tables always.
inline void printSteadyCounts(const char* arm, const testkit::DriverCounts& c) {
    using testkit::DriverClass;
    std::string classes;
    for (size_t k = 0; k < testkit::kDriverClasses; ++k) {
        const auto cls = DriverClass(k);
        const uint64_t made = c.madeOnFramePath(cls), released = c.releasedOnFramePath(cls);
        if (!made && !released && cls != DriverClass::ValidationArgumentTable &&
            cls != DriverClass::ValidationCommandBuffer)
            continue;
        classes += (classes.empty() ? "" : "; ") + std::string(testkit::driverClassName(cls)) + " made " +
                   std::to_string(made) + " released " + std::to_string(released);
    }
    std::printf("[gpu-battery] %s: %s: on a frame's path by class: %s; encoders %llu\n", testkit::executor().c_str(),
                arm, classes.c_str(), (unsigned long long)c.encodersOnFramePath());
}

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

// The untimed arms' check of what a frame computed: each frame's readback, read in its segment's hook, reduced to a
// digest kept by its salt, which the case compares with the CPU model's (expected()) once the arm is over, off the
// completion thread. A frame's bytes are a function of its salt alone (its upload holds the salt's low byte), so frames
// of one salt are the same frames in every arm.
struct FrameCheck {
    std::mutex m;
    std::vector<std::pair<uint32_t, uint64_t>> seen;  // (salt, digest), in delivery order
    static uint64_t digest(std::span<const uint32_t> w) {
        uint64_t h = 0;
        for (size_t i = 0; i < w.size(); ++i) h += (uint64_t(w[i]) + 1) * (0x9E3779B97F4A7C15ull ^ uint64_t(i));
        return h ^ w.size();
    }
    // What csMix writes for a frame of `salt` (kReadSrc0, no second source, no texture read, no busy iterations).
    static uint64_t expected(uint32_t salt, uint64_t words) {
        const uint32_t a = (salt & 0xFF) * 0x01010101u;
        std::vector<uint32_t> w(words);
        for (uint64_t i = 0; i < words; ++i) w[i] = mix(a, 0, salt, uint32_t(i));
        return digest(w);
    }
    // The frames of salts the model disagrees with, and how many were seen (it clears what it read). Words 0: nothing
    // ran kernels, so nothing is compared.
    std::pair<uint64_t, uint64_t> wrong(uint64_t words) {
        std::lock_guard<std::mutex> l(m);
        std::unordered_map<uint32_t, uint64_t> model;
        uint64_t bad = 0;
        for (auto [salt, h] : words ? seen : decltype(seen){}) {
            auto it = model.find(salt);
            if (it == model.end()) it = model.emplace(salt, expected(salt, words)).first;
            bad += h != it->second;
        }
        const uint64_t n = seen.size();
        seen.clear();
        return {bad, n};
    }
};

struct Loop {
    Loop(Device& d, Pipeline& mix) : d(d), mix(mix) {}
    Device& d;
    Pipeline& mix;
    FrameCheck* check = nullptr;  // the untimed arms only: a timed arm reads nothing back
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
        uint32_t salt = 0;  // its upload holds the salt's low byte
    };
    bool prepare(const Shape& s, Pending& f) {
        f.g = frameGraph(s);
        f.a = d.admit(d.frameBudget(), d.need(f.g));
        if (!f.a.frame) return fail("a frame was not admitted: " + f.a.what), false;
        // The upload: a range of its own, staged and committed.
        f.range = d.allocate(d.residentBudget(), kN * 4, "upload");
        f.staged = d.stage(f.range);
        if (!f.staged || f.staged->bytes().empty()) return fail("no staging memory"), false;
        f.salt = salt.fetch_add(1);
        std::memset(f.staged->bytes().data(), int(f.salt & 0xFF), f.staged->bytes().size());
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
        p.n = uint32_t(s.scratchWords), p.width = s.width, p.salt = f.salt;
        p.src0 = pin.address, p.dst = e->address(0), p.texOut = e->handle(1);
        p.flags = kReadSrc0 | kWriteDst | kWriteTex;
        e->dispatch(&mix, &p, sizeof p, (p.n + 63) / 64);
        e->end();
        if (!l->copy(1, 0, 0, s.scratchWords * 4) || !l->end()) return fail("the copy failed: " + rec->refusal()), 0;
        if (check) {
            // The submission holds the recording while its hook runs, so the hook holds no reference of its own.
            Recording* r = rec.get();
            rec->onSegment([this, r, salt = f.salt](SegmentEvent&) {
                const auto b = r->readback(2);
                const uint64_t h = b.empty() ? 0 : FrameCheck::digest({reinterpret_cast<const uint32_t*>(b.data()), b.size() / 4});
                std::lock_guard<std::mutex> l(check->m);
                check->seen.emplace_back(salt, h);
            });
        }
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
    // `n` frames at once (a burst), then every one waited for: the pools' provision for a loop of depth up to `n`,
    // from that declared bound rather than from what a loop happened to reach. First a small submission holds the
    // completion thread in its hook: that thread ends submissions and delivers them (Derived sync: no submit waits for
    // a delivery), so nothing submitted after it ends until the hold goes. Then every frame is admitted and its staging
    // taken, and each in turn has its copy committed, its graph recorded and its own submission, as a loop does it: so
    // what rides a frame's submission (its copy, its new or reused textures' transitions in the submission's head) is
    // its own, as in the loop, and every frame's memory, staging and command buffers (its list's, its copy's, its
    // submission's glue) are held at once whatever the device's speed. A frame's command buffers go back when its
    // submission ends, before its delivery, so a loop whose slot comes back with the delivery never holds more than
    // its depth's.
    void burst(const Shape& s, uint32_t n) {
        std::atomic<bool> holding{false}, go{false};
        struct Let {  // the hold goes on every path, so the device can drain
            std::atomic<bool>& g;
            ~Let() { g = true; }
        } let{go};
        {
            Builder h;
            h.fill(h.scratch(256));
            const PassGraph hg = h.build();
            Admission ha = d.admit(d.frameBudget(), d.need(hg));
            if (!ha.frame) return fail("the burst's hold was not admitted: " + ha.what);
            auto hr = d.record(ha.frame, hg);
            hr->onSegment([&holding, &go](SegmentEvent&) {
                holding = true;
                while (!go.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            });
            const Serial hs = recordAndSubmit(d, hr, hg, 0, *ha.frame,
                                              [](List& l, uint32_t p, Frame&) { return l.fill(p, 0, 256, 0); });
            ha.frame->release();
            if (!hs) return fail("the burst's hold was not submitted: " + hr->refusal());
            inFlight.push_back(hs);
            while (!holding.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        std::vector<Pending> fs(n);
        uint32_t ready = 0;
        while (ready < n && !failed && prepare(s, fs[ready])) ++ready;
        for (uint32_t i = 0; i < ready && !failed; ++i)
            if (const Serial x = submit(s, fs[i])) inFlight.push_back(x);
        for (Pending& f : fs)
            if (f.a.frame) f.a.frame->release();
        fs.clear();
        go = true;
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
