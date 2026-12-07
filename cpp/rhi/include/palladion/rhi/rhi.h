// Palladion RHI: the interface every GPU pass is written against (C1 FD7, contract Y4; root I6).
//
// One pass, written once against this header, runs on the hand-written Vulkan 1.3 backend (Linux; KosmicKrisp on
// macOS as a pre-flight) and the Metal 4 backend (macOS, Apple silicon). Three rules are binding and will not change
// under passes already written:
//
//  1. A pass declares every resource it will use when it begins. A render pass declares the bind groups it will set
//     and the vertex and index buffers it will draw from (RenderPassDesc); a compute pass its bind groups
//     (ComputePassDesc); attachments and copy operands declare themselves. Each backend derives all synchronisation
//     from those declarations: nothing here names a barrier, fence, image layout or hazard. Setting an undeclared bind
//     group, or binding an undeclared vertex or index buffer, is an error (counted by Device::errorCount). A
//     storage-texture binding is a write; a writable storage-buffer binding is a write. (A native pass, which K2.c
//     adds, names each resource with its access and the stages that touch it; resource tables, which K2.c adds, may
//     hold only resources no pass writes once they are uploaded, and are not tracked.)
//     The backends derive, per resource, only the dependencies a hazard needs (read after write, write after write,
//     write after read, Vulkan layout changes), at the stages that touch it, and nothing where there is none; across
//     the copy queue they derive the waits of one queue on the other the same way. Device::syncCounters shows what
//     they recorded. DeviceOptions::sync keeps the conservative oracle mode, against which every path is tested for
//     bit-identical frames (synchronisation validation cannot see what a wrong derivation misses).
//  2. Device::submit returns a serial and never blocks (the one exception is the test-only SyncMode::Oracle, whose submit
//     waits for the submission to complete; the default, SyncMode::Derived, never does). Completion is waited on (wait) or notified (notifyCompleted)
//     per serial. GPU timestamps belong to the submission whose encoder wrote them and are readable only once that
//     serial has completed. Frame slots belong to the renderer, which holds them with palladion/rhi/frames.h.
//  3. A hand-off to a hardware encoder states which side holds a surface or buffer when (C1 FD12; K2.c adds the
//     primitives).
//
// Everything a pass writes (attachments stored, writable bindings, copy destinations) is visible to every later pass
// and copy of the same device, and to the CPU through mapRead once the writing submission has completed.
//
// Rules on the user (each is what the backends need to agree; S3 findings sections 4 and 6):
//  * Inside one pass a texture is an attachment or a binding, never both; a read-only depth attachment may also be bound
//    as a Texture. Checked: an error otherwise.
//  * Resources reach shaders only through bind groups, at most kMaxBindGroups per pipeline. A group's layout is
//    generated from a Slang ParameterBlock (palladion/rhi/shader.h): the group index is the block's declaration order,
//    a binding's number is its field index, every field is a resource (uniform data sits in a ConstantBuffer<T> field).
//    Per-draw data is a storage-buffer record indexed by the instance index. A uniform or storage payload has one byte
//    layout on both backends (the toolchain refuses a type whose SPIR-V and MSL layouts differ, such as a float3
//    followed by a scalar in a constant buffer, or a StructuredBuffer<float3>, whose records are 16 bytes apart in
//    SPIR-V and 12 in MSL), so the CPU writes it once. Tightly packed 3-vectors (positions, normals) are either vertex
//    attributes (VertexFormat::Float3 at the stride the VertexBufferLayout states, the same on both backends) or
//    storage records of a struct of three scalars (struct P { float x, y, z; }: 12 bytes apart on both); a float4
//    record is the other storage choice.
//  * A pipeline's bind-group layouts cover what its entry points touch (ShaderEntryPoint::bindings, checked when the
//    pipeline is created): each binding an entry point uses is in the layout at its group, of its kind, visible to
//    its stage. Synchronisation is derived from the layouts, so they must not understate access. The uses come from
//    SPIR-V, so a module's resource use must not differ by target (no resource access under __target_switch); the
//    toolchain checks this per group, not per binding.
//  * Objects made from a BindGroupLayout (groups, pipelines) keep what they need of it: a layout may be destroyed
//    while they live.
//  * Clip space is x right, y up, z in [0, 1]; framebuffer origin top-left; counter-clockwise is front.
//  * Texture-to-buffer copies state bytesPerRow, a multiple of 256; every row stride is a whole number of texels.
//  * Sample counts come from Caps::sampleCounts; a multisampled texture is an attachment or a per-sample Load source.
//  * Shaders (S3 4.3, enforced by the conformance battery where testable): take depth from an interpolated clip-space
//    varying, never SV_Position.z under sample-rate shading (no device the battery ran on gives the sample's depth
//    there); write no storage after a `discard` (leave by `return`); use the raw vertex and instance indices
//    (SV_VulkanVertexID / SV_VulkanInstanceID).
//  * Device-memory atomics in a multisampled fragment pass: Apple GPUs run the rest of the function once per covered
//    sample. On Metal the function gates its later side effects to one sample (SV_SampleIndex ==
//    firstbitlow(SV_Coverage), palladion/msaa.slang). The gate is Metal-only: on Vulkan an SV_SampleIndex input makes
//    the shader sample-rate with one coverage bit per invocation, so on an Apple GPU under Vulkan (KosmicKrisp, the
//    pre-flight driver) no form runs such side effects once per fragment, and such passes are not expected to match
//    the other devices there.
//
// Threads: a Device and the encoders it hands out are used from one recording thread; wait, completed and the
// callbacks of notifyCompleted may run on any thread.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace palladion::rhi {

