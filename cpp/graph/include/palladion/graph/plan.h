// The execution plan (C12 N3, "The lowering", L1 and L3): the logical graph's shape lowered, with the resolved preset
// and the device class, into a value that compares, hashes and prints.
//
// L1. The plan is a function of three things: the graph's shape, the resolved preset (tuning included) and the device
//     class. The shape (GraphShape) is the nodes' kinds and shape parameters, the wiring, the types, the roots, which
//     ids ports are demanded, each node's frame as an offset from the host frame and whether a port with an offset
//     reaches it or reads its place, in a canonical order that does not depend on the order nodes were added. Another
//     frame's node that this frame reads is an ordinary node of the shape. `lower` is handed that shape and nothing of
//     the graph, so no parameter value, resolver, capacity table, device fact or other frame's instance or store
//     reaches it. For a kind whose resolved group has several members the plan holds the fragment of each member
//     registered for the class, whatever the device's facts, and the instance takes the one the chooser picks among
//     those whose needs hold. It is memoised (PlanMemo) by the shape's hash, the preset key, the tuning's hash (tuning
//     is outside the preset key and changes the plan) and the registry's content hash (which an opened package's fused
//     forms extend).
// L3. Materialisation is fixed by the plan and the resolver's answers. A product is stored Shared (the resolver is
//     asked for it at instantiation) when its kind is `shared`, when a port with an offset reaches it, when its place
//     is read at an offset, or when a port that reads whole pictures reads it (PortDecl::other_contexts); otherwise
//     Local. A Shared product is materialised when the answer is to read it or to produce and publish it; where the
//     answer is to produce and keep it, it is elided when a match the instance takes covers it, and is otherwise a frame-local slot of the host's recording. A Local product is elided exactly when a
//     match the instance takes covers it. A demand for ids changes none of this, but for a fused form that says it is
//     without ids (FusedForm::without_ids), which such a frame does not take; the chain gives the same bytes. A node's
//     ids are made in the host frame's own recording, by the production that writes its main product there, or else by
//     one more production of the node whose main product goes unused (instance.h).
//
// Fusion. The plan holds every match of a fused form where these, the shape's conditions, hold: every product it
// elides has one read in the graph (through any port), is no root, is reached through no port with an offset (the
// condition "is read by no other frame" in graph terms) nor one that reads whole pictures, and has a form with a
// rounding function; tuning `unfused` is off; no module contracts but one that the chain runs too (FusedForm, checked by the registry); the resolved group of
// each link's kind is the one the fused form replaces; every input port a link needs absent has no product
// (ChainLink::absent); and no link's ids are demanded where the form is without them (FusedForm::without_ids). A match
// whose fragment names no use of a present input from outside its chain is a refusal of the lowering, by name: the form
// would ignore that input and report nothing. Matches are ordered longest first, then by the lexically first id, then by the chain
// whose first node comes first. An instance takes, in that order, each match none of whose nodes an earlier taken match
// holds and each of whose products of `shared` storage the resolver said to keep (and none of whose products a retry
// carries), and each of whose links that names a member (ChainLink::member) has that member picked for its node. With no
// product of `shared` storage in any match and no member named, that is a function of the shape.
//
// Runs (L8). The plan also holds every run of regional nodes: a maximal chain of consecutive nodes, each of whose
// group's members on the class declares itself regional (Executable::regional) and none of which writes Records (a
// table has no rows: such a node is in no run, and PlanNode::outside_runs says so), each after the first reading the
// previous one's main product through a single port of its own frame that is not resampled, at the same raster. A run
// is cut before a node that reads, through a node outside the run, anything an earlier node of the run wrote (its
// rows could not be complete when its band runs), and a run of one node is none. Tuning `band_bytes` 0 holds none (the
// whole-extent lowering, the oracle). The plan holds the run beside the whole-extent lowering, as it holds a fused
// form's match beside the unfused one: a run's stages are its nodes' own fragments, each computing a rectangle. Of the
// products inside it, `order` are those fusion's elision conditions hold for (one read, no root, no port with an
// offset), which a run keeps in run order when they are kept, and `shared` those of them of `shared` storage, which
// are in run order only when the resolver says to keep them; the rest (read twice, rooted, read at an offset) are
// written by rows as the run reaches them, for their other readers, and the run continues past them. The instance takes
// each run's stages that one unit produces, consecutive, with a fused form it takes as one stage where the fused form
// is regional and lies inside the run; the rows, the band height and the lags are the instance's (instance.h, L8),
// since a reach is a function of parameter values, which the plan never sees.
#pragma once
#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/registry.h"
#include "palladion/ir/hash.h"

