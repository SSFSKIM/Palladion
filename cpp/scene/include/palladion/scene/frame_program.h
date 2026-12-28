// The frame program (C12 N1): a built package opened once, and workers that describe any of its
// frames (description.h) at a cost that follows what changed since the worker's previous frame.
//
// N1 runs the present evaluator's steps (the plan's D1): an opened scene holds the package's
// SceneEvaluator, the analysis of which evaluation steps can vary over any span of time (D5),
// the scene evaluated once at the first instant (the resident scene), and the resident
// realizations (D7, D8): the records of every node none of whose steps can ever vary, the whole
// overlay when nothing of it can, and the drawn geometry of a node whose geometry never varies,
// each realized at its first use by whichever worker gets there first, published once, read
// without a lock, and emptied by a control. A worker holds one scene, owning only the nodes that
// can vary over the read-only resident scene (D6), and walks it through a frame's shutter steps,
// with the records of every varying node kept from the step before (D17); a step runs again only
// the evaluation steps that can vary since the scene's previous instant (D5.4), and a node that
// held takes the step before's record (adoption), so only the records of the nodes whose steps
// ran are written again. Generators (a geometry step's output, the narrowing to
// float32 with the cut to the view, a lattice's lines) go through the worker's own memos (D7).
//
// Properties other children read (the plan's "Interfaces other children read"): an opened scene
// is immutable once open returns, but for its once-realized slots, and is safe to share between
// any number of workers on any threads. A worker is used by one thread at a time; it may move
// between threads between calls. describe(frame, steps) is a pure function of the opened scene
// and its two arguments, the same bytes whatever any worker did before. A description is
// immutable and pins what it references (the opened scene,
// the resident realizations it reads, its record blocks and generated outputs); the opened scene
// answers whether nothing can vary between two frames; EvaluatedScene(t) stays a query on the
// opened scene's evaluator; every cache has a bound, a control that empties it and counters.
//
// Under ir::self_check() (release ctest, the gate; cpp/ir/include/palladion/ir/self_check.h)
// every description a worker returns is turned back into snapshot bytes and compared with the
// opened scene's own SceneEvaluator::snapshot, its refusal too; every scene a worker ran steps in
// is compared with the evaluator's full evaluation at its instant; and every memo hit is made
// again without the memo and compared (the plan's D4). A difference aborts, naming the frame and
// the node or the source.
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/opened_package.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/scene/description.h"

namespace palladion::eval { struct RowAsk; }

