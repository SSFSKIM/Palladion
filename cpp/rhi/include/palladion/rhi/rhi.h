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
//     storage-texture binding is a write; a writable storage-buffer binding is a write. A native pass
//     (CommandEncoder::beginNativePass, the only way to reach a backend's own API) names each resource with its access
//     and the stages that touch it (NativePassDesc), and the backend derives its synchronisation the same way. An
//     array binding is a resource table: its resources are read-only from the moment the group is created (any later
//     write, upload included, is an error), the first pass that declares the group waits for their earlier writes,
//     and no later use of them through the table is tracked. A table cannot hold what can be handed off (rule 3).
//     A pass or copy whose declaration breaks a rule on its resources (one in two states, a handed-off resource, a
//     table's resource written, an exported buffer on the copy queue) is refused: nothing is recorded, beginRenderPass,
//     beginComputePass and beginNativePass return null, and the error is counted.
//     The backends derive, per resource, only the dependencies a hazard needs (read after write, write after write,
//     write after read, Vulkan layout changes), at the stages that touch it, and nothing where there is none; across
//     the copy queue they derive the waits of one queue on the other the same way. Device::syncCounters shows what
//     they recorded. DeviceOptions::sync keeps the conservative oracle mode, against which every path is tested for
//     bit-identical frames (synchronisation validation cannot see what a wrong derivation misses).
//  2. Device::submit returns a serial and never blocks (the one exception is the test-only SyncMode::Oracle, whose submit
//     waits for the submission to complete; the default, SyncMode::Derived, never does). Completion is waited on (wait) or notified (notifyCompleted)
//     per serial; a submission that failed on the GPU is never taken for one that completed: wait throws, the
//     notification carries the outcome, mapRead and readTimestamps refuse its results. GPU timestamps belong to the submission whose encoder wrote them and are readable only once that
//     serial has completed. Frame slots belong to the renderer, which holds them with palladion/rhi/frames.h.
//  3. A hand-off to a hardware encoder states which side holds a surface or buffer when (C1 FD12). The renderer holds
//     a resource until an encoder hands it off (CommandEncoder::handOff); from then on any use of it is an error until
//     an encoder takes it back (CommandEncoder::takeBack). The consumer holds it from the completion of the
//     submission that handed it off: on Metal observed on the CPU (completed, notifyCompleted: VideoToolbox takes no
//     GPU fence), on Vulkan by waiting on the exported timeline (exportTimeline) for that serial. The renderer takes it
//     back only once the consumer has released it (the encoder returned that frame and let go of its input): the
//     completion proves the producer finished, not that the consumer did. A handed-off resource cannot be destroyed
//     (an error) until it has been taken back and that encoder submitted, and an upload into it (writeBuffer,
//     writeTexture) is refused until then too: uploads run before the encoder that takes it back.
//
// Everything a pass writes (attachments stored, writable bindings, copy destinations) is visible to every later pass
// and copy of the same device, and to the CPU through mapRead once the writing submission has completed.
//
// Rules on the user (each is what the backends need to agree; S3 findings sections 4 and 6):
//  * Inside one pass a texture is an attachment or a binding, never both; a read-only depth attachment may also be bound
//    as a Texture. Checked: an error otherwise. A view (createTextureView) is its texture here and for
//    synchronisation, whatever mips and layers it selects: a pass that reads one mip and writes the next does so
//    through storage bindings (a texture with storage usage is in one state for every shader access).
//  * An attachment, a copy source and the target of writeTexture are one mip of one layer: a single-mip, single-layer
//    texture or a view of one. A cube view is made of a Cube texture.
//  * An index into an array binding that may differ between the invocations of one draw or dispatch is marked
//    NonUniformResourceIndex(i) in Slang; both backends then index tables of textures, read-only storage buffers and
//    samplers non-uniformly (Vulkan's descriptor-indexing features for them are required by the capability manifest;
//    Metal argument buffers index freely).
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
//    toolchain checks this per group, not per binding. They also include every group the entry points' Metal code
//    declares (ShaderEntryPoint::declaredGroups), used or not, on every backend: Slang's Metal output gives an entry
//    function all of its module's ParameterBlocks, and the Metal debug layer aborts on one left unbound wherever the
//    Metal compiler keeps it. A pass whose entry points use different groups keeps them in different modules, or sets
//    the groups it does not use (a draw or dispatch requires only the groups its entry points touch, and Metal keeps
//    one argument table per device, so a group left unset runs on whatever an earlier pass bound there).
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
// callbacks of notifyCompleted may run on any thread, and so may createShaderModule, createRenderPipeline and
// createComputePipeline, concurrently with recording (pipelines are created off the render thread).
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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
    kBufExport = 1u << 7,    // its memory can be exported to an encoder (Device::exportMemory, Caps::externalMemory);
                             // used on the main queue only
};

enum ShaderStage : uint32_t { kStageVertex = 1u << 0, kStageFragment = 1u << 1, kStageCompute = 1u << 2 };

enum class TextureDimension : uint8_t {
    D2,       // Texture2D: one layer
    D2Array,  // Texture2DArray: arrayLayers layers
    Cube,     // TextureCube: six layers (+x, -x, +y, -y, +z, -z), square
};