// ---------------------------------------------------------------------------------------------------------------------
// Formats and usages
// ---------------------------------------------------------------------------------------------------------------------

enum class Format : uint32_t {
    Undefined,
    R8Unorm, RG8Unorm, RGBA8Unorm, RGBA8UnormSrgb, BGRA8Unorm, RGBA8Uint,
    R16Uint, RG16Uint, R16Float, RG16Float, RGBA16Float, R16Unorm, RG16Unorm,
    R32Uint, R32Float, RG32Float, RGBA32Float,
    Depth32Float,
};

struct FormatInfo {
    uint32_t bytesPerTexel;
    bool depth;
    bool integer;  // no blending, no filtering, no resolve
    const char* name;
};
const FormatInfo& formatInfo(Format);

enum TextureUsage : uint32_t {
    kTexRenderAttachment = 1u << 0,
    kTexSampled = 1u << 1,  // bindable as BindingType::Texture
    kTexStorage = 1u << 2,  // bindable as BindingType::StorageTexture (single-sample)
    kTexCopySrc = 1u << 3,
    kTexCopyDst = 1u << 4,  // writeTexture
};

enum BufferUsage : uint32_t {
    kBufVertex = 1u << 0,
    kBufIndex = 1u << 1,
    kBufUniform = 1u << 2,
    kBufStorage = 1u << 3,
    kBufCopySrc = 1u << 4,
    kBufCopyDst = 1u << 5,  // copy destination, clearBuffer
    kBufReadback = 1u << 6,  // CPU-readable through mapRead once the submission that wrote it has completed
};

enum ShaderStage : uint32_t { kStageVertex = 1u << 0, kStageFragment = 1u << 1, kStageCompute = 1u << 2 };

struct TextureDesc {
    Format format = Format::Undefined;
    uint32_t width = 0, height = 0;
    uint32_t sampleCount = 1;  // a count in Caps::sampleCounts
    uint32_t usage = 0;        // TextureUsage bits
    const char* label = "";
};

struct BufferDesc {
    uint64_t size = 0;
    uint32_t usage = 0;  // BufferUsage bits
    const char* label = "";
};

enum class Filter : uint8_t { Nearest, Linear };
enum class AddressMode : uint8_t { ClampToEdge, Repeat };
struct SamplerDesc {
    Filter minFilter = Filter::Linear, magFilter = Filter::Linear;
    AddressMode addressU = AddressMode::ClampToEdge, addressV = AddressMode::ClampToEdge;
    const char* label = "";
};

class Texture {
public:
    virtual ~Texture() = default;
    TextureDesc desc;
};
class Buffer {
public:
    virtual ~Buffer() = default;
    BufferDesc desc;
};
class Sampler {
public:
    virtual ~Sampler() = default;
};

// ---------------------------------------------------------------------------------------------------------------------
// Binding
// ---------------------------------------------------------------------------------------------------------------------

constexpr uint32_t kMaxBindGroups = 4;
constexpr uint32_t kMaxVertexBuffers = 8;  // setVertexBuffer slots

