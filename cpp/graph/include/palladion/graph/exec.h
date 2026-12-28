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
//   Output layout optional: the size of each byte component of its output ports, cheaply, from the same inputs as
//                 Sizes. The instance lays a product out, and asks the resolver for it, from the form, the raster and
//                 this, before anything is sized; absent, a byte component is its record size times the raster.
//   Sizes         at instantiation: each own slot's size, or its capacity where the GPU fills it; the slots this frame
//                 has none of (Sizes::absent), with which the passes that write nothing else go; the band and tile
//                 counts. From the node's raster extent, its values and the frame's own data (a capacity the CPU can
//                 count exactly from the frame is counted), the learned capacities and the split sizes. Called once
//                 per work the instance records (a produced node, a taken chain, an ids shadow, a retry's
//                 reproduction), after the resolver has answered: a node under a hit is never sized.
//   Input region  optional: the rectangle of one input its passes may read this frame (Executable::input_region), from the
//                 same inputs as Sizes. The lowering may hand it to that input's producer as what is needed of its
//                 product (RecordContext::needed), so the reader owns the rule and the producer learns a rectangle only.
//   Cost          per pass, an estimate of one dispatch's GPU time from the work's counts, and optionally an axis of its
//                 own it is cut along (CutAxis; a regional implementation's passes are cut by rows): the lowering cuts
//                 a pass into the fewest dispatches within `dispatch_ns`, never changing a byte.
//   Record        per pass, the calls against the layer that fill it (gpu.h). It decides nothing: which passes exist,
//                 their order and their uses were fixed by the instance. It runs on the frame's path, on as many
//                 threads as the unit has lists, so it reads the instance, its node's values and its own list and
//                 writes slot and stream memory, and nothing else: no shared counter, no cache filled on first use, no
//                 capacity table; and it creates and frees nothing (its pipelines were made when it was warmed:
//                 Pipelines, below). Where they are made beside the frames it may run more than once for a pass, first
//                 with a list that records nothing and only sees which of them it uses.
//   Judge         per judged point, from the words its kernels left in its readback slots to "fits" or "overflowed"
//                 with the capacity and the demand. Pure, non-blocking, no lock, no throw, no allocation: it runs in the
//                 layer's Delivering role inside onSegment, and every later segment of every frame waits behind it.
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
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/graph/kind.h"
#include "palladion/graph/types.h"

namespace palladion::graph {

struct Node;  // graph.h

// ---- Forms ------------------------------------------------------------------------------------------------------

/// One component of a form: a texture of a format, bytes holding whole records of `record_bytes`, or acceleration
/// structures (gpu.h, "Rays"), whose bytes Executable::outputs always gives and which are never cut into parts.
struct Component {
  std::string name;
  gpu::SlotKind kind = gpu::SlotKind::Texture;
  gpu::Format format = gpu::Format::Undefined;  // Texture
  std::uint32_t usage = 0;                      // Texture: the gpu::TextureUsage bits its slots carry
  std::uint32_t record_bytes = 0;               // Bytes: a slot holds whole records of this size (Structure: 0)
  gpu::Memory memory = gpu::Memory::Scratch;    // Bytes: Scratch, or Readback for a product the CPU reads (a root)
  /// The component of the same form, by its name, that says where this one is defined ("": it is defined everywhere).
  /// How it says so is the form's: the graph knows only that it does, and assumes no layout and no size of either
  /// (Executable::outputs may make this one smaller or larger than the picture).
  ///   - Whoever writes the product writes the defining component whole (as RecordContext::region and `needed` ask of
  ///     any component), and of this one what the defining one defines. The rest may stay unwritten: its content is then
  ///     undefined, whatever the memory held or an earlier product's. The declared access stays a whole Write.
  ///   - A reader tests the defining component first and uses nothing undefined, not even as an index or an address. A
  ///     pass that reads this component of an input names the defining one of the same element too, by its index: one
  ///     that does not is refused by name when it is lowered, a fused form's too. SlotRef::kAll reads both and names
  ///     neither, so a pass that takes whatever form arrives is refused, and says it knows this one by adding the other
  ///     as a use of its own. What a kernel does with the two is not checked: only InstanceContext::lifetime_fill shows
  ///     a reader that skips the test.
  ///   - Two products are equal where their defining components are, and this one is wherever they define it: that is
  ///     what the members of an identity group owe each other, and what a comparison of two products may compare.
  /// The defining component is no component defined by another. A surface form has no such component, a Readback one is
  /// none, and no ids port is stored in a form with one (Registry::add_form, add_implementation).
  std::string defined_by;
  std::uint32_t samples = 1;  // Texture: a pixel's, more than one only of what a raster draws and kernels read (gpu.h, msaaRefusal)
  /// Texture: with every smaller copy of it, each half the one before, down to one texel, which a sampler reads between.
  /// A kernel's handle writes the first alone, so a producer fills them by copies (gpu::List::copy's level). It is read by
  /// place and whole, as a table is by index, so a Records product may be one (types.h), of the extent that its node's type
  /// states. Its readers find it through records: where a reader has CPU work, that is late, and is told the handle
  /// (Fragment::late).
  bool levels = false;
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
  /// Its structures name those of its producer's inputs: a top-level structure, whose instances lie in the products
  /// that its node reads in Structure components, and which holds their addresses and not their content. It is the form's
  /// way to declare what a fragment does with Fragment::holds, of every such input and for whichever member makes it, and
  /// the lowering makes the same of both (PlanProduct::holds). So, of either:
  ///   - a pass that asks rays of the product, or reads any holder with a kernel, reads those too. The lowering adds the
  ///     uses, and the kind that asks wires the one product and no other;
  ///   - the product is stored only over products: where one of those inputs is kept, so is it, and nobody is asked;
  ///   - a stored one is an answer only while it names the very products those inputs have now (ProductRequest::names);
  ///   - a retry carries no private one over from the attempt before it, and makes it again.
  /// Of a form whose every component is a Structure (Registry::add_form).
  bool names_inputs = false;
  /// Its records lie where those of its producer's inputs do, and are read by their places. An input that is made again
  /// may lay its own out in another order (a list that many threads add to at once), and after an overflow the inputs may
  /// be made again though they were clean: they were sent with what failed. So a retry carries no product of the form from
  /// the attempt before it, and makes it again over the inputs that it has. Between frames the kind says the same by its
  /// reuse, which must be Reuse::Frame (Registry::add_implementation), and a plan in which another frame or another
  /// context reads the product, which would store it all the same, is refused by name.
  bool lies_as_inputs = false;
  // A frame that makes such products makes many, each with much scratch: the scheduler lets its own unit write them
  // (Resolution::own_unit), so that they share it, also where other frames wait for them. No key or plan has this.
  bool together = false;
  /// What comes later goes on from it: a product of the form is stored whenever a frame ends in it and there is room, though no
  /// other position wants it yet. Made from another of the form, it stands for that one too, which then is the first to make
  /// room (engine.h, "What is stored"). No key or plan has this.
  bool for_later = false;
  bool operator==(const Form&) const = default;
};

/// Whether each component of a form is bytes, structures or a texture with levels: the only forms a Records product is
/// stored in or read from (types.h).
inline bool read_whole(const Form& f) {
  if (f.surface || f.components.empty()) return false;
  for (const Component& c : f.components)
    if (c.kind == gpu::SlotKind::Texture && !c.levels) return false;
  return true;
}

// ---- What a plan fragment sees ------------------------------------------------------------------------------------

/// One element of an input port, as shape.
struct InputShape {
  enum class From : std::uint8_t { Absent, Node, OtherFrame };
  From from = From::Absent;
  std::int32_t offset = 0;          // OtherFrame
  std::optional<ProductType> type;  // none when absent
  std::string form;                 // the form the product arrives in ("" when absent)
  /// The node's kind reads this element's ids (PortDecl::ids_reads; every element unless it declares otherwise). A
  /// fragment that names the ids of an element without it is refused when lowered; on the Step axis such an element's
  /// ids are bound to nothing.
  bool ids_read = true;
  /// For an input element of its own frame that a node produces, the index of the first element of the same port with
  /// the same producer (its own index when none earlier has it); an absent or other-frame element is its own. Derived
  /// from the canonical wiring, so it enters no key, hash or plan print; a fragment may lower a view broadcast across
  /// a list's elements once.
  std::uint32_t first_same = 0;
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
  std::uint32_t steps = 1;  // Step axis: longest list, at least 1; a composite spans the preset shutter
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

// ---- The judge's limits ------------------------------------------------------------------------------------------
//
// A judge runs in the layer's Delivering role, inside onSegment, where every later segment of every frame waits
// behind it, and it allocates nothing: what it is handed and what it returns live in fixed storage. These bound that
// storage; what a segment's judges report together goes into a verdict whose room is made before the segment is submitted
// (instance.h, room). The lowering refuses, by name, a fragment past one, so nothing is ever dropped (a dropped demand
// would size a retry at the capacity that overflowed, and it would overflow again). Raise one, rather than refuse, when
// a real graph meets it: each costs a few bytes on the Delivering role's stack. M2's and M3's graphs reach 2 of each.
// What a judge decided is read outside the hook once it has returned: when an Owner's `wait(serial)` returns, every
// onSegment hook and every onDone of that serial and of earlier ones has returned (onComplete callbacks of that serial
// run after the waiters wake; N3 registers none).

/// The readback slots one judged point names (its judge's `words`).
inline constexpr std::size_t kMaxReadbacksPerPoint = 8;
/// The capacities one fragment names (a Judgement's entries: each reported once, at its largest demand).
inline constexpr std::size_t kMaxCapacitiesPerFragment = 10;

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
  /// Declares that the slot's contents live for one lifetime at a time, so the allocator may give a Scratch byte slot
  /// with ReadWrite uses the storage of an earlier, dead temporary of the same descriptor (instance.cpp's
  /// reuse_scratch, which otherwise keeps every such slot to itself in case it holds a bump pool's header). The
  /// property it states:
  ///   - each lifetime begins with a whole Write (no part, no rows);
  ///   - every later read in the lifetime is of words written in that lifetime (what a grant leaves unwritten of a
  ///     recycled product, and nothing reads, is RecordContext::needed's);
  ///   - no word of the slot is identified past its last use, so the slot holds no bump pool's header (the layer keys a
  ///     pool by slot and offset for the whole recording).
  /// What the lowering proves of it: the first half is checked by name at instantiation (a declared slot whose first
  /// use is not a whole Write is a Refusal::Kind::Defect); the third, for pools declared through PassEncoder::bump, at
  /// recording (a bump naming the slot is a Defect). The second is not proved: a whole Write is an access declaration,
  /// not a proof that the pass wrote every word, which is the same trust reuse already places in a Write-first slot.
  /// Only graph-check's per-lifetime fill (InstanceContext::lifetime_fill) checks it, on a GPU; the plan does not. A
  /// declared slot is marked "lifetime-local" in the plan's print, so the flag moves the hash of the plans that use it.
  bool lifetime_local = false;
  /// A Stream slot that the layer writes for a Build pass while that is recorded (PassEncoder::references, or buildTop
  /// given instances), and passes read: memory of each recording's own (gpu::SlotDecl::recorded), which CPU work never
  /// sees. What a record callback itself writes for a kernel is a pass's table instead (PassTemplate::table).
  bool recorded = false;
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
  /// Of a read of a slot that holds where others lie (Fragment::holds): this pass's kernel reads nothing through it, though it
  /// reads the slot, or only hands it on. So it is no reader of what lies there. Nothing checks that: where the kernel does read
  /// through it, or writes what it found there into another slot that isn't said to hold it, the chain is cut here by hand, and
  /// a review looks at each place that says this. In the plan's print.
  bool unfollowed = false;
  bool operator==(const UseTemplate&) const = default;
};

/// A pass's estimate of one dispatch's GPU time (the plan's Cost row), in femtoseconds: a fixed term, a term per unit of
/// the dispatch's extent along the axis it is cut on (a row for a regional pass, a unit of its CutAxis otherwise; unused
/// on a pass with no axis), and a term per unit of each work count it names. The counts are Sizes::counts, read when the
/// work is sized, and the lowering's own `texels` (the work's raster, worst row its width). The coefficients are per
/// device class (the fragment is handed its class) and are filled from a sweep of the implementation over extents and
/// counts; like `dispatch_ns` they change the plan and no byte, and reach no product or frame key (D1).
/// A price is femtoseconds per counted unit. The author specifies the unit, including for a pre-weighted count:
/// e.g. a count already in picoseconds costs 1000 fs per ps; its Sizes must still return picoseconds.
///
/// A chunk of e units of an axis of extent E is estimated in total at dispatches * fixed + unit * e + sum over counts of
/// coefficient * min(total, e * per unit), times dispatches for a Count::per_dispatch count, the per-unit figure being
/// the count's worst unit where its sizes count one (Count::worst) and otherwise its average times kCostMargin
/// (saturating). Of a count with running totals (Count::prefix) a chunk the bound cut is charged what its own units
/// hold. So the whole pass (e = E) totals dispatches * fixed + unit * E + every count's total (a per-dispatch
/// one times dispatches), and a pass on no axis dispatches * fixed + the same counts; its single dispatch, which the
/// bound holds, is the same with dispatches taken as 1. A dispatch whose extent the GPU writes is estimated at the maximum its argument writer clamps to: that maximum
/// is the count its sizes give.
///
/// `dispatches` is the most dispatches one chunk's record call makes (a list recorded end to end on one axis, a few
/// rectangles across a boundary), at least 1. The cut holds the worst single one within dispatch_ns: one fixed term with
/// the chunk's unit and count terms (a Count::per_dispatch count once), the time a GPU that preempts between dispatches
/// runs without a break, and a DispatchBound refusal names that figure. Totals charge the fixed term and each
/// per-dispatch count once a dispatch. Round up once per estimate, after the sum, to whole picoseconds for the
/// dispatch bound, the site's estimate (PassSite::estimate_ps), and every rule that sums it (a
/// list's boundaries, a submission's size). The layer puts no barrier between them; that their writes are disjoint (or ordered by the
/// kernels themselves) is the implementation's claim. A timestamp pair (InstanceContext::time_each_dispatch, case f)
/// brackets the graph pass, which is the chunk, so what it measures is compared with its total. The plan's print
/// shows the declaration only where it is not 1; InstanceContext::count_dispatches checks it when testing.
struct Cost {
  /// An explicit price on every term: a bare integer from a picosecond row must not silently become 1000x cheaper.
  struct Fs {
    constexpr Fs() = default;
    static constexpr Fs fs(std::uint64_t v) { return Fs(v); }
    constexpr std::uint64_t value() const { return value_; }
    bool operator==(const Fs&) const = default;

