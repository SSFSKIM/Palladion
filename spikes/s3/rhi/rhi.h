// Palladion S3 spike — the RHI interface proposal, as executed.
//
// One renderer (spikes/s3/renderer) is written once against this header and runs on three hand-written
// backends: Metal 4 (rhi/metal), Vulkan 1.3 (rhi/vulkan), and core WebGPU through Dawn's webgpu.h
// (rhi/webgpu). The shape is core WebGPU's, because root I6 makes the WebGPU backend the thin one; every
// place where Vulkan or Metal 4 differs is absorbed inside its backend and listed in the findings report
// (docs/doperpowers/ledgers/2026-12-05-p1-s3-findings.md, "RHI interface proposal").
//
// Rules the interface imposes on its user (each is a core-WebGPU rule or the union of the three APIs' needs):
//  * Work is recorded pass by pass. Inside a pass a texture is either an attachment or a binding, never both.
//  * Everything a pass wrote (attachments with StoreOp::Store, writable storage bindings, copy destinations)
//    is visible to every later pass. Backends synchronise at pass boundaries; there is no barrier API.
//  * Resources reach shaders only through immutable bind groups, at most four per pipeline. There are no
//    dynamic offsets and no push constants; per-draw data is indexed with a per-instance vertex attribute.
//  * Clip space is x right, y up, z in [0,1]; framebuffer origin is top-left; front faces are CCW by default.
//  * Buffer<->texture copies state bytesPerRow, a multiple of 256.
//  * Sample counts are 1 or 4. A multisampled texture can be an attachment and a textureLoad source, nothing else.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace rhi {

// ---------------------------------------------------------------------------------------------------------
// Formats and usages
// ---------------------------------------------------------------------------------------------------------
enum class Format : uint32_t {
    Undefined,
    R8Unorm, RGBA8Unorm, RGBA8UnormSrgb, RGBA8Uint,
    R16Uint, RG16Uint, R16Float, RG16Float, RGBA16Float,
    R32Uint, R32Float, RG32Float, RGBA32Float,
    Depth32Float,
    // Video-surface layouts (enc-mac): what hardware video encoders read. BGRA8Unorm is the 8-bit RGB surface (CoreVideo
    // 'BGRA'); R8Unorm + RG8Unorm and R16Unorm + RG16Unorm are the Y' and CbCr planes of 8-bit and 10-bit 4:2:0
    // biplanar Y'CbCr ('420v', 'x420': 10-bit codes in the high bits of 16).
    BGRA8Unorm, RG8Unorm, R16Unorm, RG16Unorm,
};

struct FormatInfo {
    uint32_t bytesPerTexel;
    bool depth;
    bool integer;      // uint formats: no blending, no filtering, no resolve
    bool float32;      // 32-bit float colour: unfilterable and unblendable on a core WebGPU device
    const char* name;
};
const FormatInfo& formatInfo(Format f);

enum TextureUsage : uint32_t {
    kTexRenderAttachment = 1 << 0,
    kTexSampled          = 1 << 1,   // WebGPU TEXTURE_BINDING
    kTexStorage          = 1 << 2,
    kTexCopySrc          = 1 << 3,
    kTexCopyDst          = 1 << 4,
};
enum BufferUsage : uint32_t {
    kBufVertex   = 1 << 0,
    kBufIndex    = 1 << 1,
    kBufUniform  = 1 << 2,
    kBufStorage  = 1 << 3,
    kBufCopySrc  = 1 << 4,
    kBufCopyDst  = 1 << 5,
    kBufReadback = 1 << 6,   // CPU-readable after the writing submission completes (WebGPU MAP_READ|COPY_DST)
    kBufExport   = 1 << 7,   // device memory another API on this GPU imports (exportMemory; handOff/takeBack)
    kBufVideoSrc = 1 << 8,   // input of this device's VideoEncoder (NV12 rows, see VideoEncoder::encode)
};
enum ShaderStage : uint32_t { kStageVertex = 1, kStageFragment = 2, kStageCompute = 4 };

struct TextureDesc {
    Format format = Format::Undefined;
    uint32_t width = 0, height = 0;
    uint32_t sampleCount = 1;   // 1 or 4
    uint32_t usage = 0;         // TextureUsage bits
    const char* label = "";
};
struct BufferDesc {
    uint64_t size = 0;
    uint32_t usage = 0;         // BufferUsage bits
    const char* label = "";
};
enum class Filter { Nearest, Linear };
enum class AddressMode { ClampToEdge, Repeat };
struct SamplerDesc {
    Filter minFilter = Filter::Linear, magFilter = Filter::Linear;
    AddressMode addressU = AddressMode::ClampToEdge, addressV = AddressMode::ClampToEdge;
    const char* label = "";
};