struct TextureDesc {
    Format format = Format::Undefined;
    uint32_t width = 0, height = 0;  // of mip 0
    uint32_t sampleCount = 1;  // a count in Caps::sampleCounts
    uint32_t usage = 0;        // TextureUsage bits
    const char* label = "";
    uint32_t mipLevels = 1;    // each half the size of the one before, rounded down, at least 1 (single-sample only)
    uint32_t arrayLayers = 1;  // D2: 1; Cube: 6; D2Array: any (single-sample only beyond 1)
    TextureDimension dimension = TextureDimension::D2;
};

// A view selects mips and layers of a texture and how shaders see them (Device::createTextureView). It has its
// texture's format, sample count and usage; its desc gives the size of its first mip and its own counts.
struct TextureViewDesc {
    TextureDimension dimension = TextureDimension::D2;
    uint32_t baseMip = 0, mipLevels = 1;
    uint32_t baseLayer = 0, arrayLayers = 1;
    const char* label = "";
};

// A surface owned by another API that a texture can be made over (Device::importTexture, Caps::externalImages).
struct ExternalImage {
    void* ioSurface = nullptr;  // Metal: an IOSurfaceRef, which the texture does not retain
    uint32_t plane = 0;         // its plane (an NV12 surface: 0 luma as R8Unorm, 1 chroma as RG8Unorm at half size)
};

// A buffer's memory exported to another API (Device::exportMemory): an opaque POSIX file descriptor the caller owns
// (on Linux, to cuImportExternalMemory as CU_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD, or to vkAllocateMemory).
struct ExportedMemory {
    int fd = -1;
    uint64_t size = 0;       // of the allocation, at least the buffer's size
    bool dedicated = false;  // a dedicated allocation (CUDA_EXTERNAL_MEMORY_DEDICATED)
    // For a Vulkan importer on the same physical device, which must match the exporter's: the VkBufferUsageFlags of
    // the buffer (an importing dedicated buffer is created with them, the same size, exclusive sharing and the opaque
    // fd handle type) and the allocation's memory type index.
    uint32_t vulkanUsage = 0;
    uint32_t memoryTypeIndex = 0;
};

struct BufferDesc {
    uint64_t size = 0;
    uint32_t usage = 0;  // BufferUsage bits
    const char* label = "";
};

enum class Filter : uint8_t { Nearest, Linear };
enum class AddressMode : uint8_t { ClampToEdge, Repeat };
enum class CompareOp : uint8_t { Never, Less, Equal, LessEqual, Greater, NotEqual, GreaterEqual, Always };
struct SamplerDesc {
    Filter minFilter = Filter::Linear, magFilter = Filter::Linear;
    AddressMode addressU = AddressMode::ClampToEdge, addressV = AddressMode::ClampToEdge;
    const char* label = "";
    Filter mipFilter = Filter::Nearest;  // between mips
    AddressMode addressW = AddressMode::ClampToEdge;
    float minLod = 0.0f, maxLod = 1000.0f;
    // A comparison sampler (SamplerComparisonState: SampleCmp and SampleCmpLevelZero compare against the reference with
    // `compare`); a sampler bound where a shader compares must be one, and one bound where it samples must not.
    bool comparison = false;
    CompareOp compare = CompareOp::Less;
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
    TextureDimension dimension = TextureDimension::D2;  // Texture and StorageTexture: how shaders see the texture
    // 0: one resource. n > 0: an array binding of n elements (Texture2D t[n]: a resource table; Texture,
    // StorageBufferReadOnly and Sampler only), given element by element (BindGroupEntry::arrayElement).
    uint32_t arrayCount = 0;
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
    Texture* texture = nullptr;     // a texture or a view of the binding's dimension
    Sampler* sampler = nullptr;
    uint32_t arrayElement = 0;      // of an array binding
};
struct BindGroupDesc {
    BindGroupLayout* layout = nullptr;
    std::span<const BindGroupEntry> entries;  // one per layout entry, and per element of an array binding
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
    TextureDimension dimension = TextureDimension::D2;
    uint32_t arrayCount = 0;
};

// An entry point of a module, with what the backends need beside the code (generated from Slang reflection by
// tools/shaders; a module made another way, such as K8's generated kernels, fills the same fields).
struct ShaderEntryPoint {
    const char* name = "";
    ShaderStage stage = kStageVertex;
    uint32_t threadsPerGroup[3] = {1, 1, 1};     // compute: the shader's [numthreads]
    std::span<const ShaderBindingUse> bindings;  // every binding the entry point touches; copied by createShaderModule
    // Bit g: the entry point's Metal code takes group g's argument buffer, touched or not (generated by tools/shaders
    // from the entry functions of both Metal routes). 0 for a module whose Metal code takes only what it touches.
    uint32_t declaredGroups = 0;
};