   private:
    // Even .fixed{5} calls an explicit constructor; only the named factory may use it.
    constexpr explicit Fs(std::uint64_t v) : value_(v) {}
    std::uint64_t value_ = 0;
  };
  /// A named count and its price per counted unit, including in the provisional figure.
  struct CountPrice {
    std::string name;
    Fs price;
    bool operator==(const CountPrice&) const = default;
  };
  Fs fixed, unit;
  std::vector<CountPrice> counts;
  /// The most dispatches one chunk's record call makes (the over-count check holds a recording to it). dispatch_ns
  /// holds the worst single one (the fixed term once, with the chunk's unit and count terms); totals, the site's
  /// estimate and every rule built on it, charge the fixed term, and each Count::per_dispatch count, this many times.
  /// A Calibrated Cost's every chunk records exactly this many (the over-count check refuses another count by name); a
  /// pass whose count varies by chunk is Provisional, or its node changes so the count is fixed.
  std::uint32_t dispatches = 1;
  /// Where the figures come from: a claim of the declaration (provenance alone is in no print, hash or key; the swept
  /// ranges and the provisional terms that come with Calibrated are). Provisional (the default): a conservative figure,
  /// whose comment says what it was scaled from. A zero coefficient standing for "not measured" is not one: no
  /// production table may hold it. Calibrated: only once fitted on the stamp-free form, as a per-term upper envelope
  /// over at least two passes of a named sweep run on that class (graph/check/calibrate.h), and only inside the ranges
  /// that sweep varied (`swept`, `swept_run`); judged with no underestimate by case (f)'s stamp-free envelope
  /// (judge_runs, unvalidated). Plan::provisional_costs lists the provisional ones a plan holds, and with an instance
  /// the chunks it priced outside the swept ranges.
  enum class Provenance : std::uint8_t { Provisional, Calibrated };
  Provenance provenance = Provenance::Provisional;

