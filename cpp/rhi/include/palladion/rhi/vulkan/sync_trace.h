// Test-only (gate K2.e, the mutant differential): the synchronisation the Vulkan backend records, as it records it,
// and one mutation of it. A test sets a trace on a device (setSyncTrace); the backend then reports, in recording order:
//  * each entry of each vkCmdPipelineBarrier2 it records for the derived synchronisation (memory barriers and image
//    barriers; not the hand-off's queue-family transfers);
//  * each boundary between the commands those barriers order (a pass, copy or clear begins; an upload's copy);
//  * each batch it submits, with its command buffers and its semaphore waits;
//  * each advance of what it knows to have completed (the derivation reads that to retire reads);
//  * each read of a queue's timeline by the host (validation takes one as a host wait for that queue's batches).
// The mutation, when set, changes one dependency before it is recorded: an entry or a wait is dropped, or loses one
// stage or access bit (accesses no remaining stage supports go with a stage). Nothing outside tests may use this.
#pragma once
#include <vulkan/vulkan.h>

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "palladion/rhi/rhi.h"

namespace palladion::rhi::vulkan {

struct TraceEvent {
    enum Kind : uint8_t { Barrier, Boundary, Submit, Observe, Query } kind = Barrier;
    // Barrier and Boundary: the command buffer it is recorded into.
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    // Barrier: one entry; `command` numbers the vkCmdPipelineBarrier2 it belongs to (from 1). `index` numbers the
    // dependencies a mutation may change (from 1, over barrier entries and waits, in recording order; 0: a barrier
    // towards the host, which no mutation changes). `image`: an image barrier's image (it changes the layout; from
    // UNDEFINED with `discard`).
    // `step` numbers the derivation steps (from 1): each place the backend derives a barrier (before a pass, copy or
    // clear; before, between and after an upload batch's copies; at a submission, for the host), counted whether or
    // not it records one, so it names the logical operation a barrier belongs to.
    uint64_t command = 0, index = 0, step = 0;
    VkPipelineStageFlags2 srcStages = 0, dstStages = 0;
    VkAccessFlags2 srcAccess = 0, dstAccess = 0;
    VkImage image = VK_NULL_HANDLE;
    bool discard = false;
    bool mutated = false;  // Barrier: this entry is the mutant (as recorded after the mutation; a dropped memory
                           // barrier is reported with no stages)
    // Barrier: the entry as derived, before any mutation (the masks above, unless it is the mutant).
    VkPipelineStageFlags2 derivedSrcStages = 0, derivedDstStages = 0;
    VkAccessFlags2 derivedSrcAccess = 0, derivedDstAccess = 0;
    // Boundary: an upload's copy into `buffer` or `image`, else a pass, copy or clear.
    bool upload = false;
    VkBuffer buffer = VK_NULL_HANDLE;
    // Submit: the batch's queue, its command buffers in order, its waits, and its serial. Observe: every submission
    // through `serial` has completed, as far as the backend knows. Query: the host read `queue`'s timeline at `serial`.
    uint32_t queue = 0;
    std::vector<VkCommandBuffer> cmds;
    struct Wait {
        uint32_t queue;              // the queue whose timeline is waited on
        SubmitSerial value;          // for its submissions through this serial
        VkPipelineStageFlags2 stages;
        uint64_t index;              // as for a barrier entry
        bool mutated;                // a dropped wait is reported with no stages
        VkPipelineStageFlags2 derived;  // the stages before any mutation
    };
    std::vector<Wait> waits;
    SubmitSerial serial = 0;
};

struct SyncTrace {
    std::function<void(const TraceEvent&)> onEvent;  // called on the thread that records or submits, or that learns
                                                     // of a completion; one call at a time
    // The mutant: the dependency numbered `mutate` (0: none) is dropped (`bit` < 0), or loses the `bit`-th set bit
    // (counted from the lowest) of the mask `mask` names. A drop of an image barrier keeps its layout change and
    // orders nothing (no stages, no access).
    uint64_t mutate = 0;
    enum Mask : uint8_t { SrcStages, SrcAccess, DstStages, DstAccess } mask = SrcStages;
    int bit = -1;
    // Set by the backend when the mutant's dependency was recorded and the mutation changed it. A run's derivation
    // depends on what it saw complete, so a replay may number its dependencies otherwise: the mutant's event says
    // which dependency it changed (`mutated`, and the derived masks), for a test to check. The test clears it.
    bool applied = false;
};

// Sets the trace (null: none) for everything recorded from now on, while nothing records or submits. The device keeps
// the pointer.
void setSyncTrace(Device&, SyncTrace*);

// The validation reports counted and not taken as errors so far, per pass label: in-pass reports on a resource the
// pass named race-free (ComputePassDesc::raceFreeBuffers).
std::map<std::string, uint32_t> exemptedReports(Device&);
// The command buffers that have a pass's exemption label open (ComputePassDesc::raceFreeBuffers): none once every
// such pass has ended, including one that a submission ended.
std::vector<VkCommandBuffer> openPassLabels(Device&);

}  // namespace palladion::rhi::vulkan
