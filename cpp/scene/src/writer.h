// The record writer (C12 N1, the plan's D2a): one of N1's three mirrors. It restates Realizer of
// cpp/eval/src/frame_snapshot.cpp (file-local there) field for field, writing records
// (description.h) where Realizer writes snapshot tables: the draws, a lattice's draws, cards,
// Tier-1 draws, lights, the view, the collapse rules and the curves read unresolved. A frame's
// description from it, turned back into snapshot bytes (bridge.h to_snapshot), is the
// snapshot's bytes; the self-check (D4) and `pld-scene verify` compare them.
//
// Beyond Realizer, three things are N1's own: a resident node's records are realized at first use
// into the opened scene's slots (D7, D8); a varying node's records are kept by the worker between
// frames and written again only when a step of the node ran or something else they read changed
// (D17, the list in `Kept`); and the generators (the narrowing to float32 with the cut to the
// view, a lattice's lines) go through the worker's memos (D7).
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include "compare.h"
#include "frame_light.h"
#include "frame_layers.h"
#include "groups.h"
#include "layers.h"
#include "memo.h"
#include "palladion/scene/leaf4.h"
#include "palladion/scene/pictures.h"
#include "path_hasher.h"
#include "program.h"
#include "readers.h"
#include "shaders.h"

namespace palladion::scene::detail {

/// A geometry step's whole effect on its node (D7's first-level memo, D2c): what run_geometry
/// writes, but the world bounds, which are made again from the node's current world. An empty
/// choice of a glyph writes empty bounds instead.
struct GeometryEffect {
  eval::NodeGeometry geometry;
  eval::Bounds local_bounds;
  bool empty_choice = false;
  std::array<double, 4> paint_box{};
};

/// One line of a lattice for a view: its weight and its geometry re-based about the anchor and
/// narrowed (none when narrowing leaves it empty).
struct LatticeLine {
  double weight = 1;
  std::optional<GeometryRef> geometry;
};

/// A worker's memos (D7), keyed by the value hash of their inputs.
/// A clipped curve's cut to the view and the cut's bounds (clip_curve's, which K5.d's decision
/// reads): D11's binding reuse, across frames.
struct CutEntry {
  std::shared_ptr<const eval::EvaluatedPath> drawn;
  eval::Bounds bounds;
  std::vector<eval::CutSeam> seams;  // copied into the frame's cut on a hit: the memo can evict this entry
};

struct Memos {
  Memo<GeometryEffect> geometry;              // key: geometry_key (worker.cpp)
  Memo<std::optional<GeometryRef>> narrow;    // key: the source's identity, and the cut's inputs
  Memo<CutEntry> cut;                         // key: the source's identity, and what drawn_path reads besides it
  Memo<std::vector<LatticeLine>> lattice;     // key: the node, its world's bits, the zoom's bits
};

/// What a worker keeps of the picture of a node a SoftPicture names: what it shows, as long as no step it follows ran
/// (Clock::content_at), and the blurred pictures made of it. So a character that moves whole keeps its shadow's picture,
/// whoever paints with it.
struct KeptPicture {
  std::shared_ptr<const PictureContent> content;  // null: none made yet
  std::uint64_t made_at = 0;                      // the scene's advance
  struct Blurred {
    std::array<double, 2> sigma{};
    ir::Growth growth;
    S::Interpolation light = S::Interpolation::Encoded;
    bool tinted = false, inverse = false;
    SoftPaint paint;
  };
  std::vector<Blurred> blurred;  // of `content`, the oldest dropped past kBlurred
  std::optional<bool> apart;     // whether its draws lie so (pictures.h as_draws), once it was asked
  static constexpr std::size_t kBlurred = 8;
  /// The narrowed form of each evaluated path in it, by node: a content made again narrows only those that changed.
  struct Narrowed {
    std::shared_ptr<const eval::EvaluatedPath> path;
    std::optional<GeometryRef> geometry;
  };
  std::unordered_map<std::uint32_t, Narrowed> narrowed;
  eval::RowColumns::Kept rows;  // of a Copies of 2D nodes
  /// Of a layer (eval NodePrep::layered): the content as the step of a SeenLayer, and which node wrote which of its draws.
  std::shared_ptr<const OverlayStep> step;
  std::vector<LayerRule::Listed> listed;
  /// The same as the content of a card, of a layer on a plane, made at the advance `card_at` under this transform with its
  /// strokes widened so much.
  std::shared_ptr<const CardContent> card;
  std::uint64_t card_at = 0;
  std::optional<Affine2d> stretch;
  double width = 1;
};

/// What a worker keeps of one shutter step between frames (D17): the records it wrote at that step's
/// previous instant, and the list over them. The worker holds one scene across a frame's shutter
/// steps (M3d), moved from instant to instant (a frame's steps in order, then the next frame's), and
/// its advances stamp what they change on the scene's Clock; a record is kept while nothing it reads
/// was stamped since it was written (`made_at`): a step of its node (`changed_at`), the view group's
/// transform for a lattice (the worker stamps its slots when that step runs), and whether the frame
/// draws a resource cut at some shutter step (`inline_`, compared at each frame; of a Copies, whose
/// record holds the draws of several nodes, stamped where one of them goes another way: Clock::inlined). A kind of record
/// without a list (a card's content, Tier 1) is written in every frame (D3).
///
/// A record written again keeps its scene map when that holds: the map is the product of the
/// locals strictly below the view group (Impl::relative), so it holds while no property step of a
/// node on that chain ran since it was made (a local reads only its node's properties) and no node
/// there has a layout pose or travel (which read the time with no step). A zoom then makes no map.
///
/// Where a record's memory is (D20): written, it is in the block of the frame it was written for (`block`, that
/// frame's serial). The worker holds its last frame's block until its next frame is written, and the first frame that
/// keeps the record moves it to memory of its own (`block` 0), so no record holds a frame's block. A record in an
/// older frame's block (its node was hidden since) is gone, and is written again (Writer::there).
struct Kept {
  struct Node {
    std::shared_ptr<const Draw2> draws;  // `count` of them; holds them where `block` is 0. Null: none written, or no draw
    std::uint32_t count = 0;
    bool written : 1 = false;
    bool unresolved : 1 = false;
    bool inline_ : 1 = false;
    bool finite : 1 = true;
    bool rebased : 1 = false;   // written where K5.d's plain test failed (its form read the world): per step
    bool by_width : 1 = false;  // an unresolved curve in view, refused by the composed stroke width: per step
    bool in_view : 1 = false;   // a draw of them is in view (Writer::header_of)
    bool by_range : 1 = false;  // written own at exceptional values (compare.h's range): per step
    bool has_map : 1 = false;   // `map` holds the scene map made at advance `map_at`
    /// D19: the node's world is not exact, and `draws` are its plain form (decided per step), held in
    /// Kept::plains; and whether the step before took its exact draws in its place (so the list's
    /// leaves differ).
    bool plain : 1 = false;
    bool exact_shown : 1 = false;
    std::uint64_t block = 0;    // the serial of the frame whose block holds them; 0: their own memory, or no draw
    std::uint64_t made_at = 0;  // the scene's advance (Clock) in which its records were written
    std::uint64_t map_at = 0;
    eval::Mat4 map{};
    std::span<const Draw2> records() const { return {draws.get(), count}; }
  };
  // Every walk and advance strides this array (one entry per draw slot per shutter step), so it holds
  // only what every package reads: D19's plain forms live apart, in `plains`. Grown here, it slowed a
  // package with no view group by its footprint alone (W-math's later frames, 17%).
  static_assert(sizeof(Node) <= 176, "Kept::Node is strided by every walk: keep D19's state apart");
  std::vector<Node> nodes;          // by OpenedScene::Impl::draw_slot
  /// D19: by draw_slot, the plain form of a node whose Node::plain is set; sized at the first one
  /// written, so a package without a moving view group never holds it.
  std::vector<PlainForm> plains;
  /// D19, by OpenedScene::Impl's stretch of owned nodes: the maximum of its members' `q` over the
  /// plain forms now kept (stale once a member's is written again, made again at most once an
  /// advance), the advance it was made at, and its bound's answer at the advance it was last taken.
  struct NodeStretch {
    std::array<double, 4> q{};
    bool valid = false;
    bool certified = false;
    std::uint64_t made_at = ~std::uint64_t(0);
    std::uint64_t tested_at = ~std::uint64_t(0);
  };
  std::vector<NodeStretch> node_stretches;
  /// The scene's advance at this step's last walk. A draw in view whose transform or paint step ran
  /// after it (Clock::moved_at, Impl::moves_only) has its records kept only where what they read did
  /// not change since made_at (Writer::still_holds). One per step, not one per slot: a slot a walk
  /// does not visit is hidden there, and showing it again runs a step of its node (its paint step
  /// inherits visibility), which stamps it after this.
  std::uint64_t walked_at = 0;
  // The overlay step's list at this scene's previous instant, for L2's groups: each piece of the
  // list in order (a node's records, or a stretch of a run of resident nodes), and the group
  // hashes. Where the pieces are the same, a position holds the same record as then; only the
  // groups over the stretch between the two lists' common prefix and common suffix, and those
  // holding a record written again, are hashed again (the composite's 4.4, form A: D6).
  struct Piece {
    std::uint64_t id = 0;  // a node, kExactPiece | a node, or kRunPiece | a run
    std::uint32_t start = 0, size = 0;  // the piece's draws are its source's [start, start + size)
    bool operator==(const Piece&) const = default;
  };
  static constexpr std::uint64_t kRunPiece = std::uint64_t(1) << 63;
  static constexpr std::uint64_t kExactPiece = std::uint64_t(1) << 62;  // a node's exact draws (D19)
  static constexpr std::uint64_t kApartPiece = std::uint64_t(1) << 61;  // a node's in a flat layer that stands apart
  std::vector<Piece> pieces;
  std::size_t length = 0;  // the list's draws
  std::vector<ir::Hash> groups;
  // By group: its leaves (of four records, D18) when the group held a record written again when
  // it was last hashed, else empty. A group that holds a varying node's record keeps its 16 KiB of
  // leaves, so a record written again in place remakes its own leaf and not the group's 512;
  // other groups keep none (keeping every leaf would follow the list's length, D6).
  std::vector<std::vector<ir::Hash>> leaves;
  bool has_list = false;
};

/// What the worker's one scene's advances changed, by the advance they ran in (M3d: one scene
/// across a frame's shutter steps, so one of these whatever the step count). Every Kept compares
/// its records' made_at with it, so a record written at any earlier instant is kept exactly while
/// no step its records read ran in any advance since, whatever instants the scene went through.
struct Clock {
  std::uint64_t advance = 0;  // the scene's advances, counted (a step-free move counts none)
  /// By draw_slot: the last advance in which a step rewriting its records ran, and the last in which
  /// a step that moves it ran (Impl::moves_only); 0 for none. `moves`: some node of the package can
  /// move so, and a walk without it reads moved_at not at all.
  std::vector<std::uint64_t> changed_at, moved_at;
  bool moves = false;
  std::uint64_t above_at = 0;  // the advance of the last Opacity or Visible step on the view group or above
  std::vector<std::uint64_t> local_at;  // by owned place (D6): the advance in which a property step of the node last ran
  std::vector<std::uint64_t> content_at;  // by picture_slot: the advance in which the node's Content step last ran
  std::vector<ir::Hash> footage;  // by place in Impl::footage: the picture that the last frame showed
  std::vector<std::uint32_t> inlined;  // Writer::inline_ as it was last: a frame's steps say it together, so none of them stamps it
  std::vector<ir::Hash> identity;  // by geometry_slot: the geometry memo's key of the scene's current path, or zero
  /// By geometry_slot: the geometry step (its place in Impl::order, plus one) that the memo's gate last ran past, and
  /// the advance it ran in; 0 for none. Its path has no key while that step keeps running past the memo. Once the path
  /// holds (the step did not run in the scene's current advance) and is drawn again, the writer makes its key there
  /// (Writer::identity_of), so a held path keeps the narrowing and cut memos it had before the gate.
  std::vector<std::uint32_t> unkeyed_step;
  std::vector<std::uint64_t> unkeyed_at;
  // Each mover's place in the skeleton (OpenedScene::Impl::movers), from its rank and its order at the
  // scene's instant: placed again only when a step of theirs ran in an advance.
  struct Placed {
    std::uint32_t table = 0;  // the list it stands in, and the gap of it
    OpenedScene::Impl::Gap gap;
    double z = 0, rank = 0;
    bool dirty = true;
  };
  std::vector<Placed> movers;
};

/// The geometry memo's key of the step's path at instant t (worker.cpp), its live reads taken first by the caller.
ir::Hash geometry_key(const OpenedScene::Impl& o, const Scene& sc, const eval::EvalStep& step);

/// What the worker lends one frame's writer.
struct FrameContext {
  std::int64_t frame = 0;          // for a defect's message
  std::uint32_t steps = 0;
  Resident* resident = nullptr;    // the generation the frame reads (run()'s pin holds it)
  /// The worker's last of what frames share: D21's run per part of the 3D objects, D24's content per card. Empty: none.
  std::span<Standing<Shown3>> held3;
  std::span<Inside3> inside3;  // and its last of each with the camera in it
  std::span<Standing<CardContent>> held_cards;
  const Scene* resident_view = nullptr;  // the worker's ResidentView: how the writer reads the resident scene
  std::span<Kept* const> kept;     // per shutter step of the frame (one when the frame holds)
  std::span<KeptPicture> pictures;  // by picture_slot; empty: none kept
  Clock* clock = nullptr;          // the worker's scene's (null: nothing kept, as the oracle)
  /// The resources under path operations the worker's previous frame drew inline (sorted): the
  /// writer's guess for this frame, and on return this frame's set (Writer::run).
  std::vector<std::uint32_t>* inline_guess = nullptr;
  Memos* memos = nullptr;          // null: no memo
  WorkerCounts* counts = nullptr;
  Leaf4Hasher* leaves = nullptr;   // the worker's; null: the writer makes one per step
  /// D20: the worker's blocks (null: every record on the heap, as the oracle's), this frame's, taken when the first
  /// thing is written into it, and its serial. The worker holds the block of the serial before. With them, the
  /// worker's hasher of the paths written into it.
  FrameBlocks* blocks = nullptr;
  PathHasher* paths = nullptr;
  std::shared_ptr<FrameBlock> block;
  std::uint64_t block_serial = 0;
  bool check = false;              // the self-check: a memo hit is made again and compared
  /// The description's oracle (D4, D18): every record written from the frame's full evaluations,
  /// in the sort-everything paint order, with nothing kept, no memo and no resident record.
  bool oracle = false;
  bool time = false;  // WorkerOptions::time_steps: the range tests timed too
  bool stretch_bound = true;  // WorkerOptions::stretch_bound
  bool all_light = false;     // WorkerOptions::all_light
  /// Under the self-check: the full evaluation at each scene's instant, which every exact world made on
  /// demand is compared with bit for bit (D19); empty, each is evaluated when needed.
  std::span<const EvaluatedScene> full;
  LayerRule* layers = nullptr;  // layered() will be asked for
  StillCards* cards = nullptr;  // whose Card::still is said
  /// Frame `frame` of the scene that Footage `node` sees; null: it is refused. None: what shows a view is nothing's to draw.
  std::function<std::shared_ptr<const FrameDescription>(std::uint32_t node, std::int64_t frame)> view;
  eval::FrameLayers* stand = nullptr;  // how the scene's layers stand in this frame; null in a package without any
  /// The instant the frame's shutter opens: its start. Where something that the frame reads there (eval::read_at_opening)
  /// is another at the first step, `opening` gives the scene there, up to date in what those reads need, to be read before
  /// step 0 is asked for; null: the first step's scene serves.
  std::int64_t opens = 0;
  std::function<const Scene*()> opening;
  std::function<const Scene*()> shading;  // only for a single view between two poses
};

/// The groups as a step holds them.
std::vector<DrawGroup> listed(const std::vector<S::DrawGroup>& groups);

/// Moves the frame's scene to shutter step k's instant and returns it (M3d): the writer calls it for
/// k = 0, 1, ... in order, and reads a step's scene only until it asks for the next one, so the worker
/// can hold one scene across the frame's steps. Written into only by Impl::relative's framed
/// products, never the shared resident scene (D6).
using Stepper = std::function<const Scene*(std::size_t k)>;

/// Ink is drawn unlit: what light there is, and its look, shows on scene-referred draws, cards, densities and lines alone.
bool shows_light(const Scene3& s);
/// A lamp as a frame holds it, but for what stands in its own light.
Lamp lamp_of(const OpenedScene::Impl& o, eval::FrameLight::Lamp&& from);

class Writer {
 public:
  /// `steps`: the frame's evaluated shutter steps (one when the frame holds), each reached through
  /// `step`; `times`: every shutter step's instant.
  Writer(const OpenedScene::Impl& o, std::size_t steps, Stepper step, std::span<const std::int64_t> times,
         FrameContext& ctx);

