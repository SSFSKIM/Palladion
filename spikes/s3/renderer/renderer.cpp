#include "renderer.h"

#include "app/common.h"
#include "s1_overlay.h"
#include "tile_step.h"

#include <algorithm>
#include <chrono>
#include <cstring>

using namespace rhi;

namespace s3 {

const char* techniqueName(Technique t) {
    switch (t) {
        case Technique::Peel: return "peel";
        case Technique::PeelKey: return "peelkey";
        case Technique::Dual: return "dual";
        case Technique::ABufSample: return "abuf";
        case Technique::Tile: return "tile";
        case Technique::TileResolve: return "tiler";
        case Technique::TileComposite: return "tilec";
        default: return "abufpix";
    }
}
bool parseTechnique(const std::string& s, Technique& out) {
    for (Technique t : {Technique::Peel, Technique::PeelKey, Technique::Dual, Technique::ABufSample, Technique::ABufPixel, Technique::Tile, Technique::TileResolve,
                        Technique::TileComposite})
        if (s == techniqueName(t)) { out = t; return true; }
    return false;
}

namespace {

struct StepUniforms {
    float viewProj[16];
    float cameraPos[4];
    float lightDir[4];     // w = exposure
    float background[4];
    uint32_t size[4];      // width, height, 0, steps
    uint32_t limits[4];    // A-buffer node capacity, unresolved-sample store capacity (pixels)
    float misc[4];         // 1/steps, overlay pixel scale
};
static_assert(sizeof(StepUniforms) == 160);

struct DrawRec {
    float model[16];
    float baseColor[4];
    float emissiveRough[4];
    uint32_t meta[4];
    float pad[4];
};
static_assert(sizeof(DrawRec) == 128);

uint32_t alignUp(uint32_t v, uint32_t a) { return (v + a - 1) / a * a; }

constexpr uint32_t kSmallReadWords = 64;   // [0] max layer count, [2] edge pixels, [4..] A-buffer nodes per band
constexpr uint32_t kMaxBands = 60;

BlendComponent under() { return {BlendOp::Add, BlendFactor::OneMinusDstAlpha, BlendFactor::One}; }
BlendComponent over() { return {BlendOp::Add, BlendFactor::One, BlendFactor::OneMinusSrcAlpha}; }
BlendComponent add() { return {BlendOp::Add, BlendFactor::One, BlendFactor::One}; }
BlendComponent maxb() { return {BlendOp::Max, BlendFactor::One, BlendFactor::One}; }
ColorTargetState blended(Format f, BlendComponent c) { return {f, true, c, c, 0xF}; }

} // namespace

Renderer::Renderer(Device* dev, app::ShaderLib* shaders, const w3d::DisplayList* list, const RenderOptions& opt) : dev_(dev), lib_(shaders), list_(list), opt_(opt) {
    opt_.steps = std::max(1u, std::min(opt_.steps, list->header.stepsPerFrame));
    // S3_FORCE_DUAL=1 skips the capability check so the device's own rejection can be recorded.
    if (opt_.technique == Technique::Dual && !(dev->caps().float32Blend && dev->caps().rg32FloatMsaa) && !getenv("S3_FORCE_DUAL")) {
        fprintf(stderr, "[renderer] dual depth peeling needs RG32Float MAX blending at 4x, which this device does not offer\n");
        ok_ = false;
        return;
    }
    tileOnePass_ = opt_.technique == Technique::TileResolve || opt_.technique == Technique::TileComposite;
    // The stored representation of a step (resolved targets and the unresolved-sample store) is what a separate
    // composite pass, the float readback and root I4's static-view reuse consume; a composite done in the tile needs none.
    storedRep_ = opt_.technique != Technique::TileComposite || opt_.tileStored || opt_.keepFloat;
    if (isTileTechnique(opt_.technique)) {
        uint32_t b = 1;
        while (b < std::max(1u, opt_.abufBands)) b *= 2;   // the tile pass takes band counts that are powers of two
        opt_.abufBands = b;
    }
    if (opt_.technique == Technique::TileComposite && opt_.s1Overlay) {
        fprintf(stderr, "[renderer] tilec composites the stand-in overlay only; use tiler with --s1-overlay\n");
        ok_ = false;
        return;
    }
    // 8x: needs the device's 8x for every forward-target format, and is implemented for the exact techniques and the
    // list's own overlay (S1's Tier-0 output carries the overlay alpha at the four 4x positions only).
    if (opt_.samples != 4 && (opt_.samples != 8 || !(dev->caps().sampleCounts & opt_.samples) || opt_.technique == Technique::Dual || opt_.s1Overlay)) {
        fprintf(stderr, "[renderer] %ux multisampling is not available here (device sampleCounts=0x%x; 8x excludes dual and --s1-overlay)\n", opt_.samples, dev->caps().sampleCounts);
        ok_ = false;
        return;
    }
    createStatic();
    createTargets();
    createPipelines();
}

Renderer::~Renderer() {
    delete s1_;
    for (rhi::BindGroup* g : ownedGroups_) dev_->destroy(g);
    for (rhi::Texture* t : ownedTextures_) dev_->destroy(t);
    for (rhi::Buffer* b : ownedBuffers_) dev_->destroy(b);
}
rhi::Texture* Renderer::newTexture(const rhi::TextureDesc& d) { ownedTextures_.push_back(dev_->createTexture(d)); return ownedTextures_.back(); }
rhi::Buffer* Renderer::newBuffer(const rhi::BufferDesc& d) { ownedBuffers_.push_back(dev_->createBuffer(d)); return ownedBuffers_.back(); }
rhi::BindGroup* Renderer::newBindGroup(const rhi::BindGroupDesc& d) { ownedGroups_.push_back(dev_->createBindGroup(d)); return ownedGroups_.back(); }

void Renderer::createStatic() {
    const auto& L = *list_;
    vbuf_ = newBuffer({L.vertices.size() * sizeof(w3d::Vertex), kBufVertex | kBufCopyDst, "vertices"});
    ibuf_ = newBuffer({L.indices.size() * 4, kBufIndex | kBufCopyDst, "indices"});
    dev_->writeBuffer(vbuf_, 0, L.vertices.data(), L.vertices.size() * sizeof(w3d::Vertex));
    dev_->writeBuffer(ibuf_, 0, L.indices.data(), L.indices.size() * 4);

    // Slug data. An empty list still needs valid bindings.
    std::vector<w3d::Glyph> glyphs = L.glyphs;
    if (glyphs.empty()) glyphs.push_back({});
    glyphs_ = newBuffer({glyphs.size() * sizeof(w3d::Glyph), kBufStorage | kBufCopyDst, "glyphs"});
    dev_->writeBuffer(glyphs_, 0, glyphs.data(), glyphs.size() * sizeof(w3d::Glyph));
    uint32_t ch = std::max(1u, L.curveInfo.height), bh = std::max(1u, L.bandInfo.height);
    std::vector<uint16_t> curve(size_t(4096) * ch * 4, 0), band(size_t(4096) * bh * 2, 0);
    if (!L.curveTexels.empty()) memcpy(curve.data(), L.curveTexels.data(), std::min(curve.size(), L.curveTexels.size()) * 2);
    if (!L.bandTexels.empty()) memcpy(band.data(), L.bandTexels.data(), std::min(band.size(), L.bandTexels.size()) * 2);
    slugCurves_ = newTexture({Format::RGBA16Float, 4096, ch, 1, kTexSampled | kTexCopyDst, "slug curves"});
    slugBands_ = newTexture({Format::RG16Uint, 4096, bh, 1, kTexSampled | kTexCopyDst, "slug bands"});
    dev_->writeTexture(slugCurves_, curve.data(), 4096 * 8);
    dev_->writeTexture(slugBands_, band.data(), 4096 * 4);

    const BindGroupLayoutEntry sceneEntries[] = {
        {0, kStageVertex | kStageFragment | kStageCompute, BindingType::UniformBuffer},
        {1, kStageVertex | kStageFragment | kStageCompute, BindingType::StorageBufferReadOnly},
        {2, kStageFragment, BindingType::StorageBufferReadOnly},
        {3, kStageFragment, BindingType::Texture, TextureSampleType::Float, false},
        {4, kStageFragment, BindingType::Texture, TextureSampleType::Uint, false},
    };
    lScene_ = dev_->createBindGroupLayout({sceneEntries, "scene"});
    const BindGroupLayoutEntry ovEntries[] = {{0, kStageVertex | kStageFragment, BindingType::StorageBufferReadOnly}};
    lOverlay_ = dev_->createBindGroupLayout({ovEntries, "overlay"});

    slots_.resize(opt_.steps * std::max(1u, opt_.framesInFlight));   // frame slot k uses slots_[k*steps, (k+1)*steps)
    uint32_t nOv = std::max(1u, L.header.overlayCount);
    for (auto& s : slots_) {
        s.ubo = newBuffer({sizeof(StepUniforms), kBufUniform | kBufCopyDst, "step"});
        s.draws = newBuffer({std::max<uint64_t>(1, L.draws.size()) * sizeof(DrawRec), kBufStorage | kBufCopyDst, "draws"});
        s.overlayItems = newBuffer({uint64_t(nOv) * sizeof(w3d::Overlay), kBufStorage | kBufCopyDst, "overlay items"});
        BindGroupEntry e[5];
        e[0].binding = 0; e[0].buffer = s.ubo;
        e[1].binding = 1; e[1].buffer = s.draws;
        e[2].binding = 2; e[2].buffer = glyphs_;
        e[3].binding = 3; e[3].texture = slugCurves_;
        e[4].binding = 4; e[4].texture = slugBands_;
        s.scene = newBindGroup({lScene_, e, "scene"});
        BindGroupEntry o[1];
        o[0].binding = 0; o[0].buffer = s.overlayItems;
        s.overlay = newBindGroup({lOverlay_, o, "overlay"});
    }
}

void Renderer::createTargets() {
    const uint32_t W = opt_.width, H = opt_.height;
    auto ms = [&](Format f, const char* label) { return newTexture({f, W, H, opt_.samples, kTexRenderAttachment | kTexSampled, label}); };
    auto ss = [&](Format f, const char* label, uint32_t extra = 0) { return newTexture({f, W, H, 1, kTexRenderAttachment | kTexSampled | extra, label}); };
    Technique t = opt_.technique;
    if (!tileOnePass_) {   // a one-pass tile step keeps all of these in tile memory
        opL_ = ms(Format::RGBA16Float, "opaque radiance");
        opEntity_ = ms(Format::RG16Uint, "opaque entity");
        opDepth_ = ms(Format::Depth32Float, "opaque depth");
        accL_ = ms(Format::RGBA16Float, "acc scene");
        accD_ = ms(Format::RGBA16Float, "acc display");
        count_ = ms(Format::R8Unorm, "layer count");
        key_[0] = ms(Format::RG16Uint, "key 0");
    }
    ovSamples_ = ms(Format::R8Unorm, "overlay sample alpha");
    if (t == Technique::Peel || t == Technique::PeelKey) {
        layerL_ = ms(Format::RGBA16Float, "layer scene");
        layerD_ = ms(Format::RGBA16Float, "layer display");
        peelDepth_[0] = ms(Format::Depth32Float, "peel depth 0");
        peelDepth_[1] = ms(Format::Depth32Float, "peel depth 1");
        key_[1] = ms(Format::RG16Uint, "key 1");
        key_[2] = ms(Format::RG16Uint, "key 2");
    } else if (t == Technique::Dual) {
        dualDepth_[0] = ms(Format::RG32Float, "dual depth 0");
        dualDepth_[1] = ms(Format::RG32Float, "dual depth 1");
        backL_ = ms(Format::RGBA16Float, "back scene");
        backD_ = ms(Format::RGBA16Float, "back display");
    }
    // The compute resolve (+cs) and the one-pass tile kernels write the per-step 3D resolve's targets as storage
    // textures; only then do they get the storage usage (on Vulkan it puts them in the GENERAL layout between passes).
    const uint32_t st = (opt_.variant.compute || tileOnePass_) ? uint32_t(kTexStorage) : 0u;
    if (storedRep_) {
        resOW_ = ss(Format::RGBA16Float, "resolved O,W", kTexCopySrc | st);
        resS_ = ss(Format::RGBA16Float, "resolved S", kTexCopySrc | st);
        resEdge_ = ss(Format::R32Uint, "edge index", kTexCopySrc | st);
    }
    resEntity_ = ss(Format::R32Uint, "entity", kTexCopySrc | st);
    if (!tileOnePass_) resDepth_ = ss(Format::R32Float, "depth", st);
    ovColor_ = ss(Format::RGBA16Float, "overlay colour");
    final_ = newTexture({Format::RGBA8Unorm, W, H, 1, kTexRenderAttachment | kTexCopySrc | (opt_.encodeHook ? kTexSampled : 0u), "final"});

    const uint64_t maxBind = dev_->caps().maxStorageBufferBindingSize;
    const uint64_t pixels = uint64_t(W) * H;
    const uint64_t edgeRecord = 16ull * opt_.samples;   // per stored pixel: samples x (o.rg, o.b|a, L.rg, L.b) halves
    edgeCapacity_ = uint32_t(std::min<uint64_t>(uint64_t(double(pixels) * opt_.edgeFraction), maxBind / edgeRecord));
    edgeCounter_ = newBuffer({16, kBufStorage | kBufCopySrc | kBufCopyDst, "edge counter"});
    if (!storedRep_) edgeCapacity_ = 0;
    edgeSamples_ = newBuffer({std::max<uint64_t>(64, uint64_t(edgeCapacity_) * edgeRecord), kBufStorage | kBufCopySrc, "unresolved samples"});
    accumOW_ = newBuffer({pixels * 16, kBufStorage | kBufCopyDst, "accum O,W"});
    accumS_ = newBuffer({pixels * 16, kBufStorage | kBufCopyDst, "accum S"});
    countResult_ = newBuffer({16, kBufStorage | kBufCopySrc | kBufCopyDst, "max count"});
    smallRead_ = newBuffer({kSmallReadWords * 4, kBufReadback | kBufCopyDst, "small readback"});
    finalRowBytes_ = alignUp(W * 4, 256);
    entityRowBytes_ = alignUp(W * 4, 256);
    floatRowBytes_ = alignUp(W * 8, 256);
    finalRead_ = newBuffer({uint64_t(finalRowBytes_) * H, kBufReadback | kBufCopyDst, "final readback"});
    entityRead_ = newBuffer({uint64_t(entityRowBytes_) * H, kBufReadback | kBufCopyDst, "entity readback"});
    if (opt_.keepFloat) {
        floatRead_[0] = newBuffer({uint64_t(floatRowBytes_) * H, kBufReadback | kBufCopyDst, "O,W readback"});
        floatRead_[1] = newBuffer({uint64_t(floatRowBytes_) * H, kBufReadback | kBufCopyDst, "S readback"});
        edgeRead_ = newBuffer({uint64_t(entityRowBytes_) * H, kBufReadback | kBufCopyDst, "edge readback"});
        edgeStoreRead_ = newBuffer({uint64_t(std::min(edgeCapacity_, 400000u)) * 64, kBufReadback | kBufCopyDst, "edge store readback"});
    }
    if (t == Technique::ABufSample || t == Technique::ABufPixel) {
        const uint32_t nodeBytes = t == Technique::ABufSample ? 20 : 32;
        uint64_t budget = opt_.abufNodeBytes ? opt_.abufNodeBytes : std::min<uint64_t>(maxBind, 2ull << 30);
        budget = std::min(budget, maxBind) / nodeBytes * nodeBytes;
        abufCapacity_ = uint32_t(budget / nodeBytes);
        // Per-pixel slots (+psK): two words per pixel (fragment count, overflow list), and the slot nodes at the front of the pool.
        const uint64_t cells = pixels * (t == Technique::ABufSample ? opt_.samples : 1) * (opt_.variant.slots ? 2 : 1);
        abufHeads_ = newBuffer({cells * 4, kBufStorage | kBufCopyDst, "abuf heads"});
        abufSlotNodes_ = pixels * opt_.variant.slots;
        if (abufSlotNodes_ + 1 >= abufCapacity_) {
            fprintf(stderr, "[renderer] %u slots per pixel need %.0f MiB of nodes; the budget is %.0f MiB\n", opt_.variant.slots, double(abufSlotNodes_) * nodeBytes / 1048576.0, double(budget) / 1048576.0);
            ok_ = false;
        }
        abufCounter_ = newBuffer({16, kBufStorage | kBufCopySrc | kBufCopyDst, "abuf counter"});
        abufNodes_ = newBuffer({budget, kBufStorage, "abuf nodes"});
    }
    if (isTileTechnique(t)) {
        // The overflow lists of the tile techniques: blocks of tileBlock fragments (renderer/tile_step.h). The head
        // of a sample's list lives in the tile, so there is no head buffer to clear.
        // The pool is cut into tileStripes equal stripes, each with its own allocation counter on its own cache
        // line, so the GPU's cores do not all meet at one word.
        opt_.tileBlock = std::max(1u, std::min(opt_.tileBlock, 8u));
        opt_.tileStripes = std::max(1u, std::min(opt_.tileStripes, 256u));
        const uint64_t blockBytes = 4 + 16ull * opt_.tileBlock;
        uint64_t budget = opt_.abufNodeBytes ? opt_.abufNodeBytes : std::max<uint64_t>(256ull << 20, pixels * 128);
        budget = std::min({budget, maxBind, ((uint64_t(1) << 26) - 1) * blockBytes}) / blockBytes * blockBytes;   // a head is 26 bits in store mode
        abufCapacity_ = uint32_t(budget / blockBytes);
        abufCounter_ = newBuffer({64ull * opt_.tileStripes, kBufStorage | kBufCopySrc | kBufCopyDst, "tile overflow counters"});
        tileCountRead_ = newBuffer({64ull * 64 * opt_.tileStripes, kBufReadback | kBufCopyDst, "tile overflow counts readback"});   // per band
        abufNodes_ = newBuffer({budget, kBufStorage, "tile overflow nodes"});
        tileStats_ = newBuffer({16, kBufStorage | kBufCopySrc | kBufCopyDst, "tile stats"});
    }
}

void Renderer::createPipelines() {
    const Technique t = opt_.technique;
    auto tex = [](uint32_t b, uint32_t vis, TextureSampleType st, bool msaa) { return BindGroupLayoutEntry{b, vis, BindingType::Texture, st, msaa}; };
    auto buf = [](uint32_t b, uint32_t vis, BindingType bt) { return BindGroupLayoutEntry{b, vis, bt}; };
    const TextureSampleType UF = TextureSampleType::UnfilterableFloat, UI = TextureSampleType::Uint;
    const uint32_t F = kStageFragment, C = kStageCompute;
    auto group = [&](BindGroupLayout* l, std::initializer_list<BindGroupEntry> entries, const char* label) {
        std::vector<BindGroupEntry> v(entries);
        return newBindGroup({l, v, label});
    };
    auto T = [](uint32_t b, Texture* x) { BindGroupEntry e; e.binding = b; e.texture = x; return e; };
    auto B = [](uint32_t b, Buffer* x) { BindGroupEntry e; e.binding = b; e.buffer = x; return e; };

    // ---- layouts and bind groups
    if (!tileOnePass_) {
        const BindGroupLayoutEntry e[] = {tex(0, C, UF, true), buf(1, C, BindingType::StorageBuffer)};
        lCount_ = dev_->createBindGroupLayout({e, "count"});
        gCount_ = group(lCount_, {T(0, count_), B(1, countResult_)}, "count");
        const BindGroupLayoutEntry d[] = {tex(0, F, UF, true)};
        lCountPass_ = dev_->createBindGroupLayout({d, "count pass"});
        gCountPass_ = group(lCountPass_, {T(0, opDepth_)}, "count pass");
    }
    if (!tileOnePass_) {
        const BindGroupLayoutEntry e[] = {tex(0, F, UF, true), tex(1, F, UF, true), tex(2, F, UF, true), tex(3, F, UI, true), tex(4, F, UI, true), tex(5, F, UF, true),
                                          buf(6, F, BindingType::StorageBuffer), buf(7, F, BindingType::StorageBuffer)};
        lRes_ = dev_->createBindGroupLayout({e, "resolve3d"});
        gRes_ = group(lRes_, {T(0, opL_), T(1, accL_), T(2, accD_), T(3, opEntity_), T(4, key_[0]), T(5, opDepth_), B(6, edgeCounter_), B(7, edgeSamples_)}, "resolve3d");
    }
    if (t != Technique::TileComposite) {
        const BindGroupLayoutEntry e[] = {tex(0, C, TextureSampleType::Float, false), tex(1, C, TextureSampleType::Float, false), tex(2, C, UI, false),
                                          buf(3, C, BindingType::StorageBufferReadOnly), tex(4, C, TextureSampleType::Float, false), tex(5, C, UF, true),
                                          buf(6, C, BindingType::StorageBuffer), buf(7, C, BindingType::StorageBuffer)};
        lScreen_ = dev_->createBindGroupLayout({e, "screen"});
        gScreen_ = group(lScreen_, {T(0, resOW_), T(1, resS_), T(2, resEdge_), B(3, edgeSamples_), T(4, ovColor_), T(5, ovSamples_), B(6, accumOW_), B(7, accumS_)}, "screen");
    }
    {
        const BindGroupLayoutEntry e[] = {buf(0, F, BindingType::StorageBufferReadOnly), buf(1, F, BindingType::StorageBufferReadOnly)};
        lFinal_ = dev_->createBindGroupLayout({e, "final"});
        gFinal_ = group(lFinal_, {B(0, accumOW_), B(1, accumS_)}, "final");
    }
    if (t == Technique::Peel || t == Technique::PeelKey) {
        const BindGroupLayoutEntry e[] = {tex(0, F, UF, true), tex(1, F, UF, true), tex(2, F, UI, true)};
        lPeel_ = dev_->createBindGroupLayout({e, "peel"});
        // previous-layer inputs: layer 0 and even layers >= 2 | layer 1 | odd layers >= 3
        gPeelPrev_[0] = group(lPeel_, {T(0, opDepth_), T(1, peelDepth_[1]), T(2, key_[1])}, "peel prev A");
        gPeelPrev_[1] = group(lPeel_, {T(0, opDepth_), T(1, peelDepth_[0]), T(2, key_[0])}, "peel prev B");
        gPeelPrev_[2] = group(lPeel_, {T(0, opDepth_), T(1, peelDepth_[0]), T(2, key_[2])}, "peel prev C");
        // the shading pass reads the layer the key pass just wrote: its depth and its key
        gPeelCur_[0] = group(lPeel_, {T(0, opDepth_), T(1, peelDepth_[0]), T(2, key_[0])}, "peel cur 0");
        gPeelCur_[1] = group(lPeel_, {T(0, opDepth_), T(1, peelDepth_[1]), T(2, key_[1])}, "peel cur odd");
        gPeelCur_[2] = group(lPeel_, {T(0, opDepth_), T(1, peelDepth_[0]), T(2, key_[2])}, "peel cur even");
    }
    if (t == Technique::Peel || t == Technique::PeelKey || t == Technique::Dual) {
        const BindGroupLayoutEntry e[] = {tex(0, F, UF, true), tex(1, F, UF, true)};
        lLayer_ = dev_->createBindGroupLayout({e, "layer"});
        if (t == Technique::Dual) gDualBack_ = group(lLayer_, {T(0, backL_), T(1, backD_)}, "dual back");
        else gLayer_ = group(lLayer_, {T(0, layerL_), T(1, layerD_)}, "layer");
    }
    if (t == Technique::Dual) {
        const BindGroupLayoutEntry e[] = {tex(0, F, UF, true), tex(1, F, UF, true)};
        lDual_ = dev_->createBindGroupLayout({e, "dual"});
        gDual_[0] = group(lDual_, {T(0, opDepth_), T(1, dualDepth_[0])}, "dual 0");
        gDual_[1] = group(lDual_, {T(0, opDepth_), T(1, dualDepth_[1])}, "dual 1");
    }
    if (t == Technique::ABufSample || t == Technique::ABufPixel) {
        const BindGroupLayoutEntry e[] = {tex(0, F, UF, true), buf(1, F, BindingType::StorageBuffer), buf(2, F, BindingType::StorageBuffer), buf(3, F, BindingType::StorageBuffer)};
        lABuf_ = dev_->createBindGroupLayout({e, "abuf build"});
        gABuf_ = group(lABuf_, {T(0, opDepth_), B(1, abufHeads_), B(2, abufCounter_), B(3, abufNodes_)}, "abuf build");
        const BindGroupLayoutEntry r[] = {buf(0, F, BindingType::StorageBufferReadOnly), buf(1, F, BindingType::StorageBufferReadOnly)};
        lARes_ = dev_->createBindGroupLayout({r, "abuf resolve"});
        gARes_ = group(lARes_, {B(0, abufHeads_), B(1, abufNodes_)}, "abuf resolve");
    }

    // ---- pipelines
    const VertexAttribute meshAttrs[] = {{0, VertexFormat::Float3, 0}, {1, VertexFormat::Float3, 12}, {2, VertexFormat::Float2, 24}, {3, VertexFormat::Uint, 32}};
    const VertexBufferLayout meshLayout[] = {{sizeof(w3d::Vertex), StepMode::Vertex, meshAttrs}};
    ShaderModule* vsMesh = lib_->get("vsMesh", kStageVertex);
    ShaderModule* vsFsq = lib_->get("vsFsq", kStageVertex);
    auto mesh = [&](const char* fs, std::initializer_list<BindGroupLayout*> layouts, std::initializer_list<ColorTargetState> targets, DepthState depth) -> RenderPipeline* {
        std::vector<BindGroupLayout*> l(layouts);
        std::vector<ColorTargetState> c(targets);
        RenderPipelineDesc d;
        d.vertex = vsMesh;
        d.fragment = lib_->get(fs, kStageFragment);
        if (!d.vertex || !d.fragment) { ok_ = false; return nullptr; }
        d.bindGroupLayouts = l;
        d.vertexBuffers = meshLayout;
        d.colorTargets = c;
        d.depth = depth;
        d.sampleCount = opt_.samples;
        d.label = fs;
        RenderPipeline* p = dev_->createRenderPipeline(d);
        if (!p) ok_ = false;
        return p;
    };
    auto fsq = [&](const char* vs, const char* fs, std::initializer_list<BindGroupLayout*> layouts, std::initializer_list<ColorTargetState> targets, uint32_t samples) -> RenderPipeline* {
        std::vector<BindGroupLayout*> l(layouts);
        std::vector<ColorTargetState> c(targets);
        RenderPipelineDesc d;
        d.vertex = vs ? lib_->get(vs, kStageVertex) : vsFsq;
        d.fragment = lib_->get(fs, kStageFragment);
        if (!d.vertex || !d.fragment) { ok_ = false; return nullptr; }
        d.bindGroupLayouts = l;
        d.colorTargets = c;
        d.sampleCount = samples;
        d.label = fs;
        RenderPipeline* p = dev_->createRenderPipeline(d);
        if (!p) ok_ = false;
        return p;
    };
    auto compute = [&](const char* cs, std::initializer_list<BindGroupLayout*> layouts) -> ComputePipeline* {
        std::vector<BindGroupLayout*> l(layouts);
        ComputePipelineDesc d;
        d.compute = lib_->get(cs, kStageCompute);
        if (!d.compute) { ok_ = false; return nullptr; }
        d.bindGroupLayouts = l;
        d.threadsPerGroup[0] = 8;
        d.threadsPerGroup[1] = 8;
        d.label = cs;
        ComputePipeline* p = dev_->createComputePipeline(d);
        if (!p) ok_ = false;
        return p;
    };
    const Format HDR = Format::RGBA16Float, KEY = Format::RG16Uint, D32 = Format::Depth32Float;
    if (!tileOnePass_) {
        pOpaque_ = mesh("fsOpaque", {lScene_}, {{HDR}, {KEY}}, {D32, CompareOp::Greater, true});
        pCount_ = mesh("fsCount", {lScene_, lCountPass_}, {blended(Format::R8Unorm, add())}, {});
        pMaxCount_ = compute("csMaxCount", {lScene_, lCount_});
    }
    if (t == Technique::Peel) pPeelFull_ = mesh("fsPeelFull", {lScene_, lPeel_}, {{HDR}, {HDR}, {KEY}}, {D32, CompareOp::GreaterEqual, true});
    if (t == Technique::PeelKey) {
        pPeelKey_ = mesh("fsPeelKey", {lScene_, lPeel_}, {{KEY}}, {D32, CompareOp::GreaterEqual, true});
        pPeelShade_ = mesh("fsPeelShade", {lScene_, lPeel_}, {{HDR}, {HDR}}, {});
    }
    if (lLayer_) pUnder_ = fsq(nullptr, "fsCompositeUnder", {lScene_, lLayer_}, {blended(HDR, under()), blended(HDR, under())}, opt_.samples);
    if (t == Technique::Dual) {
        pDualInit_ = mesh("fsDualInit", {lScene_, lDual_}, {blended(Format::RG32Float, maxb())}, {});
        pDualPeel_ = mesh("fsDualPeel", {lScene_, lDual_},
                          {blended(Format::RG32Float, maxb()), blended(HDR, under()), blended(HDR, under()), blended(HDR, over()), blended(HDR, over())}, {});
    }
    if (t == Technique::ABufSample || t == Technique::ABufPixel) {
        // S3_EXP_ABUF_COLOR=1 (experiment): give the build pass a colour attachment it never writes, to see whether
        // the absence of one is what makes Apple GPUs run the pixel-rate build shader once per sample.
        const char* build = t == Technique::ABufSample ? (opt_.halfShading ? "fsABuildSampleHalf" : "fsABuildSample") : (opt_.halfShading ? "fsABuildPixelHalf" : "fsABuildPixel");
        if (getenv("S3_EXP_ABUF_COLOR")) {
            ColorTargetState dummy{Format::R8Unorm};
            dummy.writeMask = 0;
            pABuild_ = mesh(build, {lScene_, lABuf_}, {dummy}, {});
        } else
        pABuild_ = mesh(t == Technique::ABufPixel && getenv("S3_EXP_ABUF_ONCE") ? "fsABuildPixelOnce" : build, {lScene_, lABuf_}, {}, {D32, CompareOp::Always, false});
        pAResolve_ = fsq(nullptr, t == Technique::ABufSample ? "fsAResolveSample" : "fsAResolvePixel", {lScene_, lARes_}, {{HDR}, {HDR}, {KEY}}, opt_.samples);
    }
    if (!tileOnePass_) pResolve_ = fsq(nullptr, "fsResolve3D", {lScene_, lRes_}, {{HDR}, {HDR}, {Format::R32Uint}, {Format::R32Uint}, {Format::R32Float}}, 1);
    pOvColor_ = fsq("vsOverlayColor", "fsOverlayColor", {lScene_, lOverlay_}, {blended(HDR, over())}, 1);
    pOvSample_ = fsq("vsOverlaySample", "fsOverlaySample", {lScene_, lOverlay_}, {blended(Format::R8Unorm, over())}, opt_.samples);
    if (t != Technique::TileComposite) pScreen_ = compute("csScreenComposite", {lScene_, lScreen_});
    if (isTileTechnique(t)) {
        TileStepDesc td;
        td.mode = t == Technique::Tile ? TileMode::Store : t == Technique::TileResolve ? TileMode::Resolve : TileMode::Composite;
        td.width = opt_.width; td.height = opt_.height;
        td.k = opt_.tileK;
        td.blockFragments = opt_.tileBlock;
        td.stripes = opt_.tileStripes;
        td.nearestInTile = opt_.tileNearest;
        td.writeResolved = storedRep_;
        memcpy(td.background, opt_.background, sizeof td.background);
        td.list = list_;
        td.shaders = lib_;
        td.sharedMslPath = lib_->dir() + "/metal/fsTileShared.metal";
        td.vertices = vbuf_; td.indices = ibuf_;
        td.nodes = abufNodes_; td.nodeCounter = abufCounter_; td.nodeCapacity = abufCapacity_;
        td.opaqueDepth = opDepth_; td.accScene = accL_; td.accDisplay = accD_; td.frontKey = key_[0];
        td.resolvedOW = resOW_; td.resolvedS = resS_; td.edgeIndex = resEdge_; td.entity = resEntity_;
        td.edgeCounter = edgeCounter_; td.edgeSamples = edgeSamples_; td.edgeCapacity = edgeCapacity_;
        td.stats = tileStats_;
        td.overlayColor = ovColor_; td.overlaySamples = ovSamples_;
        td.accumOW = accumOW_; td.accumS = accumS_;
        tile_ = createTileStep(dev_, td);
        if (!tile_) { ok_ = false; return; }
        printf("TILE mode=%s k=%u policy=%s bytesPerSample=%u tile=%ux%u block=%u stripes=%u storedRepresentation=%d overflowPoolMiB=%.0f\n", techniqueName(t), tile_->k(), opt_.tileNearest ? "nearest" : "first",
               tile_->bytesPerSample(), tile_->tileWidth(), tile_->tileHeight(), opt_.tileBlock, opt_.tileStripes, int(storedRep_), double(abufCapacity_) * double(4 + 16 * opt_.tileBlock) / 1048576.0);
    }
    pFinal_ = fsq(nullptr, "fsFinal", {lScene_, lFinal_}, {{Format::RGBA8Unorm}}, 1);
    if (opt_.s1Overlay) {
        if (opt_.s1Overlay->width != opt_.width || opt_.s1Overlay->height != opt_.height) {
            fprintf(stderr, "[renderer] the S1 capture is %ux%u, the frame %ux%u\n", opt_.s1Overlay->width, opt_.s1Overlay->height, opt_.width, opt_.height);
            ok_ = false;
            return;
        }
        s1_ = new S1Resolve(dev_, lib_, opt_.s1Overlay, 1);
        if (!s1_->ok()) ok_ = false;
        const BindGroupLayoutEntry e[] = {tex(0, C, TextureSampleType::Float, false), tex(1, C, TextureSampleType::Float, false), tex(2, C, UI, false),
                                          buf(3, C, BindingType::StorageBufferReadOnly), buf(4, C, BindingType::StorageBufferReadOnly),
                                          buf(5, C, BindingType::StorageBuffer), buf(6, C, BindingType::StorageBuffer)};
        lScreenS1_ = dev_->createBindGroupLayout({e, "screen s1"});
        gScreenS1_ = group(lScreenS1_, {T(0, resOW_), T(1, resS_), T(2, resEdge_), B(3, edgeSamples_), B(4, s1_->output()), B(5, accumOW_), B(6, accumS_)}, "screen s1");
        pScreenS1_ = compute("csScreenCompositeS1", {lScene_, lScreenS1_});
        if (opt_.keepFloat) s1Read_ = newBuffer({s1_->output()->desc.size, kBufReadback | kBufCopyDst, "s1 output readback"});
    }
    createNativePipelines();
    if (lib_->missing()) ok_ = false;
}

void Renderer::writeStep(uint32_t frame, uint32_t slot, uint32_t listStep) {
    const auto& L = *list_;
    const w3d::StepHeader& sh = L.step(frame, listStep);
    StepUniforms u{};
    memcpy(u.viewProj, sh.viewProj, 64);
    memcpy(u.cameraPos, sh.cameraPos, 12);
    memcpy(u.lightDir, sh.lightDir, 12);
    u.lightDir[3] = sh.exposure;
    memcpy(u.background, opt_.background, 12);
    u.size[0] = opt_.width; u.size[1] = opt_.height; u.size[3] = opt_.steps;
    u.limits[0] = abufCapacity_; u.limits[1] = edgeCapacity_; u.limits[2] = opt_.variant.slots;
    u.misc[0] = 1.0f / float(opt_.steps);
    u.misc[1] = float(opt_.height) / 1080.0f;
    dev_->writeBuffer(slots_[slot].ubo, 0, &u, sizeof u);

    std::vector<DrawRec> recs(std::max<size_t>(1, L.draws.size()));
    const float* models = L.models(frame, listStep);
    for (size_t i = 0; i < L.draws.size(); ++i) {
        const w3d::Draw& d = L.draws[i];
        DrawRec& r = recs[i];
        memcpy(r.model, models + i * 16, 64);
        memcpy(r.baseColor, d.baseColor, 16);
        memcpy(r.emissiveRough, d.emissive, 12);
        r.emissiveRough[3] = d.roughness;
        r.meta[0] = d.kind; r.meta[1] = d.flags; r.meta[2] = d.entityId; r.meta[3] = 0;
    }
    dev_->writeBuffer(slots_[slot].draws, 0, recs.data(), recs.size() * sizeof(DrawRec));
    if (L.header.overlayCount) dev_->writeBuffer(slots_[slot].overlayItems, 0, L.overlays(frame, listStep), uint64_t(L.header.overlayCount) * sizeof(w3d::Overlay));
}

void Renderer::drawList(RenderPass* p, bool translucent) {
    const auto& L = *list_;
    p->setVertexBuffer(0, vbuf_);
    p->setIndexBuffer(ibuf_, IndexType::Uint32);
    for (uint32_t i = 0; i < L.draws.size(); ++i) {
        const w3d::Draw& d = L.draws[i];
        if (((d.flags & w3d::kTranslucent) != 0) != translucent) continue;
        const w3d::Mesh& m = L.meshes[d.mesh];
        p->drawIndexed(m.indexCount, 1, m.firstIndex, m.baseVertex, i);   // firstInstance = draw index = draw id
    }
}

void Renderer::mark(CommandEncoder* e, const char* phase) {
    if (!dev_->caps().timestamps || !opt_.gpuTiming) return;
    if (opt_.coarseTiming) {   // one phase per submission: from its first mark to its closing mark
        if (phase && !openPhase_.empty()) return;
        if (phase) phase = "frame";
    }
    e->writeTimestamp(tsBase_ + tsNext_);
    if (!openPhase_.empty()) phases_.push_back({openPhase_, openIndex_, tsNext_});
    openPhase_ = phase ? phase : "";
    openIndex_ = tsNext_;
    tsNext_++;
}

void Renderer::subMark(CommandEncoder* e, const char* name) {
    if (!dev_->caps().timestamps) return;
    e->writeTimestamp(tsNext_);
    if (!openSub_.empty()) subPhases_.push_back({openPhase_ + "." + openSub_, openSubIndex_, tsNext_});
    openSub_ = name ? name : "";
    openSubIndex_ = tsNext_;
    tsNext_++;
}

void Renderer::collectTimes(FrameStats& stats) {
    if (dev_->caps().timestamps && tsNext_ > 0) {
        std::vector<uint64_t> ts(tsNext_);
        if (dev_->readTimestamps(tsBase_, ts)) {
            for (const Phase& ph : phases_) {
                if (!ts[ph.begin] || !ts[ph.end] || ts[ph.end] < ts[ph.begin]) continue;
                double ms = double(ts[ph.end] - ts[ph.begin]) * 1e-6;
                stats.gpuMs[ph.name] += ms;
                stats.gpuMsTotal += ms;
            }
            for (const Phase& ph : subPhases_)
                if (ts[ph.begin] && ts[ph.end] && ts[ph.end] >= ts[ph.begin]) stats.gpuMs[ph.name] += double(ts[ph.end] - ts[ph.begin]) * 1e-6;
        }
    }
    phases_.clear();
    subPhases_.clear();
    openSub_.clear();
    tsNext_ = 0;
    openPhase_.clear();
}

uint32_t Renderer::readU32(Buffer* readback, uint32_t index) {
    const uint32_t* p = static_cast<const uint32_t*>(dev_->mapRead(readback));
    uint32_t v = p[index];
    dev_->unmap(readback);
    return v;
}

void Renderer::encodeOpaqueAndCount(CommandEncoder* e, StepSlot& s) {
    mark(e, "opaque");
    {
        ColorAttachment ca[2];
        ca[0].texture = opL_;
        ca[0].clear[0] = opt_.background[0]; ca[0].clear[1] = opt_.background[1]; ca[0].clear[2] = opt_.background[2]; ca[0].clear[3] = 1.0;
        ca[1].texture = opEntity_;
        RenderPassDesc rp;
        rp.color = ca;
        rp.depth.texture = opDepth_;
        rp.depth.clear = 0.0f;       // reversed Z: 0 is the far plane
        rp.label = "opaque";
        BindGroup* used[] = {s.scene};
        rp.bindGroups = used;
        RenderPass* p = e->beginRenderPass(rp);
        p->setPipeline(pOpaque_);
        p->setBindGroup(0, s.scene);
        drawList(p, false);
        p->end();
    }
    if (opt_.variant.noCount) return;   // the fused A-buffer resolve reports the depth complexity
    mark(e, "count");
    {
        ColorAttachment ca[1];
        ca[0].texture = count_;
        RenderPassDesc rp;
        rp.color = ca;
        if (opt_.variant.early == TranspVariant::Early::Raster) {   // the occlusion test is the rasteriser's
            rp.depth.texture = opDepth_;
            rp.depth.readOnly = true;
        }
        rp.label = "count";
        BindGroup* used[] = {s.scene, gCountPass_};
        rp.bindGroups = used;
        RenderPass* p = e->beginRenderPass(rp);
        p->setPipeline(pCount_);
        p->setBindGroup(0, s.scene);
        p->setBindGroup(1, gCountPass_);
        drawList(p, true);
        p->end();
    }
    e->clearBuffer(countResult_, 0, 16);
    {
        BindGroup* used[] = {s.scene, gCount_};
        ComputePass* c = e->beginComputePass(ComputePassDesc{"max count", used});
        c->setPipeline(pMaxCount_);
        c->setBindGroup(0, s.scene);
        c->setBindGroup(1, gCount_);
        c->dispatch((opt_.width + 7) / 8, (opt_.height + 7) / 8, 1);
        c->end();
    }
    e->copyBufferToBuffer(countResult_, 0, smallRead_, 0, 4);
}

void Renderer::encodePeel(CommandEncoder* e, StepSlot& s, uint32_t layers, bool keyPrepass) {
    mark(e, "peel");
    {   // accumulation starts empty; the frontmost-key target reads "none" if no layer is peeled
        ColorAttachment ca[3];
        ca[0].texture = accL_;
        ca[1].texture = accD_;
        ca[2].texture = key_[0];
        ca[2].clear[0] = 65535.0;
        RenderPassDesc rp;
        rp.color = ca;
        rp.label = "peel clear";
        e->beginRenderPass(rp)->end();
    }
    {   // "previous layer" of layer 0: nearer than everything
        ColorAttachment ca[1];
        ca[0].texture = key_[1];
        ca[0].clear[0] = ca[0].clear[1] = 65535.0;
        RenderPassDesc rp;
        rp.color = ca;
        rp.depth.texture = peelDepth_[1];
        rp.depth.clear = 1.0f;
        rp.label = "peel prev clear";
        e->beginRenderPass(rp)->end();
    }
    for (uint32_t i = 0; i < layers; ++i) {
        Texture* outKey = i == 0 ? key_[0] : key_[1 + ((i + 1) & 1)];          // odd layers -> key 1, even layers >= 2 -> key 2
        Texture* outDepth = peelDepth_[i & 1];
        BindGroup* prev = i == 1 ? gPeelPrev_[1] : (i & 1) ? gPeelPrev_[2] : gPeelPrev_[0];
        if (!keyPrepass) {
            ColorAttachment ca[3];
            ca[0].texture = layerL_;
            ca[1].texture = layerD_;
            ca[2].texture = outKey;
            ca[2].clear[0] = 65535.0;
            RenderPassDesc rp;
            rp.color = ca;
            rp.depth.texture = outDepth;
            rp.depth.clear = 0.0f;
            rp.label = "peel layer";
            BindGroup* used[] = {s.scene, prev};
            rp.bindGroups = used;
            RenderPass* p = e->beginRenderPass(rp);
            p->setPipeline(pPeelFull_);
            p->setBindGroup(0, s.scene);
            p->setBindGroup(1, prev);
            drawList(p, true);
            p->end();
        } else {
            {
                ColorAttachment ca[1];
                ca[0].texture = outKey;
                ca[0].clear[0] = 65535.0;
                RenderPassDesc rp;
                rp.color = ca;
                rp.depth.texture = outDepth;
                rp.depth.clear = 0.0f;
                rp.label = "peel key";
                BindGroup* used[] = {s.scene, prev};
                rp.bindGroups = used;
                RenderPass* p = e->beginRenderPass(rp);
                p->setPipeline(pPeelKey_);
                p->setBindGroup(0, s.scene);
                p->setBindGroup(1, prev);
                drawList(p, true);
                p->end();
            }
            {
                ColorAttachment ca[2];
                ca[0].texture = layerL_;
                ca[1].texture = layerD_;
                RenderPassDesc rp;
                rp.color = ca;
                rp.label = "peel shade";
                BindGroup* cur = i == 0 ? gPeelCur_[0] : (i & 1) ? gPeelCur_[1] : gPeelCur_[2];
                BindGroup* used[] = {s.scene, cur};
                rp.bindGroups = used;
                RenderPass* p = e->beginRenderPass(rp);
                p->setPipeline(pPeelShade_);
                p->setBindGroup(0, s.scene);
                p->setBindGroup(1, cur);
                drawList(p, true);
                p->end();
            }
        }
        {
            ColorAttachment ca[2];
            ca[0].texture = accL_; ca[0].load = LoadOp::Load;
            ca[1].texture = accD_; ca[1].load = LoadOp::Load;
            RenderPassDesc rp;
            rp.color = ca;
            rp.label = "peel under";
            BindGroup* used[] = {s.scene, gLayer_};
            rp.bindGroups = used;
            RenderPass* p = e->beginRenderPass(rp);
            p->setPipeline(pUnder_);
            p->setBindGroup(0, s.scene);
            p->setBindGroup(1, gLayer_);
            p->draw(3);
            p->end();
        }
    }
}

void Renderer::encodeDual(CommandEncoder* e, StepSlot& s, uint32_t passes) {
    mark(e, "peel");
    const double none = -1.0e30;
    {
        ColorAttachment ca[5];
        ca[0].texture = accL_;
        ca[1].texture = accD_;
        ca[2].texture = backL_;
        ca[3].texture = backD_;
        ca[4].texture = key_[0];
        ca[4].clear[0] = 65535.0;
        RenderPassDesc rp;
        rp.color = ca;
        rp.label = "dual clear";
        e->beginRenderPass(rp)->end();
    }
    {
        ColorAttachment ca[1];
        ca[0].texture = dualDepth_[1];
        ca[0].clear[0] = none; ca[0].clear[1] = none;
        RenderPassDesc rp;
        rp.color = ca;
        rp.label = "dual clear depth";
        e->beginRenderPass(rp)->end();
    }
    {
        ColorAttachment ca[1];
        ca[0].texture = dualDepth_[0];
        ca[0].clear[0] = none; ca[0].clear[1] = none;
        RenderPassDesc rp;
        rp.color = ca;
        rp.label = "dual init";
        BindGroup* used[] = {s.scene, gDual_[1]};
        rp.bindGroups = used;
        RenderPass* p = e->beginRenderPass(rp);
        p->setPipeline(pDualInit_);
        p->setBindGroup(0, s.scene);
        p->setBindGroup(1, gDual_[1]);
        drawList(p, true);
        p->end();
    }
    for (uint32_t i = 0; i < passes; ++i) {
        ColorAttachment ca[5];
        ca[0].texture = dualDepth_[(i + 1) & 1];
        ca[0].clear[0] = none; ca[0].clear[1] = none;
        ca[1].texture = accL_; ca[1].load = LoadOp::Load;
        ca[2].texture = accD_; ca[2].load = LoadOp::Load;
        ca[3].texture = backL_; ca[3].load = LoadOp::Load;
        ca[4].texture = backD_; ca[4].load = LoadOp::Load;
        RenderPassDesc rp;
        rp.color = ca;
        rp.label = "dual peel";
        BindGroup* used[] = {s.scene, gDual_[i & 1]};
        rp.bindGroups = used;
        RenderPass* p = e->beginRenderPass(rp);
        p->setPipeline(pDualPeel_);
        p->setBindGroup(0, s.scene);
        p->setBindGroup(1, gDual_[i & 1]);
        drawList(p, true);
        p->end();
    }
    {   // back layers go under the front layers
        ColorAttachment ca[2];
        ca[0].texture = accL_; ca[0].load = LoadOp::Load;
        ca[1].texture = accD_; ca[1].load = LoadOp::Load;
        RenderPassDesc rp;
        rp.color = ca;
        rp.label = "dual back under front";
        BindGroup* used[] = {s.scene, gDualBack_};
        rp.bindGroups = used;
        RenderPass* p = e->beginRenderPass(rp);
        p->setPipeline(pUnder_);
        p->setBindGroup(0, s.scene);
        p->setBindGroup(1, gDualBack_);
        p->draw(3);
        p->end();
    }
}

void Renderer::encodeABuffer(CommandEncoder* e, StepSlot& s, uint32_t bands, bool perPixel) {
    mark(e, "peel");
    const uint64_t cells = uint64_t(opt_.width) * opt_.height * (perPixel ? 1 : opt_.samples) * (opt_.variant.slots ? 2 : 1);
    e->clearBuffer(abufHeads_, 0, cells * 4);
    const bool fused = opt_.variant.fused;
    if (fused) e->clearBuffer(edgeCounter_, 0, 16);   // [0] unresolved pixels, [1] max layers (nc)
    for (uint32_t b = 0; b < bands; ++b) {
        const uint32_t y0 = uint32_t(uint64_t(opt_.height) * b / bands), y1 = uint32_t(uint64_t(opt_.height) * (b + 1) / bands);
        e->clearBuffer(abufCounter_, 0, 16);
        subMark(e, "build");
        {
            ColorAttachment dummy[1];
            dummy[0].texture = count_;
            dummy[0].load = LoadOp::Load;
            RenderPassDesc rp;
            if (getenv("S3_EXP_ABUF_COLOR")) rp.color = dummy;
            else {
                rp.depth.texture = opDepth_;
                rp.depth.readOnly = true;
            }
            rp.label = "abuf build";
            BindGroup* used[] = {s.scene, gABuf_};
            rp.bindGroups = used;
            RenderPass* p = e->beginRenderPass(rp);
            p->setPipeline(pABuild_);
            p->setBindGroup(0, s.scene);
            p->setBindGroup(1, gABuf_);
            p->setScissor(0, y0, opt_.width, y1 - y0);
            drawList(p, true);
            p->end();
        }
        e->copyBufferToBuffer(abufCounter_, 0, smallRead_, uint64_t(4 + b) * 4, 4);
        subMark(e, "resolve");
        if (opt_.variant.compute) {   // compute: 8 pixels x 4 samples per 32-lane group, rows y0..y1
            BindGroup* band = csBandGroup(b, y0);
            BindGroup* used[] = {s.scene, gAResC_, gCs_, band};
            ComputePass* c = e->beginComputePass(ComputePassDesc{"abuf cs resolve", used});
            c->setPipeline(pACs_);
            c->setBindGroup(0, s.scene);
            c->setBindGroup(1, gAResC_);
            c->setBindGroup(2, gCs_);
            c->setBindGroup(3, band);
            c->dispatch((opt_.width + 7) / 8, y1 - y0, 1);
            c->end();
        } else if (fused) {   // the lists straight into the per-step 3D resolve's targets
            ColorAttachment ca[5];
            ca[0].texture = resOW_;
            ca[1].texture = resS_;
            ca[2].texture = resEdge_;
            ca[3].texture = resEntity_;
            ca[4].texture = resDepth_;
            for (auto& a : ca) a.load = b == 0 ? LoadOp::DontCare : LoadOp::Load;
            RenderPassDesc rp;
            rp.color = ca;
            rp.label = "abuf fused resolve";
            BindGroup* used[] = {s.scene, gARes_, gRes_};
            rp.bindGroups = used;
            RenderPass* p = e->beginRenderPass(rp);
            p->setPipeline(pAFused_);
            p->setBindGroup(0, s.scene);
            p->setBindGroup(1, gARes_);
            p->setBindGroup(2, gRes_);
            p->setScissor(0, y0, opt_.width, y1 - y0);
            p->draw(3);
            p->end();
        } else {
            ColorAttachment ca[3];
            ca[0].texture = accL_;
            ca[1].texture = accD_;
            ca[2].texture = key_[0];
            ca[2].clear[0] = 65535.0;
            for (auto& a : ca) a.load = b == 0 ? LoadOp::Clear : LoadOp::Load;
            RenderPassDesc rp;
            rp.color = ca;
            rp.label = "abuf resolve";
            BindGroup* used[] = {s.scene, gARes_};
            rp.bindGroups = used;
            RenderPass* p = e->beginRenderPass(rp);
            p->setPipeline(pAResolve_);
            p->setBindGroup(0, s.scene);
            p->setBindGroup(1, gARes_);
            p->setScissor(0, y0, opt_.width, y1 - y0);
            for (int k = getenv("S3_PROF_RESOLVE_REPEAT") ? atoi(getenv("S3_PROF_RESOLVE_REPEAT")) : 1; k > 0; --k) p->draw(3);   // profiling aid: N identical resolves
            p->end();
        }
    }
    subMark(e, nullptr);
}

void Renderer::encodeResolveAndComposite(CommandEncoder* e, StepSlot& s) {
    encodeResolve3D(e, s);
    encodeOverlay(e, s);
    encodeScreen(e, s);
}

// The tile pass (renderer/tile_step.h), band by band; each band's overflow-node count is read back like the A-buffer's.
void Renderer::encodeTile(CommandEncoder* e, StepSlot& s, uint32_t bands) {
    const uint64_t counters = 64ull * opt_.tileStripes;
    for (uint32_t b = 0; b < bands; ++b) {
        e->clearBuffer(abufCounter_, 0, counters);
        tile_->encode(e, s.scene, b, bands);
        e->copyBufferToBuffer(abufCounter_, 0, tileCountRead_, b * counters, counters);
    }
}

// The blocks each band asked of each stripe, once the submission that ran encodeTile has completed: their total,
// and whether any stripe ran out (the work is then redone in more bands).
bool Renderer::readTileCounts(uint32_t bands, uint64_t& total) {
    const uint32_t* r = static_cast<const uint32_t*>(dev_->mapRead(tileCountRead_));
    const uint32_t stripeCapacity = abufCapacity_ / opt_.tileStripes;
    bool overflow = false;
    total = 0;
    uint32_t fullest = 0;
    for (uint32_t i = 0; i < bands * opt_.tileStripes; ++i) {
        total += r[i * 16];
        fullest = std::max(fullest, r[i * 16]);
        overflow |= r[i * 16] + 1 >= stripeCapacity;
    }
    dev_->unmap(tileCountRead_);
    if (getenv("S3_TILE_STRIPE_FILL"))   // how unevenly the stripes fill: what the pool must hold beyond the blocks used
        printf("TILE_STRIPES bands=%u stripes=%u blocks=%llu fullest stripe of a band=%u (%.2f x the mean) capacity=%u\n", bands, opt_.tileStripes, (unsigned long long)total, fullest,
               total ? double(fullest) * bands * opt_.tileStripes / double(total) : 0.0, stripeCapacity);
    return overflow;
}

void Renderer::encodeResolve3D(CommandEncoder* e, StepSlot& s) {
    mark(e, "resolve3d");
    if (opt_.variant.fused) {
        if (opt_.variant.noCount) e->copyBufferToBuffer(edgeCounter_, 4, smallRead_, 0, 4);
    } else {
        e->clearBuffer(edgeCounter_, 0, 16);
        ColorAttachment ca[5];
        ca[0].texture = resOW_;
        ca[1].texture = resS_;
        ca[2].texture = resEdge_;
        ca[3].texture = resEntity_;
        ca[4].texture = resDepth_;
        for (auto& a : ca) a.load = LoadOp::DontCare;
        RenderPassDesc rp;
        rp.color = ca;
        rp.label = "resolve3d";
        BindGroup* used[] = {s.scene, gRes_};
        rp.bindGroups = used;
        RenderPass* p = e->beginRenderPass(rp);
        p->setPipeline(pResolve_);
        p->setBindGroup(0, s.scene);
        p->setBindGroup(1, gRes_);
        p->draw(3);
        p->end();
    }
    e->copyBufferToBuffer(edgeCounter_, 0, smallRead_, 8, 4);
}

void Renderer::encodeOverlay(CommandEncoder* e, StepSlot& s) {
    mark(e, "overlay");
    const uint32_t nOv = opt_.overlay ? list_->header.overlayCount : 0;
    if (!s1_) {
        ColorAttachment ca[1];
        ca[0].texture = ovColor_;
        RenderPassDesc rp;
        rp.color = ca;
        rp.label = "overlay colour";
        BindGroup* used[] = {s.scene, s.overlay};
        if (nOv) rp.bindGroups = used;
        RenderPass* p = e->beginRenderPass(rp);
        if (nOv) {
            p->setPipeline(pOvColor_);
            p->setBindGroup(0, s.scene);
            p->setBindGroup(1, s.overlay);
            p->draw(6, nOv);
        }
        p->end();
    }
    if (!s1_) {
        ColorAttachment ca[1];
        ca[0].texture = ovSamples_;
        RenderPassDesc rp;
        rp.color = ca;
        rp.label = "overlay samples";
        BindGroup* used[] = {s.scene, s.overlay};
        if (nOv) rp.bindGroups = used;
        RenderPass* p = e->beginRenderPass(rp);
        if (nOv) {
            p->setPipeline(pOvSample_);
            p->setBindGroup(0, s.scene);
            p->setBindGroup(1, s.overlay);
            p->draw(6, nOv);
        }
        p->end();
    }
}

void Renderer::encodeScreen(CommandEncoder* e, StepSlot& s) {
    if (skipComposite_) return;   // rhi-caps: submitFrame encodes it on the compute queue
    mark(e, "screen");
    {
        BindGroup* used[] = {s.scene, s1_ ? gScreenS1_ : gScreen_};
        ComputePass* c = e->beginComputePass(ComputePassDesc{"screen composite", used});
        c->setPipeline(s1_ ? pScreenS1_ : pScreen_);
        c->setBindGroup(0, s.scene);
        c->setBindGroup(1, s1_ ? gScreenS1_ : gScreen_);
        c->dispatch((opt_.width + 7) / 8, (opt_.height + 7) / 8, 1);
        c->end();
    }
}

// One-pass tile techniques: per step one render pass that holds the opaque pass, the transparency, the 3D resolve
// and, for tilec, the composite. Nothing is read back between steps except the overflow-node counts, and those only
// decide whether the frame has to be redone in more bands (the accumulation happens inside the pass, so a pass that
// ran out of nodes invalidates the frame, not just the step).
bool Renderer::renderTileOnePass(uint32_t, FrameStats& stats, const std::function<SubmitSerial(CommandEncoder*, bool)>& submitAndTime) {
    const uint32_t W = opt_.width, H = opt_.height;
    const bool composite = opt_.technique == Technique::TileComposite;
    for (;;) {
        bool overflow = false;
        uint64_t nodes = 0;
        for (uint32_t j = 0; j < opt_.steps; ++j) {
            StepSlot& s = slots_[j];
            CommandEncoder* e = dev_->beginCommands();
            if (j == 0) {
                e->clearBuffer(accumOW_, 0, uint64_t(W) * H * 16);
                e->clearBuffer(accumS_, 0, uint64_t(W) * H * 16);
                e->clearBuffer(tileStats_, 0, 16);
                if (s1_) {
                    mark(e, "s1resolve");
                    s1_->encode(e);
                }
            }
            e->clearBuffer(edgeCounter_, 0, 16);
            if (composite) encodeOverlay(e, s);   // the composite inside the pass reads the overlay
            mark(e, "tile");
            encodeTile(e, s, stats.abufBands);
            e->copyBufferToBuffer(edgeCounter_, 0, smallRead_, 8, 4);
            e->copyBufferToBuffer(tileStats_, 0, smallRead_, 0, 4);
            if (!composite) {
                encodeOverlay(e, s);
                encodeScreen(e, s);
            }
            submitAndTime(e, true);
            stats.maxDepthComplexity = std::max(stats.maxDepthComplexity, readU32(smallRead_, 0));
            uint64_t total = 0;
            overflow = readTileCounts(stats.abufBands, total);
            nodes = std::max(nodes, total);
            if (overflow) break;
        }
        if (!overflow) {
            stats.abufNodes = nodes;
            return true;
        }
        if (stats.abufBands * 2 > kMaxBands) {
            fprintf(stderr, "[renderer] tile overflow pool exhausted with %u bands; raise --abuf-mib\n", stats.abufBands);
            ok_ = false;
            return false;
        }
        stats.abufBands *= 2;
        stats.abufRetries++;
        stats.gpuMs.clear();   // the timings of an attempt that is redone are not this frame's
        stats.gpuMsTotal = 0;
    }
}

bool Renderer::renderFrame(uint32_t frame, FrameOutput& out, FrameStats& stats) {
    using clock = std::chrono::steady_clock;
    const auto t0 = clock::now();
    const Technique t = opt_.technique;
    const bool peeling = t == Technique::Peel || t == Technique::PeelKey || t == Technique::Dual;
    const bool abuf = t == Technique::ABufSample || t == Technique::ABufPixel;
    const uint32_t W = opt_.width, H = opt_.height;
    const uint32_t N = list_->header.stepsPerFrame;
    stats = FrameStats{};
    stats.abufBands = std::max(1u, opt_.abufBands);

    dev_->wait(0);
    for (uint32_t j = 0; j < opt_.steps; ++j) writeStep(frame, j, std::min(N - 1, (2 * j + 1) * N / (2 * opt_.steps)));

    auto submitAndTime = [&](CommandEncoder* e, bool mustWait) {
        mark(e, nullptr);
        SubmitSerial serial = dev_->submit(e);
        stats.submits++;
        if (mustWait || (dev_->caps().timestamps && opt_.gpuTiming)) {
            dev_->wait(serial);
            collectTimes(stats);
        }
        return serial;
    };

    if (tileOnePass_ && !renderTileOnePass(frame, stats, submitAndTime)) return false;
    for (uint32_t j = 0; j < opt_.steps && !tileOnePass_; ++j) {
        StepSlot& s = slots_[j];
        CommandEncoder* e = dev_->beginCommands();
        if (j == 0) {
            e->clearBuffer(accumOW_, 0, uint64_t(W) * H * 16);
            e->clearBuffer(accumS_, 0, uint64_t(W) * H * 16);
            if (s1_) {   // the captured 2D frame is static: resolved once per frame
                mark(e, "s1resolve");
                s1_->encode(e);
            }
        }
        encodeOpaqueAndCount(e, s);
        uint32_t layers = opt_.layerCap;
        if (peeling) {
            if (opt_.layerCap == 0) {
                // Exact: the layer count must be known before the peel passes are recorded.
                submitAndTime(e, true);
                uint32_t maxCount = readU32(smallRead_, 0);
                stats.maxDepthComplexity = std::max(stats.maxDepthComplexity, maxCount);
                layers = maxCount;
                e = dev_->beginCommands();
            }
            if (t == Technique::Dual) {
                uint32_t passes = (layers + 1) / 2;
                encodeDual(e, s, passes);
                stats.layersRendered += passes;
            } else {
                encodePeel(e, s, layers, t == Technique::PeelKey);
                stats.layersRendered += layers;
            }
            encodeResolveAndComposite(e, s);
            submitAndTime(e, false);
        } else if (abuf || t == Technique::Tile) {
            // The node budget is verified before the step is accumulated; on overflow the build is redone in more bands.
            for (;;) {
                if (t == Technique::Tile) { mark(e, "peel"); encodeTile(e, s, stats.abufBands); }
                else encodeABuffer(e, s, stats.abufBands, t == Technique::ABufPixel);
                submitAndTime(e, true);
                const uint32_t* r = static_cast<const uint32_t*>(dev_->mapRead(smallRead_));
                uint64_t total = 0;
                bool overflow = false;
                for (uint32_t b = 0; b < stats.abufBands && t != Technique::Tile; ++b) {
                    total += r[4 + b];
                    overflow |= abufSlotNodes_ + r[4 + b] + 1 >= abufCapacity_;
                }
                stats.maxDepthComplexity = std::max(stats.maxDepthComplexity, r[0]);
                dev_->unmap(smallRead_);
                if (t == Technique::Tile) overflow = readTileCounts(stats.abufBands, total);
                if (!overflow) {
                    stats.abufNodes = std::max(stats.abufNodes, total);
                    if (getenv("S3_DIAG_LISTS") && stats.abufBands == 1 && !opt_.variant.slots) diagLists();
                    break;
                }
                if (stats.abufBands * 2 > kMaxBands) {
                    fprintf(stderr, "[renderer] A-buffer overflow with %u bands; raise --abuf-mib\n", stats.abufBands);
                    ok_ = false;
                    return false;
                }
                stats.abufBands *= 2;
                stats.abufRetries++;
                e = dev_->beginCommands();
            }
            e = dev_->beginCommands();
            encodeResolveAndComposite(e, s);
            submitAndTime(e, false);
        }
    }

    // Final resolve across the shutter and readback.
    CommandEncoder* e = dev_->beginCommands();
    mark(e, "final");
    {
        ColorAttachment ca[1];
        ca[0].texture = intoTarget_ ? intoTarget_ : final_;
        ca[0].load = LoadOp::DontCare;
        RenderPassDesc rp;
        rp.color = ca;
        rp.label = "final";
        BindGroup* used[] = {slots_[0].scene, gFinal_};
        rp.bindGroups = used;
        RenderPass* p = e->beginRenderPass(rp);
        p->setPipeline(intoTarget_ ? finalPipeline(intoTarget_->desc.format) : pFinal_);
        p->setBindGroup(0, slots_[0].scene);
        p->setBindGroup(1, gFinal_);
        p->draw(3);
        p->end();
    }
    if (intoTarget_) {   // enc-mac: the final pass wrote straight into the caller's target
        if (*intoAfter_) {
            mark(e, "handoff");
            (*intoAfter_)(e);
        }
        intoSerial_ = submitAndTime(e, false);
        opt_.abufBands = stats.abufBands;
        stats.wallMs = std::chrono::duration<double, std::milli>(clock::now() - t0).count();
        return dev_->errorCount() == 0;
    }
    if (opt_.encodeHook) {   // enc-l4: the caller records its conversion pass from final_ and the hand-off
        mark(e, "encode");
        opt_.encodeHook(e, final_);
        stats.finalSerial = submitAndTime(e, true);
        const uint32_t* r = static_cast<const uint32_t*>(dev_->mapRead(smallRead_));
        stats.maxDepthComplexity = std::max(stats.maxDepthComplexity, r[0]);
        stats.edgePixels = r[2];
        dev_->unmap(smallRead_);
        stats.edgeOverflow = stats.edgePixels > edgeCapacity_;
        if (peeling && opt_.layerCap != 0) stats.peelCapExceeded = stats.maxDepthComplexity > opt_.layerCap;
        opt_.abufBands = stats.abufBands;
        stats.wallMs = std::chrono::duration<double, std::milli>(clock::now() - t0).count();
        return dev_->errorCount() == 0;
    }
    mark(e, "readback");
    e->copyTextureToBuffer(final_, finalRead_, 0, finalRowBytes_);
    e->copyTextureToBuffer(resEntity_, entityRead_, 0, entityRowBytes_);
    if (opt_.keepFloat) {
        e->copyTextureToBuffer(resOW_, floatRead_[0], 0, floatRowBytes_);
        e->copyTextureToBuffer(resS_, floatRead_[1], 0, floatRowBytes_);
        e->copyTextureToBuffer(resEdge_, edgeRead_, 0, entityRowBytes_);
        e->copyBufferToBuffer(edgeSamples_, 0, edgeStoreRead_, 0, edgeStoreRead_->desc.size);
        if (s1Read_) e->copyBufferToBuffer(s1_->output(), 0, s1Read_, 0, s1Read_->desc.size);
    }
    submitAndTime(e, true);

    {
        const uint32_t* r = static_cast<const uint32_t*>(dev_->mapRead(smallRead_));
        if (!tileOnePass_) stats.maxDepthComplexity = std::max(stats.maxDepthComplexity, r[0]);
        stats.edgePixels = r[2];
        dev_->unmap(smallRead_);
        stats.edgeOverflow = storedRep_ && stats.edgePixels > edgeCapacity_;   // without the stored form there is no store to overflow
        if (getenv("S3_DIAG_EDGE")) diagEdge(std::min(stats.edgePixels, edgeCapacity_));
        if (peeling && opt_.layerCap != 0) stats.peelCapExceeded = stats.maxDepthComplexity > opt_.layerCap;
    }
    out.rgba8.resize(size_t(W) * H * 4);
    const uint8_t* fp = static_cast<const uint8_t*>(dev_->mapRead(finalRead_));
    for (uint32_t y = 0; y < H; ++y) memcpy(&out.rgba8[size_t(y) * W * 4], fp + size_t(y) * finalRowBytes_, size_t(W) * 4);
    dev_->unmap(finalRead_);
    out.entity.resize(size_t(W) * H);
    const uint8_t* ep = static_cast<const uint8_t*>(dev_->mapRead(entityRead_));
    for (uint32_t y = 0; y < H; ++y) memcpy(&out.entity[size_t(y) * W], ep + size_t(y) * entityRowBytes_, size_t(W) * 4);
    dev_->unmap(entityRead_);
    if (opt_.keepFloat) {
        out.edgeSamples.resize(size_t(std::min<uint32_t>(stats.edgePixels, uint32_t(edgeStoreRead_->desc.size / 64))) * 16);
        if (!out.edgeSamples.empty()) {
            memcpy(out.edgeSamples.data(), dev_->mapRead(edgeStoreRead_), out.edgeSamples.size() * 4);
            dev_->unmap(edgeStoreRead_);
        }
        if (s1Read_) {
            out.s1.resize(size_t(W) * H * 3);
            memcpy(out.s1.data(), dev_->mapRead(s1Read_), out.s1.size() * 4);
            dev_->unmap(s1Read_);
        }
        out.edge.resize(size_t(W) * H);
        const uint8_t* gp = static_cast<const uint8_t*>(dev_->mapRead(edgeRead_));
        for (uint32_t y = 0; y < H; ++y) memcpy(&out.edge[size_t(y) * W], gp + size_t(y) * entityRowBytes_, size_t(W) * 4);
        dev_->unmap(edgeRead_);
        for (int k = 0; k < 2; ++k) {
            std::vector<float>& dst = k == 0 ? out.ow : out.s;
            dst.resize(size_t(W) * H * 4);
            const uint8_t* p = static_cast<const uint8_t*>(dev_->mapRead(floatRead_[k]));
            for (uint32_t y = 0; y < H; ++y) {
                const uint16_t* row = reinterpret_cast<const uint16_t*>(p + size_t(y) * floatRowBytes_);
                for (uint32_t x = 0; x < W * 4; ++x) dst[size_t(y) * W * 4 + x] = app::halfToFloat(row[x]);
            }
            dev_->unmap(floatRead_[k]);
        }
    }
    opt_.abufBands = stats.abufBands;   // the band count a frame needed is where the next frame starts
    stats.wallMs = std::chrono::duration<double, std::milli>(clock::now() - t0).count();
    return dev_->errorCount() == 0;
}

RenderPipeline* Renderer::finalPipeline(Format f) {
    if (f == Format::RGBA8Unorm) return pFinal_;
    RenderPipeline*& p = finalPipes_[f];
    if (!p) {
        BindGroupLayout* layouts[] = {lScene_, lFinal_};
        ColorTargetState target[] = {{f}};
        RenderPipelineDesc d;
        d.vertex = lib_->get("vsFsq", kStageVertex);
        d.fragment = lib_->get("fsFinal", kStageFragment);
        d.bindGroupLayouts = layouts;
        d.colorTargets = target;
        d.label = "fsFinal";
        p = dev_->createRenderPipeline(d);
        if (!p) ok_ = false;
    }
    return p;
}

SubmitSerial Renderer::renderFrameInto(uint32_t frame, Texture* target, const std::function<void(CommandEncoder*)>& after, FrameStats& stats) {
    FrameOutput unused;
    intoTarget_ = target;
    intoAfter_ = &after;
    intoSerial_ = 0;
    bool fine = renderFrame(frame, unused, stats);
    intoTarget_ = nullptr;
    intoAfter_ = nullptr;
    return fine && ok_ ? intoSerial_ : 0;
}

} // namespace s3