  /// A term's swept range: "fixed" in dispatches a chunk, "unit" in axis units a chunk, a count's name in that count a
  /// chunk (a Count::per_dispatch count: a dispatch). Bounds inclusive. "fixed" counts the Cost's declared dispatches
  /// a chunk (`dispatches`, the most one record call makes), not the dispatches a sweep recorded: a row fills it with
  /// its own declaration, so a Cost declaring 6 a chunk writes 6-6 even where the sitting recorded 2 (the filter's 1-1
  /// is its declaration of 1, not a general value).
  struct Range {
    std::string term;
    std::uint64_t min = 0, max = 0;
    bool operator==(const Range&) const = default;
  };
  /// The ranges the calibration swept, one per term the Cost charges (fixed always; unit and each count where its
  /// coefficient is not 0). A Calibrated Cost carries them and a Provisional one none (the lowering refuses either
  /// otherwise, by name, as a Defect). A chunk is priced by its own charged columns (PassCut): below a term's minimum
  /// the term is taken at the minimum and the row stays Calibrated; above a term's maximum the chunk is priced at the
  /// larger of the row and `provisional`, Provisional, with the reason named (PassSite::cost_note). So the estimate
  /// never decreases as any counted term grows.
  std::vector<Range> swept;
  /// The dispatches a run of this pass the calibration swept (its chunks' dispatches summed in one bracket), Calibrated
  /// only; it moves no pricing: judge_runs gives a run above it no (a) verdict, by name. The calibration fills it from
  /// recorded dispatches a run (what the run's chunks actually recorded, summed in one bracket), a different unit from
  /// the fixed range's declared dispatches a chunk; judge_runs compares it with the run's recorded dispatches where the
  /// run counted them, else with its chunks' declared dispatches summed (run_times).
  struct RunRange {
    std::uint64_t min = 0, max = 0;
    bool operator==(const RunRange&) const = default;
  };
  std::optional<RunRange> swept_run;
  /// The pass's provisional figure where the row is outside its swept ranges: Calibrated only, and required there, with
  /// the Cost's counts, each once. A bound the row states for its own class: plain data, tied to no other form's
  /// figures (another class's Provisional form may differ).
  struct Terms {
    Fs fixed, unit;
    std::vector<CountPrice> counts;
    bool operator==(const Terms&) const = default;
  };
  std::optional<Terms> provisional;
  bool operator==(const Cost&) const = default;
};

/// The margin on a count's average per unit of an axis where its sizes count no worst unit (Cost): a chunk of e units is
/// estimated to hold up to this many times its share of the count, never more than the whole.
inline constexpr std::uint64_t kCostMargin = 4;

/// The lowering's own work count: the work's raster, width times height, its worst row the width. Sizes may not name it.
inline constexpr std::string_view kTexels = "texels";

/// An axis of its own that a pass's work divides along (the plan's Cut axis row): a range of tiles, chunks of a list,
/// samples. Rows are not declared here: a regional implementation's passes are cut by rows (Executable::regional, L8).
/// Its extent is the work count `extent` (Sizes::counts). The lowering cuts the pass into the fewest chunks whose
/// estimates each stay within `dispatch_ns`, every chunk but the last a multiple of `finest` units. They are equally long
/// but for the last, or where a count has running totals (Count::prefix) each is as long as what it holds allows: a record
/// callback takes its range from its Chunk, and nothing works one out from another's length. Each chunk is
/// one record call of at most Cost::dispatches dispatches, the worst of them held to the bound, handed its range (RecordContext::chunk). A later chunk's Write of a slot is recorded as a ReadWrite, so
/// what an earlier chunk wrote is kept. Chunks never change a byte: a pass that writes partials per chunk declares its
/// combine, a later template of the fragment that reads them (handed the chunk count). An extent of 0 is no chunk: the
/// pass is not emitted and charged nothing. It may have none only where every slot it writes is covered by a
/// complementary set (Fragment::complements) with a member emitted this frame (it has chunks and its repeat axis at
/// least one repetition); any other pass at an extent of 0, one with a combine included, is refused by name when
/// lowered (L5.chunks); a slot the frame has none of (Sizes::absent) needs no writer. An axis whose combine would
/// depend on the number of chunks (a tree of floating-point partials) writes its partials per `finest` units, taking
/// `finest` from a shape parameter so it is in the node's key, and then no cut changes a byte. Phase 2's cut by sample
/// count is this declaration with samples as the axis.
struct CutAxis {
  std::string extent;                    // the work count that is its extent
  std::uint32_t finest = 1;              // the finest chunk, in units; chunks start only at multiples of it
  std::optional<std::uint32_t> combine;  // the template that combines the chunks' partials, after this one; no other
                                         // pass names it (it is handed one pass's extent and chunk count)
  bool operator==(const CutAxis&) const = default;
};

struct PassTemplate {
  std::string name;
  gpu::PassKind kind = gpu::PassKind::Compute;  // never HandOff or Timestamp: the lowering places those
  std::uint32_t flags = 0;                      // gpu::PassFlags
  Axis repeat = Axis::None;
  std::vector<UseTemplate> uses;
  /// Its estimate of one dispatch (Cost). On apple_tile with `dispatch_ns` set, a compute pass (a Compute pass, or a
  /// Native one with no rasterised use) with none is refused by name when lowered; a render pass with none is reported.
  std::optional<Cost> cost;
  std::optional<CutAxis> cut;  // an axis of its own (CutAxis); a regional fragment's passes declare none
  /// An own Stream slot its record callback writes as it records (RecordContext::table): what the pass's kernel reads
  /// and a push is too small for, such as the addresses of a list of inputs, which exist only while a pass is recorded.
  /// Sizes::slots gives the bytes of one row, and every pass the lowering emits of this template, one per repetition,
  /// rectangle and chunk, gets a row of its own. The pass declares its Read of the slot like any other, at the stages
  /// its kernel reads it; only passes that name a slot as their table use it, and CPU work never sees it (CpuContext).
  /// A Compute, Render or Native pass. In the plan's print. Absent (Sizes::absent), it gives the pass no row.
  std::optional<std::uint32_t> table;
  std::uint32_t tile_width = 0, tile_height = 0;  // a Render pass with a tile stage (gpu::PassDecl::tileWidth)
  /// What it reads through the holders it reads (Fragment::holds). The lowering writes it when it plans the fragment, and
  /// nobody else: a use that a template needs is one of its `uses`.
  struct Through {
    SlotRef slot;
    std::uint32_t stages = 0;
    std::uint32_t by = 0;  // the use that leads there: of `uses`, and past them of `through`
    bool operator==(const Through&) const = default;
  };
  std::vector<Through> through = {};
  bool operator==(const PassTemplate&) const = default;
};

/// A slot in which a pass writes the addresses, or handles, of others (Fragment::holds).
struct Holding {
  SlotRef holder;                // an own slot or an output
  std::vector<SlotRef> targets;  // own slots, inputs (each element by its number, never kStep) or outputs
  bool operator==(const Holding&) const = default;
};

/// Where the implementation is judged: after the last write of these Readback slots, the segment ends (on apple_tile, at
/// the end of a run of render passes that write holds, instance.h L4), and the segment's hook reads their words and
/// calls the judge with this point's index. In a frame that has none of the slots (Sizes::absent) the point is not
/// judged: no segment ends there, and what is known of its capacities stands. The other points keep their indices. Which
/// products the frame's unit hosts is chosen before anything is sized, so there it counts as a point still.
/// A point of the name kToldPoint has words for whoever asked for the frame: what the node found out of its own product, such as how
/// good it is, by which the asker decides what it asks for next (loop::JobSource::told). A few kilobytes, one such point a frame.
inline constexpr char kToldPoint[] = "told";
struct JudgedPoint {
  std::string name;
  std::vector<std::uint32_t> readbacks;  // own Readback slots
  bool operator==(const JudgedPoint&) const = default;
};

/// Templates cut on axes of their own that together write each of `slots` whole: each member declares a Write of each
/// slot, and the lowering takes the set as one writer. The first chunk it emits of any member is the slot's Write, and
/// every later chunk of the set keeps what the earlier ones wrote (a ReadWrite), so whichever members have no chunks on
/// a frame, the first that has one writes the slot, and a member may have no chunks only while another has some. That
/// they write it whole is the implementation's claim: the graph does not verify it; the node's sizes asserts it per
/// frame (a partition of the slot's units among the members' extents). `disjoint`: the members write
/// disjoint units of the slots; recorded, and used by nothing yet. Two or more members, distinct, each cut on an axis of
/// its own on one repetition axis, none a combine, and a template in one set at most (check_cost). In the plan's print.
/// In a frame, the set writes those of its slots that are there (Sizes::absent), and one with none there asks for nothing.
struct Complement {
  std::vector<std::uint32_t> members;
  std::vector<SlotRef> slots;
  bool disjoint = false;
  bool operator==(const Complement&) const = default;
};

struct Fragment {
  std::vector<SlotTemplate> slots;
  std::vector<PassTemplate> passes;
  std::vector<JudgedPoint> judged;
  std::vector<Complement> complements;  // sets of cut templates that write slots whole together
  /// The slots in which its passes write where others lie: their addresses or handles, or indices that lead into their
  /// memory. Said once, here; who reads the holder follows them, and the graph can't see that it does. So every pass whose
  /// kernel reads a holder counts as a reader of its targets, at the stages it reads it at, without its template naming
  /// them: for how long their memory is theirs, for barriers, and for RecordContext::address (not for the places in
  /// RecordContext::uses). A target that is itself a holder brings its own.
  ///   - A holder that is an output does the same in every work that reads the product, however far from here
  ///     (PlanProduct::holds). There the reader can't ask for a target: it has no name for it.
  ///   - Such a product is stored only over products, is an answer only while it names those very ones, and is never carried
  ///     over to a retry (Form::names_inputs has the same). One that holds an own slot, or ids, which nobody stores, can't
  ///     be stored: where it would be, the plan is refused by name.
  ///   - A holder that a frame has none of (Sizes::absent) brings nothing, nor does a use of one that says it isn't followed
  ///     (UseTemplate::unfollowed), nor a pass's own Write of a target, which says that it reads nothing of it.
  /// Refused by name when the fragment is planned: a holder that no pass writes, which a pass's table is too (only the pass
  /// whose row it is reads it, and names what it wrote there); a target that no pass which writes the holder names, or
  /// reads through another holder, since it needs the address; a holder that is its own target; and a copy of a holder to a slot
  /// that isn't said to hold the same, or to hold the copied one, which leads there. Any other omission is not seen,
  /// but by InstanceContext::lifetime_fill or PALLADION_GPU_FILL_LIVES. In the plan's print.
  std::vector<Holding> holds;
  /// The capacities its sizes read and its judge reports, by role. A capacity is learned per (kind, implementation,
  /// role, preset key), so what one frame needed serves the next, whose node has another hash.
  std::vector<std::string> capacities;
  /// Its capacities are each node's own, by its hash, and not its kind's: what is learned is a fact of the node's content
  /// (how small a mesh's structure compacts), which says nothing of another node.
  bool node_capacities = false;
  bool cpu = false;  // it has CPU work (Executable::cpu)
  /// Its CPU work writes the handles of these textures of its inputs, which exist only while a pass is recorded: where the
  /// fragment says nothing, the lowering says it of every input with levels (Component::levels), by port and element. So it
  /// runs then, as the work's first pass with a kernel is opened, and not before the graph is
  /// recorded; every Stream slot of the work is memory of each recording's own (SlotTemplate::recorded), and the work of a
  /// retry runs again. The lowering gives that pass a read of all it writes and names; every pass whose kernel reads one of
  /// the textures through what was written names it like any other. In the plan's print.
  std::optional<std::vector<SlotRef>> late;
  /// Declares its main product recyclable: private per view, so that where one work reads a list of such products a
  /// few at a time (a shutter's fold), each batch may take the storage of the batch before it once that one has been
  /// read (instance.cpp, L4's recycling rule; Unit::recycling says whether it applied, or why not). The property
  /// it states, as SlotTemplate::lifetime_local does of an own slot:
  ///   - each of its components begins its lifetime with a whole Write by this work (a Write the time rule cuts counts
  ///     when its chunks cover the cut axis exactly, the proof reuse makes of a cut whole Write): the declared access,
  ///     inside which a grant may leave texels unwritten (RecordContext::needed);
  ///   - nothing past the product's last read identifies its words, so no component of it holds a bump pool's header.
  /// The plan marks the product "recyclable" where a member of its node's group declares it, so the flag moves the
  /// hash of the plans that use it and of no other. Whether it applies is the instance's to decide, structurally: the
  /// product is private with one reader, neither it nor its reader is fused or a stage of a run of several (but a form
  /// that states what its first link reads, input_region), and its reader is not judged; one that is not is printed in the instance as declined, by name, never dropped silently.
  bool recyclable = false;
  /// Its works that wait on none of one another (a shutter's steps) are ordered abreast: the first pass of each, then the
  /// second of each, and one segment's verdict for all (instance.cpp, L4). For an implementation of many small passes, each
  /// of which reads what the one before it left: a wait between two passes is then one for all the works. Their scratch
  /// is held at once, up to tuning `abreast_bytes`.
  bool abreast = false;
  /// A regional fragment's row granularity (Executable::regional, L8): every rectangle its passes compute starts and ends
  /// on a multiple of this many rows, as a 4:2:0 output's chroma rows pair its luma rows. The lowering honours it at the
  /// band height (a multiple of the run's least common multiple of its stages' quanta), at the time rule's rows per
  /// dispatch (a multiple of it, at least one; a quantum above dispatch_ns is one over-bound chunk), and at a lagged
  /// stage's band start (its lag rounded up to it). A node whose height is not a multiple of it is refused at sizing,
  /// by name. Printed in the plan only where it is not 1, so a plan without one keeps its hash; at least 1, and other
  /// than 1 only where the implementation is regional and its node writes no Records (refused by name when lowered
  /// otherwise: a table has no rows).
  std::uint32_t row_quantum = 1;
  bool operator==(const Fragment&) const = default;
};

/// Says of `holder`, a slot into which the pass `filled` writes where others lie, that it leads to all that the pass names beside
/// it (Fragment::holds), but for own Stream slots, whose memory is theirs all the frame. Nothing is said where that is nothing.
void hold(Fragment& fragment, const SlotRef& holder, const PassTemplate& filled);

/// The stages at which a pass follows the addresses that it reads: a kernel's, and a build's of structures. A copy hands them
/// on, so the slot it writes is a holder of its own.
inline constexpr std::uint32_t kFollows = gpu::kStageCompute | gpu::kStageVertex | gpu::kStageFragment | gpu::kStageTile | gpu::kStageStructure;
/// What a pass with these uses comes to through the holders it reads (Fragment::holds), theirs included: each at those of
/// `stages` that the use which leads there is made at, and not through a use that says it isn't followed, unless `stages` is
/// ~0: then it is all that the pass could have the addresses of. `by` counts through `uses`, and past them through what is returned.
std::vector<PassTemplate::Through> through(const Fragment& fragment, std::span<const UseTemplate> uses, std::uint32_t stages);

/// A use's slot by its template's name for it, for a refusal: an own slot by role, an output or an input by port.
std::string slot_ref_name(const Fragment& fragment, const SlotRef& slot);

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
  /// The bound on one dispatch the cut holds this work to, in picoseconds (dispatch_ns as resolved: on apple_tile the
  /// class default where the tuning is absent; at most the device's hard ceiling where it has one); 0 holds none. A node that sizes its own work quanta (pages, bands, the
  /// groups of an indirect dispatch's argument writer) sizes them from this, never from a tuning value of its own. It
  /// enters no key or plan by itself: it follows from the tuning the plan already holds. dispatch_limit counts groups.
  std::uint64_t dispatch_bound_ps = 0;
  /// Per capacity, indexed as `learned`: nonzero where this frame's demands (a retry's carried demands, or those a fresh
  /// instance was given, reseeded ones included) hold a value for it. Read through demanded().
  std::span<const std::uint8_t> demands;
  /// The device the instance is sized for, for what only it can answer (gpu::Device::structureSizes); null for an instance
  /// made to inspect.
  const gpu::Device* device = nullptr;
  /// Whether capacity `capacity` has a demand this frame (fresh, carried or reseeded): true iff one exists; when it is
  /// true, `learned` is this frame's demand; history is not consulted. False for history alone, for no value, and for an
  /// index outside the fragment's capacities: a history value never reads true.
  bool demanded(std::size_t capacity) const { return capacity < demands.size() && demands[capacity] != 0; }
  /// This frame's demand for capacity `capacity` (fresh, carried or reseeded) itself; none where it has none (demanded()
  /// false) or the index is outside the fragment's capacities.
  std::optional<std::uint64_t> demand(std::size_t capacity) const {
    return demanded(capacity) && capacity < learned.size() ? learned[capacity] : std::nullopt;
  }
};

