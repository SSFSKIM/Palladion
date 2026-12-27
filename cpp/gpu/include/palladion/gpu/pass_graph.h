// The instantiated pass graph (the design's NX4; the plan docs/doperpowers/plans/2026-12-11-p1-c12-n2-gpu-layer.md,
// "NX4"): the value N3's lowering hands the GPU layer for one unit of GPU work (a frame, one stretch of a frame that
// spans submissions, or the production of a shared product), holding every pass the GPU will run for that unit, in
// order, and everything each pass touches. From it, and from nothing else, the layer derives all synchronisation,
// checks the unit's memory against what its frame reserved, and refuses a recording that departs from it.
//
// It is a plain value: no pointer, no GPU address, no table index. It compares with == and hashes (shapeOf). It is the
// plan's instantiation, not the plan: it may vary with what hit, with capacities after an overflow, with the executor
// and with tuning, and none of those variations changes a byte a pass computes.
//
// The rules a graph keeps are listed at `validate` below, numbered as the plan numbers them; each is refused by a test
// of tests/pass_graph_test.cpp (Validate.Rule<N>...). What the layer derives from a graph is stated in gpu.h
// ("Synchronisation").
#pragma once

#include "palladion/gpu/device_class.h"

#include <compare>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace palladion::gpu {

// A 128-bit hash (BLAKE3, truncated): the shape of a graph, and the memo's key.
struct Hash128 {
    uint64_t lo = 0, hi = 0;
    friend bool operator==(const Hash128&, const Hash128&) = default;
    friend auto operator<=>(const Hash128&, const Hash128&) = default;
};
struct Hash128Hasher {
    size_t operator()(const Hash128& h) const noexcept { return size_t(h.lo ^ (h.hi * 0x9e3779b97f4a7c15ull)); }
};

// ---------------------------------------------------------------------------------------------------------------------
// Textures, as a graph describes them
// ---------------------------------------------------------------------------------------------------------------------

// Values are stable: new formats are appended.
enum class Format : uint32_t {
    Undefined = 0,
    R8Unorm, RG8Unorm, RGBA8Unorm, BGRA8Unorm,
    R16Unorm, RG16Unorm,  // the 10-bit encoder planes, as their 16-bit forms
    R16Float, RG16Float, RGBA16Float,
    R32Uint, R32Float, RG32Float, RGBA32Float,
    Depth32Float,
    RG32Uint,
    RGBA32Uint,
    RGBA8UnormSrgb,  // read as linear light, each texel decoded before it is filtered
};

enum TextureUsage : uint32_t {
    kTexSampled = 1u << 0,      // read through a DescriptorHandle<Texture2D<T>>
    kTexStorage = 1u << 1,      // read or written through a DescriptorHandle<[RW]Texture2D<T>>
    kTexColorTarget = 1u << 2,  // a render pass's colour attachment
    kTexDepthTarget = 1u << 3,  // a render pass's depth attachment
    kTexCopySrc = 1u << 4,
    kTexCopyDst = 1u << 5,
    // What it holds lives within one pass (rule 10): memoryless on apple_tile (tile memory), ordinary memory on vulkan_core.
    kTexTransient = 1u << 6,
};

struct TextureDesc {
    Format format = Format::Undefined;
    uint32_t width = 0, height = 0;
    uint32_t layers = 1, levels = 1;
    uint32_t samples = 1;
    uint32_t usage = 0;  // TextureUsage bits
    friend bool operator==(const TextureDesc&, const TextureDesc&) = default;
};

// How a kernel reads a texture between its texels and past its edge. Every one there is belongs to the device from its
// opening to its close, so a sampler has nothing to make, keep or pin (Device::samplerHandle).
enum class Wrap : uint8_t { Clamp, Repeat, Mirror };
struct SamplerDesc {
    Wrap u = Wrap::Clamp, v = Wrap::Clamp;
    // Enlarged, a texel is a square, else the weighted mean of the four round the place. Reduced, both take the mean
    // along the longer side of what a pixel covers (up to 16 to 1, where the device has it) and between two levels.
    bool squares = false;
    friend bool operator==(const SamplerDesc&, const SamplerDesc&) = default;
};
constexpr uint32_t kSamplers = 18;
constexpr uint32_t samplerIndex(const SamplerDesc& s) { return uint32_t(s.u) + 3 * uint32_t(s.v) + 9 * uint32_t(s.squares); }
constexpr SamplerDesc samplerAt(uint32_t i) { return {Wrap(i % 3), Wrap(i / 3 % 3), i >= 9}; }