// One compiled module: SPIR-V words for Vulkan, Metal Shading Language text for Metal (compiled at run time). Built
// from a palladion/rhi/shader.h ShaderSource with createShaderModule(Device&, const ShaderSource&).
struct ShaderModuleDesc {
    std::span<const uint8_t> code;
    std::span<const ShaderEntryPoint> entryPoints;
    const char* label = "";
    // Metal only, instead of code: one MSL text per entry point, in entryPoints order, each compiled on its own (the
    // SPIRV-Cross route).
    std::span<const std::string_view> codePerEntry;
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
    // Depth bias, added to each fragment's depth before the test and the write: constant * r + slopeScale * m, where m
    // is the primitive's largest depth slope in x or y and r the format's smallest step near the primitive's depth
    // (2^(e - 23) for Depth32Float, e the exponent of its largest depth), limited to clamp in size when clamp != 0.
    // A nonzero clamp needs Vulkan's depthBiasClamp feature (manifest entry depthBiasClamp); without it the pipeline is
    // refused.
    float depthBias = 0.0f, depthBiasSlopeScale = 0.0f, depthBiasClamp = 0.0f;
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
    // Resources that more than one of this pass's draws accesses, at least one of them writing, without a
    // race: no location one draw writes is read or written by another draw of the pass, or the locations
    // they share are touched only by atomic operations. Naming one is its author's statement of that, with the
    // reason in a comment at the call site. It affects validation only: a synchronisation-validation report whose
    // two accesses are of a named resource and inside this one pass is counted, not an error (Vulkan; the counts
    // per pass are printed when the device is destroyed). Every other report stays an error. Empty by default.
    std::span<Buffer* const> raceFreeBuffers{};
    std::span<Texture* const> raceFreeTextures{};
};
struct ComputePassDesc {
    std::span<BindGroup* const> bindGroups;  // every group the pass will set
    const char* label = "";
    // Resources that more than one of this pass's dispatches accesses, at least one of them writing, without a
    // race: no location one dispatch writes is read or written by another dispatch of the pass, or the locations
    // they share are touched only by atomic operations. Naming one is its author's statement of that, with the
    // reason in a comment at the call site. It affects validation only: a synchronisation-validation report whose
    // two accesses are of a named resource and inside this one pass is counted, not an error (Vulkan; the counts
    // per pass are printed when the device is destroyed). Every other report stays an error. Empty by default.
    std::span<Buffer* const> raceFreeBuffers{};
    std::span<Texture* const> raceFreeTextures{};
};