/// A work count (Sizes::counts): its total, and where the work per unit of the axis its passes are cut on is countable,
/// the worst unit's (the worst row, for a regional pass). None: the lowering takes the average with a margin (Cost).
struct Count {
  std::string name;
  std::uint64_t total = 0;
  std::optional<std::uint64_t> worst;
  /// Work each dispatch of a chunk's record call does again (a kernel's depth, total = worst = that depth): charged once
  /// where one dispatch is held to dispatch_ns, and Cost::dispatches times in totals, as the fixed term is. Default
  /// false: charged once everywhere. Like the rest of Sizes, in no key, hash or print.
  bool per_dispatch = false;
  /// The running totals along the axis: the units before `end` hold `total`.
  struct Upto {
    std::uint64_t end = 0, total = 0;
    bool operator==(const Upto&) const = default;
  };
  /// Where the units differ much, what they hold one by one, so that a dense patch of the axis shortens the chunks that
  /// lie in it and no others: the running totals of the axis on which the passes this count prices are cut (CutAxis), in
  /// its order, with an entry for each unit that holds any, `end` the unit after it (more entries say nothing new). A
  /// chunk is then charged what its own units hold; of a count that each dispatch does again, whose totals are those of
  /// what one unit asks (it may share another count's), the greatest unit's. Null: as if every unit were the worst one.
  /// Refused by name, as a Defect, since a wrong one would underprice a dispatch: totals without a `worst`, that go
  /// back or fall, rise by more than `worst` at a unit, don't end at `total` (whose greatest rise isn't `total`, where
  /// each dispatch does it again), or run past the axis. Only a class that holds a bound reads them
  /// (SizeContext::dispatch_bound_ps): elsewhere they aren't counted. The lowering lets go of them once it has cut.
  std::shared_ptr<const std::vector<Upto>> prefix = {};
  bool operator==(const Count&) const = default;
};

struct Sizes {
  /// Per own slot: its bytes (a Bytes slot; for one the GPU fills, its capacity; for a pass's table, PassTemplate::table,
  /// those of one row: the instance multiplies them by the passes it emits, once they are cut).
  std::vector<std::uint64_t> slots;
  /// Per own Stream slot (else 0 or absent): what the frame's reservation holds for it, at least its bytes (more holds
  /// room the frame's later graphs may take without growing; a retry's Stream slot is never written at other bytes
  /// than the region of its key the frame holds, L5.stream). Absent or 0: its bytes. Below its bytes the unit fails
  /// L5.reservation: the CPU writes the region before the graph is recorded.
  std::vector<std::uint64_t> reserve;
  /// Per own texture slot (absent, or {0, 0}): its extent; otherwise the node's raster.
  std::vector<std::array<std::uint32_t, 2>> extents;
  /// The own slots this frame has none of, by their templates' indices, in any order; none: it has every one. So one
  /// implementation holds passes that only some frames need, and a frame without them costs what a member that never
  /// declared them does: the same bytes, passes and memory. An index past the fragment's slots is refused.
  ///
  /// An absent slot takes no memory, whatever `slots`, `reserve` and `extents` say of it, and its uses fall out of every
  /// pass: a record callback finds the use empty (RecordContext::uses), as for an absent input, and leaves out what
  /// needed the slot. That may be a whole dispatch, one whose indirect arguments the slot held, say: the pass's estimate
  /// still counts it (Cost::dispatches), and even a Calibrated one may then record fewer than it declares.
  ///
  /// A pass that declares a write, and writes only absent slots, is not emitted, and counts nowhere: no estimate, no
  /// limit, no chunk, no count asked of `counts`. A Build pass writes what the layer writes for it as it is recorded, which
  /// it declares a read of (SlotTemplate::recorded). The graph goes no further: a slot nothing but such a pass read is still
  /// written, unless it is named here as well. Every other pass is emitted unless it has no chunks (CutAxis, an extent of
  /// 0). So of two passes that write one slot, one of them another slot too that only some frames have, a frame has one
  /// or the other as a complementary set (Fragment::complements).
  ///
  /// Refused by name (Defect), since no pass or judge can do without the slot:
  ///   - an emitted pass that has it as a target of its rasteriser (a colour or a depth target);
  ///   - an emitted Copy pass that copies from it;
  ///   - an emitted combine (CutAxis::combine) of a pass that is not;
  ///   - a judged point with some of its readbacks (JudgedPoint). One with none left is not judged.
  ///
  /// The choice follows from the node's values and the frame's own data, never from `learned` or a demand, so that every
  /// attempt at a frame makes the same one. The graph cannot see where it came from. It refuses a retry whose work names
  /// other slots than an earlier attempt's same work did (its node, implementation and fragment, which is another with ids
  /// and another for a published product), by name (Defect).
  std::vector<std::uint32_t> absent;
  bool lacks(std::uint32_t slot) const { return std::find(absent.begin(), absent.end(), slot) != absent.end(); }
  /// Per output port (Main, Ids), per component of its form: the bytes the instance laid out for the product this work
  /// writes, summed over its parts (0 for a texture component; empty for a port the work does not write). It is a copy
  /// of what was laid out, for CPU work and `record` to read, and never an input: the instance writes it once `sizes`
  /// has returned, over anything the implementation put there. It takes in the learned capacities and a retry's
  /// demands as `outputs` did. Since it is part of what a CPU call is handed, a work whose Stream bytes embed such a
  /// size is run again whenever the size changes, even where nothing else about the work did.
  std::vector<std::vector<std::uint64_t>> output_bytes;
  /// The same per link of the work, in link order (one entry for a single node, equal to `output_bytes`; a fused form's
  /// last link's is `output_bytes`): what was laid out for each product the work writes, so an earlier link's ids are
  /// here too. A link's main product a fused form does not write (inside the chain) is empty, as is an ids port whose
  /// ids it does not write. Also a copy, never an input, and part of what a CPU call is handed.
  std::vector<std::vector<std::vector<std::uint64_t>>> link_output_bytes;
  std::uint32_t bands = 1, tiles = 1;
  /// The work counts its passes' estimates name (Cost), and the extents of their own cut axes (CutAxis): a count of the
  /// work from its values and the frame (a dispatch the GPU sizes: the maximum its argument writer clamps to).
  std::vector<Count> counts;
  /// Non-empty: the node cannot be sized (a capacity past what one slot may hold with the smallest part); the frame
  /// fails by name.
  std::string error;
  bool operator==(const Sizes&) const = default;
};