class Texture  { public: virtual ~Texture() = default;  TextureDesc desc; };
class Buffer   { public: virtual ~Buffer() = default;   BufferDesc desc; };
class Sampler  { public: virtual ~Sampler() = default; };

// ---------------------------------------------------------------------------------------------------------
// Binding: at most four groups; layouts carry what core WebGPU validates and the native APIs ignore.
// ---------------------------------------------------------------------------------------------------------
constexpr uint32_t kMaxBindGroups = 4;

enum class BindingType {
    UniformBuffer,
    StorageBufferReadOnly,
    StorageBuffer,          // read-write; not visible to the vertex stage (core WebGPU)
    Texture,                // sampled or loaded
    Sampler,                // filtering
    SamplerNonFiltering,
};
enum class TextureSampleType { Float, UnfilterableFloat, Depth, Uint };

struct BindGroupLayoutEntry {
    uint32_t binding = 0;            // == index of the field in the Slang ParameterBlock struct
    uint32_t visibility = 0;         // ShaderStage bits
    BindingType type = BindingType::UniformBuffer;
    TextureSampleType sampleType = TextureSampleType::Float;  // Texture only
    bool multisampled = false;                                // Texture only
};
struct BindGroupLayoutDesc { std::span<const BindGroupLayoutEntry> entries; const char* label = ""; };
class BindGroupLayout { public: virtual ~BindGroupLayout() = default; std::vector<BindGroupLayoutEntry> entries; };

struct BindGroupEntry {
    uint32_t binding = 0;
    Buffer* buffer = nullptr; uint64_t offset = 0; uint64_t size = 0;   // size 0 = whole buffer
    Texture* texture = nullptr;
    Sampler* sampler = nullptr;
};
struct BindGroupDesc { BindGroupLayout* layout = nullptr; std::span<const BindGroupEntry> entries; const char* label = ""; };
class BindGroup { public: virtual ~BindGroup() = default; };

// ---------------------------------------------------------------------------------------------------------
// Shaders and pipelines
// ---------------------------------------------------------------------------------------------------------
// The payload is whatever the backend's shader-compilation path produced from the single Slang source:
// SPIR-V words (Vulkan), Metal Shading Language text (Metal 4), WGSL text (WebGPU).
struct ShaderModuleDesc {
    std::span<const uint8_t> code;
    const char* entryPoint = "";
    ShaderStage stage = kStageVertex;
    const char* label = "";
};
class ShaderModule { public: virtual ~ShaderModule() = default; };

enum class VertexFormat { Float2, Float3, Float4, Uint };
enum class StepMode { Vertex, Instance };
struct VertexAttribute { uint32_t location; VertexFormat format; uint32_t offset; };
struct VertexBufferLayout { uint32_t stride = 0; StepMode stepMode = StepMode::Vertex; std::span<const VertexAttribute> attributes; };

enum class CompareOp { Never, Less, Equal, LessEqual, Greater, NotEqual, GreaterEqual, Always };
enum class CullMode { None, Front, Back };
enum class BlendFactor { Zero, One, SrcAlpha, OneMinusSrcAlpha, DstAlpha, OneMinusDstAlpha };
enum class BlendOp { Add, Min, Max };   // Min/Max ignore the factors (all three APIs)
struct BlendComponent { BlendOp op = BlendOp::Add; BlendFactor src = BlendFactor::One, dst = BlendFactor::Zero; };
struct ColorTargetState {
    Format format = Format::Undefined;
    bool blendEnabled = false;
    BlendComponent color, alpha;
    uint32_t writeMask = 0xF;
};
struct DepthState {
    Format format = Format::Undefined;      // Undefined = no depth attachment
    CompareOp compare = CompareOp::Always;
    bool writeEnabled = false;
};
struct RenderPipelineDesc {
    ShaderModule* vertex = nullptr;
    ShaderModule* fragment = nullptr;
    std::span<BindGroupLayout* const> bindGroupLayouts;      // <= kMaxBindGroups; index == group == Slang ParameterBlock order
    std::span<const VertexBufferLayout> vertexBuffers;
    std::span<const ColorTargetState> colorTargets;
    DepthState depth;
    CullMode cullMode = CullMode::None;
    uint32_t sampleCount = 1;
    const char* label = "";
};
class RenderPipeline { public: virtual ~RenderPipeline() = default; };

