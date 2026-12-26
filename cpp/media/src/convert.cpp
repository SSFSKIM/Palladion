#include "convert.h"

#include "palladion/rhi/shader.h"
#include "palladion/shaders/pld_shaders_media.h"


namespace palladion::media {

namespace sh = palladion::media::shaders;
using namespace palladion::rhi;

namespace {

// The rows of the matrix in codes: the video's tags' luma weights applied to sRGB-encoded R'G'B' in [0, 1].
struct Rows {
    float y[4], cb[4], cr[4];
    uint32_t size[4];
};
Rows rows(const VideoFormat& f, uint32_t pitch, bool chromaLeft) {
    const ColourTags& tags = videoTags(f.output);
    const double kr = tags.kr, kb = tags.kb, kg = 1.0 - kr - kb;
    const double ys = tags.fullRange ? 255.0 : 219.0, yo = tags.fullRange ? 0.0 : 16.0;
    const double cs = tags.fullRange ? 255.0 : 224.0;
    // Cb = (B' - Y') / (2 (1 - kb)), Cr = (R' - Y') / (2 (1 - kr)), each in [-1/2, 1/2].
    const double cb[3] = {-kr / (2 * (1 - kb)), -kg / (2 * (1 - kb)), 0.5};
    const double cr[3] = {0.5, -kg / (2 * (1 - kr)), -kb / (2 * (1 - kr))};
    Rows r{};
    const double y[3] = {kr, kg, kb};
    for (int i = 0; i < 3; ++i) {
        r.y[i] = float(y[i] * ys);
        r.cb[i] = float(cb[i] * cs);
        r.cr[i] = float(cr[i] * cs);
    }
    r.y[3] = float(yo);
    r.cb[3] = r.cr[3] = 128.0f;
    r.size[0] = f.width;
    r.size[1] = f.height;
    r.size[2] = pitch;
    r.size[3] = chromaLeft;
    return r;
}

BindGroupEntry entry(uint32_t binding) {
    BindGroupEntry e;
    e.binding = binding;
    return e;
}

}  // namespace

Converter::Converter(Device& dev, const VideoFormat& format, uint32_t pitch, bool chromaLeft) : dev_(dev), format_(format) {
    if (std::string why = validateEightBits(format); !why.empty()) {
        error = why;
        return;
    }
    if (pitch < format.width || pitch % 4) {
        error = "the NV12 row pitch must be a multiple of 4 and at least the width";
        return;
    }
    module_ = createShaderModule(dev, sh::convert());
    for (uint32_t g = 0; g < 3; ++g) layouts_[g] = createBindGroupLayout(dev, sh::convert(), g);
    auto pipeline = [&](const char* entryPoint) -> ComputePipeline* {
        ComputePipelineDesc d;
        d.compute = {module_, entryPoint};
        d.bindGroupLayouts = std::span<BindGroupLayout* const>(layouts_, 3);
        d.label = entryPoint;
        return module_ ? dev.createComputePipeline(d) : nullptr;
    };
    planes_ = pipeline("csPlanes");
    buffer_ = pipeline("csBuffer");
    uniforms_ = dev.createBuffer({sizeof(Rows), kBufUniform | kBufCopyDst, "media convert uniforms"});
    if (!module_ || !layouts_[0] || !layouts_[1] || !layouts_[2] || !planes_ || !buffer_ || !uniforms_) {
        error = "the conversion's shader, layouts, pipelines or uniforms could not be created";
        return;
    }
    const Rows r = rows(format, pitch, chromaLeft);
    dev.writeBuffer(uniforms_, 0, &r, sizeof r);
}

Converter::~Converter() {
    for (BindGroup* g : sourceGroups_) dev_.destroy(g);
    if (uniforms_) dev_.destroy(uniforms_);
    if (planes_) dev_.destroy(planes_);
    if (buffer_) dev_.destroy(buffer_);
    for (BindGroupLayout* l : layouts_)
        if (l) dev_.destroy(l);
    if (module_) dev_.destroy(module_);
}

BindGroup* Converter::planes(Texture* luma, Texture* chroma) {
    BindGroupEntry e[2] = {entry(0), entry(1)};
    e[0].texture = luma;
    e[1].texture = chroma;
    return dev_.createBindGroup({layouts_[1], e, "media planes"});
}

BindGroup* Converter::buffer(Buffer* nv12) {
    BindGroupEntry e = entry(0);
    e.buffer = nv12;
    return dev_.createBindGroup({layouts_[2], std::span(&e, 1), "media nv12"});
}

bool Converter::record(CommandEncoder& enc, Texture& src, BindGroup* dst, bool toPlanes) {
    BindGroupEntry e[2] = {entry(0), entry(1)};
    e[0].buffer = uniforms_;
    e[1].texture = &src;
    BindGroup* source = dev_.createBindGroup({layouts_[0], e, "media source"});
    if (!source || !dst) return false;
    sourceGroups_.push_back(source);
    BindGroup* groups[2] = {source, dst};
    ComputePass* pass = enc.beginComputePass({groups, toPlanes ? "media convert planes" : "media convert nv12"});
    if (!pass) return false;
    pass->setPipeline(toPlanes ? planes_ : buffer_);
    pass->setBindGroup(0, source);
    pass->setBindGroup(toPlanes ? 1 : 2, dst);
    if (toPlanes)
        pass->dispatch((format_.width / 2 + 7) / 8, (format_.height / 2 + 7) / 8);
    else
        pass->dispatch((format_.width / 4 + 15) / 16, (format_.height / 2 + 7) / 8);
    pass->end();
    return true;
}

void Converter::submitted() {
    for (BindGroup* g : sourceGroups_) dev_.destroy(g);
    sourceGroups_.clear();
}

}  // namespace palladion::media