  /// The frame's sections, or null where a draw reads a curve that is not resolved and cannot be
  /// drawn (`unresolved()`). `pin` is the description's one pin: what holds the opened scene and the generation
  /// ctx.resident (a worker's detail::ResidentHold; the opened scene alone for the oracle, which
  /// reads no generation).
  std::shared_ptr<FrameDescription> run(std::shared_ptr<const void> pin);
  /// run()'s frame `d` with its kept layers in place of their draws (layers.h), and what of its cards stands still; null
  /// where it has none of either.
  std::shared_ptr<const FrameDescription> layered(const std::shared_ptr<const FrameDescription>& d) const;
  /// Whether layered()'s overlay has a kept picture.
  bool keeps_overlay() const { return std::ranges::any_of(layered_, [](const auto& s) { return s != nullptr; }); }
  /// The curves a draw of run() read while they were incomplete, in the order the snapshot names
  /// them: each path read from the scene of its shutter step while it was the frame's (a held
  /// frame's one scene).
  const std::vector<eval::IncompleteDraw>& unresolved() const { return incomplete_; }
  /// Of the frame that run() gave: each draw of its 3D section, none in a scene without a light from all round; and where
  /// its space's origin is in the world.
  const std::vector<Drawn3>& drawn() const { return drawn_; }
  const std::array<double, 3>& origin() const { return origin_; }
  /// Whether every overlay draw's transform and scene map is finite (validate_snapshot's rule).
  bool overlay_finite() const { return finite_; }
  bool cards_finite() const { return cards_finite_; }  // the same of the draws on cards
  /// Whether every value of an effect is a finite number.
  bool effects_finite() const { return effects_finite_; }
  /// The name of a number of the scene's finish that is none at the frame's start, or nothing.
  const std::string& finish_fault() const { return finish_fault_; }
  /// What is wrong with the size of the camera's frame at the first step where something is (eval::frame_size_fault), or nothing.
  const std::string& frame_size_fault() const { return frame_size_fault_; }

