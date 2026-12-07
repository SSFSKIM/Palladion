// Palladion S3 spike — Vulkan Video encode (H.265, AV1) behind rhi::VideoEncoder. Placeholder until implemented.
#include "rhi_vk_internal.h"

#include <cstdio>

namespace rhi::vkx {

VideoEncoder* createVideoEncoder(const VideoContext&, const VideoEncoderDesc&) {
    fprintf(stderr, "[vulkan] video encoder not implemented\n");
    return nullptr;
}

} // namespace rhi::vkx