namespace palladion::scene {

class SceneCache;

struct OpenOptions {
  /// Every evaluation step is treated as varying over every span: nothing is resident and every
  /// frame runs every step again. The descriptions are the same bytes (the plan's D5 soundness
  /// property; `--all-modes`' variant).
  bool every_step_varies = false;
  /// For tests only: the live read of this index is taken as one whose channel N1 has no rule for
  /// (D3), so its reader varies at every instant and D19 is off for the package (its fourth trap's
  /// fall-back, which no package that opens can reach otherwise). -1: none.
  std::int64_t unknown_read = -1;
  /// For tests only: D19 off (OpenCounts::Carry::Switched), every node under a moving view group
  /// evaluated and owned as at M3b.
  bool carry_off = false;
};

/// Opening, stage by stage (untimed figures from a steady clock; the plan's D8 table).
struct OpenStages {
  double read_ms = 0;      // the file read (open_file only)
  double verify_ms = 0;    // parse_container(Verify::Full): every resource and the package hash (from bytes only)
  double create_ms = 0;    // SceneEvaluator::create, or the wait for it; nothing where the package's was made before
  double analysis_ms = 0;  // what varies (D5)
  double resident_ms = 0;  // the resident evaluation (Impl::evaluate at the first instant)
  double records_ms = 0;   // the paint order, which records are resident, and their scene maps (the records
                           // themselves are realized at first use)
  double presence_ms = 0;  // what each frame needs (N1's presence row), the walk's part counted in records_ms
};

/// What an opened scene holds, counted.
struct OpenCounts {
  std::uint32_t nodes = 0;
  std::uint32_t steps = 0;           // evaluation steps (Impl::order)
  std::uint32_t varying_steps = 0;   // those that can vary at some time
  std::uint32_t varying_nodes = 0;   // nodes with such a step
  std::uint32_t resident_nodes = 0;  // Screen 2D nodes whose records are resident (realized at first use)
  bool paint_order_static = false;   // no ZIndex or PaintRank can vary
  bool overlay_resident = false;     // nothing of the overlay can vary: it is realized once, at first use
  std::uint32_t memo_nodes = 0;      // nodes whose geometry step goes through the worker's memo
  std::uint32_t objects3 = 0;        // the 3D objects,
  std::uint32_t parts3 = 0;          // and the parts they make: the most runs a frame has (D21)
  std::size_t resident_scene_bytes = 0;
  /// D19: whether a camera move leaves the nodes under the view group resident, and when the package
  /// has a view group and it is off, why (the first reason found, named in `carry_why`).
  enum class Carry : std::uint8_t {
    NoViewGroup,     // nothing to carry
    On,
    EveryStep,       // OpenOptions::every_step_varies: the oracle's mode is D19 off
    Switched,        // OpenOptions::carry_off (tests)
    ReadNotFramed,   // a World or box read of the group or under it not framed at the group or below
    BoxAboveGroup,   // a box read of a node that holds the group
    KindUnderGroup,  // a node under the group outside validation's allow-list
    UnknownChannel,  // a live read whose channel N1 has no rule for
    Layers,          // a node has entries in Node.world: a camera's move changes more than a header
  } carry = Carry::NoViewGroup;
  std::string carry_why;
  bool camera_moves = false;         // the view group's transform or paint step can vary
  std::uint32_t under_group = 0;     // nodes under the view group
  std::uint32_t read_nodes = 0;      // of them, read nodes (evaluated whenever the group moves)
  std::uint32_t inexact_nodes = 0;   // of them, those not evaluated on a camera frame
  std::uint32_t owned_under_group = 0;  // nodes under the group a worker scene owns
  /// An Opacity or Visible step can vary on the view group or above (the nodes under it then own
  /// a paint step that varies: D19's "not gained", counted for a later ruling).
  bool group_opacity_varies = false;
  /// N1's presence row: whether a frame runs and walks only what something present at it needs, and
  /// when not, why; the epochs (runs of frames that need the same steps) and their stretches of steps;
  /// and the walk's epochs and stretches of items.
  bool presence = false;
  std::string presence_off;
  std::uint32_t presence_epochs = 0, presence_ranges = 0, walk_epochs = 0, walk_ranges = 0;
};
/// The reason's name as `pld-scene cost` prints it.
const char* carry_name(OpenCounts::Carry c);

/// A once-realized slot's counters, over the opened scene's life: realizations published, lost
/// races (made by two workers at once; the loser's copy dropped), records and generated paths in
/// the realizations published, and how often the control emptied them all. And what the current
/// generation holds: records and generated paths in its realizations (0 after the control).
struct SlotCounts {
  std::uint64_t made = 0, dropped = 0;
  std::uint64_t draws = 0, paths = 0;
  std::uint64_t emptied = 0;
  std::uint64_t held_draws = 0, held_paths = 0;
};

/// The resident records and generated paths realized at one moment (D8's first count), by
/// address, with the generation that owns them: they stay valid while this is held, whatever
/// empty_slots() does meanwhile.
struct RealizedSlots {
  std::shared_ptr<const void> pin;
  std::vector<const Draw2*> draws;
  std::vector<const Path32*> paths;
  std::uint64_t forms = 0;  // D19's forms published in this generation (a run's, its nodes' inline)
};

/// A memo's or cache's counters: made (outputs computed and offered to it), hits, misses,
/// evictions (by its bounds or its control), and what it holds now.
struct MemoCounts {
  std::uint64_t made = 0, hits = 0, misses = 0, evicted = 0;
  std::size_t entries = 0, bytes = 0;
};

class OpenedScene {
 public:
  /// Opens a built package (or a wire container: it is then verified for structure only) from
  /// its bytes, which the opened scene keeps. Nothing, with the diagnostics, when parsing or
  /// SceneEvaluator::create refuses it (D15).
  static std::shared_ptr<const OpenedScene> open(std::vector<std::uint8_t> bytes, ir::Diagnostics& diagnostics,
                                                 const OpenOptions& options = {});
  /// The same of a package its caller opened: its bytes, container and evaluator are shared, not made again.
  static std::shared_ptr<const OpenedScene> open(std::shared_ptr<const eval::OpenedPackage> package,
                                                 ir::Diagnostics& diagnostics, const OpenOptions& options = {});
  /// The views that its frames may show (package.fbs View), each with the scene it sees: opened with this one, and one scene
  /// for all that show it.
  struct View {
    std::uint32_t node = 0;  // the Footage
    std::shared_ptr<const OpenedScene> scene;
  };
  const std::vector<View>& views() const;
  static std::shared_ptr<const OpenedScene> open_file(const std::filesystem::path& path, ir::Diagnostics& diagnostics,
                                                      const OpenOptions& options = {});
  ~OpenedScene();
  OpenedScene(const OpenedScene&) = delete;
  OpenedScene& operator=(const OpenedScene&) = delete;

