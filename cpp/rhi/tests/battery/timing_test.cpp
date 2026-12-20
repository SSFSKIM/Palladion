// GPU time (K2): what Caps::timestamps promises, that a pair of writeTimestamp calls brackets the work recorded
// between them, alone and with other submissions in flight, and that timestamps in flight do not exhaust the device.
// On Metal the command buffer's own timestamps failed both: a load behind other work in flight read a fraction of
// its duration (down to 1%), and a few dozen submissions in flight that wrote timestamps exhausted the process's
// counter heaps.
//
// The GPU's clock follows its load: one load read 2.2, 1.3, then 0.7 ms within 25 ms of a series kept in flight (M1
// Max), and a GPU left idle between submissions slows again. So the cases time loads in one series of submissions
// that runs back to back behind warm-up loads, and their bounds are wide: a failure is a timestamp that does not wait
// for the work before it, not a slow run. On Metal the series waits behind a gate until all of it is recorded (the
// host's CPU is shared and can lag the GPU by tens of ms); elsewhere the warm-up loads cover the recording.
#include "battery.h"
#include "palladion/shaders/pld_rhi_battery_shaders.h"

#ifdef __APPLE__
#include "gate.h"
#include "metal_hooks.h"
#include "pass_start.h"
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

namespace battery {
namespace {

namespace sh = palladion::rhi::battery;

constexpr uint32_t kThreads = 1u << 18;
constexpr uint32_t kWarmLoads = 48;
constexpr uint32_t kSide = 1024;  // the render load's target
// Bounds on the GPU work a case asks for, whatever its timestamps read: calibration stops at kCalibrationLimit (a
// device whose timestamps never read 2 ms by then fails the case), and no load runs more than kMaxLoad iterations
// (about 16 to 32 times a calibrated load), so broken timestamps cannot start a dispatch that runs for seconds on a
// shared GPU.
constexpr uint32_t kCalibrationLimit = 1u << 16;
constexpr uint32_t kMaxLoad = 1u << 20;

class Timing : public Case {
protected:
    void SetUp() override {
        Case::SetUp();
        if (IsSkipped() || HasFatalFailure()) return;
        if (!dev().caps().timestamps) GTEST_SKIP() << "no timestamps on this device";
        layouts_ = layouts(sh::timing());
        ComputePipelineDesc d;
        d.compute = {module(sh::timing()), "csLoad"};
        d.bindGroupLayouts = layouts_;
        d.label = "load";
        load_ = pipeline(d);
        out_ = buffer(kThreads * 4, kBufStorage, "load-out");
        ASSERT_TRUE(load_ && out_);
        renderLayouts_ = layouts(sh::timing_render());
        ShaderModule* rm = module(sh::timing_render());
        const ColorTargetState targets[] = {colorTarget(Format::RGBA8Unorm)};
        RenderPipelineDesc rp;
        rp.vertex = {rm, "vsCover"};
        rp.fragment = {rm, "fsLoad"};
        rp.bindGroupLayouts = renderLayouts_;
        rp.colorTargets = targets;
        rp.label = "render-load";
        renderLoad_ = pipeline(rp);
        target_ = texture({Format::RGBA8Unorm, kSide, kSide, 1, kTexRenderAttachment, "render-load-target"});
        ASSERT_TRUE(renderLoad_ && target_);
    }
    // The bind group of a load of n iterations per thread (or fragment), made (and its uniforms uploaded) by the
    // first use of n.
    BindGroup* groupFor(uint32_t n, bool render = false) {
        BindGroup*& g = (render ? renderGroups_ : groups_)[n];
        if (!g) {
            const uint32_t u[4] = {n, 0, 0, 0};
            Buffer* ub = buffer(16, kBufUniform | kBufCopyDst, "load-n", u);
            g = render ? group(renderLayouts_[0], {bindBuffer(0, ub)}, "render-load")
                       : group(layouts_[0], {bindBuffer(0, ub), bindBuffer(1, out_)}, "load");
        }
        return g;
    }
    // A compute load of n iterations per thread. Every compute load writes one buffer, so the backend orders the
    // compute loads of successive submissions, as it orders the passes of frames in flight on their render targets.
    void compute(CommandEncoder* enc, uint32_t n) {
        ASSERT_LE(n, kMaxLoad) << "a load beyond the cases' bound";
        BindGroup* g = groupFor(n);
        BindGroup* gs[] = {g};
        ComputePass* c = enc->beginComputePass({gs, "load"});
        c->setPipeline(load_);
        c->setBindGroup(0, g);
        c->dispatch(kThreads / 64);
        c->end();
    }
    // A render load of n iterations per fragment over the target, which no compute load touches: nothing orders it
    // after a compute load.
    void render(CommandEncoder* enc, uint32_t n) {
        ASSERT_LE(n, kMaxLoad) << "a load beyond the cases' bound";
        BindGroup* g = groupFor(n, true);
        BindGroup* gs[] = {g};
        ColorAttachment ca[1];
        ca[0].texture = target_;
        RenderPassDesc rp;
        rp.color = ca;
        rp.bindGroups = gs;
        rp.label = "render-load";
        RenderPass* r = enc->beginRenderPass(rp);
        r->setPipeline(renderLoad_);
        r->setBindGroup(0, g);
        r->draw(3, 1, 0, 0);
        r->end();
    }
    // A submission of [timestamp, a compute load of n (none when 0), timestamp].
    SubmitSerial record(uint32_t n) {
        return recordWith([&](CommandEncoder* enc) {
            if (n) compute(enc, n);
        });
    }
    // A submission of [before, timestamp, during, timestamp].
    template <class During>
    SubmitSerial recordWith(During during, const std::function<void(CommandEncoder*)>& before = {}) {
        CommandEncoder* enc = dev().beginCommands();
        if (before) before(enc);
        EXPECT_EQ(enc->writeTimestamp(), 0u);
        during(enc);
        EXPECT_EQ(enc->writeTimestamp(), 1u);
        return dev().submit(enc);
    }
    struct Stamps {
        uint64_t begin = 0, end = 0;
        uint64_t ns() const { return end - begin; }
    };
    // A submission's pair, once it completed: both written (nonzero), the end not before the beginning.
    Stamps stamps(SubmitSerial s) {
        dev().wait(s);
        uint64_t ts[2] = {};
        EXPECT_TRUE(dev().readTimestamps(s, ts));
        EXPECT_TRUE(ts[0] && ts[1] >= ts[0]) << "a pair read " << ts[0] << ", " << ts[1];
        return {ts[0], ts[1] >= ts[0] ? ts[1] : ts[0]};
    }
    // The stamps of every submission `record` makes, as one series of submissions in flight behind kWarmLoads compute
    // loads of `warm` (whose stamps are not returned).
    std::vector<Stamps> series(size_t count, const std::function<SubmitSerial(size_t)>& recordOne, uint32_t warm) {
        groupFor(warm);
#ifdef __APPLE__
        std::unique_ptr<QueueGate> gate;
        if (dev().caps().backend == Backend::Metal) {
            gate = std::make_unique<QueueGate>(dev());
            gate->close();
        }
#endif
        std::vector<SubmitSerial> s;
        for (uint32_t i = 0; i < kWarmLoads; ++i) record(warm);
        for (size_t k = 0; k < count; ++k) s.push_back(recordOne(k));
#ifdef __APPLE__
        if (gate) gate->open();
#endif
        // Read once all of it has completed: a submission's check may wait for those after it (rhi.h, readTimestamps).
        dev().wait(s.back());
        std::vector<Stamps> out;
        for (SubmitSerial x : s) out.push_back(stamps(x));
        return out;
    }
    std::vector<Stamps> series(const std::vector<uint32_t>& loads, uint32_t warm) {
        for (uint32_t n : loads) groupFor(n);
        return series(loads.size(), [&](size_t k) { return record(loads[k]); }, warm);
    }
    // Iterations for a load of at least 2 ms timed alone (0, and a failure, when no reading gets there).
    uint32_t calibrate(bool renderLoad = false) {
        for (uint32_t n = 256; n <= kCalibrationLimit; n *= 2) {
            const SubmitSerial s = renderLoad ? recordWith([&](CommandEncoder* e) { render(e, n); }) : record(n);
            if (stamps(s).ns() >= 2'000'000) return n;
        }
        ADD_FAILURE() << "no load up to " << kCalibrationLimit << " iterations read 2 ms";
        return 0;
    }
    std::vector<BindGroupLayout*> layouts_, renderLayouts_;
    ComputePipeline* load_ = nullptr;
    RenderPipeline* renderLoad_ = nullptr;
    Buffer* out_ = nullptr;
    Texture* target_ = nullptr;
    std::map<uint32_t, BindGroup*> groups_, renderGroups_;
};

// Reads s's timestamps; entries whose check waits for later submissions (kTimestampNotYet) are read again once `last`,
// the newest submission, has completed.
bool readSettled(Device& d, SubmitSerial s, std::span<uint64_t> out, SubmitSerial last) {
    if (d.readTimestamps(s, out)) return true;
    if (std::find(out.begin(), out.end(), Device::kTimestampNotYet) == out.end()) return false;
    d.wait(last);
    return d.readTimestamps(s, out);
}

uint64_t least(const std::vector<uint64_t>& v) { return *std::min_element(v.begin(), v.end()); }
uint64_t median(std::vector<uint64_t> v) {
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

// What the bounds rest on. The defect these cases catch is a timestamp that does not wait for the work before it: on
// Metal the command buffer's own timestamp read a load at 0.0074 to 0.016 of its time, and four times a load at about
// twice. What a correct pair reads moves too, with no defect: the GPU's clock follows its load (one load read 2.2,
// 1.3, then 0.7 ms as the clock rose), and other processes' GPU work, time-sliced in, adds to a reading (under a
// competing load on the M1 Max, one load of a series read 0.41 of the series' median, and twice the load's least
// reading 0.68 of the load's). So each bound sits an order of magnitude from the defect's reading and several times
// beyond what external load did: the cases judge only what the defect breaks by orders of magnitude.

// A load reads far longer than nothing, and sixteen times the load reads 4 to 64 times as long (the least of five
// readings each, in one series): a pair that brackets nothing (KosmicKrisp's) reads the same whatever the load. A
// time slice of other work adds up to about 8 ms to a reading (seen under a competing load), so the load is at least
// 8 ms: then sixteen times it reads at least 8 times as long, slice or not.
TEST_F(Timing, ATimestampPairBracketsTheLoadBetweenThem) {
    const uint32_t c = calibrate();
    ASSERT_NE(c, 0u);
    uint32_t n = std::min(4 * c, kMaxLoad / 16);  // at least c (kCalibrationLimit), and 16 n within the bound
    uint64_t t0 = 0, t1 = 0, t16 = 0;
    // Under validation, or with another process's GPU work time-sliced between its two encoders, an empty pair reads
    // up to about 1 ms, so the load grows until it reads well above that.
    for (int tries = 0; tries < 4 && 16 * n <= kMaxLoad; ++tries, n *= 2) {
        std::vector<uint32_t> loads;
        for (int i = 0; i < 5; ++i) loads.insert(loads.end(), {0, n, 16 * n});
        const std::vector<Stamps> t = series(loads, n);
        std::vector<uint64_t> by[3];
        for (size_t i = 0; i < t.size(); ++i) by[i % 3].push_back(t[i].ns());
        t0 = least(by[0]), t1 = least(by[1]), t16 = least(by[2]);
        if (t1 > 20 * t0) break;
    }
    recordGpuTime("timing-empty", t0);
    recordGpuTime("timing-load", t1);
    EXPECT_GT(t1, 10 * t0) << "a load against none: " << t1 << " ns against " << t0 << " ns (load " << n / 2 << ", calibrated "
                           << c << ")";
    const double r = double(t16) / double(t1);
    EXPECT_TRUE(r > 4 && r < 64) << "sixteen times the load reads " << r << " times as long";
}

// Loads in flight, one behind another: each reads more than a twentieth of its series' median. The command buffer's
// timestamps read some of them at about a hundredth, in most series but not all (it depends on how far the CPU's
// recording runs ahead), so there are four series.
TEST_F(Timing, ATimestampPairBracketsItsLoadWithOtherSubmissionsInFlight) {
    const uint32_t n = calibrate();
    ASSERT_NE(n, 0u);
    for (int round = 0; round < 4; ++round) {
        const std::vector<Stamps> t = series(std::vector<uint32_t>(8, 4 * n), n);
        std::vector<uint64_t> ns;
        for (const Stamps& s : t) ns.push_back(s.ns());
        const uint64_t med = median(ns);
        for (size_t k = 0; k < t.size(); ++k)
            EXPECT_GT(double(ns[k]), 0.05 * double(med))
                << "series " << round << ": submission " << k << " in flight reads " << ns[k] << " ns of a median " << med;
    }
}

// A pair brackets work that nothing orders after the work before it: a render load after an independent compute load
// reads at least a tenth of what it reads submitted alone (the clock and other processes' work move a reading by a few
// times). A timestamp that waits for the earlier work, while the later work does not wait for the timestamp, lets the
// render load run beside the compute load and outside the pair: on Metal it then read the render load at about a
// hundredth of its time, behind a compute load in the same submission or in the one before.
TEST_F(Timing, ATimestampPairBracketsIndependentWorkAfterIt) {
    const uint32_t n = calibrate(), m = calibrate(true);
    ASSERT_TRUE(n && m);
    uint64_t own = ~0ull;
    for (int i = 0; i < 3; ++i) own = std::min(own, stamps(recordWith([&](CommandEncoder* e) { render(e, m); })).ns());
    groupFor(8 * n);
    for (int round = 0; round < 2; ++round) {
        const std::vector<Stamps> t = series(
            6,
            [&](size_t) {
                return recordWith([&](CommandEncoder* e) { render(e, m); },
                                  [&](CommandEncoder* e) { compute(e, 8 * n); });
            },
            n);
        for (size_t k = 0; k < t.size(); ++k)
            EXPECT_GT(double(t[k].ns()), 0.1 * double(own))
                << "series " << round << ": the render load after a compute load reads " << t[k].ns()
                << " ns, alone " << own;
    }
}

// A timestamp precedes the work recorded after it, on the GPU's own clock: a pass recorded right after a timestamp
// starts no earlier than the timestamp, after a compute load and after the pair around a shorter one (Metal only: the
// pass's start is a native render pass's own timestamp, pass_start.h). A barrier after the timestamp's own dispatch did
// not show the gap here, but Metal promises no stage for the sample; without anything after the timestamp, the pass
// after it started before it in 75 to 100% of submissions, by up to 2 ms.
TEST_F(Timing, ATimestampPrecedesTheWorkAfterIt) {
#ifdef __APPLE__
    if (dev().caps().backend != Backend::Metal) GTEST_SKIP() << "Metal only (a native pass's own timestamp)";
    PassStart starts(dev());
    ASSERT_TRUE(starts.ok()) << "the pass-start observer: " << starts.error();
    const uint32_t n = calibrate();
    ASSERT_NE(n, 0u);
    groupFor(n / 4);
    int64_t least = INT64_MAX;
    for (int k = 0; k < 16; ++k) {
        CommandEncoder* enc = dev().beginCommands();
        compute(enc, n);
        ASSERT_EQ(enc->writeTimestamp(), 0u);
        const uint32_t b = starts.record(enc);
        compute(enc, n / 4);
        ASSERT_EQ(enc->writeTimestamp(), 1u);
        const uint32_t d = starts.record(enc);
        ASSERT_TRUE(b != ~0u && d != ~0u);
        const SubmitSerial s = dev().submit(enc);
        dev().wait(s);
        uint64_t ts[2] = {};
        ASSERT_TRUE(dev().readTimestamps(s, ts));
        const std::vector<uint64_t> p = starts.read();
        ASSERT_TRUE(p[b] && p[d]) << "a pass's start was not written";
        EXPECT_GE(p[b], ts[0]) << "submission " << k << ": the pass after the opening timestamp started "
                               << ts[0] - p[b] << " ns before it";
        EXPECT_GE(p[d], ts[1]) << "submission " << k << ": the pass after the closing timestamp started "
                               << ts[1] - p[d] << " ns before it";
        least = std::min({least, int64_t(p[b]) - int64_t(ts[0]), int64_t(p[d]) - int64_t(ts[1])});
        starts.reset();
    }
    recordObservation("timing.pass-after-timestamp-least-ns", std::to_string(least));
#else
    GTEST_SKIP() << "Metal only (a native pass's own timestamp)";
#endif
}

// More submissions in flight than a process has counter heaps (32 on Metal), each writing timestamps: every one is
// recorded and read, every timestamp written, without an error. (Fewer than the 256 submissions whose timestamps stay
// readable.)
TEST_F(Timing, TimestampsOfManySubmissionsInFlight) {
    const uint32_t n = calibrate();
    ASSERT_NE(n, 0u);
    series(std::vector<uint32_t>(200, 0), n);  // stamps() rejects a missing one
}

// Timestamps are reused while others are in flight: 6000 of them, 30 a submission with up to 25 submissions in flight
// (750, within Metal's 768), past the device's entries (on Metal its counter heaps are reused only once idle). Every
// one is written and read, in order, without an error.
TEST_F(Timing, TimestampEntriesAreReusedWithOthersInFlight) {
    std::deque<std::pair<SubmitSerial, uint32_t>> inFlight;
    auto drain = [&] {
        const auto [s, count] = inFlight.front();
        const SubmitSerial last = inFlight.back().first;
        inFlight.pop_front();
        dev().wait(s);
        std::vector<uint64_t> ts(count);
        ASSERT_TRUE(readSettled(dev(), s, ts, last));
        for (uint32_t i = 0; i < count; ++i) ASSERT_TRUE(ts[i] && (i == 0 || ts[i] >= ts[i - 1])) << "timestamp " << i;
    };
    for (int k = 0; k < 200; ++k) {
        CommandEncoder* enc = dev().beginCommands();
        uint32_t count = 0;
        for (int i = 0; i < 30; ++i) count += enc->writeTimestamp() != ~0u;
        ASSERT_EQ(count, 30u);
        inFlight.emplace_back(dev().submit(enc), count);
        if (inFlight.size() == 25) drain();
    }
    while (!inFlight.empty()) drain();
}

// Timestamp after timestamp at the cap, past the 4026 command buffers alive at which a validated queue timed out on
// the mini (rhi.h at writeTimestamp), with two submissions outstanding while the next records (at the in-flight bound
// on Metal) and one with a staged upload: every timestamp is written and read, in order, without an error. On Metal
// each timestamp commits a command buffer of its own, and the device reuses them, or under validation makes each fresh
// and lets it go once its submission is collected (the allocator's rule, device_mtl.mm at poolAllocator): every one it
// holds, counted after each call, stays within the cap's own (an encoder's cap + 1 and an upload's), under validation
// once for each submission not yet collected, and the case stops at the first count past it, so a device that stopped
// reusing them, or letting them go, fails far below the count that hung.
TEST_F(Timing, TimestampsAtTheCapPastTheCountThatHungComplete) {
    const uint32_t cap = dev().caps().maxTimestampsPerSubmission;
    ASSERT_GT(cap, 0u);
    const uint32_t outstanding = std::min<uint32_t>(2, dev().caps().maxTimestampsInFlight / cap - 1);
    constexpr uint32_t kAtLeast = 17 * 256;  // 4352
    const uint32_t submissions = (kAtLeast + cap - 1) / cap;
    Buffer* uploaded = buffer(256, kBufStorage | kBufCopyDst, "uploaded");
    [[maybe_unused]] size_t high = 0;
    [[maybe_unused]] size_t bound = size_t(cap) + 2;
#ifdef __APPLE__
    if (dev().caps().backend == Backend::Metal && metal_hooks::allocatorRule(dev()).on)
        bound *= outstanding + 1;  // under validation, as many as the submissions in flight and the one recording
#endif
    auto heldWithinCap = [&]([[maybe_unused]] const char* where,
                             [[maybe_unused]] uint32_t k) -> ::testing::AssertionResult {
#ifdef __APPLE__
        if (dev().caps().backend == Backend::Metal) {
            const size_t held = metal_hooks::commandBuffersHeld(dev());
            high = std::max(high, held);
            if (held > bound)
                return ::testing::AssertionFailure() << held << " command buffers held " << where << " submission "
                                                     << k << ", past the cap's " << bound;
        }
#endif
        return ::testing::AssertionSuccess();
    };
    std::deque<SubmitSerial> inFlight;
    std::vector<uint64_t> ts(cap);
    auto readOldest = [&]() -> ::testing::AssertionResult {
        const SubmitSerial s = inFlight.front(), last = inFlight.back();
        inFlight.pop_front();
        dev().wait(s);
        if (!readSettled(dev(), s, ts, last))
            return ::testing::AssertionFailure() << "submission " << s << " not read";
        if (!ts[0] || !std::is_sorted(ts.begin(), ts.end()))
            return ::testing::AssertionFailure() << "submission " << s << " read out of order";
        return ::testing::AssertionSuccess();
    };
    const uint64_t stagedBefore = dev().syncCounters().stagedSubmissions;
#ifdef __APPLE__
    std::unique_ptr<QueueGate> gate;
    if (dev().caps().backend == Backend::Metal) gate = std::make_unique<QueueGate>(dev());
#endif
    for (uint32_t k = 0; k < submissions; ++k) {
        while (inFlight.size() > outstanding) ASSERT_TRUE(readOldest());
        ASSERT_TRUE(heldWithinCap("before", k));
#ifdef __APPLE__
        if (gate && k == 1) gate->close();  // submission 1 waits, so submission 2's upload is staged behind it
#endif
        if (k == 2) {
            const uint32_t v[4] = {k, 0, 0, 0};
            dev().writeBuffer(uploaded, 0, v, sizeof v);
        }
        CommandEncoder* enc = dev().beginCommands();
        enc->clearBuffer(uploaded, 16, 16);
        for (uint32_t i = 0; i < cap; ++i) {
            ASSERT_EQ(enc->writeTimestamp(), i) << "submission " << k;
            ASSERT_TRUE(heldWithinCap("recording", k));
        }
        inFlight.push_back(dev().submit(enc));
        ASSERT_TRUE(heldWithinCap("after", k));
#ifdef __APPLE__
        if (gate && k == 2) gate->open();
#endif
    }
    while (!inFlight.empty()) ASSERT_TRUE(readOldest());
#ifdef __APPLE__
    if (dev().caps().backend == Backend::Metal) {
        EXPECT_GT(dev().syncCounters().stagedSubmissions, stagedBefore) << "no submission's upload was staged";
        recordObservation("timing.command-buffers-held-high", std::to_string(high));
    }
#endif
    (void)stagedBefore;
}

#ifdef __APPLE__
// The command allocator's rule (device_mtl.mm, poolAllocator): under validation a command allocator goes back for reuse,
// which resets it, only once its submission completed and no command buffer begun from it lives (Metal asks each to be
// complete before the reset; the validation layer keeps state on one until it goes, and an allocator reset under a live
// one corrupted the layer's heap: the A/B hold of cpp/gpu's port of this rule, PR #544). The device records each
// allocator's command buffers and checks both doors, an allocator put back for reuse and one taken for it
// (metal_hooks::allocatorRule). Submissions of three command buffers each (two timestamps split them), half with a
// staged upload (an allocator and a command buffer of its own), give theirs back with neither door counted; the red arm
// (poolAllocatorBeforeItsCommandBuffers) runs the check on one submission's two allocators where the order before the
// rule put them back, before its command buffers go, and the check counts both (they then go back by the rule, so the
// shared device takes none of them live). Metal under validation only: without it command buffers are pooled and
// nothing is recorded.
class AllocatorRule : public Timing {
protected:
    void SetUp() override {
        Timing::SetUp();
        if (IsSkipped() || HasFatalFailure()) return;
        if (dev().caps().backend != Backend::Metal) GTEST_SKIP() << "no command allocators (Metal's rule)";
        if (!metal_hooks::allocatorRule(dev()).on)
            GTEST_SKIP() << "metal without validation: command buffers are pooled, none recorded";
        uploaded_ = buffer(256, kBufStorage | kBufCopyDst, "allocator-rule");
        // A texture's upload is always staged (a buffer's is written directly with nothing in flight).
        staged_ = texture({Format::RGBA8Unorm, 4, 4, 1, kTexCopyDst | kTexSampled, "allocator-rule-staged"});
    }
    // One submission of three command buffers, with a staged upload or not, waited for.
    void submitThree(bool upload) {
        if (upload) {
            const uint64_t before = dev().syncCounters().stagedSubmissions;
            std::array<uint32_t, 16> texels{};
            texels[0] = ++uploads_;
            dev().writeTexture(staged_, texels.data(), 16);
            CommandEncoder* enc = dev().beginCommands();
            ASSERT_NE(enc, nullptr);
            submitRest(enc);
            ASSERT_GT(dev().syncCounters().stagedSubmissions, before) << "the upload was not staged";
            return;
        }
        CommandEncoder* enc = dev().beginCommands();
        ASSERT_NE(enc, nullptr);
        submitRest(enc);
    }
    void submitRest(CommandEncoder* enc) {
        enc->clearBuffer(uploaded_, 16, 16);
        ASSERT_EQ(enc->writeTimestamp(), 0u);
        enc->clearBuffer(uploaded_, 32, 16);
        ASSERT_EQ(enc->writeTimestamp(), 1u);
        enc->clearBuffer(uploaded_, 48, 16);
        dev().wait(dev().submit(enc));
    }
    Buffer* uploaded_ = nullptr;
    Texture* staged_ = nullptr;
    uint32_t uploads_ = 0;
};

TEST_F(AllocatorRule, AnAllocatorGoesBackOnlyOnceItsCommandBuffersAreGone) {
    const metal_hooks::AllocatorRule before = metal_hooks::allocatorRule(dev());
    for (int i = 0; i < 8; ++i) ASSERT_NO_FATAL_FAILURE(submitThree(i % 2 == 0));
    const metal_hooks::AllocatorRule ruled = metal_hooks::allocatorRule(dev());
    EXPECT_EQ(ruled.pooledWithLive, before.pooledWithLive)
        << "an allocator went back for reuse while a command buffer begun from it lived";
    EXPECT_EQ(ruled.takenWithLive, before.takenWithLive)
        << "an allocator was taken for reuse while a command buffer begun from it lived";
    std::printf("[rhi-battery] metal: allocators that waited for their command buffers to go: %llu (%llu waiting)\n",
                (unsigned long long)(ruled.waited - before.waited), (unsigned long long)ruled.waiting);
    ASSERT_TRUE(metal_hooks::poolAllocatorBeforeItsCommandBuffers(dev()));
    ASSERT_NO_FATAL_FAILURE(submitThree(true));
    EXPECT_GE(metal_hooks::allocatorRule(dev()).pooledWithLive, ruled.pooledWithLive + 2)
        << "the red arm's order puts its two allocators back before their command buffers, and the check missed it";
}

// The rule when Metal keeps a command buffer past the completion (as it may): with the device holding a reference to
// each command buffer a collected submission lets go (metal_hooks::holdCommandBuffers), every submission's allocator
// waits, and the submissions after it take fresh ones, 80 of them waiting; none is put back or taken while a command
// buffer begun from it lives. Let go, they go back: fewer wait (the rule's count settles first, as a take would), and
// only Metal's own references can keep one waiting, which on every one of them would leak allocators under validation.
TEST_F(AllocatorRule, AnAllocatorWaitsWhileACommandBufferBegunFromItLives) {
    ASSERT_NO_FATAL_FAILURE(submitThree(false));
    const metal_hooks::AllocatorRule before = metal_hooks::allocatorRule(dev());
    ASSERT_TRUE(metal_hooks::holdCommandBuffers(dev(), true));
    // The battery's device is shared: a case that stops early must not leave it holding every command buffer.
    struct Release {
        Device& d;
        ~Release() { metal_hooks::holdCommandBuffers(d, false); }
    };
    std::optional<Release> release{std::in_place, dev()};
    constexpr uint64_t kHeld = 80;
    for (uint64_t i = 0; i < kHeld; ++i) ASSERT_NO_FATAL_FAILURE(submitThree(i % 4 == 0)) << i;
    const metal_hooks::AllocatorRule holding = metal_hooks::allocatorRule(dev());
    release.reset();
    EXPECT_GE(holding.waiting, kHeld) << "allocators whose command buffers live did not wait";
    EXPECT_GE(holding.waited - before.waited, kHeld);
    EXPECT_EQ(holding.pooledWithLive, before.pooledWithLive) << "an allocator went back for reuse while one lived";
    EXPECT_EQ(holding.takenWithLive, before.takenWithLive) << "an allocator was taken for reuse while one lived";
    ASSERT_NO_FATAL_FAILURE(submitThree(false));
    const metal_hooks::AllocatorRule after = metal_hooks::allocatorRule(dev());
    EXPECT_LT(after.waiting, holding.waiting) << "no allocator went back once its command buffers were let go";
    EXPECT_EQ(after.pooledWithLive, before.pooledWithLive);
    EXPECT_EQ(after.takenWithLive, before.takenWithLive);
    std::printf("[rhi-battery] metal: %llu allocators waited under the hold, %llu after it\n",
                (unsigned long long)holding.waiting, (unsigned long long)after.waiting);
}

// A device of its own for a Metal case whose reads are refused: its errors are the case's to count.
std::unique_ptr<NegativeDevice> metalDeviceWithTimestamps() {
    auto nd = std::make_unique<NegativeDevice>();
    if (!device() || device()->caps().backend != Backend::Metal || !device()->caps().timestamps || !nd->create())
        return nullptr;
    return nd;
}
#endif

// readTimestamps refuses a timestamp whose bracket broke: the command buffer after it started on the GPU before the one
// it ended had ended (rhi.h: a queued wait that timed out). The GPU's own times pass; times put in their place show
// each refusal, with the submission's other timestamps read as they were and no error counted (Metal only: elsewhere a
// timestamp is not a command buffer's end).
TEST(TimestampBracket, ATimestampWhoseNextCommandBufferStartedEarlyIsRefused) {
#ifdef __APPLE__
    std::unique_ptr<NegativeDevice> nd = metalDeviceWithTimestamps();
    if (!nd) GTEST_SKIP() << "Metal only, with timestamps";
    Device& d = *nd->dev;
    CommandEncoder* enc = d.beginCommands();
    for (uint32_t i = 0; i < 3; ++i) ASSERT_EQ(enc->writeTimestamp(), i);
    const SubmitSerial s = d.submit(enc);
    d.wait(s);
    using Piece = std::pair<double, double>;
    const std::vector<Piece> own = metal_hooks::pieceTimes(d, s);
    ASSERT_EQ(own.size(), 4u) << "a piece per timestamp and the last";
    std::array<uint64_t, 3> real{};
    ASSERT_TRUE(d.readTimestamps(s, real)) << (nd->messages.empty() ? "" : nd->messages.back());
    ASSERT_TRUE(real[0] && real[1] && real[2]);
    struct Shown {
        const char* what;
        std::vector<Piece> pieces;
        std::array<bool, 3> refused;
    };
    // Pieces: those timestamps 0, 1 and 2 ended, then the submission's last command buffer. These times are all before
    // the submission's commit, so within 2 s of it: only its own pieces are checked (rhi.h at writeTimestamp).
    const Shown shown[] = {
        {"in order", {{1, 2}, {2.5, 3}, {3.5, 4}, {4.5, 5}}, {false, false, false}},
        {"each starting as the one before ends", {{1, 2}, {2, 3}, {3, 4}, {4, 5}}, {false, false, false}},
        {"the third starting before the second ends", {{1, 2}, {2.5, 3.5}, {3, 4}, {4.5, 5}}, {false, true, false}},
        {"its last command buffer starting before the third ends",
         {{1, 2}, {2.5, 3}, {3.5, 4.5}, {4, 5}},
         {false, false, true}},
        {"starts out of commit order: a later piece's starts first", {{1, 2}, {2.5, 3}, {4, 5}, {2.8, 3.5}},
         {false, true, true}},
        {"a long second, in order", {{1, 2}, {2.5, 6}, {6.5, 7}, {7.5, 8}}, {false, false, false}},
        {"the second's end unknown", {{1, 2}, {2.5, 0}, {3.5, 4}, {4.5, 5}}, {false, true, true}},
        {"the third's start unknown", {{1, 2}, {2.5, 3}, {0, 4}, {4.5, 5}}, {true, true, false}},
        {"the last untimed", {{1, 2}, {2.5, 3}, {3.5, 4}, {0, 0}}, {true, true, true}},
    };
    for (const Shown& c : shown) {
        SCOPED_TRACE(c.what);
        ASSERT_TRUE(metal_hooks::setPieceTimes(d, s, c.pieces));
        const size_t before = nd->messages.size();
        std::array<uint64_t, 3> ts{};
        const bool read = d.readTimestamps(s, ts);
        const bool anyRefused = c.refused[0] || c.refused[1] || c.refused[2];
        EXPECT_EQ(read, !anyRefused);
        for (size_t i = 0; i < 3; ++i) EXPECT_EQ(ts[i], c.refused[i] ? 0 : real[i]) << "timestamp " << i;
        EXPECT_EQ(nd->messages.size(), before) << nd->messages.back();
        EXPECT_EQ(d.errorCount(), 0u) << "a refused timestamp counted as an error";
    }
#else
    GTEST_SKIP() << "Metal only";
#endif
}

// A commit feedback that never arrives is an error counted, so every entry reads 0 and the read is false (rhi.h at
// readTimestamps), not the figures and not kTimestampNotYet.
TEST(TimestampBracket, AFeedbackThatNeverArrivesReadsEveryEntryZero) {
#ifdef __APPLE__
    std::unique_ptr<NegativeDevice> nd = metalDeviceWithTimestamps();
    if (!nd) GTEST_SKIP() << "Metal only, with timestamps";
    Device& d = *nd->dev;
    CommandEncoder* enc = d.beginCommands();
    for (uint32_t i = 0; i < 2; ++i) ASSERT_EQ(enc->writeTimestamp(), i);
    const SubmitSerial s = d.submit(enc);
    d.wait(s);
    // Its feedback in first (a piece per timestamp and the last), so none arrives after it is made lost.
    ASSERT_EQ(metal_hooks::pieceTimes(d, s).size(), 3u);
    metal_hooks::loseFeedbackFrom(d, s, std::chrono::milliseconds(20));
    std::array<uint64_t, 2> ts{};
    EXPECT_FALSE(d.readTimestamps(s, ts));
    EXPECT_EQ(ts[0], 0u);
    EXPECT_EQ(ts[1], 0u);
    EXPECT_GE(d.errorCount(), 1u) << "a lost feedback was not counted";
    EXPECT_TRUE(std::any_of(nd->messages.begin(), nd->messages.end(),
                            [](const std::string& m) { return m.find("did not arrive") != std::string::npos; }));
#else
    GTEST_SKIP() << "Metal only";
#endif
}

// A submission's last timestamp is checked against the work committed after it (rhi.h at writeTimestamp), shown with
// injected times on a submission whose last timestamp was written 5 s after its commit (past the 2 s within which
// nothing later needs checking): with nothing committed after it, its timestamps are good once its own feedback is in;
// with a submission committed after it (one without timestamps), that one's start counts, and until its feedback is
// in the entries read kTimestampNotYet. No case counts an error.
TEST(TimestampBracket, ASubmissionsLastTimestampIsCheckedAgainstTheWorkCommittedAfterIt) {
#ifdef __APPLE__
    std::unique_ptr<NegativeDevice> nd = metalDeviceWithTimestamps();
    if (!nd) GTEST_SKIP() << "Metal only, with timestamps";
    Device& d = *nd->dev;
    using Piece = std::pair<double, double>;
    // A submission with two timestamps and, with `next`, one without, committed while the first is held on the queue
    // (so before the first was seen to complete).
    auto submissions = [&](bool next) {
        QueueGate gate(d);
        gate.close();
        CommandEncoder* enc = d.beginCommands();
        EXPECT_EQ(enc->writeTimestamp(), 0u);
        EXPECT_EQ(enc->writeTimestamp(), 1u);
        const SubmitSerial s = d.submit(enc);
        const SubmitSerial t = next ? d.submit(d.beginCommands()) : 0;
        gate.open();
        d.wait(next ? t : s);
        return std::pair{s, t};
    };
    // Its pieces: timestamp 0's, timestamp 1's (a long one, ending 5 s after the commit), its last command buffer's.
    auto slow = [&](SubmitSerial s) {
        const double c = metal_hooks::committedAt(d, s);
        return std::vector<Piece>{{c + 0.1, c + 0.2}, {c + 0.3, c + 5.0}, {c + 5.0, c + 5.1}};
    };
    std::array<uint64_t, 2> ts{};
    {
        SCOPED_TRACE("nothing committed after it");
        const auto [s, t] = submissions(false);
        ASSERT_TRUE(metal_hooks::setPieceTimes(d, s, slow(s)));
        EXPECT_TRUE(d.readTimestamps(s, ts));
        EXPECT_TRUE(ts[0] && ts[1] && ts[1] != Device::kTimestampNotYet);
    }
    {
        SCOPED_TRACE("a submission without timestamps started inside the last bracket");
        const auto [s, t] = submissions(true);
        const double c = metal_hooks::committedAt(d, s);
        ASSERT_TRUE(metal_hooks::setPieceTimes(d, s, slow(s)));
        const Piece early[] = {{c + 4.0, c + 4.1}};
        ASSERT_TRUE(metal_hooks::setPieceTimes(d, t, early));
        EXPECT_FALSE(d.readTimestamps(s, ts));
        EXPECT_TRUE(ts[0] && ts[0] != Device::kTimestampNotYet) << "timestamp 0's bracket held";
        EXPECT_EQ(ts[1], 0u) << "timestamp 1's bracket broke";
    }
    {
        SCOPED_TRACE("a submission committed after it whose feedback is not in");
        const auto [s, t] = submissions(true);
        const double c = metal_hooks::committedAt(d, s);
        ASSERT_TRUE(metal_hooks::setPieceTimes(d, s, slow(s)));
        const Piece unknown[] = {{0, 0}};
        ASSERT_TRUE(metal_hooks::setPieceTimes(d, t, unknown, false));
        EXPECT_FALSE(d.readTimestamps(s, ts));
        EXPECT_EQ(ts[0], Device::kTimestampNotYet);
        EXPECT_EQ(ts[1], Device::kTimestampNotYet);
        const Piece after[] = {{c + 5.2, c + 5.3}};
        ASSERT_TRUE(metal_hooks::setPieceTimes(d, t, after));
        EXPECT_TRUE(d.readTimestamps(s, ts)) << "once it is in, and started after the long work";
        EXPECT_TRUE(ts[0] && ts[1] && ts[0] != Device::kTimestampNotYet && ts[1] != Device::kTimestampNotYet);
    }
    EXPECT_EQ(d.errorCount(), 0u);
    EXPECT_TRUE(nd->messages.empty()) << nd->messages.front();
#else
    GTEST_SKIP() << "Metal only";
#endif
}

// A submission committed after one whose last timestamp was written past the 2 s (injected times, as above), whose
// feedback never arrives: once it is closed (its outcome a failure, here by the wait on it), its GPU start stays
// unknown for good, so the earlier submission's timestamps that need it are refused (0, the read false), never
// kTimestampNotYet, and the check no longer holds it open.
TEST(TimestampBracket, ALaterSubmissionClosedWithoutItsFeedbackRefusesTheTimestampsThatNeedIt) {
#ifdef __APPLE__
    std::unique_ptr<NegativeDevice> nd = metalDeviceWithTimestamps();
    if (!nd) GTEST_SKIP() << "Metal only, with timestamps";
    Device& d = *nd->dev;
    using Piece = std::pair<double, double>;
    SubmitSerial s = 0, t = 0;
    {
        QueueGate gate(d);  // so the second is committed before the first was seen to complete
        gate.close();
        CommandEncoder* enc = d.beginCommands();
        EXPECT_EQ(enc->writeTimestamp(), 0u);
        EXPECT_EQ(enc->writeTimestamp(), 1u);
        s = d.submit(enc);
        t = d.submit(d.beginCommands());
        gate.open();
        d.wait(t);
    }
    const double c = metal_hooks::committedAt(d, s);
    const Piece slow[] = {{c + 0.1, c + 0.2}, {c + 0.3, c + 5.0}, {c + 5.0, c + 5.1}};
    ASSERT_TRUE(metal_hooks::setPieceTimes(d, s, slow));
    const Piece unknown[] = {{0, 0}};
    ASSERT_TRUE(metal_hooks::setPieceTimes(d, t, unknown, false));  // its feedback not in
    metal_hooks::loseFeedbackFrom(d, t, std::chrono::milliseconds(20));  // and never to arrive
    EXPECT_THROW(d.wait(t), SubmissionFailed);
    // Closed: its feedback counts as in, its time unknown (the first read below may settle and release it).
    EXPECT_EQ(metal_hooks::commitsReported(d, t), 1u);
    std::array<uint64_t, 2> ts{};
    EXPECT_FALSE(d.readTimestamps(s, ts));
    // Its start is unknown, and it was committed after both brackets: each needs it.
    EXPECT_EQ(ts[0], 0u);
    EXPECT_EQ(ts[1], 0u);
    EXPECT_FALSE(d.readTimestamps(s, ts)) << "read again: the same";
    EXPECT_EQ(ts[0], 0u);
    EXPECT_EQ(ts[1], 0u);
#else
    GTEST_SKIP() << "Metal only";
#endif
}

// On demand (PALLADION_GPU_HANG_TESTS=1, the rhi-gpu-hang job; run_battery.sh never runs them): a command buffer kept
// busy past Metal's release of an idle queued wait (3.9 to 4.2 s, rhi.h at writeTimestamp) with a timestamp after it.
// Whether the wait behind that timestamp times out while the work it waits for runs is what the case observes and
// records (on the mini, macOS 27.0, it held through 5.5 s of work). Either way the contract holds: if the work after it
// started before the long work ended, by its commit feedback, the timestamp is refused, and otherwise it is read and
// brackets the long work; no error is counted unless the GPU reported one. The work after it writes a buffer of its
// own, so nothing but the queued wait orders it after the long work. Each case busies the GPU for over 5 s, which can
// stall a display it drives, and records the machine, the OS and the release measured.
bool hangTestsOn() {
    const char* on = std::getenv("PALLADION_GPU_HANG_TESTS");
    return on && std::strcmp(on, "1") == 0;
}

#ifdef __APPLE__
// A device of its own, with a load of about 50 ms (no single dispatch long enough to be a GPU fault of its own) on two
// buffers: `longWork` on one, `after` on the other.
struct LongLoad {
    std::unique_ptr<NegativeDevice> nd;
    Device* d = nullptr;
    std::vector<BindGroupLayout*> layouts;
    ShaderModule* mod = nullptr;
    ComputePipeline* load = nullptr;
    std::vector<Buffer*> buffers;
    std::vector<BindGroup*> groups;
    BindGroup* longWork = nullptr;
    BindGroup* after = nullptr;
    uint64_t each = 0;   // ns of one load
    uint32_t count = 0;  // loads in the long command buffer: over 5.5 s

    BindGroup* groupFor(uint32_t n, Buffer* out) {
        const uint32_t u[4] = {n, 0, 0, 0};
        Buffer* ub = d->createBuffer({16, kBufUniform | kBufCopyDst, "load-n"});
        d->writeBuffer(ub, 0, u, sizeof u);
        buffers.push_back(ub);
        const BindGroupEntry e[] = {bindBuffer(0, ub), bindBuffer(1, out)};
        groups.push_back(d->createBindGroup({layouts[0], e, "load"}));
        return groups.back();
    }
    void compute(CommandEncoder* enc, BindGroup* g) {
        BindGroup* gs[] = {g};
        ComputePass* c = enc->beginComputePass({gs, "load"});
        c->setPipeline(load);
        c->setBindGroup(0, g);
        c->dispatch(kThreads / 64);
        c->end();
    }
    uint64_t timeOne(BindGroup* g) {
        CommandEncoder* enc = d->beginCommands();
        enc->writeTimestamp();
        compute(enc, g);
        enc->writeTimestamp();
        const SubmitSerial s = d->submit(enc);
        d->wait(s);
        uint64_t ts[2] = {};
        EXPECT_TRUE(d->readTimestamps(s, ts));
        return ts[1] > ts[0] ? ts[1] - ts[0] : 0;
    }
    void setUp() {
        nd = metalDeviceWithTimestamps();
        if (!nd) GTEST_SKIP() << "Metal only, with timestamps";
        d = nd->dev.get();
        for (uint32_t g = 0; g < sh::timing().groups.size(); ++g)
            layouts.push_back(createBindGroupLayout(*d, sh::timing(), g));
        mod = createShaderModule(*d, sh::timing());
        ComputePipelineDesc pd;
        pd.compute = {mod, "csLoad"};
        pd.bindGroupLayouts = layouts;
        pd.label = "load";
        load = d->createComputePipeline(pd);
        Buffer* out = d->createBuffer({kThreads * 4, kBufStorage, "long-out"});
        Buffer* side = d->createBuffer({kThreads * 4, kBufStorage, "after-out"});
        buffers.insert(buffers.end(), {out, side});
        ASSERT_TRUE(mod && load && out && side);
        uint32_t n = 1024;
        uint64_t t = 0;
        while (n <= kMaxLoad && (t = timeOne(groupFor(n, out))) < 10'000'000) n *= 2;
        ASSERT_GE(t, 10'000'000u) << "no load up to " << kMaxLoad << " iterations read 10 ms";
        n = uint32_t(double(n) * 50e6 / double(t));
        longWork = groupFor(n, out);
        after = groupFor(n, side);
        each = timeOne(longWork);
        ASSERT_GT(each, 20'000'000u);
        count = std::min<uint32_t>(uint32_t(5.5e9 / double(each)) + 1, 200);
        ASSERT_EQ(d->errorCount(), 0u);
    }
    ~LongLoad() {
        if (!d) return;
        for (BindGroup* x : groups) d->destroy(x);
        for (Buffer* x : buffers) d->destroy(x);
        if (load) d->destroy(load);
        if (mod) d->destroy(mod);
        for (BindGroupLayout* x : layouts) d->destroy(x);
    }
    bool gpuError() const {
        return std::any_of(nd->messages.begin(), nd->messages.end(),
                           [](const std::string& m) { return m.find("metal command buffer") != std::string::npos; });
    }
    void record(const std::string& name, const std::string& key, const std::string& value) {
        recordObservation("gpu-hang." + name + "." + key, value);
        std::printf("gpu-hang %s: %s = %s\n", name.c_str(), key.c_str(), value.c_str());
    }
    void recordRun(const std::string& name, double longStart, double longEnd, double nextStart) {
        record(name, "machine", d->caps().adapter);
        record(name, "os", d->caps().driverVersion);
        record(name, "loads", std::to_string(count) + " of " + std::to_string(double(each) / 1e6) + " ms");
        record(name, "long-command-buffer-s", std::to_string(longEnd - longStart));
        record(name, "release-s", nextStart > 0 && longStart > 0 ? std::to_string(nextStart - longStart) : "unknown");
        for (const std::string& m : nd->messages) std::printf("  %s\n", m.c_str());
    }
    // The contract either way: a broken bracket (work after timestamp 1 started before the long work ended) is
    // refused; a held one is read and spans the long work (its GPU time, longSeconds).
    void checkBracket(const std::string& name, bool broke, bool read, uint64_t ts0, uint64_t ts1, double longSeconds) {
        record(name, "bracket", broke ? "broken: the queued wait released" : "held: the queued wait did not release");
        EXPECT_NE(ts0, 0u) << "a timestamp whose bracket held was refused";
        if (broke) {
            EXPECT_EQ(ts1, 0u) << "a timestamp whose bracket broke was returned as a figure";
            EXPECT_FALSE(read);
        } else {
            EXPECT_TRUE(read);
            ASSERT_NE(ts1, 0u) << "a timestamp whose bracket held was refused";
            ASSERT_NE(ts1, Device::kTimestampNotYet) << "read after its submission and every later one completed";
            EXPECT_GE(double(ts1 - ts0) / 1e9, 0.9 * longSeconds) << "the pair does not span the long work";
        }
    }
};
#endif

// Within a submission: [timestamp 0, the long work, timestamp 1, work after it, timestamp 2]. Timestamp 1 is refused if
// the work after it started early; timestamp 0 never is.
TEST(GpuHang, ATimestampAfterWorkPastTheReleaseIsReadOnlyIfItsBracketHeld) {
    if (!hangTestsOn()) GTEST_SKIP() << "on demand: PALLADION_GPU_HANG_TESTS=1";
#ifdef __APPLE__
    LongLoad L;
    L.setUp();
    if (::testing::Test::IsSkipped() || ::testing::Test::HasFatalFailure()) return;
    Device& d = *L.d;
    CommandEncoder* enc = d.beginCommands();
    ASSERT_EQ(enc->writeTimestamp(), 0u);
    for (uint32_t i = 0; i < L.count; ++i) L.compute(enc, L.longWork);
    ASSERT_EQ(enc->writeTimestamp(), 1u);
    L.compute(enc, L.after);
    ASSERT_EQ(enc->writeTimestamp(), 2u);
    const SubmitSerial s = d.submit(enc);
    d.wait(s);
    std::array<uint64_t, 3> ts{};
    const bool read = d.readTimestamps(s, ts);
    const std::vector<std::pair<double, double>> p = metal_hooks::pieceTimes(d, s);
    const uint32_t errors = d.errorCount();
    ASSERT_EQ(p.size(), 4u);
    L.recordRun("within", p[1].first, p[1].second, p[2].first);
    if (L.gpuError()) return;
    L.checkBracket("within", p[2].first < p[1].second, read, ts[0], ts[1], p[1].second - p[1].first);
    // Timestamp 2 may be refused too: the work after it starts once its own wait times out, maybe still before the
    // long work ended, and timestamp 2 is written after that work as well.
    EXPECT_EQ(errors, 0u) << "a refused timestamp counted as an error";
#else
    GTEST_SKIP() << "Metal only";
#endif
}

// Across submissions: the first ends [timestamp 0, the long work, timestamp 1], the next is [work, timestamps]. If the
// wait after timestamp 1 times out before the long work ends, the next submission's work starts early and timestamp 1
// is refused by its start (and maybe by the first's own last command buffer's as well).
TEST(GpuHang, ATimestampAtTheEndOfItsSubmissionAfterWorkPastTheReleaseIsReadOnlyIfItsBracketHeld) {
    if (!hangTestsOn()) GTEST_SKIP() << "on demand: PALLADION_GPU_HANG_TESTS=1";
#ifdef __APPLE__
    LongLoad L;
    L.setUp();
    if (::testing::Test::IsSkipped() || ::testing::Test::HasFatalFailure()) return;
    Device& d = *L.d;
    CommandEncoder* enc = d.beginCommands();
    ASSERT_EQ(enc->writeTimestamp(), 0u);
    for (uint32_t i = 0; i < L.count; ++i) L.compute(enc, L.longWork);
    ASSERT_EQ(enc->writeTimestamp(), 1u);
    const SubmitSerial first = d.submit(enc);
    enc = d.beginCommands();
    L.compute(enc, L.after);
    ASSERT_EQ(enc->writeTimestamp(), 0u);
    ASSERT_EQ(enc->writeTimestamp(), 1u);
    const SubmitSerial next = d.submit(enc);
    d.wait(next);
    std::array<uint64_t, 2> ts{};
    const bool read = d.readTimestamps(first, ts);
    const std::vector<std::pair<double, double>> p = metal_hooks::pieceTimes(d, first);
    const std::vector<std::pair<double, double>> q = metal_hooks::pieceTimes(d, next);
    const uint32_t errors = d.errorCount();
    ASSERT_EQ(p.size(), 3u);
    ASSERT_EQ(q.size(), 3u);
    L.recordRun("boundary", p[1].first, p[1].second, q[0].first);
    L.record("boundary", "own-last-start-s", std::to_string(p[2].first - p[1].first));
    if (L.gpuError()) return;
    L.checkBracket("boundary", std::min(q[0].first, p[2].first) < p[1].second, read, ts[0], ts[1],
                   p[1].second - p[1].first);
    EXPECT_EQ(errors, 0u) << "a refused timestamp counted as an error";
#else
    GTEST_SKIP() << "Metal only";
#endif
}


// The premise of the bracket check's margin (rhi.h at writeTimestamp): a queued wait whose event is not signalled has
// not released at 1.5 times that margin after it was queued (3 s at 2 s), so raising the margin toward what Metal
// holds fails here. The work behind the wait is a clear, so the GPU is idle meanwhile; run again whenever the chain's
// code or the host's OS changes, since the release time is one measured fact about one machine and OS.
TEST(GpuHang, AQueuedWaitStillHoldsPastTheBracketChecksMargin) {
    if (!hangTestsOn()) GTEST_SKIP() << "on demand: PALLADION_GPU_HANG_TESTS=1";
#ifdef __APPLE__
    std::unique_ptr<NegativeDevice> nd = metalDeviceWithTimestamps();
    if (!nd) GTEST_SKIP() << "Metal only, with timestamps";
    Device& d = *nd->dev;
    const std::chrono::duration<double> hold(1.5 * metal_hooks::queuedWaitHolds());
    ASSERT_GT(hold.count(), 0.0);
    Buffer* b = d.createBuffer({256, kBufStorage | kBufCopyDst, "behind-the-wait"});
    ASSERT_TRUE(b);
    bool held = false;
    {
        QueueGate gate(d, std::chrono::duration_cast<std::chrono::milliseconds>(hold) + std::chrono::seconds(1));
        const auto queued = std::chrono::steady_clock::now();
        gate.close();
        CommandEncoder* enc = d.beginCommands();
        enc->clearBuffer(b, 0, 256);
        const SubmitSerial s = d.submit(enc);
        std::this_thread::sleep_until(queued + std::chrono::duration_cast<std::chrono::steady_clock::duration>(hold));
        held = !d.completed(s);
        gate.open();
        d.wait(s);
    }
    recordObservation("gpu-hang.margin.held-at-s", std::to_string(hold.count()) + (held ? " held" : " released"));
    std::printf("gpu-hang margin: a queued wait %s at %.2f s (%s, %s)\n", held ? "held" : "released", hold.count(),
                d.caps().adapter.c_str(), d.caps().driverVersion.c_str());
    EXPECT_TRUE(held) << "a queued wait released within " << hold.count()
                      << " s: the bracket check's margin (kQueuedWaitHolds) no longer holds on this machine";
    EXPECT_EQ(d.errorCount(), 0u);
    for (const std::string& m : nd->messages) std::printf("  %s\n", m.c_str());
    d.destroy(b);
#else
    GTEST_SKIP() << "Metal only";
#endif
}

}  // namespace
}  // namespace battery
