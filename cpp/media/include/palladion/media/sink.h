// FrameSink: where the frame pipeline's finished frames go (C1 FD12; contract Y11, consumer K9).
//
// The renderer owns its frames, its encoders and its frame slots (FD7 rule 2). For each frame, in order, the caller
// calls record() with the frame's final target and an open encoder of the main queue whose commands are ordered after
// the frame's writes to that target: the frame's last encoder, or one begun after the renderer returned the frame
// (FrameRenderer::finish(), frame.h), which is what the one production caller, the daemon's chunk_encode job, does. The
// sink records its own passes into that encoder (on both platforms a GPU conversion into the encoder's 4:2:0 layout)
// and, on the hardware paths, the hand-off (FD7 rule 3). After Device::submit of that encoder the caller passes the
// serial to submitted(). finish() ends the stream. One thread calls record, submitted and finish.
//
// The hand-off contract (FD12, binding; a broken rule corrupts frames and no API reports it):
//  * Metal (VideoToolbox): the conversion writes the two planes of an IOSurface the encoder session's own pixel-buffer
//    pool handed out, through textures imported once per surface and kept. The surface goes to the encoder only after
//    the submission writing it has completed as observed on the CPU (Device::notifyCompleted), and is written again
//    only when the pool hands it out again, which it does once the encoder has let go of it.
//  * Vulkan (NVENC through CUDA): the conversion writes NV12 into a buffer whose memory is exported and imported once
//    into CUDA; the submission ends by handing it off; CUDA waits on the exported completion timeline for that
//    submission's serial before NVENC reads it. The buffer is taken back only after the encoder has returned that
//    frame's bitstream and unmapped its input: the timeline proves the producer finished, not that the encoder did.
//
// What record() accepts as the final target, and nothing else (C1 FD15 fixes this child's frames as 8-bit and
// display-encoded): a single-sample, single-mip 2D RGBA8Unorm texture holding sRGB-encoded values, with kTexSampled
// (and kTexCopySrc for a raw sink of RGBA8 frames), of the sink's format's size. Anything else is refused with the
// reason, so a later target format (10-bit, another layout) is an extension and never a silent misread. The sink only
// reads the target, in the encoder record() was given.
#pragma once

#include "palladion/media/process.h"
#include "palladion/media/video.h"
#include "palladion/rhi/rhi.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace palladion::media {

struct SinkStats {
    uint64_t frames = 0;          // frames delivered to the consumer (encoder or callback)
    uint64_t cpuFrameBytes = 0;   // bytes of frame data the sink read on the CPU (0 on the hardware paths)
    uint64_t bitstreamBytes = 0;  // encoded bytes written (hardware sinks)
    uint64_t surfaces = 0;        // encoder surfaces or buffers the sink imported or exported, each once
    uint64_t surfacesReleased = 0;  // of those, released again because the encoder's pool let go of them
    uint64_t encoderFlushes = 0;    // times the encoder held `depth` frames and was told to finish them
    uint64_t afterFileNs = 0;       // NVENC: what finish() still did once the file was closed, ending its session
};

// Bytes of frame data every sink in this process has read on the CPU, counted where the media library maps a frame
// (the readback sinks' Device::mapRead, the library's one read of frame bytes). The hardware sinks have no such read:
// their surfaces and buffers go to VideoToolbox or CUDA. This counter shows no readback ran beside them; on Vulkan the
// RHI's SyncCounters::hostBarriers is the independent check that no GPU write was made visible to the host.
uint64_t frameBytesReadOnCpu();

