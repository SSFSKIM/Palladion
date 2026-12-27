// The derivation of synchronisation from a pass graph (gpu.h, "Synchronisation"), and its lowering to what a backend
// records. Shared by every backend; the trace device records the lowered commands and runs nothing.
//
// The model is the one cpp/rhi reached at K2.d (src/common.h there), restated over a whole graph:
//  - Per slot, the obligations its earlier uses leave: the stages and accesses of every write, and the stages of every
//    read. A declared write adds to them and never replaces them (a declared write need not run: an empty dispatch, a
//    draw with no fragments; a barrier orders only through operations that ran). Nothing inside a graph discharges
//    them: completion is no visibility operation.
//  - A write needs a dependency from every write and read. A read needs one from the writes, unless a dependency since
//    the last write already covered its stages and accesses in the same scope.
//  - A scope is where a recorded dependency's second half reaches: on Vulkan every later command of the queue (a
//    pipeline barrier, VkPipelineStageFlags2 scopes in submission order); on Metal 4 only the encoder it is encoded in
//    (barrierAfterQueueStages:beforeStages: and barrierAfterEncoderStages:beforeEncoderStages:, MTL4CommandEncoder.h,
//    read narrowly as cpp/rhi reads it). So coverage resets at every Metal encoder.
//  - A dependency recorded for one slot is recorded over all memory, so it does as much for every slot whose obligations
//    it names and that nothing has used since. In its scope such a use is given none (Recorded, derive.cpp), unless
//    it is a copy's or a fill's on Vulkan (#343).
//  - Obligations are kept by origin, so the backend can record each with the barrier its source needs and a mutation
//    can remove one: the same encoder (Metal: an encoder barrier; Vulkan: the same list), an earlier encoder of the same
//    list (Metal: a consumer barrier), an earlier list of the graph, and the seed (what an earlier graph left: a
//    product's writes, a carried slot's obligations), which is symbolic in the derivation and resolved when a graph is
//    recorded, so that the derivation is a function of the shape alone.
#pragma once

#include "palladion/gpu/gpu.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace palladion::gpu::detail {

enum class Api : uint8_t { Vulkan, Metal };
inline Api apiOf(DeviceClass c) { return c == DeviceClass::AppleTile ? Api::Metal : Api::Vulkan; }

// Stages beyond pass_graph.h's, for dependencies only: the host (a Readback slot's reader on Vulkan).
constexpr uint32_t kStageHost = 1u << 15;
constexpr uint32_t kStagesAll = kStagesPhase1;
// The layer's transfer stages, in this one place: the stages whose work is the API's transfer work (on Vulkan, kStageCopy
// is COPY|CLEAR; the backend records no BLIT, RESOLVE or ALL_TRANSFER). Issue #343's rule (derive.cpp, computeSrc) and
// its structural test (ComputeSrc.*) read it, and Lowering.EveryStageBitIsClassifiedAsTransferOrNot fails for a stage
// bit defined without a classification, so a transfer stage added later inherits the rule.
constexpr uint32_t kTransferStages = kStageCopy;
// Whether a dependency's source names transfer stages and nothing else.
constexpr bool transferOnlySource(uint32_t srcStages) { return srcStages && !(srcStages & ~kTransferStages); }

// Access types, per stage family.
enum AccessBits : uint32_t {
    kAccShaderRead = 1u << 0,
    kAccShaderWrite = 1u << 1,
    kAccColorRead = 1u << 2,
    kAccColorWrite = 1u << 3,
    kAccDepthRead = 1u << 4,
    kAccDepthWrite = 1u << 5,
    kAccCopyRead = 1u << 6,
    kAccCopyWrite = 1u << 7,
    kAccIndirectRead = 1u << 8,
    kAccHostRead = 1u << 9,
    kAccIndexRead = 1u << 10,  // an index fetch, at kStageIndex (not among kAccDevice: see lowerUploadBatch)
    // Of an acceleration structure: a build's, a refit's or a copy's, at kStageStructure, and a ray query's. A build's
    // other inputs are kAccShaderRead there; its scratch is read and written as a structure is.
    kAccStructureRead = 1u << 11,
    kAccStructureWrite = 1u << 12,
};
constexpr uint32_t kAccWrites =
    kAccShaderWrite | kAccColorWrite | kAccDepthWrite | kAccCopyWrite | kAccStructureWrite;
constexpr uint32_t kAccDevice = (kAccIndirectRead << 1) - 1;  // every device access

// The access types of a use made at `stages` that reads, writes, or both. `structure`: of a Structure slot.
uint32_t accessOf(uint32_t stages, bool read, bool write, bool structure = false);

// A dependency: the work at srcStages, whose srcAccess writes are made visible, before the work at dstStages for its
// dstAccess. srcStages 0: none.
struct Dep {
    uint32_t srcStages = 0, srcAccess = 0, dstStages = 0, dstAccess = 0;
    bool any() const { return srcStages != 0; }
    void merge(const Dep& d) {
        if (!d.any()) return;
        srcStages |= d.srcStages, srcAccess |= d.srcAccess, dstStages |= d.dstStages, dstAccess |= d.dstAccess;
    }
    friend bool operator==(const Dep&, const Dep&) = default;
};
constexpr Dep kFullDep{kStagesAll, kAccDevice, kStagesAll, kAccDevice};

