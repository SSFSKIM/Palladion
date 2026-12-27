// A model of GPU execution and memory dependencies, written from the specifications alone, that judges the
// dependencies one recording carries. It shares nothing with the layer's derivation (src/derive.*): its stages,
// scopes, submissions and rules are its own, so that a reviewer can check it against the specifications without reading
// the derivation. symcheck_test.cpp lays what the layer records out as a Program and asks this model whether every
// hazard is ordered.
//
// Ported from cpp/rhi/tests/sync_model.{h,cpp} (C1 K2.d), not linked. What differs: the layer keeps every image in one
// layout (Vulkan's general layout; Metal has none), so layout transitions and their rules (V2, V2b) are gone; the
// indirect-argument and index-input stages are added; and assumptions M5 and M7 are added for Metal.
//
// Its limits:
// - It checks the derivation's commands as the trace device records them (barriers, semaphore waits; laid out by
//   symcheck_test.cpp's harness). It does not check the backend's lowering of them into the driver's barrier calls
//   (vkCmdPipelineBarrier2, Metal 4's barriers), nor what a GPU does: that is the battery's and the differential
//   generator's.
// - It does not check memory one pack reuses from an earlier pack: each harness starts fresh, and where one runs several
//   packs it completes each before the next, while the battery keeps up to three submissions in flight.
// - Assumptions, each marked where its rule is (sync_model.cpp):
//   - V5: a submission the host has seen complete happens-before every later submission. The specifications state that
//     for a fence; for a host query of a timeline semaphore (Vulkan) or of a shared event (Metal) they state nothing.
//   - M4: on Metal, only a barrier with MTL4VisibilityOptionDevice makes a write visible, to the work that barrier
//     orders after it. The header says MTL4VisibilityOptionNone "turns it into an execution barrier" and documents no
//     other visibility operation (completion included).
//   - M6: on Metal, the writes of a command buffer the host has seen complete are visible to the CPU. MTLResource.h,
//     MTLStorageModeShared: "CPU and device will nominally both use the same underlying memory ... However, coherency
//     is only guaranteed at command buffer boundaries". The layer's Readback rule leans on it.
//   - M7: on Metal, an indexed draw's fetch of its indices is vertex-stage work (MTLStageVertex). MTLStages names no
//     stage for it: MTLCommandEncoder.h has MTLStageVertex as "all vertex shader stage work in a render pass", and
//     MTLRenderCommandEncoder.h MTLRenderStageVertex as "all vertex work prior to rasterization"; neither names index
//     buffers. The layer leans on it for an Index range's upload (the battery's Indexed cases are its evidence).
//   - Vulkan host reads (V7) assume host-coherent memory, which the layer's Readback memory is (M2 confirms): what is
//     available in the host domain is visible to the host.
//   - M5: on Metal, a write ordered after an earlier write through the host's observation of the earlier one's
//     completion (V5) needs no visibility operation: it reads nothing, and the completed write can no longer land after
//     it. The layer leans on this for one rule only (gpu.h: "a frame-local slot that is not carried: nothing"), where
//     memory a completed frame used is written first by a later one; Vulkan gives it by V6. A read still needs M4's.
//   - F (both classes; not this model's, the layer's, listed here with its other assumptions): between a kernel's read
//     of a guarded bump pool's use counter and its add there are at most kBumpInFlight (2^24) invocations in flight
//     (gpu.h, the bump helper; the plan's residue 35). Unmeasured. The record-time check of a guarded pool rests on it;
//     a wrong F can only condemn a frame (its demand counter is non-zero), never accept a wrong one.
// - Stricter than practice where it follows the letter: chains form only through operations that ran; a Metal consumer
//   barrier orders its own encoder's work only (M1, the header's scope; Apple's online article is wider).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace palladion::gpu::symcheck {

enum class Api : uint8_t { Vulkan, Metal };

