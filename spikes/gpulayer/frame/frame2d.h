// Today's 2D frame path on the GPU layer (spike B): a 2D-only frame of one shutter step, from production's strip buffer
// (tier0::StripBuilder, unchanged) to an RGBA8 frame (or NV12, the fusion chain of the design's 4.12) in Readback memory.
//
// Per frame: the resolve (production's Tier-0 kernels ported to the layer's binding: frame/shaders/resolve.slang; two
// dispatches, the simple then the complex wide tiles, production's group counts and 65535 split) writes Y5 into a
// FrameLocal region; the composite (production's composite_2d, COMPOSITE_ONE) writes the RGBA8 target; a copy delivers
// it to Readback memory. Words, paints and uniforms are packed exactly as GpuResolve::record packs them (same order and
// bases), the composite's uniforms exactly as FrameRenderer::write_uniforms writes them for one step. An empty overlay
// (no step draws) records no resolve and composites with overlay.x = 0, as production does.
//
// Every execution-model change is a switch (Frame2DOptions), so each is measured apart:
//   fused      one pass, no Y5 (frame/shaders/fused2d.slang); frames with an empty overlay take the composite
//   target     an rgba8unorm storage texture copied to Readback rows of 256-byte pitch; or RGBA8 codes, one word a
//              pixel (the _buf kernels), in a Scratch region then copied, or straight into a Readback region
//   upload     words and paints written straight into Stream memory (one CPU copy: the strips into mapped memory); or
//              today's copies: packed into a vector, copied into Stream, then a GPU copy into a FrameLocal Scratch region
//   binding    root pointers in the pushed block; or today's bind groups (legacy::Binder) running production's own
//              modules (tier0_resolve, composite_2d_one: their SPIR-V, MSL and group layouts), a group per dispatch
//   output     RGBA8, or NV12 (the fusion chain): unfused = resolve, composite into a sampled texture, production's
//              conversion (convert.slang's csBuffer, ported) into NV12; fused = one dispatch (fused_nv12.slang)
// Frames are recorded phase by phase over a pack (Recording below), so each derived barrier is paid once per pack.
#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/gpu/legacy.h"
#include "palladion/render/tier0/strips.h"