// Where an obligation came from, relative to the use that meets it.
enum Origin : uint8_t {
    kSameEncoder = 0,    // Vulkan: the same list
    kEarlierEncoder = 1, // Metal only: an earlier encoder of the same list
    kEarlierList = 2,
    kOrigins = 3,
};

// A use's need of what an earlier graph left on its slot, resolved when the graph is recorded.
struct SeedRef {
    uint32_t slot = 0;
    bool writes = false, reads = false;  // the seed's writes; its reads (a writing use)
    uint32_t dstStages = 0, dstAccess = 0;
    friend bool operator==(const SeedRef&, const SeedRef&) = default;
};

enum class Encoder : uint8_t { None, Compute, Render };

struct PassSync {
    Dep dep[kOrigins];
    uint32_t firstSeed = 0, seedCount = 0;  // into Derivation::seeds
    // What a pass flagged kPassBuildPinned needs of the uploads of its pinned ranges: any earlier copy of the queue.
    Dep upload;
    bool beginsEncoder = false;             // Metal: the pass opens an encoder of kind `encoder`
    Encoder encoder = Encoder::None;
    // Of a graph whose slots share memory (lives.h): the textures that begin in this pass's barrier, their memory having
    // held others (into Derivation::begins).
    uint32_t firstBegin = 0, beginCount = 0;
    friend bool operator==(const PassSync&, const PassSync&) = default;
};

// A slot's obligations, concrete and symbolic.
struct Obligations {
    uint32_t writeStages = 0, writeAccess = 0, readStages = 0;
    bool seedWrites = false, seedReads = false;
    friend bool operator==(const Obligations&, const Obligations&) = default;
};

// What the core needs of each slot, from the shape.
struct SlotFacts {
    int32_t firstPass = -1, lastWritePass = -1, lastPass = -1;
    int32_t lastWriteSegment = -1;  // -1: the graph does not write it
    int32_t firstSegment = -1;
    std::vector<uint32_t> segments;  // the segments that use it, ascending
    struct Stages {
        uint32_t all = 0, reads = 0;  // of all its uses, and of those that read it
        friend bool operator==(const Stages&, const Stages&) = default;
    };
    std::vector<Stages> stages;       // in each of `segments`
    std::vector<uint32_t> writes;     // the passes that use it by more than a Read, ascending
    Obligations final;               // what the graph leaves (kept slots; a product's writes)
    // A use of it is a ReadWrite at kStageCompute alone: it can hold an unguarded bump pool's header, whose fills and
    // copies the recording tracks (gpu.h, PassEncoder::bump); every other slot's cost nothing.
    bool bumpHeader = false;
    friend bool operator==(const SlotFacts&, const SlotFacts&) = default;
};

struct Derivation {
    Api api = Api::Vulkan;
    std::string invalid;  // validate()'s verdict; the rest is empty when it is not
    std::vector<PassSync> passes;
    std::vector<SeedRef> seeds;
    // Vulkan: after a segment's last list, the dependency that makes the writes of the Readback slots whose last write
    // lies in it visible to the host (dstStages kStageHost). Metal: none (shared memory is coherent with the CPU at
    // command buffer boundaries: MTLResource.h, MTLStorageModeShared; tests/sync_model.h, assumption M6).
    std::vector<Dep> segmentHost;
    std::vector<SlotFacts> slots;
    std::vector<uint32_t> listOfPass, segmentOfList;
    // Per pass: how many passes up to it wait for an earlier one of the graph. Passes of one step may run side by side, so
    // slots share memory only where one's last step is before the other's first (lives.h).
    std::vector<uint32_t> step;
    std::vector<uint32_t> begins;  // slots (PassSync::firstBegin)
    friend bool operator==(const Derivation&, const Derivation&) = default;
};

// The derivation of one graph for one API, without the memo. `earlier`, where slots share memory: per slot, those that had
// some of its memory before it. Its first use then waits for all their uses, and so do its later ones, as if every use had
// been of the slot itself: only the memory is the same, so nothing else could order them.
std::shared_ptr<const Derivation> derive(const PassGraph&, Api, std::span<const std::vector<uint32_t>> earlier = {});

// The memo, by (shape, API). Thread-safe; one per process.
class Memo {
public:
    std::shared_ptr<const Derivation> get(const PassGraph&, Api, Hash128* shape = nullptr);
    uint64_t hits() const { return hits_.load(); }
    uint64_t misses() const { return misses_.load(); }
    size_t size() const;
    void clear();
    static Memo& process();

private:
    struct Key {
        Hash128 shape;
        Api api;
        friend bool operator==(const Key&, const Key&) = default;
    };
    struct KeyHash {
        size_t operator()(const Key& k) const noexcept { return Hash128Hasher{}(k.shape) ^ size_t(k.api); }
    };
    mutable std::mutex m_;
    std::unordered_map<Key, std::shared_ptr<const Derivation>, KeyHash> map_;
    std::atomic<uint64_t> hits_{0}, misses_{0};
};

