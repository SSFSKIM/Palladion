#include "s1_overlay.h"

#include "app/common.h"

#include <algorithm>
#include <cstring>

using namespace rhi;

namespace s3 {

bool loadS1Capture(const std::string& path, S1Capture& c, std::string* err) {
    auto fail = [&](const char* m) { if (err) *err = m; return false; };
    std::vector<uint8_t> d = app::readFile(path, false);
    if (d.size() < 96 || memcmp(d.data(), "S1CAP001", 8) != 0) return fail("not an S1 capture");
    uint32_t h[16];
    memcpy(h, d.data() + 8, sizeof h);
    const uint32_t version = h[0], mode = h[3], samples = h[4], nTargets = h[7], nOrder = h[8], cmdsWords = h[9], dataWords = h[10], nPaints = h[11], rampsWords = h[12];
    // mode 0 = 64-sample masks everywhere, 1 = hybrid (masks where two draws or a clip meet, analytic coverage elsewhere):
    // the same resolve shader and output contract serve both.
    if (version != 2 || mode > 1 || samples != 64 || h[5] != 2) return fail("only version-2 64-sample mask or hybrid captures are supported");
    if (nTargets != 1 || nOrder != 1) return fail("only root-only captures are supported");
    c.width = h[1]; c.height = h[2]; c.msaaBits = h[6];
    memcpy(c.background, d.data() + 72, 16);
    memcpy(&c.wideW, d.data() + 88, 4);
    size_t at = 96;
    const size_t need = at + size_t(nTargets) * 96 + size_t(nOrder) * 4 + (size_t(cmdsWords) + dataWords + rampsWords) * 4 + size_t(nPaints) * 96;
    if (d.size() != need) return fail("capture size does not match its header");
    for (uint32_t t = 0; t < nTargets; ++t, at += 96) {
        S1Capture::Target T{};
        uint32_t u[10];
        memcpy(&T.x0, d.data() + at, 16);
        memcpy(u, d.data() + at + 16, 16);
        T.tilesX = u[0]; T.tilesY = u[1]; T.tileBase = u[2]; T.outOffset = u[3];
        memcpy(u, d.data() + at + 68, 20);   // has_content, simple_base, n_simple, complex_base, n_complex
        T.simpleBase = u[1]; T.nSimple = u[2]; T.complexBase = u[3]; T.nComplex = u[4];
        c.targets.push_back(T);
    }
    at += size_t(nOrder) * 4;
    auto words = [&](std::vector<uint32_t>& v, uint32_t n) { v.resize(n); if (n) memcpy(v.data(), d.data() + at, size_t(n) * 4); at += size_t(n) * 4; };
    words(c.cmds, cmdsWords);
    words(c.data, dataWords);
    c.paints.assign(d.begin() + long(at), d.begin() + long(at + size_t(nPaints) * 96));
    at += size_t(nPaints) * 96;
    words(c.ramps, rampsWords);
    return true;
}

namespace {
struct GpuUniforms {
    uint32_t tilesX, tilesY, pxX0, pxY0;
    uint32_t tileBase, outOffset, outFormat, msaaBits;
    float initColor[4];
    uint32_t frameW, frameH, listBase, listN;
};
static_assert(sizeof(GpuUniforms) == 64);
} // namespace

S1Resolve::S1Resolve(Device* dev, app::ShaderLib* lib, const S1Capture* cap, uint32_t outFormat) : dev_(dev), cap_(cap) {
    words_ = outFormat == 0 ? 2 : 3;
    const S1Capture::Target& T = cap->targets[0];
    auto storage = [&](const void* p, size_t bytes, const char* label) {
        const size_t size = std::max<size_t>(16, (bytes + 3) / 4 * 4);
        Buffer* b = dev_->createBuffer({size, kBufStorage | kBufCopyDst, label});
        if (bytes) dev_->writeBuffer(b, 0, p, bytes);
        return b;
    };
    cmds_ = storage(cap->cmds.data(), cap->cmds.size() * 4, "s1 cmds");
    data_ = storage(cap->data.data(), cap->data.size() * 4, "s1 data");
    paints_ = storage(cap->paints.data(), cap->paints.size(), "s1 paints");
    ramps_ = storage(cap->ramps.data(), cap->ramps.size() * 4, "s1 ramps");
    const uint32_t zero[4] = {};
    images_ = storage(zero, 16, "s1 images");
    out_ = dev_->createBuffer({uint64_t(T.tilesX) * cap->wideW * T.tilesY * 4 * words_ * 4, kBufStorage | kBufCopySrc | kBufCopyDst, "s1 output"});

    const BindGroupLayoutEntry entries[] = {
        {0, kStageCompute, BindingType::UniformBuffer},         {1, kStageCompute, BindingType::StorageBufferReadOnly},
        {2, kStageCompute, BindingType::StorageBufferReadOnly}, {3, kStageCompute, BindingType::StorageBufferReadOnly},
        {4, kStageCompute, BindingType::StorageBufferReadOnly}, {5, kStageCompute, BindingType::StorageBufferReadOnly},
        {6, kStageCompute, BindingType::StorageBuffer},
    };
    layout_ = dev_->createBindGroupLayout({entries, "s1 resolve"});
    const char* entry[2] = {"csS1Simple", "csS1Frag"};
    const uint32_t base[2] = {T.simpleBase, T.complexBase}, count[2] = {T.nSimple, T.nComplex};
    const uint32_t tilesPerGroup = 64 / cap->wideW;
    for (int k = 0; k < 2; ++k) {
        GpuUniforms u{};
        u.tilesX = T.tilesX; u.tilesY = T.tilesY; u.pxX0 = uint32_t(T.x0); u.pxY0 = uint32_t(T.y0);
        u.tileBase = T.tileBase; u.outOffset = 0; u.outFormat = outFormat; u.msaaBits = cap->msaaBits;
        memcpy(u.initColor, cap->background, 16);
        u.frameW = cap->width; u.frameH = cap->height; u.listBase = base[k]; u.listN = count[k];
        ubo_[k] = dev_->createBuffer({sizeof u, kBufUniform | kBufCopyDst, "s1 uniforms"});
        dev_->writeBuffer(ubo_[k], 0, &u, sizeof u);
        BindGroupEntry e[7];
        Buffer* bufs[7] = {ubo_[k], cmds_, data_, paints_, ramps_, images_, out_};
        for (uint32_t i = 0; i < 7; ++i) { e[i].binding = i; e[i].buffer = bufs[i]; }
        group_[k] = dev_->createBindGroup({layout_, e, "s1 resolve"});
        ComputePipelineDesc d;
        d.compute = lib->get(entry[k], kStageCompute);
        BindGroupLayout* layouts[] = {layout_};
        d.bindGroupLayouts = layouts;
        d.threadsPerGroup[0] = cap->wideW; d.threadsPerGroup[1] = 4; d.threadsPerGroup[2] = tilesPerGroup;
        d.label = entry[k];
        pipe_[k] = d.compute ? dev_->createComputePipeline(d) : nullptr;
        if (!pipe_[k]) ok_ = false;
        groups_[k] = (count[k] + tilesPerGroup - 1) / tilesPerGroup;
    }
}

S1Resolve::~S1Resolve() {
    for (BindGroup* g : group_) if (g) dev_->destroy(g);
    for (Buffer* b : {ubo_[0], ubo_[1], cmds_, data_, paints_, ramps_, images_, out_}) if (b) dev_->destroy(b);
}

void S1Resolve::encode(CommandEncoder* e) {
    e->clearBuffer(out_, 0, out_->desc.size);   // tiles in neither list hold no content: transparent
    for (int k = 0; k < 2; ++k) {
        if (!groups_[k]) continue;
        BindGroup* used[] = {group_[k]};
        ComputePass* c = e->beginComputePass(ComputePassDesc{k == 0 ? "s1 simple" : "s1 fragment", used});
        c->setPipeline(pipe_[k]);
        c->setBindGroup(0, group_[k]);
        c->dispatch(std::min(groups_[k], 65535u), (groups_[k] + 65534) / 65535, 1);
        c->end();
    }
}

} // namespace s3