// ---------------------------------------------------------------------------------------------------------------------
// The form (binding: the plan's NX4; names here are the layer's, the rules are the plan's)
// ---------------------------------------------------------------------------------------------------------------------

// The stages of a pass in which a use is made.
enum Stage : uint32_t {
    kStageCompute = 1u << 0,
    kStageVertex = 1u << 1,
    kStageFragment = 1u << 2,
    kStageColorTarget = 1u << 3,
    kStageDepthTarget = 1u << 4,
    kStageCopy = 1u << 5,      // copies and fills
    kStageIndirect = 1u << 6,  // the arguments of an indirect draw or dispatch
    kStageTile = 1u << 7,      // Metal: a tile kernel of a Render or a Native pass (PassDecl::tileWidth)
    // Bits 8 and 9 are reserved for the mesh and object stages: a graph that names them is refused (rule 8).
    // Everything a Build pass does with acceleration structures: builds, refits, compacting copies, and their reads of
    // vertices, indices, transforms and instance records. A compacted size is written at kStageCopy.
    kStageStructure = 1u << 10,
    // An indexed draw's fetch of its indices (gpu.h, PassEncoder::drawIndexed), which no shader stage's declaration
    // covers (on Vulkan it runs at INDEX_INPUT, logically before the vertex shader). Not yet a stage of a use: a graph
    // that names it is refused by name (rule 8) until an indexed draw may read its indices from a slot
    // (IndexSource::Kind::Slot, not built). Dependencies name it: the upload of a resident range allocated
    // ResidentUsage::Index reaches it.
    kStageIndex = 1u << 11,
};
constexpr uint32_t kStagesPhase1 = (kStageTile << 1) - 1;

// Read: reads only. Write: writes, and reads nothing of the slot. ReadWrite: both. There is no fourth value. A use
// names a whole slot, and what a Write leaves of the rest depends on its stage:
//  - at a compute or copy stage it may be partial, and the bytes it does not write stay as they were; later passes
//    may write other parts;
//  - at a target stage it clears or discards the whole level and layer it is given, whatever area is drawn. A later
//    pass that draws into part of a target and must keep the rest (a second band scissored into it) declares
//    ReadWrite, which loads.
enum class Access : uint8_t { Read, Write, ReadWrite };

// Who may write a slot, and so what orders it against other graphs (the design's 4.6). Resident memory is never a
// slot: a recording reaches it through pins (gpu.h), and no pass graph orders it.
enum class Ownership : uint8_t { FrameLocal, SharedDerived, EncoderSurface };

// Structure: memory that holds acceleration structures (gpu.h, "Rays"), of SlotDecl::bytes. The device chooses its
// layout, so no pass addresses, copies or fills it. A device not opened for rays refuses a graph that has one.
enum class SlotKind : uint8_t { Bytes, Texture, Structure };

// Where a frame-local byte slot lives.
enum class Memory : uint8_t {
    Scratch,   // written and read by the GPU only
    Stream,    // written by the CPU before the first segment that reads it is submitted; passes only read it
    Readback,  // written by the GPU; read by the CPU after the writing segment completed
};

struct SlotDecl {
    Ownership own = Ownership::FrameLocal;
    SlotKind kind = SlotKind::Bytes;
    Memory memory = Memory::Scratch;  // FrameLocal bytes only
    // FrameLocal: names this piece of the frame's memory across the graphs of one frame (unique in a graph).
    uint32_t key = 0;
    // FrameLocal: the slot holds what an earlier graph of the same frame kept under this key. Not carried: its
    // contents are dead when the graph starts, and the graph reads no byte of it that the graph did not write.
    bool carried = false;
    // FrameLocal: a later graph of the frame wants this slot's contents. After a graph, exactly its kept slots remain;
    // everything else returns to the frame's reservation.
    bool kept = false;
    // FrameLocal Stream: the CPU writes it while the passes that read it are recorded (gpu.h, PassEncoder::stream), and
    // not before. Its memory is then the recording's own, placed when it is recorded and back in the frame when its
    // last submitted segment completes, and never the frame's region of its key: a frame may have several recordings
    // live, and what one of them reads another must not write. Frame::stream does not serve it. It changes no
    // synchronisation, and is in the shape because the rules on it are (validate's answer is remembered by shape).
    bool recorded = false;
    // SharedDerived: this graph's passes write the product (it is its one producer). Otherwise read-only here.
    bool produced = false;
    uint64_t bytes = 0;   // Bytes, Structure: the slot's size; for a slot the GPU fills, its capacity
    TextureDesc texture;  // Texture: format, extent, sample count, usage (kTexTransient: lives within one pass)
    friend bool operator==(const SlotDecl&, const SlotDecl&) = default;
};