namespace palladion::graph {

struct Instance;  // instance.h

// ---- The graph's shape ----------------------------------------------------------------------------------------

struct ShapeInput {
  InputShape::From from = InputShape::From::Absent;
  std::uint32_t node = 0;   // Node, or OtherFrame when present: the producer's canonical index
  std::int32_t offset = 0;  // OtherFrame
  bool present = false;     // OtherFrame: inside the scene's frames
  bool operator==(const ShapeInput&) const = default;
};

struct ShapeNode {
  std::string kind;
  std::vector<std::pair<std::string, Value>> shape;  // shape parameters only
  std::vector<std::vector<ShapeInput>> inputs;
  ProductType type;
  bool ids = false;          // its ids port is demanded (an ids root on it, or on a node that reads its ids through
                             // an element whose ids that node's kind declares it reads: PortDecl::ids_reads)
  std::int32_t frame = 0;    // the frame whose values it holds, from the host's (never the absolute frame)
  std::uint32_t context = 0;  // and the context they are of (graph.h)
  bool offset_read = false;  // a port with an offset reaches it: another frame wants it, and it is never elided
  bool place_read = false;   // its place is read at an offset, so other frames' graphs likely read it too
  bool operator==(const ShapeNode&) const = default;
};

/// The live part of a graph (what the picture and the roots reach, other frames' nodes included) in canonical order: a
/// post-order walk of the inputs, port by port and element by element, from the picture, then from each root (by kind,
/// then by the shape of what it reaches). Every input precedes its consumer.
struct GraphShape {
  std::vector<ShapeNode> nodes;
  std::vector<Root> roots;  // over canonical indices, in canonical order
  std::uint32_t picture = 0;
  ir::Hash hash;            // H("palladion.graph.shape.v1", ...): every field above
  bool operator==(const GraphShape&) const = default;
};

struct Canonical {
  GraphShape shape;
  std::vector<std::uint32_t> graph_node;  // per canonical node, its index in Graph::nodes()
};

/// The shape of a built graph, and where each canonical node is in it.
Canonical canonical(const Graph& g);

// ---- The plan ---------------------------------------------------------------------------------------------------

enum class Storage : std::uint8_t {
  Local,   // a frame-local slot of the unit that produces it, or none where a fused form the instance takes covers it
  Shared,  // the resolver is asked: read it, produce it here and publish it, or produce it here and keep it
};

struct PlanProduct {
  std::uint32_t node = 0;
  Port port = Port::Main;
  Storage storage = Storage::Local;
  std::string form;
  std::uint32_t reads = 0;    // port elements of this graph that read it, with an offset or not
  bool root = false;          // a cache write, an output, or an ids root
  bool offset_read = false;   // a port with an offset reaches it (never elided)
  bool place_read = false;    // its place is read at an offset (other frames' graphs likely read it)
  bool context_read = false;  // a port that reads whole pictures reaches it (PortDecl::other_contexts; never elided)
  /// A main product a member of its node's group declares recyclable (Fragment::recyclable): printed, so it moves the
  /// plan's hash only where it is declared. Whether it is recycled is the instance's (Unit::recycling).
  bool recyclable = false;
  bool operator==(const PlanProduct&) const = default;
};

/// A list that several nodes hold together: what those of one shape do is the same, in a plan and in those lowered after it (lower's `near`),
/// so a chain of a hundred such nodes is no longer to lower, to copy or to hash than its first links.
template <class T>
class SharedList {
 public:
  std::size_t size() const { return held_ ? held_->list.size() : 0; }
  bool empty() const { return size() == 0; }
  const T& operator[](std::size_t i) const { return held_->list[i]; }
  const T* begin() const { return held_ ? held_->list.data() : nullptr; }
  const T* end() const { return begin() + size(); }
  /// While it is made, before another holds it too.
  std::vector<T>& edit() {
    if (!held_) held_ = std::make_shared<Held>();
    return held_->list;
  }
  /// What `of` makes of it, worked out once whoever holds it: always the same `of`.
  template <class Of>
  ir::Hash hash(Of&& of) const {
    if (!held_) return {};
    std::call_once(held_->once, [&] { held_->hash = of(held_->list); });
    return held_->hash;
  }
  friend bool operator==(const SharedList& a, const SharedList& b) {
    return a.held_ == b.held_ || (a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin()));
  }