enum class BindingType : uint8_t {
    UniformBuffer,          // ConstantBuffer<T>
    StorageBufferReadOnly,  // StructuredBuffer<T>, ByteAddressBuffer
    StorageBuffer,          // RWStructuredBuffer<T>, RWByteAddressBuffer: a write
    Texture,                // Texture2D<T> (sampled or loaded), Texture2DMS<T> (per-sample loads)
    StorageTexture,         // RWTexture2D<T>: a write
    Sampler,                // SamplerState
};

struct BindGroupLayoutEntry {
    uint32_t binding = 0;     // the field's index in its ParameterBlock struct
    uint32_t visibility = 0;  // ShaderStage bits of the entry points that use it
    BindingType type = BindingType::UniformBuffer;
    bool multisampled = false;  // Texture only
};
struct BindGroupLayoutDesc {
    std::span<const BindGroupLayoutEntry> entries;
    const char* label = "";
};
class BindGroupLayout {
public:
    virtual ~BindGroupLayout() = default;
};

struct BindGroupEntry {
    uint32_t binding = 0;
    Buffer* buffer = nullptr;
    uint64_t offset = 0, size = 0;  // size 0: to the end of the buffer
    Texture* texture = nullptr;
    Sampler* sampler = nullptr;
};
struct BindGroupDesc {
    BindGroupLayout* layout = nullptr;
    std::span<const BindGroupEntry> entries;  // one per layout entry
    const char* label = "";
};
class BindGroup {
public:
    virtual ~BindGroup() = default;
};

// ---------------------------------------------------------------------------------------------------------------------
// Shaders and pipelines
// ---------------------------------------------------------------------------------------------------------------------

// A binding an entry point touches.
struct ShaderBindingUse {
    uint32_t group = 0, binding = 0;
    BindingType type = BindingType::UniformBuffer;  // StorageBuffer / StorageTexture: the entry point may write it
    bool multisampled = false;
};

// An entry point of a module, with what the backends need beside the code (generated from Slang reflection by
// tools/shaders; a module made another way, such as K8's generated kernels, fills the same fields).
struct ShaderEntryPoint {
    const char* name = "";
    ShaderStage stage = kStageVertex;
    uint32_t threadsPerGroup[3] = {1, 1, 1};     // compute: the shader's [numthreads]
    std::span<const ShaderBindingUse> bindings;  // every binding the entry point touches; copied by createShaderModule
};

// One compiled module: SPIR-V words for Vulkan, Metal Shading Language text for Metal (compiled at run time). Built
// from a palladion/rhi/shader.h ShaderSource with createShaderModule(Device&, const ShaderSource&).
struct ShaderModuleDesc {
    std::span<const uint8_t> code;
    std::span<const ShaderEntryPoint> entryPoints;
    const char* label = "";
};
class ShaderModule {
public:
    virtual ~ShaderModule() = default;
};

struct ShaderStageDesc {
    ShaderModule* module = nullptr;
    const char* entryPoint = "";
};

enum class VertexFormat : uint8_t { Float, Float2, Float3, Float4, Uint, Uint2, Uint4 };
enum class StepMode : uint8_t { Vertex, Instance };
struct VertexAttribute {
    uint32_t location = 0;
    VertexFormat format = VertexFormat::Float4;
    uint32_t offset = 0;
};
struct VertexBufferLayout {
    uint32_t stride = 0;
    StepMode stepMode = StepMode::Vertex;
    std::span<const VertexAttribute> attributes;
};

enum class CompareOp : uint8_t { Never, Less, Equal, LessEqual, Greater, NotEqual, GreaterEqual, Always };
enum class CullMode : uint8_t { None, Front, Back };
enum class BlendFactor : uint8_t { Zero, One, SrcAlpha, OneMinusSrcAlpha, DstAlpha, OneMinusDstAlpha };
enum class BlendOp : uint8_t { Add, Min, Max };  // Min and Max ignore the factors
struct BlendComponent {
    BlendOp op = BlendOp::Add;
    BlendFactor src = BlendFactor::One, dst = BlendFactor::Zero;
};
struct ColorTargetState {
    Format format = Format::Undefined;
    bool blendEnabled = false;
    BlendComponent color, alpha;
    uint32_t writeMask = 0xF;  // bits r g b a
};
struct DepthState {
    Format format = Format::Undefined;  // Undefined: the pass has no depth attachment
    CompareOp compare = CompareOp::Always;
    bool writeEnabled = false;
};

