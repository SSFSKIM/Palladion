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
#include "pass_start.h"
#endif

#include <algorithm>
#include <deque>
#include <functional>
#include <map>
#include <memory>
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

uint64_t least(const std::vector<uint64_t>& v) { return *std::min_element(v.begin(), v.end()); }
uint64_t median(std::vector<uint64_t> v) {
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

// What the bounds rest on. The defect these cases catch is a timestamp that does not wait for the work before it: on
// Metal the command buffer's own timestamp read a load at 0.0074 to 0.016 of its time, and four times a load at about
// twice. What a correct pair reads moves too, with no defect: the GPU's clock follows its load (one load read 2.2,
// 1.3, then 0.7 ms as the clock rose), and other processes' GPU work, time-sliced in, adds to a reading (under a
// competing load on the macbook, one load of a series read 0.41 of the series' median, and twice the load's least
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

// Timestamps are reused while others are in flight: 6000 of them, 30 a submission with up to 50 submissions in flight,
// past the device's 4096 entries (on Metal its counter heaps are reused only once idle). Every one is written and
// read, in order, without an error.
TEST_F(Timing, TimestampEntriesAreReusedWithOthersInFlight) {
    std::deque<std::pair<SubmitSerial, uint32_t>> inFlight;
    auto drain = [&] {
        const auto [s, count] = inFlight.front();
        inFlight.pop_front();
        dev().wait(s);
        std::vector<uint64_t> ts(count);
        ASSERT_TRUE(dev().readTimestamps(s, ts));
        for (uint32_t i = 0; i < count; ++i) ASSERT_TRUE(ts[i] && (i == 0 || ts[i] >= ts[i - 1])) << "timestamp " << i;
    };
    for (int k = 0; k < 200; ++k) {
        CommandEncoder* enc = dev().beginCommands();
        uint32_t count = 0;
        for (int i = 0; i < 30; ++i) count += enc->writeTimestamp() != ~0u;
        ASSERT_EQ(count, 30u);
        inFlight.emplace_back(dev().submit(enc), count);
        if (inFlight.size() == 50) drain();
    }
    while (!inFlight.empty()) drain();
}

}  // namespace
}  // namespace battery
