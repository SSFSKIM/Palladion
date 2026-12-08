// The smoke frame, ported from the S3 spike: every interface feature the Tier-1 prototype uses, in one submission,
// checked against closed-form probes and exact per-sample counts.
#include "battery.h"
#include "palladion/shaders/pld_rhi_battery_shaders.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace battery {
namespace {

namespace sh = palladion::rhi::battery;

class Smoke : public Case {};

TEST_F(Smoke, FrameMatchesClosedForm) {
    const ShaderSource& src = sh::smoke();
    const uint32_t W = 64, H = 64;
    Texture* color = texture({Format::RGBA16Float, W, H, 4, kTexRenderAttachment | kTexSampled, "color"});
    Texture* ids = texture({Format::RG16Uint, W, H, 4, kTexRenderAttachment | kTexSampled, "ids"});
    Texture* depth = texture({Format::Depth32Float, W, H, 4, kTexRenderAttachment | kTexSampled, "depth"});
    Texture* resolved = texture({Format::RGBA16Float, W, H, 1, kTexRenderAttachment | kTexCopySrc, "resolved"});
    Texture* lut = texture({Format::RGBA8Unorm, 2, 2, 1, kTexSampled | kTexCopyDst, "lut"});
    ASSERT_TRUE(color && ids && depth && resolved && lut);
    std::vector<uint8_t> lutPx(256 * 2, 0);
    const uint8_t texels[4][4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 255, 255}};
    std::memcpy(&lutPx[0], texels[0], 4);
    std::memcpy(&lutPx[4], texels[1], 4);
    std::memcpy(&lutPx[256], texels[2], 4);
    std::memcpy(&lutPx[260], texels[3], 4);
    dev().writeTexture(lut, lutPx.data(), 256);
    Sampler* samp = sampler();