 private:
  struct Held {
    std::vector<T> list;
    std::once_flag once;
    ir::Hash hash{};
  };
  std::shared_ptr<Held> held_;
};

struct PlanNode {
  NodeShape shape;
  std::vector<std::vector<ShapeInput>> wiring;
  std::int32_t frame = 0;            // the frame whose values it holds, from the host's
  std::uint32_t context = 0;         // and the context they are of
  std::string group;                 // the identity group the preset resolved for its kind
  std::vector<std::string> members;  // the group's members registered for the class, in registration order
  SharedList<Fragment> fragments;    // per member, without its ids
  SharedList<Fragment> ids_fragments;  // per member, writing its ids too, when they are demanded
  /// Per member, that of a published product where it has one of its own (Executable::plan_published); empty where none has.
  SharedList<std::optional<Fragment>> published_fragments;
  /// The first node of the same members and shape, whose fragments these are too: a chain of many such nodes is lowered, checked and printed as one is.
  std::optional<std::uint32_t> like;
  std::optional<std::uint32_t> main, ids;  // its products
  /// Why a node any of whose members declares itself regional is in no run and is not cut by rows ("" otherwise):
  /// "writes Records" (a table has no rows). Printed beside the node, so a declaration that cannot take effect is seen;
  /// what excludes the node is its output's structure, not this note.
  std::string outside_runs;
  bool operator==(const PlanNode&) const = default;
};

/// A fused form's match: its chain (for a reduction, the ordered producers then their consumer),
/// the products it elides (each link's but the last), and of those the ones of
/// `shared` storage, which the instance must keep for the match to be taken.
struct PlanChain {
  std::string id;                    // the fused form
  std::vector<std::uint32_t> nodes;  // in link order
  std::vector<std::uint32_t> elides, shared;
  Fragment fragment;
  bool with_ids = false;  // the fused form writes ids and a link's are demanded: `ids_fragment` writes them
  Fragment ids_fragment;
  bool operator==(const PlanChain&) const = default;
};

/// A run of regional nodes (above, Runs): its nodes in chain order, and of the main products of every node but the last,
/// those fusion's elision conditions hold for (`order`) and of those the ones of `shared` storage.
struct PlanRun {
  std::vector<std::uint32_t> nodes;
  std::vector<std::uint32_t> order, shared;
  bool operator==(const PlanRun&) const = default;
};

/// A pass whose lowered Cost is provisional (Cost::Provenance), or a compute pass with none, as Plan::provisional_costs
/// lists it.
struct ProvisionalCost {
  std::uint32_t node = 0;      // the plan's node (a fused form's: its last link)
  std::string implementation;  // the member's id, or the fused form's
  bool ids = false;            // in the fragment that writes ids too (PlanNode::ids_fragments, PlanChain::ids_fragment)
  std::uint32_t pass = 0;      // the pass template, in that fragment
  std::string name;            // its name
  bool no_cost = false;        // a compute pass with no Cost at all (lowered where the class does not refuse it)
  /// Listed from an instance: a Calibrated Cost an instance priced outside its swept ranges (PassSite::cost_note, its
  /// first such site's); empty otherwise.
  std::string outside;
  bool operator==(const ProvisionalCost&) const = default;
};

struct Plan {
  PlanContext context;  // the class, samples, steps and tuning it was lowered for
  std::vector<PlanNode> nodes;
  std::vector<PlanProduct> products;
  std::vector<PlanChain> chains;  // every match, in the order the instance considers them
  std::vector<PlanRun> runs;      // every run, by its first node
  std::vector<Root> roots;
  std::uint32_t picture = 0;
  /// H over what it was lowered from: the shape's hash, the preset key and the tuning's. What the loop learns of a plan's
  /// frames goes by it (Estimates), over scenes whose registries differ in their own kernels too.
  ir::Hash from;