struct UseDecl {
    uint32_t slot = 0;
    Access access = Access::Read;
    uint32_t stages = 0;  // Stage bits: every stage of the pass that touches the slot
    friend bool operator==(const UseDecl&, const UseDecl&) = default;
};

enum class PassKind : uint8_t {
    Compute,     // dispatches, direct and indirect
    Render,      // draws; its attachments are uses at kStageColorTarget / kStageDepthTarget
    Copy, Fill,  // one copy or fill, a pass of its own, at kStageCopy
    Native,      // recorded with the backend's own API through the native seam
    HandOff,     // ends the graph's use of the encoder surfaces it names (gpu.h, encoder surfaces)
    Timestamp,   // one GPU timestamp, read by its pass index; it orders the queue, so it is part of the shape
    BuildStructures,  // a Build pass: builds, refits and compacting copies of acceleration structures (gpu.h, "Rays")
};

enum PassFlags : uint32_t {
    kPassNoAddress = 1u << 0,  // the pass is handed no GPU address (a package kernel, B6)
    // A Render pass whose draws fetch indices from resident ranges its recording pinned (gpu.h, drawIndexed): its
    // declared index read, of the pinned kind. Resident memory is never a slot, so it is declared on the pass, and the
    // range it reads is named at the draw by its pin. What orders the read is the range's upload, which reaches the
    // index stage because the range was allocated ResidentUsage::Index (gpu.h, Device::allocate).
    kPassIndexPinned = 1u << 1,
    // A Build pass that reads vertices, indices or transforms from resident ranges its recording pinned. It is ordered
    // after their uploads by this flag alone: a range needs no usage of its own to be built from.
    kPassBuildPinned = 1u << 2,
};

struct PassDecl {
    PassKind kind = PassKind::Compute;
    uint32_t firstUse = 0, useCount = 0;  // a run of `uses`
    uint32_t flags = 0;
    // A Render pass with a use at kStageTile: the size in pixels of the tiles its attachments are drawn in, one thread
    // of its tile kernels (gpu.h, PassEncoder::tile) for each pixel. 16 x 16 or 32 x 16; zero for every other pass. How
    // much a pixel of each may hold is a device's fact (DeviceFacts::tile), asked when the graph is recorded.
    uint32_t tileWidth = 0, tileHeight = 0;
    friend bool operator==(const PassDecl&, const PassDecl&) = default;
};

struct ListDecl {  // one command list, recorded by one thread
    uint32_t firstPass = 0, passCount = 0;
    friend bool operator==(const ListDecl&, const ListDecl&) = default;
};
struct SegmentDecl {  // goes whole into one submission
    uint32_t firstList = 0, listCount = 0;
    friend bool operator==(const SegmentDecl&, const SegmentDecl&) = default;
};

struct PassGraph {
    std::vector<SlotDecl> slots;
    std::vector<UseDecl> uses;
    std::vector<PassDecl> passes;       // in execution order
    std::vector<ListDecl> lists;        // consecutive runs of passes; together, every pass once
    std::vector<SegmentDecl> segments;  // consecutive runs of lists; together, every list once
    // Its segments may be submitted apart, so what one leaves for another stays in the frame's own memory (gpu.h, "The
    // queue's memory"). Not in the shape: the derivation is the same.
    bool pieces = false;
    friend bool operator==(const PassGraph&, const PassGraph&) = default;
};

// Names for errors and logs, beside a graph and no part of it: one per slot and one per pass.
struct GraphLabels {
    std::vector<std::string> slots, passes;
};

// The graph without sizes, extents and keys: what the derivation and `validate` read, and what the memo is keyed by.
// Exactly these enter it, as their numeric values in a fixed order: per slot its ownership, kind, memory, carried,
// kept, produced and whether its texture is transient; per use its slot, access and stages; per pass its kind, its run
// of uses, its flags and its tiles' size; the lists; the segments. Adding an enumerator later never changes the shape of an existing
// graph. Two graphs have the same shape exactly when every one of those is equal (tests/derive_test.cpp,
// Shape.EqualExactlyWhenTheDerivationsInputsAre).
Hash128 shapeOf(const PassGraph&);