 private:
  static constexpr std::size_t kResident = std::size_t(-1);  // a scene index: the resident scene
  static constexpr std::size_t kCard = std::size_t(-2);      // a card's content (no overlay scene)

  const eval::NodePrep& prep(std::uint32_t i) const { return e_.nodes[i]; }
  /// Node i of a scene the writer reads: the one accessor of every node it reads (worker.cpp has
  /// the other). A worker's scene owns the nodes that can vary and reads the rest from the
  /// resident scene (D6).
  static const EvaluatedNode& node(const Scene& sc, std::uint32_t i) { return sc.node(i); }
  /// Node i of a scene as the readers of D19's table read it: exact unless it is under a moving view
  /// group, not a read node, and read from a worker's or the resident scene (readers.h).
  NodeRef at(const Scene& sc, std::uint32_t i) const { return {sc.node(i), i, exact(i)}; }
  bool exact(std::uint32_t i) const { return ctx_.oracle || o_.inexact.empty() || !o_.inexact[i]; }
  /// Node i as `R` reads it: through at() (NodeRef), or as it is (ExactRef: a node whose three fields
  /// are its own).
  template <bool C>
  NodeRefOf<C> ref(const Scene& sc, std::uint32_t i) const {
    if constexpr (C)
      return at(sc, i);
    else
      return {sc.node(i), i};
  }
  /// Whether `sc` is the shared resident scene (whole), which the writer never writes.
  bool is_resident(const Scene& sc) const { return &sc == ctx_.resident_view; }
  eval::Mat4 relative(const eval::Mat4& m) const;
  /// What the frame's sections read at the step whose scene `sc` is: each Tier-1 draw's and card's
  /// transform, a kernel's parameters, the camera (run(); tier1() and view() make the sections).
  /// The box that the camera is in or not, of a closed surface (NodePrep::closed_in).
  eval::Bounds closed_in(const Scene& sc, std::uint32_t i) const {
    const Scene its = e_.seen_by(sc, i);
    return prep(i).closed_in(node(sc, i), its.time, its.reads);
  }
  void sections_at(const Scene& sc, std::size_t moment);
  void shade_at(const Scene& sc, std::size_t moment);
  /// `apart`: on a node that stands apart (FrameContext::stand), in place of all it holds.
  template <class Emit, class Apart>
  void paint(const Scene& sc, std::span<const std::uint32_t> siblings, Emit&& emit, Apart&& apart) const;
  bool stands_apart(std::uint32_t i) const { return ctx_.stand && ctx_.stand->apart(i); }
  /// Whether something may be fixed to the frame, and whether a draw of `entity` is: it may lie over the finish.
  bool fixes() const { return !e_.fixed_entity.empty() || (ctx_.stand && !e_.fixes_entity.empty()); }
  bool fixed(std::uint32_t entity) const { return ctx_.stand ? ctx_.stand->fixed(entity) : e_.fixed(entity); }
  /// Where each mover placed at this step goes (D6), in the order they are drawn: by segment and gap, then by key
  /// and node, as paint() sorts those side by side.
  struct Insert {
    std::uint32_t segment;
    OpenedScene::Impl::Gap gap;
    double z, rank;
    std::uint32_t node, mover;
  };
  std::vector<Insert> place_movers(const Scene& sc, std::size_t walk_epoch) const;
  /// A clipped curve's cut to the view, with its bounds and seams: within the frame from the last
  /// cut while what drawn_path reads holds; across frames from the worker's cut memo when the path's
  /// value is known (`identity`: source_identity's). Any other path's drawn_path. `map`, here and
  /// below: the draw's scene map (eval::draw_scene_map), which the clip's weld reads, so every reuse
  /// of a cut keys on it by its bits. Where `seams` is given, it is pointed at the cut's seams (an
  /// empty list for a path drawn as it is), valid while the cut is held and no other drawn_once of
  /// node i runs (cuts_ is node-based: a rehash moves no element).
  template <class R>
  std::shared_ptr<const eval::EvaluatedPath> drawn_once(const R& r, const curve::Affine& map,
                                                        eval::Bounds* bounds = nullptr,
                                                        const std::optional<ir::Hash>& identity = std::nullopt,
                                                        const std::vector<eval::CutSeam>** seams = nullptr);
  /// The value of node i's path in scene `k` as the memos key it (a constant path's, or the geometry
  /// memo's key of the step that made it), when known.
  std::optional<ir::Hash> source_identity(std::uint32_t i, std::size_t k) const;
  /// Geometry slot g's identity at step k (Clock::identity), made here for a path the gate left unkeyed that now holds
  /// (Clock::unkeyed_step); zero for one that has none.
  const ir::Hash& identity_of(std::int32_t g, std::size_t k) const;
  /// The draw's geometry: a resource by its hash, or a generated output (through the narrowing
  /// memo where the source's value is known, or the resident slot of a constant path).
  template <class R>
  std::optional<GeometryRef> geometry(const R& r, std::size_t k, const curve::Affine& map);
  template <class R>
  std::optional<GeometryRef> narrowed(const R& r, const ir::Hash& identity, bool clipped, const curve::Affine& map);
  /// C3 V7's A2: whether node i's plot, in view in scene `k` and below K5.d's switch, is placed
  /// apart from where the clip's weld took it. Its stroke's closing chords were kept off the frame
  /// through narrowed_transform(world) (eval::chord_stays_off); the consumers compose its step's
  /// header with its placement instead (compose.h composed_transform). True where the two differ in
  /// any bit and its cut, by `map`, holds a seam. `relative`: its view map (view_map). Its node is a
  /// clipped curve, a read node under the view group (D19, W4), so its world is exact.
  template <class R>
  bool weld_placed_apart(const R& r, std::size_t k, const Scene& sc, const eval::Mat4& relative,
                         const curve::Affine& map);
  template <class R>
  void lattice(const R& r, std::vector<Draw2>& out, const Scene* scene, std::size_t k);
  /// Realizer::draws: node i's draws from scene `k` of the frame (or the resident scene) into `out`,
  /// placed by its world; or a card's content's (`frame`: its transform in the card's frame).
  /// `plain` (D19, a node whose world is not exact): the plain form in view, which reads no world,
  /// with what decides it per step.
  /// `known` (an exact draw of a node with a plain form not decided per step): its record's range,
  /// within, and its width below the group, as the form holds them.
  /// `R`: NodeRef, or ExactRef (a node whose three fields are its own), which takes neither `plain`
  /// nor `known` and tests nothing of D19.
  template <class R>
  void draws(const R& r, std::int64_t time, std::vector<Draw2>& out, const Scene* scene, std::size_t k,
             const eval::Mat4* frame = nullptr, PlainForm* plain = nullptr, const PlainForm* known = nullptr);
  /// draws() but for a clip of which nothing is left.
  template <class R>
  void drawn_by(const R& r, std::int64_t time, std::vector<Draw2>& out, const Scene* scene, std::size_t k,
                const eval::Mat4* frame, PlainForm* plain, const PlainForm* known);
  /// D19's exact values on demand: node i's world transform and stroke scale in scene k, made by the
  /// evaluator's own fold from the view group's (below(), parent first; the stroke scale's left
  /// product), and the world bounds the transform step writes from them; each compared under the
  /// self-check with the full evaluation's bit for bit. `bounds`: make the world bounds too (the
  /// switch's test reads only the world).
  ExactValues exact_values(std::uint32_t i, std::size_t k, bool bounds);
  /// Under the self-check: node i in the full evaluation at scene k's instant (the frame's, else one
  /// evaluated here once a step); and the abort when an exact value made on demand differs from it.
  const EvaluatedNode& full_node(std::uint32_t i, std::size_t k);
  [[noreturn]] void exact_differs(std::uint32_t i, std::size_t k, const char* what) const;
  /// Under the self-check: a value an exact draw read from the plain form differs from the one made again.
  [[noreturn]] void known_differs(std::uint32_t i, std::size_t k, const char* what) const;
  /// D19: whether node i (its plain form `pf`, its world not exact) is not drawn at step k as its
  /// plain form says: decided per step, past K5.d's switch by its exact world, or under a header
  /// outside its range. `certified`: its stretch's bound already certified it. `made`: the exact
  /// values, when the decision made them (exact_draws then writes from them rather than fold again).
  bool exceptional(std::uint32_t i, std::size_t k, const PlainForm& pf, bool certified = false,
                   std::optional<ExactValues>* made = nullptr);
  /// Node i's draws at step k from its exact values (production's whole order), into the frame's block,
  /// read from the scene's own node with those values in place (NodeRef::x). `made`: the values
  /// exceptional() made; `pf`: its plain form, whose record range and width below the group (its
  /// own factors below the group, unchanged since it was made) the draw reads rather than make again.
  std::span<const Draw2> exact_draws(std::uint32_t i, std::size_t k, const PlainForm& pf,
                                     std::optional<ExactValues>* made = nullptr);
  /// D20: the frame's block, taken at first need; the geometry of a draw of scene k, in it (on the heap for a record
  /// that is no frame's); made_, moved into it; and an overlay step's order, copied there.
  FrameBlock& block();
  std::optional<GeometryRef> generated_at(std::size_t k, const S::InlinePathT& path);
  std::optional<GeometryRef> generated_at(std::size_t k, const eval::EvaluatedPath& path);
  std::span<const Draw2> into_block();
  std::span<const Draw2* const> order_in_block(const std::vector<const Draw2*>& list);
  /// Makes the hashes of the paths this step wrote into the block, all at once (path_hasher.h), and gives them to its
  /// draws. Until the walk's end neither has one, and nothing reads it: a kept record is an earlier step's.
  void hash_paths();
  /// Whether a kept record's memory is still there: its own, or in this frame's block or the last's.
  bool there(const Kept::Node& kn) const { return !kn.block || kn.block + 1 >= ctx_.block_serial; }
  /// made_ as `kn`'s record, in the frame's block.
  void written(Kept::Node& kn, bool cut);
  /// Moves a record this frame keeps, or takes from the step before, out of the last frame's block into memory of its
  /// own: where the step before (`before`) kept the same record, that one's.
  void keep(Kept::Node& kn, const Kept::Node* before);
  /// The plain form's q for node i (compare.h certifies_plain), from the locals below the group.
  template <class R>
  std::array<double, 4> switch_q(const R& r, const Scene& sc) const;
  /// Impl::relative of node i to the view group in `sc`, which keeps its products in sc.in_frame:
  /// the writer's one write into a scene. The resident scene is never written: its products were
  /// made at open.
  eval::Mat4 to_view_group(const Scene& sc, std::uint32_t i);
  /// The scene map of node i in scene k's scene: kept (Kept) where it holds, else to_view_group.
  eval::Mat4 view_map(const Scene& sc, std::uint32_t i, std::size_t k);
  /// Whether node i is drawn inline at this frame (another shutter step draws its resource cut).
  bool drawn_inline(std::uint32_t i) const;

