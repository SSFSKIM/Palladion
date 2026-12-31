// The frame loop's hardware encoder sink (C12 N4, the frame loop plan's M4; palladion/render/loop/sink.h): frames go
// from the GPU to the encoder's file with no copy through the CPU. NVENC through CUDA on Linux, VideoToolbox on macOS.
//
// Where the format asks for H.264 it is x264's, on the processor and on macOS alone (cpp/media/src/loop_x264.h): a Mac has one
// hardware encoder, which a flat 2D scene is drawn faster than, and x264 at its fastest codes about three times as fast
// as that. It gives up the hardware's quality for its bytes, and takes the processor's time. The objects, the ring and the
// rules are the same; what is said of HEVC in Annex B is then H.264 in Annex B.
//
// Three objects, because opening costs more than a short chunk takes to render and because a job's sink ends with its job:
//   LoopEncoderHost  what every encoder on a device needs of the host first: CUDA's context, most of the time of opening
//                 (VideoToolbox: a process's first session, about 100 ms). A process that will encode makes one beside its
//                 device and keeps it; an encoder without one makes its own.
//   LoopEncoder   a session and its ring of surfaces. It outlives jobs and serves one sink at a time. Only the ring is
//                 there when createLoopEncoder returns: the session opens on a thread of its own, beside the job's first
//                 frames, and the first commit waits for it. On Linux another thread imports the surfaces into CUDA
//                 meanwhile. VideoToolbox makes the ring itself, so there a session is open once before (about 5 ms);
//                 and it restarts none, so there each sink opens one of its own, on its own thread.
//   its sink      one job's stream into one file, made with createLoopEncoderSink.
//
// Who does what: the loop renders into a ring surface in the encoder's own form (engine.out.surface: on Vulkan
// loop.nv12-linear.v1, on Metal loop.nv12-surface.v1's two planes over an IOSurface) and gives it once the frame completed
// and was judged, so when commit() comes the encoder may read at once and nothing waits on the GPU. commit() queues the picture and returns. A thread of the encoder's collects the
// bitstreams in order, releases each one's surface once the encoder has let go of it (NVENC: the bitstream returned and the
// input unmapped; VideoToolbox: the picture out and its IOSurface in nobody's use), wakes the ring and writes the bitstream
// to the muxer: a slow encoder holds the ring, which is what slows the loop. A commit waits only where the encoder takes no
// more pictures.
//
// A run of equal frames comes as one commit with its length. It is encoded once, and its repeats are pictures the writer
// constructs (hevc_repeats.h): they take no surface and no encoder time.
//
// A file is finished when finish() returns. Destroying the encoder takes about as long as opening it and changes no file,
// so whoever waits for the file is told first.
//
// The ring must hold the job's window and what the encoder keeps beside it: with fewer surfaces the ring, not the
// encoder, bounds the loop.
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

namespace palladion::gpu {
class Device;
}