namespace pgl {

namespace gpu = palladion::gpu;
namespace t0 = palladion::render::tier0;

enum class Target : uint8_t { Texture, Buffer, BufferReadback };
enum class Upload : uint8_t { Direct, Copy };
enum class Binding : uint8_t { Root, Groups };
enum class Output : uint8_t { Rgba8, Nv12 };

struct Frame2DOptions {
    bool fused = false;
    Target target = Target::Texture;
    Upload upload = Upload::Direct;
    Binding binding = Binding::Root;
    Output output = Output::Rgba8;
    bool nv12Table = false;  // fused NV12: texels from the device's measured unorm table, not code / 255.0
    // A package paint (design 4.12; frame/shaders/paint*.slang): paints whose index % paintEvery == 0 take kind 0x80
    // (the test paint Grain) in the uploaded paints. Form 1: the package kernel paint_product writes a frame-sized
    // RGBA16Float product the resolve reads; form 2: the resolve specialised over the paint, its parameters in memory.
    int paintForm = 0;
    uint32_t paintEvery = 1;
    bool noContract = false;  // every kernel's _nc variant: contraction pinned off (pgl_shaderc --no-contract)
};
// The wall time of createComputePipeline for one entry point of a frame shader module (the harness's
// --pipeline-times: the build-time cost of a specialised kernel), the pipeline destroyed after.
double createPipelineMs(gpu::Device&, const std::string& module, const char* entry, uint32_t threadsX, uint32_t threadsY);

// Empty when the combination runs, else why not (legacy groups exist only for production's modules: the unfused
// texture-target RGBA8 path; NV12 reads a texture target; BufferReadback is a buffer target).
std::string unsupported(const Frame2DOptions&);
std::string describe(const Frame2DOptions&);

// tier0_resolve_common.slang's Uniforms (gpu_resolve.cpp's StepUniforms).
struct StepUniforms {
    uint32_t tiles_x, wide_w, width, height;
    uint32_t tile_base, cmd_base, data_base, paint_base;
    uint32_t simple_base, simple_n, complex_base, complex_n;
    uint32_t sample_bits, out_base, pad0, pad1;
};
static_assert(sizeof(StepUniforms) == 64);
// composite_common.slang's CompositeUniforms (frame.cpp's).
struct CompositeUniforms {
    uint32_t size[4];
    uint32_t overlay[4];
    float background[4];
    uint32_t view[4];
};
static_assert(sizeof(CompositeUniforms) == 64);
// convert.slang's ConvertUniforms (cpp/media/src/convert.cpp's Rows).
struct ConvertUniforms {
    float yRow[4], cbRow[4], crRow[4];
    uint32_t size[4];
};
static_assert(sizeof(ConvertUniforms) == 64);
// convert.cpp's rows() for kVideoTags at this size and pitch.
ConvertUniforms convertRows(uint32_t width, uint32_t height, uint32_t pitch);

// The serial a list gets at submission, set by the submitting thread, read by the thread that recorded the list.
struct Ticket {
    void set(gpu::SubmitSerial s) {
        std::lock_guard<std::mutex> g(m_);
        serial_ = s;
        cv_.notify_all();
    }
    gpu::SubmitSerial get() {  // blocks until set
        std::unique_lock<std::mutex> l(m_);
        cv_.wait(l, [&] { return serial_ != 0; });
        return serial_;
    }
    gpu::SubmitSerial peek() {
        std::lock_guard<std::mutex> g(m_);
        return serial_;
    }

private:
    std::mutex m_;
    std::condition_variable cv_;
    gpu::SubmitSerial serial_ = 0;
};

// A ring over a Stream arena for one recording thread, closed by a Ticket rather than a serial: with one thread
// submitting, the thread that records a list learns its serial only after the submitter took it, so gpu::StreamRing's
// close(serial) would make it wait for the submitter between lists. Bytes are handed out again once the ticket's
// submission completed (alloc waits for the ticket, then settles, only when the ring is full).
class TicketRing {
public:
    TicketRing(gpu::Device& d, gpu::Arena* a) : dev_(d), arena_(a) {}
    gpu::StreamAlloc alloc(uint64_t size, uint64_t align = 256);
    void close(std::shared_ptr<Ticket> t);
    gpu::Arena* arena() const { return arena_; }
    uint64_t waits() const { return waits_; }

private:
    struct Span {
        uint64_t begin, end;
        std::shared_ptr<Ticket> ticket;
    };
    void retire(bool block, uint64_t need);
    gpu::Device& dev_;
    gpu::Arena* arena_;
    uint64_t head_ = 0, tail_ = 0, open_ = 0;
    std::deque<Span> spans_;
    uint64_t waits_ = 0;
};

// The memory of one frame in flight: FrameLocal, reused frame after frame (gpu::FrameSlot), and, under Upload::Copy,
// the Scratch regions the uploads are copied into (grown as frames need, once the slot's last frame completed).
class Slot {
public:
    Slot(gpu::Device&, uint32_t width, uint32_t height, const Frame2DOptions&);
    ~Slot();
    Slot(const Slot&) = delete;
    Slot& operator=(const Slot&) = delete;
    void acquire();  // before each frame records into the slot (gpu.h: FrameSlot::acquire marks its contents dead)
    void used(gpu::SubmitSerial s) { fs_.used(s); }
    void ensureUploads(uint64_t wordsBytes, uint64_t paintsBytes);
    // The frame's bytes once its submission completed: RGBA8 rows of `pitch` bytes (RGBA8), or NV12 (pitch = width).
    const uint8_t* bytes() const;
    uint32_t pitch() const { return pitch_; }
    uint64_t byteSize() const;
    bool complete() const { return complete_; }  // every region and texture the options need was created