// Pipeline stages, one bit each. Vulkan: VkPipelineStageFlags2 bits the layer records. Metal: MTLStages.
namespace vk {
enum Stage : uint32_t {
    DrawIndirect = 1u << 0,
    VertexShader = 1u << 1,
    FragmentShader = 1u << 2,
    EarlyFragmentTests = 1u << 3,
    LateFragmentTests = 1u << 4,
    ColorAttachmentOutput = 1u << 5,
    ComputeShader = 1u << 6,
    Copy = 1u << 7,
    Clear = 1u << 8,
    AllCommands = 1u << 9,  // ALL_COMMANDS: every stage above
    Host = 1u << 10,        // HOST: a pseudo-stage, the host's accesses; not among ALL_COMMANDS' (no queue runs it)
    IndexInput = 1u << 11,  // INDEX_INPUT: an indexed draw's fetch of its indices
    StructureBuild = 1u << 12,  // ACCELERATION_STRUCTURE_BUILD: builds and refits, and copies of structures
    Transition = 1u << 13,  // no stage of Vulkan's: an image's leaving UNDEFINED, inside the barrier that has it, which
                            // writes its memory after the first scope and before the second (sync, "Image Layout Transitions")
};
// VkAccessFlags2 bits the layer records.
enum Access : uint32_t {
    IndirectCommandRead = 1u << 0,
    ShaderSampledRead = 1u << 1,
    ShaderStorageRead = 1u << 2,
    ShaderStorageWrite = 1u << 3,
    ColorAttachmentRead = 1u << 4,
    ColorAttachmentWrite = 1u << 5,
    DepthStencilRead = 1u << 6,
    DepthStencilWrite = 1u << 7,
    TransferRead = 1u << 8,
    TransferWrite = 1u << 9,
    MemoryRead = 1u << 10,   // "all read accesses"
    MemoryWrite = 1u << 11,  // "all write accesses"
    HostRead = 1u << 12,
    IndexRead = 1u << 13,
    StructureRead = 1u << 14,
    StructureWrite = 1u << 15,
    TransitionWrite = 1u << 16,
};
}  // namespace vk
namespace mtl {
enum Stage : uint32_t { Vertex = 1u << 0, Fragment = 1u << 1, Tile = 1u << 2, Dispatch = 1u << 3, Blit = 1u << 4, StructureBuild = 1u << 5 };
}

// One operation that ran: an access of a resource in one stage. Operations that did not run (a draw that produced no
// fragments, an empty dispatch) are not in the program: nothing orders through them.
struct Op {
    int resource = 0;
    uint32_t stage = 0;   // one bit
    uint32_t access = 0;  // Vulkan: the vk::Access bits it performs. Metal: unused
    bool write = false;
    // The accesses of one resource by one pass (nonzero) are one access, ordered within the pass by its author.
    int pass = 0;
};

struct Barrier {
    enum Kind : uint8_t {
        Pipeline,  // Vulkan vkCmdPipelineBarrier2 with a VkMemoryBarrier2, recorded outside a render pass instance
        Consumer,  // Metal 4 barrierAfterQueueStages:beforeStages:
        Producer,  // Metal 4 barrierAfterStages:beforeQueueStages:
        Encoder,   // Metal 4 barrierAfterEncoderStages:beforeEncoderStages:
    };
    Kind kind = Pipeline;
    uint32_t srcStages = 0, srcAccess = 0, dstStages = 0, dstAccess = 0;  // Metal: no access masks
    bool flush = false;  // Metal: MTL4VisibilityOptionDevice
};

struct Command {
    enum Kind : uint8_t { Access, Sync, BeginEncoder } kind = Access;
    Op op;
    Barrier barrier;
};

// One queue submission (Vulkan: a VkSubmitInfo2 batch, which signals its queue's timeline; Metal: command buffers
// committed to the queue together).
struct Submission {
    int queue = 0;
    std::vector<Command> commands;
    struct Wait {
        int submission;  // the index, in Program::events, of the submission whose signal is waited for
        uint32_t stages;
    };
    std::vector<Wait> waits;  // Vulkan
};

// The stage of a host access, on either API.
constexpr uint32_t kHostStage = 1u << 30;

// The host has seen every submission up to and including `through` (an index in Program::events) complete, and then
// reads `reads` (resources: a Readback slot's bytes, read in its segment's hook).
struct HostObserve {
    int through = 0;
    std::vector<int> reads;
};

struct Event {
    enum Kind : uint8_t { Submit, Observe } kind = Submit;
    Submission submission;
    HostObserve observe;
};

// The recording, in the order the host issued it. That order is also the order the layer promises the accesses: a read
// must come after the last write of its resource before it and see it, and a write must come after every earlier access
// of it and see the last write (M5 excepted).
struct Program {
    Api api = Api::Vulkan;
    std::vector<Event> events;
};

struct Violation {
    enum Kind : uint8_t { ReadAfterWrite, WriteAfterWrite, WriteAfterRead };
    struct End {
        int event = 0, command = 0, queue = 0, resource = 0, pass = 0;
        uint32_t stage = 0;
        bool write = false;
    };
    Kind kind = ReadAfterWrite;
    bool unordered = true;  // false: ordered, but the write is not made visible
    End earlier, later;
    std::string what;
};

// Every hazard of the program that its dependencies leave open.
std::vector<Violation> check(const Program&);

// A readable listing of the program, for a failure message.
std::string describe(const Program&);

}  // namespace palladion::gpu::symcheck