/// The worst single dispatch of one pass template at the finest chunk its axis allows (the whole pass with no axis, a row
/// quantum of a regional work): what the lowering compares with dispatch_ns and with the hard ceiling (hard_dispatch_ns).
struct FinestDispatch {
  std::uint64_t units = 0;  // the units of that chunk; 0: nothing is dispatched (a Copy or a Fill, an extent of 0, or a
                            // pass that is not emitted, Sizes::absent)
  std::uint64_t ps = 0;     // its estimate, in picoseconds (Cost); 0 where not `estimated`
  bool estimated = false;   // the template declares a Cost
  bool compute = false;     // a compute dispatch, which the hard ceiling holds; a render pass is only reported
  bool operator==(const FinestDispatch&) const = default;
};
struct FinestDispatches {
  std::vector<FinestDispatch> passes;  // per pass template
  /// What could not be priced ("" when all was): a count named by a pass's estimate or axis that `counts` does not give.
  std::string error;
};
/// Prices every pass of `fragment` at its finest chunk, over a raster of `width` by `height`, for the work counts
/// `counts`, with the lowering's own arithmetic: the lowering cuts a sized work by this same code, so for the counts its
/// `sizes` give the two agree to the picosecond. `by_rows`: the work is cut by rows (its implementation is regional and
/// its node writes no Records). For a promise made before `sizes` runs, give an upper bound of each count, with
/// Count::worst where the pass has an axis: without it a unit is priced at the average with a margin (Cost), which falls
/// as a promised extent grows. `absent`: the own slots the frame has none of (Sizes::absent): a pass that is not emitted
/// for want of them is priced at nothing, and no count is asked of it.
FinestDispatches finest_dispatches(const Fragment& fragment, std::span<const Count> counts, std::uint32_t width,
                                   std::uint32_t height, bool by_rows, std::span<const std::uint32_t> absent = {});

/// Why an executable does not fit a frame, as its check recorded it (FitContext::within): the limit and what passes it.
struct Misfit {
  std::string text;          // "": nothing was recorded
  std::uint32_t pass = ~0u;  // the pass template above the hard ceiling, where that is why, with both figures
  std::uint64_t estimate_ps = 0, bound_ps = 0;
  bool defect = false;  // the check's own error, whatever it answers: it leaves out a count a pass is priced by, or says
                        // no and records nothing
};

/// What an executable's check sees (Executable::fits): what is known of the frame before the resolver is asked. It holds
/// no learned capacity and no demand, so its answer is a function of the frame and the device, the same in every attempt.
struct FitContext {
  std::span<const Node* const> nodes;  // the node, or a fused form's links: values may be read here
  const Fragment& fragment;
  std::uint32_t width = 0, height = 0;    // as SizeContext's
  const void* frame = nullptr;            // as SizeContext's
  std::uint64_t dispatch_bound_ps = 0;    // as SizeContext's; between it and the ceiling a pass is lowered and reported
  std::uint64_t hard_ceiling_ps = 0;      // the device's hard ceiling (hard_dispatch_ns), in ps; 0: none
  bool by_rows = false;                   // the work would be cut by rows (finest_dispatches)
  /// The fragment priced for the counts promised: upper bounds of what `sizes` will give, in every attempt. `absent`: the
  /// own slots `sizes` will say this frame has none of (Sizes::absent), or fewer.
  FinestDispatches finest(std::span<const Count> promised, std::span<const std::uint32_t> absent = {}) const {
    return finest_dispatches(fragment, promised, width, height, by_rows, absent);
  }
  /// Whether no compute pass of it is above the hard ceiling at its finest chunk; the first that is, is recorded.
  bool within(std::span<const Count> promised, std::span<const std::uint32_t> absent = {}) const;
  /// Whether a figure of the executable's own is within its own limit; recorded, by the figure's name, where it is not.
  /// Any figure and any limit: work on a device whose class holds no ceiling, or, at a limit of 0, content it is not
  /// made for.
  bool within(std::string_view figure, std::uint64_t promised, std::uint64_t limit) const;
  /// What `within` last recorded. The refusal of a frame no member fits gives it, so a check that answers no records one
  /// first; a bare no is the check's own error (a Defect).
  mutable Misfit misfit = {};
};

/// How many parts the lowering cuts a byte component of `bytes` into under `slot_bytes_limit` (0: no limit): parts of
/// whole records, each at most the limit (at least one record). An implementation that writes such a component per
/// repetition sets its axis's count to this, and a use declared per repetition then names part r alone, whole.
std::uint32_t parts_of(std::uint64_t bytes, std::uint32_t record_bytes, std::uint64_t slot_bytes_limit);

struct Overflow {
  std::uint32_t capacity = 0;  // the fragment's capacity
  std::uint64_t demand = 0;
};
/// A demand no size can meet (Overflow::demand): a judge reports it for a request it saw at a capacity its node holds
/// PERMANENTLY at zero (one no size can raise at this preset), or one no capacity can hold. A capacity at zero only for
/// now (a deferred zero: a cold start, or history on a class over its target, which a real request raises on the
/// retry) is not one: there the judge reports the request's actual demand, never this. Growing cannot help, so a retry
/// would repeat identical work: a work sized with it as a capacity's learned value is refused, by name
/// (Refusal::Kind::Unsizable), after its own `sizes` (whose own error stands first), on every class and whatever its
/// estimates.
inline constexpr std::uint64_t kUnmeetableDemand = ~std::uint64_t(0);
/// The name of a figure an executable promises, as a judge reports it (Judgement::exceeded): text fixed when the engine is
/// compiled (a string literal), so a report allocates nothing and may outlive the frame.
class FigureName {
 public:
  constexpr FigureName() = default;
  consteval FigureName(const char* text) : text_(text) {}
  constexpr const char* text() const { return text_; }

 private:
  const char* text_ = "";
};

/// A judge's answer, in fixed storage (a judge allocates nothing). Each capacity is reported once, at its largest
/// demand; a fragment declares at most kMaxCapacitiesPerFragment (refused when it is lowered otherwise), so a judge
/// within its capacities never fills it. A distinct index past kMax distinct ones (only a judge reporting outside its
/// capacities reaches that) is not dropped silently: the first is kept in `dropped`, and the verdict treats it as an
/// index outside the fragment's capacities (Verdict::stray), terminal.
struct Judgement {
  static constexpr std::size_t kMax = kMaxCapacitiesPerFragment;
  std::uint8_t count = 0;
  std::array<Overflow, kMax> overflows{};
  std::optional<std::uint32_t> dropped;  // the first capacity index past kMax distinct ones
  /// What the frame needed of capacities that held it (Verdict::needs), each once, at its largest.
  std::uint8_t needed_count = 0;
  std::array<Overflow, kMax> needs{};
  std::optional<Overflow> less;  // smaller()'s, the first
  /// A figure the GPU found above what the executable promised of it (Executable::fits): the first reported.
  struct Exceeded {
    FigureName what;
    std::uint64_t promised = 0, reported = 0;
  };
  std::optional<Exceeded> broken;
  bool fits() const { return count == 0 && !dropped && !broken; }
  /// Reports that `what` was found above its promise. It is no overflow: no retry can cure a wrong promise, and it ends
  /// the frame as a Defect that names the executable, the figure and both values, over every demand of the frame
  /// (Verdict::broken_fit). The judge compares each pair itself, and is handed only words the GPU wrote, so the kernel
  /// writes the promised figure beside the one it found, which may be a lower bound (it may have stopped counting).
  void exceeded(FigureName what, std::uint64_t promised, std::uint64_t reported) {
    if (!broken) broken = Exceeded{what, promised, reported};
  }
  /// Reports what was needed of a capacity that held it, so that a loop which learned a larger one from another scene
  /// may ask for less later. It changes nothing for this frame; a judge that can't tell leaves it out.
  void needed(std::uint32_t capacity, std::uint64_t demand) {
    for (std::uint8_t k = 0; k < needed_count; ++k)
      if (needs[k].capacity == capacity) {
        needs[k].demand = std::max(needs[k].demand, demand);
        return;
      }
    if (needed_count < kMax) needs[needed_count++] = {capacity, demand};
  }
  /// `needed`, where that is what shows only once the product is made: it is right as it is, and made again at `demand` of
  /// this capacity it takes less memory. The frame isn't made again for that. A loop that stores the product is told which
  /// one it is (Verdict::smaller).
  void smaller(std::uint32_t capacity, std::uint64_t demand) {
    needed(capacity, demand);
    if (!less) less = {capacity, demand};
  }
  void overflowed(std::uint32_t capacity, std::uint64_t demand) {
    for (std::uint8_t k = 0; k < count; ++k)
      if (overflows[k].capacity == capacity) {
        if (demand > overflows[k].demand) overflows[k].demand = demand;
        return;
      }
    if (count < kMax) overflows[count++] = {capacity, demand};
    else if (!dropped) dropped = capacity;
  }
};

namespace detail {
/// The encoder a unit with a slot that holds no bump pool's header hands its record callbacks (instance.cpp).
class CheckedEncoder;
}  // namespace detail

/// The recording a RecordContext is recording into, held so that only RecordContext::pin reaches it: a record callback
/// cannot drop, submit or register hooks on the recording through its context. N3 makes it; a callback only passes the
/// context it is handed.
class RecordingReach {
 public:
  RecordingReach() = default;
  explicit RecordingReach(gpu::Recording& recording) : recording_(&recording) {}
  // Bound to the context it was made in: a callback cannot keep it, or hand it to a later pass's context, to pin on a
  // recording that is gone or is not the one being recorded.
  RecordingReach(const RecordingReach&) = delete;
  RecordingReach(RecordingReach&&) = delete;
  RecordingReach& operator=(const RecordingReach&) = delete;
  RecordingReach& operator=(RecordingReach&&) = delete;

  /// Of a call that only shows which pipelines a pass uses: every pin is granted, and pins nothing, and a row of a table
  /// is memory that nothing reads.
  static RecordingReach none_needed() { return RecordingReach(true); }

 private:
  friend struct RecordContext;
  friend class detail::CheckedEncoder;
  explicit RecordingReach(bool pretends) : pretends_(pretends) {}
  gpu::Recording* recording_ = nullptr;
  bool pretends_ = false;
  mutable std::vector<std::byte> row_;  // where it pretends
  mutable std::string refusal_;  // RecordContext::refusal
};