// What a native pass touches, and where (FD7 rule 1 for code written against a backend's own API).
enum NativeStage : uint32_t {
    kNativeVertexInput = 1u << 0,  // vertex and index fetch
    kNativeVertex = 1u << 1,
    kNativeFragment = 1u << 2,
    kNativeCompute = 1u << 3,
    kNativeColorAttachment = 1u << 4,
    kNativeDepthAttachment = 1u << 5,
    kNativeCopy = 1u << 6,
    kNativeTile = 1u << 7,  // Metal tile functions (tile kernels, imageblocks): a writer stage like the others
};
enum class Access : uint8_t { Read, Write };  // Write: the pass may also read it
struct NativeUse {
    Texture* texture = nullptr;  // a texture or a view, or
    Buffer* buffer = nullptr;
    Access access = Access::Read;
    uint32_t stages = 0;  // NativeStage bits: every stage of the pass that touches it
};
// Every interface resource the native pass touches, each once. On Vulkan a texture's stages and access say which one
// state it is in for the whole pass (an attachment, a copy source or destination, or a shader resource), as for
// interface passes; resources the pass creates for itself are its own business.
struct NativePassDesc {
    std::span<const NativeUse> uses;
    const char* label = "";
};
// A pass recorded with the backend's own API through the backend's native header (palladion/rhi/metal/native.h,
// palladion/rhi/vulkan/native.h), between interface passes of one encoder. It is open until end().
class NativePass {
public:
    virtual ~NativePass() = default;
    virtual void end() = 0;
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
    // A draw of zero vertices, indices or instances records nothing (it is still checked against the pass's rules).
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
    // A dispatch of zero groups records nothing (it is still checked against the pass's rules).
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
    // Whole single-sample texture -> buffer rows of bytesPerRow (a multiple of 256) from dstOffset (a multiple of the
    // texel size; of 4 for depth).
    virtual void copyTextureToBuffer(Texture* src, Buffer* dst, uint64_t dstOffset, uint32_t bytesPerRow) = 0;
    virtual void copyBufferToBuffer(Buffer* src, uint64_t srcOffset, Buffer* dst, uint64_t dstOffset, uint64_t size) = 0;
    // Zero-fill; offset and size multiples of 4.
    virtual void clearBuffer(Buffer*, uint64_t offset, uint64_t size) = 0;
    // A GPU timestamp between what was recorded before it and what is recorded after it, on the queue the encoder
    // records for (a copy-queue encoder writes none): it is written once the work recorded before it, and every earlier
    // submission's on that queue, has completed, and no work recorded after it starts before then. A submission on
    // the other queue (Caps::copyQueue) may still be running. So two of them bracket exactly the work between them,
    // whatever that work depends on. Returns its index among this submission's timestamps (0, 1, 2, ...), read with
    // Device::readTimestamps once the submission completed; ~0u when !Caps::timestamps, and ~0u with an error past
    // Caps::maxTimestampsPerSubmission in one encoder or Caps::maxTimestampsInFlight of submissions not yet
    // completed. A submission that writes none records nothing for them. Each one orders the queue: the work after it
    // waits for all the work before it, as it would not otherwise (on Metal it also ends the encoder's command buffer,
    // and the next one waits on a queue event for the sample to be written). On Metal a device takes up to 4 counter
    // heaps of 256 entries, as its timestamps need them, of the process's 32 (of any size): 8 devices can each hold
    // all of theirs.
    // Why Metal's bounds are low. Each timestamp commits a command buffer of its own, and the MTL4CommandBuffer
    // objects alive count against a limit under validation (the debug layer with shader validation): on the mini (an
    // Apple M2 Pro, macOS 27.0) the queue timed out at about 4026 of them alive, whether they were in flight together
    // or each submission had completed before the next was committed; reused once completed, 4096 commits did not
    // grow the count and completed. Without validation 4097 alive completed. Whether the count is per device or per
    // process is not measured. With T timestamps the most a submission wrote (T <= 256) and F submissions in flight:
    //   without validation the device holds at most T + 2 command buffer objects (an encoder's T + 1 and its
    //     uploads' one), reusing each once it is committed, so they do not grow with F (from the code: known);
    //   under validation it reuses none (the command allocator's rule, device_mtl.mm at poolAllocator): each is fresh,
    //     kept by its submission until the submission is collected after it completes, then let go, so the objects
    //     alive are the open encoder's T + 1 and the committed ones of submissions not yet collected (from the code);
    //   F submissions commit at most the timestamps in flight (<= 768) plus 2 F command buffers not yet completed,
    //     so the validation layer sees at most T + 2 + 768 + 2 F (about 1030 + 2 F at the caps) on the device, and
    //     more only while Metal holds a completed one past its collection.
    // So one device within both bounds stays at about a quarter of the count that failed, with few submissions in
    // flight (a frame loop keeps 1 to 3). Two cases are not measured and not bounded here: several devices in one
    // process, if the count is per process (16 devices holding 258 each reach about 4100), and F, which nothing caps.
    // On Metal a queued wait (a command queue's waitForEvent) times out. Apple documents that it does, and that a wait
    // that times out unblocks the work queued after it (MTLEvent's documentation), but not after how long: measured
    // 3.9 to 4.2 s on the mini (an Apple M2 Pro, macOS 27.0), with and without validation, for a wait on an event the
    // CPU signals with the GPU idle. A wait on an event that earlier work on the queue signals held through 5.5 s of
    // that work (the same machine, without validation: the rhi-gpu-hang job), so the time-out may not apply while the
    // work it waits for runs; that is one observation, and the check below does not rely on it. The release reports
    // nothing: no error, no feedback, no log line. Nothing whose correctness matters rests on a queued wait outlasting
    // that. writeTimestamp's ordering is the one queued wait in the backend. A timestamp whose bracket the time-out
    // broke (the next command buffer started on the GPU before the previous one ended, by their commit feedback) is
    // refused by readTimestamps, never returned.
    // On Metal a commit's feedback can also arrive late: on the mini (an Apple M2 Pro, macOS 27.0; one run, both shader
    // routes, under validation) a queued wait directly behind a commit withheld that commit's feedback until the wait
    // passed, and an empty commit between the two let it through at once. So a split submission's failed piece fails
    // the submission when Metal delivers its feedback (Device::wait): at once on every path the backend queues itself,
    // whose only queued wait (writeTimestamp's) the queue signals just before it, and within the watchdog's bound on
    // any other.
    // What a timestamp is checked against: every command buffer committed after it, of its own submission and of the
    // submissions committed before its own was seen to complete, with timestamps or without, each by the GPU start in
    // its commit feedback. A submission's last timestamp is checked like any other: with nothing committed after the
    // submission it is good once the submission's own feedback is in; with a submission committed after it, that
    // submission's start counts, timestamps or none. When the GPU completed a submission's last timestamp within 2 s
    // of the submission's first commit (by the end time in its commit feedback), every queued wait of the submission
    // was released by its signal before any can have timed out, so no later submission is needed for the check; past
    // that, readTimestamps reports the entries kTimestampNotYet until those submissions have completed. The 2 s is
    // about half the shortest release measured (3.9 s, the mini), and the on-demand rhi-gpu-hang job checks that a
    // queued wait still holds at 3 s; that premise is measured on the mini only (an Apple M2 Pro, macOS 27.0). A
    // timestamp whose check needs a GPU time Metal did not report is refused.
    // Measured cost:
    //   whole frame, a pair around each frame (pld-frame-measure --pipelined N --frame-pair, against the same with
    //     --no-timestamps: both arms make the same two submissions around each frame and wait for the second in the
    //     same place, so the difference is the two timestamps, what they order, and reading them): on palladion-l4
    //     (Vulkan, which stages the frame's uploads in both arms) one frame in flight +0.1% (f12) and +1.0%
    //     (tm-mean), three in flight +0.1% and -0.1%, each inside -4.4..+3.5% round to round. On Metal (the mini,
    //     an Apple M2 Pro, load 3-5, 4 rounds) three in flight +0.2% (f12) and +0.7% (tm-mean), each inside
    //     +0.0..+0.8%, the arms staging alike (0.97 and 1.00 a frame). With one in flight Metal has no figure: the
    //     arms' upload paths differ (the frame writes its uniforms in place when nothing is in flight, else stages
    //     them, and the timestamp arm's first submission is more often still running; 0.53-0.79 against 0.00 a
    //     frame), so that difference is not the timestamps alone;
    //   a pair around each short pass (0.08 to 0.24 ms each), on Metal: on the mini (an Apple M2 Pro, load 3) 1.8 to
    //     5.6 us of GPU time a timestamp, +3.2 to +8.3% over 9 or 30 such passes; on an Apple M1 Max under other load
    //     14 to 21 us, +17 to +40%;
    //   CPU, a commit per timestamp on Metal: about 0.02 ms on the mini without validation (4097 in 0.069 s), about
    //     0.14 ms on an Apple M1 Max; under validation 0.2 to 0.4 ms on the mini, rising with the command buffers
    //     alive.
    virtual uint32_t writeTimestamp() = 0;

