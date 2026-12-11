// Palladion GPU layer: the interface below the closed ScenePackage, shaped from Metal 4 and Vulkan 1.4 as they are
// (spike B of the architecture revision, 2026-12-10). A proposal and a prototype: nothing on main is written against
// it. It replaces the nouns of cpp/rhi (palladion/rhi/rhi.h) and keeps that header's three binding rules, which do not
// depend on the interface's shape:
//
//  1. A pass declares what it touches, and synchronisation is derived from the declarations: nothing here names a
//     barrier, fence, event, layout or hazard. With a root pointer and a global texture table, what a shader touches is
//     no longer visible in what is bound (cpp/rhi checked declarations against bind groups), so three rules of
//     ownership replace that check (the design's 4.6):
//     - Ownership decides cross-frame hazards. Resident memory is written once (by the CPU into a mapped Resident arena,
//       or by GPU work that is then published, Device::publish) and read-only after; it is freed only after its last
//       reader's serial. Frame-local memory (FrameSlot) belongs to one frame and is recycled only after that frame's
//       submission completed. So no hazard between frames exists, by construction, and no frame needs a barrier
//       against another.
//     - In-frame barriers are derived per frame template (FrameTemplate: the pass graph of one shape of frame), once,
//       and stamped onto every frame of that shape; a pack of frames of one template is recorded phase by phase, with
//       each stamped barrier once per phase. The tests prove a template's barriers against SyncMode::Oracle and the
//       mutations, so a template's proof covers every frame recorded from it.
//     - A GPU address is handed out only by the declaration that names its use (FramePack::address); Region keeps its
//       (arena, offset) and gives the CPU its bytes, never the GPU its address.
//     Lists recorded outside a template (CommandList::beginCompute with a PassDesc: setup, uploads, tests) are derived
//     per list and joined to earlier work at submit (src/common/sync.h); that path is the general fallback, not the
//     frame path.
//  2. Device::submit returns a serial and never blocks (except under SyncMode::Oracle, a test mode). Completion is
//     per serial (completed, wait, settle, notifyCompleted); a submission that failed on the GPU is never taken for one
//     that completed: wait throws SubmissionFailed, the notification carries the outcome.
//  3. A hand-off to a hardware encoder states who holds a surface when (CommandList::handOff, takeBack), as in
//     cpp/rhi: the consumer holds it from the completion of the submission that handed it off; the renderer takes it
//     back only once the consumer released it.
//
// What is new, each against the alternative a reader of cpp/rhi would expect:
//
//  * Memory is a few large arenas that stay mapped (Arena: a CPU pointer and a GPU address), not one allocation per
//    resource with writeBuffer copying into it. The renderer writes straight into what the GPU reads; a shader reaches
//    any byte by pointer. Today every Vulkan upload is copied twice (the renderer's vector into staging, staging to
//    the GPU) and Metal stages whenever a frame is in flight; per-allocation driver calls were 30% of process time on
//    the L4 before staging was pooled (S3 F9). Four memory classes say where an arena lives (Memory).
//  * A draw or dispatch takes one block of pushed bytes (at most kMaxPushBytes), whose first field is by convention
//    the pass's root pointer; textures and samplers are 8-byte handles stored in memory (Texture::sampled/storage,
//    Sampler::handle: Slang's DescriptorHandle<T>), indices into one global table on Vulkan (descriptor heap, or
//    descriptor indexing where the heap is absent) and resource ids on Metal. There are no bind groups, layouts or
//    per-pipeline layout matching: every pipeline of a device shares one binding interface. Today a bind group is made
//    and destroyed per frame to pick a uniform offset (g3 7.2).
//  * Many threads record (Recorder: one per thread, holding Metal 4's command allocator and argument table, or a
//    Vulkan command pool); one thread submits, and Device::submit takes several command lists in a stated order as one
//    queue submission. Today one thread records one encoder at a time, and one frame is one submission. One queue: a
//    second (a copy queue) enters only behind a multi-queue, multi-thread stress test, after a third-party report of
//    device loss when several threads submit to separate queues.
//  * The GPU can size its own work: indirect dispatch and draw read their arguments from a Region; a GpuBump is a
//    counter and a capacity in memory that kernels allocate from, whose overflow the CPU reads once the submission
//    completed. GPU-side allocation must keep same-host bit identity: by count and prefix sum (exact size, fixed order),
//    or with order-insensitive consumers (integer or fixed point), or sorted by a total key.
//  * One binding path on every executor: buffer device addresses and descriptor indexing (core Vulkan: the L4, the
//    Vulkan-on-Metal pre-flight driver and a CPU Vulkan driver run them); VK_EXT_descriptor_heap only if it measures a
//    gain and every executor has it. Metal's needs stop at Apple7 (argument tables, GPU addresses, resource ids,
//    residency sets); nothing here needs Apple9.
//  * A pass implemented per backend is the normal case where the algorithms differ: the layer fixes memory, the
//    binding interface, recording, synchronisation and completion, never a pass's shape. A pass that needs the
//    backend's own API (tile memory, imageblocks, interlock) records through CommandList::beginNative, declaring its
//    uses like any pass; the common compute-kernel case is a Slang module compiled for both targets.
//
// What is kept from cpp/rhi's backends: per-submission outcomes (Metal's commit feedback; Vulkan's device loss), the
// watchdog that aborts after a stall with work outstanding (rhi.h, Device::wait), GPU time read only for a completed
// submission that did not fail, the pipeline cache, and the identity proof of synchronisation (SyncMode::Oracle and
// the mutations, against which derived synchronisation is tested for bit-identical frames).
//
// Threads: creation, destruction and waits may be made from any thread, concurrently. A Recorder and the lists and
// passes it hands out are used by one thread at a time. Submission is from one thread (the submitter); a finished list
// (end()) is handed to it from the thread that recorded it.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace palladion::gpu {