struct ComputePipelineDesc {
    ShaderModule* compute = nullptr;
    std::span<BindGroupLayout* const> bindGroupLayouts;
    // Must equal the shader's [numthreads]. Vulkan and WebGPU read it from the shader; Metal takes it at
    // dispatch time, so the pipeline has to carry it (it comes from Slang reflection in a production build).
    uint32_t threadsPerGroup[3] = {1, 1, 1};
    const char* label = "";
};
class ComputePipeline { public: virtual ~ComputePipeline() = default; };

// ---------------------------------------------------------------------------------------------------------
// Command recording
// ---------------------------------------------------------------------------------------------------------
enum class LoadOp { Clear, Load, DontCare };   // DontCare: contents undefined at pass start (WebGPU backend clears)
enum class StoreOp { Store, Discard };

struct ColorAttachment {
    Texture* texture = nullptr;
    Texture* resolveTarget = nullptr;     // single-sample texture receiving the box-filter resolve, or null
    LoadOp load = LoadOp::Clear;
    StoreOp store = StoreOp::Store;
    double clear[4] = {0, 0, 0, 0};
};
struct DepthAttachment {
    Texture* texture = nullptr;
    LoadOp load = LoadOp::Clear;
    StoreOp store = StoreOp::Store;
    float clear = 0.0f;
    bool readOnly = false;                // depth test without writes; the texture may then also be bound for loads
};
struct RenderPassDesc {
    std::span<const ColorAttachment> color;
    DepthAttachment depth;
    const char* label = "";
};

enum class IndexType { Uint16, Uint32 };

class RenderPass {
public:
    virtual ~RenderPass() = default;
    virtual void setPipeline(RenderPipeline*) = 0;
    virtual void setBindGroup(uint32_t index, BindGroup*) = 0;
    virtual void setVertexBuffer(uint32_t slot, Buffer*, uint64_t offset = 0) = 0;
    virtual void setIndexBuffer(Buffer*, IndexType, uint64_t offset = 0) = 0;
    virtual void setViewport(float x, float y, float w, float h, float minDepth = 0, float maxDepth = 1) = 0;
    virtual void setScissor(uint32_t x, uint32_t y, uint32_t w, uint32_t h) = 0;
    virtual void draw(uint32_t vertexCount, uint32_t instanceCount = 1, uint32_t firstVertex = 0, uint32_t firstInstance = 0) = 0;
    virtual void drawIndexed(uint32_t indexCount, uint32_t instanceCount = 1, uint32_t firstIndex = 0, int32_t baseVertex = 0, uint32_t firstInstance = 0) = 0;
    virtual void end() = 0;
};

class ComputePass {
public:
    virtual ~ComputePass() = default;
    virtual void setPipeline(ComputePipeline*) = 0;
    virtual void setBindGroup(uint32_t index, BindGroup*) = 0;
    virtual void dispatch(uint32_t x, uint32_t y = 1, uint32_t z = 1) = 0;
    virtual void end() = 0;
};

// One CommandEncoder is one submission. Between passes it also records copies and GPU timestamps.
class CommandEncoder {
public:
    virtual ~CommandEncoder() = default;
    virtual RenderPass* beginRenderPass(const RenderPassDesc&) = 0;      // valid until end()
    virtual ComputePass* beginComputePass(const char* label = "") = 0;   // valid until end()
    // Single-sample colour or depth texture -> buffer, tightly packed rows of bytesPerRow (multiple of 256).
    virtual void copyTextureToBuffer(Texture* src, Buffer* dst, uint64_t dstOffset, uint32_t bytesPerRow) = 0;
    virtual void copyBufferToBuffer(Buffer* src, uint64_t srcOffset, Buffer* dst, uint64_t dstOffset, uint64_t size) = 0;
    virtual void clearBuffer(Buffer* buf, uint64_t offset, uint64_t size) = 0;   // zero-fill; offset and size multiples of 4
    // Records a GPU timestamp after everything recorded so far; no-op when !caps().timestamps.
    virtual void writeTimestamp(uint32_t index) = 0;
    // Hand-off of a kBufExport buffer to the API that imported it (a video encoder): after everything recorded so far,
    // its contents become visible to that API once this submission's serial is reached on the exported timeline; the
    // RHI does not touch it again until takeBack(). takeBack() returns it, and must precede the first later use; the
    // caller records it only after it has observed that the importing API is done with the buffer.
    virtual void handOff(Buffer*) {}
    virtual void takeBack(Buffer*) {}
};

