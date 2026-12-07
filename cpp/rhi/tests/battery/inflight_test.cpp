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
    gd.bindGroupLayouts = std::span<BindGroupLayout* const>(ls, 1);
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
                    recordGpuTime("inflight.frame", ts[1] - ts[0]);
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
            fs.release(k, last, [&run, &retired, f, bytes = s.bytes] {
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
        const Frames got = render(*cd, cfg);
        const char* what = slotTargets ? "copy queue, a target per slot" : "copy queue, one shared target";
        expectComplete(got, cfg, what);
        EXPECT_EQ(differing(got, want), 0u) << what << ": frames differ from oracle mode";
        if (cd->caps().copyQueue) EXPECT_GT(got.queueWaits, 0u) << what << ": the copies wait for the frames";
    }
    EXPECT_EQ(cd->errorCount(), 0u);
    EXPECT_EQ(cd->syncCounters().fullBarriers, 0u);
}

// The negative control: the copy queue does not wait for the frame it reads back. Synchronisation validation does not
// see it (S3); the comparison with oracle mode must. The post pass spins, so the copy overtakes it every time.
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