enum class Backend : uint8_t { Vulkan, Metal };
const char* backendName(Backend);

// ---------------------------------------------------------------------------------------------------------------------
// Memory
// ---------------------------------------------------------------------------------------------------------------------

// Where an arena lives, by who writes it and how long its contents live.
enum class Memory : uint8_t {
    // Package lifetime, read by the GPU: meshes, curves, glyph data, tables. Device-local; mapped (Arena::cpu) where
    // the device maps device-local memory (Apple's unified memory; a resizable BAR on NVIDIA), else unmapped and
    // filled by a copy from a Stream arena.
    Resident,
    // Written by the CPU for one batch of frames and read by the GPU in it (strips, per-frame parameters, pushed
    // data). Always mapped. Device-local and host-visible where the device has such memory (Caps::deviceLocalMapped),
    // else host memory the GPU reads across the bus. Write-combined: the CPU writes it and never reads it back.
    Stream,
    // Written and read by the GPU only (intermediates, targets as buffers, counters). Device-local, never mapped.
    Scratch,
    // Written by the GPU, read by the CPU once the writing submission completed (frames read back, counters).
    // Host-visible and cached; mapped.
    Readback,
};

struct ArenaDesc {
    uint64_t size = 0;
    Memory memory = Memory::Scratch;
    const char* label = "";
};

// One allocation, mapped for its life when its memory class is. A shader pointer is gpu + offset; the CPU writes at
// cpu + offset. Placement inside an arena is the renderer's (bump and ring allocators are a few lines; StreamRing
// below is one).
class Arena {
public:
    virtual ~Arena() = default;
    ArenaDesc desc;
    uint8_t* cpu = nullptr;  // null when not mapped
    uint64_t gpu = 0;        // the GPU address of byte 0
};

// A byte range of an arena that the GPU writes (or the GPU reads after the GPU wrote it): the unit rule 1 tracks.
// The renderer makes Regions for what it keeps across passes (an intermediate, a target, a readback slot, a counter)
// and declares them in the passes that touch them. Memory the CPU writes for the GPU to read (a Stream arena) is not
// a Region: a submission sees every CPU write made before it was submitted, and the only hazard left, the CPU
// rewriting bytes a submission still reads, is the renderer's to avoid by retiring them by serial (StreamRing).
class Region {
public:
    virtual ~Region() = default;
    Arena* arena = nullptr;
    uint64_t offset = 0, size = 0;
    const char* label = "";
    // The CPU's view of the bytes (mapped arenas). The GPU address comes only from a declaration (FramePack::address,
    // or a PassDesc's use: ComputePass::address), so no address reaches a shader without its use being declared.
    uint8_t* cpu() const { return arena->cpu ? arena->cpu + offset : nullptr; }
};