// Empty when the graph keeps every rule below; else the rule broken and where ("rule 3: slot 4 'pool' ..."). Each is
// checked from the shape alone. A recording of a graph that breaks one is refused with a counted error.
//
//  0. Structure: every index is in range; each pass's run of uses follows the previous pass's, and together they cover
//     `uses` once; a stage bit is one of Phase 1's; `memory` is Scratch except on a frame-local byte slot; a flag is
//     one of PassFlags.
//  1. Lists are consecutive non-empty runs of passes and segments consecutive non-empty runs of lists, each covering
//     everything once.
//  2. A slot appears at most once in a pass's uses, with every stage that touches it.
//  3. A frame-local slot that is not `carried` has a Write as its first use (Scratch, Readback, a texture), or no
//     writing use at all (Stream). With it goes a claim validate cannot check: the graph reads no byte of such a slot
//     that the graph did not write (every read follows one whole write or a complete set of parts, which is the
//     lowering's static check). Together they make a frame independent of what its memory held before; the poison
//     mode (gpu.h) tests the claim.
//  4. A Stream slot has only Read uses: the CPU is its one writer.
//  5. A slot may be `carried`, `kept`, both or neither, and a slot that is both may have no use at all (it passes
//     through the graph); every other slot has a use. Only a frame-local slot is either, and a Stream slot is neither:
//     it binds to the frame's region of its key in every graph of the frame. (That the keys of a graph's frame-local
//     slots differ is checked when the graph is recorded: a key is no part of the shape.)
//  6. A shared-derived slot with `produced` false has only Read uses. With `produced` true its first use is a Write.
//     Only a shared-derived slot is `produced`.
//  7. An encoder-surface slot has a Write as its first use, is named by exactly one HandOff pass, and has no use after
//     it (an encoder's surface holds an older frame's pixels, so the graph writes every pixel of it every time; the
//     poison mode tests that too).
//  8. Stages by kind: a Copy or Fill uses kStageCopy only (a copy is two uses, a Read and a Write, between two byte
//     slots or between a texture slot and a byte slot in either direction; a fill is one Write of a byte slot); a
//     Compute pass kStageCompute and kStageIndirect; a Render pass the vertex, fragment, target, tile and
//     indirect stages; kStageTile appears in Render and Native passes only, and a Render pass gives a tile size
//     (PassDecl::tileWidth, 16 x 16 or 32 x 16) exactly when it has it. A use at a target stage is of a texture slot,
//     and one at kStageIndirect is a Read of a byte slot. A HandOff pass's uses are encoder-surface slots, each a Read with no stage bit; every
//     other use has a stage bit. A Timestamp pass has no use. No use names kStageIndex (its slot source is not built),
//     and only a Render pass is flagged kPassIndexPinned.
//     kStageStructure appears in Build passes only, and only a Build pass is flagged kPassBuildPinned. A Build pass's
//     use is at kStageStructure, or a Write of a byte slot at kStageCopy (compacted sizes). A Structure slot is used in
//     a Build pass, or as a Read at kStageCompute alone.
//  9. A pass flagged kPassNoAddress has no use of a Bytes slot.
// 10. A texture slot whose usage has kTexTransient is frame-local, neither kept nor carried, and used by Render and Native
//     passes alone, by each as a Write: what a pass left in it is gone before the next.
std::string validate(const PassGraph&);
// The same, naming slots and passes by their labels where `labels` has them.
std::string validate(const PassGraph&, const GraphLabels&);

// Whether a Render pass's tile kernel may be given tiles of this size (rule 8): one of the two that were measured.
bool tileSizeStated(uint32_t width, uint32_t height);

// Whether a Native pass is a render encoder (any use at a vertex, fragment, target or tile stage) or a compute one.
// Call it: its definition may change, and a copy of it is not kept in step.
bool nativeIsRender(const PassGraph&, uint32_t pass);

// How a pass is recorded into encoders on a device class. The derivation decides its encoder boundaries with this
// function, so ask it rather than copy it: a copy is not kept in step. Within a list (a command buffer: every list
// starts with no encoder open), on AppleTile:
//  - SharesCompute (Compute, Copy, Fill, Build): joins the compute encoder open before it when that one was opened by a
//    SharesCompute pass, and opens one otherwise;
//  - OwnCompute (a Native pass with no rasterised use) and OwnRender (a Render pass, or a Native pass with one,
//    nativeIsRender): an encoder of its own, which no later pass joins;
//  - EndsEncoder (Timestamp): ends the open encoder (it splits the command buffer); the next pass opens one;
//  - Nothing (HandOff): records nothing, and leaves an open encoder open (Vulkan releases an exportable surface's
//    linear planes to the outside API here: export.h).
// On VulkanCore every pass is NoEncoders: a list is one command buffer with no encoders, and a pass costs no boundary.
enum class EncoderUse : uint8_t { NoEncoders, SharesCompute, OwnCompute, OwnRender, EndsEncoder, Nothing };
EncoderUse encoderUseOf(const PassGraph&, uint32_t pass, DeviceClass);

}  // namespace palladion::gpu