// ---------------------------------------------------------------------------------------------------------
// Device
// ---------------------------------------------------------------------------------------------------------
struct Caps {
    std::string backend;        // "metal4", "vulkan", "webgpu"
    std::string adapter;        // device / driver description
    bool timestamps = false;    // GPU timestamps between passes (not on a core WebGPU device)
    bool float32Blend = false;  // RG32Float/RGBA32Float blendable (never on a core WebGPU device)
    bool rg32FloatMsaa = false; // RG32Float as a 4x multisampled attachment (never on core WebGPU)
    uint64_t maxStorageBufferBindingSize = 0;
    uint32_t maxColorAttachmentBytesPerSample = 0;  // 0 = unlimited (native)
    bool memoryExport = false;  // exportMemory / exportTimeline work
    bool videoEncodeHEVC = false, videoEncodeAV1 = false;   // createVideoEncoder works for that codec
    uint8_t deviceUUID[16] = {};   // identifies the GPU to an importing API (CUDA: cuDeviceGetUuid)
};

using SubmitSerial = uint64_t;

// ---------------------------------------------------------------------------------------------------------
// Video encode: the two seams a hardware encoder needs (see spikes/s3/notes/enc-l4.md)
// ---------------------------------------------------------------------------------------------------------
// 1. An encoder outside the RHI on the same GPU (NVENC through CUDA; VideoToolbox through IOSurface on Apple):
//    a kBufExport buffer's memory and the completion timeline are exported, and each frame is handed off with
//    CommandEncoder::handOff at the end of the submission that wrote it.
// 2. An encoder inside the backend (Vulkan Video): Device::createVideoEncoder, fed with kBufVideoSrc buffers.
struct ExportedMemory {
    int fd = -1;               // Linux: opaque fd, owned by the caller (the importer consumes it)
    uint64_t size = 0;         // allocation size the importer must state
    bool dedicated = false;    // the allocation is dedicated to this buffer
};

enum class VideoCodec { HEVC, AV1 };
struct VideoEncoderDesc {
    VideoCodec codec = VideoCodec::HEVC;
    uint32_t width = 0, height = 0;   // picture size; the encoder pads to its coding-block size internally
    uint32_t fps = 60;
    uint32_t gop = 60;                // key-frame period; the frames in between are P frames with one reference
    uint32_t qp = 22;                 // constant quantiser: HEVC QP, AV1 base_q_idx
    uint32_t quality = 0;             // implementation quality level, 0 = fastest
    uint32_t maxInFlight = 4;         // encodes queued before encode() blocks
};
// Input: 8-bit BT.709 limited-range Y'CbCr 4:2:0, NV12 layout in a kBufVideoSrc buffer: `height` rows of Y, then
// height/2 rows of interleaved Cb,Cr, every row `pitch` bytes (a multiple of 256).
class VideoEncoder {
public:
    virtual ~VideoEncoder() = default;
    // Queues the encode of one frame once submission `ready` (which wrote src) has completed; the wait is on the GPU.
    // src must not be rewritten until receive() has returned this frame. Thread: any one thread at a time.
    virtual bool encode(Buffer* src, uint32_t pitch, SubmitSerial ready) = 0;
    // The oldest queued frame's bitstream (HEVC: Annex B; AV1: the OBUs of one temporal unit), parameter sets or
    // sequence header included on key frames. Blocks until it is done. False when nothing is queued or on error.
    virtual bool receive(std::vector<uint8_t>& out) = 0;
};

struct MemoryStats {
    uint64_t textureBytes = 0;       // sum over live textures of width*height*samples*bytesPerTexel
    uint64_t bufferBytes = 0;        // sum over live buffers
    uint64_t peakTextureBytes = 0, peakBufferBytes = 0;
    uint64_t driverBytes = 0;        // what the driver reports for this device, when it can (0 otherwise)
};

// Memory owned outside the device that another engine of the machine reads without a copy: the hardware video
// encoder's input surfaces. Metal: `handle` is an IOSurfaceRef and `plane` one of its planes.
struct ExternalImage {
    void* handle = nullptr;
    uint32_t plane = 0;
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
    virtual ShaderModule* createShaderModule(const ShaderModuleDesc&) = 0;
    virtual RenderPipeline* createRenderPipeline(const RenderPipelineDesc&) = 0;   // null + message on stderr if rejected
    virtual ComputePipeline* createComputePipeline(const ComputePipelineDesc&) = 0;

