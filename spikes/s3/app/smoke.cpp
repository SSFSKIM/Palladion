// RHI smoke test: one small frame that touches every interface feature the Tier-1 prototype uses,
// checked against closed-form probes. Every backend and every shader-compilation path must print PASS,
// and the histogram line (exact per-sample counts) must be identical across backends.
//   s3_smoke --backend metal|vulkan|webgpu --shader-dir <out> [--shaders <variant>] [--no-validation]
#include "common.h"

using namespace rhi;

int main(int argc, char** argv) {
    std::string backend = app::argValue(argc, argv, "--backend", "vulkan");
    std::string shaderDir = app::argValue(argc, argv, "--shader-dir", "out");
    std::string variant = app::argValue(argc, argv, "--shaders", app::defaultVariant(backend).c_str());
    DeviceOptions opt;
    opt.validation = !app::argFlag(argc, argv, "--no-validation");
    auto dev = app::createDevice(backend, opt);
    printf("backend=%s adapter=%s shaders=%s\n", dev->caps().backend.c_str(), dev->caps().adapter.c_str(), variant.c_str());
    app::ShaderLib lib(dev.get(), shaderDir, variant);

    const uint32_t W = 64, H = 64;
    Texture* color = dev->createTexture({Format::RGBA16Float, W, H, 4, kTexRenderAttachment | kTexSampled, "color"});
    Texture* ids = dev->createTexture({Format::RG16Uint, W, H, 4, kTexRenderAttachment | kTexSampled, "ids"});
    Texture* depth = dev->createTexture({Format::Depth32Float, W, H, 4, kTexRenderAttachment | kTexSampled, "depth"});
    Texture* resolved = dev->createTexture({Format::RGBA16Float, W, H, 1, kTexRenderAttachment | kTexCopySrc, "resolved"});
    Texture* lut = dev->createTexture({Format::RGBA8Unorm, 2, 2, 1, kTexSampled | kTexCopyDst, "lut"});
    std::vector<uint8_t> lutPx(256 * 2, 0);
    const uint8_t texels[4][4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 255, 255}};
    memcpy(&lutPx[0], texels[0], 4); memcpy(&lutPx[4], texels[1], 4);
    memcpy(&lutPx[256], texels[2], 4); memcpy(&lutPx[260], texels[3], 4);
    dev->writeTexture(lut, lutPx.data(), 256);
    Sampler* samp = dev->createSampler({});

    struct FrameUniforms { float viewProj[16]; float tint[4]; uint32_t size[4]; } fu = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, {1, 1, 0.5f, 1}, {W, H, 0, 0}};
    struct DrawRec { float model[16]; float color[4]; uint32_t id, pad[3]; };
    DrawRec draws[2] = {{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0.5f, 1}, {1, 0, 0, 1}, 1, {}},      // translate z = 0.5
                        {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0.25f, 1}, {0, 1, 0, 1}, 2, {}}};    // translate z = 0.25
    Buffer* ubo = dev->createBuffer({sizeof fu, kBufUniform | kBufCopyDst, "frame"});
    Buffer* drawBuf = dev->createBuffer({sizeof draws, kBufStorage | kBufCopyDst, "draws"});
    dev->writeBuffer(ubo, 0, &fu, sizeof fu);
    FrameUniforms fuB = fu;
    fuB.tint[1] = 0.5f; fuB.tint[2] = 1.0f;
    Buffer* uboB = dev->createBuffer({sizeof fu, kBufUniform | kBufCopyDst, "frameB"});
    dev->writeBuffer(uboB, 0, &fuB, sizeof fuB);
    dev->writeBuffer(drawBuf, 0, draws, sizeof draws);

    struct V { float pos[3]; float uv[2]; };
    const V verts[] = {
        {{-0.9f, -0.9f, 0}, {0, 0}}, {{0.9f, -0.9f, 0}, {1, 0}}, {{-0.9f, 0.9f, 0}, {0, 1}},                                             // CCW: front
        {{-0.5f, -0.5f, 0}, {0, 0}}, {{-0.5f, 0.7f, 0}, {0, 1}}, {{0.7f, 0.7f, 0}, {1, 1}},                                              // CW: back
        {{-0.5f, -0.5f, 0}, {0, 0}}, {{0.7f, 0.7f, 0}, {1, 1}}, {{0.7f, -0.5f, 0}, {1, 0}},
    };
    const uint32_t instanceIdx[] = {0, 1, 2, 3};
    const uint16_t quadIdx[] = {0, 1, 2, 3, 4, 5};
    Buffer* vbuf = dev->createBuffer({sizeof verts, kBufVertex | kBufCopyDst, "verts"});
    Buffer* ibuf = dev->createBuffer({sizeof instanceIdx, kBufVertex | kBufCopyDst, "instances"});
    Buffer* xbuf = dev->createBuffer({16, kBufIndex | kBufCopyDst, "indices"});
    dev->writeBuffer(vbuf, 0, verts, sizeof verts);
    dev->writeBuffer(ibuf, 0, instanceIdx, sizeof instanceIdx);
    dev->writeBuffer(xbuf, 0, quadIdx, sizeof quadIdx);

    Buffer* hist = dev->createBuffer({32 * 4, kBufStorage | kBufCopySrc | kBufCopyDst, "histogram"});
    Buffer* histRead = dev->createBuffer({32 * 4, kBufReadback | kBufCopyDst, "histogram-read"});
    const uint32_t rowBytes = 512;   // 64 * 8
    Buffer* pixRead = dev->createBuffer({uint64_t(rowBytes) * H, kBufReadback | kBufCopyDst, "pixels-read"});

    const BindGroupLayoutEntry frameEntries[] = {
        {0, kStageVertex | kStageFragment | kStageCompute, BindingType::UniformBuffer},
        {1, kStageVertex | kStageFragment, BindingType::StorageBufferReadOnly},
    };
    const BindGroupLayoutEntry resolveEntries[] = {
        {0, kStageFragment | kStageCompute, BindingType::Texture, TextureSampleType::UnfilterableFloat, true},
        {1, kStageFragment | kStageCompute, BindingType::Texture, TextureSampleType::Uint, true},
        // A depth texture read through Texture2DMS<float> is a float binding, which core WebGPU accepts as unfilterable-float.
        {2, kStageFragment | kStageCompute, BindingType::Texture, TextureSampleType::UnfilterableFloat, true},
        {3, kStageFragment | kStageCompute, BindingType::Texture, TextureSampleType::Float, false},
        {4, kStageFragment | kStageCompute, BindingType::Sampler},
        {5, kStageFragment | kStageCompute, BindingType::StorageBuffer},
    };
    BindGroupLayout* frameLayout = dev->createBindGroupLayout({frameEntries, "frame"});
    BindGroupLayout* resolveLayout = dev->createBindGroupLayout({resolveEntries, "resolve"});
    const BindGroupEntry frameBind[] = {{0, ubo}, {1, drawBuf}};
    BindGroupEntry resolveBind[6];
    resolveBind[0].binding = 0; resolveBind[0].texture = color;
    resolveBind[1].binding = 1; resolveBind[1].texture = ids;
    resolveBind[2].binding = 2; resolveBind[2].texture = depth;
    resolveBind[3].binding = 3; resolveBind[3].texture = lut;
    resolveBind[4].binding = 4; resolveBind[4].sampler = samp;
    resolveBind[5].binding = 5; resolveBind[5].buffer = hist;
    BindGroup* frameGroup = dev->createBindGroup({frameLayout, frameBind, "frame"});
    const BindGroupEntry frameBindB[] = {{0, uboB}, {1, drawBuf}};
    BindGroup* frameGroupB = dev->createBindGroup({frameLayout, frameBindB, "frameB"});
    BindGroup* resolveGroup = dev->createBindGroup({resolveLayout, resolveBind, "resolve"});

    const VertexAttribute vattrs[] = {{0, VertexFormat::Float3, 0}, {1, VertexFormat::Float2, 12}};
    const VertexAttribute iattrs[] = {{2, VertexFormat::Uint, 0}};
    const VertexBufferLayout vlayouts[] = {{sizeof(V), StepMode::Vertex, vattrs}, {4, StepMode::Instance, iattrs}};
    const ColorTargetState sceneTargets[] = {{Format::RGBA16Float}, {Format::RG16Uint}};
    BindGroupLayout* sceneLayouts[] = {frameLayout};
    RenderPipelineDesc sp;
    sp.vertex = lib.get("vsScene", kStageVertex);
    sp.fragment = lib.get("fsScene", kStageFragment);
    sp.bindGroupLayouts = sceneLayouts;
    sp.vertexBuffers = vlayouts;
    sp.colorTargets = sceneTargets;
    sp.depth = {Format::Depth32Float, CompareOp::Greater, true};
    sp.sampleCount = 4;
    sp.label = "scene";

    const ColorTargetState resolveTargets[] = {{Format::RGBA16Float}};
    BindGroupLayout* resolveLayouts[] = {frameLayout, resolveLayout};
    RenderPipelineDesc rpd;
    rpd.vertex = lib.get("vsFullscreen", kStageVertex);
    rpd.fragment = lib.get("fsResolve", kStageFragment);
    rpd.bindGroupLayouts = resolveLayouts;
    rpd.colorTargets = resolveTargets;
    rpd.label = "resolve";

    ComputePipelineDesc cpd;
    cpd.compute = lib.get("csCount", kStageCompute);
    cpd.bindGroupLayouts = resolveLayouts;
    cpd.threadsPerGroup[0] = 8; cpd.threadsPerGroup[1] = 8;
    cpd.label = "count";
    if (lib.missing()) { printf("FAIL: %d shader(s) unavailable for variant %s\n", lib.missing(), variant.c_str()); return 1; }

    RenderPipeline* scenePipe = dev->createRenderPipeline(sp);
    RenderPipeline* resolvePipe = dev->createRenderPipeline(rpd);
    ComputePipeline* countPipe = dev->createComputePipeline(cpd);
    if (!scenePipe || !resolvePipe || !countPipe) { printf("FAIL: pipeline creation\n"); return 1; }

    CommandEncoder* enc = dev->beginCommands();
    enc->writeTimestamp(0);
    enc->clearBuffer(hist, 0, 32 * 4);
    {
        ColorAttachment ca[2];
        ca[0].texture = color; ca[0].clear[0] = 0.1; ca[0].clear[1] = 0.2; ca[0].clear[2] = 0.3; ca[0].clear[3] = 1.0;
        ca[1].texture = ids;
        RenderPassDesc rp;
        rp.color = ca;
        rp.depth.texture = depth;
        rp.depth.clear = 0.0f;
        rp.label = "scene";
        RenderPass* p = enc->beginRenderPass(rp);
        p->setPipeline(scenePipe);
        p->setBindGroup(0, frameGroup);
        p->setVertexBuffer(0, vbuf);
        p->setVertexBuffer(1, ibuf);
        p->draw(3, 1, 0, 0);                         // draw 0: the triangle, drawIdx attribute = instances[0]
        p->setBindGroup(0, frameGroupB);             // rebinding a group between draws of one pass
        p->setIndexBuffer(xbuf, IndexType::Uint16);
        p->drawIndexed(6, 1, 0, 3, 1);               // draw 1: the quad via indices, baseVertex 3, firstInstance 1
        p->end();
    }
    enc->writeTimestamp(1);
    {
        ColorAttachment ca[1];
        ca[0].texture = resolved;
        ca[0].load = LoadOp::DontCare;
        RenderPassDesc rp;
        rp.color = ca;
        rp.label = "resolve";
        RenderPass* p = enc->beginRenderPass(rp);
        p->setPipeline(resolvePipe);
        p->setBindGroup(0, frameGroup);
        p->setBindGroup(1, resolveGroup);
        p->draw(3);
        p->end();
    }
    {
        ComputePass* c = enc->beginComputePass("count");
        c->setPipeline(countPipe);
        c->setBindGroup(0, frameGroup);
        c->setBindGroup(1, resolveGroup);
        c->dispatch(W / 8, H / 8, 1);
        c->end();
    }
    enc->writeTimestamp(2);
    enc->copyTextureToBuffer(resolved, pixRead, 0, rowBytes);
    enc->copyBufferToBuffer(hist, 0, histRead, 0, 32 * 4);
    SubmitSerial serial = dev->submit(enc);
    dev->wait(serial);

    const uint16_t* px = static_cast<const uint16_t*>(dev->mapRead(pixRead));
    auto at = [&](int x, int y, int c) { return app::halfToFloat(px[(size_t(y) * rowBytes / 2) + size_t(x) * 4 + c]); };
    struct Probe { int x, y; float e[4]; const char* what; };
    const Probe probes[] = {
        {8, 56, {1.0f, 0.0f, 0.0f, 0.5f}, "front triangle only (LUT: bottom-left texel, blue)"},
        {40, 20, {0.0f, 0.5f, 0.0f, 0.25f}, "back-facing quad only, drawn with the second frame group"},
        {24, 40, {1.0f, 0.0f, 0.0f, 0.5f}, "overlap: reversed-Z Greater keeps the triangle"},
        {61, 2, {0.1f, 0.2f, 0.3f, 0.0f}, "clear colour (LUT: top-right texel, green)"},
    };
    int fails = 0;
    for (const Probe& p : probes) {
        float got[4] = {at(p.x, p.y, 0), at(p.x, p.y, 1), at(p.x, p.y, 2), at(p.x, p.y, 3)};
        float e[4] = {p.e[0], p.e[1], p.e[2], p.e[3]};
        {   // add the bilinearly filtered 2x2 LUT (clamp-to-edge), scaled by 0.125 as the shader does
            float u = (p.x + 0.5f) / W, v = (p.y + 0.5f) / H;
            float fx = std::min(std::max(u * 2 - 0.5f, 0.0f), 1.0f), fy = std::min(std::max(v * 2 - 0.5f, 0.0f), 1.0f);
            float w00 = (1 - fx) * (1 - fy), w10 = fx * (1 - fy), w01 = (1 - fx) * fy, w11 = fx * fy;
            e[0] += 0.125f * (w00 + w11); e[1] += 0.125f * (w10 + w11); e[2] += 0.125f * (w01 + w11);
        }
        bool ok = true;
        for (int c = 0; c < 4; ++c) ok &= std::fabs(got[c] - e[c]) < 2e-3f;
        printf("%s probe (%2d,%2d) got (%.4f %.4f %.4f %.4f) expect (%.4f %.4f %.4f %.4f)  %s\n", ok ? "ok  " : "FAIL", p.x, p.y, got[0], got[1], got[2], got[3], e[0], e[1], e[2], e[3], p.what);
        fails += !ok;
    }
    // FNV-1a over the resolved image: equal across backends only if rasterisation and sample positions agree.
    uint64_t hash = 1469598103934665603ull;
    for (uint32_t y = 0; y < H; ++y)
        for (uint32_t x = 0; x < W * 4; ++x) { hash ^= px[size_t(y) * rowBytes / 2 + x]; hash *= 1099511628211ull; }
    dev->unmap(pixRead);

    const uint32_t* h = static_cast<const uint32_t*>(dev->mapRead(histRead));
    uint32_t fragTotal = 0, compTotal = 0;
    printf("histogram frag[id*4+face]:");
    for (int i = 0; i < 16; ++i) { if (h[i]) printf(" [%d]=%u", i, h[i]); fragTotal += h[i]; }
    printf(" | compute[16+id]:");
    for (int i = 16; i < 32; ++i) { if (h[i]) printf(" [%d]=%u", i, h[i]); compTotal += h[i]; }
    printf("\n");
    bool histOk = fragTotal == W * H * 4 && compTotal == W * H && h[1 * 4 + 1] > 0 && h[2 * 4 + 2] > 0 && h[0] > 0 && h[1 * 4 + 2] == 0 && h[2 * 4 + 1] == 0;
    printf("%s histogram totals frag=%u (expect %u) compute=%u (expect %u); triangle is front (face 1), quad is back (face 2)\n", histOk ? "ok  " : "FAIL", fragTotal, W * H * 4, compTotal, W * H);
    fails += !histOk;
    dev->unmap(histRead);
    printf("image-hash %016llx\n", (unsigned long long)hash);

    uint64_t ts[3] = {};
    if (dev->caps().timestamps && dev->readTimestamps(ts)) printf("gpu-time scene %.3f ms, resolve+compute %.3f ms\n", (ts[1] - ts[0]) * 1e-6, (ts[2] - ts[1]) * 1e-6);
    MemoryStats ms = dev->memoryStats();
    printf("memory textures %llu B buffers %llu B driver %llu B\n", (unsigned long long)ms.textureBytes, (unsigned long long)ms.bufferBytes, (unsigned long long)ms.driverBytes);
    uint32_t errs = dev->errorCount();
    printf("backend errors: %u\n", errs);
    fails += errs != 0;
    printf("%s\n", fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
