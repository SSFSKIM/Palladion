// The RHI conformance battery (gate K2.a): one process runs every case on one backend's device, under validation,
// and requires zero backend errors. Frames go to <out>/<backend>/frames/<case>.png, for the cross-backend comparison
// (pld-compare dir), and a manifest (adapter, driver, GPU time per case, observed controls) to
// <out>/<backend>/manifest.json.
//
//   pld_rhi_battery --backend metal|vulkan [--out DIR] [--no-validation | --api-validation-only] [--spirv-cross]
//                   [gtest flags]
// (--spirv-cross: Metal with every module through SPIRV-Cross, root I6's fallback route; out under metal-spirv-cross/.
//  --api-validation-only: Metal under the debug layer without shader validation, which the pipeline cache's case needs)
//
// Without a device the cases skip, unless PALLADION_REQUIRE_GPU=1.
#pragma once

#include "palladion/rhi/rhi.h"
#include "palladion/rhi/shader.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace battery {

using namespace palladion::rhi;

Device* device();  // null when the backend has no device here
bool validating();  // the run's devices are validated (and so are the cases' own Vulkan devices)
void recordConsumerErrors(uint32_t);  // a case's own device's validation errors, counted into the run's
// Another device of the run's backend, with the run's validation and these options (sync mode, copy queue; with an
// error sink, its errors go there instead of stderr). Without the copy queue when the run has none (copyQueueWanted).
std::unique_ptr<Device> makeDevice(DeviceOptions);
// The run's devices have the copy queue where the device has one (its default), unless PALLADION_COPY_QUEUE=0: then
// their copy-queue encoders run on the main queue, so the battery runs both ways.
bool copyQueueWanted();
bool requireCopyQueue();  // PALLADION_REQUIRE_COPY_QUEUE=1: the host has one (the L4), so its cases must not skip
                          // (unless the run has none: copyQueueWanted)

// Frames and measurements for the manifest.
void recordGpuTime(const std::string& name, uint64_t ns);
void recordFrame(const std::string& name, uint32_t width, uint32_t height, const uint8_t* rgba8, size_t rowBytes);
void recordObservation(const std::string& key, const std::string& value);

// Every positive case: a device, and no error added by the case.
class Case : public ::testing::Test {
protected:
    void SetUp() override;
    void TearDown() override;
    ~Case() override;
    Device& dev() { return *dev_; }

    // Created objects are destroyed when the case ends.
    Buffer* buffer(uint64_t size, uint32_t usage, const char* label, const void* init = nullptr);
    Texture* texture(const TextureDesc&);
    BindGroupLayout* layout(const ShaderSource&, uint32_t group);
    // A layout for every group of the module: what a pipeline over any of its entry points takes, since an entry
    // point's Metal code declares every group of its module (ShaderEntryPoint::declaredGroups).
    std::vector<BindGroupLayout*> layouts(const ShaderSource&);
    BindGroup* group(BindGroupLayout*, std::initializer_list<BindGroupEntry>, const char* label);
    BindGroup* group(BindGroupLayout*, std::span<const BindGroupEntry>, const char* label);
    Texture* view(Texture*, const TextureViewDesc&);  // destroyed before its texture
    ShaderModule* module(const ShaderSource&);
    RenderPipeline* pipeline(const RenderPipelineDesc&);
    ComputePipeline* pipeline(const ComputePipelineDesc&);
    Sampler* sampler(const SamplerDesc& = {});
    // Submits, waits, and records the GPU time between the encoder's first and last timestamps under `name` (on the
    // run's device only).
    SubmitSerial submitTimed(CommandEncoder*, const std::string& name, uint32_t firstTimestamp);
    // FD7's identity reference: runs `body` on the run's device, then on a device of its own in oracle mode (dev() and
    // the helpers above then use it, and its objects are destroyed with it), and expects the same bytes from both and
    // no error from the oracle's device.
    void identicalUnderOracle(const std::function<void(std::vector<uint8_t>& out)>& body);
    bool onRunDevice() const { return dev_ == device(); }
    template <class T>
    const T* read(Buffer* b) {
        return static_cast<const T*>(dev_->mapRead(b));
    }

private:
    Device* dev_ = nullptr;
    uint32_t errorsBefore_ = 0;
    std::vector<std::function<void()>> cleanup_;
};

// Errors of a deliberately wrong call, on its own device: the messages it reported.
struct NegativeDevice {
    // Declared before the device, so it outlives it: the device's destructor can still report (a drain that times out).
    std::vector<std::string> messages;
    std::unique_ptr<Device> dev;
    bool create();
};

inline ColorTargetState colorTarget(Format f) {
    ColorTargetState c;
    c.format = f;
    return c;
}
BindGroupEntry bindBuffer(uint32_t binding, Buffer*);
BindGroupEntry bindTexture(uint32_t binding, Texture*);
BindGroupEntry bindSampler(uint32_t binding, Sampler*);

float halfToFloat(uint16_t);
// The PNG of an 8-bit RGBA image (stored, uncompressed).
std::vector<uint8_t> encodePng(uint32_t width, uint32_t height, const uint8_t* rgba8, size_t rowBytes);

}  // namespace battery