    // Wraps an external image as a single-sample texture (render attachment, sampled, copy source, storage, as desc.usage
    // says; never kTexCopyDst). desc.format and size must match the plane's layout, which the backend checks. The texture
    // references the image's memory, not its owner's recycling, so it may be created once per image and kept across the
    // owner's reuse cycles. Contract of a hand-off to the image's consumer (the hardware encoder):
    //  * the renderer writes the texture only while it holds the image from its owner (a surface acquired from the
    //    encoder's pool and not yet handed off); the texture alone does not keep the image out of the pool;
    //  * the image is handed to the consumer only after the last submission writing it completed (wait or
    //    notifyCompleted): the consumer takes no GPU fence;
    //  * the image is written again only after the owner hands it out again (the consumer releases it when done reading).
    // Null if the backend has no import for this kind of image.
    virtual Texture* importTexture(const TextureDesc&, const ExternalImage&) { return nullptr; }

    // Destruction is deferred until every submission made so far has completed.
    virtual void destroy(Texture*) = 0;
    virtual void destroy(Buffer*) = 0;
    virtual void destroy(BindGroup*) = 0;

    // Immediate uploads, ordered before the next submit (WebGPU queue.writeBuffer / writeTexture semantics).
    virtual void writeBuffer(Buffer*, uint64_t offset, const void* data, uint64_t size) = 0;
    virtual void writeTexture(Texture*, const void* data, uint32_t bytesPerRow) = 0;   // whole single-sample texture

    // Recording and submission. The encoder is consumed by submit().
    virtual CommandEncoder* beginCommands() = 0;
    virtual SubmitSerial submit(CommandEncoder*) = 0;
    virtual void wait(SubmitSerial) = 0;          // blocks until that submission and all earlier ones completed; any thread
    // Calls fn on a device-owned thread once that submission and all earlier ones completed, without blocking the
    // caller: the hand-off of a finished frame to a consumer outside the GPU queue (the hardware encoder). fn must not
    // call into the Device. Callbacks run one at a time, each once, in no promised order across serials (a consumer that
    // needs order keeps its own queue: when serial s completed, so did every earlier one). Default: wait, then call.
    virtual void notifyCompleted(SubmitSerial s, std::function<void()> fn) { wait(s); fn(); }

    // Readback: valid after wait() on the submission that wrote the buffer; unmap before reusing it as a copy target.
    virtual const void* mapRead(Buffer*) = 0;
    virtual void unmap(Buffer*) = 0;

    // Timestamps written by submissions that have completed, in nanoseconds on one monotonic GPU clock.
    virtual bool readTimestamps(std::span<uint64_t> outNanoseconds) = 0;

    virtual MemoryStats memoryStats() = 0;
    // Number of validation or device errors the backend observed so far (Vulkan validation layer messages,
    // Metal API validation or command-buffer errors, WebGPU uncaptured errors). A conformance run requires 0.
    virtual uint32_t errorCount() = 0;

    // Video encode (see the section above). Null / false when the device was not created for it.
    virtual bool exportMemory(Buffer*, ExportedMemory&) { return false; }   // a new fd per call
    virtual int exportTimeline() { return -1; }   // fd of the timeline semaphore whose value is the SubmitSerial
    virtual VideoEncoder* createVideoEncoder(const VideoEncoderDesc&) { return nullptr; }
};

struct DeviceOptions {
    bool validation = true;     // Vulkan: Khronos validation + synchronization validation when the layer is present
    const char* adapterHint = "";  // Vulkan: substring of the wanted device name ("" = first discrete, else first)
    bool timestamps = true;     // false: caps().timestamps is false (no GPU timing, so callers that wait to read timestamps do not)
    bool exportMemory = false;  // Vulkan: external memory and semaphore fds; the completion timeline is exportable
    bool videoEncode = false;   // Vulkan: a video encode queue and the H.265 / AV1 encode extensions
};

// Each backend translation unit defines one of these; a build links the ones its platform has.
std::unique_ptr<Device> createMetal4Device(const DeviceOptions&);
std::unique_ptr<Device> createVulkanDevice(const DeviceOptions&);
std::unique_ptr<Device> createWebGPUDevice(const DeviceOptions&);

} // namespace rhi