struct RenderPipelineDesc {
    ShaderStageDesc vertex;
    ShaderStageDesc fragment;                            // module null: no fragment stage (depth only)
    std::span<BindGroupLayout* const> bindGroupLayouts;  // index == group
    std::span<const VertexBufferLayout> vertexBuffers;   // index == setVertexBuffer slot
    std::span<const ColorTargetState> colorTargets;
    DepthState depth;
    CullMode cullMode = CullMode::None;
    uint32_t sampleCount = 1;
    const char* label = "";
};
class RenderPipeline {
public:
    virtual ~RenderPipeline() = default;
};

struct ComputePipelineDesc {
    ShaderStageDesc compute;  // threads per group come from the module's ShaderEntryPoint
    std::span<BindGroupLayout* const> bindGroupLayouts;
    const char* label = "";
};
class ComputePipeline {
public:
    virtual ~ComputePipeline() = default;
};

// ---------------------------------------------------------------------------------------------------------------------
// Recording
// ---------------------------------------------------------------------------------------------------------------------

enum class LoadOp : uint8_t { Clear, Load, DontCare };
enum class StoreOp : uint8_t { Store, Discard };

struct ColorAttachment {
    Texture* texture = nullptr;
    Texture* resolveTarget = nullptr;  // single-sample texture receiving the box-filter average, or null
    LoadOp load = LoadOp::Clear;
    StoreOp store = StoreOp::Store;
    double clear[4] = {0, 0, 0, 0};  // integer formats take the values as integers
};
struct DepthAttachment {
    Texture* texture = nullptr;
    LoadOp load = LoadOp::Clear;
    StoreOp store = StoreOp::Store;
    float clear = 0.0f;
    bool readOnly = false;  // depth test without writes; the texture may also be bound as a Texture in this pass
};

struct RenderPassDesc {
    std::span<const ColorAttachment> color;
    DepthAttachment depth;
    std::span<BindGroup* const> bindGroups;  // every group the pass will set
    std::span<Buffer* const> vertexBuffers;  // every buffer the pass will pass to setVertexBuffer
    std::span<Buffer* const> indexBuffers;   // every buffer the pass will pass to setIndexBuffer
    const char* label = "";
};
struct ComputePassDesc {
    std::span<BindGroup* const> bindGroups;  // every group the pass will set
    const char* label = "";
};

enum class IndexType : uint8_t { Uint16, Uint32 };

// Inside a pass: setPipeline first; setPipeline unbinds every bind group, so groups are set after it (vertex and index
// buffers stay bound). A draw or dispatch needs every group its entry points touch and every vertex slot of its
// layout set.
class RenderPass {
public:
    virtual ~RenderPass() = default;
    virtual void setPipeline(RenderPipeline*) = 0;
    virtual void setBindGroup(uint32_t index, BindGroup*) = 0;
    virtual void setVertexBuffer(uint32_t slot, Buffer*, uint64_t offset = 0) = 0;
    virtual void setIndexBuffer(Buffer*, IndexType, uint64_t offset = 0) = 0;
    virtual void setViewport(float x, float y, float w, float h, float minDepth = 0, float maxDepth = 1) = 0;
    virtual void setScissor(uint32_t x, uint32_t y, uint32_t w, uint32_t h) = 0;
    virtual void draw(uint32_t vertexCount, uint32_t instanceCount = 1, uint32_t firstVertex = 0,
                      uint32_t firstInstance = 0) = 0;
    virtual void drawIndexed(uint32_t indexCount, uint32_t instanceCount = 1, uint32_t firstIndex = 0,
                             int32_t baseVertex = 0, uint32_t firstInstance = 0) = 0;
    virtual void end() = 0;
};

class ComputePass {
public:
    virtual ~ComputePass() = default;
    virtual void setPipeline(ComputePipeline*) = 0;
    virtual void setBindGroup(uint32_t index, BindGroup*) = 0;
    virtual void dispatch(uint32_t groupsX, uint32_t groupsY = 1, uint32_t groupsZ = 1) = 0;
    virtual void end() = 0;
};

