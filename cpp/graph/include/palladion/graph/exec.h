// A node kind's executable half (C12 N3, contract NX6, "Implementations (the executable half)"): how a node is run. It
// can change with the engine build and never reaches a key. A kind has one or more implementations, registered per
// device class by the child that writes the passes (registry.h); this header is what such an implementation declares.
//
//   Forms         how a product is stored: an ordered list of components, each a texture format or a byte record
//                 layout, registered by id (`y10.v1`). The implementation that produces a product names its form, a
//                 consumer's implementation names the forms it reads, and a plan in which they do not meet fails when
//                 it is lowered, by name.
//   Plan fragment a pure function of the node's shape (kind, shape parameters, input types and forms, which outputs
//                 are demanded, its step count) and the resolved preset (its class, sample and step counts, tuning; not
//                 its extent). It gives the passes as templates with their repetition axes, its own slots (scratch,
//                 stream data, a judged point's readback), where it is judged, and whether it is CPU work. It is handed
//                 a copy of the shape and nothing else: no parameter value, device, product store, capacity table or
//                 other frame reaches it, by construction (rule 1 below).
//   Sizes         at instantiation: each own slot's size, or its capacity where the GPU fills it; the byte components
//                 of its outputs; the band and tile counts. From the node's raster extent, its values and the frame's
//                 own data (a capacity the CPU can count exactly from the frame is counted), the learned capacities and
//                 the split sizes.
//   Record        per pass, the calls against the layer that fill it (gpu.h). It decides nothing: which passes exist,
//                 their order and their uses were fixed by the instance.
//   Judge         per judged point, from the words its kernels left in its readback slots to "fits" or "overflowed"
//                 with the capacity and the demand. Pure, non-blocking, no allocation: it runs on the layer's completion
//                 thread.
//   CPU work      for an implementation that computes on the CPU: what a worker runs before recording, writing the
//                 frame's stream regions of its own Stream slots.
//   Pointwise     optional: the Slang function and the rounding that make the implementation usable in a fused form.
//
// Rules every implementation keeps (the plan's NX6, each with its test or sweep arm):
//  1. Planning sees shape only (by this interface: a fragment is a function of NodeShape and PlanContext).
//  2. Bytes do not depend on how the work was arranged: capacities, split sizes, the cut into lists, segments and
//     graphs, which roots were asked for, whether an input was produced here or read, which member of its identity
//     group ran.
//  3. A shared product's producer reads only the node's own inputs, resident data, and stream data that is a function
//     of the node: it computes the same bytes wherever it runs, and in a unit of its own.
//  4. GPU-sized work is deterministic, never writes past a capacity, and leaves the demand (the layer's bump helper).
//  5. Every write says whether it is whole or a part (k of n) of its slot; the lowering checks that every read follows
//     one whole write or a complete set of parts (instance.h, L5).
//  6. A kernel reads what its node declared: its inputs, its parameters, resident data named by its parameters.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/graph/kind.h"
#include "palladion/graph/types.h"