/// A rectangle of a node's output raster, at frame coordinates: origin (x, y) and extent (width, height), in texels of
/// that raster (the units of RecordContext::width and height: the frame's extent at the raster's grid scale, or its
/// explicit extent), with (0, 0) its first texel of its first row. A package kernel's wrapper takes it as its region's
/// origin and extent ("Package kernels", property 2).
struct Region {
  std::uint32_t x = 0, y = 0, width = 0, height = 0;
  bool operator==(const Region&) const = default;
};

/// The row of its pass's table a record callback writes (PassTemplate::table; RecordContext::table).
struct TableRow {
  /// Of Sizes::slots' bytes, starting at a multiple of kTableAlign. Empty where there is none to write: the template
  /// names no table, this frame has none (Sizes::absent), or the recording has stopped, which leaves nothing to record.
  std::span<std::byte> bytes;
  /// Its first byte as the kernel reads it, to push; 0 where `bytes` is empty. A kernel that reads texture handles from
  /// a row declares the address in its push as a uint64_t and casts it to a DescriptorHandle<T>* where it reads: Metal
  /// refuses a pushed pointer to textures, and only when a device compiles the kernel (shaders/graph/table.slang).
  std::uint64_t address = 0;
};
/// Every row starts at a multiple of this, which any block a shader reads by address may start at.
inline constexpr std::uint64_t kTableAlign = 256;
/// The distance between two rows of a table of `bytes` a row.
constexpr std::uint64_t table_stride(std::uint64_t bytes) { return (bytes + kTableAlign - 1) / kTableAlign * kTableAlign; }

/// A range of a pass's own cut axis (CutAxis; RecordContext::chunk).
struct Chunk {
  std::uint64_t begin = 0, end = 0;
  std::uint32_t index = 0, count = 1;
  bool operator==(const Chunk&) const = default;
};

/// How a record callback asks for a slot by its name (RecordContext::use, address, handle).
struct SlotAsk {
  bool may_be_missing = false;        // a slot this frame has none of is no error: the caller tells by the answer
  std::optional<std::uint32_t> part;  // of a use that became several graph uses: which, in RecordContext::uses' order
};

/// What a record callback is handed for one pass. Nothing in it creates or frees: the device is its read-only half (its
/// class, facts, table address), and the pipelines are the ones made when the implementation was warmed.
struct RecordContext {
  gpu::List& list;
  const gpu::Device& device;
  /// The implementation's pipelines, in the order its Executable::pipelines declares them.
  std::span<gpu::Pipeline* const> pipelines;
  const gpu::PassGraph& graph;
  std::uint32_t pass = 0;  // its index in the graph
  const PassTemplate& tmpl;
  std::uint32_t template_index = 0;
  std::uint32_t repetition = 0, count = 1;  // its index along its axis, and the axis's count
  /// Per template use, the graph uses it became, as indices into the pass's run of uses (none: an absent element, or
  /// an own slot this frame has none of, Sizes::absent).
  std::span<const std::vector<std::uint32_t>> uses;
  std::span<const Node* const> nodes;  // its node, or a fused form's links, with their values
  const Sizes& sizes;
  std::uint32_t width = 0, height = 0;
  const void* frame = nullptr;
  /// The recording being recorded, reached only through pin.
  RecordingReach recording{};
  /// The rectangle of its node's output this pass computes. Outside a run of regional nodes it is the whole raster,
  /// {0, 0, width, height}. Inside a run (L8; Executable::regional) it is a band of rows: x 0 and the raster's width, y
  /// and height the band's rows of this stage (for a fused stage, of its last link's output), never empty. The pass
  /// writes every texel of its main output (but what `needed` excuses, and what the form leaves undefined:
  /// Component::defined_by), and of its ids where they are demanded, in that rectangle and no other row;
  /// across the run each row of each product is written exactly once, by rows in order. It reads each input only within
  /// its rows grown by the node's reach and clipped at the raster (main and ids alike); an input that an earlier stage
  /// of the run writes has those rows complete when the pass runs (L5 checks it), and any other input is complete.
  /// Own slots inside a run: a rectangle's passes write, then read, only that rectangle's rows; a node whose own
  /// passes need a halo between them keeps it inside the node, or is not regional (Executable::regional). Its first
  /// Write is partial and preserves other rows. Every rectangle of the node binds the same full-size own slot, as
  /// `sizes` gave it, and nothing passes from one rectangle to the next through it; a Stream slot is written once, by
  /// the instance's CPU work before any pass, and read whole by every rectangle; but of a table each rectangle's pass
  /// writes and reads its own row (PassTemplate::table).
  Region region{};
  /// A pass with a CutAxis: the range of its axis this dispatch computes, [begin, end), its index among the pass's
  /// `count` chunks. A combine template: begin 0, end the axis's extent and `count` the chunks of the pass it combines.
  /// Any other pass: {0, 0, 0, 1}.
  Chunk chunk{};
  /// The rectangle of its node's main product that anything reads this frame, in the units of `region`: the whole
  /// raster, {0, 0, width, height}, unless the lowering granted less (Executable::input_region; Unit::needed says which
  /// and why not). Zero in width or height: nothing is read.
  ///
  /// Where it is granted, and only there, the producer may leave what lies outside it unwritten, in every component of
  /// the product (of a byte component, what belongs to texels outside). Its content is then undefined: whatever the
  /// memory held, or an earlier view's. The reader uses none of it, not even as an index or an address. Nothing else is
  /// excused but what the product's own form leaves undefined, granted or not (Component::defined_by): the declared
  /// access stays a whole Write, and every pass is opened and ended as declared, also where nothing is needed. A
  /// producer shrinks a dispatch and drops none, since a Calibrated Cost's count is exact
  /// (InstanceContext::count_dispatches). Where nothing is granted, all that `region` and `chunk` give is written, but
  /// for that.
  /// InstanceContext::lifetime_fill shows a reader that breaks its side.
  ///
  /// A rectangle may carry a narrower promise: where the frame data that both kinds share defines it as the bounds of a
  /// set, and says so where it gives the rectangle, a reader that states it (Executable::input_region) reads only that
  /// set, and the producer may leave the rest of the rectangle unwritten on the same terms. The graph grants the
  /// rectangle and knows nothing of the set; lifetime_fill still shows a reader that strays, since it fills the whole
  /// slot.
  ///
  /// It speaks of the main product only (never granted where the work writes ids), and only here: sizes, output layout,
  /// CPU work, estimates and cuts are those of the whole raster.
  Region needed{};
  std::uint32_t row = 0;  // the pass's row of its table (table())
  const Fragment* fragment = nullptr;  // `tmpl`'s, for the roles in a refusal
  std::span<const std::vector<std::uint32_t>> through = {};  // as `uses`, per PassTemplate::through
  /// Opens the pass as declared: a Compute or Native pass; a Render pass with an attachment per target use, a Write
  /// clearing and a ReadWrite or Read loading. Copy, Fill: none (call list.copy / list.fill with `pass`).
  gpu::PassEncoder* open() const;
  /// The row of its table this pass reads (PassTemplate::table), of the pass `open()` opened, `encoder`. No other pass
  /// has it, so the lists of a unit may be recorded at once.
  ///
  /// The callback writes every byte its kernel will read, at every recording: the memory is this recording's own, and
  /// holds nothing of an earlier one's (a retry's row is written afresh, while the recording it retries may still be
  /// read). It is the CPU's to write until the callback returns and never to read: it may be memory the CPU writes
  /// through without a cache. Under InstanceContext::lifetime_fill it holds a pattern when the pass is opened, which
  /// shows what a callback left unwritten and its kernel read.
  TableRow table(const gpu::PassEncoder& encoder) const;
  /// A slot by its name: the SlotRef of the pass template's use of it, whole (its element, component, product and link
  /// too). `use` gives the use of the pass's run that an attachment or an indirect dispatch takes; `address` and
  /// `handle` what the kernel reads it through, from `encoder`, the one open() gave (an address is 0 of a texture, as the
  /// layer has it).
  ///
  /// Refused by name, typed Defect: the recording fails, as with a refused pin, and what the callback records after is
  /// never submitted. The answer is then kNoUse, or 0.
  ///   - The pass's template names no such slot, and no holder it reads leads there (Fragment::holds). Always: a pointer
  ///     that a kernel reads through 0 hangs a GPU, and no validation layer tells of it.
  ///   - The template names it, and this frame has none of it (an absent element, Sizes::absent), unless `ask` says that
  ///     it may be missing.
  ///   - The use became several graph uses (every component of a form that has more, a product in parts, every element),
  ///     and `ask` names no part, or one past the last.
  /// Where a template names a slot twice, the first use that has what is asked answers. The two may differ in their
  /// parts (one of them kPerRepetition), and which of them answered isn't told: name such a slot by its place in `uses`.
  ///
  /// A callback that serves many passes, and gives each what it names, asks `names` first. What it then leaves 0 is its
  /// own to answer for.
  static constexpr std::uint32_t kNoUse = ~0u;
  bool names(const SlotRef& slot) const;
  std::uint32_t use(const SlotRef& slot, SlotAsk ask = {}) const;
  std::uint64_t address(const gpu::PassEncoder& encoder, const SlotRef& slot, SlotAsk ask = {}) const;
  std::uint64_t handle(const gpu::PassEncoder& encoder, const SlotRef& slot, SlotAsk ask = {}) const;
  /// Pins a resident range this pass reads (a mesh, instance data) on the recording being recorded
  /// (gpu::Recording::pin), and returns its address and handle. The range is one the node's parameters name, so its
  /// content is in the node's hash: the pin resolves what is read, it does not decide it. N4 hands a producer ranges
  /// and never addresses through the frame data.
  ///
  /// The address and handle may be written only into this recording's pushed blocks or stream regions. They are kept
  /// nowhere else: not in a node, the frame data or anything that outlives the call. The pin's lifetime is the
  /// layer's: it is released when this recording's last submitted segment completes, or at once when the recording
  /// submitted nothing; neither N3 nor its caller releases it.
  ///
  /// A refused pin (a range neither Uploading nor Published) returns a Pin that is not ok() and leaves the recording
  /// Refused, naming the range; `record` then fails with that refusal. A context that holds no recording (one not made
  /// by `record`) refuses every pin the same way, naming the range and the cause in refusal().
  gpu::Pin pin(const std::shared_ptr<gpu::ResidentRange>& range) const;
  /// The same of a group's every range at once (gpu::Recording::pin): in its order the addresses of bytes and the handles of
  /// textures, none where refused.
  std::span<const std::uint64_t> pin(const std::shared_ptr<gpu::ResidentGroup>& group) const;
  /// The first refusal, by name ("" when there was none): of a slot asked for by its name (use), of a pin this context
  /// could not take for want of a recording, or of a bump the checking encoder refused (below).
  ///
  /// In a unit with a slot that holds no bump pool's header (Unit::no_header), `list` is a checking list: the encoders
  /// its compute, render and native passes open (through open() or on `list` itself) forward every call to the layer's
  /// but a bump whose use names such a slot, which they refuse here (the recording fails, typed Defect). They see only
  /// pools declared through PassEncoder::bump: a Native pass's kernel that bumps a pool it never declared is beyond
  /// them. In any other unit `list` is the layer's own and nothing is checked.
  const std::string& refusal() const { return recording.refusal_; }
};

