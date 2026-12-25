// The GPU conversion of a final target into 8-bit Y'CbCr 4:2:0 (shaders/media/convert.slang), into an encoder surface's
// two planes or into NV12 in a buffer. Internal to the sinks.
#pragma once

#include "palladion/media/video.h"
#include "palladion/rhi/rhi.h"

#include <string>
#include <vector>

namespace palladion::media {

class Converter {
public:
    // `pitch`: the row pitch in bytes of the buffer form's NV12 (a multiple of 4, at least the width). `chromaLeft`: its
    // chroma sits where a video of 10 bits has it (videoTags), which NVENC makes of these.
    Converter(rhi::Device&, const VideoFormat&, uint32_t pitch, bool chromaLeft = false);
    ~Converter();
    Converter(const Converter&) = delete;
    Converter& operator=(const Converter&) = delete;
    bool ok() const { return error.empty(); }
    std::string error;

    // A destination: an encoder surface's planes (R8Unorm and RG8Unorm storage textures) or an NV12 buffer
    // (kBufStorage). The caller destroys it.
    rhi::BindGroup* planes(rhi::Texture* luma, rhi::Texture* chroma);
    rhi::BindGroup* buffer(rhi::Buffer* nv12);
    // Records the conversion of `src` into `dst`, a group from planes() or buffer(). False if the encoder refused it.
    bool recordPlanes(rhi::CommandEncoder& enc, rhi::Texture& src, rhi::BindGroup* dst) { return record(enc, src, dst, true); }
    bool recordBuffer(rhi::CommandEncoder& enc, rhi::Texture& src, rhi::BindGroup* dst) { return record(enc, src, dst, false); }
    // The submission holding what record() recorded was made: the frame's source group may go.
    void submitted();

private:
    bool record(rhi::CommandEncoder&, rhi::Texture& src, rhi::BindGroup* dst, bool toPlanes);
    rhi::Device& dev_;
    VideoFormat format_;
    rhi::ShaderModule* module_ = nullptr;
    rhi::BindGroupLayout* layouts_[3] = {};
    rhi::ComputePipeline* planes_ = nullptr;
    rhi::ComputePipeline* buffer_ = nullptr;
    rhi::Buffer* uniforms_ = nullptr;
    std::vector<rhi::BindGroup*> sourceGroups_;    // recorded, their submission not yet made
};

}  // namespace palladion::media
