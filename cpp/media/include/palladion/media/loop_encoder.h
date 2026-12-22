// The frame loop's hardware encoder sink (C12 N4, the frame loop plan's M4; palladion/render/loop/sink.h): frames go
// from the GPU to the encoder's file with no copy through the CPU. NVENC through CUDA on Linux, VideoToolbox on macOS.
//
// Two objects, because opening an encoder costs more than a short chunk takes to render (NVENC: 0.22 s to open and
// 0.09 s to close on an L4) and because a job's sink ends with its job:
//   LoopEncoder   the encoder's settings, its ring of surfaces and NVENC's session. It outlives jobs and serves one sink
//                 at a time. VideoToolbox restarts no session, so there each sink has its own.
//   its sink      one job's stream into one file, made with createLoopEncoderSink.
//
// Who does what: the loop renders into a ring surface in the encoder's own form (engine.out.surface: on Vulkan
// loop.nv12-linear.v1, on Metal loop.nv12-surface.v1's two planes over an IOSurface) and gives it once the frame completed and was judged, so when commit() comes the encoder may read
// at once and nothing waits on the GPU. commit() queues the picture and returns. A thread of the encoder's collects the
// bitstreams in order, releases each one's surface once the encoder has let go of it (NVENC: the bitstream returned and the
// input unmapped; VideoToolbox: the picture out and its IOSurface in nobody's use), wakes the ring and writes the bitstream
// to the muxer: a slow encoder holds the ring, which is what slows the loop. A commit waits only where the encoder takes no
// more pictures.
//
// A run of equal frames comes as one commit with its length. It is encoded once, and its repeats are pictures the writer
// constructs (hevc_repeats.h): they take no surface and no encoder time.
//
// The ring must hold the job's window and what the encoder keeps beside it: with fewer surfaces the ring, not the
// encoder, bounds the loop.
#pragma once

#include "palladion/media/process.h"
#include "palladion/media/video.h"
#include "palladion/render/loop/sink.h"

#include <cstdint>
#include <memory>
#include <string>

namespace palladion::gpu {
class Device;
}

namespace palladion::media {

struct LoopEncoderOptions {
    VideoFormat format;
    // Frames between key frames (0: two seconds), counted as shown. A run is one encoded picture, so a key frame waits for
    // the first one that starts at least this far from the last.
    uint32_t keyframeInterval = 0;
    // sink.h's HardwareSinkOptions (B18), each encoder's own scale:
    double quality = 0.9;           // VideoToolbox's kVTCompressionPropertyKey_Quality, in speed-priority mode
    uint32_t qp = 20;               // NVENC's constant QP, at preset P1
    uint32_t ring = 16;             // surfaces
    // Off: every frame of a run is encoded, one after another from the run's one surface, which is slow for a long run.
    bool repeats = true;
};

class LoopEncoder {
public:
    virtual ~LoopEncoder() = default;  // after every sink of it, and before the device
    virtual const VideoFormat& format() const = 0;
    virtual uint32_t ring() const = 0;
};
// Null, with the reason in *error, where the device or the host has no encoder for the loop.
std::shared_ptr<LoopEncoder> createLoopEncoder(gpu::Device&, const LoopEncoderOptions&, std::string* error = nullptr);

// What a sink did, from finish() on.
struct LoopEncoderStats {
    uint64_t frames = 0;          // pictures written, repeats included
    uint64_t coded = 0;           // of them, the encoder's own
    std::string repeatsRefused;   // why the writer takes none of this session's streams: every frame was encoded instead
    uint64_t bitstreamBytes = 0;
    uint64_t submitNs = 0;        // in commit(): handing pictures to the encoder
    uint64_t submitCpuNs = 0;     // of it, that thread on a CPU
    uint64_t waitNs = 0;          // the collecting thread, waiting for the encoder
    uint64_t writeNs = 0;         // the collecting thread, writing to the muxer (its back-pressure included)
    uint64_t collectCpuNs = 0;    // the collecting thread on a CPU, over its life
    uint32_t mostQueued = 0;      // pictures the encoder held at once
};

class LoopEncoderSink : public render::loop::Sink {
public:
    virtual LoopEncoderStats stats() const = 0;
};

struct LoopEncoderSinkOptions {
    std::string output;                         // the MP4 file written (HEVC Main, 8-bit, 4:2:0, kVideoTags)
    std::string ffmpeg = pinnedTool("ffmpeg");  // the pinned binary, run as the muxer
};
// The stream starts with a key frame and refers to nothing before it. Null, with the reason in *error, when the encoder
// serves another sink, NVENC itself failed in an earlier stream or VideoToolbox never let go of a surface in one (the
// encoder is then to be made anew), or ffmpeg cannot be started. A job that was stopped, or a file that could not be written, leaves the encoder usable.
std::shared_ptr<LoopEncoderSink> createLoopEncoderSink(std::shared_ptr<LoopEncoder>, const LoopEncoderSinkOptions&,
                                                       std::string* error = nullptr);

}  // namespace palladion::media