struct CpuContext {
  std::span<const Node* const> nodes;
  const Sizes& sizes;
  /// Per own slot: its stream region. Empty for any other slot, a pass's table included (that is its recording's), and
  /// for one no emitted pass reads: absent (Sizes::absent), or read only by passes that are not emitted for want of others.
  std::span<const std::span<std::byte>> stream;
  const void* frame = nullptr;
  std::uint32_t width = 0, height = 0;  // as SizeContext's
  /// Of late work (Fragment::late): the handles of the textures it names, in its order; 0 for an absent input.
  std::span<const std::uint64_t> handles = {};
};

/// A pointwise implementation's function, usable inside a fused form: the Slang function and its output's rounding.
struct Pointwise {
  std::string function;
  std::string rounding;
  bool operator==(const Pointwise&) const = default;
};

/// The functions of an implementation or a fused form.
/// One pipeline of an implementation, of any of the layer's three kinds.
using PipelineDesc = std::variant<gpu::ComputePipelineDesc, gpu::RenderPipelineDesc, gpu::TilePipelineDesc>;
/// Made on `device`; null with an error counted there where it refuses it.
std::shared_ptr<gpu::Pipeline> make_pipeline(gpu::Device& device, const PipelineDesc& desc);

struct Executable {
  /// The plan fragment. For a single node `shapes` holds one shape; for a fused form, one per chain link.
  std::function<Fragment(std::span<const NodeShape> shapes, const PlanContext&)> plan;
  /// Optional: the fragment in place of `plan`'s where the node's main product is published, of a kind stored Shared and
  /// with no ids demanded. What a production does only for the sake of its later readers goes here, such as learning how
  /// small a structure can be stored. The product is laid out for it before the resolver is asked, and again for `plan`'s
  /// where the answer is to keep it. Both write the same product (SizeContext::fragment says which one it is).
  std::function<Fragment(std::span<const NodeShape> shapes, const PlanContext&)> plan_published;
  /// Once per work the instance records, after the resolver has answered (never for a node under a hit, which a
  /// frame then never fails on). None: every own slot 256 bytes, one band.
  std::function<Sizes(const SizeContext&)> sizes;
  /// Optional and cheap: per output port (Main, Ids), per component of its form, a Bytes component's size (absent or 0:
  /// its record size times the raster; textures take the raster). The instance lays the node's products out, and asks
  /// for them, from this, before anything is sized, so it reads what `sizes` would (values, raster, learned
  /// capacities, the frame's data) and agrees with what `sizes` and `record` assume of the products. Read of an
  /// implementation only: a fused form's products are laid out by its links' own implementations.
  std::function<std::vector<std::vector<std::uint64_t>>(const SizeContext&)> outputs;
  /// Optional: the rectangle its passes may read of the main product at element `element` of input port `port`, in that
  /// product's own raster (Region); none, the whole of it. Zero in width or height: it reads nothing of it. One that
  /// does not lie inside the product's raster is refused by name (Defect).
  /// It is a promise: what lies outside is undefined (RecordContext::needed), so every pass of the work, in every path
  /// it may take, stays inside. A rectangle that shared frame data defines as the bounds of a set promises that set
  /// (RecordContext::needed). Pure: a function of the node's values and the frame's immutable data, asked at most once
  /// per input, and only for one the lowering may grant (a product whose ids are not demanded, of a group nothing has
  /// declined; Unit::needed): once a unit's recycling and reuse are settled, or before, where the answer decides whether
  /// a group read as one batch is recycled (Recycling). A fused form states it for itself, of its first
  /// link's inputs (`port` and `element` are that link's); one that does not is needed whole, and never taken for the
  /// member it stands in for, since the promise is about the form's own passes.
  std::function<std::optional<Region>(const SizeContext& reader, std::uint32_t port, std::uint32_t element)> input_region;
  /// Optional: whether it can run this frame: within the device's dispatch limits, and within any limit of its own, such
  /// as none of a kind of content it is not made for (then another member of its group takes the frames it does not).
  /// Asked while the node is first needed, before the resolver is asked for its product (so on a hit too) and before
  /// anything is sized, once per fragment the frame may record of it (without its ids and with them): so pure and cheap.
  /// No, with the figure and the limit it is above (FitContext::within): another member of the group is picked, or the
  /// fused form is not taken; with no member left, a frame that must produce the node is refused by name
  /// (Refusal::Kind::DispatchBound), and a stored product, or a fused form that fits, still serves it. Yes is a promise
  /// of the dispatch limits, whatever else the check looks at, so it is answered from upper bounds: refused at those
  /// limits afterwards, by the cut or in parts on apple_tile (Instance), the frame ends with a Defect that names the
  /// executable, and so it does where a judge reports more than was promised. None: it always fits. Where any member a
  /// fused form may stand in for has a check (the one a link names, or any of the group), the form has one too
  /// (Registry::add_fused); one that always fits says so.
  std::function<bool(const FitContext&)> fits;
  std::function<void(RecordContext&)> record;                      // none: each pass opened as declared and ended
  std::function<Judgement(std::uint32_t point, std::span<const std::span<const std::byte>> words)> judge;
  std::function<void(const CpuContext&)> cpu;
  std::optional<Pointwise> pointwise;
  /// Regional (L8): its passes compute any rectangle of its main output, at frame coordinates, reading each raster input
  /// within that rectangle grown by the node's reach, and a Records input whole, with no judged point, render pass or
  /// repetition axis of its own. A node that writes Records is in no run and is not cut by rows, whatever it declares (a
  /// table has no rows; the plan's print says so beside it). It may have CPU work, which runs once per instance before any pass and writes only stream data its passes read.
  /// The lowering may then run a chain of consecutive regional nodes rectangle by rectangle (plan.h, Runs), handing
  /// each pass its rectangle (RecordContext::region), and the bytes are those of the whole-extent lowering. Each of
  /// its fragments is checked when it is lowered: every pass Compute, on no axis, no judged point, no use a part or an
  /// accumulator, and one writer per product component: no two passes of the fragment write the same component of its
  /// main or ids output (an in-place ReadWrite after the Write included), so each row of a product is written once; own
  /// slots may be written by several passes. One that breaks it is refused by name. A fused form declares it of its
  /// fused kernel. Own scratch is read only within the rectangle's rows, so a node whose own passes need a halo
  /// between them (a separable pair inside one node, say) keeps that halo inside the node, or does not declare itself
  /// regional.
  bool regional = false;
  /// Every shader module its passes use. A fused form's, and those of every member a link may stand for (the one it
  /// names, or any of the group), must carry the layer's noContract mark (fusion's fourth condition, checked when the
  /// form is registered), but for one that both run: see FusedForm.
  std::vector<std::shared_ptr<const gpu::ShaderModule>> modules;
  /// Every pipeline its record callbacks use, each from one of `modules` (checked when it is registered). An Owner has
  /// them made for a device, before its frames or beside them (Pipelines::warm, begin), and they are handed to `record`
  /// in this order (RecordContext::pipelines).
  std::vector<PipelineDesc> pipelines;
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
/// Its fragment reads the main product of every present input of its links that comes from outside the chain; a match
/// whose fragment names no use of one is refused by name when it is lowered. A form with no use for an input lists its
/// port in ChainLink::absent.
struct ChainLink {
  std::string kind, group;
  std::uint32_t port = 0;  // links after the first: port reading the previous main (list: one step or reduction)
  /// The link's own step count (its NodeShape::steps, a function of the shape) the form is written for: 0, any; N,
  /// exactly N. A link whose kind can never have more than one step (no list port, no composite exposure) takes 0 or 1.
  std::uint32_t steps = 0;
  /// Input ports of the link's kind every element of which must be absent: the form matches only where they are (an
  /// element of another frame outside the scene's is absent). Each can be absent (PortDecl::optional) and is not
  /// `port` of a link after the first (add_fused).
  std::vector<std::uint32_t> absent = {};
  /// The member of `group` the form stands in for, by its implementation id: an instance takes the match only where that
  /// member is the node's pick (Chooser), so whoever picks decides for the form too. Empty: any member, whatever is
  /// picked. The registry holds the member by the time it is frozen (Registry::freeze).
  std::string member = {};
  bool operator==(const ChainLink&) const = default;
};
/// A fused form's bits are the chain's, because no module on either side contracts (the noContract mark). A module
/// without the mark is admitted where the form and the member a link names both run it: the same code, compared by its
/// content and never by its name, from the same entry points. That work is not fused, only its product is read by
/// another kernel. A driver may still compile it otherwise for other render state around it (a target less), and
/// Vulkan promises no equal positions across pipelines but for outputs marked Invariant: so the claim rests on the
/// form's byte test against the chain, which a gate job runs on each driver.
struct FusedForm {
  std::string id;
  std::vector<ChainLink> chain;  // two or more
  std::vector<gpu::DeviceClass> classes;
  bool ids = false;  // writes the ids port of each link that has one, when it is demanded
  /// Matches only where the ids of no link are demanded. For a form without `ids` whose first links do much of a frame's
  /// work: their ids would be made beside it by running that work again (instance.h), where the chain does it once.
  /// Not with `ids`.
  bool without_ids = false;
  Executable exec;
  /// Nonzero: an ordered reduction, not a chain. Two declarations (producer, consumer);
  /// the port is the consumer's same-frame list. Only this exact arity (>=2) matches.
  /// All callbacks see one link per producer in list order, then the consumer. Every
  /// producer must be elidable; otherwise the ordinary stored lowering runs.
  std::uint32_t reduction_steps = 0;
  bool runs_on(gpu::DeviceClass c) const;
};

class RegistrySnapshot;      // registry.h
struct Implementation;       // registry.h
struct ResolvedPreset;       // preset.h

/// The pipelines of a device's implementations: made by an Owner before the frames that use it (the layer's threading
/// model: Recording creates and frees nothing, so a kind's pipelines are made when its implementation is warmed on a
/// device; registration knows no device), or beside them on threads of their own (begin). An instance holds the set it
/// was instantiated against (InstanceContext::pipelines), and the threads recording its lists read it at once. Whoever
/// holds an instance keeps it, and so its set, until every recording made from it is done: an Owner's `wait` on the last
/// serial of each has returned, or its onDone has run. That is the layer's rule (it keeps nothing a pipeline names alive,
/// holding a raw pointer): the caller keeps a pipeline until every recording that drew or dispatched with it is done and
/// none of its lists is still being recorded. Letting go of a Recording handle ends nothing. A package that loads while
/// frames are in flight gets a further set, the old one with its implementations added, which shares every pipeline the
/// old one made and creates only the new ones; frames recorded against the old set go on with it.
class Pipelines {
 public:
  /// Owner, on any thread, also while frames recorded against `base` are in flight. The set holds every declared
  /// pipeline (Executable::pipelines) of each implementation registered for the device's class whose needs hold on it,
  /// and of each fused form that runs on the class. What `base` made for the same registered item (the Implementation
  /// or FusedForm object, which a snapshot made from another shares by pointer) is shared; only the rest is created, and
  /// what several of the items to create declare alike (one module, entry, state and label) once for all of them. The set
  /// holds the items it was warmed from. It takes no lock of N3's (the layer's computePipeline and
  /// renderPipeline take the device's lock only to raise a refusal). Null, with `error` naming the implementation and
  /// its pipeline, when the device refuses one, or when `base` was warmed on another device.
  /// `threads`, the caller's among them, create the pipelines side by side: a driver that has none of them cached can
  /// take a good part of a second over each. Where the host has no more threads to give, fewer make them all. The set is
  /// the one a single thread makes. A refusal still names the first in the registry's order; once it is seen no more are
  /// started, but those under way are finished, so the device may have counted more than one incident. What a creation
  /// throws comes out of this call. 0: as many as PALLADION_WARM_THREADS says, and the caller alone where it says nothing. The
  /// GPU suites are started with it (ci/jobs.d/k0.toml): each makes all of its registry's, for half an hour where one thread does.
  /// `preset`, resolved against this registry: only what it can choose, the members of its groups and the fused forms of
  /// them. An instance of another preset may then lack a set's pipelines, and is refused by name. So is, by this call, a
  /// preset resolved for another device class.
  static std::shared_ptr<const Pipelines> warm(const RegistrySnapshot& registry, gpu::Device& device,
                                               const Pipelines* base = nullptr, std::string* error = nullptr,
                                               std::uint32_t threads = 0, const ResolvedPreset* preset = nullptr);
  /// The same set, given at once and made beside its frames. A frame waits for the pipelines it uses and for no other
  /// (first; unmade in instance.h), and is never drawn with another in their place. The rest are made by up to `threads`
  /// threads, and none of them is started while a frame waits for one, while any are to be made for a later frame
  /// (later), or while `idle` says no: for a caller whose frames would lose those threads. It is asked every tenth of a
  /// second, on a thread of its own and under a lock, so it calls nothing of a set; the first of the sets that share a
  /// base has it for all of them, and empty is always. `threads` 0: what nobody asks for is never made, and what somebody
  /// does on as many as PALLADION_WARM_THREADS says, if it says any: for the GPU suites, whose devices draw a few frames
  /// each with a few dozen of a registry's thousand. Those that nobody asks for may so never be made,
  /// and those of a set that is gone are not. (Starting with those that most frames use, on every processor, before a frame
  /// asks was tried on 2026-12-23 and made the first picture 0.15 to 0.5 s later: the compiles that it did not need held up
  /// those that it did.) What `base` has begun is
  /// shared as what it has made is, and so is what any set has that was begun from `base`, or that `base` was begun from:
  /// whichever of them makes a pipeline, it is made once. The last pipelines that such further sets had made are kept
  /// when the set goes, and the next one takes those that it declares alike, of the same code: so a package that is opened
  /// anew at each edit, whose items are others every time, waits for what is new in it. One that the device refuses, or whose creation throws, is told
  /// to who asks for it (first), and stops no other; a further set tries it again. Null only as `warm` is for a wrong
  /// base or preset. The last set of those that share a base waits, as it goes, for the creations under way and drops the
  /// rest.
  static std::shared_ptr<const Pipelines> begin(const RegistrySnapshot& registry, gpu::Device& device,
                                                const Pipelines* base = nullptr, std::string* error = nullptr,
                                                std::uint32_t threads = 1, const ResolvedPreset* preset = nullptr,
                                                std::function<bool()> idle = {});
  /// Whether every one is made. From then on the set is what `warm` makes.
  bool complete() const { return body_->complete.load(std::memory_order_acquire); }
  /// Whether one was refused, as far as they are made: this set never completes, and a further one tries that one again.
  bool refused() const;
  /// Has those of `wanted` that are not made yet made before any other, each on a thread of its own as far as the host has
  /// processors, and calls `then` once none of them is outstanding: here and now where none is, otherwise on the thread
  /// that made the last. It gets the refusal of the first of `wanted` that was refused, by name, or nothing. It throws
  /// nothing, blocks for nothing, and does not hold the set. It is not called where the set goes first. `edit`: somebody
  /// sits before the frame. Then they go before other frames' too, and until they are there none is begun for a later one.
  void first(std::span<gpu::Pipeline* const> wanted, std::function<void(const std::string& refused)> then, bool edit = false) const;
  /// The same, waited for: "" or the refusal.
  std::string await(std::span<gpu::Pipeline* const> wanted) const;
  /// All of the set's, asked for and waited for like a frame's own: it ends however long others draw.
  std::string await_all() const;
  /// Has those of `wanted` made that a frame will ask for later, beside those that one waits for now, on a quarter of the
  /// host's processors and whatever `idle` says; none is begun while an edit's frame waits (first). A film's frames so
  /// don't meet its slow ones one after another. It waits for nothing and tells nobody.
  void later(std::span<gpu::Pipeline* const> wanted) const;
  /// `then`, as `first` calls it, once none of the set's is outstanding. It asks for none, so it is for who only wants to
  /// hear of it: where frames are drawn without end that may never be (`idle`). Who needs all of them takes await_all.
  void settled(std::function<void(const std::string& refused)> then) const;
  /// An implementation's pipelines in its declared order, or null when the set does not hold it, by name: the set's
  /// own entry for the kind and id. A fused form is named by kind "" and its id. In a set that is not complete, one that is
  /// not made has a stand-in at its place, which no device takes: `fill` puts the pipeline there once it is made.
  const std::vector<gpu::Pipeline*>* of(std::string_view kind, std::string_view id) const;
  /// The same for the registered item itself: null unless the set was warmed from this very item (not merely one of
  /// the same kind and id, registered elsewhere). Instantiation looks pipelines up this way.
  const std::vector<gpu::Pipeline*>* of(const Implementation& i) const;
  const std::vector<gpu::Pipeline*>* of(const FusedForm& f) const;
  /// Whether `p` stands in for a pipeline that was not made when it was read.
  static bool stands_in(const gpu::Pipeline* p);
  /// Puts what is made by now in place of its stand-ins, and says whether none is left.
  static bool fill(std::span<gpu::Pipeline*> pipelines);
  std::size_t size() const { return held_; }        // pipelines its items declare
  std::size_t created() const { return created_; }  // different ones among them that this set made, or makes: not its base's
  const gpu::Device* device() const { return device_; }