// A CPU-written, GPU-read allocation in a Stream arena.
struct StreamAlloc {
    uint8_t* cpu = nullptr;
    uint64_t gpu = 0;
    Arena* arena = nullptr;
    uint64_t offset = 0;
};

// ---------------------------------------------------------------------------------------------------------------------
// Textures and samplers: handles in one global table
// ---------------------------------------------------------------------------------------------------------------------

enum class Format : uint32_t {
    Undefined,
    R8Unorm, RG8Unorm, RGBA8Unorm, BGRA8Unorm,
    R16Float, RG16Float, RGBA16Float,
    R32Uint, R32Float, RG32Float, RGBA32Float,
    Depth32Float,
};
uint32_t bytesPerTexel(Format);

enum TextureUsage : uint32_t {
    kTexSampled = 1u << 0,      // read through a DescriptorHandle<Texture2D<T>>: Texture::sampled
    kTexStorage = 1u << 1,      // written or read through a DescriptorHandle<[W|RW]Texture2D<T>>: Texture::storage
    kTexColorTarget = 1u << 2,  // a render pass's colour attachment
    kTexDepthTarget = 1u << 3,  // a render pass's depth attachment
    kTexCopySrc = 1u << 4,
    kTexCopyDst = 1u << 5,
};

struct TextureDesc {
    Format format = Format::Undefined;
    uint32_t width = 0, height = 0;
    uint32_t samples = 1;  // 1 or 4 (Caps::sampleCounts)
    uint32_t usage = 0;    // TextureUsage bits
    const char* label = "";
};

// A texture lives in one state for every use on both backends: Metal has none, and Vulkan keeps every image in the
// general layout (with VK_KHR_unified_image_layouts it is optimal for every use; without it, it is valid for every
// use this layer allows), so no use ever changes a layout and the derivation has no layout to derive.
class Texture {
public:
    virtual ~Texture() = default;
    TextureDesc desc;
    uint64_t sampled = 0;  // the value of a DescriptorHandle<Texture2D<T>> for it (kTexSampled), else 0
    uint64_t storage = 0;  // the value of a DescriptorHandle<RWTexture2D<T>> or <WTexture2D<T>> (kTexStorage), else 0
};

enum class Filter : uint8_t { Nearest, Linear };
enum class AddressMode : uint8_t { ClampToEdge, Repeat };
struct SamplerDesc {
    Filter minFilter = Filter::Linear, magFilter = Filter::Linear;
    AddressMode address = AddressMode::ClampToEdge;
    const char* label = "";
};
class Sampler {
public:
    virtual ~Sampler() = default;
    uint64_t handle = 0;  // the value of a DescriptorHandle<SamplerState>
};

// ---------------------------------------------------------------------------------------------------------------------
// Pipelines: one binding interface for all of them
// ---------------------------------------------------------------------------------------------------------------------

// The pushed block of a draw or dispatch. A shader declares it as `[[vk::push_constant]] ConstantBuffer<P> gPush;`
// (Slang): push constants on Vulkan (or push data under VK_EXT_descriptor_heap); on Metal the backend copies it into
// the recorder's own Stream memory and binds its address at buffer index 0 of the argument table. 128 bytes is
// Vulkan's guaranteed minimum (maxPushConstantsSize), so a pass that fits it runs everywhere.
constexpr uint32_t kMaxPushBytes = 128;

// One entry point's code for both backends, from one Slang module (spikes/gpulayer/shaders).
struct ShaderCode {
    std::span<const uint8_t> spirv;  // Vulkan
    std::string_view msl;            // Metal: Metal Shading Language, compiled when the pipeline is created
    const char* entry = "";          // the entry point's name (both targets keep it: -fvk-use-entrypoint-name)
    uint32_t threads[3] = {1, 1, 1}; // compute: its [numthreads]
};

struct ComputePipelineDesc {
    ShaderCode code;
    const char* label = "";
};
class ComputePipeline {
public:
    virtual ~ComputePipeline() = default;
};