namespace palladion::media {

class LoopEncoderHost {
public:
    virtual ~LoopEncoderHost() = default;
    virtual std::string opened() = 0;  // waits; empty, or why there is none
    // How many encoders side by side, each on a segment of one video of this format, make it faster than one: 1 where one
    // keeps every engine of the card busy, or where the card does not say. Waits for the host, and the first
    // call opens a session to ask (about 30 ms): a process that keeps a host asks once as it starts.
    virtual uint32_t sessions(const VideoFormat&) = 0;
};
// Returns at once and opens on a thread of its own. Null, with the reason in *error, where the device hands no surface to
// an encoder.
std::shared_ptr<LoopEncoderHost> createLoopEncoderHost(gpu::Device&, std::string* error = nullptr);

struct LoopEncoderOptions {
    // With 10 bits the stream is HEVC Main 10, and its frames come from engine.out.surface10 in place of engine.out.surface.
    VideoFormat format;
    // Frames between key frames (0: two seconds), counted as shown. A run is one encoded picture, so a key frame waits for
    // the first one that starts at least this far from the last.
    uint32_t keyframeInterval = 0;
    // sink.h's HardwareSinkOptions (B18), each encoder's own scale, for 8 bits. What a stream of 10 bits is encoded at is
    // derived from them, and streamSettings says it:
    double quality = 0.9;           // VideoToolbox's kVTCompressionPropertyKey_Quality, in speed-priority mode
    uint32_t qp = 20;               // NVENC's constant QP, at preset P1; and x264's, at "ultrafast"
    uint32_t ring = 16;             // surfaces
    // A frame that shows what the frame before it does is a repeat of its picture and is not encoded: the later ones of a
    // run, and a commit whose rows are those of the commit before (Output::rows).
    // (NVENC in 10 bits encodes one of them more, finer, once the picture has stood for a fifth of a second.)
    // Off: every frame of a run is encoded, one after another from the run's one surface, which is slow for a long run.
    bool repeats = true;
    // Encode only the cells of a picture that changed, cut around what moves in each part of a stream where that is worth
    // it (docs/doperpowers/plans/2026-12-25-c12-n4-cells.md): for a picture of 1,080 lines or more, from commits that say
    // what they show (Output::rows). A stream without them is the whole pictures' with more picture parameter sets. It
    // wants a ring of 32 or more: the choice looks at a quarter of it, up to eight pictures.
    // NVENC only: VideoToolbox encodes whole pictures and says so in cellsRefused.
    bool cells = false;
    std::shared_ptr<LoopEncoderHost> host;  // the device's; null: one of the encoder's own
};

// Where the time of opening went. All zero until opened() returns.
struct LoopEncoderOpening {
    uint64_t surfacesNs = 0;  // the ring's surfaces, inside createLoopEncoder
    uint64_t hostNs = 0;      // on the opening thread: waiting for the host
    uint64_t sessionNs = 0;   // the encoder session
    uint64_t readyNs = 0;     // from createLoopEncoder's start to the end of all of it
};

class LoopEncoder {
public:
    virtual ~LoopEncoder() = default;  // after every sink of it, and before the device
    // Waits until the session is open. Empty, or why it is not: every stream of this encoder then fails with that text.
    virtual std::string opened() = 0;
    virtual bool ready() const = 0;  // whether opened() would answer at once
    // Waits for nothing: a refusal known by now, of the session or of the cells' sessions. Another encoder may be luckier.
    virtual std::string refused() const = 0;
    virtual LoopEncoderOpening opening() const = 0;
    virtual const VideoFormat& format() const = 0;
    virtual uint32_t ring() const = 0;
};
// Null, with the reason in *error, where the device hands no surface to an encoder or the ring's do not fit. What the
// host's encoder refuses is known only at opened(): ask there before choosing between this and another sink. (VideoToolbox
// refuses a session here: no encoder, no ring.)
std::shared_ptr<LoopEncoder> createLoopEncoder(gpu::Device&, const LoopEncoderOptions&, std::string* error = nullptr);

// What a sink did, from finish() on.
struct LoopEncoderStats {
    uint64_t frames = 0;          // pictures written, repeats included
    uint64_t coded = 0;           // of them, the encoder's own
    uint64_t equal = 0;           // commits that were not encoded because they show what the one before does
    std::string repeatsRefused;   // why the writer takes none of this session's streams: every frame was encoded instead
    uint64_t bitstreamBytes = 0;
    uint64_t cpuFrameBytes = 0;   // of pictures, read on the CPU: x264's alone, which codes them there
    uint64_t openWaitNs = 0;      // the first commit, waiting for the encoder to open
    uint64_t submitNs = 0;        // in commit(): handing pictures to the encoder
    uint64_t submitCpuNs = 0;     // of it, that thread on a CPU
    uint64_t slotsNs = 0;         // of it, introducing each surface to the encoder and making bitstream buffers
    uint64_t waitNs = 0;          // the collecting thread, waiting for the encoder
    uint64_t writeNs = 0;         // the collecting thread, writing to the file (the muxer's back-pressure included)
    uint64_t collectCpuNs = 0;    // the collecting thread on a CPU, over its life
    uint32_t mostQueued = 0;      // pictures the encoder held at once
    uint64_t inCells = 0;         // of `coded`, those made of cells
    uint64_t inHalves = 0;        // and those made of the picture's two halves, where no cells were chosen
    uint64_t cells = 0;           // the cells encoded for them
    uint64_t rested = 0;          // of the cells and halves, those encoded once more because they had come to rest
    std::string cellsRefused;     // why the cells' sessions could not be had: from there on the pictures are whole
    uint64_t cellsOpenNs = 0;     // opening those sessions, behind the first one on the encoder's opening thread
    uint64_t cellsWaitNs = 0;     // the commits that needed them, waiting
    uint64_t cellsMoveNs = 0;     // giving each part's cells to the sessions, inside submitNs
};

class LoopEncoderSink : public render::loop::Sink {
public:
    virtual LoopEncoderStats stats() const = 0;
    // One part more, of so many frames, of a sink made with LoopEncoderSinkOptions::growing: from any thread, before the
    // job learns of a position of it (Engine::extend).
    virtual void addPart(uint32_t frames) = 0;
};

// One MP4 file (HEVC Main, 8-bit, or Main 10, 4:2:0, videoTags) from segments of its time, which several sinks write side by side,
// each through an encoder of its own (LoopEncoderHost::sessions says how many pay). The caller cuts wherever it likes, since every sink's stream starts with a key frame and
// refers to nothing before it: the segments' bitstreams joined in order are one stream. The muxer takes them in that
// order as they come. What a later segment writes before its turn waits in memory, as a bitstream.
//
// A segment need not come from a sink: whoever has its bytes from before (HEVC in Annex B, of the same settings) claims,
// writes and ends it here.
class LoopFile {
public:
    // Null, with the reason in *error, when ffmpeg (the pinned binary, run as the muxer) cannot be started, or for PQ.
    static std::shared_ptr<LoopFile> create(const std::string& ffmpeg, const VideoFormat&, const std::string& output,
                                            uint32_t segments, std::string* error = nullptr);
    ~LoopFile();
    LoopFile(const LoopFile&) = delete;
    LoopFile& operator=(const LoopFile&) = delete;