namespace palladion::graph {

struct Node;  // graph.h

// ---- Forms ------------------------------------------------------------------------------------------------------

/// One component of a form: a texture of a format, or bytes holding whole records of `record_bytes`.
struct Component {
  std::string name;
  gpu::SlotKind kind = gpu::SlotKind::Texture;
  gpu::Format format = gpu::Format::Undefined;  // Texture
  std::uint32_t usage = 0;                      // Texture: the gpu::TextureUsage bits its slots carry
  std::uint32_t record_bytes = 0;               // Bytes: a slot holds whole records of this size
  gpu::Memory memory = gpu::Memory::Scratch;    // Bytes: Scratch, or Readback for a product the CPU reads (a root)
  bool operator==(const Component&) const = default;
};

/// How a product is stored. Two rules bind every form: rounding is the kernel's, never the store's (a kernel stores only
/// values the format holds exactly, rounding with `rounding`, so a store is exact on every device and a fused kernel
/// that elides the product applies the same function); and any product a package kernel reads or writes has a texture
/// form. A form with no rounding function is never elided by a fused form (fusion's second condition).
struct Form {
  std::string id;  // stable: "y10.v1"; a changed layout takes a new id
  std::vector<Component> components;
  std::string rounding;   // the rounding function a kernel stores with ("" for none)
  bool surface = false;   // its components are the planes of an encoder surface: a root into a sink (stage 7)
  bool operator==(const Form&) const = default;
};

// ---- What a plan fragment sees ------------------------------------------------------------------------------------

/// One element of an input port, as shape.
struct InputShape {
  enum class From : std::uint8_t { Absent, Node, OtherFrame };
  From from = From::Absent;
  std::int32_t offset = 0;          // OtherFrame
  std::optional<ProductType> type;  // none when absent
  std::string form;                 // the form the product arrives in ("" when absent)
  bool operator==(const InputShape&) const = default;
};

/// A node's shape: everything of it a plan fragment may see. A copy, never a reference to the node, so a fragment
/// cannot reach a value.
struct NodeShape {
  std::string kind;
  std::vector<std::pair<std::string, Value>> shape;  // its shape parameters, in declared order (values are absent)
  std::vector<std::vector<InputShape>> inputs;       // per port, per element
  ProductType type;
  bool ids = false;         // its ids port is demanded (its main port always is)
  std::uint32_t steps = 1;  // the longest list port's length, at least 1: the count of the Step axis
  /// A shape parameter by name, or null.
  const Value* param(std::string_view name) const;
  bool operator==(const NodeShape&) const = default;
};

/// The resolved preset as a fragment sees it: its class, its sample and step counts and its tuning. The frame's extent
/// is the instance's (L2), so a plan serves every output size of the preset's shape.
struct PlanContext {
  gpu::DeviceClass device_class = gpu::DeviceClass::VulkanCore;
  std::uint32_t samples = 1, shutter_steps = 1;
  std::vector<std::pair<std::string, std::uint64_t>> tuning;  // sorted by name
  std::uint64_t tuning_value(std::string_view name, std::uint64_t fallback = 0) const;
  bool operator==(const PlanContext&) const = default;
};

// ---- The fragment ---------------------------------------------------------------------------------------------

/// A repetition axis. A maximal run of consecutive pass templates with the same axis repeats as a whole (for each band:
/// every template of the run, in order), so a loop body keeps its order.
enum class Axis : std::uint8_t { None, Step, Band, Tile };

/// A slot of the implementation's own: scratch, a pool the GPU fills, stream data the CPU writes, a judged point's
/// readback. It lives in the node's unit and is private to the node.
struct SlotTemplate {
  std::string role;
  gpu::SlotKind kind = gpu::SlotKind::Bytes;
  gpu::Memory memory = gpu::Memory::Scratch;  // Bytes
  gpu::Format format = gpu::Format::Undefined;
  std::uint32_t usage = 0, samples = 1;       // Texture
  bool operator==(const SlotTemplate&) const = default;
};

/// What a use names: an own slot; an input's product (main or ids), by port and element; or an output.
struct SlotRef {
  enum class Space : std::uint8_t { Own, Input, Output };
  static constexpr std::int32_t kStep = -1;       // Input: the element of the pass's step (element 0 of a list of one)
  static constexpr std::uint32_t kAll = ~0u;      // every component
  Space space = Space::Own;
  std::uint32_t link = 0;     // a fused form: the chain link whose port it names (0 for a single node)
  std::uint32_t index = 0;    // Own: the slot template; Input: the port; Output: the Port
  std::int32_t element = 0;   // Input
  std::uint32_t component = kAll;  // Input, Output: a component of the form, or every one
  Port product = Port::Main;  // Input: which product of the producer (its ids when the node's ids are demanded)

