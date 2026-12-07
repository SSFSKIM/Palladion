#include "palladion/media/sink.h"

namespace palladion::media {

#ifdef __APPLE__
std::unique_ptr<FrameSink> createVtSink(rhi::Device&, const HardwareSinkOptions&, std::string* error);
#endif
#ifdef PALLADION_MEDIA_NVENC
std::unique_ptr<FrameSink> createNvencSink(rhi::Device&, const HardwareSinkOptions&, std::string* error);
#endif

std::unique_ptr<FrameSink> createHardwareSink(rhi::Device& dev, const HardwareSinkOptions& o, std::string* error) {
    if (std::string why = validate(o.format); !why.empty()) {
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
