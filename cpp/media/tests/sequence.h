// encode-check's hand-off sequence (C1 FD12), drawn by a trivial compute pass (sequence.slang): frames that all differ
// and carry a frame counter, optionally delayed on the GPU by a long dependent chain recorded before them.
#pragma once

#include "palladion/rhi/rhi.h"

#include <cstdint>
#include <string>

namespace palladion::media::handoff {

class Sequence {
public:
    Sequence(rhi::Device&, uint32_t width, uint32_t height);
    ~Sequence();
    bool ok() const { return error.empty(); }
    std::string error;

    // Records frame `frame` into the final target, after `chainSteps` steps of a dependent chain (0: none). Returns
    // the target (RGBA8Unorm, sampled), or null if the encoder refused a pass.
    rhi::Texture* record(rhi::CommandEncoder&, uint32_t frame, uint32_t chainSteps = 0);
    // Chain steps that delay a frame's writes by tens of milliseconds on this device.
    uint32_t delaySteps() const;

private:
    rhi::Device& dev_;
    uint32_t width_, height_;
    rhi::ShaderModule* module_ = nullptr;
    rhi::BindGroupLayout* layouts_[2] = {};
    rhi::ComputePipeline *spin_ = nullptr, *frame_ = nullptr;
    rhi::Buffer *uniforms_ = nullptr, *acc_ = nullptr;
    rhi::Texture* target_ = nullptr;
    rhi::BindGroup *spinGroup_ = nullptr, *frameGroup_ = nullptr;
};

}  // namespace palladion::media::handoff
