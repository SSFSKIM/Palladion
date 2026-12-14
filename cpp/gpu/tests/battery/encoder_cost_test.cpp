// What an encoder boundary costs (the plan's M3 item "What a native pass's own encoder costs on Metal"; the encoder
// table's rows 4, 6 and 7). Four arms, each a pair of graphs doing the same work, one with boundaries and one without:
//  - same-target render: 8 full-target draws blending over one target, as 8 Render passes (each loads what the last
//    stored, the first clears; each stores) against one HAND-WRITTEN Render pass of the 8 draws (clears, stores once),
//    at 1920x1080 and 3840x2160, an RGBA16F colour target alone and with a Depth32Float target;
//  - Native compute: 32 small dispatches, every second one in a Native pass of its own (the layer's own dispatch
//    recorded into the Native pass's encoder, detail::dispatchInNativePass), against the same 32 as Compute passes,
//    which share one encoder; each writes a slot of its own, so neither form has a barrier;
//  - timestamps: 16 small dispatches with a Timestamp pass between each pair, against none;
//  - list boundaries: the same 32 small Compute passes cut into K lists of one segment (K = 8 and 32), against one
//    list; each list is a command buffer of its own (Metal: with its allocator and argument table; Vulkan: from the
//    list's set), all submitted together; each pass writes a slot of its own, so no list boundary needs a barrier;
//  - a boundary inside a suspended render pass (item B.1, detail::continueRenderPass): the same-target render arm's 8
//    draws as one pass in 8 lists, each list's pass resuming the previous one's (one instance, cleared once, stored
//    once), against arms (a) and (b). The validated shape case asserts that its target holds the bytes of (b)'s.
//    Not run on Metal, where it fails at once (suspendedArmSkipped: an open item).
// It does NOT measure a merged derivation (the single render pass is written by hand: the figure is what the store and
// load cost, not what a derivation that merged passes would record) nor a render pass suspended and resumed across
// command buffers. Only the battery's marked kernels, on an unmutated device, nothing indirect.
//
// EncoderCostShape runs every arm once at a small size in the validated pass, asserting only that each completes with
// no error, before EncoderCost times the same code without validation (run_battery.sh's cost run, on Metal and
// on Vulkan). GPU time is the submission's interval (DeviceOptions::submissionTiming: the commit feedback's on Metal,
// the timestamps around the submission on Vulkan), not Timestamp passes; wall time is admission to the wait's return;
// record time is the CPU time of the case's recording calls. Medians of 20 after 2 unrecorded; untimed and indicative,
// each line with its validation.
#include "battery.h"

#include "../../src/core.h"  // detail::dispatchInNativePass, the native arm's stand-in

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;

struct BlendPush {
    float alpha = 0.5f, depth = 0.5f;
    uint32_t pad0 = 0, pad1 = 0;
};
static_assert(sizeof(BlendPush) == push::cost::gBlend::size && alignof(BlendPush) == push::cost::gBlend::alignment);