    // Takes a segment for one writer. Empty, or why not: there is none such, it was taken or ended before, or the writer's
    // pictures are not the file's. createLoopEncoderSink does it for its sink.
    std::string claim(uint32_t segment, const VideoFormat&);
    bool finished() const;  // every segment ended well and the file is closed
    std::string failure() const;  // the first one's: a segment's or the muxer's
    uint64_t mostHeldBytes() const;

    // From any thread, one segment's calls in order: bytes of its stream, and its end with its failure, if any. The last
    // end closes the file. False once the muxer reads no more, or for a segment that is not claimed or has ended; one segment's failure stops no
    // other.
    bool write(uint32_t segment, std::vector<uint8_t> bytes);
    bool end(uint32_t segment, const std::string& failure);

private:
    struct Impl;
    explicit LoopFile(std::unique_ptr<Impl>);
    const std::unique_ptr<Impl> impl_;
};

struct LoopEncoderSinkOptions {
    std::string output;                         // the file the sink writes alone ...
    std::string ffmpeg = pinnedTool("ffmpeg");
    std::shared_ptr<LoopFile> file;             // ... or the one it writes `segment` of; neither: `bytes` alone
    uint32_t segment = 0;
    // The job's frames in parts, by their lengths, one after another with no gap between them in the encoder: each decodes
    // alone, from a key frame with the parameter sets, so parts of any jobs of equal streamSettings() join. A run of equal
    // frames across a cut is encoded again after it. A part's bytes can differ a little with what came before it: NVENC's
    // motion search remembers. Empty: one part of any length.
    std::vector<uint32_t> parts;
    // `parts` are the first ones, or none, and addPart() tells of more: the stream ends with its job (StreamSpec::open).
    bool growing = false;
    // The stream's bytes as they are written, a picture at a time with its part, HEVC in Annex B; and each part of `parts`
    // once its last picture was: it is then good, whatever comes after it. Both on the collecting thread. Without `parts`
    // the bytes are good once finish() returned the job's length and failure() is empty.
    std::function<void(uint32_t part, std::span<const uint8_t>)> bytes;
    std::function<void(uint32_t part)> written;
};
// Every option that shapes the stream, the size and the rate left out, as one line: streams of equal settings join. It names
// the encoder too, and changes when what the writer makes of the same pictures does.
std::string streamSettings(const LoopEncoderOptions&);
// The stream starts with a key frame and refers to nothing before it. Null, with the reason in *error, when the encoder
// serves another sink or did not open, NVENC itself failed in an earlier stream or VideoToolbox never let go of a surface
// in one (the encoder is then to be made anew), or ffmpeg cannot be started. A job that was stopped, or a file that could
// not be written, leaves the encoder usable.
std::shared_ptr<LoopEncoderSink> createLoopEncoderSink(std::shared_ptr<LoopEncoder>, const LoopEncoderSinkOptions&,
                                                       std::string* error = nullptr);

}  // namespace palladion::media
