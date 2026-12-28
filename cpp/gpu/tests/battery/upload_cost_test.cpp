// What a heavy upload costs by each way a frame can take it (C12 N2's plan, "The layer's row"): the bytes are the same,
// and one dispatch reads every word of them, once or eight times.
//  - in place: written into the frame's Stream region, which the kernel reads (Metal: shared memory; Vulkan: the card's own
//    memory where the CPU can write it, else the machine's);
//  - copied: the same region, copied by the graph into scratch, which the kernel reads;
//  - staged: written into staging memory (Device::stage) for a resident range, copied ahead of the frame's submission.
// Each figure is the median of 12 frames after 3, one frame at a time: the CPU's write (for a staged one the range and its
// staging memory taken first), the GPU's interval of the submission, its copies included, and the wall time from the first
// call to the wait's return. UploadCostShape runs the three at a small size under validation and compares every word with the
// CPU's; UploadCost times them without (run_battery.sh's cost run). A figure to choose a route by, not a gate.
#include "battery.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;
using Clock = std::chrono::steady_clock;

struct ReadPush {
    uint64_t dst = 0, src = 0;
    uint32_t rows = 0, turns = 0;
};
static_assert(sizeof(ReadPush) == push::upload::gRead::size && alignof(ReadPush) == push::upload::gRead::alignment);

enum class Route { InPlace, Copied, Staged };
constexpr Route kRoutes[] = {Route::InPlace, Route::Copied, Route::Staged};
const char* name(Route r) { return r == Route::InPlace ? "in place" : r == Route::Copied ? "copied" : "staged"; }
double ms(Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); }

struct Cost {
    bool ok = false;
    double write = 0, gpu = 0, wall = 0;  // ms
    std::vector<uint32_t> read;           // the kernel's words, with `check`
};

Cost once(Device& d, Pipeline& reader, Route route, const std::vector<uint32_t>& source, uint32_t turns, bool check) {
    const uint64_t bytes = source.size() * 4;
    const uint32_t rows = uint32_t(source.size() / 64);
    Builder b;
    const uint32_t S = route == Route::Staged ? ~0u : b.stream(bytes), C = route == Route::Copied ? b.scratch(bytes) : S;
    const uint32_t D = b.scratch(uint64_t(rows) * 4), O = check ? b.readback(uint64_t(rows) * 4) : ~0u;
    if (route == Route::Copied) b.copy(S, C);
    const uint32_t pass = route == Route::Copied ? 1 : 0;
    if (route == Route::Staged) b.compute({{D, W, kStageCompute}});
    else b.compute({{D, W, kStageCompute}, {C, R, kStageCompute}});
    if (check) b.copy(D, O);
    const PassGraph g = b.build();

    Cost out;
    Completion done;
    std::shared_ptr<ResidentRange> range;
    uint64_t pinned = 0;
    const auto fill = [&](std::span<std::byte> to) {
        if (to.size() != bytes) return ADD_FAILURE() << name(route) << ": " << to.size() << " bytes to write, not " << bytes, void();
        const auto t = Clock::now();
        std::memcpy(to.data(), source.data(), bytes);
        out.write = ms(t, Clock::now());
    };
    const auto begin = Clock::now();
    if (route == Route::Staged) {
        range = d.allocate(d.residentBudget(), bytes, "upload");
        auto staged = d.stage(range);
        fill(staged->bytes());
        if (!staged->commit()) return ADD_FAILURE() << "staging: " << staged->refusal(), out;
    }
    RunOptions o;
    o.last = &done;
    if (range)
        o.prepare = [&](Recording& r) {
            const Pin pin = r.pin(range);
            pinned = pin.address;
            return pin.ok() ? std::string() : r.refusal();
        };
    const Captures got = runGraph(
        d, g,
        [&](List& l, uint32_t p, Frame&) {
            if (p != pass) return l.copy(p, 0, 0, p < pass ? bytes : uint64_t(rows) * 4);
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            const ReadPush push{e->address(0), range ? pinned : e->address(1), rows, turns};
            e->dispatch(&reader, &push, sizeof push, (rows + 63) / 64);
            e->end();
            return true;
        },
        check ? std::vector<uint32_t>{O} : std::vector<uint32_t>{}, o,
        [&](Frame& f) {
            if (!range) fill(f.stream(g.slots[S].key, bytes).bytes);
        });
    out.wall = ms(begin, Clock::now());
    out.gpu = done.gpuEndNs > done.gpuStartNs ? double(done.gpuEndNs - done.gpuStartNs) / 1e6 : 0;
    if (check && got.size() == 1) out.read = words(got[0]);
    out.ok = done.serial && done.outcome == Outcome::Completed;
    return out;
}

