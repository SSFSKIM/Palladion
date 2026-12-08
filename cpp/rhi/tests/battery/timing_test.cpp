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
#endif

#include <algorithm>
#include <map>
#include <memory>
#include <vector>

namespace battery {
namespace {

namespace sh = palladion::rhi::battery;

constexpr uint32_t kThreads = 1u << 18;
constexpr uint32_t kWarmLoads = 48;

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
    }
    // The bind group of a load of n iterations per thread, made (and its uniforms uploaded) by the first use of n.
    BindGroup* groupFor(uint32_t n) {
        BindGroup*& g = groups_[n];
        if (!g) {
            const uint32_t u[4] = {n, 0, 0, 0};
            g = group(layouts_[0], {bindBuffer(0, buffer(16, kBufUniform | kBufCopyDst, "load-n", u)), bindBuffer(1, out_)},
                      "load");
        }
        return g;
    }
    // A submission of [timestamp, a load of n iterations per thread (none when 0), timestamp]. Every load writes one
    // buffer, so the backend orders the loads of successive submissions, as it orders the passes of frames in flight
    // on their render targets.
    SubmitSerial record(uint32_t n) {
        BindGroup* g = n ? groupFor(n) : nullptr;
        CommandEncoder* enc = dev().beginCommands();
        EXPECT_EQ(enc->writeTimestamp(), 0u);
        if (n) {
            BindGroup* gs[] = {g};
            ComputePass* c = enc->beginComputePass({gs, "load"});
            c->setPipeline(load_);
            c->setBindGroup(0, g);
            c->dispatch(kThreads / 64);
            c->end();
        }
        EXPECT_EQ(enc->writeTimestamp(), 1u);
        return dev().submit(enc);
    }
    struct Stamps {
        uint64_t begin = 0, end = 0;
        uint64_t ns() const { return end - begin; }
    };
    Stamps stamps(SubmitSerial s) {
        dev().wait(s);
        uint64_t ts[2] = {};
        EXPECT_TRUE(dev().readTimestamps(s, ts));
        return {ts[0], ts[1]};
    }
    // The stamps of every load of the list, recorded as one series of submissions in flight behind kWarmLoads loads
    // of `warm` (whose stamps are not returned).
    std::vector<Stamps> series(const std::vector<uint32_t>& loads, uint32_t warm) {
        groupFor(warm);
        for (uint32_t n : loads) groupFor(n);
#ifdef __APPLE__
        std::unique_ptr<QueueGate> gate;
        if (dev().caps().backend == Backend::Metal) {
            gate = std::make_unique<QueueGate>(dev());
            gate->close();
        }
#endif
        std::vector<SubmitSerial> s;
        for (uint32_t i = 0; i < kWarmLoads; ++i) record(warm);
        for (uint32_t n : loads) s.push_back(record(n));
#ifdef __APPLE__
        if (gate) gate->open();
#endif
        std::vector<Stamps> out;
        for (SubmitSerial x : s) out.push_back(stamps(x));
        return out;
    }
    // Iterations for a load of at least 2 ms timed alone.
    uint32_t calibrate() {
        uint32_t n = 256;
        while (n < (1u << 24) && stamps(record(n)).ns() < 2'000'000) n *= 2;
        return n;
    }
    std::vector<BindGroupLayout*> layouts_;
    ComputePipeline* load_ = nullptr;
    Buffer* out_ = nullptr;
    std::map<uint32_t, BindGroup*> groups_;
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
    uint32_t n = 4 * calibrate();
    uint64_t t0 = 0, t1 = 0, t16 = 0;
    // Under validation an empty pair reads up to 1 ms, so the load grows until it reads well above that.
    for (int tries = 0; tries < 4; ++tries, n *= 4) {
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
    EXPECT_GT(t1, 10 * t0) << "a load against none";
    const double r = double(t16) / double(t1);
    EXPECT_TRUE(r > 4 && r < 64) << "sixteen times the load reads " << r << " times as long";
}

// Loads in flight, one behind another: each reads more than a twentieth of its series' median. The command buffer's
// timestamps read some of them at about a hundredth, in most series but not all (it depends on how far the CPU's
// recording runs ahead), so there are four series.
TEST_F(Timing, ATimestampPairBracketsItsLoadWithOtherSubmissionsInFlight) {
    const uint32_t n = calibrate();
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

// More submissions in flight than a process has counter heaps (32 on Metal), each writing timestamps: every one is
// recorded and read, without an error. (Fewer than the 256 submissions whose timestamps stay readable.)
TEST_F(Timing, TimestampsOfManySubmissionsInFlight) {
    const uint32_t n = calibrate();
    for (const Stamps& s : series(std::vector<uint32_t>(200, 0), n)) EXPECT_LE(s.begin, s.end);
}

}  // namespace
}  // namespace battery