  const eval::SceneEvaluator& evaluator() const;
  /// The scene's length in frames (SceneEvaluator::duration).
  std::int64_t duration() const;
  const ir::Hash& package_hash() const;
  /// The package's, for what is in it and no part of a frame's description (its shaders' code).
  const ir::Container& container() const;
  const OpenStages& stages() const;
  const OpenCounts& counts() const;
  /// About what this holds in memory, its package among it whoever else shares that. For a bound, not a measure: the heap
  /// held 0.9 to 2.7 times it on seven packages of 0.2 to 23 MB, 1.05 on the largest.
  std::size_t held_bytes() const;


  /// The formulas of the scene's surfaces, each once, in node order: what a draw's Kernel names of them.
  struct Formula {
    ir::Hash kernel;
    std::vector<std::uint32_t> outputs;
    std::uint32_t params = 2;  // u and v; 3 of a bend, which is told a place (Shape::bend)
    auto operator<=>(const Formula&) const = default;
  };
  std::vector<Formula> formulas() const;
  /// What the scene's copies need worked out for every row of their tables (eval/tables.h), in node order.
  std::vector<std::shared_ptr<const eval::RowAsk>> row_asks() const;

  /// Whether something of the scene may lie in the 3D pass, at whatever frame: a surface, or content on a plane in the world.
  bool draws_3d() const;
  /// The same of the scene or of a view that it shows, or of one in that.
  bool shows_3d() const;
  /// This scene's package and those of its views, each once: another scene's among them (package.fbs View.shot).
  std::vector<const schema::ScenePackage*> packages() const;
  /// Whether a layer may stand in the world, at whatever frame; and whether one does at `frame`. What such a layer is
  /// smeared by is the shutter, though the frame's overlay has one step.
  bool has_world() const;
  /// Whether one may lie on a plane there.
  bool has_planes() const;
  bool shows_world(std::int64_t frame) const;
  /// Whether a frame may have a finish, or be marked as one whose picture may pass white (description.h).
  bool may_finish() const;
  /// Whether the scene states one, whatever it holds at a frame.
  bool has_finish() const;
  /// Whether a surface states a coat, a sheen or an anisotropy (SurfaceLayers), or something moves one.
  bool may_layer() const;

  /// Whether frames `a` and `b` under `shutter` have the same description because nothing
  /// the frame program evaluates can vary from the opening of the earlier's shutter to the last
  /// step of the later's (a run of identical frames found without describing them). False when a frame
  /// is out of range or the shutter is at fault.
  bool holds_between(std::int64_t a, std::int64_t b, const eval::Shutter& shutter) const;