    // The native seam: a pass recorded with the backend's own API, which declares what it touches (null and an error
    // when the declaration is refused). Its writes are visible to later passes like an interface pass's.
    virtual NativePass* beginNativePass(const NativePassDesc&) = 0;

    // Hand-off (rule 3), on an encoder of Queue::Main: an imported texture (Metal) or a kBufExport buffer (Vulkan)
    // passes to the consumer when this submission completes, and is not used again until takeBack. takeBack, on a
    // later encoder, returns it to the renderer once the consumer has released it; the submission that handed it off
    // must have completed.
    virtual void handOff(Texture*) = 0;
    virtual void handOff(Buffer*) = 0;
    virtual void takeBack(Texture*) = 0;
    virtual void takeBack(Buffer*) = 0;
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
    uint32_t maxTextureDimension2D = 0;  // the largest width and height of a texture; createTexture refuses a larger
                                         // one with an error (Vulkan: maxImageDimension2D; Metal, which has no query:
                                         // 16384, the limit Apple's feature set tables give every Metal 4 family)
    uint32_t maxTimestampsPerSubmission = 0;  // writeTimestamp refuses more in one encoder: 256 on Metal, 4096 on
                                              // Vulkan (writeTimestamp says why)
    uint32_t maxTimestampsInFlight = 0;       // and more of submissions not yet completed, the open encoder's
                                              // included: 768 on Metal, 4096 on Vulkan
    bool copyQueue = false;     // Queue::Copy runs on a queue of its own (DeviceOptions::copyQueue, and a device with a
                                // transfer-only queue: the L4; not Apple GPUs, where a second queue has no engine of
                                // its own). Otherwise copy encoders run on the main queue, with the same results.
    bool tileMemory = false;    // Metal 4 tile pipelines, imageblocks and memoryless attachments for native passes
    bool externalImages = false;  // importTexture over an IOSurface (Metal)
    bool externalMemory = false;  // exportMemory and exportTimeline as opaque file descriptors (Vulkan on Linux)
    uint8_t deviceUuid[16] = {};  // with externalMemory: the device a consumer must open (CUDA's device UUID)
    uint32_t subgroupSize = 0;    // threads per SIMD group in compute (32 on every device the battery ran on)
    uint32_t maxArrayCount = 0;   // elements of an array binding (BindGroupLayoutEntry::arrayCount)
    bool spirvCrossMsl = false;   // Metal: shader modules use the SPIRV-Cross route (DeviceOptions::spirvCrossMsl)
    // The capability manifest, checked when the device was created (a device lacking a required entry is refused):
    // what the renderer's passes need of it (Tier 1's features, the standard 4x sample positions) and what else
    // differs by device, as (name, value) pairs in a fixed order.
    std::vector<std::pair<std::string, std::string>> manifest;
};

// Pipelines created from the disk cache (DeviceOptions::pipelineCache) and compiled anew.
struct PipelineCacheStats {
    uint64_t hits = 0, misses = 0;
};

using SubmitSerial = uint64_t;  // 0 is never a submission

// How a submission ended. Failed: the GPU reported an error for it (Metal's commit feedback names the submission), so
// nothing it wrote may be used; what it wrote includes the uploads (writeBuffer, writeTexture) that rode it, whoever
// queued them. Each submission has its own outcome: the device does not carry a failure forward to a later submission
// that read those writes, so the owner of anything written once and reused (a cache, a table uploaded once) carries it,
// asking failedBetween over the serials since it began relying on the device.
enum class SubmitOutcome : uint8_t { Completed, Failed };

// Thrown by Device::wait for a submission that failed, after the failure has reached DeviceOptions::onError.
struct SubmissionFailed : std::runtime_error {
    SubmissionFailed(SubmitSerial s, const std::string& what) : std::runtime_error(what), serial(s) {}
    SubmitSerial serial;
};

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
    // Negative controls: derived, with one known hole of the derivation reinstated each (the battery's differential
    // generator must see each; src/common.h SyncMutation says which hole).
    MutationSecondReaderUnordered,
    MutationDeclaredWriteReplaces,
    MutationLateUploadDropped,
    MutationCompletionRetiresWrites,
    MutationDeclaredWriteDropsWait,
    MutationOwnWriteMasksOtherQueue,
};