    gpu::Region* y5 = nullptr;          // W x H x 16 (not under fused RGBA8)
    gpu::Texture* texture = nullptr;    // the rgba8unorm target (Target::Texture; NV12's unfused composite)
    gpu::Region* targetBuf = nullptr;   // Target::Buffer: Scratch; Target::BufferReadback: the readback region itself
    gpu::Region* readback = nullptr;    // where the frame is read (RGBA8 rows, or NV12)
    gpu::Texture* product = nullptr;    // package paint form 1: the paint's product, RGBA16Float
    gpu::Region* upWords = nullptr;     // Upload::Copy
    gpu::Region* upPaints = nullptr;

private:
    gpu::Device& dev_;
    gpu::FrameSlot fs_;
    gpu::Arena* upArena_ = nullptr;
    uint64_t upWordsCap_ = 0, upPaintsCap_ = 0;
    uint32_t width_, height_, pitch_;
    Output output_;
    bool complete_ = false;
};

// One frame's packed work (Frame2D::pack), recorded later phase by phase.
struct FrameJob {
    uint32_t index = 0;  // the frame's position in the run's frame list
    Slot* slot = nullptr;
    bool drawn = false;  // a step draws: else no resolve, overlay.x = 0
    StepUniforms su{};
    CompositeUniforms cu{};
    uint32_t simpleGroups = 0, complexGroups = 0;  // production's counts (before the 65535 split)
    gpu::StreamAlloc words, paints, legacyU;  // in the recording thread's ring
    uint64_t wordsBytes = 0, paintsBytes = 0;
    float background[4] = {0, 0, 0, 0};
};

// The pipelines of one device and option set, and the frame's CPU and recording steps. Thread-safe: every method but
// the constructor may be called from several recording threads at once (each with its own ring and slots).
class Frame2D {
public:
    Frame2D(gpu::Device&, uint32_t width, uint32_t height, const Frame2DOptions&);
    ~Frame2D();
    const Frame2DOptions& options() const { return opt_; }
    uint32_t width() const { return width_; }
    uint32_t height() const { return height_; }
    std::unique_ptr<Slot> makeSlot() { return std::make_unique<Slot>(dev_, width_, height_, opt_); }
    // Bytes of device memory one slot takes (for the harness's budget).
    uint64_t slotBytes() const;

    // CPU: the strip buffer (one step) and the frame's background (display-linear, half-representable) into `job`:
    // words and paints into `ring` (directly, or through `host` under Upload::Copy), the uniforms. The job's slot
    // must have been acquired.
    void pack(const t0::StripBuffer& sb, const std::array<float, 3>& background, uint32_t viewId, TicketRing& ring,
              std::vector<uint32_t>& host, std::vector<t0::Paint>& hostPaints, FrameJob& job);

    // Recording, phase by phase over a pack of frames (each one pass per frame). `extra`: uses appended to the
    // first pass this call records (the harness's --serialize token), returned true once used.
    // `extra` is appended to the uses of the first pass a call records, then cleared (the harness's --serialize token).
    // record() is every phase in order: uploads, paint products, resolves (or fused), composites, conversions, copies.
    void record(gpu::CommandList&, std::span<FrameJob* const>, std::vector<gpu::Use>& extra);
    void recordUploads(gpu::CommandList&, std::span<FrameJob* const>);
    void recordPaints(gpu::CommandList&, std::span<FrameJob* const>, std::vector<gpu::Use>& extra);
    void recordResolves(gpu::CommandList&, std::span<FrameJob* const>, std::vector<gpu::Use>& extra);
    void recordComposites(gpu::CommandList&, std::span<FrameJob* const>, std::vector<gpu::Use>& extra);
    void recordConverts(gpu::CommandList&, std::span<FrameJob* const>, std::vector<gpu::Use>& extra);
    void recordCopies(gpu::CommandList&, std::span<FrameJob* const>);
    // What a frame's list wrote (for the --serialize end pass's declaration).
    void written(const FrameJob&, std::vector<gpu::Use>& out) const;
    // The --serialize end pass: a one-thread dispatch writing `token`, declaring `uses` (the token's write first).
    void recordTouch(gpu::CommandList&, std::span<const gpu::Use> uses, uint32_t value);

    // The fused NV12's texel table, measured on the device at construction when options().nv12Table (else code/255 on
    // the CPU, for the report), and whether it equals float(code) / 255.0f on the CPU for every code.
    const std::array<float, 256>& unormTable() const { return table_; }
    bool unormTableIsCpuDivision() const { return tableIsDivision_; }

private:
    struct Impl;
    gpu::Device& dev_;
    uint32_t width_, height_;
    Frame2DOptions opt_;
    std::unique_ptr<Impl> impl_;
    std::array<float, 256> table_{};
    bool tableIsDivision_ = true;
};

}  // namespace pgl