  // The resident realizations (D7, D8): read from the frame's generation, made at first use.
  const NodeRecords& resident_records(std::uint32_t i);
  const ResidentOverlay& resident_overlay();
  const RunRecords& resident_run(std::uint32_t run);
  /// D19: a run's form, its nodes' plain forms inline, made without any record (published once, as the
  /// records are); a node's records are then realized when a step first draws it plain.
  const RunForm& resident_run_form(std::uint32_t run);
  /// D19: resident node i's plain form, made in `out` (into its run's form, or again by the self-check).
  void make_form(std::uint32_t i, PlainForm& out);
  bool inexact_resident(std::uint32_t i) const { return !o_.inexact.empty() && o_.inexact[i]; }
  template <class R>
  const ConstantGeometry& constant_geometry(const R& r);
  template <class T>
  const T& realize(Slot<T>& slot, std::unique_ptr<T> made, std::uint64_t draws, std::uint64_t paths);

  /// Tier 1 as the shutter opens: its own runs' draws and its cards, and which runs it shares with other frames. Their
  /// transforms per step are to come (sections_at), as is the light.
  void tier1_opening(const Scene& s0);
  /// Before the first step's sections, whenever the frame is written: what the steps give, empty; the shared runs, the
  /// origin and the exposure, from the first step's scene. tier1() makes the frame's runs and seals the cards once every
  /// step is taken.
  void tier1_first();
  std::shared_ptr<const Scene3> tier1();
  /// Hands the light of small solids that shine to soft balls in the air, by how small each is seen in the middle of the frame.
  void small_lamps();
  std::optional<Draw3> draw3d(const Scene& sc, std::uint32_t i, bool shared = false);
  std::shared_ptr<const ShaderCall> worn(std::uint32_t user, std::uint32_t shader, const PropertyAt& given, const Stated& stated, bool shared);
  /// Whether frames share part x of the 3D objects: nothing of it changes from this one's opening to its last step (D21).
  bool shares_run3(std::uint32_t x) const;
  /// That part as they share it; null where the frame writes it.
  const Standing<Shown3>* shared_run3(std::uint32_t x);
  /// The run of part x that this frame shows, once its steps are taken: `shown`'s, or where the camera is in draws of it
  /// that shut a space in, one with those drawn from both sides.
  std::shared_ptr<const Run3> seen_run3(std::uint32_t x, const Shown3& shown, std::shared_ptr<const Run3> run);
  /// What the k-th of Impl::card_roots shows, as frames share it (D24); null where this one writes it. Every frame reads it
  /// at its opening alone.
  const Standing<CardContent>* shared_card(const Scene& s0, std::size_t k);
  /// What of those that frames share stands from this one's opening to `t1`, `held` by this worker or got into it: `holds`
  /// gives the stretch of time, and `make` makes it where no worker has, or gives nothing where it is not one to share.
  /// Null: the frame writes its own.
  template <class T, class Holds, class Make>
  const Standing<T>* shared(Standing<T>& held, SharedStanding<T>& all, WorkerCounts::Shared& counts, std::int64_t t1, Holds&& holds, Make&& make);
  eval::Mat4 placed(const Scene& sc, std::uint32_t i) const;
  /// What lies painted on surface i as a frame opens, the lowest first, and where at a step (DrawMark::into).
  struct Marks3 {
    std::uint32_t node = 0, run = 0, draw = 0;
    std::vector<std::uint32_t> which;  // in eval's Impl::marks
    std::vector<DrawMark> marks;       // as many
    std::vector<std::uint32_t> rows;   // as many: of a mark that a Copies has once a row, which; kNone
  };
  Marks3 marks(const Scene& sc, std::uint32_t i);
  void lay_marks(const Scene& sc, Marks3& m);
  /// The rows of a Copies of marks at a step, for all that its marks lie on.
  const eval::RowColumns::Kept& mark_rows(const Scene& sc, std::uint32_t copies);
  /// The same with its places once each where they are one, on `d`; without those that lie wholly off it.
  void put_marks(const Scene& sc, Marks3&& m, Draw3& d) const;
  static std::shared_ptr<const SurfaceLayers> layers_over(const EvaluatedNode& n);
  Pose pose(const Scene& sc, std::uint32_t i) const;
  /// What a Copies' draws share: its rows worked out once for the frame, their looks at its instant alone.
  struct Rows3 {
    std::uint32_t node = 0;
    WorkingRows places;
    std::shared_ptr<const eval::RowWork> looks;
  };
  Rows3 rows3(const Scene& sc, std::uint32_t copies) const;
  /// The place in rows3_ of those that node i is copied for, put there at its first.
  std::uint32_t rows_over(const Scene& s0, std::uint32_t i);
  /// `rows`, of node i, a Copies or a Lines, at the scene's instant as that node sees it, each table where it then stands along its samples.
  void step(WorkingRows& rows, const Scene& sc, std::uint32_t i) const;
  /// The scene's instant as node `user` of a table's rows sees it, each table where it then stands along its samples.
  eval::RowTables::Instant rows_at(const Scene& sc, std::uint32_t user) const;
  /// Node i's transform in the space of `above`, one of its ancestors or itself: the locals between, never an inverse.
  eval::Mat4 below(const Scene& sc, std::uint32_t i, std::uint32_t above) const;
  bool sees_sky(const Scene&) const;  // whether the camera does, a picture
  std::shared_ptr<Copied> copied(std::uint32_t i, const Rows3& rows) const;  // without its places and matrices
  /// The kernel's parameters of node i at scene `sc`, appended to `out`.
  void kernel_slice(const Scene& sc, std::uint32_t i, std::vector<float>& params, std::vector<FrameTexture>& textures) const;
  std::shared_ptr<const StopList> kept_list(std::shared_ptr<const StopList> list);
  std::shared_ptr<const StopList> stops_of(const std::vector<eval::EvaluatedPaint::Stop>& from, S::Interpolation interpolation, bool premultiplied);
  template <class Paint>
  std::shared_ptr<const Rest> at_rest(const Paint& g, const std::array<double, 2>* q0);
  std::optional<Density> density(const Scene& s0, std::uint32_t i);
  std::optional<Lines> lines(const Scene& s0, std::uint32_t i);
  std::optional<Card> card(const Scene& s0, std::size_t k);  // of Impl::card_roots
  std::shared_ptr<const CardContent> card_content(const Scene& s0, std::uint32_t root);  // null: nothing of it shows
  std::shared_ptr<const View> view(const Scene3& scene3) const;
  /// The overlay of scene k in paint order: resident records by reference to the generation's
  /// slots, a varying node's by reference to its kept block. The walk with D19 (a frame with inexact
  /// nodes, carry_), its exceptions and plain forms per node and per run.
  std::shared_ptr<const OverlayStep> overlay_step(std::size_t k);
  /// The same walk for a frame with no inexact node: written apart from overlay_step, as it stood
  /// before D19 (every node read as it is, a run's records appended whole), so a package without a
  /// moving view group pays nothing of D19 per node, per run or per frame. Its description and hashes
  /// are overlay_step's on such a frame.
  std::shared_ptr<const OverlayStep> overlay_step_exact(std::size_t k);
  /// The groups of a step's draws at scene `sc` (eval groups.h), given its draws' groups or its list's pieces.
  std::vector<DrawGroup> groups_of(const eval::GroupRuns& runs, const Scene& sc) const;
  /// Who stands beside whom at `sc`, where the groups ask it: nobody in a scene without them.
  eval::Beside beside_in_groups(const Scene& sc) const;
  std::vector<DrawGroup> groups_of(std::span<const Kept::Piece> pieces, const Scene& sc) const;
  /// The oracle's overlay of scene k (FrameContext::oracle).
  std::shared_ptr<const OverlayStep> oracle_step(std::size_t k);
  /// layered_'s step k, from steps_'s.
  void layer(std::size_t k);
  /// Overlay step k (a held resident overlay's one step at k = 0), into steps_.
  void overlay_at(std::size_t k);
  /// The frame's overlay steps from steps_, collapsed to one where they are all equal.
  std::vector<std::shared_ptr<const OverlayStep>> overlay();
  /// Whether node i's kept records, under Kept::moved, still hold at scene k (D18): no property
  /// step on it or an ancestor below the view group, and no Opacity or Visible step on the group
  /// or above, since they were written; and K5.d's decision still the plain form (keeps_plain).
  bool still_holds(std::uint32_t i, const Clock& clock, const Kept::Node& kn, const Scene& sc);
  /// still_holds in a frame with no inexact node (overlay_step_exact): no plain form, and K5.d's
  /// test on the node's world as it is.
  bool still_holds_exact(std::uint32_t i, const Clock& clock, const Kept::Node& kn, const Scene& sc);
  /// Node i's record at step k (k > 0) when its own kept one does not hold: the step before's, in this
  /// frame (or the last that wrote it), where that one holds at this step's scene (M3d). Out of line:
  /// the walks call it only where they would write.
  [[gnu::noinline]] bool adopt(std::uint32_t i, std::size_t slot, std::size_t k, bool cut, Kept& kept,
                               Kept::Node& kn, const Scene& sc);
  /// Which way node i's draws place their points (D18), by structure: in view under the view
  /// group, own for a lattice in view, direct otherwise (a card's content included); a draw past
  /// K5.d's switch is written own by rebased_draws, not here.
  Place placement_of(std::uint32_t i, const Scene* scene) const;
  /// StrokeWidth times the StrokeScale of node i and its ancestors below the view group, root-down:
  /// a stroke in view's width without the group's factor.
  double width_below_group(const EvaluatedNode& n, std::uint32_t i, const Scene& sc) const;
  double scale_below_group(std::uint32_t i, const Scene& sc) const;  // the StrokeScale of it and of all above it there
  /// compare.h's range: the header's budget, tested once per scene (a step's, or the resident one),
  /// and a record's, on its own factors below the group, tested when it is written.
  detail::HeaderRange header_in_range(const Scene& sc);
  /// The record's halves: its transform's factors, and its width's.
  detail::HeaderRange record_in_range(std::uint32_t i, const Scene& sc) const;
  /// Scene k's overlay header (D18) for a step holding `draws`: the view group's world transform
  /// as a 2D affine and its inherited stroke scale; none without a view group, and none when no
  /// draw is in view, so a step the camera cannot change (HUD only, or everything culled) keys
  /// as it reads.
  std::optional<OverlayHeader> header(std::size_t k, std::span<const Draw2* const> draws);
  /// The same, given whether a draw is in view (aggregated from what the walk visits: D6).
  std::optional<OverlayHeader> header_of(std::size_t k, bool in_view) const;