// What the backend recorded to synchronise (Device::syncCounters), by kind. Counted when recorded. A submission that
// runs nothing (writeBuffer: a refused upload) holds, on Vulkan, one full barrier in place of its work, counted in
// none of these (so fullBarriers stays the oracle's).
struct SyncCounters {
    uint64_t passes = 0;                 // passes and copies recorded
    uint64_t barriers = 0;               // barriers recorded before passes, copies and uploads (on Vulkan one
                                         // vkCmdPipelineBarrier2, on Metal one queue barrier)
    uint64_t fullBarriers = 0;           // of those, from every stage to every stage (oracle mode only)
    uint64_t layoutBarriers = 0;         // of those, derived ones that change an image's layout (Vulkan): each is
                                         // from every stage to every stage of its queue (src/common.cpp deriveOne)
    uint64_t memoryDependencies = 0;     // stage-precise dependencies that make writes visible
    uint64_t executionDependencies = 0;  // stage-precise dependencies that only order (write after read)
    uint64_t layoutTransitions = 0;      // Vulkan image layout changes
    uint64_t hostBarriers = 0;           // GPU writes made visible to mapRead at the end of a submission
    uint64_t queueWaits = 0;             // submissions that wait for the other queue
    uint64_t stagingChunks = 0;          // upload staging chunks allocated (pooled: flat once frames repeat)
    uint64_t stagingChunksFreed = 0;     // of those, released while the device lives
    // Not a count of events: the bytes of the staging chunks the device holds now. Its bound (C1 K2.h; the policy and
    // its constants are src/staging.h): after each collection (every beginCommands, and every upload that needs a new
    // chunk) the pool holds only the chunks the pending uploads use, the chunks submissions still in flight read, the
    // chunks at least one of the last 64 submissions (on either queue) read, and at most four other chunks of the
    // smallest size, 4 MiB (the floor, 16 MiB). A chunk is released only once every submission that read it has
    // completed. A device that makes no call gives nothing back until its next call or its destruction, and what it
    // then holds is what its last 64 submissions read, not the most it ever held. A new chunk is the upload's size
    // rounded up to one of eight sizes per doubling (at least 4 MiB), and an upload reuses a free chunk only of at most
    // twice that size, so a frame that grows slowly adds chunks in the log of its growth, and memory follows uploads
    // that shrink. On Metal a released chunk leaves this count at once, while its memory stays in the device's residency
    // set until the set's next commit (at the latest the next submit).
    uint64_t stagingBytesHeld = 0;
    uint64_t stagedSubmissions = 0;      // submissions whose uploads were staged and copied ahead of the encoder's
                                         // work (on Metal, writes with nothing in flight go in place instead)
};

struct DeviceOptions {
    bool validation = true;  // Vulkan: Khronos validation + synchronisation validation. Metal: requires the debug
                             // layer and shader validation from the environment (MTL_DEBUG_LAYER=1,
                             // MTL_SHADER_VALIDATION=1), which Metal reads when the process starts
    const char* adapter = "";  // Vulkan: substring of the wanted device name ("": the first discrete GPU, else the first)
    // Receives each error's message (also counted by errorCount), on any thread. Unset: the first 50 go to stderr.
    std::function<void(const char* message)> onError;
    SyncMode sync = SyncMode::Derived;
    // A copy queue where the device has one (Caps::copyQueue). On by default (C1's ruling, on K2.e's evidence: the
    // checker judged against synchronisation validation with it on and off, and its speed measured).
    bool copyQueue = true;
    // A directory for the pipeline cache, which is read when the device is created and written when it is destroyed, and by
    // Device::savePipelines ("": none). Output-neutral; the battery proves it. Keyed inside by the device and its driver. Off on Metal under
    // shader validation (MTL_SHADER_VALIDATION=1), whose instrumented pipelines do not archive; the debug layer alone
    // (MTL_DEBUG_LAYER=1, manifest entry validation=api) keeps it.
    const char* pipelineCache = "";
    // Metal: shader modules use ShaderSource::mslSpirvCross (SPIR-V through SPIRV-Cross, root I6's fallback) instead of
    // Slang's own Metal output.
    bool spirvCrossMsl = false;
};

// Autorelease pools: the Metal backend manages them itself, around every call that reaches Objective-C and on every
// thread or queue it owns or hands a block to, so callers need none on any thread.
class Device {
public:
    virtual ~Device() = default;
    virtual const Caps& caps() const = 0;

