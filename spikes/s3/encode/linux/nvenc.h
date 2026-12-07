// Palladion S3 spike — NVENC through CUDA, with Vulkan memory and the Vulkan timeline imported into CUDA.
// Loaded at run time (FFmpeg's nv-codec-headers: libcuda.so.1, libnvidia-encode.so.1). Linux: synchronous mode only
// (NVENC programming guide 13.0, section 6.2), so output is collected with a blocking lock, one frame at a time in order.
#pragma once
#include "rhi/rhi.h"

#include <cstdint>
#include <string>
#include <vector>

namespace enc {

enum class InputFormat { NV12, ABGR };   // ABGR = bytes R,G,B,A (NVENC converts to Y'CbCr itself, on CUDA)

struct NvencConfig {
    rhi::VideoCodec codec = rhi::VideoCodec::HEVC;
    uint32_t width = 0, height = 0, fps = 60, gop = 60, qp = 22;
    uint32_t preset = 1;           // P1..P7
    InputFormat format = InputFormat::NV12;
    uint32_t slots = 4;            // bitstream buffers: frames in flight
    // true: NVENC's input and output are ordered on our own CUDA stream (NvEncSetIOCudaStreams), where the timeline
    // wait is queued; false: the wait is queued on the default stream, which NvEncMapInputResource orders against.
    bool ioStream = true;
    uint32_t split = 0;            // NV_ENC_SPLIT_ENCODE_MODE: 0 auto, 1 forced, 2-4 strips, 15 off
};

class Nvenc {
public:
    ~Nvenc();
    // Opens the CUDA device whose UUID matches, a CUDA context and an encode session.
    bool open(const uint8_t deviceUUID[16], const NvencConfig&);
    // Makes this session's CUDA context current on the calling thread (every thread that calls in must do this once).
    void bindThread();

    // Vulkan -> CUDA. importBuffer consumes the fd.
    bool importBuffer(const rhi::ExportedMemory&, uint64_t* devicePtr);
    bool importTimeline(int fd);
    void* registerDevicePtr(uint64_t devicePtr, uint32_t pitch);   // NVENC registered resource for the configured format

    // System-memory input (readback path): an NVENC-allocated input buffer, filled through lock/unlock.
    void* createHostInput();
    bool fillHostInput(void* input, const uint8_t* src, uint32_t srcPitch);

    // Queues the encode of one frame into bitstream slot `slot`.
    //   registered: from registerDevicePtr; waitValue > 0 makes the CUDA input stream wait for the Vulkan timeline to
    //   reach it first (GPU-side), 0 = no wait (the caller has synchronised, or deliberately not).
    bool encodeRegistered(void* registered, uint32_t pitch, uint64_t waitValue, uint32_t slot, uint64_t frame);
    bool encodeHost(void* input, uint32_t slot, uint64_t frame);
    // Blocks until slot's frame is encoded, appends its bitstream to out, and unmaps its input. Frames in queue order.
    bool receive(uint32_t slot, std::vector<uint8_t>& out, bool* keyFrame = nullptr);
    bool finish();   // end of stream

    std::string describe() const;
    uint32_t engines = 0;

private:
    struct Impl;
    Impl* p_ = nullptr;
};

// NVML sampling of PCIe traffic and encoder utilisation while a run is timed.
class GpuMonitor {
public:
    bool start(uint32_t periodMs = 20);
    void stop();
    double pcieTxMBps = 0, pcieRxMBps = 0;   // device -> host, host -> device, mean over the samples
    double encoderUtil = 0, gpuUtil = 0;     // percent, mean
    uint32_t samples = 0;
private:
    struct Impl;
    Impl* p_ = nullptr;
};

} // namespace enc