  /// Where the scene's camera stands as a frame's shutter opens.
  struct Standpoint {
    std::array<double, 3> at{}, ahead{0, 0, -1};  // in the world; the second of length 1
    double lens = 0;  // the tangent of half its angle from the picture's bottom to its top; without perspective how high a picture it takes
    bool perspective = true;
    bool operator==(const Standpoint&) const = default;
  };
  /// That of every frame, by its number; none in a scene without a camera. Found when first asked for: a run of what moves the
  /// camera for each frame.
  std::span<const Standpoint> standpoints() const;
  /// The frames about `frame`, of [first, end), over which surface `node` keeps its place, its shape and its opacity and stays
  /// shown; none where it changes in `frame` itself.
  struct Frames {
    std::int64_t first = 0, end = 0;
    bool operator==(const Frames&) const = default;
  };
  Frames rests(std::uint32_t node, std::int64_t frame, std::int64_t first, std::int64_t end) const;

  /// Frames [first, end) as the longest runs holds_between proves, in order and without a gap (a frame that
  /// equals neither neighbour is a run of one). One pass over the frames and over what changes in the scene.
  struct Run {
    std::int64_t first = 0, length = 0;
    bool operator==(const Run&) const = default;
  };
  std::vector<Run> runs(std::int64_t first, std::int64_t end, const eval::Shutter& shutter) const;

  /// Every mesh a frame of the scene can draw (Draw3::mesh), each once, in node order: what a renderer
  /// that keeps meshes on the device can load before its first frame.
  std::vector<ir::Hash> meshes() const;

  /// The programs the scene's formulas are written out as (WorkerOptions::formulas), for measurement:
  /// it makes every one of them. `nodes`: what the interpreter visits to give each formula once.
  struct FormulaCounts {
    std::size_t programs = 0, formulas = 0, refused = 0, nodes = 0, ops = 0, runs = 0, bytes = 0;
    double index_ms = 0, make_ms = 0;
  };
  FormulaCounts formula_counts() const;

  /// The resident realizations' counters (D7, D8's counts).
  SlotCounts slot_counts() const;
  /// Empties every resident slot (the control of D7; NA2's forced eviction): later frames realize
  /// again what they read. A description already made keeps what it references alive (B13).
  void empty_slots() const;
  /// Every resident record and generated path realized now, by address, holding their generation
  /// (D8's first count: a contact sheet realizes exactly what its descriptions reference).
  RealizedSlots realized() const;

  struct Impl;
  const Impl& impl() const { return *impl_; }