  bool operator==(const Plan&) const = default;
  /// Every field but `from`, one line per node, product and chain, each fragment beneath its owner.
  std::string print() const;
  /// BLAKE3 of print(), or where nodes are like others, of that with hashes in the place of fragments.
  ir::Hash hash() const;
  /// The guard on provisional figures: each (node, implementation, pass) of this plan, every member's fragment and every
  /// fused form's, whose Cost is provisional (Cost::Provenance), or that is a compute pass with no Cost (`no_cost`;
  /// apple_tile refuses one when lowered, a bounded vulkan_core lowers it uncut and reports it), on a device class that
  /// holds the bound (apple_tile, or any class with dispatch_ns set); empty on one that holds none. Copy and Fill
  /// templates are skipped: instantiation never reads their Cost. A render pass is listed by its Cost alone. It covers the graphs that are planned, and only
  /// those: the frame loop runs it over the plans of its composed registry's supported scenes, against an explicit
  /// list that may only shrink, and a node is accepted into production only when it is off that list in those plans.
  std::vector<ProvisionalCost> provisional_costs() const;
  /// The same, and after them each (node, implementation, pass) whose Calibrated Cost `instance` (instantiated from this
  /// plan) priced some chunk of outside its swept ranges (Cost::swept), once, with its reason (`outside`), on every
  /// class, one that holds no bound included. The plan alone cannot list those: a chunk's extent is the instance's.
  std::vector<ProvisionalCost> provisional_costs(const Instance& instance) const;
  std::optional<std::uint32_t> product(std::uint32_t node, Port port) const;
};

/// The lowering's check of every declaration in `registry` on `cls`, without a graph: each implementation and fused
/// form that runs on `cls`, its fragment made for a shape synthesized from its kinds' declarations (every input port
/// present with one element of the port's declared type in the first form it reads, but for a port a fused form's link
/// needs absent; each parameter at its first value: an enumeration's first listed value, else zero) and checked as
/// lowering checks a fragment's Costs and cut axes (a Calibrated Cost lacking its swept ranges or provisional figure,
/// say) and, of a fused form, that it reads every input it is given. One line per refusal, naming the
/// implementation; a fragment callback that throws is one too. It is the check a suite that owns a registry runs over
/// that registry on both trace classes, so a declaration lowering would refuse fails a test before any production
/// lowering meets it. The known cases are the graph plan suite (plan_test: the test kinds) and graph-check (the check
/// world, runs and shutter); a registry neither runs is uncovered until the suite that composes it runs the check. A
/// fragment that varies its Costs with parameter values other than the first is checked at the first alone.
std::vector<std::string> check_declared_costs(const RegistrySnapshot& registry, gpu::DeviceClass cls);

/// H over the resolved tuning's names and values (outside the preset key, and an input of the plan).
ir::Hash tuning_hash(const ResolvedPreset& preset);

struct PlanKey {
  ir::Hash shape, preset, tuning, registry;
  auto operator<=>(const PlanKey&) const = default;
};
PlanKey plan_key(const GraphShape& shape, const ResolvedPreset& preset, const RegistrySnapshot& registry);

/// Why a lowering (Lowered) or an instance (Instantiated) was refused, typed by how the frame loop routes it. None of
/// the kinds is an incident, a timeout or a growth request, and no retry of the same frame cures one. The text beside
/// it (Lowered::error, Instantiated::error) is for people and is not a contract: the loop never parses it, nor the ids
/// in it.
struct Refusal {
  enum class Kind : std::uint8_t {
    /// A unit's finest chunk exceeds what its class may run: a compute dispatch above its class's hard ceiling
    /// (hard_dispatch_ns) at the finest cut its axis allows, or on apple_tile a regional work in parts the time rule
    /// would cut; or a node that has to be produced and none of whose members says it fits (Executable::fits; the
    /// figures are the first member's, 0 where it holds a limit of its own, which need be no dispatch's: the text names
    /// it). Cured only by a cut axis or another preset, or, where the limit is a member's own, by a member that takes
    /// the frame; never by a retry; the loop fails the position by name and stops the job. An executable that said it
    /// fits is refused at the dispatch limits as a Defect, with the same figures.
    DispatchBound,
    /// An implementation's `sizes` gave an error on a work the instance records: this frame's data cannot be sized.
    Unsizable,
    /// A programming or registration error: every refusal of the lowering, and at instantiation a check of L5, a stored
    /// product whose form differs from this frame's, an unregistered implementation, a Records output that is no whole
    /// number of records, ...: a defect to report.
    Defect,
  };
  static constexpr std::uint32_t kUnknown = ~0u;
  Kind kind = Kind::Defect;
  std::uint32_t node = kUnknown;  // the plan's node, where one is known (a fused form's: its last link)
  /// DispatchBound, and L5's refusal of a read of what was not written: the pass template, in the fragment of the
  /// node's work.
  std::uint32_t pass = kUnknown;
  std::uint64_t estimate_ps = 0;  // DispatchBound: the estimate at its finest chunk
  std::uint64_t bound_ps = 0;     // DispatchBound: the figure it exceeds, in ps (the hard ceiling; in parts, dispatch_ns)
  bool operator==(const Refusal&) const = default;
};