// One CommandEncoder becomes one submission. A device records one encoder at a time (beginCommands while another is
// open is an error). Passes are recorded one at a time (a pass is valid until its end()); copies and timestamps are
// recorded between passes. An encoder of Queue::Copy records copies only (a pass is an error) and no timestamps, and
// copies only colour textures, to buffer offsets that are multiples of 4 (a transfer-only queue's limits, kept on every
// backend so a copy encoder that works on one works on all).
class CommandEncoder {
public:
    virtual ~CommandEncoder() = default;
    virtual RenderPass* beginRenderPass(const RenderPassDesc&) = 0;
    virtual ComputePass* beginComputePass(const ComputePassDesc&) = 0;
    // Whole single-sample texture -> buffer rows of bytesPerRow (a multiple of 256) from dstOffset.
    virtual void copyTextureToBuffer(Texture* src, Buffer* dst, uint64_t dstOffset, uint32_t bytesPerRow) = 0;
    virtual void copyBufferToBuffer(Buffer* src, uint64_t srcOffset, Buffer* dst, uint64_t dstOffset, uint64_t size) = 0;
    // Zero-fill; offset and size multiples of 4.
    virtual void clearBuffer(Buffer*, uint64_t offset, uint64_t size) = 0;
    // A GPU timestamp after everything recorded so far. Returns its index among this submission's timestamps
    // (0, 1, 2, ...), read with Device::readTimestamps once the submission completed; ~0u when !Caps::timestamps.
    virtual uint32_t writeTimestamp() = 0;
};

// ---------------------------------------------------------------------------------------------------------------------
// Device
// ---------------------------------------------------------------------------------------------------------------------

enum class Backend : uint8_t { Vulkan, Metal };
const char* backendName(Backend);  // "vulkan", "metal"

struct Caps {
    Backend backend = Backend::Vulkan;
    std::string adapter;        // device name
    std::string driverVersion;  // with the adapter and backend, the device fingerprint of the render epoch (FD6)
    bool validation = false;    // the backend's validation is active (Vulkan validation with synchronisation
                                // validation; the Metal debug layer with shader validation)
    bool timestamps = false;    // writeTimestamp records GPU time that brackets the work (false on KosmicKrisp, whose
                                // timestamps do not)
    bool postDepthCoverage = false;  // fragment coverage after the early depth test (patch post_depth_coverage);
                                     // a module that uses it is refused where this is false
    uint32_t sampleCounts = 1;  // bit value == count: the counts usable for colour, integer and depth attachments
                                // and per-sample loads
    uint64_t maxStorageBufferBindingSize = 0;
    bool copyQueue = false;     // Queue::Copy runs on a queue of its own (DeviceOptions::copyQueue, and a device with a
                                // transfer-only queue: the L4; not Apple GPUs, where a second queue has no engine of
                                // its own). Otherwise copy encoders run on the main queue, with the same results.
};

using SubmitSerial = uint64_t;  // 0 is never a submission

// The queue an encoder's submission runs on. Work on the two queues is ordered by what the passes and copies declare,
// like work on one: the backend derives the waits.
enum class Queue : uint8_t { Main, Copy };

// How the backend synchronises (C1 FD7: synchronisation is proved by identity). Derived is the default and the only
// mode for rendering; every other mode is for tests only.
enum class SyncMode : uint8_t {
    Derived,         // derived from the declarations: stage-precise dependencies only where a hazard is; submit never
                     // blocks
    Oracle,          // test-only, conservative: a full barrier before every pass and copy, one queue (Caps::copyQueue
                     // is false), and submit BLOCKS until the submission completes (one frame in flight)
    DropBarriers,    // negative control: derived, but no dependency is recorded (layout changes are, unsynchronised)
    DropQueueWaits,  // negative control: derived, but no queue waits on the other
};

// What the backend recorded to synchronise (Device::syncCounters), by kind. Counted when recorded.
struct SyncCounters {
    uint64_t passes = 0;                 // passes and copies recorded
    uint64_t barriers = 0;               // barriers recorded before passes, copies and uploads (on Vulkan one
                                         // vkCmdPipelineBarrier2, on Metal one queue barrier)
    uint64_t fullBarriers = 0;           // of those, from every stage to every stage (oracle mode only)
    uint64_t memoryDependencies = 0;     // stage-precise dependencies that make writes visible
    uint64_t executionDependencies = 0;  // stage-precise dependencies that only order (write after read)
    uint64_t layoutTransitions = 0;      // Vulkan image layout changes
    uint64_t hostBarriers = 0;           // GPU writes made visible to mapRead at the end of a submission
    uint64_t queueWaits = 0;             // submissions that wait for the other queue
    uint64_t stagingChunks = 0;          // upload staging chunks allocated (pooled: flat once frames repeat)
};