enum class BlendFactor : uint8_t { Zero, One, SrcAlpha, OneMinusSrcAlpha };
struct ColorTarget {
    Format format = Format::Undefined;
    bool blend = false;
    BlendFactor src = BlendFactor::One, dst = BlendFactor::Zero;  // for colour and alpha alike
    uint32_t writeMask = 0xF;
};
enum class CompareOp : uint8_t { Always, Less, LessEqual, Greater, GreaterEqual, Equal };
enum class CullMode : uint8_t { None, Front, Back };
// Vertices are pulled through pointers (the pushed block names the arrays); there are no vertex buffers.
struct RenderPipelineDesc {
    ShaderCode vertex, fragment;  // fragment.entry "" : depth only
    std::span<const ColorTarget> colors;
    Format depth = Format::Undefined;
    CompareOp depthCompare = CompareOp::Always;
    bool depthWrite = false;
    CullMode cull = CullMode::None;
    uint32_t samples = 1;
    const char* label = "";
};
class RenderPipeline {
public:
    virtual ~RenderPipeline() = default;
};

// ---------------------------------------------------------------------------------------------------------------------
// Recording
// ---------------------------------------------------------------------------------------------------------------------

// The stages a use is made in.
enum Stage : uint32_t {
    kStageCompute = 1u << 0,
    kStageVertex = 1u << 1,
    kStageFragment = 1u << 2,
    kStageColorTarget = 1u << 3,
    kStageDepthTarget = 1u << 4,
    kStageCopy = 1u << 5,
    kStageIndirect = 1u << 6,  // indirect arguments read by a draw or dispatch
};
// Overwrite: the pass writes the whole region (or texture) and nothing later reads bytes it did not write, so the old
// contents are dead (Vulkan's undefined layout, Metal's DontCare, for memory). It lets the derivation take observed
// completion of the previous users as their ordering (src/common/sync.h), so frames on recycled memory need no
// barrier against older submissions. Declaring it for a pass that leaves bytes unwritten that a later use reads is
// the author's error, not caught.
enum class Access : uint8_t { Read, Write, ReadWrite, Overwrite };

// What a pass touches: one entry per Region or Texture, with every stage of the pass that touches it.
struct Use {
    Region* region = nullptr;
    Texture* texture = nullptr;
    Access access = Access::Read;
    uint32_t stages = kStageCompute;
};
struct PassDesc {
    std::span<const Use> uses;
    const char* label = "";
};

class ComputePass {
public:
    virtual ~ComputePass() = default;
    // The GPU address the pass's declared use `use` names (PassDesc::uses order): a Region's first byte, or a texture's
    // storage handle (a use that writes) or sampled handle (a read). The only way to an address for a Region.
    uint64_t address(uint32_t use) const { return use < addresses.size() ? addresses[use] : 0; }
    std::vector<uint64_t> addresses;  // filled by the backend when the pass begins (detail::fillAddresses)
    // A dispatch of zero groups records nothing. Dispatches of one pass may run concurrently: what one writes, another
    // of the same pass neither reads nor writes (or only through atomics).
    virtual void dispatch(ComputePipeline*, const void* push, uint32_t pushBytes, uint32_t groupsX,
                          uint32_t groupsY = 1, uint32_t groupsZ = 1) = 0;
    // Three uint32 group counts at args + offset (declared by the pass as a Read at kStageIndirect).
    virtual void dispatchIndirect(ComputePipeline*, const void* push, uint32_t pushBytes, Region* args,
                                  uint64_t offset) = 0;
    virtual void end() = 0;
};

enum class LoadOp : uint8_t { Clear, Load, DontCare };
enum class StoreOp : uint8_t { Store, Discard };
struct ColorAttachment {
    Texture* texture = nullptr;
    Texture* resolve = nullptr;  // box-filter resolve target, or null
    LoadOp load = LoadOp::Clear;
    StoreOp store = StoreOp::Store;
    float clear[4] = {0, 0, 0, 0};
};
struct DepthAttachment {
    Texture* texture = nullptr;
    LoadOp load = LoadOp::Clear;
    StoreOp store = StoreOp::Store;
    float clear = 0.0f;
    bool readOnly = false;
};
// Attachments declare themselves; `pass.uses` declares everything else the draws touch.
struct RenderPassDesc {
    std::span<const ColorAttachment> colors;
    DepthAttachment depth;
    PassDesc pass;
};
class RenderPass {
public:
    virtual ~RenderPass() = default;
    uint64_t address(uint32_t use) const { return use < addresses.size() ? addresses[use] : 0; }  // as ComputePass's
    std::vector<uint64_t> addresses;
    virtual void draw(RenderPipeline*, const void* push, uint32_t pushBytes, uint32_t vertexCount,
                      uint32_t instanceCount = 1, uint32_t firstVertex = 0, uint32_t firstInstance = 0) = 0;
    // uint32 indices at index + offset (a Region the pass declares, or a Stream arena's bytes).
    virtual void drawIndexed(RenderPipeline*, const void* push, uint32_t pushBytes, Arena* index, uint64_t offset,
                             uint32_t indexCount, uint32_t instanceCount = 1, int32_t baseVertex = 0,
                             uint32_t firstInstance = 0) = 0;
    // Four uint32 (vertex count, instance count, first vertex, first instance) at args + offset.
    virtual void drawIndirect(RenderPipeline*, const void* push, uint32_t pushBytes, Region* args, uint64_t offset) = 0;
    virtual void end() = 0;
};

