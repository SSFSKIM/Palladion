// A model of GPU execution and memory dependencies, written from the specifications alone, that judges the
// dependencies one recording carries. It shares nothing with the derivation in src/common.*: its stages, scopes,
// submissions and rules are its own, so that a reviewer can check it against the specifications without reading the
// derivation. sync_check_test.cpp lays the derivation's output out as a Program and asks this model whether every
// hazard is ordered.
//
// Its limits:
// - It judges the dependencies as a backend records them (barriers, semaphore waits). Not whether a backend records
//   what the derivation emits faithfully, nor what a GPU does: that is the battery's and the differential generator's.
// - Two assumptions, each marked where its rule is (sync_model.cpp):
//   - V5: a submission the host has seen complete happens-before every later submission. The specifications state
//     that for a fence; for a host query of a timeline semaphore (Vulkan) or of a shared event (Metal) they state
//     nothing.
//   - M4: on Metal, only a barrier with MTL4VisibilityOptionDevice makes a write visible, to the work that barrier
//     orders after it. The header says MTL4VisibilityOptionNone "turns it into an execution barrier" and documents no
//     other visibility operation (completion included).
// - The derivation leans on V5 for one thing only: it drops the reads of submissions the host saw complete, so a
//   later write does not wait for them. It does not lean on V6's reading that the next submission makes completed
//   writes visible (Vulkan's host write ordering): it keeps every write until a dependency names it, on both backends.
// - Where the model is stricter than practice by following the letter of a specification, its rule says so
//   ("stricter than practice"): chains form only through operations that ran; a layout transition is in no pipeline
//   stage, so only a scope at ALL_COMMANDS holds it ("all operations performed by all commands"); the order of two
//   transitions carries no other command; a Metal consumer barrier orders its own encoder's work only (M1, the
//   header's scope; Apple's online article is wider). A semaphore wait at the stages of the work after it does not
//   order a layout transition before that work: an informative note of cmdbuffers, on pWaitDstStageMask, says it
//   does; the model leaves the note out, and the derivation waits at ALL_COMMANDS before a layout change instead.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace palladion::rhi::symcheck {

enum class Api : uint8_t { Vulkan, Metal };

// Pipeline stages, one bit each. Vulkan: the VkPipelineStageFlags2 bits the RHI records. Metal: MTLStages.
namespace vk {
enum Stage : uint32_t {
    VertexInput = 1u << 0,
    VertexShader = 1u << 1,
    FragmentShader = 1u << 2,
    EarlyFragmentTests = 1u << 3,
    LateFragmentTests = 1u << 4,
    ColorAttachmentOutput = 1u << 5,
    ComputeShader = 1u << 6,
    Copy = 1u << 7,
    Clear = 1u << 8,
    // ALL_COMMANDS (sync, VkPipelineStageFlagBits2: "all operations performed by all commands supported on the queue
    // it is used with"): every stage above, and the layout transitions that barrier commands perform.
    AllCommands = 1u << 9,
};
// VkAccessFlags2 bits the RHI records.
enum Access : uint32_t {
    VertexAttributeRead = 1u << 0,
    IndexRead = 1u << 1,
    UniformRead = 1u << 2,
    ShaderSampledRead = 1u << 3,
    ShaderStorageRead = 1u << 4,
    ShaderStorageWrite = 1u << 5,
    ColorAttachmentRead = 1u << 6,
    ColorAttachmentWrite = 1u << 7,
    DepthStencilRead = 1u << 8,
    DepthStencilWrite = 1u << 9,
    TransferRead = 1u << 10,
    TransferWrite = 1u << 11,
    MemoryRead = 1u << 12,   // "all read accesses"
    MemoryWrite = 1u << 13,  // "all write accesses"
};
}  // namespace vk
namespace mtl {
enum Stage : uint32_t { Vertex = 1u << 0, Fragment = 1u << 1, Tile = 1u << 2, Dispatch = 1u << 3, Blit = 1u << 4 };
}

