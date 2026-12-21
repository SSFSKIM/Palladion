// The frame loop's readback sinks (C12 N4, the frame loop plan: the sink section under "Output: the kinds, the fused
// form, the sinks", S2, S7 and M1): the raw sink and the ffmpeg readback sink (FFV1 by default) of sink.h, ported onto
// the loop's sink interface (palladion/render/loop/sink.h). Each reads bytes (ring() == 0): the loop takes the readback
// hold of the position's output root in its segment's hook (Recording::holdReadback, S2) and hands the hold to the
// sink's commit, on the stream's thread, once the position's commit check passed (S7). The sink reads the bytes there,
// outside every hook and every lock of the loop's; the hold goes when commit returns or the position is discarded.
//
// B18's settings are unchanged: the ffmpeg command line is the present sink's (readback_args.h). A sink writes its
// output (the ffmpeg child opens the file) from construction: in a job it is made only once the job's output
// namespace is reserved (S14), and `output` is a path that reservation names.
//
// A failed I/O (the raw consumer refusing a frame, ffmpeg no longer reading or ending with an error, bytes of the wrong
// size or a position out of order) fails the stream by name: failure() says why from then, commit takes nothing more,
// and the loop stops the job with that text (Failure::Sink). The position whose I/O failed stays committed, never
// delivered.
#pragma once

#include "palladion/media/process.h"
#include "palladion/media/video.h"
#include "palladion/render/loop/sink.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace palladion::media {

// The bytes of one frame as an output kind leaves them in Readback memory, tightly packed: sink.h's FrameLayout, for
// sinks without the RHI. RGBA8 is engine.out.rgba8's (sRGB-encoded, 4 x width bytes a row); NV12 is engine.out.nv12's
// (width bytes of luma a row, then interleaved CbCr rows).
enum class ByteLayout : uint8_t { Rgba8, Nv12 };
uint64_t frameBytes(const VideoFormat&, ByteLayout);

struct LoopRawSinkOptions {
    VideoFormat format;
    ByteLayout layout = ByteLayout::Rgba8;
    // Called with each committed position's bytes, in position order, on the stream's thread; the span is valid during
    // the call. False is a failed I/O: the stream fails by name.
    std::function<bool(uint32_t position, std::span<const uint8_t> bytes)> deliver;
};
// Frames to a callback, for tests and bit-identity checks (sink.h's createRawSink on the loop).
std::shared_ptr<render::loop::Sink> createLoopRawSink(const LoopRawSinkOptions&, std::string* error = nullptr);

struct LoopReadbackSinkOptions {
    VideoFormat format;
    std::string output;  // the file ffmpeg writes
    std::string ffmpeg = pinnedTool("ffmpeg");
    ByteLayout layout = ByteLayout::Rgba8;
    // The ffmpeg encoder and its options; empty: FFV1 (lossless; Matroska), bgra from RGBA8 and yuv420p from NV12.
    std::vector<std::string> codecArgs;
};
// Frames to the ffmpeg binary over a pipe (sink.h's createReadbackSink on the loop). Null, with the reason in *error,
// when the format is refused or ffmpeg cannot be started.
std::shared_ptr<render::loop::Sink> createLoopReadbackSink(const LoopReadbackSinkOptions&, std::string* error = nullptr);

}  // namespace palladion::media