double msSince(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

// One run of a graph: its figures, or ok false (a test failure already added).
struct Run {
    bool ok = false;
    double recordMs = 0, wallMs = 0, gpuMs = 0;
};
// `prepare`: the recording's, before its lists (RunOptions::prepare). With `captured`, slot `readback` read back.
Run runTimed(Device& d, const PassGraph& g, const RecordFn& record,
             const std::function<std::string(Recording&)>& prepare = {}, Captures* captured = nullptr,
             uint32_t readback = ~0u) {
    Run out;
    Completion c;
    RunOptions o;
    o.last = &c;
    o.prepare = prepare;
    const auto t0 = std::chrono::steady_clock::now();
    Captures got = runGraph(
        d, g,
        [&](List& l, uint32_t p, Frame& f) {
            const auto r0 = std::chrono::steady_clock::now();
            const bool ok = record(l, p, f);
            out.recordMs += msSince(r0);
            return ok;
        },
        captured ? std::vector<uint32_t>{readback} : std::vector<uint32_t>{}, o);
    if (captured) *captured = std::move(got);
    out.wallMs = msSince(t0);
    out.ok = c.serial != 0 && c.outcome == Outcome::Completed;
    out.gpuMs = c.gpuEndNs > c.gpuStartNs ? double(c.gpuEndNs - c.gpuStartNs) / 1e6 : 0;
    return out;
}

// The medians of `runs` runs after `warm` unrecorded ones.
struct Figures {
    bool ok = true;
    double recordMs = 0, wallMs = 0, gpuMs = 0;
};
Figures measure(Device& d, const PassGraph& g, const RecordFn& record, uint32_t warm, uint32_t runs,
                const std::function<std::string(Recording&)>& prepare = {}) {
    Figures f;
    std::vector<double> rec, wall, gpu;
    for (uint32_t i = 0; i < warm + runs; ++i) {
        const Run r = runTimed(d, g, record, prepare);
        if (!r.ok) return f.ok = false, f;
        if (i < warm) continue;
        rec.push_back(r.recordMs), wall.push_back(r.wallMs), gpu.push_back(r.gpuMs);
    }
    const auto median = [](std::vector<double>& v) {
        std::sort(v.begin(), v.end());
        return v.empty() ? 0.0 : v[v.size() / 2];
    };
    f.recordMs = median(rec), f.wallMs = median(wall), f.gpuMs = median(gpu);
    return f;
}

// ---- The arms' graphs --------------------------------------------------------------------------------------------

constexpr uint32_t kDraws = 8;

struct Arm {  // a graph and how to record it
    PassGraph graph;
    RecordFn record;
    std::function<std::string(Recording&)> prepare;  // before its lists are recorded (RunOptions::prepare), if any
    uint32_t readback = ~0u;                          // its Readback slot, if any
};
// `passes` true: kDraws Render passes, each one draw; false: one Render pass of kDraws draws. `suspended` (with
// passes): each of the kDraws passes in a list of its own, every list after the first resuming the previous one's pass
// (Arm::prepare, detail::continueRenderPass), every pass given the instance's attachments (cleared once). `readback`:
// a copy of the colour target to a Readback slot after the last draw (the last list's second pass), its slot in
// Arm::readback.
Arm renderArm(Pipeline* blend, uint32_t w, uint32_t h, bool depth, bool passes, bool suspended = false,
              bool readback = false) {
    Builder b;
    const uint32_t T = b.texture(kTexColorTarget | (readback ? kTexCopySrc : 0u), Format::RGBA16Float, w, h);
    const uint32_t D = depth ? b.texture(kTexDepthTarget, Format::Depth32Float, w, h) : 0;
    const uint32_t n = passes ? kDraws : 1;
    for (uint32_t p = 0; p < n; ++p) {
        const Access a = p == 0 ? Access::Write : Access::ReadWrite;
        if (depth) b.render({{T, a, kStageColorTarget}, {D, a, kStageDepthTarget}});
        else b.render({{T, a, kStageColorTarget}});
    }
    Arm arm;
    if (readback) arm.readback = b.readback(uint64_t(w) * h * 8), b.copy(T, arm.readback);
    if (suspended) {
        std::vector<uint32_t> starts;
        for (uint32_t p = 1; p < n; ++p) starts.push_back(p);
        b.lists(starts);
        arm.prepare = [n](Recording& r) {
            for (uint32_t l = 1; l < n; ++l)
                if (std::string why = detail::continueRenderPass(r, l); !why.empty()) return why;
            return std::string();
        };
    }
    arm.graph = b.build();
    const uint32_t bytesPerRow = w * 8;
    arm.record = [blend, depth, passes, suspended, n, bytesPerRow](List& l, uint32_t p, Frame&) {
        if (p == n) return l.copy(p, 0, 0, 0, 0, bytesPerRow);  // the readback
        Attachment at[2];
        at[0].use = 0, at[0].load = p > 0 && !suspended;
        at[0].clear[3] = 1.0f;
        at[1].use = 1, at[1].load = p > 0 && !suspended, at[1].clearDepth = 1.0f;
        PassEncoder* e = l.render(p, {at, depth ? 2u : 1u});
        if (!e) return false;
        const BlendPush push;
        for (uint32_t i = 0; i < (passes ? 1 : kDraws); ++i) e->draw(blend, &push, sizeof push, 3);
        e->end();
        return true;
    };
    return arm;
}

constexpr uint32_t kComputeThreads = 4096;  // "small": 64 groups of csWrite

// `count` dispatches of csWrite, each writing a slot of its own: with `native`, every second one in a Native pass; with
// `timestamps`, a Timestamp pass after each but the last; cut into `lists` lists of as many passes each (it divides
// the passes), all in one segment.
Arm computeArm(Pipeline* write, uint32_t count, bool native, bool timestamps, uint32_t lists = 1) {
    Builder b;
    std::vector<uint32_t> slots;
    for (uint32_t i = 0; i < count; ++i) slots.push_back(b.scratch(kComputeThreads * 4));
    std::vector<int> kind;  // per pass: 0 Compute, 1 Native, 2 Timestamp
    for (uint32_t i = 0; i < count; ++i) {
        const bool isNative = native && i % 2 == 1;
        b.pass(isNative ? PassKind::Native : PassKind::Compute, {{slots[i], Access::Write, kStageCompute}});
        kind.push_back(isNative ? 1 : 0);
        if (timestamps && i + 1 < count) b.timestamp(), kind.push_back(2);
    }
    std::vector<uint32_t> starts;
    for (uint32_t l = 1; l < lists; ++l) starts.push_back(uint32_t(kind.size()) / lists * l);
    Arm arm;
    arm.graph = b.lists(starts).build();
    arm.record = [write, kind](List& l, uint32_t p, Frame&) {
        if (kind[p] == 2) return l.timestamp(p);
        PassEncoder* e = kind[p] == 1 ? l.native(p, NativeSafety::MutationSafe) : l.compute(p);
        if (!e) return false;
        WritePush push;
        push.dst = e->address(0), push.n = kComputeThreads, push.salt = p;
        if (kind[p] == 1) detail::dispatchInNativePass(*e, *write, &push, sizeof push, kComputeThreads / 64);
        else e->dispatch(write, &push, sizeof push, kComputeThreads / 64);
        e->end();
        return true;
    };
    return arm;
}

const char* shapeName(bool depth) { return depth ? "RGBA16F colour + Depth32Float depth" : "RGBA16F colour"; }

// The suspended arm (c) is not run on Metal (the backend the device reports, running kernels; not its trace device):
// its first submission fails there with MTL4CommandQueueErrorDomain error 1 at 3 to 4 ms, on every run (12 of 12 on
// the mini, 2026-12-14). Its cause is an open item (the follow-up row's first Metal item); KosmicKrisp and NVIDIA
// run it.
bool suspendedArmSkipped(Device& d) { return d.facts().backend == Backend::Metal && testkit::runsKernels(d); }
void saySuspendedArmSkipped(const char* pass) {
    std::printf("[gpu-battery] %s: %s; encoder cost, the suspended arm (c) NOT RUN on Metal: it fails with "
                "MTL4CommandQueueErrorDomain error 1 at 3-4 ms on every run (12 of 12 on the mini, 2026-12-14); open "
                "item\n",
                testkit::executor().c_str(), pass);
    std::fflush(stdout);
}

// ---- The validated small run ---------------------------------------------------------------------------------------

TEST(EncoderCostShape, EachArmCompletesWithNoErrorUnderValidation) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    RenderPipelineDesc rd;
    rd.module = shaders::cost(), rd.vertex = "vsCover", rd.fragment = "fsBlend", rd.label = "vsCover/fsBlend";
    rd.colors.push_back({Format::RGBA16Float, true, BlendFactor::SrcAlpha, BlendFactor::OneMinusSrcAlpha});
    auto blend = d->renderPipeline(rd);
    rd.depth = Format::Depth32Float, rd.depthWrite = true, rd.label = "vsCover/fsBlend, depth";
    auto blendDepth = d->renderPipeline(rd);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(blend && blendDepth && write);
    for (bool depth : {false, true})
        for (bool passes : {true, false}) {
            const Arm a = renderArm(depth ? blendDepth.get() : blend.get(), 64, 64, depth, passes);
            EXPECT_TRUE(runTimed(*d, a.graph, a.record).ok) << shapeName(depth) << (passes ? ", passes" : ", one pass");
        }
    // The boundary inside a suspended pass: its target holds the one pass's bytes.
    const bool skipSuspended = suspendedArmSkipped(*d);
    if (skipSuspended) saySuspendedArmSkipped("the validated shape pass");
    for (bool depth : {false, true}) {
        if (skipSuspended) break;
        Pipeline* p = depth ? blendDepth.get() : blend.get();
        const Arm s = renderArm(p, 64, 64, depth, true, true, true), one = renderArm(p, 64, 64, depth, false, false, true);
        Captures cs, cb;
        ASSERT_TRUE(runTimed(*d, s.graph, s.record, s.prepare, &cs, s.readback).ok) << shapeName(depth) << ", suspended";
        ASSERT_TRUE(runTimed(*d, one.graph, one.record, {}, &cb, one.readback).ok) << shapeName(depth) << ", one pass";
        ASSERT_EQ(cs.size(), 1u);
        ASSERT_EQ(cb.size(), 1u);
        if (testkit::runsKernels(*d))
            EXPECT_TRUE(cs[0] == cb[0]) << shapeName(depth) << ": the suspended pass's target differs from the one pass's";
    }
    for (bool native : {true, false}) {
        const Arm a = computeArm(write.get(), 32, native, false);
        EXPECT_TRUE(runTimed(*d, a.graph, a.record).ok) << (native ? "native" : "compute");
    }
    if (d->facts().timestamps)
        for (bool ts : {true, false}) {
            const Arm a = computeArm(write.get(), 16, false, ts);
            EXPECT_TRUE(runTimed(*d, a.graph, a.record).ok) << (ts ? "timestamps" : "none");
        }
    for (uint32_t lists : {32u, 8u}) {
        const Arm a = computeArm(write.get(), 32, false, false, lists);
        ASSERT_EQ(a.graph.lists.size(), lists);
        EXPECT_TRUE(runTimed(*d, a.graph, a.record).ok) << lists << " lists";
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

// ---- The cost run ---------------------------------------------------------------------------------------------------

TEST(EncoderCost, SameTargetRenderNativeComputeTimestampAndListBoundariesWithoutValidation) {
    const char* v = std::getenv("PALLADION_GPU_COST");
    if (!v || std::string(v) != "1") GTEST_SKIP() << "the cost run: PALLADION_GPU_COST=1 (run_battery.sh)";
    DeviceOptions o = testkit::options();
    ASSERT_FALSE(o.validation) << "the cost run is made without validation";
    o.submissionTiming = true;
    PLD_GPU_OPEN(d, o);
    ASSERT_TRUE(testkit::unvalidated(*d));
    if (!d->facts().timestamps) GTEST_SKIP() << testkit::executor() << ": no timestamps, so no GPU interval";
    const std::string tag = testkit::executor() + ": " + testkit::validationTag(*d);
    const bool metal = testkit::executor() == "metal";
    Kernels k(*d);
    RenderPipelineDesc rd;
    rd.module = shaders::cost(), rd.vertex = "vsCover", rd.fragment = "fsBlend", rd.label = "vsCover/fsBlend";
    rd.colors.push_back({Format::RGBA16Float, true, BlendFactor::SrcAlpha, BlendFactor::OneMinusSrcAlpha});
    auto blend = d->renderPipeline(rd);
    rd.depth = Format::Depth32Float, rd.depthWrite = true, rd.label = "vsCover/fsBlend, depth";
    auto blendDepth = d->renderPipeline(rd);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(blend && blendDepth && write);
    constexpr uint32_t warm = 2, runs = 20;
    const bool skipSuspended = suspendedArmSkipped(*d);
    if (skipSuspended) saySuspendedArmSkipped("the cost pass");

    struct Size {
        uint32_t w, h;
    };
    for (const Size s : {Size{1920, 1080}, Size{3840, 2160}})
        for (bool depth : {false, true}) {
            Pipeline* p = depth ? blendDepth.get() : blend.get();
            const Arm a = renderArm(p, s.w, s.h, depth, true), one = renderArm(p, s.w, s.h, depth, false);
            const Arm sus = renderArm(p, s.w, s.h, depth, true, true);
            const Figures fa = measure(*d, a.graph, a.record, warm, runs);
            const Figures fb = measure(*d, one.graph, one.record, warm, runs);
            const Figures fc = skipSuspended ? Figures{} : measure(*d, sus.graph, sus.record, warm, runs, sus.prepare);
            ASSERT_TRUE(fa.ok && fb.ok && fc.ok) << s.w << "x" << s.h << " " << shapeName(depth);
            const double perGpu = (fa.gpuMs - fb.gpuMs) / (kDraws - 1);
            const double perWall = (fa.wallMs - fb.wallMs) / (kDraws - 1);
            std::printf(
                "[gpu-battery] %s; encoder cost, same-target render %ux%u %s, %u blended full-target draws: (a) %u "
                "Render passes, the first clearing and every later one loading (load action Load), each storing (store "
                "action Store): GPU %.3f ms, wall %.3f ms, record %.3f ms; (b) one HAND-WRITTEN Render pass of the %u "
                "draws, clearing (Clear) and storing once (Store): GPU %.3f ms, wall %.3f ms, record %.3f ms; per "
                "boundary, (a - b) / %u: GPU %.3f ms (the honest figure: a boundary's store and load are GPU work), "
                "wall %.3f ms; a boundary is %.1f%% of (b)'s GPU time for the frame (medians of %u)\n",
                tag.c_str(), s.w, s.h, shapeName(depth), kDraws, kDraws, fa.gpuMs, fa.wallMs, fa.recordMs, kDraws,
                fb.gpuMs, fb.wallMs, fb.recordMs, kDraws - 1, perGpu, perWall,
                fb.gpuMs > 0 ? 100.0 * perGpu / fb.gpuMs : 0.0, runs);
            if (skipSuspended) continue;  // (c) not run (suspendedArmSkipped)
            std::printf(
                "[gpu-battery] %s; encoder cost, same-target render %ux%u %s, a boundary inside a suspended pass: (c) "
                "the %u draws as ONE Render pass in %u lists, each list's pass resuming the previous one's "
                "(detail::continueRenderPass: cleared once, stored once, %u command buffers): GPU %.3f ms, wall %.3f "
                "ms, record %.3f ms; per boundary, (c - b) / %u: GPU %.4f ms, wall %.4f ms, record %.4f ms; against "
                "(a), (a - c) / %u: GPU %.4f ms (what suspending saves of a store-and-load boundary) (medians of %u)\n",
                tag.c_str(), s.w, s.h, shapeName(depth), kDraws, kDraws, kDraws, fc.gpuMs, fc.wallMs, fc.recordMs,
                kDraws - 1, (fc.gpuMs - fb.gpuMs) / (kDraws - 1), (fc.wallMs - fb.wallMs) / (kDraws - 1),
                (fc.recordMs - fb.recordMs) / (kDraws - 1), kDraws - 1, (fa.gpuMs - fc.gpuMs) / (kDraws - 1), runs);
        }

    {
        constexpr uint32_t count = 32;
        const Arm a = computeArm(write.get(), count, true, false), b = computeArm(write.get(), count, false, false);
        const Figures fa = measure(*d, a.graph, a.record, warm, runs);
        const Figures fb = measure(*d, b.graph, b.record, warm, runs);
        ASSERT_TRUE(fa.ok && fb.ok) << "native compute";
        // On Metal (a) opens an encoder per pass and (b) one for all. Vulkan has no encoder: both arms record into one
        // command buffer, and every pass's close drops the bound pipeline and set (VkList::close), so the arms record
        // the same commands and (a - b) reads near 0 there.
        const uint32_t boundaries = count - 1;
        const char* form = metal ? "(the layer's dispatch recorded into its encoder), so %u encoders"
                                 : "(the layer's dispatch recorded into the list's command buffer; %u passes, no "
                                   "encoder on Vulkan)";
        char aForm[160];
        std::snprintf(aForm, sizeof aForm, form, count);
        std::printf("[gpu-battery] %s; encoder cost, Native compute: (a) %u dispatches of %u threads, every second in "
                    "a Native pass of its own %s: GPU %.3f ms, wall %.3f ms, record %.3f ms; (b) the same %u as "
                    "Compute passes%s: GPU %.3f ms, wall %.3f ms, record %.3f ms; per boundary, (a - b) / %u: record "
                    "%.4f ms and GPU %.4f ms%s, wall %.4f ms; no barrier in either (medians of %u)\n",
                    tag.c_str(), count, kComputeThreads, aForm, fa.gpuMs, fa.wallMs, fa.recordMs, count,
                    metal ? " in one encoder" : "", fb.gpuMs,
                    fb.wallMs, fb.recordMs, boundaries, (fa.recordMs - fb.recordMs) / boundaries,
                    (fa.gpuMs - fb.gpuMs) / boundaries,
                    metal ? " (the honest figures: an encoder is recorded on the CPU and opened on the GPU)"
                          : " (the same commands in both arms on Vulkan)",
                    (fa.wallMs - fb.wallMs) / boundaries, runs);
    }

    {
        constexpr uint32_t count = 16;
        const Arm a = computeArm(write.get(), count, false, true), b = computeArm(write.get(), count, false, false);
        const Figures fa = measure(*d, a.graph, a.record, warm, runs);
        const Figures fb = measure(*d, b.graph, b.record, warm, runs);
        ASSERT_TRUE(fa.ok && fb.ok) << "timestamps";
        const uint32_t stamps = count - 1;
        // Metal ends the command buffer at a Timestamp pass and waits on a queue event (MtlList::writeTimestamp);
        // Vulkan writes the timestamp in the command buffer, followed by a full execution barrier (VkList::open).
        std::printf("[gpu-battery] %s; encoder cost, timestamps: (a) %u dispatches of %u threads with a Timestamp pass "
                    "between each pair (%u; %s): GPU %.3f ms, wall %.3f ms, record %.3f ms; (b) none: GPU %.3f ms, "
                    "wall %.3f ms, record %.3f ms; per timestamp, (a - b) / %u: wall %.4f ms and GPU %.4f ms%s "
                    "(medians of %u)\n",
                    tag.c_str(), count, kComputeThreads, stamps,
                    metal ? "each ends its command buffer and waits on a queue event"
                          : "each written in the command buffer, then a full execution barrier",
                    fa.gpuMs, fa.wallMs, fa.recordMs, fb.gpuMs, fb.wallMs, fb.recordMs, stamps,
                    (fa.wallMs - fb.wallMs) / stamps, (fa.gpuMs - fb.gpuMs) / stamps,
                    metal ? " (the honest figure is wall: the event wait holds the queue, and the GPU interval spans "
                            "it). This BOUNDS what an in-encoder timestamp could save; it is not a measurement of that "
                            "form"
                          : " (an in-command-buffer timestamp and its barrier: the form Metal's figure bounds)",
                    runs);
    }

    {
        constexpr uint32_t count = 32;
        const Arm one = computeArm(write.get(), count, false, false, 1);
        const Figures fb = measure(*d, one.graph, one.record, warm, runs);
        ASSERT_TRUE(fb.ok) << "one list";
        for (uint32_t lists : {8u, 32u}) {
            const Arm a = computeArm(write.get(), count, false, false, lists);
            const Figures fa = measure(*d, a.graph, a.record, warm, runs);
            ASSERT_TRUE(fa.ok) << lists << " lists";
            const uint32_t boundaries = lists - 1;
            std::printf("[gpu-battery] %s; encoder cost, list boundaries: (a) %u Compute passes of %u threads in %u "
                        "lists of %u, one segment (%u command buffers, %s): GPU %.3f ms, wall %.3f ms, record %.3f ms; "
                        "(b) the same %u in one list: GPU %.3f ms, wall %.3f ms, record %.3f ms; per boundary, "
                        "(a - b) / %u: GPU %.4f ms, wall %.4f ms, record %.4f ms; no barrier in either (medians of "
                        "%u)\n",
                        tag.c_str(), count, kComputeThreads, lists, count / lists, lists,
                        metal ? "each with its allocator and argument table, committed together"
                              : "each from its list's set, submitted together",
                        fa.gpuMs, fa.wallMs, fa.recordMs, count, fb.gpuMs, fb.wallMs, fb.recordMs, boundaries,
                        (fa.gpuMs - fb.gpuMs) / boundaries, (fa.wallMs - fb.wallMs) / boundaries,
                        (fa.recordMs - fb.recordMs) / boundaries, runs);
        }
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::gpu::battery