    struct FrameUniforms {
        float viewProj[16];
        float tint[4];
        uint32_t size[4];
    } fu = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, {1, 1, 0.5f, 1}, {W, H, 0, 0}};
    struct DrawRec {
        float model[16];
        float color[4];
        uint32_t id, pad[3];
    };
    const DrawRec draws[2] = {{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0.5f, 1}, {1, 0, 0, 1}, 1, {}},    // z = 0.5
                              {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0.25f, 1}, {0, 1, 0, 1}, 2, {}}};  // z = 0.25
    FrameUniforms fuB = fu;
    fuB.tint[1] = 0.5f;
    fuB.tint[2] = 1.0f;
    Buffer* ubo = buffer(sizeof fu, kBufUniform, "frame", &fu);
    Buffer* uboB = buffer(sizeof fuB, kBufUniform, "frameB", &fuB);
    Buffer* drawBuf = buffer(sizeof draws, kBufStorage, "draws", draws);

    struct V {
        float pos[3];
        float uv[2];
    };
    const V verts[] = {
        {{-0.9f, -0.9f, 0}, {0, 0}}, {{0.9f, -0.9f, 0}, {1, 0}}, {{-0.9f, 0.9f, 0}, {0, 1}},  // CCW: front
        {{-0.5f, -0.5f, 0}, {0, 0}}, {{-0.5f, 0.7f, 0}, {0, 1}}, {{0.7f, 0.7f, 0}, {1, 1}},   // CW: back
        {{-0.5f, -0.5f, 0}, {0, 0}}, {{0.7f, 0.7f, 0}, {1, 1}},  {{0.7f, -0.5f, 0}, {1, 0}},
    };
    const uint32_t instanceIdx[] = {0, 1, 2, 3};
    const uint16_t quadIdx[] = {0, 1, 2, 3, 4, 5};
    Buffer* vbuf = buffer(sizeof verts, kBufVertex, "verts", verts);
    Buffer* ibuf = buffer(sizeof instanceIdx, kBufVertex, "instances", instanceIdx);
    Buffer* xbuf = buffer(sizeof quadIdx, kBufIndex, "indices", quadIdx);
    Buffer* hist = buffer(32 * 4, kBufStorage | kBufCopySrc | kBufCopyDst, "histogram");
    Buffer* histRead = buffer(32 * 4, kBufReadback | kBufCopyDst, "histogram-read");
    const uint32_t rowBytes = 512;  // 64 texels * 8 bytes
    Buffer* pixRead = buffer(uint64_t(rowBytes) * H, kBufReadback | kBufCopyDst, "pixels-read");

    BindGroupLayout* frameLayout = layout(src, 0);
    BindGroupLayout* resolveLayout = layout(src, 1);
    BindGroup* frameGroup = group(frameLayout, {bindBuffer(0, ubo), bindBuffer(1, drawBuf)}, "frame");
    BindGroup* frameGroupB = group(frameLayout, {bindBuffer(0, uboB), bindBuffer(1, drawBuf)}, "frameB");
    BindGroup* resolveGroup = group(resolveLayout,
                                    {bindTexture(0, color), bindTexture(1, ids), bindTexture(2, depth),
                                     bindTexture(3, lut), bindSampler(4, samp), bindBuffer(5, hist)},
                                    "resolve");
    ASSERT_TRUE(frameGroup && frameGroupB && resolveGroup);

    ShaderModule* mod = module(src);
    ASSERT_TRUE(mod);
    const VertexAttribute vattrs[] = {{0, VertexFormat::Float3, 0}, {1, VertexFormat::Float2, 12}};
    const VertexAttribute iattrs[] = {{2, VertexFormat::Uint, 0}};
    const VertexBufferLayout vlayouts[] = {{sizeof(V), StepMode::Vertex, vattrs}, {4, StepMode::Instance, iattrs}};
    const ColorTargetState sceneTargets[] = {colorTarget(Format::RGBA16Float), colorTarget(Format::RG16Uint)};
    BindGroupLayout* sceneLayouts[] = {frameLayout, resolveLayout};  // the scene's Metal code declares both groups
    RenderPipelineDesc sp;
    sp.vertex = {mod, "vsScene"};
    sp.fragment = {mod, "fsScene"};
    sp.bindGroupLayouts = sceneLayouts;
    sp.vertexBuffers = vlayouts;
    sp.colorTargets = sceneTargets;
    sp.depth = {Format::Depth32Float, CompareOp::Greater, true};
    sp.sampleCount = 4;
    sp.label = "scene";
    const ColorTargetState resolveTargets[] = {colorTarget(Format::RGBA16Float)};
    BindGroupLayout* resolveLayouts[] = {frameLayout, resolveLayout};
    RenderPipelineDesc rpd;
    rpd.vertex = {mod, "vsFullscreen"};
    rpd.fragment = {mod, "fsResolve"};
    rpd.bindGroupLayouts = resolveLayouts;
    rpd.colorTargets = resolveTargets;
    rpd.label = "resolve";
    ComputePipelineDesc cpd;
    cpd.compute = {mod, "csCount"};
    cpd.bindGroupLayouts = resolveLayouts;
    cpd.label = "count";
    RenderPipeline* scenePipe = pipeline(sp);
    RenderPipeline* resolvePipe = pipeline(rpd);
    ComputePipeline* countPipe = pipeline(cpd);
    ASSERT_TRUE(scenePipe && resolvePipe && countPipe);

    CommandEncoder* enc = dev().beginCommands();
    const uint32_t t0 = enc->writeTimestamp();
    enc->clearBuffer(hist, 0, 32 * 4);
    {
        ColorAttachment ca[2];
        ca[0].texture = color;
        ca[0].clear[0] = 0.1;
        ca[0].clear[1] = 0.2;
        ca[0].clear[2] = 0.3;
        ca[0].clear[3] = 1.0;
        ca[1].texture = ids;
        BindGroup* groups[] = {frameGroup, frameGroupB};
        Buffer* vbs[] = {vbuf, ibuf};
        Buffer* ibs[] = {xbuf};
        RenderPassDesc rp;
        rp.color = ca;
        rp.depth.texture = depth;
        rp.depth.clear = 0.0f;
        rp.bindGroups = groups;
        rp.vertexBuffers = vbs;
        rp.indexBuffers = ibs;
        rp.label = "scene";
        RenderPass* p = enc->beginRenderPass(rp);
        p->setPipeline(scenePipe);
        p->setBindGroup(0, frameGroup);
        p->setVertexBuffer(0, vbuf);
        p->setVertexBuffer(1, ibuf);
        p->draw(3, 1, 0, 0);              // draw 0: the triangle, drawIdx attribute = instances[0]
        p->setBindGroup(0, frameGroupB);  // rebinding a group between draws of one pass
        p->setIndexBuffer(xbuf, IndexType::Uint16);
        p->drawIndexed(6, 1, 0, 3, 1);    // draw 1: the quad by indices, baseVertex 3, firstInstance 1
        p->end();
    }
    {
        ColorAttachment ca[1];
        ca[0].texture = resolved;
        ca[0].load = LoadOp::DontCare;
        BindGroup* groups[] = {frameGroup, resolveGroup};
        RenderPassDesc rp;
        rp.color = ca;
        rp.bindGroups = groups;
        rp.label = "resolve";
        RenderPass* p = enc->beginRenderPass(rp);
        p->setPipeline(resolvePipe);
        p->setBindGroup(0, frameGroup);
        p->setBindGroup(1, resolveGroup);
        p->draw(3);
        p->end();
    }
    {
        BindGroup* groups[] = {frameGroup, resolveGroup};
        ComputePass* c = enc->beginComputePass({groups, "count"});
        c->setPipeline(countPipe);
        c->setBindGroup(0, frameGroup);
        c->setBindGroup(1, resolveGroup);
        c->dispatch(W / 8, H / 8, 1);
        c->end();
    }
    enc->copyTextureToBuffer(resolved, pixRead, 0, rowBytes);
    enc->copyBufferToBuffer(hist, 0, histRead, 0, 32 * 4);
    submitTimed(enc, "smoke", t0);

    const auto* px = read<uint16_t>(pixRead);
    auto at = [&](int x, int y, int c) { return halfToFloat(px[(size_t(y) * rowBytes / 2) + size_t(x) * 4 + c]); };
    struct Probe {
        int x, y;
        float e[4];
        const char* what;
    };
    const Probe probes[] = {
        {8, 56, {1.0f, 0.0f, 0.0f, 0.5f}, "front triangle only"},
        {40, 20, {0.0f, 0.5f, 0.0f, 0.25f}, "back-facing quad only, drawn with the second frame group"},
        {24, 40, {1.0f, 0.0f, 0.0f, 0.5f}, "overlap: reversed-Z Greater keeps the triangle"},
        {61, 2, {0.1f, 0.2f, 0.3f, 0.0f}, "clear colour"},
    };
    for (const Probe& p : probes) {
        float e[4] = {p.e[0], p.e[1], p.e[2], p.e[3]};
        // Plus the bilinearly filtered 2x2 LUT (clamp to edge), scaled by 0.125 as the shader does.
        const float u = (p.x + 0.5f) / W, v = (p.y + 0.5f) / H;
        const float fx = std::clamp(u * 2 - 0.5f, 0.0f, 1.0f), fy = std::clamp(v * 2 - 0.5f, 0.0f, 1.0f);
        const float w00 = (1 - fx) * (1 - fy), w10 = fx * (1 - fy), w01 = (1 - fx) * fy, w11 = fx * fy;
        e[0] += 0.125f * (w00 + w11);
        e[1] += 0.125f * (w10 + w11);
        e[2] += 0.125f * (w01 + w11);
        for (int c = 0; c < 4; ++c)
            EXPECT_NEAR(at(p.x, p.y, c), e[c], 2e-3f) << p.what << " at (" << p.x << "," << p.y << ") channel " << c;
    }
    std::vector<uint8_t> rgba(size_t(W) * H * 4);
    for (uint32_t y = 0; y < H; ++y)
        for (uint32_t x = 0; x < W; ++x)
            for (int c = 0; c < 4; ++c)
                rgba[(y * W + x) * 4 + c] = uint8_t(std::lround(std::clamp(at(x, y, c), 0.0f, 1.0f) * 255.0f));
    recordFrame("smoke", W, H, rgba.data(), W * 4);

    // The histogram, bin by bin, from the standard 4x sample pattern: per sample, the triangle (id 1, front, bin 5)
    // where it covers, else the quad (id 2, back, bin 10), else the clear (bin 0); the compute pass adds sample 0's
    // id into bin 16 + id. A wrong facing, or a raw instance index that differs from the attribute (flag 8), lands
    // in another bin.
    const float pos4[4][2] = {{0.375f, 0.125f}, {0.875f, 0.375f}, {0.125f, 0.625f}, {0.625f, 0.875f}};
    auto inside = [&](const V& a, const V& b, const V& c, float x, float y) {
        const V* v[3] = {&a, &b, &c};
        bool pos = false, neg = false;
        for (int i = 0; i < 3; ++i) {
            const V& p0 = *v[i];
            const V& p1 = *v[(i + 1) % 3];
            const float x0 = (p0.pos[0] * 0.5f + 0.5f) * W, y0 = (0.5f - p0.pos[1] * 0.5f) * H;
            const float x1 = (p1.pos[0] * 0.5f + 0.5f) * W, y1 = (0.5f - p1.pos[1] * 0.5f) * H;
            const float e = (x1 - x0) * (y - y0) - (y1 - y0) * (x - x0);
            (e > 0 ? pos : neg) = true;
        }
        return !(pos && neg);
    };
    uint32_t want[32] = {};
    for (uint32_t y = 0; y < H; ++y)
        for (uint32_t x = 0; x < W; ++x)
            for (int s = 0; s < 4; ++s) {
                const float sx = x + pos4[s][0], sy = y + pos4[s][1];
                const uint32_t id = inside(verts[0], verts[1], verts[2], sx, sy)                  ? 1
                                    : inside(verts[3], verts[4], verts[5], sx, sy) ||
                                              inside(verts[6], verts[7], verts[8], sx, sy) ? 2
                                                                                           : 0;
                ++want[id * 5];
                if (s == 0) ++want[16 + id];
            }
    const auto* h = read<uint32_t>(histRead);
    std::string counts;
    for (int i = 0; i < 32; ++i) {
        if (h[i]) counts += "[" + std::to_string(i) + "]=" + std::to_string(h[i]) + " ";
        EXPECT_EQ(h[i], want[i]) << "histogram bin " << i;
    }
    recordObservation("smoke.histogram", counts);
}

}  // namespace
}  // namespace battery
