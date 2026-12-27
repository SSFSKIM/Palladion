// The plan's instances (C12 N3, "The lowering", L2 and L4 to L7, and "The verdict handed to N4"): a plan made into
// pass graphs in the layer's form (pass_graph.h) for one frame.
//
// L2. An instance is a function of the plan and of what the plan must not see: the stream data's sizes (each
//     implementation's `sizes`, which may count from the frame its node belongs to), the resolver's answer per product
//     the plan stores Shared (read it; produce it here and publish it; produce it here and keep it), the capacity
//     table, and the chooser's pick per identity group among the members whose needs hold on the device and that fit
//     the frame (Executable::fits, asked when the walk first needs the node, before the resolver is asked for its
//     product, so on a hit too). Where no member fits, a stored product or a fused form that fits still serves the
//     node, and a unit that has to produce it refuses the frame by name (DispatchBound). The extent is
//     the preset's output size (PresetSettings.output_width and output_height, in the preset key), the same for every
//     frame of the preset. A hit, a miss that publishes and a miss that keeps are one plan and three instances. An
//     instance is one or more units, each a pass graph with its bindings, its reservation, its CPU work, its record
//     callbacks and its judged segments. A node of another frame is produced, read or published like any other: no
//     instance relies on another frame's instance to publish. Its sizes, CPU work and record read the data of the frame
//     it belongs to, which N4 supplies (InstanceContext::frame_at: its worker describes the frames of its window).
//     The resolver is asked only for a product a unit would bind, walking from the picture and the roots (then from each
//     product answered publish) through the inputs, in the plan's order, and never below a product answered read: what
//     lies under a hit is not in the instance (no work, slot, reservation or unit). So the questions and their order
//     are a function of the plan and of the answers given. A product is laid out, and asked for, from its form, the
//     raster and its implementation's optional `outputs` (exec.h); `sizes` runs after every answer, once per work a unit
//     records, so a node under a hit is never sized, its capacities are never looked up unless its `outputs` reads
//     them, and one that cannot be sized fails the frame only where it is produced.
//     An instance may be made for chosen products and no picture (InstanceContext::only): it starts from them wherever
//     this header says from the picture and the roots, and makes no ids.
// L3. A product the resolver says to read is bound read-only; one it says to publish is produced in a unit of its own
//     and bound read-only where it is read, or, hosted (Resolution::own_unit), in the frame's unit, which writes it in
//     the store and reads it there; one it says to keep is a frame-local slot of the host's recording, written
//     in the same form and read as a published one is, or elided where a match the instance takes covers it (plan.h,
//     Fusion). `no_reuse` asks the resolver for a fresh product every time, and the answer is to produce and keep it.
//     Ids: a node's ids are made in the frame's own unit, into a frame-local slot, never read from the store. The
//     production that writes the node's main product there writes both (its fragment with ids, or a fused form that
//     writes ids); where its main product is read, published from a unit of its own, or elided by a fused form that does
//     not write ids, one more production of the node writes its ids and its main product into a slot of its own that
//     only other such productions read (a shadow production), and the inputs it needs that this unit does not hold are
//     made by shadow productions too. So an ids demand never changes how the main products are lowered, but for a
//     fused form that says it is without ids (FusedForm::without_ids), which such a frame does not take; the chain
//     gives the same bytes. A hosted product is one the unit writes, so its production writes its ids too.
// L4. Units and their order. Each product this instance produces and publishes, but one the frame's unit hosts
//     (Resolution::own_unit), has a recording of its own (a Producer unit) on a frame of its own, holding the
//     publishing node and every ancestor whose product is neither published nor read; it comes before every unit that
//     reads the product (units are listed in admission order, producers first). The frame's own work is the last unit;
//     in an instance for chosen products alone that work is the products it hosts, and with none hosted it has no such
//     unit.
//     Which products the resolver permits (Resolution::own_unit) the frame's unit hosts is chosen once, from the
//     answers and before anything is sized. A permitted product has a unit of its own by any of these rules, applied
//     until none finds another; Instance::reports then names the product and the rule:
//       - the frame's unit completed in an earlier attempt (retry): no unit is left to write it;
//       - a unit of the instance reads a product that is not trusted (Resolution::trusted), one that structures it reads
//         name included (Form::names_inputs): nothing is hosted. No circle of waits so closes through a frame that
//         hosts: with q made from p, frame A hosting p, frame B giving q a unit of its own that reads A's p, and A then
//         told to read q, each would wait for the other. One that no unit reads (ProductAnswer::left_out) says nothing
//         of the others;
//       - a unit of its own reads it: that unit comes before the frame's.
//     A retry chooses again by the same rules, over its own answers. Either choice is safe: the one segment of a unit
//     that hosted is rejected whole, its products with it, so a retry carries nothing of what it wrote and makes them
//     anew in products the resolver gives it. What that unit carried from an attempt before stays the frame unit's.
//     Inside a unit the passes take a deterministic topological order of their slots' dependencies: work that no judged
//     point precedes first (so the segments a retry would carry come
//     before a segment that can be judged to have overflowed), then (with stream_steps) ready unjudged Step accumulations, then
//     on apple_tile the current encoder kind, then program order (canonical node order, production before shadow,
//     fragment order). A judged work writes all its judged readbacks before another judged work's pass is taken. Works
//     abreast (Fragment::abreast: of one implementation, none waiting on another, their scratch together within
//     `abreast_bytes`) stand at the first one's place and are taken template by template, all of them once all that any
//     of them waits on is done: one judged work here, and one segment. In a
//     recycled group (Recycling) no pass of a product's work is taken before every use of the batch before its own has
//     been (a batch: the products its reader's passes read together), and a reader in a run of one is emitted a step at
//     a time (each template's bands before the next's), so the rule never meets the band order; a unit that cannot be
//     ordered so declines the group by name and is ordered without it. `timed` with a declared product is refused by name (Defect): its program order bypasses the rule.
//     A reader that states what it may read of an input (Executable::input_region) has that rectangle granted to the
//     input's producer (RecordContext::needed) where the input is a recycled product whose producer writes no ids. The
//     grant is made after every check that can still decline a group, and is never changed: a
//     retry's instance decides again. It moves no size, estimate, cut, order or plan, and a granted slot is never kept
//     (Defect); every other product is needed whole, with the reason in Unit::needed.
//     A work emits none of its passes that write only own slots its frame has none of (Sizes::absent), nor any use of
//     such a slot. Every rule here speaks of what is emitted: a judged point left without readbacks is none, so it ends
//     no segment, and a work with no other counts as unjudged. Only the choice of what to host, made before anything is
//     sized, goes by what the fragment declares.
//     With `timed`, program order, with a timestamp before and after each node's passes; with the test-only
//     InstanceContext::time_each_dispatch, a timestamp before and after each dispatch instead, and with the test-only
//     InstanceContext::time_each_pass, before and after each pass template's consecutive dispatches. With the
//     test-only InstanceContext::empty_bracket, two timestamps with nothing between open each unit.
//     A segment ends after the last write of each judged point's readbacks and its closing timestamp if adjacent, and
//     after the hand-offs that follow there (a surface goes to its encoder with what wrote it), no later than a
//     Producer unit's product's last write and each Readback root's last write, so each of those lies in its unit's
//     last segment; a frame's unit that hosts products is one segment, so one verdict carries every
//     demand; lists follow `lists_per_frame` inside segments. On apple_tile no list starts
//     inside a run of consecutive render passes on the same colour and depth targets: a list start inside one moves to
//     the run's end, and so does a segment's end (the run's later passes then run before the verdict), refused by name
//     where that would pass a Producer unit's product's last write or a Readback root's. A product slot whose last
//     write lies before the unit's last segment, and a root's other than a Readback root's, is kept, so a retry can
//     carry it; a shadow slot never is, and with InstanceContext::keep_roots_only the roots alone are. A Readback root is so never kept: its owner holds its bytes in the last
//     segment's hook (gpu::Recording::holdReadback refuses a kept slot), and a retry writes it again.
//     After ordering, compatible private GPU temporaries with disjoint lifetimes may be one slot. Its SlotSite
//     names the first user and the segment of the last write; all uses name that slot for dependency derivation.
// L5. The checks every instance passes before it is handed over (check_unit), each refused by name:
//       L5.parts        every read of a slot follows one whole write or a complete set of parts; a read by rows
//                       (L8) follows writes covering those rows, and writes by rows covering every row are whole
//       L5.target       the first writer of a render target declares Write (clear or discard); a later pass that draws
//                       into part of it declares ReadWrite (load)
//       L5.readback     each judged segment has Readback slots of its own, written by that segment only
//       L5.stream       a Stream slot's key is the plan's (from its node, its role and whether its work is a shadow
//                       production), so the CPU can write the frame's region before the graph exists; a retry's unit
//                       (Unit::continues) runs no CPU work whose every Stream slot is a region the unit it continues
//                       left written on the frame at the same bytes, by a work handed the same (StreamWrite), and a
//                       Stream slot of a key the frame holds at other bytes is refused by name in prepare, never written
//       L5.reservation  each unit's reservation is at least what its slots need at once
//       L5.validate     the layer's validate
//     memoised by the graph's shape and its part and judged annotations (the reservation is checked every time). And
//     before a unit is recorded (prepare): L5.read, every product it reads from the store is complete or being
//     produced, so a read the resolver answered for a product nobody produced, publishes or was admitted to publish is
//     refused by name and never waits.
// L6. Capacities: a count the implementation makes from the frame, else (with `capacities` on) the capacity table,
//     kept per (kind, implementation, role, preset key), else the implementation's first size. A retry's demand comes
//     first.
// L7. Retry: an instance that overflowed is instantiated again with the demand as the capacity (or more parts where a
//     split size is reached). The cutoff of a unit is its first segment that failed, was rejected, was invalidated or
//     was judged to have overflowed. Whole kept products written before it carry at their original sizes and splits,
//     except for writes by works with a judgment at or beyond the cutoff and their transitive dependents. This
//     includes writes to inputs, which must be restored before replay. The judgment belongs to this unit's work,
//     not to all works sharing a learned capacity. A retry that cannot be sized fails the frame by name.
//     It keeps the picks and takes exactly the matches of the attempts before it over every node they lowered, and so
//     asks nothing of the products those matches elide (retry, below). A work that names other slots absent
//     (Sizes::absent) than the same work of an attempt before it did (Instance::WorkId) is refused by name (Defect):
//     the choice did not come from the frame. There is no retry for a judge that found more
//     than its executable promised (Judgement::exceeded): the frame ends by name, a Defect (Verdict::broken_fit).
// L8. Runs of regional nodes (plan.h, Runs). A unit takes a plan's run where two or more of its consecutive stages are
//     works of the unit, none a shadow production, each of whose implementation (the chooser's pick, or a fused form
//     lying inside the run) declares itself regional, each product a stage writes or reads by rows in one slot per
//     component, and each stage reading the previous one's main product from this unit's own slot (not the store, not
//     carried). Its stages are then lowered band by band in lagged row bands (RunSite), each pass handed its rectangle,
//     with no pixel of a product computed twice; the passes of the unit's other works keep their order around the run.
//     The band height is the smaller of the bytes rule, `band_bytes` (per class, tuning) over the bytes a row of the
//     run's products holds, and the time rule, the most rows one dispatch of each stage may compute within
//     `dispatch_ns` (exec.h, Cost), rounded down to a multiple of the stages' row quanta and at least one
//     (Fragment::row_quantum, whose multiples a lagged stage's lag and its rows per dispatch are too); the last band's
//     rectangle of a lagged stage is cut again to the time rule. A band's uses carry their rows (UsePart), and L5.parts checks reads by rows against the writes before
//     them. Where the answers or the picks leave fewer than two stages, the stages lower whole-extent, except that a
//     regional work the time rule cuts is a run of one node (RunSite::kAlone), whatever `band_bytes` is.
// The bound on one dispatch (exec.h, Cost and CutAxis; tuning `dispatch_ns`). When a work is sized, each emitted pass's
//     estimate is made from its counts; a pass on an axis of its own is cut into the fewest chunks whose worst single
//     dispatch stays within the bound (PassCut::single), at multiples of its finest chunk, equally long or, where its
//     counts have running totals (Count::prefix), each as long as what it holds allows, each one record call of at
//     most Cost::dispatches dispatches handed its range (PassSite::chunk), a later chunk's Write kept as a ReadWrite. A
//     pass above the bound at its finest cut lowers one over-bound chunk per finest unit (by running totals, one where a
//     finest chunk itself is above it, and longer ones beside it), on every class, recorded
//     (PassCut::over, Instance::over_bound_chunks, the print and a named report); a compute dispatch above its class's
//     hard ceiling (hard_dispatch_ns, registry.h) is refused by name (Refusal::Kind::DispatchBound: cured only by a
//     finer cut axis or another preset, never by a retry; the loop fails the position by name and stops the job), and
//     as a Defect where its executable had said it fits (Executable::fits). A
//     pass with no estimate is reported (Instance::reports). Every pass carries its estimate (PassSite::estimate_ps),
//     which graph-check compares with its timestamps.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/graph/plan.h"