    // A texture or buffer whose descriptor breaks a rule is null with an error. So is one the device cannot allocate
    // (Vulkan; the device stays usable). On Metal creation commits no memory, so a size the GPU cannot back is not
    // refused here: its memory is committed when it is made resident, at the submission that first uses it.
    virtual Texture* createTexture(const TextureDesc&) = 0;
    // A view of a texture (not of another view). Destroy a texture's views before the texture.
    virtual Texture* createTextureView(Texture*, const TextureViewDesc&) = 0;
    // A texture over a surface another API owns (Caps::externalImages; null and an error elsewhere): single-sample,
    // one mip, D2, of the plane's size and a format matching it.
    virtual Texture* importTexture(const TextureDesc&, const ExternalImage&) = 0;
    virtual Buffer* createBuffer(const BufferDesc&) = 0;
    // A kBufExport buffer's memory, for a consumer to import (Caps::externalMemory; fd -1 and an error elsewhere).
    virtual ExportedMemory exportMemory(Buffer*) = 0;
    // The main queue's completion timeline as an opaque file descriptor the caller owns (Caps::externalMemory; -1 and
    // an error elsewhere): a timeline semaphore whose value reaches a submission's serial when that submission of the
    // main queue has completed. A consumer waits on it for the serial that handed a buffer off.
    virtual int exportTimeline() = 0;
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
    // be reused on return. writeTexture fills one mip of one layer of a single-sample kTexCopyDst texture (the texture,
    // or a view of that mip and layer) from rows of bytesPerRow; a texture the open encoder already uses cannot be its
    // target (an error: the upload would land before that use). An upload is copied into the device's staging memory
    // (SyncCounters::stagingBytesHeld), except on Metal with nothing in flight and nothing queued, where it is written in
    // place. When the staging memory it needs cannot be allocated, the pool first releases its idle chunks and tries
    // once more; failing that the upload is refused: nothing is queued, and the error is counted (errorCount,
    // DeviceOptions::onError, naming the target and the size). A refused upload fails the device's next submit call
    // (C1 K2.i), whichever encoder it consumes, however much later it comes: the one recording at the refusal, else the
    // next begun (one encoder records at a time). Every submission that call makes (on Vulkan a copy-queue encoder's
    // two: its uploads' on the main queue and its own, which waits for them) runs nothing on the GPU: not its work, not
    // the uploads queued for it, which do not land. Each completes in order and fails as a submission the GPU reported
    // does (SubmitOutcome::Failed: wait throws, notifyCompleted's outcome, failedBetween, mapRead refuses what it would
    // have written; one more error counted, naming the refusal), so nothing that read the refused upload's target
    // runs, and an owner of what is uploaded once and reused (SubmitOutcome) learns of it through failedBetween. Nothing
    // the failed submission would have written may be used, its uploads included; on Metal an upload written in place
    // before the refusal has already landed. What it used is released as if it had completed (staging memory,
    // timestamps unwritten), and the device stays usable: later uploads and submissions proceed.
    virtual void writeBuffer(Buffer*, uint64_t offset, const void* data, uint64_t size) = 0;
    virtual void writeTexture(Texture*, const void* data, uint32_t bytesPerRow) = 0;

    // The encoder is consumed by submit, which returns its serial (increasing over both queues) and never blocks.
    virtual CommandEncoder* beginCommands(Queue queue = Queue::Main) = 0;
    virtual SubmitSerial submit(CommandEncoder*) = 0;
    // That submission and every earlier one (on either queue) have finished, each completed or failed: completion
    // orders, it does not say a submission's results may be used (wait does, notifyCompleted's outcome does).
    virtual bool completed(SubmitSerial) = 0;
    // The gate before using what a submission wrote: blocks until completed(serial), then throws SubmissionFailed if
    // that submission failed (its own outcome only: an earlier failed one does not make it throw). A failure known
    // sooner throws sooner: on Metal the first error feedback of any of a split submission's command buffers fails it,
    // and wait throws then, before its other command buffers have run; completed() and the reuse of what it used
    // still wait for its real completion (settle), or for the watchdog. A caller that goes
    // on to read the submission's results (mapRead, later passes over what it wrote, a hand-off to an encoder) waits
    // with this, so a failure cannot pass unnoticed. The failure reaches DeviceOptions::onError before the throw on
    // the thread that drained it; another thread waiting on the same serial may throw before that report lands. On
    // Metal the outcome is the submission's commit feedback, waited for (bounded) once it has completed; feedback that
    // does not arrive within the bound (10 s) fails the submission, finally. The longest a reader waited for feedback
    // it found not yet in, over the Metal battery (both shader routes, debug layer and shader validation): 12.8 ms over
    // about 2,000 such waits at load average 14 to 25, 184.5 ms over about 1,650 at load average 184 to 213; no run
    // reached the bound. Its cost, provisional (the Mac was loaded): a frame waited on alone pays the feedback's delay
    // (k6-grey-card with one frame in flight, +0.135 ms median on an M1 Max); with frames in flight, and on Vulkan
    // (nothing to wait for), within noise. C1 K2's report holds the figures.
    // No wait, settle or notification blocks without bound. On Metal a device watchdog thread, whoever is waiting or
    // not, applies the feedback bound to the serials the completion event proves finished, and aborts the process
    // (crash-only) when work is outstanding and nothing has moved for 20 s, naming the oldest outstanding serial.
    // Progress is a completion, an outcome, or any commit's feedback (a submission split by timestamps reports one per
    // command buffer). The stall clock accrues only while work is outstanding, restarts at the transition from idle to
    // outstanding, and discounts a gap in its own observations (a pause of the process, or no one observing): the gap
    // neither counts toward the stall nor resets it. Why 20 s: honest work cannot go that long without completing a
    // submission, since the GPU's own watchdog cuts off a command buffer that runs too long
    // (MTL4CommandQueueErrorTimeout, seen on the M1 Max), and twice the feedback bound lets that bound decide a missing
    // feedback first. What it ends: a fault that loses both a submission's completion signal and its feedback, and a
    // failed submission whose later commits never run. On Vulkan a hang is usually a lost device, which the driver
    // reports to the wait that sees it (an abort); as the backstop, every wait and the notification thread observe the
    // same stall clock, with the same 20 s, and abort the same way. On Vulkan a single submission that runs over
    // kStallBound is aborted: ours is the only watchdog on a headless driver (headless NVIDIA has none of its own),
    // progress on another queue does not count, and kStallBound stays 20 s for Phase 1 (a phase that needs longer
    // changes the constant). Each abort names the serial, its queue and the stall time observed, so slow healthy work
    // can be told from a hang. So no call blocks without bound, by the code, on both backends. The Vulkan abort is not
    // exercised by a test: holding a submission outstanding there needs a hook that does not exist, and a real GPU hang
    // is not provoked.
    virtual void wait(SubmitSerial) = 0;
    // Whether any submission with a serial in (after, through] failed: blocks until completed(through) and every such
    // outcome is known (as wait). For an owner of state written once and reused across submissions (SubmitOutcome),
    // over the serials since it first relied on the device (lastSubmitted when it was made). The failures were
    // reported to DeviceOptions::onError.
    virtual bool failedBetween(SubmitSerial after, SubmitSerial through) = 0;
    // The serial the last submit returned (0: none yet).
    virtual SubmitSerial lastSubmitted() const = 0;
    // Blocks until completed(serial) and says nothing of the outcome: for ordering only, before reusing, taking back or
    // releasing what the submission used (frame slots, a take-back, destruction). Never the gate before reading what
    // it wrote: that is wait.
    virtual void settle(SubmitSerial) = 0;
    // Calls fn once with the submission's outcome, on a device-owned thread, after completed(serial), without blocking
    // the caller. fn must not call into the Device. Callbacks run one at a time; callbacks registered in serial order
    // run in that order.
    virtual void notifyCompleted(SubmitSerial, std::function<void(SubmitOutcome)> fn) = 0;