struct DeviceOptions {
    bool validation = true;  // Vulkan: Khronos validation + synchronisation validation. Metal: requires the debug
                             // layer and shader validation from the environment (MTL_DEBUG_LAYER=1,
                             // MTL_SHADER_VALIDATION=1), which Metal reads when the process starts
    const char* adapter = "";  // Vulkan: substring of the wanted device name ("": the first discrete GPU, else the first)
    // Receives each error's message (also counted by errorCount), on any thread. Unset: the first 50 go to stderr.
    std::function<void(const char* message)> onError;
    SyncMode sync = SyncMode::Derived;
    bool copyQueue = false;  // a copy queue where the device has one (Caps::copyQueue); output-neutral, like frames
                             // in flight, and proved so by the battery
};

class Device {
public:
    virtual ~Device() = default;
    virtual const Caps& caps() const = 0;

    virtual Texture* createTexture(const TextureDesc&) = 0;
    virtual Buffer* createBuffer(const BufferDesc&) = 0;
    virtual Sampler* createSampler(const SamplerDesc&) = 0;
    virtual BindGroupLayout* createBindGroupLayout(const BindGroupLayoutDesc&) = 0;
    virtual BindGroup* createBindGroup(const BindGroupDesc&) = 0;
    virtual ShaderModule* createShaderModule(const ShaderModuleDesc&) = 0;  // null (and an error) if rejected
    virtual RenderPipeline* createRenderPipeline(const RenderPipelineDesc&) = 0;
    virtual ComputePipeline* createComputePipeline(const ComputePipelineDesc&) = 0;

    // Destruction does not block: the backend releases the object once every submission made so far has completed.
    // The caller must not use it again.
    virtual void destroy(Texture*) = 0;
    virtual void destroy(Buffer*) = 0;
    virtual void destroy(Sampler*) = 0;
    virtual void destroy(BindGroupLayout*) = 0;
    virtual void destroy(BindGroup*) = 0;
    virtual void destroy(ShaderModule*) = 0;
    virtual void destroy(RenderPipeline*) = 0;
    virtual void destroy(ComputePipeline*) = 0;

    // Uploads, ordered after every submission made before the call and before the next one; the caller's memory may
    // be reused on return. writeTexture fills a whole single-sample kTexCopyDst texture from rows of bytesPerRow; a
    // texture the open encoder already uses cannot be its target (an error: the upload would land before that use).
    virtual void writeBuffer(Buffer*, uint64_t offset, const void* data, uint64_t size) = 0;
    virtual void writeTexture(Texture*, const void* data, uint32_t bytesPerRow) = 0;

    // The encoder is consumed by submit, which returns its serial (increasing over both queues) and never blocks.
    virtual CommandEncoder* beginCommands(Queue queue = Queue::Main) = 0;
    virtual SubmitSerial submit(CommandEncoder*) = 0;
    virtual bool completed(SubmitSerial) = 0;  // that submission and every earlier one (on either queue) have completed
    virtual void wait(SubmitSerial) = 0;       // blocks until completed(serial)
    // Calls fn once, on a device-owned thread, after completed(serial), without blocking the caller. fn must not call
    // into the Device. Callbacks run one at a time; callbacks registered in serial order run in that order.
    virtual void notifyCompleted(SubmitSerial, std::function<void()> fn) = 0;

    // A kBufReadback buffer's contents, valid once the submission that last wrote it has completed.
    virtual const void* mapRead(Buffer*) = 0;
    // The timestamps the submission's encoder wrote, in nanoseconds on one GPU clock, indexed as writeTimestamp
    // returned them. Only after completed(serial): otherwise false and an error. A submission's timestamps stay
    // readable until 256 later submissions have completed.
    virtual bool readTimestamps(SubmitSerial, std::span<uint64_t> outNanoseconds) = 0;

    // Validation, device and interface-rule errors seen so far. A conformance run requires 0.
    virtual uint32_t errorCount() = 0;
    // What the backend has recorded to synchronise so far (instrumentation; no pass needs it).
    virtual SyncCounters syncCounters() const = 0;
};

// The backends compiled into this build: Vulkan everywhere, Metal on macOS.
std::span<const Backend> builtBackends();
// Null (with the reason on stderr) when the backend is not built or no device supports it.
std::unique_ptr<Device> createDevice(Backend, const DeviceOptions& = {});

}  // namespace palladion::rhi