// A pass recorded with the backend's own API (palladion/gpu/metal.h, palladion/gpu/vulkan.h), between passes of one
// list, after the barrier its declaration needs. Open until end().
class NativePass {
public:
    virtual ~NativePass() = default;
    virtual void* encoder() = 0;  // Metal: the id<MTL4CommandBuffer> (the pass makes its own encoders); Vulkan: the
                                  // VkCommandBuffer
    virtual void end() = 0;
};

// One command list becomes part of one submission. Passes are recorded one at a time (a pass is open until its end());
// copies and fills are passes too, declaring themselves. Every pointer a list hands out is valid until end().
class CommandList {
public:
    virtual ~CommandList() = default;
    virtual ComputePass* beginCompute(const PassDesc&) = 0;
    virtual RenderPass* beginRender(const RenderPassDesc&) = 0;
    virtual NativePass* beginNative(const PassDesc&) = 0;
    // Copies, each a pass of its own. From an arena (a Stream arena's bytes: the staged-upload form) or a Region.
    virtual void copy(Arena* src, uint64_t srcOffset, Region* dst, uint64_t dstOffset, uint64_t size) = 0;
    virtual void copy(Region* src, uint64_t srcOffset, Region* dst, uint64_t dstOffset, uint64_t size) = 0;
    // Whole single-sample texture -> rows of bytesPerRow (a multiple of 256) from dstOffset.
    virtual void copy(Texture* src, Region* dst, uint64_t dstOffset, uint32_t bytesPerRow) = 0;
    // Fills size bytes (a multiple of 4) at offset (a multiple of 4) with a 32-bit value.
    virtual void fill(Region*, uint64_t offset, uint64_t size, uint32_t value) = 0;
    // Rule 3 (cpp/rhi's hand-off contract, unchanged).
    virtual void handOff(Texture*) = 0;
    virtual void takeBack(Texture*) = 0;
    // Closes the list for submission.
    virtual void end() = 0;
};

// One per recording thread: Metal 4's command allocator and argument table, or a Vulkan command pool, and the Stream
// memory the backend keeps for pushed data (Metal). Lists it hands out are recycled once their submission completed.
class Recorder {
public:
    virtual ~Recorder() = default;
    virtual CommandList* begin(const char* label = "") = 0;
};

// ---------------------------------------------------------------------------------------------------------------------
// GPU-sized work
// ---------------------------------------------------------------------------------------------------------------------

// A bump allocator kernels share: `state` holds three uint32 { next, capacity, overflowed }, set by the CPU (or a fill)
// before the pass and advanced by `InterlockedAdd(next, n)` in shaders (shaders/gpulayer/bump.slang); an allocation
// that crosses `capacity` sets `overflowed` and is not made. After the submission completed, the CPU reads `state`
// (a Readback region, or copied into one) and learns whether the work fit; a renderer that finds it did not grows the
// capacity and submits that work again. Today the same is done with a counter readback after every Tier-1 frame
// (g3 1.5); here only a frame that overflowed costs anything.
struct GpuBumpState {
    uint32_t next = 0, capacity = 0, overflowed = 0, pad = 0;
};

// ---------------------------------------------------------------------------------------------------------------------
// Device
// ---------------------------------------------------------------------------------------------------------------------

