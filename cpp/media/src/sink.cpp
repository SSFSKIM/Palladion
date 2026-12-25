#include "palladion/media/sink.h"

#include <algorithm>
#include <cstdio>
#include <string>

#include "quantizer.h"

namespace palladion::media {

#ifdef __APPLE__
std::unique_ptr<FrameSink> createVtSink(rhi::Device&, const HardwareSinkOptions&, std::string* error);
#endif
#ifdef PALLADION_MEDIA_NVENC
std::unique_ptr<FrameSink> createNvencSink(rhi::Device&, const HardwareSinkOptions&, std::string* error);
#endif

std::string checkFinalTarget(const rhi::Texture& t, const VideoFormat& f, bool copySource) {
    const rhi::TextureDesc& d = t.desc;
    std::string why;
    if (d.format != rhi::Format::RGBA8Unorm)
        why = std::string("its format is ") + rhi::formatInfo(d.format).name + ", and a sink accepts RGBA8Unorm";
    else if (d.sampleCount != 1 || d.mipLevels != 1 || d.arrayLayers != 1 || d.dimension != rhi::TextureDimension::D2)
        why = "it is not one single-sample 2D image";
    else if (!(d.usage & rhi::kTexSampled))
        why = "it lacks kTexSampled";
    else if (copySource && !(d.usage & rhi::kTexCopySrc))
        why = "it lacks kTexCopySrc, which a raw sink of RGBA8 frames copies from";
    else if (d.width != f.width || d.height != f.height)
        why = "it is " + std::to_string(d.width) + "x" + std::to_string(d.height) + " and the sink's frames are " +
              std::to_string(f.width) + "x" + std::to_string(f.height);
    return why.empty() ? why : std::string("final target '") + d.label + "' refused: " + why;
}

std::string streamSettings(rhi::Backend backend, const HardwareSinkOptions& o) {
    char b[160];
    const uint32_t gop = o.keyframeInterval ? o.keyframeInterval : std::max(1u, 2 * o.format.rate.num / o.format.rate.den);
    if (backend == rhi::Backend::Metal)
        std::snprintf(b, sizeof b, "hevc videotoolbox quality=%.6g keyframes=%u rate=%s", o.quality, gop, o.format.rate.str().c_str());
    else {
        const Quantizer q = quantizer(o.qp, o.format);
        std::snprintf(b, sizeof b, "hevc nvenc%s qp=%u%s keyframes=%u rate=%s", o.format.bits == 10 ? " main10 left" : "", q.qp,
                      q.chroma ? (" chroma=" + std::to_string(q.chroma)).c_str() : "", gop, o.format.rate.str().c_str());
    }
    return b;
}

std::string streamSettings(const ReadbackSinkOptions& o) {
    std::string s = o.codecArgs.empty() ? "ffv1" : "";
    for (const std::string& a : o.codecArgs) s += (s.empty() ? "" : " ") + a;
    return s + (o.layout == FrameLayout::Rgba8 ? " rgba8" : " nv12") + " rate=" + o.format.rate.str();
}

std::unique_ptr<FrameSink> createHardwareSink(rhi::Device& dev, const HardwareSinkOptions& o, std::string* error) {
    if (std::string why = dev.caps().backend == rhi::Backend::Vulkan ? validate(o.format) : validateEightBits(o.format);
        !why.empty()) {
        if (error) *error = why;
        return nullptr;
    }
#ifdef __APPLE__
    if (dev.caps().backend == rhi::Backend::Metal) return createVtSink(dev, o, error);
#endif
#ifdef PALLADION_MEDIA_NVENC
    if (dev.caps().backend == rhi::Backend::Vulkan && dev.caps().externalMemory) return createNvencSink(dev, o, error);
#endif
    if (error) *error = std::string("no hardware encoder for this device (") + rhi::backendName(dev.caps().backend) +
                        ": VideoToolbox needs Metal, NVENC a Vulkan device that exports memory on Linux)";
    return nullptr;
}

}  // namespace palladion::media
