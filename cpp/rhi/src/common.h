// What both backends share: the error count, the base objects that carry what the interface rules need, the checks of
// those rules, and the list of resource uses a pass or copy declares, from which each backend derives its
// synchronisation (C1 FD7 rule 1). Internal to cpp/rhi.
#pragma once

#include "palladion/rhi/rhi.h"

#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace palladion::rhi::detail {

// Validation, device and interface-rule errors, with the first messages on stderr.
class Errors {
public:
    void report(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
    uint32_t count() const { return count_.load(std::memory_order_relaxed); }
    std::function<void(const char*)> sink;  // DeviceOptions::onError; set before the device is used

private:
    std::atomic<uint32_t> count_{0};
};

// What groups and pipelines need of a layout. Shared, so a layout may be destroyed before them (a backend may extend
// it with the native object, released with the last reference).
struct LayoutInfo {
    virtual ~LayoutInfo() = default;
    std::vector<BindGroupLayoutEntry> entries;
    const BindGroupLayoutEntry* find(uint32_t binding) const;
};
using LayoutRef = std::shared_ptr<const LayoutInfo>;

struct LayoutBase : BindGroupLayout {
    LayoutRef info;
};

// What one binding of a group lets shaders touch.
struct GroupResource {
    Texture* texture = nullptr;
    Buffer* buffer = nullptr;
    BindingType type = BindingType::UniformBuffer;
    uint32_t visibility = 0;
};

struct GroupBase : BindGroup {
    LayoutRef layout;
    std::vector<GroupResource> resources;  // in binding order; samplers included (no texture or buffer)
};

struct RenderPipelineBase : RenderPipeline {
    std::vector<LayoutRef> layouts;
    std::vector<uint32_t> vertexStrides;
    uint32_t sampleCount = 1;
    bool depthWrite = false;
    uint32_t usedGroups = 0;  // bit g: an entry point touches group g, which a draw then needs set
};
struct ComputePipelineBase : ComputePipeline {
    std::vector<LayoutRef> layouts;
    uint32_t usedGroups = 0;
};

// A module's entry points, with their names and binding uses copied out of the description.
struct ModuleBase : ShaderModule {
    std::vector<ShaderEntryPoint> entries;
    const ShaderEntryPoint* find(const char* name) const;
    void copyEntries(std::span<const ShaderEntryPoint>);

private:
    std::vector<std::string> names_;
    std::vector<std::vector<ShaderBindingUse>> uses_;
};

// Whether a SPIR-V module declares a capability (OpCapability), such as SampleMaskPostDepthCoverage.
constexpr uint32_t kSpirvCapPostDepthCoverage = 4447;
bool spirvDeclaresCapability(std::span<const uint8_t> spirv, uint32_t capability);

std::vector<LayoutRef> layoutRefs(std::span<BindGroupLayout* const>);
uint32_t usedGroups(const ShaderEntryPoint&);
// The pipeline's layouts cover what the entry point touches: each used binding is in the layout at its group, of its
// kind (a writable layout entry covers a read-only use), and visible to the entry point's stage.
bool checkEntryBindings(Errors&, const char* pipeline, const ShaderEntryPoint&, std::span<BindGroupLayout* const>);

// Checks of the descriptions, reported to `errors`. Each returns false when the description is unusable.
bool checkTextureDesc(Errors&, const TextureDesc&, const Caps&);
bool checkBufferDesc(Errors&, const BufferDesc&);
bool checkLayoutDesc(Errors&, const BindGroupLayoutDesc&);
// Fills group->resources from desc (the layout's entries, each bound once, with a resource of the right kind).
bool fillGroup(Errors&, const BindGroupDesc&, GroupBase* group);
bool checkCopyTextureToBuffer(Errors&, Texture* src, Buffer* dst, uint64_t dstOffset, uint32_t bytesPerRow);
bool checkCopyBufferToBuffer(Errors&, Buffer* src, uint64_t srcOffset, Buffer* dst, uint64_t dstOffset, uint64_t size);
// What an encoder of Queue::Copy adds, on every backend (a transfer-only queue copies no depth and needs 4-byte-aligned
// buffer offsets; the rule does not depend on the device, so a copy encoder that works on one backend works on all).
bool checkCopyQueueTextureToBuffer(Errors&, Texture* src, uint64_t dstOffset);
bool checkClearBuffer(Errors&, Buffer*, uint64_t offset, uint64_t size);
bool checkWriteBuffer(Errors&, Buffer*, uint64_t offset, uint64_t size);
bool checkWriteTexture(Errors&, Texture*, uint32_t bytesPerRow);

// ---------------------------------------------------------------------------------------------------------------------
// Uses: what a pass or copy touches, derived only from its declaration.
// ---------------------------------------------------------------------------------------------------------------------

enum UseStage : uint32_t {
    kUseVertexInput = 1u << 0,   // vertex and index fetch
    kUseVertexShader = 1u << 1,
    kUseFragmentShader = 1u << 2,
    kUseComputeShader = 1u << 3,
    kUseColorAttachment = 1u << 4,  // load, store, blend, resolve
    kUseDepthAttachment = 1u << 5,  // load, store, test
    kUseCopy = 1u << 6,             // copies, uploads
    kUseClear = 1u << 7,            // clearBuffer
    kUseHost = 1u << 8,             // mapRead
};

enum UseAccess : uint32_t {
    kAccVertexAttribute = 1u << 0,
    kAccIndex = 1u << 1,
    kAccUniform = 1u << 2,
    kAccShaderRead = 1u << 3,  // sampled, loaded or storage reads
    kAccShaderWrite = 1u << 4,
    kAccColorRead = 1u << 5,
    kAccColorWrite = 1u << 6,
    kAccDepthRead = 1u << 7,
    kAccDepthWrite = 1u << 8,
    kAccTransferRead = 1u << 9,
    kAccTransferWrite = 1u << 10,
    kAccHostRead = 1u << 11,
};
constexpr uint32_t kAccWrites = kAccShaderWrite | kAccColorWrite | kAccDepthWrite | kAccTransferWrite;

// The state a texture must be in for a use (Vulkan maps it to an image layout).
enum class TextureState : uint8_t { Sampled, Storage, ColorAttachment, DepthAttachment, DepthReadOnly, CopySrc, CopyDst };
// States that share an image layout on Vulkan, and so may meet in one pass (a read-only depth attachment sampled).
uint8_t layoutClass(TextureState);

struct Use {
    Texture* texture = nullptr;
    Buffer* buffer = nullptr;
    uint32_t stages = 0;  // UseStage bits
    bool write = false;
    bool discard = false;  // textures: the previous contents are not needed
    TextureState state = TextureState::Sampled;
    uint32_t access = 0;  // UseAccess bits
};

// Uses of every resource a bind group lets the given shader stages touch (ShaderStage bits). Storage textures and
// writable storage buffers are writes.
void appendGroupUses(std::vector<Use>&, const GroupBase&, uint32_t shaderStages);
void appendRenderPassUses(std::vector<Use>&, const RenderPassDesc&);
void appendComputePassUses(std::vector<Use>&, const ComputePassDesc&);
Use copySourceUse(Texture*);
Use copySourceUse(Buffer*);
Use copyDestinationUse(Buffer*);
Use clearUse(Buffer*);
Use uploadUse(Buffer*);
Use uploadUse(Texture*);  // a whole texture: the old contents are discarded

// One entry per resource: stages, accesses and writes united, `discard` only if every use discards. Returns the texture
// two of whose uses need different layouts (an error: a pass uses a texture one way), else null.
Texture* mergeUses(std::vector<Use>&);

// ---------------------------------------------------------------------------------------------------------------------
// Derived synchronisation (FD7 rule 1): per resource, what each queue has pending on it, and from a pass's merged uses
// the dependencies, layout changes and waits on the other queue that pass needs. Backends map the UseStage and
// UseAccess bits to their own (Vulkan stage and access masks; Metal stages) and record the result. A batch is what
// one submission carries: an encoder, or the uploads that run ahead of it; batches are numbered, and the backend
// resolves a batch to its queue and serial when it is submitted.
// ---------------------------------------------------------------------------------------------------------------------

constexpr uint32_t kQueues = 2;  // Queue::Main, Queue::Copy

// What one queue has pending on a resource.
struct SyncLocal {
    uint32_t writeStages = 0, writeAccess = 0;  // the last write (or layout change), when it was on this queue
    uint32_t readStages = 0;                    // stages that read it on this queue since
    struct Visible {
        uint32_t stages = 0, access = 0;
    };
    Visible visible[4];  // stage and access pairs the last write is already visible to
    uint8_t visibleCount = 0;
    bool covers(uint32_t stages, uint32_t access) const;
    void addVisible(uint32_t stages, uint32_t access);
};

// What the derivation knows of a texture or buffer, in execution order.
struct SyncCore {
    SyncLocal local[kQueues];
    uint32_t writeQueue = 0;
    uint64_t writeBatch = 0;            // the batch of the last write (0: none)
    uint64_t readBatch[kQueues] = {};   // the latest batch on each queue that read it since that write
    bool initialized = false;           // textures: the contents are defined, in `state`
    TextureState state = TextureState::Sampled;
};

// One per texture and buffer.
struct SyncState {
    SyncCore now;
    // The open encoder's use of the resource, for an upload recorded after it (uploads run before the encoder).
    uint64_t encoderBatch = 0;
    SyncCore beforeEncoder;  // the state before the encoder's first use
    uint32_t encoderQueue = 0, encoderStages = 0, encoderAccess = 0;
    bool encoderWrote = false;
};

struct Dependency {
    uint32_t srcStages = 0, srcAccess = 0, dstStages = 0, dstAccess = 0;  // UseStage, UseAccess bits
};
struct Transition {
    Texture* texture = nullptr;
    bool fromUndefined = true;  // the old contents are not kept
    TextureState from = TextureState::Sampled, to = TextureState::Sampled;
    Dependency dep;  // srcStages 0: nothing to wait for
};
struct QueueWait {
    uint64_t batch = 0;      // a batch of the other queue
    uint32_t dstStages = 0;  // the stages of this queue that wait
};

struct Derived {
    std::vector<Dependency> memory;  // one per (source stages, destination stages) pair
    std::vector<Transition> transitions;
    std::vector<QueueWait> waits;
    bool barrier() const { return !memory.empty() || !transitions.empty(); }
    void clear() {
        memory.clear();
        transitions.clear();
        waits.clear();
    }
    void add(const Dependency&);
};

// Whether two texture states share a layout: Vulkan's image layouts (layoutClass), or none on Metal.
using SameLayout = bool (*)(TextureState, TextureState);
bool sameVulkanLayout(TextureState, TextureState);
bool noLayouts(TextureState, TextureState);

using StateOf = SyncState& (*)(const Use&);

// What a pass of batch `batch` on queue `queue` needs before it, given its merged uses; advances their states. With
// `encoder`, the uses are the open encoder's (so a later upload knows what the encoder did).
void derive(Derived& out, std::span<const Use> merged, uint32_t queue, uint64_t batch, bool encoder, SameLayout,
            StateOf);

// An upload (uploadUse) of upload batch `batch` (main queue) while encoder batch `encoderBatch` on `encoderQueue` is
// open (0: none). The upload runs after every earlier submission and before the open encoder, so its dependencies go
// before every copy of the upload batch (`leading`), or before this copy only, after an earlier copy of the same
// batch (`intra`); when the open encoder already used the resource, the upload must also come before that use
// (`trailing`, for an encoder on the main queue; a copy-queue encoder waits for the uploads' submission).
struct UploadSync {
    Derived leading;
    bool intra = false;                              // this upload: a dependency on an earlier copy of the batch
    uint32_t trailingStages = 0, trailingAccess = 0; // after the batch, before these stages of the open encoder
    bool encoderUsed = false;                        // the open encoder used one of the uploaded resources
};
void deriveUpload(UploadSync& out, const Use& upload, uint64_t batch, uint64_t encoderBatch, SameLayout, SyncState&);

// ---------------------------------------------------------------------------------------------------------------------
// The declaration rules of one pass while it is recorded.
// ---------------------------------------------------------------------------------------------------------------------

class PassRules {
public:
    // Checks the declaration itself (attachments, and no texture both attachment and binding).
    void beginRender(Errors&, const RenderPassDesc&);
    void beginCompute(Errors&, const ComputePassDesc&);
    // False (after an error) when the pipeline does not fit the pass (a depth write in a read-only depth pass).
    bool setRenderPipeline(Errors&, const RenderPipelineBase*);
    void setComputePipeline(const ComputePipelineBase*);
    // Each returns false (after an error) when the call must not reach the backend.
    bool setBindGroup(Errors&, uint32_t index, BindGroup*);
    bool setVertexBuffer(Errors&, uint32_t slot, Buffer*, uint64_t offset);
    bool setIndexBuffer(Errors&, Buffer*, uint64_t offset);
    bool draw(Errors&, bool indexed);
    bool dispatch(Errors&);
    bool active() const { return kind_ != Kind::None; }
    void end() { kind_ = Kind::None; }
    const char* label() const { return label_; }

private:
    enum class Kind : uint8_t { None, Render, Compute };
    bool pipelineReady(Errors&, const char* call);
    Kind kind_ = Kind::None;
    const char* label_ = "";
    std::vector<BindGroup*> groups_;
    std::vector<Buffer*> vertexBuffers_, indexBuffers_;
    const RenderPipelineBase* render_ = nullptr;
    const ComputePipelineBase* compute_ = nullptr;
    const GroupBase* set_[kMaxBindGroups] = {};
    uint32_t vertexSlotsSet_ = 0;
    bool indexSet_ = false;
    bool depthReadOnly_ = false;
};

// Backend entry points (each defined in its backend's translation units; absent backends return null).
std::unique_ptr<Device> createVulkanDevice(const DeviceOptions&);
std::unique_ptr<Device> createMetalDevice(const DeviceOptions&);

// Timestamps of completed submissions, kept for the last kKeep submissions that wrote any.
class TimestampHistory {
public:
    static constexpr size_t kKeep = 256;
    void add(SubmitSerial, std::vector<uint64_t> ns);
    bool read(SubmitSerial, std::span<uint64_t> out) const;

private:
    std::vector<std::pair<SubmitSerial, std::vector<uint64_t>>> ring_;
    size_t next_ = 0;
};

}  // namespace palladion::rhi::detail
