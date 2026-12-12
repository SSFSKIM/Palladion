// What both backends share: the error count, the base objects that carry what the interface rules need, the checks of
// those rules, and the list of resource uses a pass or copy declares, from which each backend derives its
// synchronisation (C1 FD7 rule 1). Internal to cpp/rhi.
#pragma once

#include "palladion/rhi/rhi.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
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
// Metal: the 8-byte slot of a binding's first element in the group's argument buffer (binding b is field b of the
// ParameterBlock, and an array field takes one slot per element), and the slots the group takes.
uint32_t argumentSlot(const LayoutInfo&, uint32_t binding);
uint32_t argumentSlots(const LayoutInfo&);

struct LayoutBase : BindGroupLayout {
    LayoutRef info;
};

// Every backend texture: a texture, or a view of one (createTextureView). Synchronisation and the interface rules
// treat a view as its root texture.
struct TextureBase : Texture {
    TextureBase() = default;
    TextureBase(const TextureBase&) = delete;  // views and uses point at it
    TextureBase& operator=(const TextureBase&) = delete;
    TextureBase* root = this;             // the texture a view selects from (itself for a texture)
    uint32_t baseMip = 0, baseLayer = 0;  // a view's first mip and layer in its root
    uint32_t views = 0;                   // a root's live views
    bool imported = false;                // made over another API's surface (importTexture)
    // One mip of one layer (an attachment, a copy source, an upload target).
    bool single() const { return desc.mipLevels == 1 && desc.arrayLayers == 1; }
    // This texture or view covers its whole root.
    bool whole() const { return root->single() || (root == this); }
};
inline TextureBase* rootOf(Texture* t) { return t ? static_cast<TextureBase*>(t)->root : nullptr; }
// The size of mip `m` of a dimension of `size`.
inline uint32_t mipSize(uint32_t size, uint32_t m) { return std::max(1u, size >> m); }

// What one binding of a group lets shaders touch.
struct GroupResource {
    Texture* texture = nullptr;  // as bound (a view, or a texture); uses go to its root
    Buffer* buffer = nullptr;
    BindingType type = BindingType::UniformBuffer;
    uint32_t visibility = 0;
    bool table = false;          // an element of an array binding: a resource table's, not tracked once synchronised
    uint32_t element = 0;
    uint32_t binding = 0;
};

struct TableSettle;  // Metal's settling of a table, below