 private:
  struct Beside;  // the views' scenes opened so far
  static std::shared_ptr<const OpenedScene> open(std::shared_ptr<const eval::OpenedPackage> package, ir::Diagnostics& diagnostics,
                                                 const OpenOptions& options, Beside& beside);
  OpenedScene();
  std::unique_ptr<Impl> impl_;
};

/// A worker's memos (D7): bounds per memo, by entries and by bytes. Entries 0 turns the memos off.
struct WorkerOptions {
  std::size_t memo_entries = std::size_t(1) << 14;
  std::size_t memo_bytes = std::size_t(64) << 20;
  /// For measurement only (pld-scene cost): every evaluation step timed by its class (a transform
  /// or paint step of a node under the view group, or any other), at a steady-clock read per step.
  bool time_steps = false;
  /// For measurement only (D19's fourth property): K5.d's switch tested on each kept stretch's bound
  /// first (true), or on every node's own bound (false). The same bytes either way.
  bool stretch_bound = true;
  /// Whether the scene's formulas are evaluated many instants at a time where the worker knows what it
  /// will be asked: a frame's shutter steps, and what expect() names. The same bytes either way.
  bool formulas = true;
  /// For measurement only: the geometry memo's gate per node (worker.cpp's State::Gate). Off, every geometry step
  /// asks the memo. The same bytes either way.
  bool memo_gate = true;
  /// The scene's light as what follows all of it wants it: a sky gives all of its own, and there is no fill, neither what
  /// stands for light that surfaces send on nor one that an author states.
  bool all_light = false;
  /// What drawing a layer must take, in readings of one that covers the frame (layers.h), before it is kept among draws that
  /// aren't; where none is left beside it, less is enough. For the tests
  /// of what a layer is, which ask less; a frame's keys don't name it.
  double layer_least = 9;
};

/// What a worker did, counted since it was made.
struct WorkerCounts {
  std::uint64_t frames = 0;
  std::uint64_t scene_copies = 0;  // copies of the resident scene's owned nodes (one per worker, whatever the steps: M3d)
  std::uint64_t steps_run = 0;     // evaluation steps run (a geometry step taken from the memo included)
  std::uint64_t records_made = 0;  // Draw2 records written for nodes that can vary
  std::uint64_t records_kept = 0;  // Draw2 records of nodes that can vary taken from the worker's previous instant (D17)
  /// Draw2 records a shutter step took from the step before it, where its own kept ones did not hold
  /// (M3d: one scene across the frame's steps, so a step writes only what moved since the one before).
  std::uint64_t records_adopted = 0;
  /// Draw2 records moved out of the last frame's block by the first frame that kept them (D20).
  std::uint64_t records_moved = 0;
  /// Frames written again from their first step: a resource under path operations drawn inline at a
  /// later shutter step only, which the first writing did not know (Writer::run).
  std::uint64_t frames_written_again = 0;
  /// Frames whose opening was evaluated apart from their first step (Varies::opening_varies).
  std::uint64_t openings = 0;
  /// Of the 3D runs its frames held (D21), and of what their cards show (D24): those it had from its last frame, those
  /// another worker had made, those it made for all, and those a frame wrote for itself; with the draws of such runs.
  struct Shared {
    std::uint64_t kept = 0, found = 0, made = 0, written = 0;
    bool operator==(const Shared&) const = default;
  };
  Shared runs3, cards;
  std::uint64_t draws3_written = 0;
  std::uint64_t scene_maps_kept = 0;  // scene maps taken from the previous instant, not made again
  /// Geometry steps run past the memo by its gate (worker.cpp's State::Gate): their node missed it eight times running.
  std::uint64_t memo_gated = 0;
  std::uint64_t resident_reads = 0;  // resident realizations read from their slots
  /// D19: plain forms made without their records (a resident node's whose world is not exact), and
  /// resident nodes appended one by one in a run whose records are not realized whole (a short span
  /// a step draws plain among its exceptions).
  std::uint64_t plain_forms_made = 0, run_nodes_appended = 0;
  std::uint64_t overlay_ns = 0;       // steady-clock time making overlay steps (walk, list and hash), untimed figures
  std::uint64_t overlay_hash_ns = 0;  // of which the overlay steps' hashes over their leaves
  std::uint64_t overlay_groups = 0;         // the overlay steps' leaf groups (L2), all of them
  std::uint64_t overlay_groups_hashed = 0;  // of which hashed again: the rest kept from the scene's previous instant
  /// Under the self-check: the composed values compared with production under the bound (D18),
  /// and the largest difference seen over its bound.
  std::uint64_t composed_values = 0;
  double largest_composed_ratio = 0;
  std::uint64_t overlay_leaves_hashed = 0;  // leaves of four records made (D18): a whole group's, or a record's written again
  /// The overlay steps' paint walks (D6): the items they visited (a run of resident nodes, a node,
  /// a visibility check, a mover's insertion), never one per visible resident draw; the movers (a
  /// node whose ZIndex or PaintRank can vary) placed among their siblings from their scene's rank;
  /// and the overlay steps whose paint order took no rank from their scene (no mover, or each
  /// mover's place kept from the scene's previous instant: D6's fast path with the settled rank).
  std::uint64_t paint_visits = 0;
  std::uint64_t movers_placed = 0;
  std::uint64_t overlay_steps_settled = 0;
  std::uint64_t mover_comparisons = 0;  // key comparisons placing movers and ordering them at one position
  /// Draws in view written own at exceptional values (D18; compare.h's range: a factor of the header
  /// or of the record below the group outside the budgets), counted per node written; 0 on the corpus.
  std::uint64_t own_by_range = 0;
  /// compare.h's range tests: the header's, once per step scene (and the resident scene's), and a
  /// record's, once per draw in view written; with WorkerOptions::time_steps, their steady-clock time.
  std::uint64_t range_header_tests = 0, range_record_tests = 0;
  std::uint64_t range_ns = 0;
  /// Reads made deciding whether overlay steps carry a header (a draw's place, or a resident node's
  /// or run's presence made with its records): what the walk visits, not one per resident draw.
  std::uint64_t presence_reads = 0;
  std::uint64_t curves_cut = 0;  // clipped curves cut to the view (drawn_path), not taken from a memo
  /// The evaluation steps run, by class: [0] a transform step and [1] a paint step of a node under
  /// the view group (which a draw in view's record does not read once written), [2] any other;
  /// and, with WorkerOptions::time_steps, their steady-clock time (each including one clock read).
  std::uint64_t steps_by_class[3] = {};
  std::uint64_t steps_ns_by_class[3] = {};
  std::uint64_t advance_ns = 0;  // every scene advance's steps, timed as a whole (untimed figures)
  /// Untimed figures beside advance_ns: finding which steps run again between two instants and
  /// clearing the scene's reads (`varies_ns`), and the view and 3D sections (`sections_ns`).
  std::uint64_t varies_ns = 0, sections_ns = 0;
  /// The walk's checks on a record kept as moved (Writer::still_holds), and of them the K5.d cheap
  /// test at their end (keeps_plain); with WorkerOptions::time_steps, their time (each including one
  /// clock read).
  std::uint64_t still_holds_calls = 0, still_holds_ns = 0, keeps_plain_calls = 0, keeps_plain_ns = 0;
  /// D19, K5.d's switch for the nodes under a moving view group whose worlds are not exact: kept
  /// stretches certified by their bound, and not; nodes tested by their own bound, and certified;
  /// nodes given their exact world on demand and production's test; and of them, those written for
  /// the step from their exact world (past the switch, at exceptional values, or decided per step).
  std::uint64_t stretches_certified = 0, stretches_tested = 0;
  std::uint64_t stretch_members_read = 0;  // members read making a stretch of owned nodes' maximum again
  std::uint64_t node_bound_tests = 0, node_bound_certified = 0;
  std::uint64_t exact_tests = 0, exact_written = 0;
  MemoCounts geometry;  // a geometry step's whole effect (D7's first-level memo)
  MemoCounts narrow;    // the narrowing to float32, with the cut to the view
  MemoCounts cut;       // a clipped curve's cut to the view and its bounds (D11), across frames
  MemoCounts lattice;   // a lattice's lines for a view
  FrameBlocks::Counts blocks;  // the memory of its frames' descriptions (D20), now
};

class Worker {
 public:
  /// A single view between two poses asks for the shader's numbers there, not an interpolation of
  /// their binary words. Other readers, including frame effects and textures, keep their own times.
  enum class Shade { AtSteps, AtMiddle };
  explicit Worker(std::shared_ptr<const OpenedScene> scene, const WorkerOptions& options = {});
  ~Worker();
  Worker(Worker&&) noexcept;
  Worker& operator=(Worker&&) noexcept;

