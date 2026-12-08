// Frames in flight and the copy queue (gate K2.b): the same frames, bit for bit, with 1, 2 and 3 frames in flight
// under derived synchronisation, in oracle mode, and with the readback on the copy queue (the L4); a dropped wait of
// one queue on the other is caught by that comparison. Each frame's timestamps are read once its submission has
// completed, while timing is on, with zero errors; upload staging is pooled, so its allocations do not grow with
// the frames.
#include "battery.h"
#include "palladion/rhi/frames.h"
#include "palladion/shaders/pld_rhi_battery_shaders.h"

#include <atomic>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace battery {
namespace {

namespace sh = palladion::rhi::battery;

constexpr uint32_t kSize = 64, kRowBytes = 256, kFrameBytes = kRowBytes * kSize;

struct Config {
    uint32_t slots = 1;
    bool copyQueue = false;  // the readback on Queue::Copy
    bool slotTargets = false;  // each slot its own post-processed target (else one, shared by the frames)
    uint32_t frames = 12;
    uint32_t spin = 2000;  // before each write of the geometry and post passes
    std::string timing;    // the measurement each frame's GPU time is recorded under ("": none, as for the oracle's
                           // references and the deliberately slow controls)
};

struct Frames {
    std::vector<std::vector<uint8_t>> frames;
    uint32_t retired = 0;           // frames whose callback ran
    uint32_t timestampsRead = 0;    // frames whose GPU time was read after completion
    uint64_t stagingChunks = 0;     // allocated during the frames
    uint64_t queueWaits = 0;
};

// Renders cfg.frames frames on `d` and returns them as read back.
Frames render(Device& d, const Config& cfg) {
    std::vector<std::function<void()>> cleanup;
    auto keep = [&](auto* x) {
        if (x) cleanup.push_back([&d, x] { d.destroy(x); });
        return x;
    };
    const ShaderSource& src = sh::inflight();
    BindGroupLayout* lg = keep(createBindGroupLayout(d, src, 0));
    BindGroupLayout* lp = keep(createBindGroupLayout(d, src, 1));
    ShaderModule* mod = keep(createShaderModule(d, src));
    BindGroupLayout* ls[] = {lg, lp};
    ComputePipelineDesc gd;
    gd.compute = {mod, "csGeometry"};
    gd.bindGroupLayouts = ls;  // every entry point's Metal code declares both groups
    ComputePipeline* geometry = keep(d.createComputePipeline(gd));
    ComputePipelineDesc pd;
    pd.compute = {mod, "csPost"};
    pd.bindGroupLayouts = ls;
    ComputePipeline* post = keep(d.createComputePipeline(pd));
    const VertexAttribute attrs[] = {{0, VertexFormat::Float2, 0}, {1, VertexFormat::Uint, 8}};
    const VertexBufferLayout vl[] = {{12, StepMode::Vertex, attrs}};
    const ColorTargetState ct[] = {colorTarget(Format::RGBA8Unorm)};
    RenderPipelineDesc rd;
    rd.vertex = {mod, "vsTri"};
    rd.fragment = {mod, "fsTri"};
    rd.bindGroupLayouts = ls;
    rd.vertexBuffers = vl;
    rd.colorTargets = ct;
    rd.sampleCount = 4;
    RenderPipeline* tri = keep(d.createRenderPipeline(rd));

    // Shared by the frames: the geometry, the multisampled target and its resolve.
    Buffer* geom = keep(d.createBuffer({1024 * 4, kBufStorage | kBufVertex | kBufIndex, "geometry"}));
    Texture* ms = keep(d.createTexture({Format::RGBA8Unorm, kSize, kSize, 4, kTexRenderAttachment, "ms"}));
    Texture* resolved = keep(d.createTexture({Format::RGBA8Unorm, kSize, kSize, 1, kTexRenderAttachment | kTexSampled, "resolved"}));
    // Per slot: uniforms, readback, groups (and the post target, when the frames do not share it).
    struct Slot {
        Buffer *u, *readback;
        Texture* post;
        BindGroup *g, *p;
        const uint8_t* bytes;
    };
    std::vector<Slot> slots(cfg.slots);
    Texture* sharedPost = nullptr;
    for (Slot& s : slots) {
        s.u = keep(d.createBuffer({16, kBufUniform | kBufCopyDst, "frame u"}));
        s.readback = keep(d.createBuffer({kFrameBytes, kBufReadback | kBufCopyDst, "frame readback"}));
        if (cfg.slotTargets || !sharedPost)
            s.post = keep(d.createTexture({Format::RGBA8Unorm, kSize, kSize, 1, kTexStorage | kTexCopySrc, "post"}));
        else
            s.post = sharedPost;
        if (!cfg.slotTargets) sharedPost = s.post;
        const BindGroupEntry ge[] = {bindBuffer(0, s.u), bindBuffer(1, geom)};
        s.g = keep(d.createBindGroup({lg, ge, "geometry"}));
        const BindGroupEntry pe[] = {bindBuffer(0, s.u), bindTexture(1, resolved), bindTexture(2, s.post)};
        s.p = keep(d.createBindGroup({lp, pe, "post"}));
        s.bytes = static_cast<const uint8_t*>(d.mapRead(s.readback));
    }
    Frames run;
    if (!(lg && lp && mod && geometry && post && tri && geom && ms && resolved)) {
        for (auto it = cleanup.rbegin(); it != cleanup.rend(); ++it) (*it)();
        return run;
    }
    run.frames.assign(cfg.frames, {});
    std::atomic<uint32_t> retired{0};
    const uint64_t chunksBefore = d.syncCounters().stagingChunks, waitsBefore = d.syncCounters().queueWaits;
    {
        FrameSlots fs(d, cfg.slots);
        std::vector<SubmitSerial> timed(cfg.slots, 0);  // the slot's last frame's timed submission
        for (uint32_t f = 0; f < cfg.frames; ++f) {
            const uint32_t k = fs.acquire();
            if (timed[k] && d.caps().timestamps) {  // the frame that held the slot has completed
                uint64_t ts[2];
                if (d.readTimestamps(timed[k], ts)) {
                    ++run.timestampsRead;
                    if (!cfg.timing.empty()) recordGpuTime(cfg.timing.c_str(), ts[1] - ts[0]);
                }
            }
            Slot& s = slots[k];
            const uint32_t u[4] = {f, cfg.spin, 0, 0};
            d.writeBuffer(s.u, 0, u, 16);
            CommandEncoder* enc = d.beginCommands();
            enc->writeTimestamp();
            {
                BindGroup* gs[] = {s.g};
                ComputePass* c = enc->beginComputePass({gs, "geometry"});
                c->setPipeline(geometry);
                c->setBindGroup(0, s.g);
                c->dispatch(1);
                c->end();
            }
            {
                ColorAttachment ca[1];
                ca[0].texture = ms;
                ca[0].resolveTarget = resolved;
                ca[0].store = StoreOp::Discard;
                ca[0].clear[0] = 0.1;
                ca[0].clear[3] = 1.0;
                Buffer* vb[] = {geom};
                RenderPassDesc rp;
                rp.color = ca;
                rp.vertexBuffers = rp.indexBuffers = vb;
                rp.label = "triangles";
                RenderPass* p = enc->beginRenderPass(rp);
                p->setPipeline(tri);
                p->setVertexBuffer(0, geom);
                p->setIndexBuffer(geom, IndexType::Uint32, 256 * 4);
                p->drawIndexed(48);
                p->end();
            }
            {
                BindGroup* gs[] = {s.p};
                ComputePass* c = enc->beginComputePass({gs, "post"});
                c->setPipeline(post);
                c->setBindGroup(1, s.p);
                c->dispatch(kSize / 8, kSize / 8);
                c->end();
            }
            enc->writeTimestamp();
            if (!cfg.copyQueue) enc->copyTextureToBuffer(s.post, s.readback, 0, kRowBytes);
            SubmitSerial last = timed[k] = d.submit(enc);
            if (cfg.copyQueue) {
                CommandEncoder* c = d.beginCommands(Queue::Copy);
                c->copyTextureToBuffer(s.post, s.readback, 0, kRowBytes);
                last = d.submit(c);
            }
            const SubmitSerial frame[] = {timed[k], last};  // the render, and the copy when on the copy queue
            const std::span<const SubmitSerial> serials(frame, cfg.copyQueue ? 2 : 1);
            fs.release(k, serials, [&run, &retired, f, bytes = s.bytes](SubmitOutcome o) {
                EXPECT_EQ(o, SubmitOutcome::Completed);
                run.frames[f].assign(bytes, bytes + kFrameBytes);
                retired.fetch_add(1);
            });
        }
        fs.drain();
        for (uint32_t k = 0; k < cfg.slots; ++k)
            if (timed[k] && d.caps().timestamps) {
                uint64_t ts[2];
                if (d.readTimestamps(timed[k], ts)) ++run.timestampsRead;
            }
    }
    run.retired = retired.load();
    run.stagingChunks = d.syncCounters().stagingChunks - chunksBefore;
    run.queueWaits = d.syncCounters().queueWaits - waitsBefore;
    for (auto it = cleanup.rbegin(); it != cleanup.rend(); ++it) (*it)();
    return run;
}

uint32_t differing(const Frames& a, const Frames& b) {
    uint32_t n = 0;
    for (size_t f = 0; f < a.frames.size(); ++f) n += f >= b.frames.size() || a.frames[f] != b.frames[f];
    return n;
}

std::string hashOf(const std::vector<uint8_t>& v) {
    uint64_t h = 1469598103934665603ull;
    for (uint8_t b : v) h = (h ^ b) * 1099511628211ull;
    char hex[17];
    std::snprintf(hex, sizeof hex, "%016llx", (unsigned long long)h);
    return hex;
}

class Inflight : public Case {
protected:
    Frames oracle(const Config& cfg) {
        DeviceOptions o;
        o.sync = SyncMode::Oracle;
        std::unique_ptr<Device> od = makeDevice(o);
        EXPECT_TRUE(od);
        if (!od) return {};
        Config c = cfg;
        c.slots = 1;
        c.copyQueue = false;
        c.timing.clear();
        Frames r = render(*od, c);
        EXPECT_EQ(od->errorCount(), 0u) << "oracle mode";
        return r;
    }
    void expectComplete(const Frames& r, const Config& cfg, const char* what) {
        ASSERT_EQ(r.frames.size(), cfg.frames) << what;
        EXPECT_EQ(r.retired, cfg.frames) << what << ": every frame rendered and retired";
        for (uint32_t f = 1; f < cfg.frames; ++f)
            EXPECT_NE(r.frames[f], r.frames[f - 1]) << what << ": frames " << f - 1 << " and " << f << " should differ";
        if (dev().caps().timestamps) EXPECT_EQ(r.timestampsRead, cfg.frames) << what;
    }
};

TEST_F(Inflight, OneTwoAndThreeFramesInFlightGiveTheOraclesFrames) {
    Config cfg;
    const Frames want = oracle(cfg);
    expectComplete(want, cfg, "oracle");
    for (uint32_t n = 1; n <= 3; ++n) {
        cfg.slots = n;
        cfg.timing = "inflight.frame." + std::to_string(n) + "-in-flight";
        const Frames got = render(dev(), cfg);
        const std::string what = std::to_string(n) + " in flight";
        expectComplete(got, cfg, what.c_str());
        EXPECT_EQ(differing(got, want), 0u) << what << ": frames differ from oracle mode";
        // Pooled staging: what the frames allocate is bounded by the frames in flight, not by the frames.
        EXPECT_LE(got.stagingChunks, uint64_t(n) + 1) << what;
    }
    recordObservation("inflight.frame5", hashOf(want.frames[5]));
}

class CopyQueue : public Inflight {
protected:
    std::unique_ptr<Device> copyDevice(SyncMode sync, std::vector<std::string>* errors = nullptr) {
        DeviceOptions o;
        o.sync = sync;
        o.copyQueue = true;
        if (errors) o.onError = [errors](const char* m) { errors->emplace_back(m); };
        return makeDevice(o);
    }
};

TEST_F(CopyQueue, ReadbackOnTheCopyQueueGivesTheOraclesFrames) {
    std::unique_ptr<Device> cd = copyDevice(SyncMode::Derived);
    ASSERT_TRUE(cd);
    if (requireCopyQueue()) ASSERT_TRUE(cd->caps().copyQueue) << "this host has a copy queue";
    recordObservation("copy-queue", cd->caps().copyQueue ? "yes" : "no (copy encoders run on the main queue)");
    Config cfg;
    cfg.slots = 3;
    cfg.copyQueue = true;
    const Frames want = oracle(cfg);
    for (bool slotTargets : {false, true}) {
        cfg.slotTargets = slotTargets;
        cfg.timing = slotTargets ? "copy-queue.frame.target-per-slot" : "copy-queue.frame.shared-target";
        const Frames got = render(*cd, cfg);
        const char* what = slotTargets ? "copy queue, a target per slot" : "copy queue, one shared target";
        expectComplete(got, cfg, what);
        EXPECT_EQ(differing(got, want), 0u) << what << ": frames differ from oracle mode";
        if (cd->caps().copyQueue) EXPECT_GT(got.queueWaits, 0u) << what << ": the copies wait for the frames";
    }
    EXPECT_EQ(cd->errorCount(), 0u);
    EXPECT_EQ(cd->syncCounters().fullBarriers, 0u);
}

// A queue's wait on the other queue's batch is submitted even when that batch completed, and was retired, before the
// waiting work was recorded: completion seen by the host does not make the writes visible to the other queue.
TEST_F(CopyQueue, AWaitOnACompletedBatchIsStillSubmitted) {
    std::unique_ptr<Device> cd = copyDevice(SyncMode::Derived);
    ASSERT_TRUE(cd);
    if (!cd->caps().copyQueue) {
        if (requireCopyQueue()) FAIL() << "this host has a copy queue";
        GTEST_SKIP() << "no copy queue here";
    }
    Device& d = *cd;
    std::vector<uint32_t> v(64);
    for (uint32_t i = 0; i < 64; ++i) v[i] = i * 7u + 3u;
    Buffer* src = d.createBuffer({256, kBufCopySrc | kBufCopyDst, "src"});
    Buffer* x = d.createBuffer({256, kBufCopySrc | kBufCopyDst, "x"});
    Buffer* rb = d.createBuffer({256, kBufReadback | kBufCopyDst, "rb"});
    ASSERT_TRUE(src && x && rb);
    d.writeBuffer(src, 0, v.data(), 256);
    CommandEncoder* m = d.beginCommands();
    m->copyBufferToBuffer(src, 0, x, 0, 256);  // the main queue writes x
    const SubmitSerial produced = d.submit(m);
    d.wait(produced);
    ASSERT_TRUE(d.completed(produced));
    const uint64_t before = d.syncCounters().queueWaits;
    CommandEncoder* c = d.beginCommands(Queue::Copy);
    c->copyBufferToBuffer(x, 0, rb, 0, 256);  // the copy queue reads it
    d.wait(d.submit(c));
    EXPECT_EQ(d.syncCounters().queueWaits - before, 1u) << "the copy queue waits for the main queue's write";
    EXPECT_EQ(std::memcmp(d.mapRead(rb), v.data(), 256), 0);
    EXPECT_EQ(d.errorCount(), 0u);
    d.destroy(rb);
    d.destroy(x);
    d.destroy(src);
}

// A layout change on one queue waits for the other queue's reads in the old layout: the main queue copies a texture
// (the copy-source layout), the copy queue reads it in that layout, and the main queue then samples it (a layout
// change, under the copy queue's read).
TEST_F(CopyQueue, ALayoutChangeWaitsForTheOtherQueuesReads) {
    std::unique_ptr<Device> cd = copyDevice(SyncMode::Derived);
    ASSERT_TRUE(cd);
    if (!cd->caps().copyQueue) {
        if (requireCopyQueue()) FAIL() << "this host has a copy queue";
        GTEST_SKIP() << "no copy queue here";
    }
    Device& d = *cd;
    const ShaderSource& src = sh::syncstats();
    BindGroupLayout* lf = createBindGroupLayout(d, src, 0);
    BindGroupLayout* lc = createBindGroupLayout(d, src, 1);
    BindGroupLayout* li = createBindGroupLayout(d, src, 2);
    BindGroupLayout* ls = createBindGroupLayout(d, src, 3);
    ShaderModule* mod = createShaderModule(d, src);
    auto pipe = [&](const char* entry) {
        BindGroupLayout* layouts[] = {lf, lc, li, ls};  // every entry point's Metal code declares all four groups
        ComputePipelineDesc p;
        p.compute = {mod, entry};
        p.bindGroupLayouts = layouts;
        p.label = entry;
        return d.createComputePipeline(p);
    };
    Texture* t = d.createTexture({Format::RGBA8Unorm, 8, 8, 1, kTexStorage | kTexSampled | kTexCopySrc, "t"});
    Buffer* a = d.createBuffer({2048, kBufReadback | kBufCopyDst, "main-copy"});
    Buffer* b = d.createBuffer({2048, kBufReadback | kBufCopyDst, "copy-queue-copy"});
    Buffer* o = d.createBuffer({256, kBufStorage | kBufCopySrc, "sampled"});
    Buffer* oRead = d.createBuffer({256, kBufReadback | kBufCopyDst, "sampled-read"});
    ASSERT_TRUE(lf && lc && li && ls && mod && t && a && b && o && oRead);
    const BindGroupEntry ei[] = {bindTexture(0, t)};
    const BindGroupEntry es[] = {bindTexture(0, t), bindBuffer(1, o)};
    BindGroup* gi = d.createBindGroup({li, ei, "image"});
    BindGroup* gs = d.createBindGroup({ls, es, "sample"});
    ComputePipeline* write = pipe("csImage");
    ComputePipeline* sample = pipe("csSampleImage");
    ASSERT_TRUE(gi && gs && write && sample);
    auto run = [&](CommandEncoder* enc, ComputePipeline* p, uint32_t index, BindGroup* g) {
        BindGroup* groups[] = {g};
        ComputePass* c = enc->beginComputePass({groups, "layout-change"});
        c->setPipeline(p);
        c->setBindGroup(index, g);
        c->dispatch(1, 1);
        c->end();
    };
    CommandEncoder* enc = d.beginCommands();
    run(enc, write, 2, gi);
    enc->copyTextureToBuffer(t, a, 0, 256);  // the copy-source layout
    d.submit(enc);
    enc = d.beginCommands(Queue::Copy);
    enc->copyTextureToBuffer(t, b, 0, 256);  // read in that layout, on the copy queue
    d.submit(enc);
    const uint64_t before = d.syncCounters().queueWaits;
    enc = d.beginCommands();
    run(enc, sample, 3, gs);  // the change to the sampled layout
    enc->copyBufferToBuffer(o, 0, oRead, 0, 256);
    d.wait(d.submit(enc));
    EXPECT_EQ(d.syncCounters().queueWaits - before, 1u) << "the layout change waits for the copy queue's read";
    const auto* pa = static_cast<const uint32_t*>(d.mapRead(a));
    const auto* pb = static_cast<const uint32_t*>(d.mapRead(b));
    const auto* ps = static_cast<const uint32_t*>(d.mapRead(oRead));
    uint32_t wrong = 0;
    for (uint32_t y = 0; y < 8; ++y)
        for (uint32_t x = 0; x < 8; ++x) {
            const uint32_t texel = x | (y << 8) | (255u << 24);
            wrong += pa[y * 64 + x] != texel;
            wrong += pb[y * 64 + x] != texel;
            wrong += ps[y * 8 + x] != (x | (y << 8));
        }
    EXPECT_EQ(wrong, 0u) << "the oracle's values: both copies and the samples";
    EXPECT_EQ(d.errorCount(), 0u);
    for (ComputePipeline* p : {write, sample}) d.destroy(p);
    for (BindGroup* g : {gi, gs}) d.destroy(g);
    for (Buffer* x : {a, b, o, oRead}) d.destroy(x);
    d.destroy(t);
    d.destroy(mod);
    for (BindGroupLayout* l : {lf, lc, li, ls}) d.destroy(l);
}

// A buffer destroyed after a copy-queue encoder recorded a read of it, with its upload still pending, is released
// only once that read has completed. The submit is two submissions (the upload on the main queue, then the copy on the
// copy queue); cleanups run between their completions, so a release tied to the first would free the buffer under
// the copy (the validation layer reports it, and the copy may read freed memory).
TEST_F(CopyQueue, AResourceDestroyedBeforeACopyQueueReadOutlivesTheRead) {
    std::unique_ptr<Device> cd = copyDevice(SyncMode::Derived);
    ASSERT_TRUE(cd);
    if (!cd->caps().copyQueue) {
        if (requireCopyQueue()) FAIL() << "this host has a copy queue";
        GTEST_SKIP() << "no copy queue here";
    }
    Device& d = *cd;
    constexpr uint64_t kBytes = 256ull << 20;  // a copy long enough for cleanups to run while it is in flight
    std::vector<uint32_t> v(kBytes / 4);
    for (size_t i = 0; i < v.size(); ++i) v[i] = uint32_t(i) * 2654435761u + 1u;
    Buffer* x = d.createBuffer({kBytes, kBufCopySrc | kBufCopyDst, "destroyed-source"});
    Buffer* y = d.createBuffer({kBytes, kBufCopySrc | kBufCopyDst, "destination"});
    Buffer* rb = d.createBuffer({4096, kBufReadback | kBufCopyDst, "destination-read"});
    ASSERT_TRUE(x && y && rb);
    d.writeBuffer(x, 0, v.data(), kBytes);  // pending: it goes with the copy encoder's submit
    CommandEncoder* c = d.beginCommands(Queue::Copy);
    c->copyBufferToBuffer(x, 0, y, 0, kBytes);
    d.destroy(x);
    const SubmitSerial copied = d.submit(c);
    uint32_t cleanups = 0;
    while (!d.completed(copied)) {  // each beginCommands collects what has completed
        d.submit(d.beginCommands());
        ++cleanups;
    }
    CommandEncoder* m = d.beginCommands();
    m->copyBufferToBuffer(y, kBytes - 4096, rb, 0, 4096);
    d.wait(d.submit(m));
    EXPECT_EQ(std::memcmp(d.mapRead(rb), v.data() + (kBytes - 4096) / 4, 4096), 0);
    EXPECT_GT(cleanups, 0u) << "the copy completed before any cleanup ran";
    EXPECT_EQ(d.errorCount(), 0u);
    d.destroy(rb);
    d.destroy(y);
}

// The negative control: the copy queue does not wait for the frame it reads back. Synchronisation validation does not
// see it (S3); the comparison with oracle mode must. The post pass spins, so the copy overtakes it every time. A race
// between the two queues on the GPU: the completion timeline, which covers every earlier submission of both queues,
// cannot prove it constructed, and neither side can be held back by program order as handoff_test.cpp's controls are.
TEST_F(CopyQueue, ADroppedQueueWaitIsCaught) {
    std::vector<std::string> errors;
    std::unique_ptr<Device> cd = copyDevice(SyncMode::DropQueueWaits, &errors);
    ASSERT_TRUE(cd);
    if (!cd->caps().copyQueue) {
        if (requireCopyQueue()) FAIL() << "this host has a copy queue";
        GTEST_SKIP() << "no copy queue here";
    }
    Config cfg;
    cfg.slots = 3;
    cfg.copyQueue = true;
    cfg.slotTargets = true;
    cfg.frames = 6;
    cfg.spin = 200000;
    const Frames want = oracle(cfg);
    const Frames got = render(*cd, cfg);
    const uint32_t wrong = differing(got, want);
    recordObservation("copy-queue.dropped-wait.frames-wrong", std::to_string(wrong) + " of " + std::to_string(cfg.frames));
    recordObservation("copy-queue.dropped-wait.validation-errors", std::to_string(cd->errorCount()));
    EXPECT_GT(wrong, 0u) << "a copy queue that did not wait gave the oracle's frames";
}

}  // namespace
}  // namespace battery