  static SlotRef own(std::uint32_t slot);
  static SlotRef input(std::uint32_t port, std::int32_t element = 0, std::uint32_t component = kAll,
                       Port product = Port::Main, std::uint32_t link = 0);
  static SlotRef output(Port port = Port::Main, std::uint32_t component = kAll, std::uint32_t link = 0);
  bool operator==(const SlotRef&) const = default;
};

struct UseTemplate {
  static constexpr std::uint16_t kPerRepetition = 0xFFFF;
  SlotRef slot;
  gpu::Access access = gpu::Access::Read;
  std::uint32_t stages = 0;  // gpu::Stage bits
  /// A write of a part: part `part` of `parts`; with `parts` == kPerRepetition, part r of n where r is the pass's
  /// repetition and n its axis's count. `parts` 0 is the whole slot. A ReadWrite declared as a part is a part's write
  /// that keeps the rest (a band of a render target, which loads).
  std::uint16_t part = 0, parts = 0;
  /// An accumulator: a Write at the run's first repetition and a ReadWrite at every later one.
  bool accumulate = false;
  bool operator==(const UseTemplate&) const = default;
};

struct PassTemplate {
  std::string name;
  gpu::PassKind kind = gpu::PassKind::Compute;  // never HandOff or Timestamp: the lowering places those
  std::uint32_t flags = 0;                      // gpu::PassFlags
  Axis repeat = Axis::None;
  std::vector<UseTemplate> uses;
  bool operator==(const PassTemplate&) const = default;
};

/// Where the implementation is judged: after the last write of these Readback slots, the segment ends, and the
/// segment's hook reads their words and calls the judge with this point's index.
struct JudgedPoint {
  std::string name;
  std::vector<std::uint32_t> readbacks;  // own Readback slots
  bool operator==(const JudgedPoint&) const = default;
};

struct Fragment {
  std::vector<SlotTemplate> slots;
  std::vector<PassTemplate> passes;
  std::vector<JudgedPoint> judged;
  /// The capacities its sizes read and its judge reports, by role. A capacity is learned per (kind, implementation,
  /// role, preset key), so what one frame needed serves the next, whose node has another hash.
  std::vector<std::string> capacities;
  bool cpu = false;  // it has CPU work (Executable::cpu)
  bool operator==(const Fragment&) const = default;
};

// ---- Instantiation ----------------------------------------------------------------------------------------------

struct SizeContext {
  std::span<const Node* const> nodes;  // the node, or a fused form's links: values may be read here
  const Fragment& fragment;
  std::uint32_t width = 0, height = 0;  // the node's raster: the frame's extent at its grid's scale, or its own extent
  std::uint64_t slot_bytes_limit = 0, dispatch_limit = 0;
  /// Per capacity of the fragment: what a retry asked for, else (with `capacities` on) what earlier frames needed;
  /// none: the implementation's first size, unless it counts the capacity exactly from the frame.
  std::span<const std::optional<std::uint64_t>> learned;
  const void* frame = nullptr;  // the data of the frame the node belongs to (its description, for N4): opaque here
};

struct Sizes {
  std::vector<std::uint64_t> slots;    // per own slot: its bytes (a Bytes slot; for one the GPU fills, its capacity)
  /// Per own Stream slot (else 0 or absent): what the frame's reservation holds for it, at least its bytes (more holds
  /// room for a later graph of the frame, a retry's, to write more without growing). Absent or 0: its bytes. Below its
  /// bytes the unit fails L5.reservation: the CPU writes the region before the graph is recorded.
  std::vector<std::uint64_t> reserve;
  /// Per own texture slot (absent, or {0, 0}): its extent; otherwise the node's raster.
  std::vector<std::array<std::uint32_t, 2>> extents;
  /// Per output port (Main, Ids), per component of its form: a Bytes component's size (textures take the raster).
  std::vector<std::vector<std::uint64_t>> outputs;
  std::uint32_t bands = 1, tiles = 1;
  /// Non-empty: the node cannot be sized (a capacity past what one slot may hold with the smallest part); the frame
  /// fails by name.
  std::string error;
};

/// How many parts the lowering cuts a byte component of `bytes` into under `slot_bytes_limit` (0: no limit): parts of
/// whole records, each at most the limit (at least one record). An implementation that writes such a component per
/// repetition sets its axis's count to this, and a use declared per repetition then names part r alone, whole.
std::uint32_t parts_of(std::uint64_t bytes, std::uint32_t record_bytes, std::uint64_t slot_bytes_limit);

struct Overflow {
  std::uint32_t capacity = 0;  // the fragment's capacity
  std::uint64_t demand = 0;
};
struct Judgement {
  static constexpr std::size_t kMax = 4;
  std::uint8_t count = 0;
  std::array<Overflow, kMax> overflows{};
  bool fits() const { return count == 0; }
  void overflowed(std::uint32_t capacity, std::uint64_t demand) {
    if (count < kMax) overflows[count++] = {capacity, demand};
  }
};

class PipelineCache;

/// What a record callback is handed for one pass.
struct RecordContext {
  gpu::List& list;
  gpu::Device& device;
  PipelineCache& pipelines;
  const gpu::PassGraph& graph;
  std::uint32_t pass = 0;  // its index in the graph
  const PassTemplate& tmpl;
  std::uint32_t template_index = 0;
  std::uint32_t repetition = 0, count = 1;  // its index along its axis, and the axis's count
  /// Per template use, the graph uses it became, as indices into the pass's run of uses (none: an absent element).
  std::span<const std::vector<std::uint32_t>> uses;
  std::span<const Node* const> nodes;  // its node, or a fused form's links, with their values
  const Sizes& sizes;
  std::uint32_t width = 0, height = 0;
  const void* frame = nullptr;
  /// Opens the pass as declared: a Compute or Native pass; a Render pass with an attachment per target use, a Write
  /// clearing and a ReadWrite or Read loading. Copy, Fill: none (call list.copy / list.fill with `pass`).
  gpu::PassEncoder* open() const;
};

struct CpuContext {
  std::span<const Node* const> nodes;
  const Sizes& sizes;
  std::span<const std::span<std::byte>> stream;  // per own slot: its stream region (empty for any other slot)
  const void* frame = nullptr;
};

/// A pointwise implementation's function, usable inside a fused form: the Slang function and its output's rounding.
struct Pointwise {
  std::string function;
  std::string rounding;
  bool operator==(const Pointwise&) const = default;
};

/// The functions of an implementation or a fused form.
struct Executable {
  /// The plan fragment. For a single node `shapes` holds one shape; for a fused form, one per chain link.
  std::function<Fragment(std::span<const NodeShape> shapes, const PlanContext&)> plan;
  std::function<Sizes(const SizeContext&)> sizes;                  // none: every own slot 256 bytes, one band
  std::function<void(RecordContext&)> record;                      // none: each pass opened as declared and ended
  std::function<Judgement(std::uint32_t point, std::span<const std::span<const std::byte>> words)> judge;
  std::function<void(const CpuContext&)> cpu;
  std::optional<Pointwise> pointwise;
  /// Every shader module its passes use; a fused form, and every member of each group it replaces, must carry the
  /// layer's noContract mark (fusion's fourth condition, checked when the fused form is registered).
  std::vector<std::shared_ptr<const gpu::ShaderModule>> modules;
};

/// The forms an implementation writes and reads. The members of one identity group declare equal forms.
struct PortForms {
  std::string main, ids;                         // written ("" for ids on a kind with no ids port)
  std::vector<std::vector<std::string>> inputs;  // per input port, the forms it reads; an empty list reads any form
  bool operator==(const PortForms&) const = default;
};

/// A fused form: an implementation registered for a chain of kinds, not for one. Link i+1 reads link i's main product
/// on its `port`, and the form computes the last link's product with one kernel, eliding every earlier link's main
/// product. It replaces the named identity group of each kind: the lowering uses it only where the resolved preset
/// chose those groups. Nothing is composed at run time; a fused form is compiled with the engine or a package.
struct ChainLink {
  std::string kind, group;
  std::uint32_t port = 0;  // links after the first: the single port that reads the previous link's main
  bool operator==(const ChainLink&) const = default;
};
struct FusedForm {
  std::string id;
  std::vector<ChainLink> chain;  // two or more
  std::vector<gpu::DeviceClass> classes;
  bool ids = false;  // writes the ids port of each link that has one, when it is demanded
  Executable exec;
  bool runs_on(gpu::DeviceClass c) const;
};

/// Pipelines made once per device from modules with their entry points, for record callbacks.
class PipelineCache {
 public:
  explicit PipelineCache(gpu::Device& device) : device_(&device) {}
  gpu::Pipeline* compute(const std::shared_ptr<const gpu::ShaderModule>& module, const std::string& entry = "main");

 private:
  gpu::Device* device_;
  std::vector<std::pair<std::pair<const gpu::ShaderModule*, std::string>, std::shared_ptr<gpu::Pipeline>>> made_;
};

}  // namespace palladion::graph