class FrameSink {
public:
    virtual ~FrameSink() = default;
    virtual const VideoFormat& format() const = 0;
    // Records the sink's work on the frame's final target into `enc`, an open encoder of Queue::Main ordered after the
    // frame's writes to the target (the frame's last encoder, or one begun after the frame was returned; the opening
    // paragraph). False, with the reason in error(), when it cannot; the frame is then not delivered.
    virtual bool record(rhi::CommandEncoder& enc, rhi::Texture& finalTarget) = 0;
    // The serial Device::submit returned for that encoder. Never blocks unless the sink must wait for its consumer.
    virtual void submitted(rhi::SubmitSerial) = 0;
    // Delivers every frame recorded and submitted, closes the output and releases what the sink holds of the device.
    // False if any frame or the output failed. The sink takes nothing more afterwards. A frame recorded whose
    // submitted() never came is the caller's error, and its result differs by sink: the VideoToolbox and readback
    // sinks drop it, and the NVENC sink fails ("the encoder returned N of N + 1 frames").
    virtual bool finish() = 0;
    virtual SinkStats stats() const = 0;
    virtual std::string error() const = 0;
};

// Why `t` is not a final target a sink accepts for `format` (empty if it is). `copySource`: the sink copies it.
std::string checkFinalTarget(const rhi::Texture& t, const VideoFormat& format, bool copySource = false);

// Test-only faults, each breaking one rule of the hand-off contract on purpose: encode-check's negative controls
// (FD12), which it must catch. Like rhi::SyncMode's controls, never set outside a test. Each shows its fault by program
// order, never by winning a race against GPU work in flight (which a loaded or time-sliced GPU can lose): the
// encoder's read happens before the frame's writes are submitted, or after the next frame's writes have completed.
// HardwareSinkOptions::controlKept runs the same structure with the broken rule kept, which must be right on every
// frame: what tells the two apart is the rule alone.
enum class SinkFault : uint8_t {
    None,
    // Metal: the surface goes to the encoder before its submission completed, in the extreme: as soon as the frame is
    // recorded, before it is submitted, and the encoder is made to read it then (VTCompressionSessionCompleteFrames).
    HandOffBeforeCompletion,
    // Metal: one surface for every frame, taken back once its hand-off completed rather than when the pool hands it
    // out again, and written while the encoder still holds the previous frame (whose encode waits until then).
    ReuseBeforeRelease,
    // Vulkan: NVENC reads the buffer with no wait on the completion timeline, in the extreme: as soon as the frame is
    // recorded, before it is submitted (the bitstream is collected then).
    DropEncoderWait,
    // Vulkan: one buffer for every frame, taken back once the timeline passed rather than when the encoder released
    // it, and written while the encoder still holds the previous frame (whose encode waits until then).
    TakeBackBeforeRelease,
};

// Some of a hardware sink's frames, in a file of their own.
struct StreamPart {
    uint64_t frames = 0;
    std::string output;
};