struct GroupBase : BindGroup {
    LayoutRef layout;
    std::vector<GroupResource> resources;  // in binding order, array elements in order; samplers included (no texture
                                           // or buffer)
    bool hasTable = false;
    mutable uint32_t tableSynced = 0;  // ShaderStage bits whose earlier writes to the table's resources are waited for
    // Metal, per ShaderStage bit not yet synced (releaseTables, confirmTables): coverage, the command buffer being
    // recorded whose pass settled the table for the stage (0: none), which a later command buffer replaces; and
    // outcomes, the distinct submissions that settled it whose outcome is not yet known, oldest first.
    mutable uint64_t tableCovered[3] = {};
    mutable std::vector<std::shared_ptr<TableSettle>> tablePending[3];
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
// kind (a writable layout entry covers a read-only use), and visible to the entry point's stage; and they include every
// group its Metal code declares.
bool checkEntryBindings(Errors&, const char* pipeline, const ShaderEntryPoint&, std::span<BindGroupLayout* const>);

// Checks of the descriptions, reported to `errors`. Each returns false when the description is unusable.
bool checkTextureDesc(Errors&, const TextureDesc&, const Caps&);
bool checkTextureViewDesc(Errors&, const TextureBase& texture, const TextureViewDesc&);
// The view's desc (its root's, with the view's size and counts).
TextureDesc viewDesc(const TextureBase& texture, const TextureViewDesc&);
bool checkSamplerDesc(Errors&, const SamplerDesc&);
bool checkBufferDesc(Errors&, const BufferDesc&);
bool checkLayoutDesc(Errors&, const BindGroupLayoutDesc&);
// Fills group->resources from desc (the layout's entries, each bound once, with a resource of the right kind).
bool fillGroup(Errors&, const BindGroupDesc&, GroupBase* group, uint32_t maxArrayCount);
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
    kUseTile = 1u << 9,             // Metal tile functions (native passes)
    // Vulkan's ALL_COMMANDS, relative to the queue: every operation of every command there, what no use declares
    // (a native pass's blit) and layout transitions included. Only a layout change's barrier and wait name it.
    kUseAllCommands = 1u << 10,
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
constexpr uint32_t kAccAllDevice = (kAccHostRead - 1);  // every device access (every bit below the host's)
constexpr uint32_t kAccAllMemory = ~0u;  // Vulkan's MEMORY_READ | MEMORY_WRITE (a layout change's barrier)
// Every device stage a use declares.
constexpr uint32_t kUseAllDevice = kUseVertexInput | kUseVertexShader | kUseFragmentShader | kUseComputeShader |
                                   kUseColorAttachment | kUseDepthAttachment | kUseCopy | kUseClear;
// The same on queue q, and every access there: queue 1 is a transfer-only copy queue (Vulkan, where layouts exist),
// which runs copies and clears only. What a layout change covers for the uses after it.
inline uint32_t allStagesOn(uint32_t q) { return q ? uint32_t(kUseCopy | kUseClear) : kUseAllDevice; }
inline uint32_t allAccessOn(uint32_t q) { return q ? uint32_t(kAccTransferRead | kAccTransferWrite) : kAccAllDevice; }

// The state a texture must be in for a use (Vulkan maps it to an image layout).
enum class TextureState : uint8_t { Sampled, Storage, ColorAttachment, DepthAttachment, DepthReadOnly, CopySrc, CopyDst };
// States that share an image layout on Vulkan, and so may meet in one pass (a read-only depth attachment sampled).
uint8_t layoutClass(TextureState);
// The state a texture (a root) is in for shader reads: Storage when it has storage usage (one state for every shader
// access, Vulkan's general layout), else Sampled.
TextureState shaderState(const Texture* root);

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
// writable storage buffers are writes. A table's resources are used (read) only until the group has been declared
// once for those stages: their earlier writes are waited for then, and they are not written later. Records nothing:
// markTablesSynced does, once the pass is admitted. `cmd` (Metal): the command buffer the pass is recorded in, within
// which a table settled by an earlier pass (releaseTables) is covered too.
void appendGroupUses(std::vector<Use>&, const GroupBase&, uint32_t shaderStages, uint64_t cmd = 0);
// The groups' tables have been declared for these stages (ShaderStage bits) by an admitted pass.
void markTablesSynced(std::span<BindGroup* const>, uint32_t shaderStages);
// A native pass's declaration as uses (false after an error: a texture used two ways, a stage this backend lacks).
bool appendNativeUses(Errors&, std::vector<Use>&, const NativePassDesc&, bool tileStage);
void appendRenderPassUses(std::vector<Use>&, const RenderPassDesc&, uint64_t cmd = 0);
void appendComputePassUses(std::vector<Use>&, const ComputePassDesc&, uint64_t cmd = 0);
Use copySourceUse(Texture*);
Use copySourceUse(Buffer*);
Use copyDestinationUse(Buffer*);
Use clearUse(Buffer*);
Use uploadUse(Buffer*);
Use uploadUse(Texture*);  // one mip of one layer: the old contents are discarded when that is the whole texture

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

// One queue's obligations on a resource: the writes (and layout changes) and reads that ran on this queue, which a
// later use must be ordered after (and, for a write, see made visible). An obligation is discharged for a consumer
// only by a dependency that names it, and only for the stages and accesses that dependency covers: a barrier on this
// queue whose source stages and access include it, or, for a consumer on the other queue, a semaphore wait on its
// batch at the consumer's stages. Only produce() adds an obligation, only consume() builds a dependency from them, and
// only retire() drops one.
//
// Why obligations accumulate rather than one write standing in for the earlier ones: a barrier orders work only
// through operations that ran in the stages it names (Vulkan's execution dependency chains form over operations, not
// stage masks; Metal 4's barriers order work, not other barriers), and a declared write need not run any (a pass that
// draws nothing, geometry that rasterises to no fragment, an empty native pass). Completion seen by the host is no
// visibility operation (a semaphore signal's second access scope is empty), so it never drops a write.
struct SyncLocal {
    uint32_t writeStages = 0, writeAccess = 0;  // every write on this queue
    uint32_t readStages = 0;                    // reads on this queue, for a later write (dropped once complete)
    uint64_t writeBatch = 0, readBatch = 0;     // the latest batches on this queue that wrote and read it
    SubmitSerial through = 0;                   // the latest submission among them (0: not tracked)
    // Coverage of this queue's writes for consumers on this queue: the stage and access pairs a barrier naming every
    // write has ordered after them and made them visible to. A queue-wide barrier covers every later command
    // (Vulkan's pipeline barrier, `scope` 0); a per-encoder one only the encoder `scope` (Metal 4's consumer barrier).
    struct Visible {
        uint32_t stages = 0, access = 0;
    };
    Visible visible[4];
    uint8_t visibleCount = 0;
    uint64_t scope = 0;
    // Coverage of the other queue's writes for consumers on this queue: a wait on the other queue's batch `waitFor` at
    // `waitStages`. A semaphore wait's second scope is its batch and every later command on its queue, at its stages.
    uint64_t waitFor = 0;
    uint32_t waitStages = 0;
    // The same for the other queue's reads, for writers on this queue: a wait on its batch `readWaitFor`.
    uint64_t readWaitFor = 0;
    uint32_t readWaitStages = 0;
    bool covers(uint32_t stages, uint32_t access) const;
    void addVisible(uint32_t stages, uint32_t access);
};

// What the derivation knows of a texture or buffer, in execution order.
struct SyncCore {
    SyncLocal local[kQueues];
    bool initialized = false;  // textures: the contents are defined, in `state`
    TextureState state = TextureState::Sampled;
};

// One per texture and buffer.
struct SyncState {
    SyncCore now;
    bool table = false;        // in a resource table: from then on only shaders read it
    bool held = false;         // handed off (CommandEncoder::handOff), not yet taken back
    bool reacquiring = false;  // taken back by the open encoder, which is not yet submitted
    SubmitSerial heldFrom = 0; // the submission that handed it off (0: not yet submitted)
    SubmitSerial writtenBy = 0;   // a readback buffer: the last submission a pass or copy of which wrote it (0: none)
    SubmitSerial uploadedBy = 0;  // and the last that ran a staged upload into it (writeBuffer through the GPU)
    // A readback buffer: the earliest submission whose bytes may still be in it: the last that wrote all of it, or
    // the first writer since, when none has (0: none). mapRead refuses when any submission from it through the last
    // writer failed (noteReadbackWrite).
    SubmitSerial coveredFrom = 0;
    // The open encoder's use of the resource, for an upload recorded after it (uploads run before the encoder).
    uint64_t encoderBatch = 0;
    SyncCore beforeEncoder;  // the state before the encoder's first use
    uint32_t encoderQueue = 0, encoderStages = 0, encoderAccess = 0;
    bool encoderWrote = false;
};

struct Dependency {
    uint32_t srcStages = 0, srcAccess = 0, dstStages = 0, dstAccess = 0;  // UseStage, UseAccess bits
    void merge(const Dependency& d) {
        srcStages |= d.srcStages, srcAccess |= d.srcAccess, dstStages |= d.dstStages, dstAccess |= d.dstAccess;
    }
};
struct Transition {
    Texture* texture = nullptr;
    bool fromUndefined = true;  // the old contents are not kept
    bool initialized = false;   // the texture had a state before (else its image is still in its initial layout)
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

// The rules on a pass's merged uses that hold for resources, not for the pass: a handed-off resource is not used, a
// table's resource is only read by shaders, and an exported buffer is used on the main queue only (`copyQueue`: the
// uses are on the copy queue). Reports each break; false if any.
bool checkResourceUses(Errors&, std::span<const Use> merged, StateOf, const char* what, bool copyQueue);
// Merges a pass's or copy's uses and checks them (a texture in one state, checkResourceUses). On a break, reports it,
// clears `uses` and returns false: the backend then refuses the pass or copy before recording anything or changing
// any synchronisation state.
bool admitUses(Errors&, std::vector<Use>& uses, StateOf, const char* what, bool copyQueue);
// An upload's target: not handed off, not in a table, and not taken back by the open encoder (the upload would run
// before that encoder's take-back).
bool checkUploadTarget(Errors&, const SyncState&, const char* label);
// Marks the resources of a group's array bindings as table resources: read-only by shaders from now on.
void markTables(const GroupBase&, StateOf);
// Metal's settling of tables. A pass that declares a table's uses for a stage gets a consumer barrier, which orders
// only its own encoder, and completion makes nothing visible (the sync model's M4). So the backend also encodes the
// dependency releaseTables returns as a producer barrier with device visibility, which orders every later encoder of
// the queue: from the stages of every write of a table resource to the stages that read it through a table not yet
// covered for them (srcStages 0: nothing to settle). Two parts, per group and stage (C1's ruling):
// - Coverage: until that barrier is known to have run, a later pass relies on it only inside the command buffer it
//   was recorded in (GroupBase::tableCovered): a pass in another one declares the table's uses again, with barriers
//   of its own, as a submission that failed may not have run the barrier while a later one runs (C1 K2.g's failures;
//   a timestamp splits one submission into several command buffers).
// - Outcomes: the distinct submissions that settled the stage (GroupBase::tablePending, filled at submit, no cap and
//   no eviction). Any one of them known to have succeeded syncs the stage for good and frees the set; one known to
//   have failed leaves it. A command buffer never submitted adds no serial. The first success to arrive confirms.
// The rule rests on two facts of the outcome a backend reports, each stated and tested where it is produced (Metal:
// MtlDev::outcome): Succeeded means every command buffer of the submission ran (completed, every piece's feedback in,
// none failed), and it is never forgotten while the device lives, so an outcome is never unknown.
struct TableSettle {  // one per submission (an encoder), shared by every command buffer of it
    SubmitSerial serial = 0;  // once submitted (0 before)
    bool abandoned = false;   // never to be submitted (an encoder discarded with its device)
};
// What is known of a submitted serial's outcome, without waiting.
enum class SettleOutcome : uint8_t { Pending, Succeeded, Failed };
// Each stage of `groups`' tables one of whose settling submissions is known to have succeeded becomes synced; those
// known to have failed, or abandoned, leave its set.
void confirmTables(std::span<BindGroup* const>, const std::function<SettleOutcome(SubmitSerial)>& outcome);
// The dependency that settles the tables for the `shaderStages` not yet covered in command buffer `cmd` (nonzero, a
// device-wide id), and marks those stages covered in it and pending on `submission` (the encoder's, created when one
// is needed). After appendGroupUses with the same `cmd`, once the pass is admitted.
Dependency releaseTables(std::span<BindGroup* const>, uint32_t shaderStages, StateOf, uint64_t cmd,
                         std::shared_ptr<TableSettle>& submission);

// Test-only: each value reinstates one known hole of the derivation, which the symbolic checker (sync_check_test.cpp)
// and the GPU differential test (SyncMode::Mutation*) must catch. Never set outside them.
enum class SyncMutation : uint8_t {
    None,
    SecondReaderUnordered,      // a reader in another encoder counts the first encoder's barrier (Metal)
    DeclaredWriteReplaces,      // a write replaces the earlier writes and reads instead of joining them
    LateUploadDropped,          // an upload staged after the open encoder wrote the resource does not join
    CompletionRetiresWrites,    // completion drops a queue's writes as well as its reads (H1)
    DeclaredWriteDropsWait,     // a write drops the other queue's obligations (H2)
    OwnWriteMasksOtherQueue,    // a queue with writes of its own skips the wait for the other queue's (H3)
};

// The hole a negative-control SyncMode reinstates (None for the other modes).
SyncMutation mutationOf(SyncMode);

// What a backend's barriers order, for the producer path below. The defaults are Vulkan's pipeline barrier, with sets
// whose reads are not dropped.
struct Ordering {
    // Nonzero: a barrier orders, and makes visible to, only the encoder it is encoded in (Metal 4's consumer barrier),
    // `scope` naming that encoder uniquely: a reader in another encoder needs its own.
    uint64_t scope = 0;
    SubmitSerial serial = 0;     // the submission the uses belong to (0: reads are not dropped)
    SubmitSerial completed = 0;  // every submission through this one has completed
    SyncMutation mutation = SyncMutation::None;
};

// The producer path. Every event that puts content into a resource enters its queue's obligations here, with its
// batch and submission: a declared write, a layout change, an upload.
void produce(SyncLocal&, uint32_t stages, uint32_t access, uint64_t batch, const Ordering&);
// Every barrier toward a use is built here, from one queue's obligations: what a use of `stages` and `access` needs
// (srcStages 0: nothing). A write waits for the writes and the reads; a read waits for the writes not yet covered for
// it, and is recorded as a read.
Dependency consume(SyncLocal&, uint32_t stages, uint32_t access, bool write, uint64_t batch, const Ordering&);
// The same for a use on queue `queue`, batch `batch`, against both queues' obligations: the barrier from this queue's,
// returned, and the waits on the other queue's, added to `out` (`waited`: one was needed). The waits name
// `waitStages` (0: `stages`).
Dependency consume(SyncCore&, uint32_t queue, uint64_t batch, uint32_t stages, uint32_t access, bool write,
                   const Ordering&, Derived& out, bool* waited = nullptr, uint32_t waitStages = 0);
// Drops the reads of each queue whose obligations have all completed (Ordering::completed): a later write need not
// wait for reads that have finished. Writes stay until a dependency that names them is encoded.
void retire(SyncCore&, const Ordering&);
// Empties every set: everything before has completed (a take-back, accepted once its hand-off's submission has
// completed; the consumer's own writes are complete when it hands the resource back).
void retire(SyncCore&);

// What a pass of batch `batch` on queue `queue` needs before it, given its merged uses; advances their states. With
// `encoder`, the uses are the open encoder's (so a later upload knows what the encoder did).
void derive(Derived& out, std::span<const Use> merged, uint32_t queue, uint64_t batch, bool encoder, SameLayout,
            StateOf, const Ordering& = {});

// An upload (uploadUse) of upload batch `batch` (main queue) while encoder batch `encoderBatch` on `encoderQueue` is
// open (0: none). The upload runs after every earlier submission and before the open encoder, so its dependencies go
// before every copy of the upload batch (`leading`), or before this copy only, after an earlier copy of the same
// batch (`intra`); when the open encoder already used the resource, the upload must also come before that use
// (`trailing`, for an encoder on the main queue; a copy-queue encoder waits for the uploads' submission).
struct UploadSync {
    Derived leading;
    Dependency intra;     // this upload, after an earlier copy of the batch (srcStages 0: none)
    Dependency trailing;  // after the batch, before the open encoder's earlier uses (srcStages 0: none)
    bool encoderUsed = false;  // the open encoder used one of the uploaded resources
};
void deriveUpload(UploadSync& out, const Use& upload, uint64_t batch, uint64_t encoderBatch, SameLayout, SyncState&,
                  const Ordering& = {});

// ---------------------------------------------------------------------------------------------------------------------
// The declaration rules of one pass while it is recorded.
// ---------------------------------------------------------------------------------------------------------------------

class PassRules {
public:
    // Checks the declaration itself (attachments, and no texture both attachment and binding).
    void beginRender(Errors&, const RenderPassDesc&);
    void beginCompute(Errors&, const ComputePassDesc&);
    void beginNative(const NativePassDesc&);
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
    enum class Kind : uint8_t { None, Render, Compute, Native };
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

// What both backends add to Device: each submission's outcome (C1 K2.g). wait is settle followed by the outcome, so a
// failed submission throws at the one gate every reader of its results passes.
class DeviceBase : public Device {
public:
    void wait(SubmitSerial s) final {
        if (!s) return;
        awaitOutcome(s);
        if (std::optional<std::string> f = failure(s)) throw SubmissionFailed(s, *f);
    }
    // Blocks until completed(s), or until s is known to have failed, whichever comes first (Metal: the first error
    // feedback of any of its command buffers; the rest may still be running). Ordering is settle's, not this.
    virtual void awaitOutcome(SubmitSerial s) { settle(s); }
    // After completed(s): its failure's message (already reported through Errors), or nullopt if it completed. On Metal
    // this waits, bounded, for the submission's commit feedback; feedback that never arrives counts as a failure.
    virtual std::optional<std::string> failure(SubmitSerial) = 0;
    // testing::failSubmission: the submission fails as if the GPU had reported an error for it.
    virtual void injectFailure(SubmitSerial) = 0;
    // testing::loseCompletionSignal and testing::dropFeedback (Metal; elsewhere an error).
    virtual void loseCompletionSignal(SubmitSerial) = 0;
    virtual void dropFeedback(SubmitSerial) = 0;
    // mapRead's refusal: a readback buffer's last GPU writers (SyncState::writtenBy, uploadedBy; 0: none) include one
    // that has completed and failed. Reports it.
    bool refuseRead(const SyncState&, const char* label);
    // readTimestamps' refusal of a failed submission. Reports it.
    bool refuseTimestamps(SubmitSerial);
    virtual Errors& errorSink() = 0;
    // testing::failStagingAllocations: true (counting it off) while allocations of a staging chunk are to fail.
    uint32_t stagingFailures = 0;
    bool stagingAllocationFails() { return stagingFailures ? (--stagingFailures, true) : false; }
};

// The readback buffers (kBufReadback) an encoder's passes and copies write: at submit each is marked written by the
// submission (mapRead refuses it once that one has failed). After admitUses, from the merged uses.
void noteReadbackWrites(std::vector<Buffer*>& out, std::span<const Use> merged);
// A readback buffer written by submission `s` (a pass, a copy, or a staged upload that rode it); `whole`: the write
// covers every byte, so nothing an earlier submission wrote is left. A partial write keeps every earlier writer back to
// the last whole one in the window mapRead checks (byte ranges are not tracked).
void noteReadbackWrite(SyncState&, SubmitSerial s, bool whole);
// Whether copyTextureToBuffer writes every byte of `dst`: tightly packed rows from offset 0 that reach its end.
bool copiesWhole(const Texture* src, const Buffer* dst, uint64_t dstOffset, uint32_t bytesPerRow);

// Backend entry points (each defined in its backend's translation units; absent backends return null).
std::unique_ptr<Device> createVulkanDevice(const DeviceOptions&);
std::unique_ptr<Device> createMetalDevice(const DeviceOptions&);

// Timestamps of completed submissions, kept for the last kKeep submissions that wrote any.
class TimestampHistory {
public:
    static constexpr size_t kKeep = 256;
    // Returns the serial whose timestamps it drops to make room (0 when none).
    SubmitSerial add(SubmitSerial, std::vector<uint64_t> ns);
    bool read(SubmitSerial, std::span<uint64_t> out) const;

private:
    std::vector<std::pair<SubmitSerial, std::vector<uint64_t>>> ring_;
    size_t next_ = 0;
};

// How long work may be outstanding with no progress before the device aborts the process (rhi.h, Device::wait): the
// GPU's own watchdog cuts off a command buffer that runs too long, so honest work completes something sooner; on Metal
// it is twice the commit-feedback bound, which acts first.
constexpr std::chrono::seconds kStallBound{20};
// The stall clock both backends' watchdogs keep (rhi.h, Device::wait): the time observed with work outstanding and
// no progress. A gap between observations longer than kObservedGap (no one was observing, or the process was paused)
// is discounted: it neither counts toward the stall nor resets it.
class StallClock {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr Clock::duration kObservedGap = std::chrono::seconds(2);
    // One observation: `progress` changes whenever work moves; `outstanding`, whether any work is. True once the
    // observed stall has reached `bound`.
    bool observe(uint64_t progress, bool outstanding, Clock::time_point now, Clock::duration bound = kStallBound) {
        const Clock::duration gap = seen_ ? now - last_ : Clock::duration{};
        const bool wasOutstanding = outstanding_;
        seen_ = true;
        last_ = now;
        outstanding_ = outstanding;
        // Rule 1: it accrues only while work is outstanding (idle holds it at zero).
        // Rule 2: it restarts at the transition from idle to outstanding: this observation is the first to see the
        // work, so the time since the last idle observation is not counted.
        // Progress (the value moved) restarts it too.
        if (!outstanding || !wasOutstanding || progress != progress_) {
            progress_ = progress;
            stalled_ = {};
            return false;
        }
        // Rule 3: a gap in the observer's own schedule is discounted: it neither counts toward the stall nor resets it.
        if (gap <= kObservedGap) stalled_ += gap;
        return stalled_ >= bound;
    }
    Clock::duration stalled() const { return stalled_; }

private:
    bool seen_ = false, outstanding_ = false;
    uint64_t progress_ = 0;
    Clock::time_point last_{};
    Clock::duration stalled_{};
};
// The stall abort: a best-effort diagnostic on stderr that cannot block (a full pipe drops it), then abort().
[[noreturn]] void stallAbort(const char* format, ...) __attribute__((format(printf, 1, 2)));

}  // namespace palladion::rhi::detail
