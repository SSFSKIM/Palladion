#include "sequence.h"

#include "palladion/rhi/shader.h"
#include "palladion/shaders/pld_media_test_shaders.h"

namespace palladion::media::handoff {

using namespace palladion::rhi;
namespace sh = palladion::media::test_shaders;

Sequence::Sequence(Device& dev, uint32_t width, uint32_t height) : dev_(dev), width_(width), height_(height) {
    module_ = createShaderModule(dev, sh::sequence());
    for (uint32_t g = 0; g < 2; ++g) layouts_[g] = createBindGroupLayout(dev, sh::sequence(), g);
    auto pipeline = [&](const char* entry) -> ComputePipeline* {
        ComputePipelineDesc d;
        d.compute = {module_, entry};
        d.bindGroupLayouts = std::span<BindGroupLayout* const>(layouts_, 2);
        d.label = entry;
        return module_ ? dev.createComputePipeline(d) : nullptr;
    };
    spin_ = pipeline("csSpin");
    frame_ = pipeline("csFrame");
    uniforms_ = dev.createBuffer({16, kBufUniform | kBufCopyDst, "sequence uniforms"});
    acc_ = dev.createBuffer({16, kBufStorage, "sequence chain"});
    target_ = dev.createTexture({Format::RGBA8Unorm, width, height, 1, kTexStorage | kTexSampled | kTexCopySrc, "final target"});
    if (!spin_ || !frame_ || !uniforms_ || !acc_ || !target_) {
        error = "the sequence's shader, pipelines or resources could not be created";
        return;
    }
    BindGroupEntry s[2] = {}, f[3] = {};
    s[0].binding = 0, s[0].buffer = uniforms_;
    s[1].binding = 1, s[1].buffer = acc_;
    f[0].binding = 0, f[0].buffer = uniforms_;
    f[1].binding = 1, f[1].buffer = acc_;
    f[2].binding = 2, f[2].texture = target_;
    spinGroup_ = dev.createBindGroup({layouts_[0], s, "sequence chain"});
    frameGroup_ = dev.createBindGroup({layouts_[1], f, "sequence frame"});
    if (!spinGroup_ || !frameGroup_) error = "the sequence's bind groups could not be created";
}

Sequence::~Sequence() {
    for (BindGroup* g : {spinGroup_, frameGroup_})
        if (g) dev_.destroy(g);
    if (target_) dev_.destroy(target_);
    for (Buffer* b : {uniforms_, acc_})
        if (b) dev_.destroy(b);
    for (ComputePipeline* p : {spin_, frame_})
        if (p) dev_.destroy(p);
    for (BindGroupLayout* l : layouts_)
        if (l) dev_.destroy(l);
    if (module_) dev_.destroy(module_);
}

uint32_t Sequence::delaySteps() const {
    // As K2.c's hand-off battery measured them: tens of milliseconds on the Apple GPUs and on the L4.
    return dev_.caps().backend == Backend::Metal ? 3u << 20 : 15u << 20;
}

Texture* Sequence::record(CommandEncoder& enc, uint32_t frame, uint32_t chainSteps) {
    const uint32_t p[4] = {frame, chainSteps, width_, height_};
    dev_.writeBuffer(uniforms_, 0, p, sizeof p);
    BindGroup* sg[] = {spinGroup_};
    ComputePass* c = enc.beginComputePass({sg, "sequence chain"});
    if (!c) return nullptr;
    c->setPipeline(spin_);
    c->setBindGroup(0, spinGroup_);
    c->dispatch(1);
    c->end();
    BindGroup* fg[] = {frameGroup_};
    c = enc.beginComputePass({fg, "sequence frame"});
    if (!c) return nullptr;
    c->setPipeline(frame_);
    c->setBindGroup(1, frameGroup_);
    c->dispatch((width_ + 7) / 8, (height_ + 7) / 8);
    c->end();
    return target_;
}

}  // namespace palladion::media::handoff