struct HardwareSinkOptions {
    // With 10 bits, on NVENC alone, the stream is HEVC Main 10 and joins the frame loop's (loop_encoder.h); the pictures in
    // it are the renderer's, of 8 bits.
    VideoFormat format;
    std::string output;               // the MP4 file written (HEVC, 4:2:0, videoTags)
    // In place of `output`: the frames in parts, in order, from one encoder session. Each part is an HEVC elementary
    // stream (Annex B) that decodes alone: it opens with the parameter sets and a key frame no frame before it is
    // needed for. finish() may come at the end of any part, and fails inside one.
    std::vector<StreamPart> parts;
    // Told of each part, by index and in order, once its file is whole and closed: every frame of it was delivered with
    // its GPU work completed. On the thread that collects the bitstream; it must not call into the sink or the device.
    std::function<void(size_t part)> written;
    std::string ffmpeg = pinnedTool("ffmpeg");  // the pinned binary, run as the muxer
    uint32_t keyframeInterval = 0;    // frames between key frames (0: two seconds)
    // VideoToolbox's kVTCompressionPropertyKey_Quality in (0, 1]. The sink has one setting for every session it
    // opens, so the owner's ruling of 2026-12-11 for master encodes, "Fast mode + higher quality", holds for all of
    // them, preview encodes included (the gate's `examples` job and the runner's `--encode` go through the daemon's
    // chunk_encode job and this sink): speed priority on (vt_sink.mm), Quality 0.9, real-time off. NVENC stays at P1 and
    // `qp`.
    double quality = 0.9;
    uint32_t qp = 20;                 // NVENC's constant QP
    // The most frames given to the sink and not yet returned by the encoder; record() waits beyond it, so the
    // encoder's queue and the surfaces behind it stay bounded when the renderer outruns the encoder. It sizes the
    // ring of NVENC's exported buffers, and VideoToolbox's sink takes a surface back once its pool has not handed it
    // out for 4 x depth frames and the encoder has returned its last frame; VideoToolbox gets no frame delay (its
    // hardware encoders refuse one, vt_sink.mm).
    // VideoToolbox's HEVC encoder holds more than 8 frames before it returns one: at 8 it had to be flushed every ten
    // frames or so, a quarter of the mini's 1080p rate; at 16 never (K7's report, at Quality 0.8 without speed
    // priority; at 16 still never with both settings of the ruling above, in the K7.b entry of
    // docs/doperpowers/ledgers/2026-12-05-p1-c1-k7-report.md).
    uint32_t depth = 16;
    SinkFault fault = SinkFault::None;
    // With a fault: its control's structure (one surface or buffer for the reuse controls; every frame read by the
    // encoder, and its output collected, as soon as the sink has it) with the rule kept: each frame goes to the encoder
    // once its submission completed (on Vulkan: behind the timeline wait), and is released before it is written again.
    bool controlKept = false;
    // Test-only, VideoToolbox: for each frame, the frame its surface last held when it was handed out (-1: a surface
    // new to the sink), so encode-check knows what the early hand-off's read must show.
    std::vector<int64_t>* surfaceHistory = nullptr;
};
// Every option that shapes the stream createHardwareSink makes on `backend`, the frame size left out, as one line: what a
// chunk's key names its encoding by (media/chunks.h). What is fixed in the code is not there: another build of it is
// another render epoch.
std::string streamSettings(rhi::Backend backend, const HardwareSinkOptions&);
// HEVC in MP4 through the platform's hardware encoder, zero-copy: VideoToolbox on a Metal device, NVENC through CUDA on
// a Vulkan device with external memory. Null, with the reason in *error, where the device or host has neither.
std::unique_ptr<FrameSink> createHardwareSink(rhi::Device&, const HardwareSinkOptions&, std::string* error = nullptr);

// The layout a readback delivers.
enum class FrameLayout : uint8_t {
    Nv12,   // the GPU conversion's NV12, tightly packed (width bytes a row)
    Rgba8,  // the final target's texels as stored, tightly packed (4 x width bytes a row)
};

struct ReadbackSinkOptions {
    VideoFormat format;
    std::string output;               // the file written by ffmpeg
    std::string ffmpeg = pinnedTool("ffmpeg");
    // The layout read back and given to ffmpeg: the GPU's NV12 (tagged with videoTags), or the target's RGBA8.
    FrameLayout layout = FrameLayout::Nv12;
    // The ffmpeg encoder and its options for the frames read back; empty: FFV1 (lossless; output in Matroska), in
    // yuv420p for NV12 and in bgra for RGBA8, each a repacking ffmpeg does bit-exactly.
    std::vector<std::string> codecArgs;
    uint32_t buffers = 4;             // readback buffers in rotation (more than the frames in flight)
};
std::string streamSettings(const ReadbackSinkOptions&);
// Frames read back and fed to the ffmpeg binary over a pipe: FFV1, the lossless path, by default.
std::unique_ptr<FrameSink> createReadbackSink(rhi::Device&, const ReadbackSinkOptions&, std::string* error = nullptr);

struct RawSinkOptions {
    VideoFormat format;
    FrameLayout layout = FrameLayout::Nv12;
    // Called with each frame's bytes, in frame order, on the recording thread; the span is valid during the call.
    std::function<void(uint64_t frame, std::span<const uint8_t> bytes)> deliver;
    uint32_t buffers = 4;
};
// Frames read back for tests (the sources encode-check compares decoded frames with) and for bit-identity checks.
std::unique_ptr<FrameSink> createRawSink(rhi::Device&, const RawSinkOptions&, std::string* error = nullptr);

}  // namespace palladion::media