// One operation that ran: an access of a resource in one stage, or (resource < 0) work in a stage that touched no
// tracked resource, which chains dependencies and is no access. Operations that did not run (a draw that produced no
// fragments, an empty native pass) are not in the program: nothing orders through them.
struct Op {
    int resource = 0;
    uint32_t stage = 0;   // one bit
    uint32_t access = 0;  // Vulkan: the vk::Access bits it performs. Metal: unused
    bool write = false;
    // The accesses of one resource by one pass (nonzero) are one access, ordered within the pass by its author.
    int pass = 0;
};

// One synchronisation command.
struct Barrier {
    enum Kind : uint8_t {
        Pipeline,  // Vulkan vkCmdPipelineBarrier2, recorded outside a render pass instance; one per dependency entry
        Consumer,  // Metal 4 barrierAfterQueueStages:beforeStages:
        Producer,  // Metal 4 barrierAfterStages:beforeQueueStages:
        Encoder,   // Metal 4 barrierAfterEncoderStages:beforeEncoderStages:
    };
    Kind kind = Pipeline;
    uint32_t srcStages = 0, srcAccess = 0, dstStages = 0, dstAccess = 0;  // Metal: no access masks
    bool flush = false;  // Metal: MTL4VisibilityOptionDevice
    // Vulkan, >= 0: a VkImageMemoryBarrier2 of this resource, which transitions its layout (from UNDEFINED, its
    // contents discarded, with `discard`); its access scopes are limited to the image.
    int image = -1;
    bool discard = false;
    // Vulkan: another entry of the vkCmdPipelineBarrier2 of the Sync command before it. The entries of one command
    // sit at one place in submission order: its scopes reach the commands before and after it, not its other entries.
    bool sameCommand = false;
};

struct Command {
    enum Kind : uint8_t { Access, Sync, BeginEncoder } kind = Access;
    Op op;
    Barrier barrier;
};

// One queue submission (Vulkan: a VkSubmitInfo2 batch, which signals its queue's timeline; Metal: one command buffer
// committed to the queue).
struct Submission {
    int queue = 0;
    std::vector<Command> commands;  // in recording order
    struct Wait {
        int submission;  // the index, in Program::events, of the submission whose signal is waited for
        uint32_t stages;
    };
    std::vector<Wait> waits;  // Vulkan
};

// The host has seen every submission up to and including `through` (an index in Program::events) complete.
struct HostObserve {
    int through = 0;
};

struct Event {
    enum Kind : uint8_t { Submit, Observe } kind = Submit;
    Submission submission;
    HostObserve observe;
};

// The recording, in the order the host issued it. That order is also the order the RHI promises the accesses
// (uploads are laid out ahead of the encoder they run before): a read must come after the last write of its resource
// before it and see it, and a write must come after every earlier access of it and see the last write.
struct Program {
    Api api = Api::Vulkan;
    std::vector<Event> events;
};

struct Violation {
    enum Class : uint8_t {
        Hazard,      // an earlier access is not ordered before a later one, or a write is not visible to it
        Transition,  // the same, with a layout transition at one end (reported, pending a ruling)
    };
    enum Kind : uint8_t { ReadAfterWrite, WriteAfterWrite, WriteAfterRead };
    struct End {
        int event = 0, command = 0, queue = 0, resource = 0, pass = 0;
        uint32_t stage = 0;
        bool write = false, transition = false;
    };
    Class cls = Hazard;
    Kind kind = ReadAfterWrite;
    bool unordered = true;  // false: ordered, but the write is not made visible
    // Some operation that the earlier end happens-before (through any chain: barriers, semaphores, the host) precedes
    // the later end on the later end's queue, outside the later end's pass. A barrier recorded just before the later
    // end, from that operation's stage to the later end's, with the access masks, would then order the pair and make
    // the write visible.
    bool orderable = false;
    End earlier, later;
    std::string what;
};

// Every hazard of the program that its dependencies leave open.
std::vector<Violation> check(const Program&);

// A readable listing of the program, for a failure message.
std::string describe(const Program&);

}  // namespace palladion::rhi::symcheck