// ---------------------------------------------------------------------------------------------------------------------
// Lowering: what a backend records
// ---------------------------------------------------------------------------------------------------------------------

struct Barrier {
    enum Kind : uint8_t {
        Pipeline,  // Vulkan: vkCmdPipelineBarrier2 with one VkMemoryBarrier2, outside any render pass instance
        Consumer,  // Metal 4: barrierAfterQueueStages:beforeStages: (prior encoders -> this encoder), device visibility
        Encoder,   // Metal 4: barrierAfterEncoderStages:beforeEncoderStages: (inside this encoder), device visibility
        Producer,  // Metal 4: barrierAfterStages:beforeQueueStages: (this encoder -> later encoders), device visibility
    };
    Kind kind = Pipeline;
    Dep dep;
    // The Oracle's full dependency, marked where it is lowered: the full-dependency counts read this mark, never the
    // value, since a merged dependency may be as wide as a full one and is not one.
    bool full = false;
    // Issue #343's rule widened this barrier's source (derive.cpp, computeSrc): its derived source named transfer
    // stages alone. The rule's counts read this mark.
    bool widened = false;
    // The dependency a recording begins with before it uses the queue's memory (lowerQueueHead): there the images it
    // has in that memory leave UNDEFINED, inside this dependency.
    bool queue = false;
    // Textures begin in it (PassSync::firstBegin): there they leave UNDEFINED, inside this dependency.
    bool begins = false;
    friend bool operator==(const Barrier&, const Barrier&) = default;
};

struct Command {
    // Upload: a staged copy of the submission's head (`pass` indexes SubmissionRec::uploads).
    enum Kind : uint8_t { BeginEncoder, Barrier, Pass, Upload } kind = Pass;
    Encoder encoder = Encoder::None;  // BeginEncoder
    detail::Barrier barrier;
    uint32_t pass = 0;
    friend bool operator==(const Command&, const Command&) = default;
};

// A seed resolved at record time: what an earlier graph left on the slot.
struct Seed {
    Obligations obligations;  // concrete: writeStages, writeAccess, readStages
    bool product = false;     // a product's writes (else a carried slot's obligations)
    bool writerSeen = false;  // the last writer's completion has been seen (for Mutation::CompletionAsVisibility)
};

// The commands of one pass: its encoder (Metal), its dependencies as the API records them, then the pass. Under
// Derived on Vulkan, every dependency of the pass (on its list's earlier passes, on earlier lists, and on the seed: what
// an earlier graph left, resolved) is one pipeline barrier before it, a source naming only the transfer stage widened
// by the compute stage (issue #343's rule, derive.cpp); on Metal, what earlier encoders and lists did is a
// consumer barrier and what its own encoder did an encoder barrier. Under Oracle, a full dependency before every pass. A
// mutation removes its part. `seeds` is indexed by slot (only seeded slots are read).
void lowerPass(std::vector<Command>& out, const Derivation&, uint32_t pass, SyncMode, Mutation,
               const std::vector<Seed>& seeds);
// A pass at which a recording begins to use the queue's memory (gpu.h, "The queue's memory"), its commands `out` from
// `from` on as lowerPass gave them: a full dependency in place of its own from outside its encoder, which it contains.
// On Vulkan that is the first pass of the first segment that uses it; on Metal, where a consumer barrier orders its own
// encoder alone, every encoder from there on. Mutation::QueueMemory leaves the dependency empty, and the pass its own.
void lowerQueueHead(std::vector<Command>& out, size_t from, Api, Mutation);
// Every pass of list `list`, in order.
void lowerList(std::vector<Command>& out, const PassGraph&, const Derivation&, uint32_t list, SyncMode, Mutation,
               const std::vector<Seed>& seeds);
// The commands after a segment's last list (Vulkan: the host dependency for its Readback slots).
void lowerSegmentEnd(std::vector<Command>& out, const Derivation&, uint32_t segment, SyncMode);
// What follows a main-queue upload batch: one dependency from its copies to every later reader (Vulkan: a pipeline
// barrier; Metal: a producer barrier, which orders every later encoder of the queue). None under Mutation::Upload.
// `index`: the batch copies into a range allocated ResidentUsage::Index, and the dependency reaches the index fetch too
// (kStageIndex, kAccIndexRead); without it the dependency is exactly what it was before that usage existed.
void lowerUploadBatch(std::vector<Command>& out, Api, SyncMode, Mutation, bool index = false);
// The stages a main-queue submission's wait on the transfer queue names (SubmissionRec::Wait): every stage, and the
// index fetch when a copy it waits for went into an Index range, and builds on a device with rays.
constexpr uint32_t transferWaitStages(bool index, bool rays = false) {
    return kStagesAll | (index ? uint32_t(kStageIndex) : 0u) | (rays ? uint32_t(kStageStructure) : 0u);
}

}  // namespace palladion::gpu::detail
