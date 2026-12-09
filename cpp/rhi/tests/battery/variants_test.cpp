// A pass with variants under the render preset (K2.c, C1 FD7 and FD8): battery.resolve resolves through the preset to
// a native variant (Metal 4 tile memory on Metal; a native dispatch on Vulkan), whose frames with three frames in
// flight under derived synchronisation are bit-identical to its own oracle run and within one code of the shared
// variant's.
#include "battery.h"
#include "palladion/rhi/frames.h"
#include "palladion/shaders/pld_rhi_battery_shaders.h"
#include "variants.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>

namespace battery {
namespace {

namespace sh = palladion::rhi::battery;

class SharedResolve final : public ResolveVariant {
public:
    SharedResolve(Device& d, const ResolveScene& s) : scene_(s) {
        BindGroupLayout* ls[] = {s.sceneLayout, s.resolveLayout};
        ComputePipelineDesc cd;
        cd.compute = {s.module, "csResolve"};
        cd.bindGroupLayouts = ls;
        cd.label = "battery.resolve shared";
        dev_ = &d;
        resolve_ = d.createComputePipeline(cd);
    }
    ~SharedResolve() override {
        if (resolve_) dev_->destroy(resolve_);
    }
    void record(CommandEncoder* enc, BindGroup* sceneGroup, Buffer*) override {
        renderSceneToSamples(enc, scene_, sceneGroup);
        BindGroup* gs[] = {scene_.resolveGroup};
        ComputePass* c = enc->beginComputePass({gs, "resolve shared"});
        c->setPipeline(resolve_);
        c->setBindGroup(1, scene_.resolveGroup);
        c->dispatch(kResolveSize / 8, kResolveSize / 8);
        c->end();
    }
    bool ok() const { return resolve_ != nullptr; }

private:
    Device* dev_ = nullptr;
    ResolveScene scene_;
    ComputePipeline* resolve_ = nullptr;
};

}  // namespace

#ifndef __APPLE__
std::unique_ptr<ResolveVariant> makeTileResolve(Device&, const ResolveScene&) { return nullptr; }
std::unique_ptr<TileWriter> makeTileWriter(Device&) { return nullptr; }
#endif

void renderSceneToSamples(CommandEncoder* enc, const ResolveScene& s, BindGroup* sceneGroup) {
    ColorAttachment ca;
    ca.texture = s.ms;
    ca.clear[0] = 32 / 255.0;
    ca.clear[1] = 16 / 255.0;
    ca.clear[2] = 8 / 255.0;
    ca.clear[3] = 1.0;
    BindGroup* gs[] = {sceneGroup};
    RenderPassDesc rp;
    rp.color = std::span<const ColorAttachment>(&ca, 1);
    rp.bindGroups = gs;
    rp.label = "scene";
    RenderPass* r = enc->beginRenderPass(rp);
    r->setPipeline(s.scenePipeline);
    r->setBindGroup(0, sceneGroup);
    r->draw(s.vertexCount, 1, 0, 0);
    r->end();
}

void registerResolveVariants(VariantRegistry& r) {
    r.add({"battery.resolve", "shared", kBackendVulkan | kBackendMetal});
    r.add({"battery.resolve", "tile", kBackendMetal, kCapTileMemory});
    r.add({"battery.resolve", "native_cs", kBackendVulkan});
    r.prefer("battery.resolve", palladion::schema::Backend::Metal, {"tile", "shared"});
    r.prefer("battery.resolve", palladion::schema::Backend::Vulkan, {"native_cs", "shared"});
}

std::unique_ptr<ResolveVariant> makeResolveVariant(std::string_view variant, Device& d, const ResolveScene& s) {
    if (variant == "tile") return makeTileResolve(d, s);
    if (variant == "native_cs") return makeNativeComputeResolve(d, s);
    if (variant == "shared") {
        auto v = std::make_unique<SharedResolve>(d, s);
        if (v->ok()) return v;
    }
    return nullptr;
}

namespace {

constexpr uint32_t kRowBytes = 256, kFrameBytes = kRowBytes * kResolveSize, kFrames = 9;

struct VariantFrames {
    std::vector<std::vector<uint8_t>> frames;
    bool ok = false;
};

// Twelve triangles with edges at every angle, moving by a 64th of clip space per frame.
std::vector<float> triangles() {
    std::vector<float> v;
    for (uint32_t t = 0; t < 12; ++t) {
        const float cx = -0.8f + 0.15f * float(t % 6) * 2.0f, cy = t < 6 ? -0.4f : 0.45f;
        const float a = 0.3f + 0.05f * float(t), b = 0.21f + 0.03f * float(t % 5);
        const float pts[3][2] = {{cx - a, cy - b}, {cx + b, cy - a * 0.5f}, {cx - b * 0.25f, cy + a}};
        for (auto& p : pts) v.insert(v.end(), {p[0], p[1], float(t + 1), 0.0f});
    }
    return v;
}

// Renders kFrames frames of battery.resolve through `variant` on `d`, `slots` frames in flight. With `delay`, each
// frame's uniform upload is staged (behind a staged texture upload) after that many bytes of other uploads, so it lands
// late in its submission.
VariantFrames render(Device& d, std::string_view variant, uint32_t slots, uint64_t delay = 0) {
    VariantFrames run;
    std::vector<std::function<void()>> cleanup;
    auto keep = [&](auto* x) {
        if (x) cleanup.push_back([&d, x] { d.destroy(x); });
        return x;
    };
    ResolveScene s;
    s.module = keep(createShaderModule(d, sh::variants()));
    s.sceneLayout = keep(createBindGroupLayout(d, sh::variants(), 0));
    s.resolveLayout = keep(createBindGroupLayout(d, sh::variants(), 1));
    const std::vector<float> tris = triangles();
    s.vertexCount = uint32_t(tris.size() / 4);
    s.tris = keep(d.createBuffer({tris.size() * 4, kBufStorage | kBufCopyDst, "triangles"}));
    d.writeBuffer(s.tris, 0, tris.data(), tris.size() * 4);
    const ColorTargetState ct = colorTarget(Format::RGBA8Unorm);
    RenderPipelineDesc rd;
    rd.vertex = {s.module, "vsScene"};
    rd.fragment = {s.module, "fsScene"};
    BindGroupLayout* both[] = {s.sceneLayout, s.resolveLayout};  // the entry points' Metal code declares both groups
    rd.bindGroupLayouts = both;
    rd.colorTargets = std::span<const ColorTargetState>(&ct, 1);
    rd.sampleCount = 4;
    rd.label = "scene";
    s.scenePipeline = keep(d.createRenderPipeline(rd));
    s.ms = keep(d.createTexture({Format::RGBA8Unorm, kResolveSize, kResolveSize, 4, kTexRenderAttachment | kTexSampled,
                                 "samples"}));
    s.out = keep(d.createTexture({Format::RGBA8Unorm, kResolveSize, kResolveSize, 1, kTexStorage | kTexCopySrc,
                                  "resolved"}));
    const BindGroupEntry re[] = {bindTexture(0, s.ms), bindTexture(1, s.out)};
    s.resolveGroup = keep(d.createBindGroup({s.resolveLayout, re, "resolve"}));
    struct Slot {
        Buffer *u, *readback;
        BindGroup* g;
        const uint8_t* bytes;
    };
    std::vector<Slot> slot(slots);
    for (Slot& k : slot) {
        k.u = keep(d.createBuffer({16, kBufUniform | kBufCopyDst, "frame u"}));
        k.readback = keep(d.createBuffer({kFrameBytes, kBufReadback | kBufCopyDst, "frame readback"}));
        const BindGroupEntry ge[] = {bindBuffer(0, k.u), bindBuffer(1, s.tris)};
        k.g = keep(d.createBindGroup({s.sceneLayout, ge, "scene"}));
        k.bytes = static_cast<const uint8_t*>(d.mapRead(k.readback));
    }
    std::unique_ptr<ResolveVariant> v;
    if (s.module && s.scenePipeline && s.resolveGroup) v = makeResolveVariant(variant, d, s);
    if (v) {
        run.frames.assign(kFrames, {});
        std::atomic<uint32_t> retired{0};
        Buffer* bulk = delay ? keep(d.createBuffer({delay, kBufCopyDst, "delay"})) : nullptr;
        // An upload of a texture of its own goes first: every backend stages it, so the uploads after it are staged
        // too, whether or not the previous frame has completed (Metal writes shared memory directly otherwise).
        Texture* staged = delay ? keep(d.createTexture({Format::RGBA8Unorm, 1, 1, 1, kTexCopyDst, "staged"})) : nullptr;
        const std::vector<uint8_t> bulkBytes(delay, 0x5a);
        FrameSlots fs(d, slots);
        for (uint32_t f = 0; f < kFrames; ++f) {
            const uint32_t k = fs.acquire();
            const float u[4] = {float(f), 0, 0, 0};
            if (bulk) {
                static const uint8_t kTexel[4] = {};
                d.writeTexture(staged, kTexel, 4);
                d.writeBuffer(bulk, 0, bulkBytes.data(), delay);
            }
            d.writeBuffer(slot[k].u, 0, u, 16);
            CommandEncoder* enc = d.beginCommands();
            v->record(enc, slot[k].g, slot[k].u);
            enc->copyTextureToBuffer(s.out, slot[k].readback, 0, kRowBytes);
            fs.release(k, d.submit(enc), [&run, &retired, f, bytes = slot[k].bytes](SubmitOutcome o) {
                EXPECT_EQ(o, SubmitOutcome::Completed);
                run.frames[f].assign(bytes, bytes + kFrameBytes);
                retired.fetch_add(1);
            });
        }
        fs.drain();
        run.ok = retired.load() == kFrames;
    }
    v.reset();
    for (auto it = cleanup.rbegin(); it != cleanup.rend(); ++it) (*it)();
    return run;
}

uint32_t maxCodeDifference(const VariantFrames& a, const VariantFrames& b) {
    uint32_t m = 0;
    for (size_t f = 0; f < a.frames.size() && f < b.frames.size(); ++f)
        for (uint32_t y = 0; y < kResolveSize; ++y)
            for (uint32_t x = 0; x < kResolveSize * 4; ++x)
                m = std::max(m, uint32_t(std::abs(int(a.frames[f][y * kRowBytes + x]) - int(b.frames[f][y * kRowBytes + x]))));
    return m;
}

class Variants : public Case {};

TEST_F(Variants, ThePresetsNativeVariantMatchesItsOracleAndTheSharedVariant) {
    VariantRegistry registry;
    registerResolveVariants(registry);
    const auto preset = builtinPreset("preview", registry);
    ASSERT_TRUE(preset);
    std::string why;
    const auto resolved = resolvePreset(*preset, registry, dev().caps(), &why);
    ASSERT_TRUE(resolved) << why;
    const std::string variant(resolved->variant("battery.resolve"));
    // Every backend the battery runs on resolves to its native variant: tile memory on Metal, native_cs on Vulkan.
    EXPECT_EQ(variant, dev().caps().backend == Backend::Metal ? "tile" : "native_cs");
    recordObservation("variants.battery.resolve", variant);
    recordObservation("variants.preset_key", resolved->key.hex());

    DeviceOptions o;
    o.sync = SyncMode::Oracle;
    std::unique_ptr<Device> od = makeDevice(o);
    ASSERT_TRUE(od);
    const VariantFrames oracle = render(*od, variant, 1);
    EXPECT_EQ(od->errorCount(), 0u) << "oracle mode";
    const VariantFrames derived = render(dev(), variant, 3);
    const VariantFrames shared = render(dev(), "shared", 3);
    ASSERT_TRUE(oracle.ok && derived.ok && shared.ok);
    for (uint32_t f = 1; f < kFrames; ++f) EXPECT_NE(derived.frames[f], derived.frames[f - 1]) << "frame " << f;
    for (uint32_t f = 0; f < kFrames; ++f)
        EXPECT_EQ(derived.frames[f], oracle.frames[f]) << variant << ": frame " << f << " differs from oracle mode";
    const uint32_t diff = maxCodeDifference(derived, shared);
    EXPECT_LE(diff, 1u) << variant << " against shared";
    recordObservation("variants.max_code_vs_shared", std::to_string(diff));
    recordFrame("variant-resolve", kResolveSize, kResolveSize, derived.frames[4].data(), kRowBytes);
}

// The identity above has teeth: the tile variant without its derived barrier differs from oracle mode. The barrier
// orders the pass after its frame's uniform upload (and after the previous frame's copy of the resolved texture); each
// upload is staged behind 16 MiB of others, so without the barrier the pass reads the uniform before it lands. Without
// that delay the race was lost on about one run in three on the mini (M2 Pro); with it, on none of 400. A run that
// shows no wrong frame is tried again, up to kAttempts runs.
TEST_F(Variants, ADroppedNativeBarrierIsCaught) {
    if (!dev().caps().tileMemory) GTEST_SKIP() << "no tile memory";
    constexpr uint32_t kAttempts = 3;
    constexpr uint64_t kDelay = 16ull << 20;
    DeviceOptions o;
    o.sync = SyncMode::Oracle;
    std::unique_ptr<Device> od = makeDevice(o);
    ASSERT_TRUE(od);
    const VariantFrames oracle = render(*od, "tile", 1);
    ASSERT_TRUE(oracle.ok);
    uint32_t differ = 0, attempt = 0;
    while (!differ && attempt++ < kAttempts) {
        dropNativeBarrier = true;
        const VariantFrames dropped = render(dev(), "tile", 3, kDelay);
        dropNativeBarrier = false;
        ASSERT_TRUE(dropped.ok);
        for (uint32_t f = 0; f < kFrames; ++f) differ += dropped.frames[f] != oracle.frames[f];
    }
    recordObservation("variants.dropped_barrier_frames_wrong", std::to_string(differ) + " of " +
                                                                   std::to_string(kFrames) + " on run " +
                                                                   std::to_string(std::min(attempt, kAttempts)));
    EXPECT_GT(differ, 0u) << "in " << kAttempts
                          << " runs, frames without the native pass's barrier matched oracle mode: the control saw "
                             "nothing";
}

TEST(VariantRules, ANativePassDeclaresEveryUseOnce) {
    NegativeDevice n;
    if (!n.create()) GTEST_SKIP() << "no device";
    Device& d = *n.dev;
    Texture* sampled = d.createTexture({Format::RGBA8Unorm, 4, 4, 1, kTexSampled | kTexRenderAttachment, "sampled"});
    Buffer* b = d.createBuffer({64, kBufStorage, "b"});
    const uint32_t before = d.errorCount();
    CommandEncoder* enc = d.beginCommands();
    // A texture written by shaders without storage usage; one used two ways; a use with no stage.
    const NativeUse bad[][1] = {{{sampled, nullptr, Access::Write, kNativeCompute}},
                                {{sampled, nullptr, Access::Read, kNativeCompute | kNativeColorAttachment}},
                                {{nullptr, b, Access::Read, 0}}};
    for (const auto& u : bad) EXPECT_EQ(enc->beginNativePass({u, "bad"}), nullptr);
    if (d.caps().backend == Backend::Vulkan) {
        const NativeUse tile[] = {{nullptr, b, Access::Write, kNativeTile}};
        EXPECT_EQ(enc->beginNativePass({tile, "tile on Vulkan"}), nullptr);
    }
    // A pass may not begin inside a native pass.
    const NativeUse ok[] = {{nullptr, b, Access::Write, kNativeCompute}};
    NativePass* np = enc->beginNativePass({ok, "ok"});
    ASSERT_TRUE(np);
    EXPECT_EQ(enc->beginComputePass({}), nullptr);
    np->end();
    d.wait(d.submit(enc));
    EXPECT_EQ(d.errorCount() - before, d.caps().backend == Backend::Vulkan ? 5u : 4u);
    d.destroy(sampled);
    d.destroy(b);
}

}  // namespace
}  // namespace battery
