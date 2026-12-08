// The shader portability rules of rhi.h (S3 section 4.3, F3). Each case runs the rule's form, which must give the
// closed-form result on this backend, and records what the non-portable control does here.
#include "battery.h"
#include "palladion/shaders/pld_rhi_battery_shaders.h"

#include <cmath>

namespace battery {
namespace {

namespace sh = palladion::rhi::battery;

class Portability : public Case {
protected:
    static constexpr uint32_t W = 32, H = 32;
    struct Uniforms {
        float viewport[4];
        float plane[4];
    };
    BindGroupLayout* l0 = nullptr;
    BindGroupLayout* l1 = nullptr;
    ShaderModule* mod = nullptr;
    Buffer* ubo = nullptr;

    void SetUp() override {
        Case::SetUp();
        if (IsSkipped() || HasFatalFailure()) return;
        const Uniforms u = {{float(W), float(H), 0, 0}, {0.5f, 0.2f, -0.15f, 0}};
        ubo = buffer(sizeof u, kBufUniform, "u", &u);
        l0 = layout(sh::portability(), 0);
        l1 = layout(sh::portability(), 1);
        mod = module(sh::portability());
        ASSERT_TRUE(ubo && l0 && l1 && mod);
    }
    RenderPipeline* fullscreen(const char* vs, const char* fs, std::span<const ColorTargetState> targets,
                               uint32_t samples) {
        BindGroupLayout* layouts[] = {l0, l1};  // the entry points' Metal code declares both groups
        RenderPipelineDesc d;
        d.vertex = {mod, vs};
        d.fragment = {mod, fs};
        d.bindGroupLayouts = layouts;
        d.colorTargets = targets;
        d.sampleCount = samples;
        d.label = fs;
        return pipeline(d);
    }
    // One full-screen draw per pipeline, each with its own group 0.
    void pass(CommandEncoder* enc, std::span<const ColorAttachment> color, std::span<RenderPipeline* const> pipes,
              std::span<BindGroup* const> groups, const char* label) {
        RenderPassDesc rp;
        rp.color = color;
        rp.bindGroups = groups;
        rp.label = label;
        RenderPass* p = enc->beginRenderPass(rp);
        for (size_t i = 0; i < pipes.size(); ++i) {
            p->setPipeline(pipes[i]);
            p->setBindGroup(0, groups[i]);
            p->draw(3);
        }
        p->end();
    }
};

// Rule 1: per-sample depth comes from the depth plane of an interpolated clip-space varying, never SV_Position.z.
TEST_F(Portability, DepthPlaneGivesSampleDepthUnderSampleRateShading) {
    Texture* planeDepth = texture({Format::R32Float, W, H, 4, kTexRenderAttachment | kTexSampled, "plane-depth"});
    Texture* positionDepth = texture({Format::R32Float, W, H, 4, kTexRenderAttachment | kTexSampled, "position-depth"});
    Buffer* counters = buffer(16, kBufStorage, "counters");
    Buffer* samples = buffer(W * H * 8 * 4, kBufStorage | kBufCopySrc, "samples");
    Buffer* samplesRead = buffer(W * H * 8 * 4, kBufReadback | kBufCopyDst, "samples-read");
    BindGroup* g0 = group(l0, {bindBuffer(0, ubo), bindBuffer(1, counters)}, "port");
    BindGroup* g1 = group(l1, {bindTexture(0, planeDepth), bindTexture(1, positionDepth), bindBuffer(2, samples)}, "gather");
    const ColorTargetState targets[] = {colorTarget(Format::R32Float), colorTarget(Format::R32Float)};
    RenderPipeline* depthPipe = fullscreen("vsPlane", "fsDepth", targets, 4);
    BindGroupLayout* layouts[] = {l0, l1};
    ComputePipelineDesc cd;
    cd.compute = {mod, "csGather"};
    cd.bindGroupLayouts = layouts;
    cd.label = "gather";
    ComputePipeline* gather = pipeline(cd);
    ASSERT_TRUE(g0 && g1 && depthPipe && gather);

    CommandEncoder* enc = dev().beginCommands();
    const uint32_t t0 = enc->writeTimestamp();
    ColorAttachment ca[2];
    ca[0].texture = planeDepth;
    ca[1].texture = positionDepth;
    RenderPipeline* pipes[] = {depthPipe};
    BindGroup* groups[] = {g0};
    pass(enc, ca, pipes, groups, "depth");
    BindGroup* both[] = {g0, g1};
    ComputePass* c = enc->beginComputePass({both, "gather"});
    c->setPipeline(gather);
    c->setBindGroup(0, g0);
    c->setBindGroup(1, g1);
    c->dispatch(W / 8, H / 8);
    c->end();
    enc->copyBufferToBuffer(samples, 0, samplesRead, 0, W * H * 8 * 4);
    submitTimed(enc, "depth-plane", t0);

    const float sp[4][2] = {{0.375f, 0.125f}, {0.875f, 0.375f}, {0.125f, 0.625f}, {0.625f, 0.875f}};
    const auto* got = read<float>(samplesRead);
    uint32_t planeOff = 0, positionOff = 0, positionAtCentre = 0;
    double planeWorst = 0;
    for (uint32_t y = 0; y < H; ++y)
        for (uint32_t x = 0; x < W; ++x)
            for (int s = 0; s < 4; ++s) {
                const double nx = (x + sp[s][0]) / W * 2 - 1, ny = 1 - (y + sp[s][1]) / H * 2;
                const double want = 0.5 + 0.2 * nx - 0.15 * ny;
                const float* px = got + (y * W + x) * 8;
                planeWorst = std::max(planeWorst, std::fabs(px[s] - want));
                planeOff += std::fabs(px[s] - want) > 1e-5;
                positionOff += std::fabs(px[4 + s] - want) > 1e-5;
                const double cx = (x + 0.5) / W * 2 - 1, cy = 1 - (y + 0.5) / H * 2;
                positionAtCentre += std::fabs(px[4 + s] - (0.5 + 0.2 * cx - 0.15 * cy)) <= 1e-5;
            }
    EXPECT_EQ(planeOff, 0u) << "samples whose depth-plane depth is off the closed form (worst " << planeWorst << ")";
    recordObservation("depth.control.sv-position-z", std::to_string(positionOff) + " of " + std::to_string(W * H * 4) +
                                                         " samples off their depth, " + std::to_string(positionAtCentre) +
                                                         " at the pixel centre's");
}

// Rule 4 (Apple GPUs): after a device-memory atomic under multisampling, side effects are gated to one sample.
// The rule's form is the gated function on Metal and the plain one on Vulkan; the control is the other.
TEST_F(Portability, AtomicTailRunsOncePerFragment) {
    Texture* target = texture({Format::RGBA8Unorm, W, H, 4, kTexRenderAttachment, "target"});
    Buffer* plain = buffer(16, kBufStorage | kBufCopySrc | kBufCopyDst, "counters-plain");
    Buffer* gated = buffer(16, kBufStorage | kBufCopySrc | kBufCopyDst, "counters-gated");
    Buffer* readPlain = buffer(16, kBufReadback | kBufCopyDst, "read-plain");
    Buffer* readGated = buffer(16, kBufReadback | kBufCopyDst, "read-gated");
    BindGroup* gp = group(l0, {bindBuffer(0, ubo), bindBuffer(1, plain)}, "plain");
    BindGroup* gg = group(l0, {bindBuffer(0, ubo), bindBuffer(1, gated)}, "gated");
    const ColorTargetState targets[] = {colorTarget(Format::RGBA8Unorm)};
    RenderPipeline* pPlain = fullscreen("vsTriangle", "fsAtomic", targets, 4);
    RenderPipeline* pGated = fullscreen("vsTriangle", "fsAtomicGated", targets, 4);
    ASSERT_TRUE(target && gp && gg && pPlain && pGated);

    CommandEncoder* enc = dev().beginCommands();
    const uint32_t t0 = enc->writeTimestamp();
    enc->clearBuffer(plain, 0, 16);
    enc->clearBuffer(gated, 0, 16);
    ColorAttachment ca[1];
    ca[0].texture = target;
    ca[0].store = StoreOp::Discard;
    RenderPipeline* pipes[] = {pPlain, pGated};
    BindGroup* groups[] = {gp, gg};
    pass(enc, ca, pipes, groups, "atomics");
    enc->copyBufferToBuffer(plain, 0, readPlain, 0, 16);
    enc->copyBufferToBuffer(gated, 0, readGated, 0, 16);
    submitTimed(enc, "atomic-gate", t0);

    // Fragments: pixels with at least one covered sample of the standard 4x pattern (framebuffer y down).
    const float sp[4][2] = {{0.375f, 0.125f}, {0.875f, 0.375f}, {0.125f, 0.625f}, {0.625f, 0.875f}};
    const float vx[3] = {-0.83f, 0.77f, -0.13f}, vy[3] = {-0.71f, -0.29f, 0.91f};
    float fx[3], fy[3];
    for (int i = 0; i < 3; ++i) {
        fx[i] = (vx[i] * 0.5f + 0.5f) * W;
        fy[i] = (0.5f - vy[i] * 0.5f) * H;
    }
    uint32_t fragments = 0;
    for (uint32_t y = 0; y < H; ++y)
        for (uint32_t x = 0; x < W; ++x) {
            bool any = false;
            for (auto& s : sp) {
                bool pos = false, neg = false;
                for (int i = 0; i < 3; ++i) {
                    const int j = (i + 1) % 3;
                    const float e = (fx[j] - fx[i]) * (y + s[1] - fy[i]) - (fy[j] - fy[i]) * (x + s[0] - fx[i]);
                    (e > 0 ? pos : neg) = true;
                }
                any = any || !(pos && neg);
            }
            fragments += any;
        }
    const bool metal = dev().caps().backend == Backend::Metal;
    const uint32_t plainRuns = read<uint32_t>(readPlain)[1], gatedRuns = read<uint32_t>(readGated)[1];
    recordObservation("atomic.tail-runs", "plain " + std::to_string(plainRuns) + ", gated " +
                                              std::to_string(gatedRuns) + ", for " + std::to_string(fragments) +
                                              " fragments");
    if (!metal && dev().caps().adapter.find("Apple") != std::string::npos) {
        // Vulkan on an Apple GPU (KosmicKrisp): the GPU replays the tail per covered sample, and the gate is not
        // available (SV_SampleIndex makes the shader sample-rate, with one bit of coverage per invocation). No form
        // runs once per fragment here; the battery records both.
        return;
    }
    EXPECT_EQ(metal ? gatedRuns : plainRuns, fragments)
        << "the code after the atomic, in the rule's form (" << (metal ? "gated" : "plain") << "), once per fragment";
}

// Rule 2: a fragment with side effects leaves by `return`; the control writes after `discard`.
TEST_F(Portability, ReturnEndsAFragmentWithSideEffects) {
    Texture* target = texture({Format::RGBA8Unorm, W, H, 1, kTexRenderAttachment, "target"});
    Buffer* counters = buffer(16, kBufStorage | kBufCopySrc | kBufCopyDst, "counters");
    Buffer* readBack = buffer(16, kBufReadback | kBufCopyDst, "counters-read");
    BindGroup* g = group(l0, {bindBuffer(0, ubo), bindBuffer(1, counters)}, "discard");
    const ColorTargetState targets[] = {colorTarget(Format::RGBA8Unorm)};
    RenderPipeline* pReturn = fullscreen("vsFullscreen", "fsReturn", targets, 1);
    RenderPipeline* pDiscard = fullscreen("vsFullscreen", "fsDiscard", targets, 1);
    ASSERT_TRUE(target && g && pReturn && pDiscard);

    CommandEncoder* enc = dev().beginCommands();
    const uint32_t t0 = enc->writeTimestamp();
    enc->clearBuffer(counters, 0, 16);
    ColorAttachment ca[1];
    ca[0].texture = target;
    ca[0].store = StoreOp::Discard;
    RenderPipeline* pipes[] = {pReturn, pDiscard};
    BindGroup* groups[] = {g, g};
    pass(enc, ca, pipes, groups, "discard");
    enc->copyBufferToBuffer(counters, 0, readBack, 0, 16);
    submitTimed(enc, "discard", t0);

    const auto* c = read<uint32_t>(readBack);
    EXPECT_EQ(c[2], W * H / 2) << "fragments of even columns";
    recordObservation("discard.control.writes", std::to_string(c[3]) + " for " + std::to_string(W * H / 2) +
                                                    " surviving fragments");
}

// Coverage after the early depth test (patch post_depth_coverage): where an occluder covers some samples of a pixel,
// the patched entry point's coverage leaves them out; the unpatched control's does not.
class PostDepthCoverage : public Case {};

TEST_F(PostDepthCoverage, CoverageLeavesOutSamplesThatFailTheDepthTest) {
    if (!dev().caps().postDepthCoverage) GTEST_SKIP() << "no post-depth coverage on this device";
    const uint32_t W = 32, H = 32;
    const ShaderSource& src = sh::coverage();
    ShaderModule* mod = module(src);
    BindGroupLayout* l0 = layout(src, 0);
    Texture* depth = texture({Format::Depth32Float, W, H, 4, kTexRenderAttachment, "depth"});
    Texture* patched = texture({Format::R32Uint, W, H, 4, kTexRenderAttachment | kTexSampled, "masks"});
    Texture* raw = texture({Format::R32Uint, W, H, 4, kTexRenderAttachment | kTexSampled, "masks-raw"});
    Buffer* samples = buffer(W * H * 4 * 4, kBufStorage | kBufCopySrc, "samples");
    Buffer* readPatched = buffer(W * H * 4 * 4, kBufReadback | kBufCopyDst, "samples-read");
    Buffer* readRaw = buffer(W * H * 4 * 4, kBufReadback | kBufCopyDst, "samples-raw-read");
    ASSERT_TRUE(mod && l0 && depth && patched && raw);
    BindGroup* gPatched = group(l0, {bindTexture(0, patched), bindBuffer(1, samples)}, "gather");
    BindGroup* gRaw = group(l0, {bindTexture(0, raw), bindBuffer(1, samples)}, "gather-raw");

    BindGroupLayout* layouts[] = {l0};  // every entry point's Metal code declares it; only csGather touches it
    RenderPipelineDesc occ;
    occ.vertex = {mod, "vsOccluder"};
    occ.bindGroupLayouts = layouts;
    occ.depth = {Format::Depth32Float, CompareOp::Greater, true};
    occ.sampleCount = 4;
    occ.label = "occluder";
    const ColorTargetState targets[] = {colorTarget(Format::R32Uint)};
    RenderPipelineDesc cov;
    cov.vertex = {mod, "vsQuad"};
    cov.fragment = {mod, "fsCoverage"};
    cov.bindGroupLayouts = layouts;
    cov.colorTargets = targets;
    cov.depth = {Format::Depth32Float, CompareOp::Greater, false};
    cov.sampleCount = 4;
    cov.label = "coverage";
    RenderPipelineDesc covRaw = cov;
    covRaw.fragment = {mod, "fsCoverageRaw"};
    covRaw.label = "coverage-raw";
    ComputePipelineDesc gd;
    gd.compute = {mod, "csGather"};
    gd.bindGroupLayouts = layouts;
    gd.label = "gather";
    RenderPipeline* pOcc = pipeline(occ);
    RenderPipeline* pCov = pipeline(cov);
    RenderPipeline* pRaw = pipeline(covRaw);
    ComputePipeline* pGather = pipeline(gd);
    ASSERT_TRUE(gPatched && gRaw && pOcc && pCov && pRaw && pGather);

    CommandEncoder* enc = dev().beginCommands();
    const uint32_t t0 = enc->writeTimestamp();
    {
        RenderPassDesc rp;
        rp.depth.texture = depth;
        rp.label = "occluder";
        RenderPass* p = enc->beginRenderPass(rp);
        p->setPipeline(pOcc);
        p->draw(3);
        p->end();
    }
    for (auto [target, pipe] : {std::pair{patched, pCov}, std::pair{raw, pRaw}}) {
        ColorAttachment ca[1];
        ca[0].texture = target;
        RenderPassDesc rp;
        rp.color = ca;
        rp.depth.texture = depth;
        rp.depth.readOnly = true;
        rp.label = "coverage";
        RenderPass* p = enc->beginRenderPass(rp);
        p->setPipeline(pipe);
        p->draw(6);
        p->end();
    }
    for (auto [g, readBack] : {std::pair{gPatched, readPatched}, std::pair{gRaw, readRaw}}) {
        BindGroup* groups[] = {g};
        ComputePass* c = enc->beginComputePass({groups, "gather"});
        c->setPipeline(pGather);
        c->setBindGroup(0, g);
        c->dispatch(W / 8, H / 8);
        c->end();
        enc->copyBufferToBuffer(samples, 0, readBack, 0, W * H * 4 * 4);
    }
    submitTimed(enc, "post-depth-coverage", t0);

    // Closed form on the standard 4x pattern, framebuffer y down: the occluder's samples keep the clear value 0; any
    // other sample holds the coverage of the quad triangle it lies in (y > x or y < x), less the occluded samples.
    const float sp[4][2] = {{0.375f, 0.125f}, {0.875f, 0.375f}, {0.125f, 0.625f}, {0.625f, 0.875f}};
    const float vx[3] = {-0.83f, 0.77f, -0.13f}, vy[3] = {-0.71f, -0.29f, 0.91f};
    float fx[3], fy[3];
    for (int i = 0; i < 3; ++i) {
        fx[i] = (vx[i] * 0.5f + 0.5f) * W;
        fy[i] = (0.5f - vy[i] * 0.5f) * H;
    }
    auto occluded = [&](float x, float y) {
        bool pos = false, neg = false;
        for (int i = 0; i < 3; ++i) {
            const int j = (i + 1) % 3;
            const float e = (fx[j] - fx[i]) * (y - fy[i]) - (fy[j] - fy[i]) * (x - fx[i]);
            (e > 0 ? pos : neg) = true;
        }
        return !(pos && neg);
    };
    const auto* gotPatched = read<uint32_t>(readPatched);
    const auto* gotRaw = read<uint32_t>(readRaw);
    uint32_t wrong = 0, partial = 0, rawDiffers = 0;
    for (uint32_t y = 0; y < H; ++y)
        for (uint32_t x = 0; x < W; ++x) {
            uint32_t occMask = 0, lower = 0;  // lower: samples of the triangle y > x
            for (int s = 0; s < 4; ++s) {
                occMask |= uint32_t(occluded(x + sp[s][0], y + sp[s][1])) << s;
                lower |= uint32_t(y + sp[s][1] > x + sp[s][0]) << s;
            }
            partial += occMask != 0 && occMask != 0xF;
            for (int s = 0; s < 4; ++s) {
                const uint32_t raster = (lower >> s) & 1 ? lower : 0xFu & ~lower;
                const uint32_t want = (occMask >> s) & 1 ? 0u : raster & ~occMask;
                const size_t i = (y * W + x) * 4 + s;
                wrong += gotPatched[i] != want;
                rawDiffers += gotRaw[i] != want;
            }
        }
    EXPECT_GT(partial, 20u) << "pixels the occluder covers in part";
    EXPECT_EQ(wrong, 0u) << "samples whose post-depth coverage is off the closed form";
    recordObservation("post-depth-coverage.control.samples-off", std::to_string(rawDiffers) + " of " +
                                                                      std::to_string(W * H * 4) + " without the patch");
}

}  // namespace
}  // namespace battery