struct Lowered {
  std::shared_ptr<const Plan> plan;
  std::string error;  // a kind with no implementation on the class, forms that do not meet, a fragment that names what
                      // it has not
  /// Every refusal's type: always Refusal::Kind::Defect (a registration, preset or fragment that cannot be lowered;
  /// no retry or other frame cures it), with the node where one is known (a fused form's: its last link). None on
  /// success. The text is not a contract.
  std::optional<Refusal> refusal;
};

/// Lowers a shape afresh (no memo). `near`: a plan by the same preset and registry, whose nodes of a shape that is met again give their
/// fragments. The same plan with it or without.
Lowered lower(const GraphShape& shape, const ResolvedPreset& preset, const RegistrySnapshot& registry, const Plan* near = nullptr);

/// A graph's plan with the canonical shape it was lowered from (the instance's mapping to the graph's nodes).
struct ShapedPlan {
  std::shared_ptr<const Canonical> canonical;
  std::shared_ptr<const Plan> plan;
  std::string error;
  std::optional<Refusal> refusal;  // Lowered::refusal
};

/// The plan's memo, by PlanKey, with a key in front of it: the graph's order key (Graph::order_key) with the preset key,
/// the tuning's hash and the registry's content hash. A graph whose order key it holds is served without the canonical
/// walk; on a miss the walk runs and the plan is looked up by the shape's hash, so graphs built in other orders share
/// one plan. Thread-safe. A plan reads neither the frame nor the device beyond its class, which the preset key holds, so one
/// memo serves every job of a process. Under ir::self_check() a plan that another registry object of the same
/// content hash made is lowered again, and std::logic_error names a hash that leaves out what the plan reads.
class PlanMemo {
 public:
  /// `most`: how many nodes its plans have together, or it lets go of those that were asked for longest ago; 0: it keeps all. The
  /// graphs' orders by which it finds them have as many together, or are all forgotten: one costs a walk. For a memo
  /// that lives as long as a daemon, and for graphs that grow by a node at a time (render/source/sums.h). Who holds a plan that is let go
  /// keeps it.
  explicit PlanMemo(std::size_t most = 0) : most_(most) {}
  ShapedPlan get(const Graph& graph, const ResolvedPreset& preset, const RegistrySnapshot& registry);
  Lowered get(const GraphShape& shape, const ResolvedPreset& preset, const RegistrySnapshot& registry);
  std::size_t size() const;
  std::uint64_t hits() const { return told(hits_); }  // by the shape's hash
  std::uint64_t misses() const { return told(misses_); }
  std::uint64_t order_hits() const { return told(order_hits_); }  // by the order key, with no walk
  std::uint64_t compared() const { return told(compared_); }      // lowered again under ir::self_check(), and the same

 private:
  // Under ir::self_check(), of a plan that the memo held: lowered again where `registry` is another than asked for it last.
  void compare(const Plan& held, const GraphShape& shape, const ResolvedPreset& preset, const RegistrySnapshot& registry);
  std::uint64_t told(const std::uint64_t& count) const {
    std::lock_guard<std::mutex> l(m_);
    return count;
  }
  void asked(const Plan*);  // these two under m_
  void let_go();
  const std::size_t most_;
  mutable std::mutex m_;
  std::map<PlanKey, std::shared_ptr<const Plan>> plans_;
  std::map<PlanKey, ShapedPlan> ordered_;  // PlanKey::shape holds the order key here
  std::map<const Plan*, std::uint64_t> asked_;  // where `most` is given, when each of plans_ was
  std::map<const Plan*, std::weak_ptr<const RegistrySnapshot>> by_;  // the registry that asked for each of plans_ last
  std::uint64_t now_ = 0;
  std::size_t nodes_ = 0, built_ = 0;      // of plans_; and of ordered_'s shapes, which several orders of one plan each have
  std::pair<PlanKey, std::shared_ptr<const Plan>> last_;  // the one lowered last
  std::uint64_t hits_ = 0, misses_ = 0, order_hits_ = 0, compared_ = 0;
};

}  // namespace palladion::graph