  /// The description of `frame` under the preset's `shutter`, or nothing with the
  /// diagnostics SceneEvaluator::snapshot gives for the frame (D15): SNAPSHOT_INVALID for a frame
  /// out of range or a shutter at fault, a path that is not drawable, SNAPSHOT_INVALID for a transform that is not
  /// finite. The curves it draws unresolved are in the description (`loose`), and said here too.
  /// `layers`: what stands still while its space moves is a kept picture (description.h PictureUse::kept), which a
  /// renderer that keeps them reads and one that doesn't draws; it looks the same to about a tenth of a colour step.
  /// `cards`, and with `layers` too: each in-world card says whether what it shows stands still (Card::still).
  /// `drawn`: the contents of kept pictures on the overlay that the frame is to draw itself: their draws are in it as without
  /// `layers`, and so are those of the other pictures of the same layer.
  std::shared_ptr<const FrameDescription> describe(std::int64_t frame, const eval::Shutter& shutter,
                                                   ir::Diagnostics& diagnostics, bool layers = false, bool cards = false,
                                                   std::span<const ir::Hash> drawn = {}, Shade shade = Shade::AtSteps);

  /// Whether a surface or volume may take different shader numbers within this frame's shutter,
  /// even if the moments already described happen to agree.
  bool shading_varies(std::int64_t frame, const eval::Shutter& shutter);