  const OpenedScene::Impl& o_;
  const EvalImpl& e_;
  Stepper step_;
  /// Per shutter step: its scene while the step is the frame's (in a worker, one scene at every step).
  std::vector<const Scene*> scenes_;
  std::span<const std::int64_t> times_;
  FrameContext& ctx_;
  /// D19's choice for the frame, made once: whether a node's world may not be exact (a bit of
  /// OpenedScene::Impl::inexact set, outside the full evaluation). Without one the overlay is
  /// overlay_step_exact's walk.
  const bool carry_ = !ctx_.oracle && o_.any_inexact;
  std::array<double, 3> origin_{};
  std::vector<std::uint32_t> inline_;  // of e_.ops_on_resources, those some step draws cut: ascending
  /// Stamps the record of each Copies below which a node goes another way than when the frame before was written, or this one
  /// a first time: whichever of the nodes it is, the record is written again.
  void inline_moved();
  std::vector<std::pair<std::uint32_t, std::int64_t>> unresolved_;  // draws of an incomplete path, or of a picture with one
  std::vector<eval::IncompleteDraw> incomplete_;                    // what each reads (gather)
  std::vector<eval::IncompleteDraw>* content_loose_ = nullptr;      // where a picture's content is being made: its own
  bool direct_ = false;  // even a picture in a mask in a giver sees no WideLight
  // A receiver can see the same room on a different clock than its neighbour.
  std::map<std::pair<std::uint32_t, std::int64_t>, EvaluatedScene> room_views_;
  std::map<std::tuple<std::uint32_t, std::uint32_t, std::int64_t>, std::shared_ptr<const WideRoom>> rooms_;
  std::shared_ptr<const WideUse> wide_use(std::uint32_t id, std::uint32_t user, const Affine2d& place,
                                         const std::array<double, 4>& standing, const Scene& sc);
  bool covers_ = false;  // and it shades a form: a form in it is what it covers,
  bool black_ = false;   // and whatever covers is black, but where a lamp's light takes its colours
  // The frame's sections, taken step by step (run()).
  std::vector<std::shared_ptr<const OverlayStep>> steps_;
  std::vector<SeenLayer> world_;
  std::vector<Card> planes_;  // the layers on planes
  std::vector<std::shared_ptr<const OverlayStep>> world_kept_;  // the same of world_: by layer the kept content, or null
  std::vector<std::shared_ptr<const OverlayStep>> layered_;  // with FrameContext::layers, per step: the same with layers, or null
  std::size_t overlay_first_ = 0;  // incomplete_ before the overlay's first step
  bool overlay_held_ = false;      // a resident overlay with no header: one step
  std::shared_ptr<Scene3> scene3_;  // null while nothing 3D shows
  struct Run {                      // the frame's runs in order: one it shares, or its own, whose draws are
    std::int32_t part = -1;         // of one it shares, its part of the 3D objects
    std::shared_ptr<const Run3> shared{};  // null until tier1_first, and after it where nothing of the part shows
    BlockArray<Draw3> draws{};
    BlockArray<Hash> leaves{};
    const Shown3* shown = nullptr;  // of one it shares: the worker's Standing's
    bool shows() const { return shared || !draws.empty(); }
  };
  std::vector<Run> runs3_;
  std::vector<std::uint32_t> own3_;  // the nodes of the frame's own draws, run after run
  std::vector<Pose> poses3_;         // and their poses, step after step, each in that order
  std::vector<CutterPlace> exacts3_;  // where the scene has cutters: the same poses in binary64
  bool boxes_ = false;               // whether the scene has a light that asks for drawn_: one from all round, or a ball in a thing
  std::vector<eval::Bounds> boxes3_;  // where so: what holds each of own3_ in its own space over the steps so far
  std::vector<Drawn3> drawn_;
  struct Around3 {  // one of own3_ that shuts a space in, and whether the camera was in it at a step so far
    std::uint32_t own = 0;
    bool in = false;
  };
  std::vector<Around3> closed3_;
  std::vector<eval::Bounds> eyes3_;  // what the camera sees from at each step so far (eval/inside.h),
  eval::Bounds eye3_;                // and what holds them all
  struct Kernel3 {  // what an own draw that is a kernel is given, step after step
    std::uint32_t node = 0, run = 0, draw = 0;
    std::vector<float> params;
    std::vector<FrameTexture> textures;
  };
  std::vector<Kernel3> kernels3_;
  std::vector<Shading> shading3_;
  /// What rays' structure of one is refitted from (Shape::rest, bent_rest): a sample, or what its rig gives.
  struct Nearby {
    std::size_t sample = 0;
    std::shared_ptr<const std::vector<float>> bent;
  };
  Nearby nearby(const Scene& sc, std::uint32_t i) const;
  struct Shape3 {  // likewise of one whose points are data over time: where it stands along its samples
    std::uint32_t node = 0, run = 0, draw = 0;
    std::vector<double> along;
    std::vector<float> bend;  // and what its bend's leaves are
    std::vector<std::shared_ptr<const std::vector<float>>> bent;  // or, of one that a rig bends, by what
    Nearby rest;
    std::optional<eval::RowWorking> told;  // what its bend reads of its copies' rows
  };
  std::vector<Shape3> shapes3_;
  /// What the bend of node i reads of its copies' rows; none where they have one form together.
  std::optional<eval::RowWorking> told_by(std::uint32_t i) const;
  std::vector<Rows3> rows3_;  // of the frame's own draws, and of its lines
  struct Copied3 {
    static constexpr std::uint32_t kLines = 0xFFFFFFFFu;  // in place of a run: `draw` is of scene3_'s lines
    std::uint32_t node = 0, run = 0, draw = 0, rows = 0;  // rows: in rows3_
    std::vector<Mat4> below;
  };
  std::vector<Copied3> copied3_;
  std::vector<Marks3> marks3_;  // of the frame's own draws
  std::map<std::uint32_t, eval::RowColumns::Kept> mark_rows_;  // by the Copies
  struct Placed {  // a card's transform per step
    std::uint32_t node = 0;
    std::vector<Mat4> per_step;
    bool still = false;  // Card::still, with FrameContext::cards
  };
  std::vector<Placed> cards3_;  // parallel to scene3_'s cards
  std::vector<std::uint32_t> airs3_;  // the nodes of scene3_'s densities, whose poses are taken step by step
  struct Lines3 {
    std::uint32_t node = 0;
    WorkingRows places;
  };
  std::vector<Lines3> lines3_;  // parallel to scene3_'s lines
  bool cards_finite_ = true;
  std::vector<CameraStep> camera_steps_;
  std::vector<eval::Mat4> eyes_;  // the camera's own transforms, as many
  std::vector<Cutter> cutters3_;
  bool shows3_ = false;  // a 3D draw, a card, a density or lines
  float exposure_ = 0;
  Vec3 background_{};  // the first step's, as the exposure is
  std::vector<std::shared_ptr<const ShaderCall>> effects_;  // at the opening
  bool effects_finite_ = true;
  struct Sky3 {
    double reach;  // half the side of the box that shows the sky's picture, about the camera's place
    Vec3d at;
  };
  std::vector<Sky3> sky3_;  // by step, of a frame whose camera sees one
  std::optional<eval::FinishNumbers> finish_;  // at the opening
  bool finish_rests_ = false;                  // it changes nothing there, and is only what a caption lies over
  std::string finish_fault_, frame_size_fault_;
  struct Shown {  // at the opening too: a Footage node, and its picture there; of a view the frame of it, once something shows it
    std::uint32_t node = 0;
    Hash picture;
    std::int64_t frame = 0;
    std::shared_ptr<const ViewUse> view;
  };
  mutable std::vector<Shown> footage_;  // a view is described as something first shows it
  void describe_view(Shown& s) const;
  /// What the view of Footage node `node` shows at the opening.
  std::shared_ptr<const ViewUse> view_of(std::uint32_t node) const;
  /// Has what shows a Footage written again where the picture of this opening is not the last frame's.
  void footage_moved();
  /// The image that `g` paints with: of one that is footage the picture of the frame's opening, whatever the step.
  Shown shown(const eval::EvaluatedPaint& g) {
    for (Shown& s : footage_)
      if (s.node == g.footage) {
        if (prep(s.node).footage->view && !s.view) describe_view(s);
        return s;
      }
    return {eval::kNone, g.image, 0, {}};
  }
  std::optional<eval::LightSteps> light_;  // a frame that shows3_: its light, step by step
  std::vector<std::optional<EvaluatedScene>> own_full_;  // full_node's, by scene, when the frame lends none
  std::vector<std::uint32_t> chain_;  // exact_values' scratch: a node and its ancestors below the group
  mutable std::vector<std::uint32_t> below_chain_;  // width_below_group's scratch, the same
  bool finite_ = true;
  /// K5.d's cheap test (Realizer::keeps_plain): whether node i's draw at `transform` keeps the
  /// plain form before anything is looked up (the form; a resource's and a path's own bounds).
  template <class R>
  bool keeps_plain(const R& r, const eval::Mat4& transform) const;
  /// K5.d's re-based form (Realizer::rebased_draws, decide_rebase): true when node i's draws at
  /// `transform` are past the switch and written own into `out` (or culled, or empty); false for
  /// the plain form. `fill` and `stroke`: the alphas of the draws that show, as production gates
  /// them (stroke_shows on the width with the group's factor). `map`: the draw's scene map, and
  /// `relative` the view map it was narrowed from (view_map, made once by draws()), which the
  /// seams' decisions and a Written draw's scene map read.
  /// What a draw's light may be: in a layer of the world anything, in the overlay what it is there (Impl::overlay_light), and
  /// in a picture that a draw paints with, which holds no light above white, up to 1.
  enum class LightOf { World, Overlay, Picture };
  /// `light`: what the node's Brightness and all above it give.
  bool painted(Draw2& d, const EvaluatedNode& n, std::uint32_t i, S::PropertyId color, float alpha,
               const std::array<double, 2>* q0, double light, LightOf light_of = LightOf::Overlay);
  bool painted_by(Draw2& d, const eval::EvaluatedPaint& g, const EvaluatedNode& n, const std::array<double, 4>& own, std::uint32_t i, float alpha,
                  const std::array<double, 2>* q0);
  bool coloured(Draw2& d, const EvaluatedNode& n, std::uint32_t i, S::PropertyId color, float alpha,
                const std::array<double, 2>* q0, double light, LightOf light_of);
  std::shared_ptr<const ShaderCall> worn(const EvaluatedNode& n, const eval::NodePrep& p, std::uint32_t shader, const Stated& stated = {}) const;
  void edged(Draw2& d, const eval::EvaluatedEdge& from, const std::array<double, 2>* q0);
  /// painted() with a SoftPicture: `place` its use's, over the geometry as re-based; `sc`: the scene of the draw.
  void blurred(Draw2& d, std::uint32_t i, const eval::EvaluatedPaint& g, const Affine2d& place, const std::array<double, 4>& color,
               float alpha, const Scene& sc);
  /// `d`, the fill of a node of values `n`, into `out`: where it is a picture without a blur that its content's draws can stand
  /// for, those (pictures.h as_draws).
  void filled(Draw2&& d, const EvaluatedNode& n, std::vector<Draw2>& out) const;
  /// What the picture `g` is of, shows in `sc` (package.fbs SoftPicture, FormCaster), kept by the worker.
  std::shared_ptr<const PictureContent> content_of(const eval::EvaluatedPaint& g, const Scene& sc, KeptPicture* kept);
  KeptPicture* kept_picture(const eval::EvaluatedPaint& g) const;  // null: none is kept
  KeptPicture* kept_picture(std::uint32_t node) const;             // by the node whose Content step it goes by
  /// What the draws of unresolved_ from `from` on read that is not complete, of `sc`: each one's own path, or the curves
  /// of the pictures that paint it.
  void gather(std::size_t from, const Scene& sc);
  std::shared_ptr<const PictureContent> make_content(const eval::EvaluatedPaint& g, const Scene& sc, KeptPicture* kept);
  /// The last advance that changed something a picture follows (Clock::content_at), by the node whose Content step says so.
  std::uint64_t content_ran(std::uint32_t node) const;
  /// All that `source` holds, drawn in its own space into `out`; its groups.
  /// What goes down the tree to a node of a content: its place in the content's space, and what multiplies its alphas, its
  /// light and its stroke's width. `light_of`: where a light above 1 goes.
  struct Passed {
    eval::Mat4 place;
    double opacity = 1, light = 1, scale = 1;
    LightOf light_of = LightOf::Picture;
  };
  /// The draws of `source` and all below it into `out`, in paint order, on the nodes' own values: `drawn(i, passed, count)`
  /// after node i's. `beside`: who stands beside whom in `sc`.
  template <class Drawn>
  void content_walk(std::uint32_t source, const Passed& from, const Scene& sc, const eval::Beside& beside, KeptPicture* kept,
                    std::vector<Draw2>& out, Drawn&& drawn);
  /// What content_draws is told of the content that node i's draws are in.
  struct Content {
    bool source = false;    // the node is the source: its own mode is no part of its picture
    bool of_frame = false;  // the draws go into a frame's list: of a layer, or copies
    /// Whose copies they are drawn for. What each has its own of is left open: a colour white, an alpha 1.
    const eval::NodePrep::CopiesPrep* copies = nullptr;
  };
  /// Node i's draws in a content.
  void content_draws(std::uint32_t i, const Content& in, const Passed& from, const Scene& sc, KeptPicture* kept,
                     std::vector<Draw2>& out);
  std::span<const std::uint32_t> painted_below(std::uint32_t i) const {  // its children, but of a Copies, which draws them
    return prep(i).flat_copies() ? std::span<const std::uint32_t>() : std::span<const std::uint32_t>(prep(i).children);
  }
  // -- copies of 2D nodes (NodePrep::CopiesPrep::flat) --
  /// What fades the draws of a Copies: nothing where they show as one, whose picture has it.
  double drawn_opacity(std::uint32_t i, const EvaluatedNode& n) const { return prep(i).fades ? 1 : n.within; }
  /// A draw of what is copied, below its Copies: its place there, and what of it each copy has its own of.
  struct Shape {
    Draw2 draw;
    std::array<double, 9> place;  // x, y and z of the columns of its plane, and of its origin
    double opacity = 1, width = 0;
    std::uint32_t color = eval::kNone, alpha = eval::kNone;  // columns of CopiesPrep::rows
    std::uint32_t fades = 0, fades_end = 0;                  // into Shapes::fades
  };
  struct Shapes {
    std::vector<Shape> list;
    std::vector<std::uint32_t> fades;                                // columns, of one draw after another
    std::vector<std::pair<std::uint32_t, std::uint32_t>> of_child;   // the stretch of `list` that each child has
    std::vector<std::pair<std::uint32_t, std::uint32_t>> of_row;     // and that each row shows
    std::vector<Draw2> drawn;
  } shapes_;
  /// Where a Copies stands: what its copies' maps go through, and the scene's own where the draws are Place::Own.
  struct Stands {
    Place place = Place::Direct;
    eval::Mat4 map;
    std::optional<eval::Mat4> scene_map;
  };
  /// The draws of what Copies i copies into shapes_: `from`, what goes down to its children, `place` the identity.
  void shape(std::uint32_t i, const Passed& from, const Scene& sc, bool of_frame, KeptPicture* kept);
  /// The draws of its copies, by row, each copy's whole before the next's.
  void copies(std::uint32_t i, const Stands& at, const Passed& from, const Scene& sc, bool of_frame, KeptPicture* kept,
              std::vector<Draw2>& out);
  std::vector<Affine2d> copied_places_;  // of the draws that copies() wrote last with Place::Direct into a frame's content
  /// The draws of the flat layer `top`, which stands apart, at step k; `drawn` as content_walk's.
  template <class Drawn>
  void apart_draws(std::uint32_t top, std::size_t k, const Scene& sc, std::vector<Draw2>& out, Drawn&& drawn);
  /// The layers in the world, each with its content (FrameContext::stand); of step 0's scene, the frame's one instant.
  /// The draws of `source`'s content and its groups; of a card's under `stretch`, with its strokes widened.
  std::vector<DrawGroup> content_drawn(std::uint32_t source, const Scene& sc, KeptPicture* kept, std::vector<Draw2>& out,
                                       const std::optional<Affine2d>& stretch = std::nullopt, double width = 1,
                                       std::vector<std::uint32_t>* by = nullptr);  // by the draw, the node that it is of
  std::vector<SeenLayer> world_layers(const Scene& sc);
  std::shared_ptr<const OverlayStep> layer_content(std::uint32_t node, const Scene& sc);
  /// The layers on planes, which are the frame's cards, and the eye that sees them (camera_steps_).
  void plane_eyes();
  void plane_layers(const Scene& sc);
  /// A card more of planes_, unless it shows nothing.
  bool add_plane(const eval::FrameLayers::Plane& p, const CardLayer& layer, const Scene& sc);
  std::shared_ptr<const CardContent> card_layer(const eval::FrameLayers::Plane& p, const Scene& sc);
  const Scene* picture_scene_ = nullptr;  // the scene of the draws being written, which their pictures read
  std::map<ir::Hash, std::weak_ptr<const StopList>> stop_lists_;  // those of the draws written
  /// The drawings at rest that this frame's draws lie on, by the corners an instant gives them: many draws share one.
  std::map<const eval::EvaluatedPath*, std::pair<std::shared_ptr<const eval::EvaluatedPath>, std::shared_ptr<const Rest>>> rests_;
  template <class R>
  bool rebased_draws(const R& r, const eval::Mat4& transform, std::vector<Draw2>& out, std::size_t k,
                     std::optional<float> fill, std::optional<float> stroke, float width, float opacity,
                     const curve::Affine& map, const eval::Mat4& relative);
  struct Cut {  // drawn_once: a clipped curve's last cut in this frame, and what it was cut from
    // Held, not only compared: the frame's one scene drops a step's path when it moves to the next
    // instant, and a freed path's address may be a later one's.
    std::shared_ptr<const eval::EvaluatedPath> source;
    eval::Mat4 world{};
    eval::Bounds local_bounds;
    std::array<double, 2> half{};
    curve::Affine map;
    std::shared_ptr<const eval::EvaluatedPath> drawn;
    eval::Bounds bounds;  // the cut's (clip_curve's), which K5.d's decision reads
    std::vector<eval::CutSeam> seams;  // the cut's (clip_curve's), which K5.d's decision reads past the switch
  };
  std::unordered_map<std::uint32_t, Cut> cuts_;
  std::vector<std::pair<const Scene*, detail::HeaderRange>> header_range_;  // header_in_range's answers, by scene, this step
  std::vector<Draw2> made_;      // the draws of the node being written, before they go into the block
  struct {
    std::span<Draw2> draws;
    bool finite = true;
  } placed_;                     // those of a Copies, which copies() writes in the block at once where they were for made_
  std::vector<Draw2*> unhashed_;  // the step's draws in the block whose path is the block's (hash_paths)
  S::InlinePathT narrow_;        // generated_at's scratch
  bool form_only_ = false;       // draws() stops at the plain form (make_form)
  bool drew_by_range_ = false;   // the last draws() wrote a draw in view own at exceptional values
  bool step_header_ok_ = true;   // the step overlay_step writes: its header within its budget
  // K5.d's form, read once a frame as Realizer reads it (the tests alone change it).
  const eval::RebaseForm form_ = e_.rebase.form.load(std::memory_order_relaxed);
};

/// Whether every draw is certainly valid once composed (validate_snapshot's rules): a gradient's numbers finite and
/// its colours in [0, 1]; a direct or
/// own draw's transform and scene map finite; a draw in view's placement and width below the group
/// finite and at most 2^64 in magnitude, so that under a header within 2^60 (Writer::overlay) its
/// composed float32 values are finite. Where not, the frame's composed bytes are validated.
bool finite_draws(std::span<const Draw2> draws);

}  // namespace palladion::scene::detail
