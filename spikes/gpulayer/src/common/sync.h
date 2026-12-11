// Derived synchronisation for the GPU layer (rule 1 of palladion/gpu/gpu.h), shared by both backends.
//
// The model is cpp/rhi's (src/common.h: per resource, the obligations a queue owes its later users; a dependency is
// built only from obligations, and an obligation is discharged only by a dependency that names it), restated for
// several command lists recorded at once and joined at submit. What survives, what simplifies, what goes:
//
//  * Survives: obligations per resource (the writes and reads a later use must be ordered after), accumulated rather
//    than replaced (a declared write need not run: an empty dispatch); a read needs a dependency only for the
//    (stage, access) pairs not yet covered since the last write; a write needs one after any earlier write or read.
//  * Goes: image layouts (Metal has none; Vulkan keeps every image in the general layout, which
//    VK_KHR_unified_image_layouts makes optimal), so there are no transitions, no layout classes, and no "a texture in
//    one state per pass" rule; uploads as GPU work (the CPU writes mapped memory, which a submission sees without any
//    dependency), so upload batches and the "late upload" ordering go; the copy queue's cross-queue waits (one queue
//    here; a copy queue, if one pays on the L4, comes back as a second ListSync chain); resource tables as a special
//    case (textures are tracked like regions, whatever reaches them through the global table).
//  * New: a list is derived on its own while it is recorded, from an empty state: a resource's first use in the list
//    becomes a requirement, not a dependency. At submit, under the device's submit lock and in submission order, the
//    list's requirements meet the resources' global obligations (join), which gives at most one barrier before the
//    list, recorded by the backend in a small command buffer of its own placed ahead of the list (Vulkan: a pipeline
//    barrier, whose scopes span command buffers in submission order; Metal 4: a producer barrier,
//    barrierAfterStages:beforeQueueStages:, whose first scope is every earlier encoder on the queue). The join names
//    every obligation of each resource it covers with every stage as its destination, so after it the resource owes
//    later work nothing older than the list, and the list's exit state becomes the global state.
//  * New: Access::Overwrite. A first use that overwrites the region's contents for every later use (the old contents
//    are dead) needs the old obligations only for ordering (write after write, write after read), and observed
//    completion is such ordering: a submission that has completed cannot write or read any more, and its writes were
//    made available when it signalled. So a list whose resources were last used by completed submissions, and whose
//    first use of each is an Overwrite, needs no join: frames on recycled slots overlap freely on the GPU. Completion
//    is never taken as visibility: a later read of what a completed submission wrote still gets a join (the negative
//    control RetireWritesForReads removes that, and only the symbolic test can see it on today's GPUs).
#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "palladion/gpu/gpu.h"

namespace palladion::gpu::detail {

// Stages, as gpu::Stage, plus the host.
constexpr uint32_t kUseHost = 1u << 7;
constexpr uint32_t kUseAllStages = kStageCompute | kStageVertex | kStageFragment | kStageColorTarget |
                                   kStageDepthTarget | kStageCopy | kStageIndirect;

enum UseAccess : uint32_t {
    kAccShaderRead = 1u << 0,
    kAccShaderWrite = 1u << 1,
    kAccColorRead = 1u << 2,
    kAccColorWrite = 1u << 3,
    kAccDepthRead = 1u << 4,
    kAccDepthWrite = 1u << 5,
    kAccCopyRead = 1u << 6,
    kAccCopyWrite = 1u << 7,
    kAccIndirect = 1u << 8,
    kAccHostRead = 1u << 9,
};
constexpr uint32_t kAccWrites = kAccShaderWrite | kAccColorWrite | kAccDepthWrite | kAccCopyWrite;
constexpr uint32_t kAccAll = (kAccHostRead << 1) - 1;

// A dependency: the work at srcStages, whose srcAccess writes are made visible, before the work at dstStages for its
// dstAccess. srcStages 0: none. Backends map the bits to their own (Vulkan stage and access masks; Metal stages).
struct Dep {
    uint32_t srcStages = 0, srcAccess = 0, dstStages = 0, dstAccess = 0;
    bool any() const { return srcStages != 0; }
    void merge(const Dep& d) {
        srcStages |= d.srcStages, srcAccess |= d.srcAccess, dstStages |= d.dstStages, dstAccess |= d.dstAccess;
    }
};

// What the queue owes a resource's later users.
struct Obligations {
    uint32_t writeStages = 0, writeAccess = 0;  // every write not yet discharged
    uint32_t readStages = 0;                    // every read not yet discharged (for a later write)
    struct Visible {
        uint32_t stages = 0, access = 0;
    };
    Visible visible[4];  // the (stages, access) pairs a dependency naming every write covers
    uint8_t visibleCount = 0;
    bool covers(uint32_t stages, uint32_t access) const;
    void addVisible(uint32_t stages, uint32_t access);
};

// One per Region and Texture.
struct ResourceSync {
    Obligations global;            // guarded by the device's submit lock
    SubmitSerial writeSerial = 0;  // the last submission that wrote it (0: none)
    SubmitSerial readSerial = 0;   // the last submission that read it
    const char* label = "";
};

// One merged use of a resource by a pass.
struct UseRec {
    ResourceSync* res = nullptr;
    uint32_t stages = 0, access = 0;
    bool write = false;
    bool overwrite = false;  // Access::Overwrite (only meaningful as a list's first use)
};

// A pass's declared uses as UseRecs, one per resource (uses of one resource merged). `resOf` maps a Region or Texture to
// its ResourceSync; `readback` reports whether a Region lives in a Readback arena (the list then needs a host barrier).
void mergeUses(std::span<const Use> uses, std::vector<UseRec>& out, ResourceSync* (*resOf)(const Use&));

// Access bits for a use at these stages.
uint32_t accessFor(uint32_t stages, bool read, bool write);

// The derivation of one command list.
class ListSync {
public:
    explicit ListSync(SyncMode mode = SyncMode::Derived) : mode_(mode) {}
    void reset(SyncMode mode);
    // The dependency to record before a pass with these merged uses (none for a list's first pass, which the join
    // covers). Advances the list's local state.
    Dep pass(std::span<const UseRec> uses);
    // At submit, under the device's submit lock, in submission order, for each list: the barrier to record ahead of
    // the list. `completed`: every submission through it has completed (observed). Then commit with the serial.
    Dep join(SubmitSerial completed);
    void commit(SubmitSerial serial);
    uint64_t passes() const { return passes_; }

private:
    struct Local {
        ResourceSync* res = nullptr;
        UseRec first;          // the list's first use of it
        bool read = false;     // any use reads it
        bool wrote = false;    // any use writes it
        Obligations o;         // the list's own obligations on it, from its first use on
    };
    Local& local(ResourceSync*, bool& fresh);
    SyncMode mode_;
    std::vector<Local> locals_;
    uint64_t passes_ = 0;
};

}  // namespace palladion::gpu::detail