 private:
  struct Slot;   // one pipeline, made or not, and its stand-in
  struct Maker;  // the threads that make what sets of one base have begun
  struct Entry {
    std::shared_ptr<const void> item;  // the Implementation or FusedForm it was made for, held: its identity
    std::vector<std::shared_ptr<Slot>> slots;
    std::vector<gpu::Pipeline*> early;  // made, or stand-ins, as they were when the set was begun
    std::vector<gpu::Pipeline*> made;   // written once, before `complete`
  };
  struct Body {
    std::map<std::pair<std::string, std::string>, Entry, std::less<>> entries;
    std::atomic<bool> complete{false};
    void finish();
  };
  static std::vector<std::shared_ptr<Slot>> slots_of(std::span<gpu::Pipeline* const> wanted);  // those not a plain pipeline
  static std::shared_ptr<Pipelines> collect(const RegistrySnapshot&, gpu::Device&, const Pipelines* base, std::string* error,
                                            const ResolvedPreset*, bool begun, std::vector<std::shared_ptr<Slot>>& todo);
  const std::vector<gpu::Pipeline*>& list(const Entry& e) const { return complete() ? e.made : e.early; }

  std::shared_ptr<Maker> maker_;  // null in a warmed set. The body goes before it, whose end waits for its threads
  std::shared_ptr<Body> body_ = std::make_shared<Body>();
  const gpu::Device* device_ = nullptr;
  std::size_t held_ = 0, created_ = 0;
};

}  // namespace palladion::graph
