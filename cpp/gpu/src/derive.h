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
#include <string>
#include <unordered_map>
#include <vector>

namespace palladion::gpu::detail {

enum class Api : uint8_t { Vulkan, Metal };
inline Api apiOf(DeviceClass c) { return c == DeviceClass::AppleTile ? Api::Metal : Api::Vulkan; }

// Stages beyond pass_graph.h's, for dependencies only: the host (a Readback slot's reader on Vulkan).
constexpr uint32_t kStageHost = 1u << 15;
constexpr uint32_t kStagesAll = kStagesPhase1;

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
};
constexpr uint32_t kAccWrites = kAccShaderWrite | kAccColorWrite | kAccDepthWrite | kAccCopyWrite;
constexpr uint32_t kAccDevice = (kAccIndirectRead << 1) - 1;  // every device access

// The access types of a use made at `stages` that reads, writes, or both.
uint32_t accessOf(uint32_t stages, bool read, bool write);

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

// SCRATCH (c12/n2-rule-candidates, never landed): the Vulkan lowering under SyncMode::Derived is chosen at run time by
// PALLADION_GPU_RULE_CANDIDATE, read once per process (unset: head, the branch's own form). Metal, the Oracle and the
// trace device's Apple class are the same under every value.
//   today          each pass's dependencies (its list's and what lies outside it) as one barrier directly before it
//   head           #343's head form (lowerListHead): outside dependencies merged at the list's first command
//   release        every in-graph dependency directly after its last source pass (merged per source pass); a seed's at
//                  the head of its first dependent's list
//   release-last   release with the dependency taken per use across origins (after the use's overall last source)
//   today+iw, head+iw   plus a barrier (copy write -> copy read) directly after an image-to-buffer copy that a later
//                  copy or fill of its list follows
//   today+wide-dst, today+wide-src   today, each barrier's destination (source) side ALL_COMMANDS, MEMORY_READ|WRITE
//   today+iw-src, head+iw-src   a barrier whose source is the copy stage alone, with an image-to-buffer copy before
//                  it in its list, has its source side ALL_COMMANDS, MEMORY_READ|WRITE
//   today+compute-src   today, and a barrier whose source is the copy stage alone also names the compute stage and
//                  its shader writes
// An unknown value stops the process, naming it and the accepted values.
enum class RuleCandidate : uint8_t {
    Today, Head, Release, ReleaseLast, TodayIw, HeadIw, TodayWideDst, TodayWideSrc, TodayIwSrc, HeadIwSrc,
    TodayComputeSrc
};
RuleCandidate ruleCandidate();
const char* ruleCandidateName(RuleCandidate);

// A dependency recorded after its last source pass (RuleCandidate::Release): the dependent pass, whether the source is
// in the dependent's list (Mutation::InList removes it) or an earlier one (Mutation::EarlierList), and the dependency.
struct AfterPart {
    uint32_t dependent = 0;
    bool inList = false;
    Dep dep;
    friend bool operator==(const AfterPart&, const AfterPart&) = default;
};

struct PassSync {
    Dep dep[kOrigins];
    uint32_t firstSeed = 0, seedCount = 0;  // into Derivation::seeds
    bool beginsEncoder = false;             // Metal: the pass opens an encoder of kind `encoder`
    Encoder encoder = Encoder::None;
    // SCRATCH, Vulkan only: the dependencies whose last source is this pass, per origin (release) and per use
    // (release-last); and whether it is an image-to-buffer copy that a later copy or fill of its list follows (+iw).
    std::vector<AfterPart> after, afterLast;
    bool imageCopyBeforeTransfer = false;
    bool imageCopyEarlierInList = false;  // an image-to-buffer copy is an earlier pass of its list (+iw-src)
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
    int32_t firstPass = -1, lastWritePass = -1;
    int32_t lastWriteSegment = -1;  // -1: the graph does not write it
    int32_t firstSegment = -1;
    std::vector<uint32_t> segments;  // the segments that use it, ascending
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
    friend bool operator==(const Derivation&, const Derivation&) = default;
};

// The derivation of one graph for one API, without the memo.
std::shared_ptr<const Derivation> derive(const PassGraph&, Api);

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
    // value, since a merged list head (lowerListHead) may be as wide as a full dependency and is not one.
    bool full = false;
    // SCRATCH (today+wide-src / -dst): bit 0 the source side, bit 1 the destination side, recorded by Vulkan as
    // ALL_COMMANDS with MEMORY_READ|MEMORY_WRITE (the dependency's side is kStagesAll / kAccDevice for the checkers).
    // Bit 2 (today+compute-src): the source gained the compute stage, recorded from the dependency's bits as any other.
    uint8_t wide = 0;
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

// What pass `p` needs of what lies outside its list: earlier lists of the graph, and the seed (what an earlier graph
// left), resolved; less what the mutation removes. `seeds` is indexed by slot.
Dep outsideDep(const Derivation&, uint32_t p, Mutation, const std::vector<Seed>& seeds);
// Whether a list's outside dependencies are recorded at its head (lowerListHead) rather than before each pass.
bool outsideAtHead(Api, SyncMode);
// SCRATCH: what pass `p` puts in its list's head under the rule candidate (the head form: outsideDep; release: its
// seeds' part; otherwise nothing).
Dep headDep(const Derivation&, uint32_t p, SyncMode, Mutation, const std::vector<Seed>& seeds);
// SCRATCH: the commands recorded directly after pass `p` in its list (release: the dependencies whose last source it is;
// +iw: the image copy's barrier). Nothing on Metal or under the Oracle.
void lowerAfter(std::vector<Command>& out, const Derivation&, uint32_t p, SyncMode, Mutation);
// The commands at the head of list `list`, before its first pass: on Vulkan under Derived, every dependency of its passes
// on what lies outside the list (earlier lists of the graph, and the seed: what an earlier graph left, resolved), merged
// into one pipeline barrier, its first command; nothing elsewhere (Metal, and the Oracle, record each pass's own). Issue
// #343: on the L4's driver a copy read too early when that barrier came after the list's first command. It is always
// valid: everything it names was recorded before the list began. A mutation removes its part. The one place this form
// is made.
void lowerListHead(std::vector<Command>& out, const PassGraph&, const Derivation&, uint32_t list, SyncMode, Mutation,
                   const std::vector<Seed>& seeds);
// The commands of one pass: its encoder (Metal), its dependencies as the API records them, then the pass (on Vulkan under
// Derived, only those on its own list's earlier passes: the rest is at the list's head). Under Oracle, a full dependency
// before every pass. A mutation removes its part. `seeds` is indexed by slot (only seeded slots are read).
void lowerPass(std::vector<Command>& out, const Derivation&, uint32_t pass, SyncMode, Mutation,
               const std::vector<Seed>& seeds);
// The list's head, then every pass of list `list`, in order.
void lowerList(std::vector<Command>& out, const PassGraph&, const Derivation&, uint32_t list, SyncMode, Mutation,
               const std::vector<Seed>& seeds);
// The commands after a segment's last list (Vulkan: the host dependency for its Readback slots).
void lowerSegmentEnd(std::vector<Command>& out, const Derivation&, uint32_t segment, SyncMode);
// What follows a main-queue upload batch: one dependency from its copies to every later reader (Vulkan: a pipeline
// barrier; Metal: a producer barrier, which orders every later encoder of the queue). None under Mutation::Upload.
void lowerUploadBatch(std::vector<Command>& out, Api, SyncMode, Mutation);

}  // namespace palladion::gpu::detail