namespace palladion::graph {

// ---- The three interfaces N4 implements ---------------------------------------------------------------------------

enum class Answer : std::uint8_t {
  Read,     // the store holds it (complete, or being produced): bind it read-only
  Publish,  // produce it here into this product, which the store then serves: in a unit of its own, or hosted by the
            // frame's (Resolution::own_unit)
  Keep,     // produce it here, in the host's recording, unpublished: a frame-local slot, never a hit for another frame
};
const char* name(Answer);

struct ProductRequest {
  ir::Hash key;  // product_key(node hash, port, preset key, render epoch, stored layout)
  std::string label;
  std::vector<gpu::ComponentDesc> components;  // as this frame would produce it: its form's components, cut as `split`
  /// Per component of the product's form, the slots it is cut into here: 1 for a texture; for a byte component, the
  /// part count, which follows from its bytes (so from capacities) and slot_bytes_limit. Not in the key: a product of
  /// one key may be stored at another split, and its reader takes the stored one (Resolution::split).
  std::vector<std::uint32_t> split;
  bool fresh = false;  // `no_reuse`: answered Keep
  /// A port with an offset reaches it: by construction another frame of the job wants it (the node is a neighbour this
  /// frame reads), so the scheduler's default for it is to publish, with single flight. Constant time per product.
  bool offset_read = false;
  /// Its place is read at an offset, so other frames' graphs likely read it too (a host node a neighbour reads).
  bool place_read = false;
  std::int32_t frame = 0;  // the frame of its node, as an offset from this frame
  /// Of a form whose structures name its inputs' (Form::names_inputs): those inputs' products, as answered before it. A
  /// stored one is an answer only if it was published with these very products, in this order; one that names others is
  /// of no use to anybody and is replaced. Kept is always an answer.
  std::vector<std::shared_ptr<gpu::Product>> names;
  /// Kept, it would be elided: a match that fits (Executable::fits) and that no answer so far rules out covers it, were
  /// every product not yet asked for kept too. Published, it is made by its node's own work and that match is not taken.
  /// Never of a product the instance is made for (InstanceContext::only).
  bool elidable = false;
};
struct Resolution {
  Answer answer = Answer::Keep;
  std::shared_ptr<gpu::Product> product;  // Read and Publish
  /// Read: the split the stored product was published with (its publisher's ProductRequest::split), which the store
  /// keeps beside it; the reader binds the product's components at that split. Empty: the request's.
  std::vector<std::uint32_t> split;
  /// Publish: whether the product needs a unit of its own, which is done before the frame is. False permits the
  /// instance to host it: the frame's unit writes it into the store and reads it there, so the frame's works share
  /// scratch with its producer's. Another frame that reads it then waits for the whole of this one. Whatever it is, the
  /// product is a published one to everything but its unit: no match elides it, it is neither recycled nor granted a
  /// region, and no run of regional nodes goes through it. It is a permission: the instance decides, once, which of
  /// these the frame's unit writes, and any may still be given a unit of its own (L4 has the rules). Unit::products is
  /// the only record of what it hosts.
  bool own_unit = true;
  /// Read: whether no circle of waits can close through this read: every submission that wrote the product is final and
  /// clean, or whoever makes it waits for nothing that this instance's maker makes, now or later (a frame loop's frames
  /// that each wait only for earlier ones). An instance hosts (own_unit) only if that holds of every product it reads from
  /// the store; false is always safe and costs only the hosting. Not read on Publish and Keep.
  bool trusted = false;
};

/// Read it, produce it here and publish it, or produce it here and keep it; with single flight, the store's budget and
/// eviction. "Read" only for a product that is complete, being produced, or in a producer unit already admitted;
/// otherwise this frame produces it, whatever frame its node belongs to. Publish gives a product whose components are
/// exactly the request's, and the store keeps the request's split with it: a product it holds that failed is replaced by
/// a new one made from the request, as is one never produced whose components differ from the request's; a product is
/// never resized in place (its split may differ, since the part count follows from bytes). An instance refuses, by
/// name, a product whose components do not match: on Read, a texture's format or extent, or a component's kind, other
/// than this frame's (the extent is the preset's), or a split that is not the form's; on Publish, components other
/// than the request's. N4 implements it; LocalResolver is N3's single-threaded one for its tests and tool.
class Resolver {
 public:
  virtual ~Resolver() = default;
  virtual Resolution resolve(const ProductRequest& request) = 0;
};

/// Which member of an identity group runs (the plan holds the fragment of every member registered for the class). It is
/// handed the members whose needs hold on the device (ResolvedPreset::runnable) and that fit the frame
/// (Executable::fits), in registration order, where that leaves it a choice, once per node and instance. Bytes are equal
/// whichever. A fused form whose link names a member (ChainLink::member) follows the pick and is no question of its own.
class Chooser {
 public:
  virtual ~Chooser() = default;
  virtual std::uint32_t choose(std::string_view kind, std::string_view group, std::span<const std::string> members) = 0;
};
/// The default: the first registered.
class FirstChooser final : public Chooser {
 public:
  std::uint32_t choose(std::string_view, std::string_view, std::span<const std::string>) override { return 0; }
};

/// A capacity's id: the kind, the implementation and the role, with the preset key, never the node, so what one frame
/// needed serves the next, whose node has another hash, and never another output size: `extent` is the node's (Node::extent),
/// zeros for the preset's own. A fused form's kind is its links' kinds joined by '+', its implementation the fused form's
/// id. `node` is the node's hash where the fragment says its capacities are the node's own (Fragment::node_capacities),
/// and zero otherwise.
struct CapacityId {
  std::string kind, implementation, role;
  ir::Hash preset;
  ir::Hash node{};
  std::array<std::uint32_t, 2> extent{};
  auto operator<=>(const CapacityId&) const = default;
};

/// What earlier frames needed. It changes speed only (the `capacities` sweep); its lifetime is N4's.
class CapacityTable {
 public:
  virtual ~CapacityTable() = default;
  virtual std::optional<std::uint64_t> get(const CapacityId&) const = 0;
  virtual void learn(const CapacityId&, std::uint64_t demand) = 0;
};
class LocalCapacityTable final : public CapacityTable {
 public:
  std::optional<std::uint64_t> get(const CapacityId& id) const override;
  void learn(const CapacityId& id, std::uint64_t demand) override;
  std::size_t size() const { return table_.size(); }

