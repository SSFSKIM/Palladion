// Follow-up round, workstream gen-transp: native variants of the transparency techniques (renderer.h, TranspVariant).
// Results and the reasoning behind each variant: spikes/s3/notes/gen-transp.md.
#include "renderer.h"

#include "app/common.h"

#include <algorithm>
#include <cstring>
#include <map>

using namespace rhi;

namespace s3 {

bool parseTechniqueSpec(const std::string& s, Technique& t, TranspVariant& v) {
    v = TranspVariant{};
    size_t plus = s.find('+');
    if (!parseTechnique(s.substr(0, plus), t)) return false;
    while (plus != std::string::npos) {
        size_t next = s.find('+', plus + 1);
        std::string m = s.substr(plus + 1, next == std::string::npos ? std::string::npos : next - plus - 1);
        if (m == "ef") v.early = TranspVariant::Early::Conservative;
        else if (m == "rz") v.early = TranspVariant::Early::Raster;
        else if (m == "fr") v.fused = true;
        else if (m == "nc") v.noCount = true;
        else if (m == "sg") v.subgroup = true;
        else if (m == "rs") v.regSort = true;
        else if (m == "ps") v.slots = 4;
        else if (m.size() > 2 && m.compare(0, 2, "ps") == 0 && atoi(m.c_str() + 2) > 0) v.slots = uint32_t(atoi(m.c_str() + 2));
        else if (m == "il") v.interlock = true;
        else if (m == "ilu") v.interlock = v.unordered = true;
        else if (m == "g") v.gate = true;
        else if (m == "v") v.vecLoads = true;
        else if (m == "so") v.sortOnce = true;
        else if (m == "cs") { v.compute = true; v.fused = true; }
        else return false;
        plus = next;
    }
    const bool abuf = t == Technique::ABufSample || t == Technique::ABufPixel;
    if (!abuf && (v.early == TranspVariant::Early::Conservative || v.fused || v.noCount || v.subgroup || v.regSort)) return false;
    if (t != Technique::Peel && !abuf && v.early != TranspVariant::Early::Off) return false;
    if ((v.noCount || v.subgroup || v.sortOnce) && !v.fused) return false;
    if (v.sortOnce && (t != Technique::ABufPixel || v.slots || v.regSort)) return false;
    if (v.compute && (v.slots || v.regSort || v.sortOnce)) return false;
    if (v.subgroup && (!v.compute || t != Technique::ABufPixel)) return false;
    if ((v.slots || v.gate || v.vecLoads) && t != Technique::ABufPixel) return false;
    if (v.interlock && !v.slots) return false;
    if (v.slots && (v.early != TranspVariant::Early::Off || v.regSort)) return false;
    return true;
}

std::string techniqueSpec(Technique t, const TranspVariant& v) {
    std::string s = techniqueName(t);
    if (v.early == TranspVariant::Early::Conservative) s += "+ef";
    if (v.early == TranspVariant::Early::Raster) s += "+rz";
    if (v.fused && !v.compute) s += "+fr";
    if (v.compute) s += "+cs";
    if (v.noCount) s += "+nc";
    if (v.subgroup) s += "+sg";
    if (v.regSort) s += "+rs";
    if (v.slots) s += v.slots == 4 ? "+ps" : "+ps" + std::to_string(v.slots);
    if (v.interlock) s += v.unordered ? "+ilu" : "+il";
    if (v.gate) s += "+g";
    if (v.vecLoads) s += "+v";
    if (v.sortOnce) s += "+so";
    return s;
}

// Called at the end of createPipelines: the pipelines the variants replace or add.
void Renderer::createNativePipelines() {
    const TranspVariant& v = opt_.variant;
    if (!v.any()) return;
    const Caps& caps = dev_->caps();
    const Technique t = opt_.technique;
    const bool perPixel = t == Technique::ABufPixel;
    const VertexAttribute meshAttrs[] = {{0, VertexFormat::Float3, 0}, {1, VertexFormat::Float3, 12}, {2, VertexFormat::Float2, 24}, {3, VertexFormat::Uint, 32}};
    const VertexBufferLayout meshLayout[] = {{sizeof(w3d::Vertex), StepMode::Vertex, meshAttrs}};
    auto make = [&](const char* vs, const char* fs, std::initializer_list<BindGroupLayout*> layouts, std::initializer_list<ColorTargetState> targets, DepthState depth,
                    uint32_t samples, bool meshInput) -> RenderPipeline* {
        std::vector<BindGroupLayout*> l(layouts);
        std::vector<ColorTargetState> c(targets);
        RenderPipelineDesc d;
        d.vertex = lib_->get(vs, kStageVertex);
        d.fragment = lib_->get(fs, kStageFragment);
        if (!d.vertex || !d.fragment) { ok_ = false; return nullptr; }
        d.bindGroupLayouts = l;
        if (meshInput) d.vertexBuffers = meshLayout;
        d.colorTargets = c;
        d.depth = depth;
        d.sampleCount = samples;
        d.label = fs;
        RenderPipeline* p = dev_->createRenderPipeline(d);
        if (!p) ok_ = false;
        return p;
    };
    const Format D32 = Format::Depth32Float;
    const bool metal = caps.backend == "metal4";

    if (v.early == TranspVariant::Early::Raster && t != Technique::Peel && perPixel && !caps.postDepthCoverage) {
        fprintf(stderr, "[renderer] %s needs post-depth coverage, which this device does not report\n", techniqueSpec(t, v).c_str());
        ok_ = false;
        return;
    }
    if (v.early == TranspVariant::Early::Raster && t == Technique::Peel && caps.backend != "vulkan") {
        // peel+rz reads the rasteriser's per-sample depth from SV_Position.z, which only Vulkan provides under sample-rate shading.
        fprintf(stderr, "[renderer] peel+rz needs the per-sample SV_Position.z of Vulkan\n");
        ok_ = false;
        return;
    }

    // Layer count with the raster occlusion rule: the opaque depth is attached read-only and tested by the rasteriser.
    if (v.early == TranspVariant::Early::Raster)
        pCount_ = make("vsMesh", "fsCountRZ", {lScene_, lCountPass_}, {{Format::R8Unorm, true, {BlendOp::Add, BlendFactor::One, BlendFactor::One}, {BlendOp::Add, BlendFactor::One, BlendFactor::One}, 0xF}},
                       {D32, CompareOp::GreaterEqual, false}, 4, true);
    if (t == Technique::Peel && v.early == TranspVariant::Early::Raster) {
        const Format HDR = Format::RGBA16Float, KEY = Format::RG16Uint;
        pPeelFull_ = make("vsMesh", "fsPeelFullRZ", {lScene_, lPeel_}, {{HDR}, {HDR}, {KEY}}, {D32, CompareOp::GreaterEqual, true}, 4, true);
    }
    if (t != Technique::ABufSample && t != Technique::ABufPixel) return;

    if (v.early != TranspVariant::Early::Off) {
        DepthState ds{D32, CompareOp::GreaterEqual, false};
        const char* fs = nullptr;
        if (v.early == TranspVariant::Early::Conservative) {
            // Reversed Z: a positive bias moves the fragment towards the camera, so the biased test passes everything the
            // shader's plane-depth test can accept (the two depths differ by rounding: a few ulp, and a fraction of a
            // pixel's slope). 1 pixel of slope plus 64 units of the format's resolution is far beyond that.
            ds.biasConstant = 64.0f;
            ds.biasSlope = 1.0f;
            fs = perPixel ? (caps.postDepthCoverage ? (metal && v.gate ? "fsABuildPixelEFPG" : "fsABuildPixelEFP") : "fsABuildPixelEF") : "fsABuildSampleEF";
        } else {
            fs = perPixel ? (metal && v.gate ? "fsABuildPixelRZG" : "fsABuildPixelRZ") : "fsABuildSampleRZ";
        }
        pABuild_ = make("vsMesh", fs, {lScene_, lABuf_}, {}, ds, 4, true);
    }
    if (v.slots) {
        if (v.interlock && !caps.interlockPixel) {
            fprintf(stderr, "[renderer] %s needs ordered pixel interlock\n", techniqueSpec(t, v).c_str());
            ok_ = false;
            return;
        }
        if (v.interlock && metal) {
            fprintf(stderr, "[renderer] +il is the Vulkan interlock; Metal's raster order groups are workstream apple-tile's\n");
            ok_ = false;
            return;
        }
        pABuild_ = make("vsMesh", v.interlock ? (v.unordered ? "fsABuildSlotsILU" : "fsABuildSlotsIL") : (metal ? "fsABuildSlotsG" : "fsABuildSlots"), {lScene_, lABuf_}, {}, {D32, CompareOp::Always, false}, 4, true);
        if (!v.fused) pAResolve_ = make("vsFsq", "fsAResolveSlots", {lScene_, lARes_}, {{Format::RGBA16Float}, {Format::RGBA16Float}, {Format::RG16Uint}}, {}, 4, false);
    } else if (v.gate && metal && v.early == TranspVariant::Early::Off) {
        pABuild_ = make("vsMesh", "fsABuildPixelG", {lScene_, lABuf_}, {}, {D32, CompareOp::Always, false}, 4, true);
    }
    if (v.vecLoads && !v.fused && !v.slots)
        pAResolve_ = make("vsFsq", "fsAResolvePixelV", {lScene_, lARes_}, {{Format::RGBA16Float}, {Format::RGBA16Float}, {Format::RG16Uint}}, {}, 4, false);
    if (v.regSort && !v.fused)
        pAResolve_ = make("vsFsq", perPixel ? "fsAResolvePixelRS" : "fsAResolveSampleRS", {lScene_, lARes_}, {{Format::RGBA16Float}, {Format::RGBA16Float}, {Format::RG16Uint}}, {}, 4, false);
    if (v.compute) {
        // Compute resolve: group 1 = the lists (compute-visible copy of the resolve layout), group 2 = the 3D resolve's
        // inputs and its targets as storage textures, group 3 = the band's first row.
        auto tex = [](uint32_t b, TextureSampleType st) { return BindGroupLayoutEntry{b, kStageCompute, BindingType::Texture, st, true}; };
        auto buf = [](uint32_t b, BindingType bt) { return BindGroupLayoutEntry{b, kStageCompute, bt}; };
        auto sto = [](uint32_t b) { return BindGroupLayoutEntry{b, kStageCompute, BindingType::StorageTexture}; };
        const BindGroupLayoutEntry a[] = {buf(0, BindingType::StorageBufferReadOnly), buf(1, BindingType::StorageBufferReadOnly)};
        lAResC_ = dev_->createBindGroupLayout({a, "abuf resolve (compute)"});
        BindGroupEntry ae[2];
        ae[0].binding = 0; ae[0].buffer = abufHeads_;
        ae[1].binding = 1; ae[1].buffer = abufNodes_;
        gAResC_ = newBindGroup({lAResC_, ae, "abuf resolve (compute)"});
        const BindGroupLayoutEntry c[] = {tex(0, TextureSampleType::UnfilterableFloat), tex(1, TextureSampleType::Uint), tex(2, TextureSampleType::UnfilterableFloat),
                                          buf(3, BindingType::StorageBuffer), buf(4, BindingType::StorageBuffer), sto(5), sto(6), sto(7), sto(8), sto(9)};
        lCs_ = dev_->createBindGroupLayout({c, "abuf cs resolve"});
        gCs_ = csTargetsGroup(resEntity_);
        const BindGroupLayoutEntry bb[] = {{0, kStageCompute, BindingType::UniformBuffer}};
        lCsBand_ = dev_->createBindGroupLayout({bb, "abuf cs band"});
        ComputePipelineDesc d;
        d.compute = lib_->get(v.subgroup ? "csAResolvePixelSG" : perPixel ? "csAResolvePixel" : "csAResolveSample", kStageCompute);
        BindGroupLayout* l[] = {lScene_, lAResC_, lCs_, lCsBand_};
        d.bindGroupLayouts = l;
        d.threadsPerGroup[0] = 32;
        d.label = "abuf cs resolve";
        pACs_ = d.compute ? dev_->createComputePipeline(d) : nullptr;
        if (!pACs_) ok_ = false;
    } else if (v.fused) {
        // The fused pass reads the lists (group 1) and the 3D resolve's inputs (group 2) and writes the 3D resolve's targets.
        const char* fs = v.subgroup ? (perPixel ? "fsAFusedPixelSG" : "fsAFusedSampleSG")
                       : v.slots    ? "fsAFusedSlots"
                       : v.sortOnce ? "fsAFusedPixelOnce"
                       : v.regSort  ? (perPixel ? "fsAFusedPixelRS" : "fsAFusedSampleRS") : (perPixel ? "fsAFusedPixel" : "fsAFusedSample");
        pAFused_ = make("vsFsq", fs, {lScene_, lARes_, lRes_}, {{Format::RGBA16Float}, {Format::RGBA16Float}, {Format::R32Uint}, {Format::R32Uint}, {Format::R32Float}}, {}, 1, false);
    }
}

// The compute resolve's group 2 with `entity` as its entity target: resEntity_, or a frame slot's own entity target
// (submitFrame with a copy queue, renderer/inflight.cpp).
BindGroup* Renderer::csTargetsGroup(Texture* entity) {
    Texture* ts[] = {opL_, opEntity_, opDepth_};
    Buffer* bs[] = {edgeCounter_, edgeSamples_};
    Texture* os[] = {resOW_, resS_, resEdge_, entity, resDepth_};
    BindGroupEntry ce[10];
    for (uint32_t k = 0; k < 10; ++k) ce[k].binding = k;
    for (uint32_t k = 0; k < 3; ++k) ce[k].texture = ts[k];
    for (uint32_t k = 0; k < 2; ++k) ce[3 + k].buffer = bs[k];
    for (uint32_t k = 0; k < 5; ++k) ce[5 + k].texture = os[k];
    return newBindGroup({lCs_, ce, "abuf cs resolve"});
}

BindGroup* Renderer::csBandGroup(uint32_t slot, uint32_t firstRow) {
    while (gCsBand_.size() <= slot) {
        Buffer* b = newBuffer({16, kBufUniform | kBufCopyDst, "abuf cs band rows"});
        BindGroupEntry e[1];
        e[0].binding = 0; e[0].buffer = b;
        csBandRows_.push_back(b);
        csBandRowValue_.push_back(~0u);
        gCsBand_.push_back(newBindGroup({lCsBand_, e, "abuf cs band"}));
    }
    // integ: written only when the band's row changes. Every upload costs a staging allocation in the Vulkan backend,
    // which bounds the pipelined path's CPU side (spikes/s3/notes/integ.md); the uploads order themselves before the next
    // submission, so a rewrite stays correct with frames in flight.
    if (csBandRowValue_[slot] != firstRow) {
        const uint32_t rows[4] = {firstRow, 0, 0, 0};
        dev_->writeBuffer(csBandRows_[slot], 0, rows, 16);
        csBandRowValue_[slot] = firstRow;
    }
    return gCsBand_[slot];
}

// Diagnostic (S3_DIAG_LISTS=1): reads the A-buffer's lists back after the build and prints their length distribution
// and, for per-pixel nodes, how often a sample's order differs from the order at the pixel centre. S3_DIAG_DUMP=<file>
// also writes the raw lists (header: cells, nodes, words per node; then heads, then nodes).
void Renderer::diagLists() {
    const bool perPixel = opt_.technique == Technique::ABufPixel;
    const uint64_t cells = uint64_t(opt_.width) * opt_.height * (perPixel ? 1 : 4);
    const uint32_t* r = static_cast<const uint32_t*>(dev_->mapRead(smallRead_));
    const uint64_t used = std::min<uint64_t>(r[4], abufCapacity_);
    dev_->unmap(smallRead_);
    const uint32_t words = perPixel ? 8 : 5;
    Buffer* hb = dev_->createBuffer({cells * 4, kBufReadback | kBufCopyDst, "diag heads"});
    Buffer* nb = dev_->createBuffer({(used + 1) * words * 4, kBufReadback | kBufCopyDst, "diag nodes"});
    CommandEncoder* e = dev_->beginCommands();
    e->copyBufferToBuffer(abufHeads_, 0, hb, 0, cells * 4);
    e->copyBufferToBuffer(abufNodes_, 0, nb, 0, (used + 1) * words * 4);
    dev_->wait(dev_->submit(e));
    const uint32_t* heads = static_cast<const uint32_t*>(dev_->mapRead(hb));
    const uint32_t* nodes = static_cast<const uint32_t*>(dev_->mapRead(nb));
    if (const char* path = getenv("S3_DIAG_DUMP")) {   // raw heads then nodes, for offline comparison of two runs
        FILE* f = fopen(path, "wb");
        if (f) {
            const uint64_t hdr[3] = {cells, used + 1, words};
            fwrite(hdr, 8, 3, f);
            fwrite(heads, 4, cells, f);
            fwrite(nodes, 4, (used + 1) * words, f);
            fclose(f);
        }
    }
    std::map<uint32_t, uint64_t> listLen, sampleLen;
    uint64_t pixelsCrossing = 0, samplesTotal = 0, nodesPartial = 0, nodesSeen = 0;
    const float sp[4][2] = {{0.375f, 0.125f}, {0.875f, 0.375f}, {0.125f, 0.625f}, {0.625f, 0.875f}};
    auto sampleZ = [&](uint32_t n, int s) {
        float zc, dx, dy;
        memcpy(&zc, &nodes[n * 8 + 1], 4); memcpy(&dx, &nodes[n * 8 + 2], 4); memcpy(&dy, &nodes[n * 8 + 3], 4);
        return std::clamp(zc + dx * (sp[s][0] - 0.5f) + dy * (sp[s][1] - 0.5f), 0.0f, 1.0f);
    };
    for (uint64_t c = 0; c < cells; ++c) {
        std::vector<uint32_t> list;
        for (uint32_t n = heads[c]; n && n <= used && list.size() < 4096; n = nodes[n * words]) list.push_back(n);
        listLen[uint32_t(list.size())]++;
        if (!perPixel) { sampleLen[uint32_t(list.size())]++; samplesTotal++; continue; }
        bool crossing = false;
        for (int s = 0; s < 4; ++s) {
            std::vector<uint32_t> mine;
            for (uint32_t n : list) if ((nodes[n * 8 + 7] >> s) & 1u) mine.push_back(n);
            sampleLen[uint32_t(mine.size())]++;
            samplesTotal++;
            // order at the centre (zc, id) against the order at the sample, among the nodes covering it
            std::vector<uint32_t> a = mine, b = mine;
            auto keyc = [&](uint32_t n) { float z; memcpy(&z, &nodes[n * 8 + 1], 4); return std::make_pair(z, nodes[n * 8 + 4]); };
            std::stable_sort(a.begin(), a.end(), [&](uint32_t x, uint32_t y) { return keyc(x) > keyc(y); });
            std::stable_sort(b.begin(), b.end(), [&](uint32_t x, uint32_t y) { return std::make_pair(sampleZ(x, s), nodes[x * 8 + 4]) > std::make_pair(sampleZ(y, s), nodes[y * 8 + 4]); });
            if (a != b) crossing = true;
        }
        for (uint32_t n : list) { nodesSeen++; if ((nodes[n * 8 + 7] & 0xF) != 0xF) nodesPartial++; }
        pixelsCrossing += crossing;
    }
    auto print = [](const char* what, const std::map<uint32_t, uint64_t>& h, uint64_t total) {
        printf("DIAG %s:", what);
        uint64_t work = 0;
        for (auto& [k, v] : h) work += v * uint64_t(k) * k;
        for (auto& [k, v] : h) { if (k <= 16 || v * 1000 > total) printf(" %u:%.4f", k, double(v) / double(total)); }
        printf(" | sum n^2 per entry %.3f\n", double(work) / double(total));
    };
    print(perPixel ? "per-pixel list length (fraction of pixels)" : "per-sample list length (fraction of samples)", listLen, cells);
    if (perPixel) {
        print("covering nodes per sample (fraction of samples)", sampleLen, samplesTotal);
        printf("DIAG nodes %llu, partial coverage %.3f; pixels where some sample's order differs from the centre order: %llu (%.4f)\n", (unsigned long long)nodesSeen,
               double(nodesPartial) / double(std::max<uint64_t>(1, nodesSeen)), (unsigned long long)pixelsCrossing, double(pixelsCrossing) / double(cells));
    }
    dev_->unmap(hb);
    dev_->unmap(nb);
    dev_->destroy(hb);
    dev_->destroy(nb);
}

// Diagnostic (S3_DIAG_EDGE=<file>): writes the unresolved-sample store of the last frame (16 words per pixel, in store
// order; the .edge dump maps pixels to 1 + index), to compare which pixels each resolve path keeps unresolved and why.
void Renderer::diagEdge(uint32_t pixels) {
    if (!pixels) return;
    const uint64_t bytes = uint64_t(pixels) * 64;
    Buffer* b = dev_->createBuffer({bytes, kBufReadback | kBufCopyDst, "diag edge"});
    CommandEncoder* e = dev_->beginCommands();
    e->copyBufferToBuffer(edgeSamples_, 0, b, 0, bytes);
    dev_->wait(dev_->submit(e));
    if (FILE* f = fopen(getenv("S3_DIAG_EDGE"), "wb")) {
        fwrite(dev_->mapRead(b), 1, bytes, f);
        fclose(f);
    }
    dev_->unmap(b);
    dev_->destroy(b);
}

} // namespace s3