  /// The lights of the last frame described, `of`, at each step of `shutter`: a description of its lamps, its sky, its fill and what
  /// surfaces send on, and of nothing else, but for whether it has light from all round. Only what the lights go by is worked out, where
  /// describe() has every figure and thing stand at every step. Null where the frame can't be described so.
  std::shared_ptr<const FrameDescription> lights(const FrameDescription& of, std::int64_t frame, const eval::Shutter& shutter);

  /// The frames describe() will be asked next, in that order and under `shutter`: a hint, which lets the
  /// worker evaluate the scene's formulas for several of them at once. It changes no byte; a frame not
  /// named is described as ever, and one named and never asked costs its share of an evaluation at most.
  void expect(std::span<const std::int64_t> frames, const eval::Shutter& shutter);

  /// Who describes the views that a frame shows: frame `frame` of the scene that Footage `node` sees, or null with what is
  /// wrong. By default this worker, under its frame's own shutter, with a worker for each.
  using Views = std::function<std::shared_ptr<const FrameDescription>(std::uint32_t node, std::int64_t frame, const eval::Shutter& shutter,
                                                                      bool layers, ir::Diagnostics& diagnostics)>;
  void show_views(Views by);

  /// The description's oracle (D4, D18): the frame's full evaluation at every shutter step, written
  /// by the same writer with nothing kept, no memo and no resident record, in the paint order of
  /// the sort-everything walk. Nothing for a frame describe() refuses before evaluating, or one the
  /// writer refuses; describe() equals it byte for byte, entities included.
  std::shared_ptr<const FrameDescription> describe_oracle(std::int64_t frame, const eval::Shutter& shutter) const;

  /// Its counters, the memos' included.
  WorkerCounts counts() const;
  /// The memory of its frames' descriptions (D20), which outlives it where they do.
  std::shared_ptr<const FrameBlocks> blocks() const;
  /// Empties the worker's memos (the control of D7); its scenes and kept records stay.
  void empty_memos();
  /// The bytes of the worker's state: the state itself, its scenes (nodes, reads, framed products,
  /// and the paths it holds that the resident scene does not), the resident view's own reads and
  /// framed products, its kept records and the narrowed geometry they hold (in its last frame's block,
  /// or their own), its spare blocks, and its scratch; each
  /// allocation once, and none a memo holds, since counts() gives the memos'.
  std::size_t state_bytes() const;

  /// state_bytes() by what holds it (their sum is state_bytes()), for the bound on a worker's
  /// state: the state's fixed part, its one scene's evaluated nodes and their paths, and per kept
  /// shutter step the kept records' slots, the records themselves and their narrowed paths, and the
  /// list's leaves, groups and pieces.
  struct StateParts {
    std::size_t fixed = 0;           // the state, its scenes' slots, the resident view's tables, scratch
    std::size_t step_scenes = 0;     // scenes made: one at most, whatever the shutter steps (M3d)
    std::size_t kept_steps = 0;      // shutter steps whose records the worker keeps
    std::size_t nodes = 0;           // the scene's evaluated nodes (own nodes only), reads, framed products
    std::size_t node_paths = 0;      // the paths those nodes hold that the resident scene does not
    std::size_t slots = 0;           // per draw slot and kept step: Kept::Node, seen_at; the scene's clock
    std::size_t records = 0;         // the kept records' blocks (Draw2)
    std::size_t record_paths = 0;    // the narrowed paths those records hold
    std::size_t lists = 0;           // the list's leaves, groups and pieces
    std::size_t blocks = 0;          // what its last frame took of its block (D20), and its blocks kept for reuse
    std::size_t owned_nodes = 0, draw_slots = 0;  // of the scene
    std::size_t kept_records = 0;  // over every kept step
  };
  StateParts state_parts() const;

 private:
  struct State;
  std::unique_ptr<State> s_;
};

}  // namespace palladion::scene