    // A kBufReadback buffer's contents. The invariant: a mapping exists only when every submission from the buffer's
    // earliest surviving writer (the last that wrote all of it; byte ranges are not tracked) through its last writer
    // has a known outcome and none failed. So mapRead first blocks until the last writer has completed (as settle) and
    // its outcome and the earlier ones are known; it returns null, with an error, when any of them failed, and that
    // submission's bytes never reach the caller. A pointer kept from an earlier call is the same mapping, but only a
    // call made after the last write vouches for the bytes; a write recorded and not yet submitted is the caller's to
    // wait for.
    virtual const void* mapRead(Buffer*) = 0;
    // The timestamps the submission's encoder wrote, in nanoseconds on one GPU clock, indexed as writeTimestamp
    // returned them. Only after completed(serial), and only for a submission that did not fail: otherwise false and an
    // error. A submission's timestamps stay readable until 256 later submissions have completed. Neither 0 nor
    // kTimestampNotYet is ever a timestamp. True when every entry was read. False otherwise, in two cases. With an
    // error counted (not completed, failed, no timestamps, expired, a backend fault) every entry reads 0. With none,
    // every entry that is not a good figure reads 0 when it is refused for good (on Metal, its bracket a queued wait's
    // time-out broke: writeTimestamp), or kTimestampNotYet when its check waits for a later submission to complete (on
    // Metal only, past 2 s: writeTimestamp); read it again then, and after Device::wait on the device's last submission
    // no entry reads kTimestampNotYet. A refused timestamp is neither the caller's error nor the device's, so
    // errorCount does not move: a pass that ran past the time-out rendered right, and only its timing is lost.
    virtual bool readTimestamps(SubmitSerial, std::span<uint64_t> outNanoseconds) = 0;
    static constexpr uint64_t kTimestampNotYet = ~0ull;

    // Validation, device and interface-rule errors seen so far. A conformance run requires 0.
    virtual uint32_t errorCount() = 0;
    // What the backend has recorded to synchronise so far (instrumentation; no pass needs it).
    virtual SyncCounters syncCounters() const = 0;
    // Pipelines found in the pipeline cache so far, and compiled anew (instrumentation).
    virtual PipelineCacheStats pipelineCacheStats() const = 0;
    // Writes the pipeline cache now, where a pipeline was compiled since the last time: for an owner that never destroys
    // its device. Not beside another call that makes pipelines. Nothing on Metal, whose system keeps a program's by itself.
    virtual void savePipelines() {}
};

// The backends compiled into this build: Vulkan everywhere, Metal on macOS.
std::span<const Backend> builtBackends();
// Null (with the reason on stderr) when the backend is not built or no device supports it.
// On NVIDIA's Linux driver (the L4), loading the driver takes static TLS that glibc never returns, and the loader
// reloads it for a Vulkan device created while the process holds no other instance: measured, the 27th such device
// failed ("libnvidia-tls.so: cannot allocate memory in static TLS block", driver 615.71), while with one device kept
// alive 400 more were created. So the first Vulkan device of a process also creates an instance without layers that
// is never destroyed (a deliberate leak, held from a global), and the drivers stay loaded for the process.
std::unique_ptr<Device> createDevice(Backend, const DeviceOptions& = {});

}  // namespace palladion::rhi
