// S1's Tier-0 2D resolve run through the RHI: loads a captured strip buffer (spike/s1:spikes/s1/publish/README.md
// describes the file) and dispatches S1's two resolve kernels over the root target.
#pragma once
#include "rhi/rhi.h"

#include <string>
#include <vector>

namespace app { class ShaderLib; }

namespace s3 {

struct S1Capture {
    uint32_t width = 0, height = 0, msaaBits = 0, wideW = 0;
    float background[4] = {};
    struct Target { int32_t x0, y0, x1, y1; uint32_t tilesX, tilesY, tileBase, outOffset, simpleBase, nSimple, complexBase, nComplex; };
    std::vector<Target> targets;
    std::vector<uint32_t> cmds, data, ramps;
    std::vector<uint8_t> paints;   // 96 bytes each
};
bool loadS1Capture(const std::string& path, S1Capture& out, std::string* err);

class S1Resolve {
public:
    // outFormat 0: per pixel [rgba8 premultiplied sRGB-encoded, b4]; 1: [half4 (2 words), b4].
    S1Resolve(rhi::Device* dev, app::ShaderLib* shaders, const S1Capture* capture, uint32_t outFormat);
    ~S1Resolve();
    bool ok() const { return ok_; }
    void encode(rhi::CommandEncoder* e);          // clears the output, then the simple and the fragment kernel
    rhi::Buffer* output() const { return out_; }
    uint32_t wordsPerPixel() const { return words_; }

private:
    rhi::Device* dev_;
    const S1Capture* cap_;
    bool ok_ = true;
    uint32_t words_ = 2;
    rhi::Buffer *ubo_[2] = {}, *cmds_ = nullptr, *data_ = nullptr, *paints_ = nullptr, *ramps_ = nullptr, *images_ = nullptr, *out_ = nullptr;
    rhi::BindGroupLayout* layout_ = nullptr;
    rhi::BindGroup* group_[2] = {};
    rhi::ComputePipeline* pipe_[2] = {};
    uint32_t groups_[2] = {};
};

} // namespace s3