struct Caps {
    Backend backend = Backend::Vulkan;
    std::string adapter, driverVersion;
    bool validation = false;
    bool timestamps = false;          // gpuTime() reports intervals that bracket each submission's work
    bool deviceLocalMapped = false;   // Stream and Resident arenas are device-local and mapped (unified memory, or a
                                      // resizable BAR covering them); otherwise Stream is host memory read across the bus
    uint64_t deviceLocalMappedBytes = 0;  // how much such memory the device exposes (Vulkan: the heap's size)
    bool descriptorHeap = false;      // Vulkan: VK_EXT_descriptor_heap carries the global table (else descriptor indexing)
    bool unifiedImageLayouts = false; // Vulkan: VK_KHR_unified_image_layouts
    uint32_t sampleCounts = 1;        // bit value == count
    uint32_t subgroupSize = 0;
    uint32_t maxPushBytes = kMaxPushBytes;
    std::vector<std::pair<std::string, std::string>> manifest;  // what the probe found, (name, value)
};

using SubmitSerial = uint64_t;  // 0 is never a submission
enum class SubmitOutcome : uint8_t { Completed, Failed };
struct SubmissionFailed : std::runtime_error {
    SubmissionFailed(SubmitSerial s, const std::string& what) : std::runtime_error(what), serial(s) {}
    SubmitSerial serial;
};

// How the backend synchronises. Derived is the only mode for rendering; the others prove it (rule 1's proof is
// bit-identical frames against Oracle, and each mutation must be caught by the conformance tests).
enum class SyncMode : uint8_t {
    Derived,
    // Conservative: a full barrier (every stage, every access) before every pass and between every two lists, and
    // submit blocks until the submission completed (one submission in flight).
    Oracle,
    // Negative controls: Derived with one part removed.
    DropPassBarriers,  // no barrier inside a list
    DropListJoins,     // no barrier between lists (the join a list's first uses need of earlier lists)
    RetireWritesForReads,  // completion retires writes for later readers too, not only for later writers
};

// What the derivation recorded (instrumentation).
struct SyncCounters {
    uint64_t passes = 0;         // passes, copies and fills
    uint64_t passBarriers = 0;   // barriers recorded inside lists
    uint64_t joins = 0;          // barriers recorded between lists at submit
    uint64_t lists = 0, submissions = 0;
    uint64_t hostBarriers = 0;   // GPU writes made visible to the CPU at the end of a list (Vulkan)
};

struct DeviceOptions {
    bool validation = false;  // Vulkan: Khronos validation with synchronisation validation; Metal: the debug layer
                              // and shader validation come from the environment (MTL_DEBUG_LAYER, MTL_SHADER_VALIDATION)
    const char* adapter = "";
    std::function<void(const char*)> onError;  // every error message, on any thread
    SyncMode sync = SyncMode::Derived;
    // Vulkan: carry the global table with VK_EXT_descriptor_heap where the device has it. Off: descriptor indexing, the
    // one path every executor runs; the heap is a measured alternative only.
    bool descriptorHeap = false;
    const char* pipelineCache = "";  // a directory, or "" for none
};

class Device {
public:
    virtual ~Device() = default;
    virtual const Caps& caps() const = 0;

    // Null, with an error, when the description breaks a rule or the device cannot allocate it.
    virtual Arena* createArena(const ArenaDesc&) = 0;
    virtual Region* createRegion(Arena*, uint64_t offset, uint64_t size, const char* label = "") = 0;
    virtual Texture* createTexture(const TextureDesc&) = 0;
    virtual Sampler* createSampler(const SamplerDesc&) = 0;
    virtual ComputePipeline* createComputePipeline(const ComputePipelineDesc&) = 0;
    virtual RenderPipeline* createRenderPipeline(const RenderPipelineDesc&) = 0;
    virtual std::unique_ptr<Recorder> createRecorder() = 0;

    // Destruction does not block: the object is released once every submission made so far has completed.
    virtual void destroy(Arena*) = 0;
    virtual void destroy(Region*) = 0;
    virtual void destroy(Texture*) = 0;
    virtual void destroy(Sampler*) = 0;
    virtual void destroy(ComputePipeline*) = 0;
    virtual void destroy(RenderPipeline*) = 0;