 private:
  std::map<CapacityId, std::uint64_t> table_;
};

/// N3's single-threaded resolver, for its tests and tool. A key it holds is read when its product is complete or being
/// produced (with the split it was published at), and produced again when its product failed (published into a new
/// product made from the request) or was never produced (into the same product when its components are the request's,
/// else into a new one): it never answers Read for a product nobody produced or is producing, and never resizes a
/// product. A key it does not hold is answered by `policy` (Publish by default: the product is made and held; Keep:
/// nothing is held; Read is taken as Publish). A fresh request is answered Keep.
class LocalResolver final : public Resolver {
 public:
  LocalResolver(gpu::Device& device, gpu::Budget& budget) : device_(&device), budget_(&budget) {}
  Resolution resolve(const ProductRequest& request) override;
  std::function<Answer(const ProductRequest&)> policy;
  /// Resolution::own_unit of what it publishes; empty: every product has a unit of its own.
  std::function<bool(const ProductRequest&)> own_unit;
  /// Test-only: where it says false, a Read is answered not trusted (Resolution::trusted). Empty, or true: trusted once
  /// the product is complete, as it is here: its verdict was given before it settled.
  std::function<bool(const ProductRequest&)> trusted;
  std::shared_ptr<gpu::Product> find(const ir::Hash& key) const;
  /// Every key asked, in order (a test's record of what was asked again).
  const std::vector<ir::Hash>& asked() const { return asked_; }
  void forget() { store_.clear(); }
  /// Evicts one key.
  void forget(const ir::Hash& key) { store_.erase(key); }