std::vector<uint32_t> sourceOf(uint64_t bytes, uint32_t salt = 7) {
    std::vector<uint32_t> s(bytes / 4);
    for (uint32_t i = 0; i < s.size(); ++i) s[i] = i * 2654435761u + salt;
    return s;
}

TEST(UploadCostShape, EveryRouteBringsTheKernelTheSameWords) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto reader = k.compute(shaders::upload(), "csReadRows");
    ASSERT_TRUE(reader);
    uint32_t salt = 0;
    for (uint32_t turns : {1u, 3u})
        for (Route route : kRoutes) {
            // Words of its own for each submission: the layer lends it memory that the one before it filled.
            const std::vector<uint32_t> source = sourceOf(uint64_t(1) << 20, ++salt);
            const uint32_t rows = uint32_t(source.size() / 64);
            std::vector<uint32_t> want(rows);
            for (uint32_t r = 0; r < rows; ++r)
                for (uint32_t t = 0; t < turns; ++t)
                    for (uint32_t w = 0; w < 64; ++w) want[r] += source[(r + t * 4099) % rows * 64 + w] * (2 * w + 1) + t;
            const Cost c = once(*d, *reader, route, source, turns, true);
            ASSERT_TRUE(c.ok) << name(route);
            if (testkit::runsKernels(*d)) EXPECT_TRUE(c.read == want) << name(route) << ", read " << turns << " times";
        }
    EXPECT_TRUE(testkit::noErrors(*d));
}

TEST(UploadCost, HeavyUploadsInPlaceCopiedAndStagedWithoutValidation) {
    const char* v = std::getenv("PALLADION_GPU_COST");
    if (!v || std::string(v) != "1") GTEST_SKIP() << "the cost run: PALLADION_GPU_COST=1 (run_battery.sh)";
    DeviceOptions o = testkit::options();
    ASSERT_FALSE(o.validation) << "the cost run is made without validation";
    o.submissionTiming = true;
    PLD_GPU_OPEN(d, o);
    ASSERT_TRUE(testkit::unvalidated(*d));
    Kernels k(*d);
    auto reader = k.compute(shaders::upload(), "csReadRows");
    ASSERT_TRUE(reader);
    const auto median = [](std::vector<double> x) { return std::ranges::sort(x), x[x.size() / 2]; };
    for (uint32_t mb : {8u, 32u, 128u}) {
        const std::vector<uint32_t> source = sourceOf(uint64_t(mb) << 20);
        for (uint32_t turns : {1u, 8u})
            for (Route route : kRoutes) {
                std::vector<double> write, gpu, wall;
                for (uint32_t i = 0; i < 15; ++i) {
                    const Cost c = once(*d, *reader, route, source, turns, false);
                    ASSERT_TRUE(c.ok) << mb << " MB, " << name(route);
                    if (i >= 3) write.push_back(c.write), gpu.push_back(c.gpu), wall.push_back(c.wall);
                }
                std::printf("[gpu-battery] %s: %s; upload cost: %3u MB read %u time(s), %-8s: written in %.2f ms, GPU %.2f ms, whole "
                            "frame %.2f ms\n",
                            testkit::executor().c_str(), testkit::validationTag(*d).c_str(), mb, turns, name(route), median(write),
                            median(gpu), median(wall));
                std::fflush(stdout);
            }
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::gpu::battery