    // One queue submission of `lists` (each ended, each submitted once), run in the order given: the backend joins
    // each list to the work submitted before it (rule 1), so what a list's passes declare is ordered after every
    // earlier pass in submission order that it depends on. Returns the serial (increasing) and never blocks.
    virtual SubmitSerial submit(std::span<CommandList* const> lists) = 0;
    // Resident memory written by the GPU (at open) becomes readable by every later submission: the next submission
    // starts with a full barrier. Resident memory the CPU wrote needs nothing.
    virtual void publish() = 0;
    // That submission and every earlier one finished, each completed or failed.
    virtual bool completed(SubmitSerial) = 0;
    // The gate before using what the submission wrote: blocks until completed, then throws SubmissionFailed if it
    // failed (its own outcome only).
    virtual void wait(SubmitSerial) = 0;
    // Blocks until completed and says nothing of the outcome: for ordering only (reusing memory, retiring a ring).
    virtual void settle(SubmitSerial) = 0;
    virtual bool failedBetween(SubmitSerial after, SubmitSerial through) = 0;
    // fn once with the outcome, on a device thread, after completed(serial); in serial order; must not block long.
    virtual void notifyCompleted(SubmitSerial, std::function<void(SubmitOutcome)> fn) = 0;
    virtual SubmitSerial lastSubmitted() const = 0;
    // The GPU interval of a completed submission that did not fail, in nanoseconds on one GPU clock (Metal: its commit
    // feedback; Vulkan: timestamps the backend writes at the start and end of each submission). False otherwise.
    virtual bool gpuTime(SubmitSerial, uint64_t& startNs, uint64_t& endNs) = 0;

    virtual uint32_t errorCount() = 0;
    virtual SyncCounters syncCounters() const = 0;
};

std::unique_ptr<Device> createDevice(Backend, const DeviceOptions& = {});

// ---------------------------------------------------------------------------------------------------------------------
// Frame templates: the frame path (rule 1 by ownership)
// ---------------------------------------------------------------------------------------------------------------------

// A template's use of one of its symbols.
struct TemplateUse {
    uint32_t symbol = 0;
    Access access = Access::Read;
    uint32_t stages = kStageCompute;
};

// The pass graph of one shape of frame (2D only; 2D fused to the output; 3D with overlay; ...), over symbols: memory
// each frame owns (local, localTexture: allocated per FrameSlot) and resident memory every frame only reads
// (resident). CPU-written per-frame data (strips, parameters) lives in Stream memory (StreamRing) and is not a symbol.
// finish() derives the barrier before each pass once (src/common/sync.h on the symbols); every frame recorded from the
// template gets exactly those barriers. Declaring a write of a resident symbol is refused (finish throws).
class FrameTemplate {
public:
    explicit FrameTemplate(const char* label = "") : label_(label) {}
    uint32_t local(uint64_t bytes, Memory memory, const char* label = "");  // Scratch, or Readback (read by the CPU)
    uint32_t localTexture(const TextureDesc&);
    uint32_t resident(Region*);
    uint32_t compute(std::span<const TemplateUse> uses, const char* label = "");
    uint32_t copyTexture(uint32_t texture, uint32_t buffer, uint32_t bytesPerRow, const char* label = "");  // rows
    uint32_t copyBuffer(uint32_t src, uint32_t dst, uint64_t bytes, const char* label = "");
    uint32_t upload(uint32_t buffer, const char* label = "");  // a copy from Stream bytes given per frame (staged form)
    void finish(SyncMode mode = SyncMode::Derived);

    enum class SymbolKind : uint8_t { Local, LocalTexture, Resident };
    struct Symbol {
        SymbolKind kind = SymbolKind::Local;
        uint64_t bytes = 0;
        Memory memory = Memory::Scratch;
        TextureDesc texture;
        Region* region = nullptr;
        const char* label = "";
        uint64_t offset = 0;  // a local's offset in its FrameSlot arena of its memory class
    };
    enum class PassKind : uint8_t { Compute, CopyTexture, CopyBuffer, Upload };
    struct Pass {
        PassKind kind = PassKind::Compute;
        std::vector<TemplateUse> uses;
        uint32_t bytesPerRow = 0;
        uint64_t bytes = 0;
        const char* label = "";
    };
    // Filled by finish(): the barrier before each pass (as src/common/sync.h's Dep, stage and access bits), and whether
    // the frame ends with a GPU write the CPU reads (a Readback local), which needs a host barrier on Vulkan.
    struct Barrier {
        uint32_t srcStages = 0, srcAccess = 0, dstStages = 0, dstAccess = 0;
    };
    const std::vector<Symbol>& symbols() const { return symbols_; }
    const std::vector<Pass>& passes() const { return passes_; }
    const std::vector<Barrier>& barriers() const { return barriers_; }
    bool hostRead() const { return hostRead_; }
    bool finished() const { return finished_; }
    uint64_t localBytes(Memory m) const;
    const char* label() const { return label_; }

private:
    const char* label_;
    std::vector<Symbol> symbols_;
    std::vector<Pass> passes_;
    std::vector<Barrier> barriers_;
    bool hostRead_ = false, finished_ = false;
};