 private:
  struct Held {
    std::shared_ptr<gpu::Product> product;
    std::vector<std::uint32_t> split;
    std::vector<std::weak_ptr<gpu::Product>> names;  // ProductRequest::names
  };
  gpu::Device* device_;
  gpu::Budget* budget_;
  std::map<ir::Hash, Held> store_;
  std::vector<ir::Hash> asked_;
};

/// The stored layout of a product: its form's id and the rule its components are split into slots by,
/// `slot_bytes_limit` (a byte component of more than that is cut into parts of whole records). In the product key and
/// in no other key. It holds no part count: that follows from the product's bytes, which capacities set, so it is the
/// stored product's own (ProductRequest::split, Resolution::split), and a reader can compute the key before it reads.
ir::Hash stored_layout(const std::string& form, std::uint64_t slot_bytes_limit);

// ---- The instance ---------------------------------------------------------------------------------------------

struct Work;

struct InstanceContext {
  const Graph* graph = nullptr;
  const Canonical* canonical = nullptr;
  const Plan* plan = nullptr;
  /// The snapshot every read of the registry is made against; the instance holds it (Instance::registry).
  std::shared_ptr<const RegistrySnapshot> registry;
  const ResolvedPreset* preset = nullptr;  // its output size is every frame's extent
  Resolver* resolver = nullptr;
  Chooser* chooser = nullptr;            // null: the first member whose needs hold
  CapacityTable* capacities = nullptr;   // null: none learned
  /// Demands of an earlier instance of this frame (Instance::demands), which seed this one's own: each sizes its
  /// capacity before the learned table does, whatever `capacities` says, and an id this instance does not have is
  /// ignored and not kept in its demands (a chain taken or not on asking again, another member). N4 passes them when a frame whose grown retry
  /// cannot bind is instantiated afresh: no carry, every product asked again. Precondition: the loop retires the failed
  /// instance's open claims before the fresh one asks, or single flight makes it wait on its predecessor. The table is
  /// not written here: it learns from the frame that fits. A retry's own demands come from its carry instead.
  std::map<CapacityId, std::uint64_t> demands;
  ir::Hash render_epoch;
  const void* frame = nullptr;           // the frame's own data, for sizes, record and CPU work
  /// Not empty: this instance makes these products for the store, and no picture. They are indices into Plan::products,
  /// each a product stored Shared, in any order; another index is refused by name. The questions, the matches and the
  /// works start at them, not at the picture and the roots: no root is made, no surface is needed, and no ids are made.
  /// Everything else is as in the frame's own instance, so each has the key and the bytes it has there.
  ///   - The resolver is asked for each, before anything they are made from, and is not told that a match could elide one
  ///     (ProductRequest::elidable): what is named here has a reader elsewhere. One answered Read, or Keep (the store has
  ///     no room for it, say), is left out, as Instance::answers shows, and an instance with none left has no unit. Where
  ///     another that is named is made from one answered Keep, it is made and kept for that one, as any product is.
  ///     Structures that name their inputs' (Form::names_inputs) drop out too where one of those inputs is kept; the
  ///     others of them, promised to the store by then, are still made, each in a unit of its own.
  ///   - The frame's unit hosts those that the resolver permits (Resolution::own_unit) by the rules it always goes by
  ///     (L4), so that a pack of them shares one unit's scratch and has one verdict. One that a rule turns away has a
  ///     unit of its own, and Instance::reports names the rule.
  /// A retry makes what the attempt before it was making, whatever this says (Instance::only).
  std::vector<std::uint32_t> only;
  /// A neighbour's frame, by its offset from this frame: the data its nodes' sizes, CPU work and record read (its
  /// extent is the preset's, as this frame's is). N4 supplies it (its worker describes the frames of its window; N1's
  /// description is random-access). Null: this frame's data for every node.
  std::function<const void*(std::int32_t offset)> frame_at;
  /// The data of one node, of this frame or a neighbour's, that is made from other data than its frame's own, by its hash (a key view, whose
  /// camera is another; its own `sizes` must check it as the frame's is checked). Null, or null for a node: the frame's.
  std::function<const void*(const ir::Hash& node)> node_frame;
  /// The data of the frame's other contexts (graph.h), from context 1 on: what `frame` and `frame_at` are for context 0.
  /// An instance whose plan has a node of a context, or of a context's neighbour, that is not here is refused by name.
  struct Context {
    const void* frame = nullptr;
    std::function<const void*(std::int32_t offset)> frame_at;
    /// The picture size it was described for; 0: the preset's. Another size than the preset's is refused so far, in one
    /// place (Build::check_contexts), since every raster is the preset's.
    std::uint32_t width = 0, height = 0;
  };
  std::vector<Context> contexts;
  std::vector<std::shared_ptr<gpu::Surface>> surfaces;  // per output root into a surface form, in the plan's root order
  /// The warmed pipelines the instance is recorded with, which it holds (Pipelines: whoever holds the instance keeps it
  /// until every recording made from it is done, an Owner's `wait` on its last serial returned or its onDone run). A
  /// work whose implementation has a record callback and is not in the set fails to instantiate, by name. Null: an
  /// instance to inspect only (a plan's tool), whose recording is refused.
  std::shared_ptr<const Pipelines> pipelines;
  /// The device the instance is admitted and recorded on: each unit's reservation is its Device::need (a texture as the
  /// backend places it, padding and alignment included), and so is what `growth` asks for. Required with `pipelines`,
  /// and the device they were warmed on. Null: an instance to inspect only, sized by the device-free needOf, a lower
  /// bound. The device reaches the instance only: the plan, its memo key and everything `lower` reads stay
  /// device-free (L1).
  gpu::Device* device = nullptr;
  /// Keeps nothing for a retry but the roots and what this instance was carried itself (SlotDecl::kept): the rest has to
  /// last no longer than the unit that made it, so its memory needn't be the frame's own. A retry after an overflow then
  /// makes all of the frame's unit again; the store's products stand, and so does what the verdict taught. For frames that
  /// are seldom made again. It changes no byte of any product. Each attempt goes by its own: a retry with this off keeps
  /// for the next one.
  bool keep_roots_only = false;
  /// Every segment of a unit's recording is submitted in one gpu::Device::submit, one after another, so its temporaries
  /// may all lie in the queue's memory (gpu.h). Off: the segments may go apart (gpu::PassGraph::pieces).
  bool submitted_whole = false;
  /// Reuse one physical slot for disjoint private GPU temporaries. Off: distinct storage as a comparison.
  bool reuse_scratch = true;
  /// The device places a graph's slots in memory they share by their lifetimes (gpu.h, "Slots that share memory";
  /// Device::options().shareMemory). reuse_scratch then gives one slot to a recycled group's products alone, whose order
  /// is made for it; every other temporary keeps its own, since one for several would live from the first's first use to
  /// the last's last.
  bool placed_by_lifetime = false;
  /// Test-only (graph-check's case f, dispatch_timing.h): a Timestamp pass before and after each dispatch (every Work
  /// pass but a Copy or a Fill: each chunk, band and repetition on its own), in place of `timed`'s brackets around a
  /// node, which it supersedes; `timed` still sets the order. Off by default; it is not tuning and enters no key and no
  /// plan, so no production path pays for it.
  bool time_each_dispatch = false;
  /// Test-only (the stamp-free calibration, dispatch_timing.h's run_times at RunGranularity::Pass): one Timestamp pair
  /// around each pass template's dispatches within a node (its chunks, every pass but a Copy or a Fill), nothing
  /// inside, in place of `timed`'s brackets around a node; `timed` still sets the order, and nothing is reordered. Each
  /// template's dispatches must be consecutive in that order: where they interleave (a run's stages band by band, a
  /// template repeated per step, passes alternating chunk by chunk) the instance is refused by name. Superseded by
  /// time_each_dispatch. Off by default; not tuning, in no key, hash or plan.
  bool time_each_pass = false;
  /// Test-only (judge_runs and the calibration's B, dispatch_timing.h): one Timestamp pair with nothing between, at the
  /// start of each unit (Unit::empty_bracket), so a run's bracket and the bracket constant are read in one execution.
  /// Its stamps count toward a submission's commits (kCalibrationMaxCommits). Off by default; in no key, hash or plan.
  bool empty_bracket = false;
  /// With empty_bracket only: an unpriced hand-over pair before it. Off in production and in no key.
  bool handover_bracket = false;
  /// Test-only: which works `timed`, time_each_dispatch and time_each_pass bracket (a run's stages together where its
  /// first pass's work is accepted); empty: every work. It keeps a calibration's run, and its empty pair, within a
  /// submission's commit cap (kCalibrationMaxCommits) beside neighbours it does not measure. In no key, hash or plan.
  std::function<bool(const Work&)> bracket_only;
  /// Check-only (graph-check's per-lifetime fill, modelled on time_each_dispatch: off by default, not tuning, in no key,
  /// hash or plan). Nonzero: a pass of its own (PassSite::Kind::LifetimeFill) goes before the first use of each lifetime
  /// of these slots, so a read of what the lifetime never wrote depends on the fill, and so does a read outside a
  /// granted rectangle (RecordContext::needed) or of what a form leaves undefined:
  ///   - a Scratch slot that scratch reuse made hold several lifetimes;
  ///   - with reuse on or off, a frame-local texture, but one carried in from an earlier unit (gpu::SlotDecl::carried)
  ///     and a transient one (gpu::kTexTransient), which every pass that uses it writes anew;
  ///   - with reuse on or off, a granted product's (Unit::needed), and a component another defines
  ///     (Component::defined_by): a frame-local product's, not carried in; and a published product's in the unit that
  ///     writes it, where it is bytes or a texture whose own usage lets a pass clear it (gpu::kTexColorTarget).
  /// The layer's poison (gpu::DeviceOptions::poison) covers bytes, on the CPU: a frame-local slot when it is bound, so
  /// its first lifetime alone, unless it is carried in or a stream region (which the CPU writes; a pass's table is
  /// none); a published product's component when its first producer binds it; and a surface's plane. It fills no texture; it only makes a target Write that
  /// discards clear to its pattern, a transient texture's included. Neither fills a surface's texture plane, nor a
  /// published product's texture but one named above; DeviceOptions::poison lists what else its own fill misses.
  /// A byte slot's fill is a Fill with lifetime_fill_pattern(lifetime_fill, the lifetime's index in the slot), of whole
  /// words: a last word the slot holds part of is not filled. A texture's is a Render pass with no draw that clears it to
  /// lifetime_fill_texel, for which the slot's usage gains a target bit while this is on; an integer format's texel is 0
  /// under every fill, so there an unwritten read shows only against a run without the fill. Where the first use's pass
  /// has a timestamp pair opening right before it (time_each_dispatch, `timed`), the fill goes before the opening stamp,
  /// so no interval holds one; and a cut Write's goes before its first chunk. Not at the gpu layer: a regional band's
  /// Write stays a Write, and poisoning every Write would wipe earlier bands' rows.
  /// A pass's row of its table (PassTemplate::table) is filled as the pass opens, with lifetime_fill_pattern(
  /// lifetime_fill, the row), before its record callback writes it: what the callback leaves out shows like a word no
  /// pass wrote.
  std::uint32_t lifetime_fill = 0;
  /// Test-only: the over-count check. `record` counts the dispatches each record call of a pass with a Cost makes and
  /// fails the recording, naming the pass, when they are more than the Cost declares (Cost::dispatches), or, for a
  /// Calibrated Cost, other than it: a Calibrated row's chunk records exactly its declared count. It covers
  /// direct and indirect gpu::PassEncoder calls, not dispatches issued through the raw native() encoder. Off by
  /// default; it enters no key and no plan, and production counts nothing.
  bool count_dispatches = false;
  /// Test-only, with count_dispatches: told, for each record call it counts, its unit, its pass and the dispatches the
  /// call made (the calibration's recorded count, dispatch_timing.h; the n of a whole-call bracket). Called from the
  /// recording threads, possibly at once for distinct passes. Empty: nothing is told. In no key, hash or plan.
  std::function<void(std::uint32_t unit, std::uint32_t pass, std::uint64_t dispatches)> recorded_dispatches;
};

/// The 32-bit word InstanceContext::lifetime_fill fills lifetime `lifetime` of a reused slot with, under fill `fill`:
/// different for every lifetime and every fill.
std::uint32_t lifetime_fill_pattern(std::uint32_t fill, std::uint32_t lifetime);
/// The value every channel of a texture is cleared to there. An integer format's is 0: a kernel may turn an integer it
/// reads into an index or an address (y10.v1's `edge`), so a pattern could send a read out of bounds. Any other's is
/// finite and exact in the format: 1024 to 2047 where the format holds it, else (a unorm, a depth) inside (0, 1].
/// Different for every lifetime below 64 and every fill below 16 (a unorm's or a depth's: every fill from 1 to 3).
float lifetime_fill_texel(std::uint32_t fill, std::uint32_t lifetime, gpu::Format format);

/// How one pass template of a work is cut under dispatch_ns (Cost, CutAxis): the extent of its axis (rows of the
/// raster for a regional work, its CutAxis's count otherwise, 1 with no axis) and its chunks.
struct PassCut {
  /// The pass writes own slots only, and this frame has none of them (Sizes::absent): it is not emitted, and the rest of
  /// this says nothing.
  bool absent = false;
  enum class Axis : std::uint8_t { None, Rows, Own };
  Axis axis = Axis::None;
  std::uint64_t extent = 1;
  std::uint64_t most = 1;   // the most units one chunk may hold within the bound (the extent where nothing bounds it);
                            // with `ends`, the units of the longest
  /// Where running totals cut an axis of its own (Count::prefix), so that its chunks are as long as what they hold
  /// allows: each chunk's end, in order, the last one the extent. Empty: each chunk has `most` units but the last.
  std::vector<std::uint64_t> ends;
  /// With `ends`: chunk by chunk, what it holds of each of `terms` (of a per-dispatch one, what a dispatch does).
  std::vector<std::uint64_t> held;
  bool estimated = false;   // the template declares a Cost
  /// The template-level flag: its finest chunk is above the bound, so it is cut at that chunk (with `ends`: some chunk is
  /// above it, and is a finest one). Whether an emitted chunk
  /// is itself over the bound (a remainder chunk may be within it) is the per-site check: Instance::over_bound_chunks
  /// and the print's "chunk over" or "chunk within". Above its class's hard ceiling it is refused (hard_dispatch_ns).
  bool over = false;
  /// Its coefficients, in femtoseconds (Cost): fixed, unit, and per count its coefficient, total and per unit, and whether
  /// each dispatch does it again (Count::per_dispatch). `dispatches`: the most a chunk's record call makes.
  Cost::Fs fixed, unit;
  std::uint32_t dispatches = 1;
  struct Term {
    Cost::Fs coefficient;
    std::uint64_t total = 0, per_unit = 0;
    bool per_dispatch = false;
    bool operator==(const Term&) const = default;
  };
  std::vector<Term> terms;
  /// A Calibrated Cost's swept ranges (Cost::swept), aligned with the terms by index: 0 the fixed term (dispatches a
  /// chunk), 1 the unit term (units a chunk), 2 + i `terms[i]` (its count a chunk; a per-dispatch count's, a dispatch).
  /// Resolved from the names when the work is sized; empty for a Provisional Cost, whose figure is priced as declared.
  struct Swept {
    bool ranged = false;  // the Cost has a range for this term
    std::uint64_t min = 0, max = 0;
    bool operator==(const Swept&) const = default;
  };
  std::vector<Swept> swept;
  /// The dispatches a run the calibration swept (Cost::swept_run); none for a Provisional Cost. Moves no pricing.
  std::optional<Cost::RunRange> swept_run;
  /// The provisional figure a chunk outside the swept ranges is priced with as well (Cost::provisional), its counts
  /// resolved like `terms` and in their order.
  struct Provisional {
    Cost::Fs fixed, unit;
    std::vector<Term> terms;
    bool operator==(const Provisional&) const = default;
  };
  std::optional<Provisional> provisional;
  /// How many chunks an axis of its own is cut into (none at an extent of 0), and one of them.
  std::uint64_t chunks() const;
  Chunk chunk(std::uint64_t k) const;
  // What follows prices a chunk of `units` units: chunk `chunk` of the pass, which holds what `held` says of it. Without
  // `chunk`, or `held`, the most that so many units may hold, anywhere on the axis.
  /// Where a chunk sits against the swept ranges, from its charged columns at the declared dispatches: inside them
  /// (each term below its minimum taken at the minimum), or outside, the first term above its maximum named by index
  /// (as `swept`) with its column. Without ranges every chunk is inside.
  struct Fit {
    bool outside = false;
    std::uint32_t term = 0;   // outside: the term above its maximum
    std::uint64_t value = 0;  // outside: its column
    std::vector<std::pair<std::uint32_t, std::uint64_t>> clamped;  // inside: each term below its minimum, its column
  };
  Fit fit(std::uint64_t units, std::optional<std::uint32_t> chunk = std::nullopt) const;
  /// A chunk of `units` units, in picoseconds rounded up once after summation: fixed and per-dispatch counts
  /// `dispatches` times, unit and other count terms once (saturating), each ranged term at least its minimum;
  /// outside the ranges (fit) the larger of that and the provisional figure. What the site's estimate and every
  /// total built from it hold. Never decreasing in `units`.
  std::uint64_t at(std::uint64_t units, std::optional<std::uint32_t> chunk = std::nullopt) const;
  /// The same charge before the final ps ceiling, for exact comparison with a fitted row. Saturates at
  /// UINT64_MAX picoseconds expressed in fs.
  unsigned __int128 at_fs(std::uint64_t units, std::optional<std::uint32_t> chunk = std::nullopt) const;
  /// The worst single dispatch of that chunk (also rounded up to ps): fixed and per-dispatch counts once, with
  /// the unit and other count terms (saturating), priced as `at` prices the chunk. What dispatch_ns holds, and
  /// a DispatchBound refusal names.
  std::uint64_t single(std::uint64_t units, std::optional<std::uint32_t> chunk = std::nullopt) const;
  /// The charged columns of that chunk over `times` dispatches (none: the declared `dispatches`), which `at` prices at
  /// the declared count and `single` at 1: the fixed term's multiplier (`times`), the units (0 with no axis, where the
  /// unit term is not charged), then per term of `terms` its charged count (min(total, per_unit x units), or what the chunk holds, times `times`
  /// for a per-dispatch count), saturating. Before the site's final fs-to-ps rounding and any range adjustments,
  /// the calibration prices the same columns at each chunk's recorded count (dispatch_timing.h, RunTime::columns).
  std::vector<std::uint64_t> charged(std::uint64_t units, std::optional<std::uint32_t> times = std::nullopt,
                                     std::optional<std::uint32_t> chunk = std::nullopt) const;
};

/// A node of the instance's own lowering, or a fused form's chain.
struct Work {
  std::uint32_t node = 0;  // canonical; a chain: its last link
  std::int32_t chain = -1;     // the plan's match
  std::uint32_t member = 0;    // the plan's member index (0 for a chain)
  std::string implementation;  // the member's id, or the fused form's
  const Executable* exec = nullptr;
  const Fragment* fragment = nullptr;
  std::vector<std::uint32_t> links;  // canonical nodes: the node, or the chain's links
  std::vector<const Node*> nodes;    // the same, in the graph, with their values
  bool ids = false;     // its fragment writes the ids of its links whose ids are demanded
  bool published = false;  // its fragment is the one for a published product (Executable::plan_published)
  bool shadow = false;  // a production for ids alone: its main product goes into a shadow slot (L3)
  const void* frame = nullptr;  // the data of the frame its node belongs to
  Sizes sizes;
  std::uint32_t width = 0, height = 0;   // its raster
  std::vector<std::uint32_t> capacities;  // per fragment capacity: its index in Instance::capacities
  bool warmed = false;                    // its pipelines were found in the instance's set
  bool unmade = false;                    // ... and not all were made yet
  std::vector<gpu::Pipeline*> pipelines;  // its declared pipelines, from the set, in order (Pipelines::of)
  /// Per fragment pass template, how the bound on one dispatch (dispatch_ns) cuts it, made when the work is sized.
  std::vector<PassCut> cuts;
};

struct PassSite {
  enum class Kind : std::uint8_t { Work, HandOff, Timestamp, LifetimeFill /* InstanceContext::lifetime_fill */ };
  Kind kind = Kind::Work;
  std::uint32_t work = 0;
  std::uint32_t tmpl = 0, repetition = 0, count = 1;
  std::vector<std::vector<std::uint32_t>> uses;  // per template use: indices into the pass's run of uses
  std::vector<std::vector<std::uint32_t>> late;  // likewise what the lowering added for late CPU work (Fragment::late)
  std::uint32_t row = 0;  // a pass with a table (PassTemplate::table): its row of the slot, in program order
  /// The rectangle of its work's output it computes (RecordContext::region): the whole raster, or inside a run a band
  /// of rows.
  Region region;
  std::int32_t run = -1;   // inside a run: its index in Unit::runs
  std::uint32_t band = 0;  // inside a run: its band
  /// Its range of its template's own cut axis, or a combine's count (RecordContext::chunk).
  Chunk chunk;
  /// What is needed of its work's main product (RecordContext::needed): the whole raster, or what was granted.
  Region needed;
  /// Its template's estimate of this dispatch's GPU time (Cost), at its rectangle's rows or its chunk's extent, in
  /// picoseconds; `estimated` false where the template declares none (a Copy or Fill pass declares none).
  std::uint64_t estimate_ps = 0;
  bool estimated = false;
  /// Kind::LifetimeFill: the word its Fill writes over its one use's slot (lifetime_fill_pattern), or, of a texture, the
  /// bits of the binary32 value it is cleared to (lifetime_fill_texel).
  std::uint32_t pattern = 0;
  /// The units of its axis its estimate is taken at (PassCut::at, with its chunk's index): its rectangle's rows, its
  /// chunk's extent, or 1 with no axis; 0 where not `estimated`. In no key, print or plan.
  std::uint64_t units = 0;
  /// Its estimate's status, where `estimated`: its Cost's provenance (Cost::Provenance), except Provisional for a
  /// chunk of a Calibrated Cost outside its swept ranges (PassCut::fit). What case (f)'s print says of the figure. In no
  /// key, print or plan.
  Cost::Provenance provenance = Cost::Provenance::Provisional;
  /// Why: outside the swept ranges, "outside the row's swept range: <term> <value> a chunk (a dispatch), swept <min> to
  /// <max>"; inside them with a term below its minimum, "clamped: <term> <value> ... up to <min>"; else empty.
  std::string cost_note;
};

/// A frame-local slot's key (gpu::SlotDecl::key) names its node and what it is, so it is the same in every instance and
/// every graph of the frame: a stream slot's is the plan's (L5.stream), a carried slot's the one its earlier graph kept.
///   bits 31..16  the canonical node + 1
///   bits 15..0   a product piece: port << 14 | shadow << 13 | component << 10 | part;
///                an own slot: 0x8000 | shadow work << 14 | its template
/// So a frame holds at most 65,534 nodes, a form at most 8 components, a component at most 1,024 parts, and a fragment
/// at most 16,384 slot templates. A frame past any of them fails to instantiate, by name; nothing wraps. No key is 0
/// (the node field is at least 1) or all ones, which the layer reserves as its whole-frame growth key (kWholeFrame,
/// N2's M3): node + 1 = 0xFFFF is left out, the one node field whose own slots could reach it.
inline constexpr std::uint32_t kMaxSlotKeyNodes = 0xFFFE;

/// A product piece's slot key, as above; none when past a limit.
std::optional<std::uint32_t> product_slot_key(std::uint32_t node, Port port, std::uint32_t component, std::uint32_t part,
                                              bool shadow);
/// An own slot's key, as above; none when past a limit.
std::optional<std::uint32_t> own_slot_key(std::uint32_t node, std::uint32_t tmpl, bool shadow);

struct SlotSite {
  enum class Role : std::uint8_t { Product, Own };
  Role role = Role::Own;
  bool shadow = false;         // Product: a shadow production's main product; Own: a shadow production's own slot
  std::uint32_t node = 0;      // canonical (Own: its work's node)
  std::uint32_t index = 0;     // Product: the plan's product; Own: the work
  std::uint32_t component = 0, part = 0, parts = 1;  // Product: the piece; Own: the template in `component`
  std::int32_t last_segment = -1;  // the segment holding its last write here (-1: not written here)
  std::uint64_t reserve = 0;       // a Stream slot: what the reservation holds for it (a table: its bytes)
};

struct UsePart {
  std::uint16_t part = 0, parts = 0;  // parts 0: the whole slot
  /// Inside a run (L8): the rows [row0, row1) of the slot's `rows` this use reads or writes; `rows` 0: not by rows. A
  /// read by rows follows writes that cover those rows; writes by rows that together cover every row are a whole write.
  std::uint32_t row0 = 0, row1 = 0, rows = 0;
  /// A pass's further writes of other parts of the slot, coalesced into this one use, each {part, parts} in the order
  /// the pass declares them. A coalesced use is whole only when one of its uses was whole or the parts it writes cover
  /// the slot (every part of one count); else it is these parts, which L5.parts counts and scratch reuse never takes.
  std::vector<std::pair<std::uint16_t, std::uint16_t>> more;
};

/// A run of regional nodes as a unit takes it (L8): its stages, the plan's run, the band height and the lags. Band j is
/// rows [j * band_rows, (j + 1) * band_rows) of the raster's `height`, and stage k runs on that band less `lags[k]`
/// (the sum of the vertical reaches of the stages after the first up to k), clipped at the raster; the last band carries
/// each stage to the raster's end. A pass of an empty rectangle is not made.
struct RunSite {
  /// `run` of a run of one node: a regional work outside any run whose passes the time rule cuts (dispatch_ns), lowered
  /// rectangle by rectangle as a run's stage is, whatever band_bytes is.
  static constexpr std::uint32_t kAlone = ~0u;
  std::uint32_t run = 0;                // the plan's run, or kAlone
  std::vector<std::uint32_t> works;     // its stages, in chain order (a fused form taken inside it is one)
  std::vector<std::uint32_t> reaches;   // per stage: its vertical reach in rows (a fused stage: its links' summed)
  std::vector<std::uint32_t> lags;      // per stage: rows behind the band (0 for the first), a multiple of its quantum
  std::vector<std::uint32_t> quanta;    // per stage: its row quantum (Fragment::row_quantum); band_rows is a multiple of each
  std::uint32_t width = 0, height = 0;  // the stages' raster
  std::uint32_t band_rows = 0, bands = 0;
  /// Per stage: the most rows one dispatch of it may compute within dispatch_ns (the time rule; the raster's height
  /// where nothing bounds it). band_rows is at most each; a stage's rectangle of the last band, which carries its lag, is
  /// cut again into rectangles of at most this many rows.
  std::vector<std::uint32_t> cut_rows;
  std::vector<std::uint32_t> order;     // of the plan's `order` products this unit writes, those kept in run order
};

struct JudgedSegment {
  std::uint32_t segment = 0, work = 0, point = 0;
  std::vector<std::uint32_t> readbacks;  // graph slots
  std::vector<std::uint32_t> places;     // of each of its work's capacities, in the segment's list (Unit::reported)
  std::optional<std::uint32_t> product;  // that its work makes for the store, one of Unit::products
};

/// A stream region a unit's CPU work left written on its frame: its bytes, and all that the work's CPU call was handed
/// besides its regions (its implementation, links, ids and shadow, sizes and frame data). A retry's work handed all
/// the same for every region it fills is not run again (L5.stream).
struct StreamWrite {
  std::uint64_t bytes = 0;
  std::string implementation;
  std::vector<std::uint32_t> links;
  bool ids = false, shadow = false;
  Sizes sizes;
  const void* frame = nullptr;
  bool operator==(const StreamWrite&) const = default;
};

/// What a unit did with the main products its works declare recyclable (Fragment::recyclable). A group is the declared
/// products one work reads through one list port, in element order (a shutter's views, read by its fold a few at a
/// time). A group is recycled when every product in it is private with that one reader, written whole first by its own
/// work, neither it nor its reader fused or a stage of a run of several, and its reader not judged. A fused form that
/// states what its first link reads (Executable::input_region) is a reader as any there.
///
/// Its products then go in batches, consecutive in element order: two neighbours are in one batch where a use of the
/// first or of one before it waits, through the unit's dependencies, on the work of the second or of one after it (one
/// pass reading both; a table of every product written by the first pass, which makes one batch of them all). L4 takes
/// no pass of a batch's work before every use of the batch before it (L4's recycling rule), so those products are dead
/// before the next are written, and reuse gives them that storage: a group holds its largest batch at a time. Its slots
/// are never kept, so a retry carries nothing of them. A group of several products that is one batch would only lose
/// that, so it is recycled only where its reader states less than the whole of one of them (Executable::input_region),
/// for the grant. Each declared product that is not recycled is named in `declined`, with why.
struct Recycling {
  std::uint32_t views = 0;   // declared products recycled
  std::uint32_t groups = 0;  // the groups they are in
  std::uint32_t largest = 1; // the most products a recycled group holds at a time
  std::string batches;       // empty where that is 1; else each group with a larger batch: its batches, and the use that
                             // holds its largest together
  std::string declined;      // empty where every declared product was recycled; else each one that was not, and why
};

/// What a unit granted of one input of a work whose implementation states what it reads (Executable::input_region): one
/// entry per element of its ports that names a product, in the order of the unit's works, their ports and elements. A
/// shadow production is no reader here: it reads for ids alone.
struct NeededInput {
  enum class Verdict : std::uint8_t {
    Granted,       // `region` is handed to the producer's record callbacks (RecordContext::needed)
    AnsweredWhole, // the reader answered none, or the product's whole raster
    IdsDemanded,   // its producer writes its ids too
    NotRecycled,   // declared recyclable, and its group was declined: `why` is recycling's own reason
    NotRecyclable, // no member of its producer's group declares it recyclable (Fragment::recyclable), wherever it is made
    ProducedElsewhere,  // declared, and not memory of this unit's: read, published, here or by another unit, or carried
  };
  Verdict verdict = Verdict::AnsweredWhole;
  std::uint32_t reader = 0;             // the reading work (Instance::works)
  std::uint32_t node = 0;               // the reading node, canonical: the work's, or the link of a fused form's
  std::uint32_t port = 0, element = 0;  // the node's
  std::uint32_t product = 0;            // the plan's
  Region region;    // Granted: the rectangle; else zero
  std::string why;  // not Granted: the reason, in words
};
const char* name(NeededInput::Verdict);

struct Unit {
  enum class Kind : std::uint8_t { Frame, Producer };
  Kind kind = Kind::Frame;
  /// Producer: the plan's product it is made for, which names it (its retry, its print). None for the frame's unit,
  /// whatever that publishes: what a unit writes into the store is `products`.
  std::optional<std::uint32_t> product;
  /// Every plan product it publishes, ascending: a producer's one, `product`; the frame's unit's, those it hosts
  /// (Resolution::own_unit). Each last write lies in the unit's last segment, so a verdict that retries any segment
  /// rejects them all (Verdict::reject), and a retry makes them again. Their handles are the answers' (Instance::answers).
  std::vector<std::uint32_t> products;
  std::optional<std::uint32_t> continues;  // a retry: the previous instance's unit whose frame it records on
  /// A retry's: the stream regions, by key, the units it continues left written on the frame (L5.stream).
  std::map<std::uint32_t, StreamWrite> written;
  gpu::PassGraph graph;
  gpu::GraphLabels labels;
  gpu::Bindings bindings;
  gpu::Reservation reservation;
  std::vector<PassSite> passes;  // per graph pass
  std::vector<SlotSite> slots;   // per graph slot
  std::vector<UsePart> parts;    // per graph use
  std::vector<std::uint32_t> works;  // in program order
  std::vector<JudgedSegment> judged;
  /// Per segment: the capacities that its judges can report, each once (Instance::capacities), which is what a verdict
  /// needs room for (room). As many as the segment's works have, hundreds where a unit makes hundreds of parts.
  std::vector<std::vector<std::uint32_t>> reported;
  std::vector<std::uint32_t> after;  // units of this instance admitted and submitted before it (it reads their products)
  std::vector<RunSite> runs;         // the runs it takes, in program order (L8)
  /// apple_tile (L4): the list starts and the judged segment starts this unit moved to the end of a run of render
  /// passes on the same attachments. Counts only: outside every hash and print.
  std::uint32_t moved_lists = 0, moved_judged = 0;
  /// With InstanceContext::empty_bracket: the opening one of the unit's empty Timestamp pair (the closing one follows
  /// it): 0, or 2 after the hand-over pair; -1 without. Outside every hash and print.
  std::int32_t empty_bracket = -1;
  /// Per graph slot, nonzero where the slot holds no bump pool's header, so a record callback's bump naming it is
  /// refused (record_list): 1, an own slot its fragment declares lifetime-local (SlotTemplate::lifetime_local), or one
  /// sharing its storage with such a slot; 2, the slot of a Write the time rule cut into chunks (CutAxis) that reuse
  /// shares with another lifetime (a later chunk's use is a ReadWrite only because of the cut, and the uncut Write
  /// could not have been bumped). Empty where no slot is either: the unit's callbacks record straight into the layer's
  /// list and pay nothing. A recycled product's slot (Fragment::recyclable) counts as a declared one: 1.
  std::vector<std::uint8_t> no_header;
  /// The products its works declare recyclable: how many it recycled, or why not (Recycling). Printed only where a work
  /// of the unit declares one, so it moves no instance's print that declares nothing.
  Recycling recycling;
  /// Per input of the works that state what they read, what was granted of it, or why the whole is needed. Empty, and not
  /// printed, where no work of the unit states it.
  std::vector<NeededInput> needed;
};

/// The resolver's answer for a product of the plan, as this instance took it. Every product the plan stores Shared that
/// a unit of the instance would bind has one (`asked`, `carried` or `held`); one under a read has none. With `offset_read` it
/// is N4's list of products another frame of the job wants, in constant time per product.
struct ProductAnswer {
  bool asked = false;
  Answer answer = Answer::Keep;
  bool carried = false;      // a retry: kept by a unit of the previous instance and carried; answered keep, not asked
  bool held = false;         // a retry: a match an earlier attempt took elides it, and this one takes it; answered keep, not asked
  bool names_private = false;  // its structures name one this frame keeps (Form::names_inputs); answered keep, not asked
  bool elided = false;       // kept, and a match the instance took covers it
  /// Answered Read, and no unit of the instance reads it: it was named (InstanceContext::only), or structures that name it
  /// were and dropped out. The frame's own instance has none. It bears on no other product's place (L4), so the caller
  /// must not wait for its trust while products this instance publishes are open: of two instances that each leave out
  /// what the other is making, each would wait for the other. `product` is empty: the instance holds nothing of it, so
  /// the store may let it go.
  bool left_out = false;
  bool offset_read = false;  // a port with an offset reaches it (ProductRequest::offset_read)
  ir::Hash key;
  std::shared_ptr<gpu::Product> product;
  std::optional<std::uint32_t> unit;  // Publish: the unit that writes it, its own or the frame's (Instance::hosts)
};

struct Instance {
  std::vector<Unit> units;  // in admission and submission order: producers first, the frame last
  /// What its units hold: nothing under a read. It also holds inactive works (drafted, then replaced by an ids variant
  /// or never recorded), whose sizes are empty, so a reader finds a unit's works through that unit's `works`.
  std::vector<Work> works;
  std::vector<ProductAnswer> answers;  // per plan product
  /// The products it was made for alone (InstanceContext::only), a retry's less those that the attempts before it left
  /// out or made; none: the frame's own instance.
  std::optional<std::vector<std::uint32_t>> only;
  std::vector<std::uint32_t> chains;   // the plan's matches it took, in the plan's order
  std::vector<std::uint32_t> picks;    // per canonical node: the plan's member picked, in this attempt or an earlier one (0: none)
  /// Per canonical node, what the frame's attempts so far, this one included, settled, which a retry holds to (retry).
  struct Settled {
    bool picked = false;      // its member (`picks`), among those that fit
    bool ran = false;         // an attempt lowered a work that makes its main product or elides it: `chain`'s
    std::int32_t chain = -1;  // the plan's match; -1: its own work
    bool operator==(const Settled&) const = default;
  };
  std::vector<Settled> settled;
  /// A retry's: the own slots (Sizes::absent, sorted) the works of the attempts before it named absent, which its own
  /// works must name too (L7). A fresh instance's is empty.
  struct WorkId {  // a node's own fragments number their slots each its own way
    std::uint32_t node = 0, member = 0;  // as Work's
    std::int32_t chain = -1;
    bool ids = false, shadow = false, published = false;
    auto operator<=>(const WorkId&) const = default;
  };
  std::map<WorkId, std::vector<std::uint32_t>> absent;
  std::vector<CapacityId> capacities;
  /// What it reports and does not refuse, one line each. Of the choice of what to host (L4): each product the resolver
  /// permits the frame's unit to write that has a unit of its own, and the rule that decided. Of the bound on one
  /// dispatch: a render pass, or a pass on a class other than apple_tile, with no estimate; and each pass over
  /// dispatch_ns at the finest cut its axis allows, below its class's hard ceiling (hard_dispatch_ns), named
  /// "over-bound chunk: kind, node, implementation, pass: units a chunk, estimate, dispatch_ns".
  std::vector<std::string> reports;
  /// The over-bound chunks its units emit: each chunk (each record call of a pass site), per repetition, of a pass over
  /// dispatch_ns at its finest chunk (PassCut::over) whose own single dispatch is over dispatch_ns; set at lowering.
  /// Printed where nonzero.
  std::uint32_t over_bound_chunks = 0;
  /// The bound on one dispatch its cut held it to, in picoseconds: dispatch_ns as the preset resolved it (on apple_tile
  /// the class default where the tuning is absent), or its device's hard ceiling where that is smaller (held_dispatch_ns);
  /// 0 where neither holds one. Not printed.
  std::uint64_t dispatch_bound_ps = 0;
  std::map<CapacityId, std::uint64_t> demands;  // what retries asked for, carried into later retries
  std::shared_ptr<const Pipelines> pipelines;   // the set it was instantiated against (InstanceContext::pipelines)
  /// The registry snapshot it was made against, which its works' executables (their record callbacks and judges) live
  /// in, and what its retry is made against. Whoever holds the instance keeps it, and so this and `pipelines`, until
  /// every recording made from it is done: an Owner's `wait` on the last serial of each has returned, or its onDone has
  /// run.
  /// Letting go of a Recording handle ends nothing (the layer keeps no pipeline alive).
  std::shared_ptr<const RegistrySnapshot> registry;
  /// Whether the frame's unit writes product `q` of the plan into the store (Resolution::own_unit), read off the units.
  bool hosts(std::uint32_t q) const;
  std::string print() const;
};

// Refusal (plan.h): the type of a refusal of the lowering or of an instance.

struct Instantiated {
  std::optional<Instance> instance;
  std::string error;  // "L5.<check>: ..." for a check, else what could not be instantiated
  /// The refusal's type, by which the loop routes it; none on success, and on a refusal of none of the kinds (the
  /// caller's own wiring: a context lacking a field or mismatched with its plan, pipelines not warmed for it, the
  /// resolver's or chooser's answer out of contract (a Read whose split does not describe its product, a product to
  /// publish into other than the request's), a root with no surface bound; a frame past the slot key's room).
  std::optional<Refusal> refusal;
};

Instantiated instantiate(const InstanceContext& ctx);

/// THROWAWAY (the timing of single chunks): how the instances made from here on are cut, held and bracketed. Set with none being made.
namespace probe {
struct Probe {
  std::string pass;                 // the cut pass, by name
  std::vector<std::uint64_t> ends;  // its chunks' ends, where the last is its extent; else as the rule cuts it
  std::optional<std::pair<std::uint64_t, std::uint64_t>> limits;  // the bound and the ceiling (0: none), in ps, in place of the device's
  std::function<bool(const PassTemplate&, const PassSite&)> timed;  // which passes are bracketed; none given: every one
};
void set(std::shared_ptr<const Probe> p);
}  // namespace probe

/// The keys of the products of `shared` storage that some match of the plan elides where it is taken, in the plan's order
/// of products: each is ProductRequest::key of that product, by the same function. A product outside it is never
/// `elidable`; one inside it is, in a frame whose fits and answers leave such a match open. The plan's alone: neither
/// what fits nor any answer narrows it. `canonical` is the graph's, as InstanceContext's.
std::vector<ir::Hash> elidable_keys(const Graph& graph, const Canonical& canonical, const Plan& plan,
                                    const ResolvedPreset& preset, const ir::Hash& render_epoch);

/// The L5 checks on one unit (instantiate runs them on every unit): "" or "L5.<check>: ...".
std::string check_unit(const Unit& unit, gpu::DeviceClass device_class);

/// L5.read: every product the unit reads from the store is complete or being produced: "" or "L5.read: ...".
std::string check_reads(const Instance& instance, std::uint32_t unit);

/// What a prepare that failed met at a stream region (Frame::StreamAnswer::refused): the layer's refusal, as it
/// answered it (its state, action, ticket and lineage), and the region asked for (its slot key and bytes). The refusal
/// is None when prepare failed for another reason (L5.read, a retry's region written at another size).
struct PrepareRefusal {
  gpu::Refusal refusal;
  std::uint32_t key = 0;
  std::uint64_t bytes = 0;
};

/// prepare's options: none changes what prepare does, only what it tells its caller.
struct PrepareOptions {
  PrepareRefusal* refused = nullptr;  // when set: reset at the call, filled when a stream region is refused
};

/// Checks L5.read, hands the frame's stream regions out for the unit's Stream slots (frame.stream) and runs its CPU
/// work, except, in a retry's unit, a work whose every Stream slot is a region already written (Unit::written). Before
/// recording, on the scheduler's side (the layer's Admitting role: frame.stream may grow a pool and wait for room); the
/// unit's frame is admitted with its reservation. A refused stream region fails it, with the refusal in options.refused
/// (a caller that waits for room retries the whole call). A pass's table (PassTemplate::table) is no region of the
/// frame's, and none of this touches it.
/// Precondition: no recording of `frame` has a submitted segment that has not completed. This call may write again a
/// region that such a segment still reads, and the layer does not make it wait.
bool prepare(const Instance& instance, std::uint32_t unit, gpu::Frame& frame, const InstanceContext& ctx,
             std::string* error = nullptr, const PrepareOptions& options = {});

/// The pipelines that recording the instance uses and that were not made when it was instantiated, each once: for
/// Pipelines::first, so that they are all made at once and no thread that records waits. What the record callbacks
/// themselves use, each run once with a list that records nothing (one that throws there throws again when it records).
/// Empty for a set that was complete.
std::vector<gpu::Pipeline*> unmade(const Instance& instance, const gpu::Device& device);
/// What the record callbacks of the instance would be refused for what they ask of their context (RecordContext::use),
/// each with its pass's name, and what they throw: each is run once with a list that records nothing, so it needs no GPU,
/// no admitted frame and no pipeline that is made. For a test that takes a kind over all its shapes; `record` refuses the
/// same by itself. What the layer checks of a call (a dispatch's arguments, an attachment) isn't among it.
std::vector<std::string> record_refusals(const Instance& instance, const gpu::Device& device);

/// Records list `list` of the unit's recording: each pass by its implementation's record callback (or opened as
/// declared), each hand-off and timestamp by the lowering. In the layer's threading model it is the Recording role:
/// the unit's lists may be recorded by as many threads at once, one a list. It reads the instance (immutable from
/// here), its nodes' values, the frame's description and the instance's warmed pipelines, and its calls into the layer
/// are Recording::list(list) and refusal(), the List's pass calls (compute, render, native, copy, fill, handOff,
/// timestamp, end) and what record callbacks call on the PassEncoder they open (dispatch, draw, address, handle, bump,
/// end); with the const Device only for its facts. It creates and frees nothing, takes no lock of N3's and asks for no
/// stream memory. A pass whose implementation is not warmed (an instance with no set) is refused by name. One that uses
/// a pipeline which is not made yet waits for it (Pipelines::await), and is refused with the reason where that failed.
bool record_list(const Instance& instance, std::uint32_t unit, std::uint32_t list, gpu::Recording& recording,
                 const gpu::Device& device, const InstanceContext& ctx, std::string* error = nullptr);
/// Every list of the unit's recording, in order, on this thread; then the recording's state.
bool record(const Instance& instance, std::uint32_t unit, gpu::Recording& recording, const gpu::Device& device,
            const InstanceContext& ctx, std::string* error = nullptr);
/// As above, with the refusal's type where it has one: a record callback's context refused (a bump naming a slot that
/// holds no header, Unit::no_header; a pin with no recording) is a Refusal::Kind::Defect of the pass's node. Untyped
/// (left as it was) for anything else.
bool record_list(const Instance& instance, std::uint32_t unit, std::uint32_t list, gpu::Recording& recording,
                 const gpu::Device& device, const InstanceContext& ctx, std::string* error,
                 std::optional<Refusal>* refusal);
bool record(const Instance& instance, std::uint32_t unit, gpu::Recording& recording, const gpu::Device& device,
            const InstanceContext& ctx, std::string* error, std::optional<Refusal>* refusal);

// ---- The verdict ------------------------------------------------------------------------------------------------

struct Verdict {
  bool retry = false;   // judged to have overflowed: the frame is instantiated again (retry)
  bool reject = false;  // retry, and the unit publishes a product (Unit::products), all of which it would leave bad
  std::vector<std::pair<std::uint32_t, std::uint64_t>> demands;  // Instance::capacities index, demand: each once
  /// What a frame that is not retried needed of its capacities, where a judge told (Judgement::needed): for the loop's
  /// table, whose sizes would otherwise only grow. Empty with `retry`.
  std::vector<std::pair<std::uint32_t, std::uint64_t>> needs;
  /// Products this unit makes for the store that are right and larger than they have to be (Judgement::smaller): each an
  /// index into Plan::products (Instance::answers holds its key and its handle), its capacity in Instance::capacities, and
  /// the demand at which it would be made smaller, which `needs` has as well where it has any. It sets neither `retry` nor `reject`: the
  /// product is read as any other, by frames that would size it smaller too, and what becomes of it is the loop's to
  /// say. With `retry` for another reason it is told all the same: where the unit is made again, `retry` sizes the
  /// product so, if the capacity is its node's own (Fragment::node_capacities).
  struct Smaller {
    std::uint32_t product = 0, capacity = 0;
    std::uint64_t demand = 0;
  };
  std::vector<Smaller> smaller;
  /// A judge reported a demand at an index outside its fragment's capacities (Fragment::capacities): the first such
  /// report, by its work (Instance::works) and the index it gave. No retry can size it, so `retry` is set (the frame's
  /// surface is not given) and retry() refuses the frame by name, typed Defect, rather than repeat identical work.
  bool stray = false;
  std::uint32_t stray_work = 0, stray_capacity = 0;
  /// A judge found more than its executable promised (Judgement::exceeded): the first such report of the segment, by its
  /// work (Instance::works), the figure's name and both values, `reported` a lower bound. It sets `retry`, and `reject`
  /// as an overflow would, and leaves the verdict no demands. retry() refuses the frame for it by name, typed
  /// Defect, before it reads any demand or a stray report of any unit or segment. None of the frame's demands is worth
  /// learning then: a caller that reads verdicts itself looks for this one first, in all of them.
  struct BrokenFit {
    std::uint32_t work = 0;
    const char* what = "";
    std::uint64_t promised = 0, reported = 0;
  };
  std::optional<BrokenFit> broken_fit;
};

/// The verdict on a judged segment, composed from the implementations' judges over the segment's readback words
/// (recording.readback, inside its onSegment hook). It runs in the layer's Delivering role, inside onSegment, where
/// every later segment of every frame waits behind it: pure, non-blocking, no lock of its own, no throw, no allocation
/// (the layer's readback is its one call out), which is why `into` comes from `room`, called before the segment is
/// submitted. A segment that is not judged is accepted. Every capacity a segment's judges can report has a place of its own
/// (Unit::reported, JudgedSegment::places), so its cost is one step a report however many they are, and a demand is never
/// dropped (but where a judge reports a wrong promise, whose segment gives none: broken_fit). N4 calls the layer's reject for that segment when `reject` is set; with `retry` and no
/// reject, it does not give the frame's surface and retries (`retry`, whose Frame::grow is the Admitting role's, once
/// the hook has returned: when an Owner's `wait(serial)` returns, every onSegment hook and every onDone of that serial and of earlier ones has returned;
/// onComplete callbacks of that serial run after the waiters wake, and N3 registers none).
void judge(const Instance& instance, std::uint32_t unit, std::uint32_t segment, const gpu::Recording& recording, Verdict& into) noexcept;
/// A verdict with room for all that a segment's judges can report. Copying one doesn't copy its room.
Verdict room(const Unit& unit, std::uint32_t segment);
/// Both, for a caller that no one waits behind.
Verdict judge(const Instance& instance, std::uint32_t unit, std::uint32_t segment, const gpu::Recording& recording);

struct SegmentOutcome {
  bool submitted = true;
  gpu::Outcome outcome = gpu::Outcome::Completed;
  Verdict verdict;  // for a judged segment
};
using UnitOutcome = std::vector<SegmentOutcome>;

/// A unit's cutoff: its first segment that failed, was rejected, was invalidated, was not submitted or was judged to
/// have overflowed; none when every segment completed and fit.
std::optional<std::uint32_t> cutoff(const UnitOutcome& outcome);

/// What a unit that continues a frame (a retry's) needs the frame to grow by before it is prepared and recorded: the
/// frame's shortfall for the unit's graph (Frame::shortfall), its stream regions included. The frame still holds what the
/// previous recording kept (carried or not) and its stream regions, the retry may size a pool larger, and it may make what
/// the attempt before it read, so N4 grows the frame by this (Frame::grow, for the frame as a whole) first; prepare and the
/// record then charge nothing more. Not the unit's reservation less what the frame has free: bytes free in one kind of
/// memory hold no slot of another.
std::uint64_t growth(const Unit& unit, const gpu::Frame& frame);

/// The frame's next instance: each unit with a cutoff is instantiated again on the same frame (Unit::continues), with
/// its accepted products carried whole (L7) and every demand used for new production; a unit with no cutoff is
/// done and gone. What is carried, a main product or ids, is not made again. The resolver is asked again for every product the new units read or publish. Every demand is also
/// in Instance::demands, for the caller to learn into its table.
/// A frame's stream regions are keyed by node and slot, and another member or fused form could want other bytes under
/// the same key. So a retry keeps every pick an earlier attempt made, and of the nodes an attempt lowered it takes
/// exactly the matches that attempt took: no other match over any of them, and no question to the resolver for a product
/// those matches elide. A node no attempt lowered (it lay under a product that is no longer stored) is picked and
/// matched as in a fresh instance. Neither a chooser nor a fit check is asked again of what is settled.
Instantiated retry(const Instance& previous, std::span<const UnitOutcome> outcomes, const InstanceContext& ctx);

}  // namespace palladion::graph