// The memory one frame of a template owns (its locals and local textures), made once and reused frame after frame:
// acquire() settles the submission that last used it, so a frame never meets another's use of its memory.
class FrameSlot {
public:
    FrameSlot(Device&, const FrameTemplate&);
    ~FrameSlot();
    FrameSlot(const FrameSlot&) = delete;
    FrameSlot& operator=(const FrameSlot&) = delete;
    void acquire();
    SubmitSerial last() const { return last_; }
    // A Readback local's bytes, valid once the submission that last used the slot completed (wait on last()).
    const uint8_t* readback(uint32_t symbol) const;
    const FrameTemplate& tmpl() const { return t_; }
    // Implementation (FramePack).
    Device& device() const { return dev_; }
    Arena* arena(Memory m) const;
    Texture* texture(uint32_t symbol) const;
    void used(SubmitSerial s) { last_ = s; }

private:
    Device& dev_;
    const FrameTemplate& t_;
    Arena *scratch_ = nullptr, *readback_ = nullptr;
    std::vector<Texture*> textures_;
    SubmitSerial last_ = 0;
};

// Frames of one template recorded into one list, phase by phase: every frame's pass p, then every frame's pass p + 1.
// The stamped barrier before pass p is recorded once for the whole pack, so a pack of B frames pays each barrier once
// and its frames' passes run side by side on the GPU. The pack size changes no frame's bits.
class FramePack {
public:
    FramePack(CommandList&, const FrameTemplate&, std::span<FrameSlot* const> frames);
    ComputePass* compute(uint32_t pass, uint32_t frame);
    void copy(uint32_t pass, uint32_t frame);                                  // CopyTexture, CopyBuffer
    void upload(uint32_t pass, uint32_t frame, const StreamAlloc& src, uint64_t bytes);  // Upload
    // The address (or texture handle) of use `use` of pass `pass` for frame `frame`: the only way to frame memory.
    uint64_t address(uint32_t pass, uint32_t frame, uint32_t use) const;
    // After the last pass. Then, once the list is submitted: submitted(serial).
    void end();
    void submitted(SubmitSerial serial);
    // Test-only: a full barrier before every pack (as if frames shared memory: no overlap between packs).
    bool serialize = false;

private:
    void phase(uint32_t pass);
    CommandList& list_;
    const FrameTemplate& t_;
    std::vector<FrameSlot*> frames_;
    uint32_t phase_ = ~0u;
    bool started_ = false;
};

// ---------------------------------------------------------------------------------------------------------------------
// Helpers every renderer needs (header-only policy over the interface above)
// ---------------------------------------------------------------------------------------------------------------------

// A ring over a Stream arena, for one producer thread: alloc() hands out bytes; close(serial) marks everything handed
// out since the last close as read by that submission; bytes are handed out again only once their submission
// completed (alloc settles the oldest one when the ring is full). Throws std::length_error for a request larger than
// the ring.
class StreamRing {
public:
    StreamRing(Device& device, Arena* arena) : dev_(device), arena_(arena) {}
    StreamAlloc alloc(uint64_t size, uint64_t align = 16);
    void close(SubmitSerial serial);
    uint64_t capacity() const { return arena_->desc.size; }

private:
    struct Span {
        uint64_t begin, end;  // [begin, end) in ring positions (monotonic)
        SubmitSerial serial;
    };
    Device& dev_;
    Arena* arena_;
    uint64_t head_ = 0, tail_ = 0, open_ = 0;  // monotonic positions: [tail, head) in use, [open, head) not yet closed
    std::vector<Span> spans_;
    void retire(bool block, uint64_t need);
};

}  // namespace palladion::gpu
