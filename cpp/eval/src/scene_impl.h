// What a SceneEvaluator derives from its package at creation (scene.h), shared by
// evaluation (scene.cpp) and snapshot realization (frame_snapshot.cpp).
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <tuple>
#include <span>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "palladion/curve/path.h"
#include "palladion/eval/captures.h"
#include "palladion/eval/world_layers.h"
#include "palladion/eval/curve_clip.h"
#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_path.h"
#include "palladion/eval/linear_path.h"
#include "palladion/eval/lines.h"
#include "palladion/eval/mapped_path.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/fields.h"
#include "palladion/eval/glyph_nodes.h"
#include "palladion/eval/lattice_lines.h"
#include "palladion/eval/paint_order.h"
#include "palladion/eval/path_ops.h"
#include "palladion/eval/path_place.h"
#include "palladion/eval/plot.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/scales.h"
#include "palladion/eval/scene.h"
#include "palladion/eval/sent_light.h"
#include "palladion/eval/copies.h"
#include "palladion/eval/tables.h"
#include "palladion/eval/trail.h"
#include "form_ground.h"
#include "palladion/ir/footage.h"
#include "rigs.h"
#include "row_columns.h"

namespace palladion::eval {

namespace S = palladion::schema;

using Vec4 = std::array<double, 4>;

/// What each step of a node takes of the node's own properties (scene.cpp run_step): its transform's (with its
/// parent's world, and a Glyph's Choice, whose item's placement is in it), the linear part's among them, and its
/// paint's (with its parent's, and those of the nodes it may be ordered by: Ordered).
inline constexpr S::PropertyId kTransformProps[] = {S::PropertyId::Translation, S::PropertyId::Rotation,
                                                    S::PropertyId::Angle, S::PropertyId::Skew, S::PropertyId::Scale};
inline constexpr std::span<const S::PropertyId> kLinearProps = std::span(kTransformProps).subspan(1);
/// The properties that can change a node's points besides its Choice: with its world transform and its geometry's own
/// expressions, what a box read depends on.
inline constexpr S::PropertyId kGeometryProps[] = {S::PropertyId::TrimStart, S::PropertyId::TrimEnd,
                                                   S::PropertyId::DashOffset, S::PropertyId::Geometry, S::PropertyId::SampleTime};
inline constexpr S::PropertyId kPaintProps[] = {S::PropertyId::Visible, S::PropertyId::Opacity,
                                                S::PropertyId::StrokeScale, S::PropertyId::Brightness};

/// A Value read at an instant: a constant (also a time-independent expression,
/// evaluated once), or an expression of time.
struct ValueSource {
  Vec4 values{};
  std::shared_ptr<const Program> program;  // set when the value varies with time or reads
  std::shared_ptr<const RowTables> rows;   // where it reads rows of tables
  bool reads = false;                      // it reads another node (C3 AD6)
  bool time = false;  // it reads time, itself or through a read (facts_through_reads): it varies (K1.e)
};

/// What the evaluator makes once of a captured outline without its bake (outline_capture.h; captures.h Memo::Kind::Places,
/// Outline).
struct OutlineMemo {
  std::once_flag places_once, once;
  std::atomic<bool> made[2] = {false, false};
  std::array<double, 6> way{};  // the place in the plane it is made in (reads.h outline_place) at its start, SVG order
  struct End {
    std::array<double, 2> move{};
    std::vector<std::array<double, 6>> ways;  // its node's place there: one, or one for each of a Glyph's items
    std::array<double, 6> own{};  // of a drawing of the outline's own node: its place where `ways` are, in its parent
    std::vector<double> points;               // in Manim's layout, in the drawing node's coordinates
    std::vector<double> widths;               // the stroke's there, or none
    std::vector<std::uint32_t> pieces;
  } ends[2];
  std::vector<double> matrix;
  LinearMatrix path;  // its one term's columns are in `matrix`
  const ir::DiagnosticCode* refusal = nullptr;  // why there is none, and in words
  std::string why;
};

/// A node's base values by property: those it sets, and for any other the unset value, one table for every node (a node
/// sets a few of them, and a package holds tens of thousands of nodes).
class BaseValues {
 public:
  const ValueSource& operator[](std::size_t property) const {
    const std::uint8_t at = at_[property];
    return at ? set_[at - 1] : (*unset_)[property];
  }
  /// The value of `property`, to be written: its unset value when first asked for. Another property's reference does
  /// not outlive this, unless room was reserved.
  ValueSource& set(std::size_t property);
  bool states(std::size_t property) const { return at_[property] != 0; }
  void reserve(std::size_t n) { set_.reserve(n); }
  std::size_t bytes() const { return set_.capacity() * sizeof(ValueSource); }  // of heap

 private:
  using Unset = std::array<ValueSource, kPropertyCount>;
  static const Unset& unset();
  const Unset* unset_ = &unset();
  std::array<std::uint8_t, kPropertyCount> at_{};  // its place in set_, plus one; 0 where it is unset
  std::vector<ValueSource> set_;
};

/// What the evaluator computes once per clip, when first asked (captures.h): a
/// clip's start and end values where they read another node, and its captures.
/// Computing one never re-enters its flag: ClipGraph::check (captures.cpp) refuses
/// at creation, as EXPR_READ_CYCLE, computations that need one another.
struct ClipMemo {
  std::once_flag start_once, end_once, capture_once;
  std::atomic<bool> made[3] = {false, false, false};  // by Memo::Kind (Start, End, Capture): computed
  Vec4 start{}, end{};
  std::vector<double> captured;  // parallel to the clip's captured reads (ClipGraph::Clip)
  // A WarpClip: the geometry at its start (local units) and the node's transform
  // into its embedding then; its geometry after it.
  std::shared_ptr<const EvaluatedPath> warp_start, warp_end;
  Mat4 warp_frame{};
  std::int32_t warp_drawing = 0;  // the drawing it began on (reads.h drawings_of), of a node that chooses
  // A WarpClip whose map is fixed over the clip (ClipEval::warp_fixed): its one
  // realization, made from the captures alone (fixed_warp).
  std::once_flag fixed_once;
  std::shared_ptr<const EvaluatedPath> warp_fixed;
};

/// A node with entries (package.fbs Node.world), at its place in ClipGraph::layers.
struct LayerPrep {
  std::uint32_t node = 0;
  struct Entry {
    S::Stands stands = S::Stands::World;
    bool as_seen = false, blurred = false;
    std::array<double, 2> anchor{};
    std::int64_t moment = 0;  // the frame whose camera it is laid out for
    S::LayerPlane plane = S::LayerPlane::Upright;
    std::int32_t on = -1;  // its ground, a place in Impl::layers
    bool lies = false;     // on the ground's plane; else, with a ground, it stands on it
    /// Of a ground's, on a plane, after another: how it does not follow that one just at its moment, and so takes along
    /// nothing that lay there (check_layouts). Empty where it does.
    std::string apart;
  };
  std::vector<Entry> entries;
  bool ground = false;  // something lies on it
};
inline std::string distance_fault(double distance) {
  return "its distance is " + std::to_string(distance) + "; what stands in the world stands above 0 from the camera";
}
/// How an entry on a plane stands at an instant: the plane, whose it is, and the layout's coordinates to it, nothing where the
/// layout's eye was in it.
struct OnPlane {
  WorldPlane plane;
  std::uint32_t whose = 0;
  std::optional<Homography> place;
  std::vector<std::uint32_t> grounds;  // the entries in force of what it lies on, of what that lies on, and so on
};
/// What the evaluator computes once per entry, when first asked (captures.h): how it is laid out, and what its node's
/// Distance and the plane of the entry before it were just before.
struct LayoutMemo {
  std::once_flag laid_once, before_once;
  std::atomic<bool> made[2] = {false, false};  // Layout, Before
  LaidOut laid;
  double before = 0;
  std::optional<OnPlane> plane_before;  // of the entry before it, where that is on one
  std::string fault_before;             // why it is not there though it should be
  std::vector<std::uint32_t> grounds;   // of one that lies: as OnPlane has them
  std::optional<Homography> carried;    // of a ground: from the plane before to this one, each place to where it is seen
  std::string fault;  // why it is laid out nowhere, and `laid` is nothing; empty where it is
};

struct ClipEval;
/// The clips an evaluation leaves out (captures.h): none for a frame (state 3);
/// for a computation at `before`, the clips that start then, zero-length steps
/// included when `steps` is set (state 1), else those of positive length (state
/// 2); and the reading clip `self`.
struct Activation {
  std::int64_t before = std::numeric_limits<std::int64_t>::min();
  const ClipEval* self = nullptr;
  bool steps = false;
  /// The clips that give the values, and a layout's pose or travel, are those in force at this instant, whichever one is
  /// evaluated (ReadsAhead).
  std::optional<std::int64_t> as_of = std::nullopt;
  /// DomainState::opening; without it, of the scene's own time the start of the frame, and of another domain's the instant.
  std::optional<std::int64_t> opening = std::nullopt;
  bool leaves_out(const ClipEval& c) const;
};

/// A domain's instant as an activation, and the reverse.
inline Activation activation_of(const DomainState& d) { return {d.before, d.self, d.steps, d.as_of, d.opening}; }
inline DomainState state_of(std::int64_t t, const Activation& a) {
  DomainState out;
  out.time = t, out.opening = a.opening.value_or(t), out.before = a.before, out.self = a.self, out.steps = a.steps, out.as_of = a.as_of, out.made = true;
  return out;
}

struct ClipEval {
  std::int64_t start = 0, end = 0;  // Flicks, half-open
  bool absolute = true;
  bool released = false;  // Clip.release: absent from its end (ClipIndex)
  std::int32_t equal_step = -1;  // equal_steps.h: equal steps share an id (ClipIndex)
  S::ClipContent kind = S::ClipContent::NONE;
  // Tween
  bool from_current = false;
  ValueSource from, to;
  std::shared_ptr<const Program> rate;  // null: linear progress
  // ExprClip: Param 0 = clip-local seconds. ProgressClip: Param 0 = progress, then
  // the current value's components. WarpClip (its map): progress, x, y (C3 AD7, AD8).
  std::shared_ptr<const Program> expr;
  bool smooth_handles = false;  // WarpClip
  // WarpClip: its map reads neither its progress, time nor a live read, so it gives the
  // same points at every instant of the clip: realized once (fixed_warp).
  bool warp_fixed = false;
  // WarpClip: its map is (x, y), its two outputs the point's own parameters, without smoothing:
  // its points are the start path as it is, under the node's transform at any instant, whatever
  // that transform was at the clip's start (warp()). With smoothing the handles are recomputed
  // (curve/warp.h), so that is a warp.
  bool warp_identity = false;
  // Spring, StepClip (C3 AD13): the bake (a StepClip's read by sample_step).
  const S::BakedTrackData* baked = nullptr;
  // A StepClip in the step stage (EvaluatorOptions::step_stage): its samples so far, in
  // Impl::step_samples, and its step (`expr`: progress, the previous sample, elapsed seconds,
  // the frame period). Its start and end are then its memo's (Impl::step_value).
  std::int32_t store = -1;
  // Fixed for the evaluator: the start of a clip that starts from the current value,
  // and every clip's end value; or, when `memo` is set, the evaluator's to compute
  // (SceneEvaluator::Impl::start_of, end_of), with the clip's captures.
  Vec4 start_value{}, end_value{};
  bool reads = false;            // its own values read another node, live or captured
  bool starts_current = false;   // it starts from the current value (has a start)
  std::int32_t pred = -1;        // the clip that start is the end of, or -1 for the base
  std::shared_ptr<ClipMemo> memo;
  /// Its value does not change after a frame's first shutter step, up to the frame's last,
  /// wherever the frame lies in the clip: what the static path (K1.e, static_path.cpp)
  /// asks of a running clip, and no more. A ProgressClip that reads neither time, its
  /// progress nor its elapsed time (progress_clip_varies): it is constant. A StepClip of a
  /// discrete property (C3 AD13) or a held one (`copies`): it changes at every frame's start and nowhere else, and so
  /// holds from a frame's opening to its last shutter step, wherever the steps stand between (the preparer
  /// says so where it sets this). Every other running clip varies: a Tween, an ExprClip, a
  /// Spring's bake, a warp, a StepClip of any other property (mixed as a tween between its
  /// samples).
  bool holds = false;
  /// A StepClip that copies sample i over all of frame i, never mixing it with sample i + 1
  /// (bake.h step_copies): its sample_mode is Hold (the redraw floor's item 11), or its property
  /// is discrete. The clip's hold fact; such a clip `holds`.
  bool copies = false;
};

inline bool Activation::leaves_out(const ClipEval& c) const {
  return &c == self || (c.start == before && (steps || c.end > c.start));
}

struct TrackEval {
  std::uint32_t node = 0;
  S::PropertyId property = S::PropertyId::Translation;
  std::uint32_t components = 0;
  std::vector<ClipEval> clips;
  ClipIndex index;  // of `clips`
};

/// An ExprIR surface as a kernel resource (snapshot.fbs KernelGeometry).
struct KernelInfo {
  ir::Hash hash;
  std::array<std::uint32_t, 3> outputs{};  // x, y, z in the kernel's graph
  std::uint32_t value = kNone;             // there too, the number its colour follows (SurfaceValue::Formula, or of a bent one any)
  std::array<std::uint32_t, 3> rest{kNone, kNone, kNone};  // and where the point is at rest, of a bent one whose shader may ask
  /// The kernel's Time and Read leaves in node order: kTimeLeaf, kReadLeaf | the
  /// read's index in the scene (C3 AD6), kShareLeaf | a field's, or the output of `values` it is; in the kernel a
  /// Read's index is its place here.
  std::vector<std::uint32_t> leaves;
  /// What the surface reads of tables at one place for all of it, which its kernel has as Reads.
  std::shared_ptr<const Program> values;  // null where there is none
  using Field = KernelField;
  std::vector<Field> fields;
  /// The ShaderValue and SampledField nodes that the makers of its made fields are given.
  std::vector<std::uint32_t> given;
  std::uint32_t texture_count() const { return fields.empty() ? 0 : fields.back().first + fields.back().textures; }
  /// Whether a shader makes part of what it reads: no processor knows where its points are, only what holds them.
  bool made() const;
  std::uint32_t u_samples = 0, v_samples = 0;
  std::array<std::uint32_t, 2> patches{};  // of one that asks for triangles by the picture: the coarsest ones, along u and v
  bool wide_cells = false;                 // and whether for the faster form
  std::uint32_t folds = 0;         // fold_axes
  std::array<double, 4> domain{};  // u_min, u_max, v_min, v_max
};
inline constexpr std::uint32_t kTimeLeaf = 0xFFFFFFFFu;
inline constexpr std::uint32_t kReadLeaf = 0x80000000u;
/// The values of the kernel's leaves at the instant `time` with the scene's `reads` there.
/// And, asked for, the outputs of KernelInfo::values.
std::vector<double> leaf_values(const KernelInfo& k, std::int64_t time, std::span<const double> reads, std::vector<double>* tables = nullptr);
/// The points a parametric surface is drawn by, x, y and z of each: its formula over its grid, and `bend` of it, or null.
void surface_points(const Program& surface, const Program* bend, const KernelInfo& k, double seconds, std::span<const double> reads, std::vector<double>& out);

class FormulaTable;  // formulas.h

/// A node with time of its own and all below it (package.fbs Node.shown_frame, Node.own_time), but for what is in a domain
/// further in; [0] is the scene's own, whose time is a frame's.
struct TimeDomain {
  std::int32_t node = -1;     // that opens it
  std::uint32_t parent = 0;   // the domain around it, an earlier one
  std::shared_ptr<const Program> shown, own;  // null where the node has none
  std::vector<std::uint32_t> shown_reads, own_reads;
  // From the outermost domain around it to itself, the scene's left out; the place in that of the innermost with a `shown`,
  // or -1; and whether what its time is made of reads a node.
  std::vector<std::uint32_t> chain;
  std::int32_t held = -1;
  bool by_reads = false;
  bool at_opening = false;      // package.fbs Node.at_opening
  bool under_opening = false;   // that, or below one
  /// Per read, of those its nodes take: kHere where any scene in which this domain stands at the reader's time holds the
  /// value; else the outermost domain from which the read looks as it does from here. Empty where every one is kHere.
  std::vector<std::uint32_t> seen_from;
  /// Per read, of those its nodes take, whether something of it stands in a domain further in. A scene that such a one
  /// sees has that at the time it is seen at from in there, and not where this domain finds it. Empty where none does.
  std::vector<char> further_in;
  /// The reads its nodes take, ascending, where either is there: what DomainState::has_read is asked of.
  std::vector<std::uint32_t> takes;
};
inline constexpr std::uint32_t kHere = 0xFFFFFFFFu;

/// The definition that a fill, a stroke or a surface's map uses (package.fbs PaintUse), and whether it lies in the node's box.
struct PaintPrep {
  std::uint32_t node = 0;            // the definition
  bool soft = false, image = false, field = false;  // a SoftPicture, an ImagePaint, a FieldPaint; else a gradient
  bool shader = false;               // or a Shader, whose values are NodePrep::shader_values
  std::uint32_t source = 0;          // a SoftPicture's
  std::int32_t common = -1;          // the nearest node above both, or the user where it holds the source; -1 for none
  bool placed = false;               // it, its user, or a node above one of them, may be ordered by another
  bool tinted = false, inverse = false, pixelated = false;
  ir::Hash data;                     // an ImagePaint's; zero for one that shows a Footage
  std::uint32_t footage = 0xFFFFFFFFu;  // the node
  std::array<double, 2> size{};         // of the image or the view, as EvaluatedPaint has it
  std::vector<std::uint32_t> stops;  // its GradientStop nodes
  EvaluatedPaint::Field light;       // a FieldPaint's, but for its weights, offset and softness
  std::vector<std::uint32_t> sets;   // its FieldSet nodes, as `light` has them
  /// A FormLight of a FormPaint, with what of it no instant changes.
  struct LightPrep {
    std::uint32_t node = 0, lamp = 0;
    std::int32_t common = -1;  // the nearest node above the lamp and the user, or the one that holds the other; -1 for none
    bool apart = false;        // they lie on planes that may differ (reads.h lie_apart)
    std::vector<std::uint32_t> layers;  // the layers whose stands say how those lie, where they may
    std::vector<std::uint32_t> stops;
    EvaluatedPaint::FormLight light;
    double strength = 1, power = 1;
  };
  struct Sheet {
    std::uint32_t node = 0, from = 0, to = 0;
    std::int32_t common = -1;
    bool apart = false;
    std::vector<std::uint32_t> layers;  // as a LightPrep's
  };
  std::optional<Sheet> stands;
  /// What shades a FormPaint, but for its user.
  struct CasterPrep {
    std::uint32_t node = 0, form = 0xFFFFFFFFu;  // 0xFFFFFFFF: that of its fill as it is drawn
    std::shared_ptr<const std::vector<EvaluatedPaint::FormPiece>> pieces;  // of `form`
    double raise = 0;
    std::int32_t common = -1;  // the nearest node that is it or the user or above, and holds the other; -1 for none
    bool apart = false, placed = false;  // as a LightPrep's, and as below
    std::vector<std::uint32_t> layers;   // as a LightPrep's
    bool filled = false;                 // its fill's opacity counts
    bool lies = false;                   // on `ground`; a picture's, over each place
    std::shared_ptr<const PaintPrep> picture;  // in place of a form, a SoftPicture of `node`
    std::optional<Sheet> stands;
    std::vector<std::shared_ptr<const PaintPrep>> softer;
    bool shadow = false;
    double height = 0, far = 0;
    bool inverse = false;
    std::uint32_t lamp = 0xFFFFFFFFu;    // 0xFFFFFFFF: every one
  };
  std::vector<CasterPrep> casters;
  std::shared_ptr<const Ground> ground;  // where one of them lies on it
  std::uint32_t form = 0xFFFFFFFFu;  // a FormPaint's Form
  std::vector<LightPrep> lights;
  EvaluatedPaint::Form lit;          // its pieces and its strokes
  std::shared_ptr<const PaintPrep> base;  // what lies under its lights, where that is a paint
  bool radial = false, box = false, premultiplied = false;
  S::Spread spread = S::Spread::Pad;
  S::Interpolation interpolation = S::Interpolation::Encoded;
  std::array<double, 6> place{1, 0, 0, 1, 0, 0};
  S::Spread wrap_u = S::Spread::Pad, wrap_v = S::Spread::Pad;  // an ImagePaint's
  std::uint32_t rest = 0xFFFFFFFFu;  // the RestMesh it lies on, of one whose unit is Rest
  std::uint32_t seen_from = kHere;   // TimeDomain::seen_from, of all that it takes from elsewhere (each_taken)
  bool further_in = false;           // and TimeDomain::further_in
  EvaluatedPaint::Grain grain;       // a gradient's, but for its strength
  bool boxed() const { return box || !casters.empty(); }
};

/// A path's Edge, prepared, with what of it no instant changes.
struct EdgePrep {
  std::uint32_t node = 0;
  std::vector<std::uint32_t> places, stops;  // its EdgePlace nodes, and the GradientStops of its list
  EvaluatedEdge edge;
  std::uint32_t seen_from = kHere;  // as PaintPrep's, of the edge and of the nets its grain may lie on (each_edge_taken)
  bool further_in = false;
  /// Calls `f` with each node that its values are of, and the properties they are.
  template <class F>
  void each_value(F&& f) const {
    f(node, std::span<const S::PropertyId>(kEdgeProps));
    for (const std::uint32_t p : places) f(p, std::span<const S::PropertyId>(kEdgePlaceProps));
    for (const std::uint32_t s : stops) f(s, std::span<const S::PropertyId>(kStopProps));
  }
};

/// Puts `one` among `kept`, of which the `most` with the latest `used` stay.
template <class Kept>
typename std::vector<Kept>::iterator keep_latest(std::vector<Kept>& kept, std::size_t most, Kept one) {
  while (!kept.empty() && kept.size() >= most) kept.erase(std::ranges::min_element(kept, {}, &Kept::used));
  kept.push_back(std::move(one));
  return std::prev(kept.end());
}

/// What some curves read, over the few frames about one that asks: the same clips give it there and at that frame. So
/// it says of a frame nothing but what follows from the clips in force at it. A frame compiled alone, whose package has no
/// others, gets the same, and so does one that an edit of what comes before moves by a number of frames.
struct ReadsAhead {
  static constexpr std::int64_t kFrames = 8;
  /// At most kFrames frames, counted from when the clips in force there became the ones they are.
  struct Run {
    std::array<std::int64_t, 2> ends{};  // Flicks: as the run comes, and as it is over or one of its clips is about to end
    std::array<std::vector<double>, 2> values;  // of `reads`, at both
  };
  /// The clips in force, over the frames [from, to) in which they stay the ones they are.
  struct InForce {
    std::int64_t from = 0, to = std::numeric_limits<std::int64_t>::max();
    std::int64_t since = 0, until = std::numeric_limits<std::int64_t>::max();  // the latest to start or to hold; the first to end
    bool given = true;                 // the values come of properties and places alone, all at the curves' own time
    std::vector<std::uint32_t> steps;  // of `order`, that these wait for
    std::uint64_t used = 0;
  };
  struct Kept {
    std::uint64_t used = 0;
    std::shared_ptr<const Run> run;
  };
  std::vector<std::uint32_t> reads;  // Composition.reads, sorted
  std::uint32_t node = 0;            // one of the curves', in whose time (TimeDomain) frames and clips are meant
  std::mutex mutex;  // held while a run is made: the others with these reads wait for it
  std::uint64_t uses = 0;
  std::vector<InForce> in_force;
  std::vector<Kept> runs;
};

/// A path's source, prepared: a node's own, or one of its PathSwitch's alternates.
struct SourcePrep {
  // Geometry fixed for the evaluator, with its local bounds.
  NodeGeometry geometry;
  Bounds local_bounds;
  const S::PathData* path_data = nullptr;  // a PathResource's points, for box reads
  double widest = 1;                       // how much wider than its StrokeWidth its stroke gets (path_ops.h widest)
  const S::MeshData* mesh = nullptr;       // a mesh Surface's, for box reads
  // A ParametricCurve: sampled at evaluation, at the tolerance its world transform
  // gives (scene.cpp). One that does not vary with time keeps its samplings, one
  // per tolerance, in `samplings`.
  std::shared_ptr<const Program> curve;
  // What it reads of an instant and the curve at those values (Program::split): sampled from the values
  // alone, so an instant with the same ones has the same curve, whatever else its expressions reach.
  std::shared_ptr<const Program::Split> curve_split;
  bool curve_varies = false;
  bool curve_time = false;  // it reads time, itself or through a read (K1.e)
  const S::ParametricCurve* curve_source = nullptr;  // authored parameter range and open gaps
  struct Sampling {
    std::shared_ptr<const EvaluatedPath> path;
    /// Each vertex's parameter (plot.h sample_curve's `params`), for a curve whose trim is
    /// measured on its parameter (path_ops.h apply_curve_ops); null for any other.
    std::shared_ptr<const std::vector<double>> params;
    Bounds bounds;  // the path's, held with it: a frame does not rescan it
  };
  struct Samplings {
    std::mutex mutex;
    std::map<int, Sampling> by_exponent;  // tolerance 2^exponent
  };
  std::shared_ptr<Samplings> samplings;
  // One that varies keeps its latest sampling with the values it was sampled from: those its
  // expressions read of the instant (curve_split) and the tolerance exponent.
  // Those are all sample_curve reads: the world transform reaches it only through
  // the tolerance exponent (anything else of the world that sampling comes to read
  // goes in the key, or the curve takes no slot). An instant whose values are the
  // same bits takes it again; any other samples and replaces it. The slot holds the
  // sampling only: what run_geometry does with it after (warp, trim, dash,
  // bounds) runs at every use, and the snapshot cuts it to the view at every draw
  // (drawn_path), never here. A source keeps one entry; those of one formula, drawn by several
  // strokes, keep theirs together (Preparer::shared_curves), so that a frame samples it once. The lock covers the lookup and
  // the store, never the sampling, so instants on several threads sample in parallel;
  // with different values they may replace each other's entry (time only: each gets
  // its own values' sampling).
  struct TimedCuts;
  struct LastSampling {
    struct Kept {
      int exponent = 0;
      std::vector<double> values;  // the instant's
      std::shared_ptr<const TimedCuts> cuts;  // it is cut as, or none
      Sampling sampling;
      std::uint64_t used = 0;
    };
    std::mutex mutex;
    std::size_t sources = 1;  // that keep theirs here
    std::uint64_t uses = 0;
    std::vector<Kept> kept;
    const Kept& latest() const { return *std::ranges::max_element(kept, {}, &Kept::used); }
  };
  std::shared_ptr<LastSampling> last;
  /// Where a curve that moves is cut (plot.h cut_curve), once for a run of frames (ReadsAhead): for all that its
  /// expressions may read in it, as its two ends say. Impl::timed_cuts gives those of an instant; none while what the
  /// curve reads stands, so that a curve at rest has one path however long it rests. A path is then a function of what
  /// the curve reads at the instant and of `around`.
  struct TimedCuts {
    std::once_flag made;
    std::array<std::vector<double>, 2> ends;  // the values of curve_split->instant at both ends; 0 for one not taken there
    std::vector<Interval> around;
    std::optional<CurveCuts> cuts;  // none: each instant in it is cut for itself
  };
  struct TimedCurve {
    struct Kept {
      std::array<std::int64_t, 2> ends;  // the run's
      int exponent;
      std::uint64_t used;
      std::shared_ptr<TimedCuts> cuts;
    };
    std::shared_ptr<ReadsAhead> ahead;  // none: it reads nothing, the time apart
    /// The frames at which the time that it goes by sets it going or lets it rest (time_changes.h), ascending: as with the clips,
    /// its runs are counted from the last one.
    std::vector<std::int64_t> turns;
    bool chooses = false;               // curve_split->line's, by a value of the instant (Program::chooses)
    std::mutex mutex;
    std::uint64_t uses = 0;
    std::vector<Kept> kept;  // the Impl::runs_kept last used
  };
  std::shared_ptr<TimedCurve> timed_curve;  // none: it is no curve drawn in cubics (Preparer::timed_curves)
  // An ExprPath (expr_path.h): realized into `geometry` once when `per_instant` is
  // not set, else at each instant in run_geometry.
  ExprPathPrep expr_path;
  bool expr_path_time = false;  // its points read time, themselves or through a read (K1.e)
  // A LinearPath (linear_path.h): as an ExprPath, made into `geometry` once when `per_instant` is not set.
  LinearPathPrep linear;
  bool linear_time = false;  // its values read time, themselves or through a read (K1.e)
  // A MappedPath (mapped_path.h): likewise.
  MappedPathPrep mapped;
  bool mapped_time = false;
  bool captured = false;     // it is a captured outline (package.fbs OutlineCapture)
  bool plot = false;         // it is a ParametricCurve or a SampledCurve
  /// A captured one without its bake: its place in Impl::outlines, whose matrix the evaluator makes (outline_capture.h).
  std::int32_t outline = -1;
  /// With `ops` on a path resource (a Path2D's, a Glyph's outline): its points, which the
  /// operations cut. At an instant where they are the identity (draws_as_source) the node's
  /// geometry stays the resource, by its hash; elsewhere it is the cut path, inline. A frame
  /// draws the resource by hash only when every shutter step does (frame_snapshot.cpp,
  /// Impl::ops_on_resources).
  std::shared_ptr<const EvaluatedPath> ops_source;
  /// What an alternate's expressions read (Composition.reads), and whether they read time themselves (a Time leaf):
  /// what the node's step takes, and is keyed by, at an instant that draws it.
  std::vector<std::uint32_t> reads;
  bool own_time = false;
  /// What its fill and stroke are painted with; an alternate's, where it brings none of its own, are the path's.
  std::shared_ptr<const PaintPrep> fill_paint, stroke_paint;
  std::uint32_t grain_rest = 0xFFFFFFFFu;  // the RestMesh that the grain of its edge lies on

  /// How it is drawn: a Path2D's fill rule and stroke style (package.fbs Path2D), its alternate's look where that states
  /// one (PathLook), and its trim and dash (path_ops.h). Every other 2D draw strokes with the defaults.
  S::FillRule fill_rule = S::FillRule::NonZero;
  S::LineJoin join = S::LineJoin::Miter;
  S::LineCap cap = S::LineCap::Butt;
  double miter_limit = 4.0;
  PathOpsPrep ops;
  /// The miter limit as a writer writes it: read by a Miter join alone, its default otherwise (snapshot.fbs), so a limit no
  /// join reads changes no byte; one past float's range as float's largest, which bevels the same corners.
  float written_miter() const {
    return join == S::LineJoin::Miter ? float(std::min(miter_limit, double(std::numeric_limits<float>::max())))
                                      : S::StrokeT{}.miter_limit;
  }

  /// A frame may cut what it draws to the box about the view (NodePrep::clipped): a plot, but for a dashed one, whose dashes
  /// are laid along the whole curve and would slide on a clipped remainder as the view moves.
  bool clips() const { return plot && !ops.dash; }
  /// Its points are made anew at each instant.
  bool per_instant() const { return curve_varies || expr_path.per_instant || linear.per_instant || mapped.per_instant; }
  /// Its expressions read time, themselves or through a read (K1.e).
  bool timed() const { return (curve && curve_time) || expr_path_time || linear_time || mapped_time; }
};

struct NodePrep : SourcePrep {
  using PaintPrep = eval::PaintPrep;
  std::int32_t parent = -1;
  std::vector<std::uint32_t> children;  // in node order
  S::NodeKind kind = S::NodeKind::NONE;
  BaseValues base;
  std::array<std::int32_t, kPropertyCount> track{};             // index into tracks, or -1
  S::Embedding embedding = S::Embedding::Screen;                // resolved
  S::RadiometricDomain domain = S::RadiometricDomain::Inherit;  // resolved, or Inherit
  std::int32_t card = -1;  // the in-world card this 2D content lies on (its root node)
  std::int32_t copied = -1;  // the Copies above it, whose rows it is drawn for
  std::uint32_t child = 0;   // and which of that one's children it is or lies below
  /// What the Geometry step of who uses a table's rows follows: the rows, as another node's follows its shape (row_sources).
  struct RowsUse {
    std::vector<std::uint32_t> outputs;
    std::vector<std::uint32_t> tables;  // and where each of these stands along its samples: its SampleTime
    bool time = false;                  // the time itself is in what works the rows out
    std::uint32_t seen_from = kHere;    // as PaintPrep::seen_from, of where they stand
    bool further_in = false;
  };
  /// The same of a Copies or a Lines (package.fbs), whose rows the GPU works out: what it asks of them; its table is `table`'s of Impl::rows.
  struct RowsPrep : RowsUse {
    std::uint32_t table = kNone;
    std::shared_ptr<const RowAsk> places;  // at every step of a shutter
    std::shared_ptr<const RowAsk> looks;   // at the frame's instant; null for nothing
  };
  /// Of a Copies: the columns by which its rows are placed. Its looks are what the surfaces below it have by the row, one
  /// ask for all of them, whose k-th value wanted is look_of[k]: a surface's property, or the ShaderElement of a value of its
  /// shader.
  struct CopiesPrep : RowsPrep {
    std::vector<std::pair<std::uint32_t, S::PropertyId>> look_of;
    /// Of 2D nodes (copies.h flat_copies): its rows are worked out here and each copy's draws written one after another, so it
    /// has neither `places` nor `looks`, but `rows`, whose wanted columns these are (kNone for none), the row itself where one
    /// may be absent, and what a node below it has by the row. No frame paints what is below it but through it. One of solids
    /// has `rows` too, of where the copies stand, where something reads a box that holds them.
    bool flat = false;
    bool marks = false;  // of SurfaceMarks alone (copies.h mark_copies): it has `rows` too, and what each mark has by the row in `own`
    bool moves = false;  // where they are, how large and which show may change
    std::shared_ptr<const RowForms> forms;  // of copies that have forms of their own: those of all the surfaces below it that do
    bool thins = false;  // far ones may be fewer and larger
    std::shared_ptr<const RowColumns> rows;
    std::uint32_t place = kNone, turn = kNone, size = kNone, shown = kNone, which = kNone, itself = kNone;
    struct Own {
      std::uint32_t node;
      S::PropertyId property;
      std::uint32_t column;  // of `rows`
    };
    std::vector<Own> own;
    std::vector<std::uint32_t> columns;  // of either kind: every column of the table that it takes
    std::uint32_t own_column(std::uint32_t node, S::PropertyId property) const {
      for (const Own& o : own)
        if (o.node == node && o.property == property) return o.column;
      return kNone;
    }
  };
  std::shared_ptr<const CopiesPrep> copies;
  bool holds_mark = false;  // it is a SurfaceMark or above one: its PaintRank says which mark lies over which
  /// Of a Lines: what a row says (lines.h LineValue), by its place among the values of `places` or `looks`, kNone for
  /// nothing; and what the node says itself.
  struct SpaceLinesPrep : RowsPrep {
    const S::Lines* lines = nullptr;
    std::array<std::uint32_t, kLineValues> values = [] { std::array<std::uint32_t, kLineValues> v; v.fill(kNone); return v; }();
    std::array<double, 3> origin{};  // what its places are counted from in 32 bits
    std::uint32_t rows = 0;
    std::uint8_t color_width = 0;
    bool color_encoded = false;
    bool dots = false, closed = false, covers = true, in_space = false;
    S::LineCap cap = S::LineCap::Round;
    float most_smear = 0;
    S::LineGlow glow = S::LineGlow::None;
  };
  std::shared_ptr<const SpaceLinesPrep> space_lines;
  const RowsPrep* by_rows() const { return copies ? static_cast<const RowsPrep*>(copies.get()) : space_lines.get(); }
  /// A Footage (package.fbs): its file and the names of its pictures, or its view. `own_clock`: it states no SampleTime, and
  /// its slot's counts, or of a view the scene's, and the property is 0. `from` and `until`: the instants between which its slot's moves.
  struct FootagePrep {
    ir::FootageClip clip;
    const S::View* view = nullptr;
    std::array<double, 2> size{};
    bool own_clock = false;
    std::int64_t from = 0, until = 0;
    /// Of a view, the frame of its scene at `seconds`: the nearest, ties to the earlier, held within the scene.
    std::int64_t view_frame(double seconds, const FrameGrid& grid, std::int64_t duration) const;
  };
  std::shared_ptr<const FootagePrep> footage;
  /// Below the composition's view group (package.fbs Composition.view_group): its overlay
  /// draws carry Draw2D.scene_map, the product of the locals below the group (relative).
  bool in_view = false;
  bool beside = false;  // in a Space (package.fbs), so in no picture of this scene: a view that sees it has it as a plain Group
  std::uint32_t entity = 0;
  /// The node's layout key poses (package.fbs LayoutBox): frame and origin, by frame.
  std::vector<std::pair<std::int64_t, std::array<double, 2>>> layout;
  /// The node's travels between layout slots (package.fbs LayoutTravel), by start and
  /// disjoint in [start, until) (the validator's check_layout): over its frames each
  /// places the node in place of the box in force.
  struct Travel {
    std::int64_t start = 0, until = 0;    // frames
    std::int64_t t_start = 0, t_end = 0;  // Flicks of the start and of the span's pose (`end`)
    std::array<double, 2> from{}, to{};
    std::shared_ptr<const Program> rate;  // null: linear
    /// The origin at `t` (Flicks): from + (to - from) * rate(p), p from integer Flicks.
    std::array<double, 2> at(std::int64_t t) const;
  };
  std::vector<Travel> travels;
  /// The travel that places the node at frame `frame`, or null.
  const Travel* travel_at(std::int64_t frame) const;

  bool in_framed_box = false;  // under a box read in a frame (Read.frame): run_geometry's stretch
  bool clipped_curve = false;  // some instant may draw it cut to the box about the view (scene.cpp clips_curve; clipped())
  // A ParametricSurface: its kernel, and its points over (u, v) for its bounds.
  std::shared_ptr<const Program> surface;
  std::vector<std::uint32_t> surface_reads;  // the Read leaves its expressions reach, and its bend's; likewise the next two
  bool surface_varies = false;
  bool form_varies = false;  // but for the number that its colour follows
  bool surface_time = false;  // it reads time, itself or through a read (K1.e)
  KernelInfo kernel;
  /// Where the points of a surface of any source go (package.fbs Surface.bend), over the place where they are at rest; and the
  /// kernel of it alone where they are data over time. A formula's `kernel` has both.
  std::shared_ptr<const Program> bend;
  KernelInfo bend_kernel;
  /// Of one that is copied and whose bend reads the copy's row: which form each copy has, of this as of all that is copied with it. Its kernel
  /// has a Column for each of `form_uses`, which says what of `forms->values` that is, by its place there, and `bend` a parameter more for
  /// each, which lies in `form_values` for every row at every time.
  std::shared_ptr<const RowForms> forms;
  std::vector<RowForms::Use> form_uses;
  std::vector<Interval> form_values;
  std::shared_ptr<const KernelInfo> points_kernel;  // of its points without its colour, where a formula gives that too and nothing bends it
  /// A mesh whose points are given over time (package.fbs SampledMesh).
  struct ShapePrep {
    std::vector<ir::Hash> blocks;  // the blobs' SHA-256, sample after sample
    std::vector<Bounds> boxes;
    std::vector<std::array<double, 3>> fastest;  // ShapeSample.fastest of each
    struct Own {
      ir::Hash mesh;  // the blob's SHA-256
      std::uint32_t points = 0, triangles = 0;
    };
    std::vector<Own> own;          // of samples with faces of their own, whose `points`, `vertices` and `triangles` are the most of any
    std::int64_t step = 0;         // flicks
    bool carried = false;
    float uv_area = 0;             // SampledMesh.uv_area
    std::uint32_t points = 0, vertices = 0, triangles = 0;
    /// Where it stands so many seconds along its samples, counted in samples; at the first before it, and the last after it.
    double along(double seconds) const;
    /// The box round it there: between two samples as far between their boxes, and wider by what their speeds carry it past.
    Bounds box(double along) const;
    /// Of samples with faces of their own the one that is shown there: the nearest, the earlier of two as near.
    std::size_t nearest(double along) const { return std::size_t(std::ceil(along - .5)); }
  };
  std::shared_ptr<const ShapePrep> shape;
  std::shared_ptr<const RigPrep> rig;    // of a Rig
  std::shared_ptr<const SkinPrep> skin;  // of a surface that one bends
  std::uint32_t shape_value = kNone;  // which of its values its colour by value follows
  /// A Surface coloured by value (package.fbs ColorBy), its range found where the build found it.
  struct ColorByPrep {
    S::SurfaceValue value = S::SurfaceValue::Z;
    float low = 0, high = 0;
    std::vector<std::pair<float, std::array<float, 3>>> stops;  // place, sRGB-encoded colour
    S::Interpolation interpolation = S::Interpolation::OkLab;
    std::shared_ptr<const Program> formula;  // over (u, v), of SurfaceValue::Formula
    /// Its ColorScale, or none: `low` and `high` are then the scale's ScaleRange now, by NodePrep::shader_values.
    std::shared_ptr<const ColourScale> scale;
  };
  std::shared_ptr<const ColorByPrep> color_by;
  bool vertex_colors = false;  // its mesh has a colour at each vertex
  /// Of a surface: it lets light through where its shader or a copy's row says so, which no ray asks, so it throws no shadow.
  bool lets_through = false;
  struct ClearPrep {
    float ior = 1.5f, depth = 0;
    bool thin = false;
  };
  std::optional<ClearPrep> clear;  // a clear solid's (package.fbs ClearBody)
  /// Thin lines on a ParametricSurface (package.fbs SurfaceLines): how many, sRGB-encoded with straight alpha, frame units.
  struct LinesPrep {
    std::uint32_t u = 0, v = 0;
    std::array<float, 4> color{};
    float width = 0;
  };
  std::optional<LinesPrep> lines;
  bool coated = false;    // a mark that may have a coat lies on it
  bool overlaid = false;  // a Surface that states what lies over it or how its gloss is drawn out (Coat to SheenRoughness), or an image of it

  bool glyph = false;  // a Glyph node (glyph_nodes.h)
  std::vector<GlyphPrep> glyph_prep;  // per choice: [0] its own item, [k] alternates[k - 1]'s
  /// A node that chooses by its Choice: a Glyph that chooses (C3 AD9), one with alternates or whose
  /// Choice is set or tracked, or a redraw slot (`slot`). Its item at an instant is its Choice's
  /// (chosen()), each with what `geometry`, `local_bounds`, `path_data` and `ops_source` hold for a
  /// glyph that does not choose, which hold choice 0's.
  bool chooses = false;
  /// A redraw slot (C3's redraw floor; package.fbs PathChoice): a Path2D whose Choice k, 1 <= k <= n,
  /// draws alternates[k - 1], choice_items[k - 1], placed (path_place.h); any other value is the empty
  /// choice. Its own `geometry` is a PathResource with no hash and its `local_bounds` empty: each
  /// instant takes its item's (run_geometry).
  bool slot = false;
  /// A PathSwitch: its Choice k, 1 <= k <= n, draws alternates[k - 1] as if it were the node's own source (drawn()); 0 is
  /// the empty choice. Its own source is then empty.
  bool switches = false;
  std::vector<SourcePrep> alternates;  // a PathSwitch's; a Glyph's outlines, which its choices after its items draw
  /// An entry's local bounds, made once, at its first use (entry()): the PathData's at the identity
  /// place, as a PathResource node's are taken; else its placed points', as an evaluated path's are.
  /// Its placed path is the evaluator's PlacedMemo's, under a byte cap.
  struct Entry {
    std::once_flag once;
    Bounds local_bounds;
  };
  struct ChoiceItem {
    ir::Hash hash;  // its outline's; a slot's alternate's PathData's
    Bounds local_bounds;  // a glyph's (a slot's are its entry's)
    const S::PathData* path_data = nullptr;
    std::shared_ptr<const EvaluatedPath> ops_source;  // with `ops` on the resource
    // A slot's: its place, and whether that is the identity (path_place.h identity_place).
    Place place{};
    bool identity = true;
  };
  std::vector<ChoiceItem> choice_items;  // per choice, for a glyph that chooses; per alternate, for a slot
  /// A slot's entries, parallel to `choice_items` (shared: NodePrep moves, the flags do not).
  std::shared_ptr<Entry[]> entries;
  /// Slot item k's entry, its bounds made on first use (from `placed`, item k's placed path, where given).
  const Entry& entry(std::uint32_t k, const EvaluatedPath* placed = nullptr) const;

  /// A Glyph's number of items, and the one whose placement drawing k has: item k, choice 0's for its outlines
  /// (`glyph_prep`'s layout behind these two).
  std::size_t glyph_choices() const { return glyph_prep.size(); }
  const GlyphPrep& glyph_item(std::uint32_t k) const { return glyph_prep[k < glyph_prep.size() ? k : 0]; }
  /// The drawing at an instant whose evaluated node is `n` (reads.h drawings_of), or nothing at the empty choice: a
  /// glyph's choice k (glyph_nodes.h glyph_choice), its item k in `choice_items` and after those its outlines; a slot's
  /// item and a switch's alternate k - 1 for its Choice k (slot_choice); 0 for a node that does not choose.
  std::optional<std::uint32_t> chosen(const EvaluatedNode& n) const {
    if (!chooses) return 0;
    if (slot) return slot_choice(n[S::PropertyId::Choice][0], choice_items.size());
    if (switches) return slot_choice(n[S::PropertyId::Choice][0], alternates.size());
    return glyph_choice(n[S::PropertyId::Choice][0], glyph_choices() + alternates.size());
  }
  /// The Choice that picks drawing k.
  double choice_of(std::uint32_t k) const { return double(k) + !glyph; }
  /// The source drawn at that instant: a switch's alternate or a glyph's outline, else the node's own (a switch's own,
  /// which is empty, at the empty choice).
  const SourcePrep& drawn(const EvaluatedNode& n) const {
    if (alternates.empty()) return *this;
    const auto k = chosen(n);
    return k && *k >= glyph_choices() ? alternates[*k - glyph_choices()] : *this;
  }
  /// Whether that instant's drawing is cut to the box about the view (drawn_path): it is a plot, and no fill shows, which
  /// would close the outline and change with a cut. An outline that is on its way from a plot or to one is none.
  bool clipped(const EvaluatedNode& n) const {
    return clipped_curve && drawn(n).clips() && !fill_shows(n[S::PropertyId::FillOpacity][0]);
  }
  /// Whether some source it can draw is one that `f` holds of.
  template <class F>
  bool any_source(F&& f) const {
    return f(static_cast<const SourcePrep&>(*this)) || std::any_of(alternates.begin(), alternates.end(), f);
  }
  bool samples_curve() const {
    return any_source([](const SourcePrep& s) { return bool(s.curve); });
  }
  bool path_ops() const {
    return any_source([](const SourcePrep& s) { return s.ops.any; });
  }
  bool source_timed() const {
    return any_source([](const SourcePrep& s) { return s.timed(); }) || (skin && skin->rig->timed);
  }
  /// The points a box read or a capture takes of its path resource at that instant: none at the
  /// empty choice, nor for a slot's entry that is placed (its geometry is the placed path).
  const S::PathData* path_data_at(const EvaluatedNode& n) const {
    if (!chooses) return path_data;
    if (const SourcePrep& s = drawn(n); switches || &s != this) return s.path_data;
    const auto k = chosen(n);
    if (!k || (slot && !choice_items[*k].identity)) return nullptr;
    return choice_items[*k].path_data;
  }
  /// The resource's points its path operations cut at that instant (`ops_source`).
  const std::shared_ptr<const EvaluatedPath>& ops_source_at(const EvaluatedNode& n) const {
    static const std::shared_ptr<const EvaluatedPath> none;
    if (!chooses) return ops_source;
    if (const SourcePrep& s = drawn(n); switches || &s != this) return s.ops_source;
    const auto k = chosen(n);
    return k ? choice_items[*k].ops_source : none;
  }
  /// Its geometry step does not wait for its transform (ReadGraph::unplaced): the
  /// transform step places its bounds too, whichever of the two runs last.
  bool unplaced = false;
  /// A LatticeLines path (C3 V7, lattice_lines.h): its constants. Its geometry is the
  /// constant read path; the snapshot writer draws its lines for the view at each shutter
  /// step (frame_snapshot.cpp draws()).
  std::shared_ptr<const LatticeSpec> lattice;
  /// A StepTrail path (C3 V7, trail.h): its clips, polyline and bounds. Its geometry is a range
  /// of the polyline at each instant (run_geometry), its local bounds the whole polyline's.
  std::shared_ptr<const TrailPrep> trail;

  /// A Surface's images (package.fbs SurfaceMap), by kind.
  struct MapPrep {
    S::SurfaceMapKind kind = S::SurfaceMapKind::Color;
    std::shared_ptr<const PaintPrep> paint;
    std::uint8_t uv_set = 0;
    bool alpha = false;
    float strength = 1;
  };
  std::vector<MapPrep> maps;
  std::shared_ptr<const EdgePrep> edge;  // a path's
  float cut = 0;
  /// The Shader node of a Surface's material (package.fbs Surface.shader), and what this one or those a path paints with are
  /// given: the ShaderValue nodes of them and of those whose textures they read, and the SampledField nodes they read, ascending.
  /// And of a surface coloured by a scale the ColorScale.
  std::int32_t shader = -1;
  bool at_hit = false;  // ShaderValue of a surface or volume: asked at the instant it shades, not the opening
  std::vector<std::uint32_t> shader_values;
  std::size_t value_at(std::uint32_t node) const { return std::size_t(std::lower_bound(shader_values.begin(), shader_values.end(), node) - shader_values.begin()); }
  std::size_t scale_value = 0;  // where among them its ColorScale is, if it has one
  /// The Inside of its body, or -1, and that one's Shader node, or -1; what both are given is among `shader_values`. And how its own
  /// space lies in the body at rest, before RestSize: three rows of four (package.fbs Surface.at_rest).
  std::int32_t inside = -1, matter = -1;
  std::array<std::uint32_t, 3> inside_values{kNone, kNone, kNone};  // the Inside's own: its color, way and light
  std::array<double, 12> at_rest{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
  std::uint32_t shader_from = kHere;  // as PaintPrep::seen_from, of those values
  bool shader_further_in = false;
  /// The net that a RestMesh has at rest, in its package's resources; its corners now are its geometry's points.
  const S::RestPlaces* net = nullptr;
  /// What its fill or stroke takes from elsewhere in the scene, so that its Gradient step follows what it waits for (PictureWaits).
  bool paints_from_scene() const {
    return any_paint([](const PaintPrep& use) { return use.soft || use.form != 0xFFFFFFFFu || use.rest != 0xFFFFFFFFu; }) ||
           any_source([](const SourcePrep& s) { return s.grain_rest != 0xFFFFFFFFu; });
  }
  bool uses_paint() const {
    return !shader_values.empty() || shader >= 0 || inside >= 0 || edge || any_paint([](const PaintPrep&) { return true; });
  }
  /// Each of its own paints, and each that an alternate has in place of one; of a form's light, what lies under it and the pictures
  /// that shade it too.
  template <class F>
  void each_paint(F&& f) const {
    const auto of = [&](const PaintPrep& use) {
      f(use);
      if (use.base) f(*use.base);
      for (const PaintPrep::CasterPrep& c : use.casters) {
        if (c.picture) f(*c.picture);
        for (const auto& by : c.softer) f(*by);
      }
    };
    if (fill_paint) of(*fill_paint);
    if (stroke_paint) of(*stroke_paint);
    for (const SourcePrep& a : alternates) {
      if (a.fill_paint && a.fill_paint != fill_paint) of(*a.fill_paint);
      if (a.stroke_paint && a.stroke_paint != stroke_paint) of(*a.stroke_paint);
    }
    for (const MapPrep& m : maps) of(*m.paint);
  }
  template <class F>
  bool any_paint(F&& f) const {
    bool any = false;
    each_paint([&](const PaintPrep& use) { any = any || f(use); });
    return any;
  }
  /// Whether it takes a paint, its edge or its shader's values from a scene as its domain alone sees it (PaintPrep::seen_from).
  bool takes_outside() const {
    return shader_from != kHere || (edge && edge->seen_from != kHere) || any_paint([](const PaintPrep& use) { return use.seen_from != kHere; });
  }
  /// Of a node with time of its own, or below one: the steps of Impl::order, ascending, that its Gradient step waits for and
  /// has at its own time alone (PaintPrep::seen_from), whatever becomes of them in the scene.
  std::vector<std::uint32_t> apart;
  bool takes_apart(std::uint32_t step) const { return std::binary_search(apart.begin(), apart.end(), step); }
  /// Its alternates do not all paint alike, so what it paints with follows its Choice, as its geometry does.
  bool repaints() const {
    return std::any_of(alternates.begin(), alternates.end(), [&](const SourcePrep& a) { return a.fill_paint != fill_paint || a.stroke_paint != stroke_paint || a.grain_rest != grain_rest; });
  }
  /// A SoftPicture names it; it is a Source or lies under one, so no frame paints it; it is a path without a source,
  /// filled with a whole SoftPicture.
  bool pictured = false, sourced = false, whole = false;
  bool gives_light = false;  // a WideSurface needs both the original colour and the lit one
  bool layered = false;   // it has entries in Node.world (LayerPrep)
  bool in_layer = false;  // it or a node above it has
  bool stood_for = false;  // it lies under a point of light that is drawn as a density: never visible
  /// Whether a paint asks for the node's box: one that lies in it, or a form that is shaded only by what comes near, for which that of its
  /// control points will do.
  bool in_paint_box() const {
    return any_paint([](const PaintPrep& use) { return use.boxed() || use.shader; });
  }
  bool lies_in_box() const {
    return any_paint([](const PaintPrep& use) { return use.box || use.shader; });  // a shader is told of the box
  }
  S::BlendMode blend = S::BlendMode::Normal;
  const Ordered* ordered = nullptr;  // in Impl::ordered, for a node with an order_by
  /// The groups (package.fbs Node.part, isolate, blend, mask_kind; groups.h). `picture`: what the node and its subtree
  /// draw may show as one, by the node's structure and never by what varies; `isolate`: its draws then blend among
  /// themselves alone, at every instant, so a fade that reaches 1 changes nothing about what they meet. A node whose one
  /// draw blends, and nothing else, is no picture: its draw has the mode. `clip`, `mask`: its children of those parts.
  S::Part part = S::Part::Content;
  S::MaskKind mask_kind = S::MaskKind::Alpha;
  bool picture = false, isolate = false;
  /// A Group, or a Copies of 2D nodes, that isolates or has a blend mode: its Opacity, and what reaches it from above, fades
  /// its picture and not each draw of it.
  /// `mixes`: something under it, in no other group that isolates, blends in a mode that isolating it changes: any but
  /// Normal, and Plus, which covers nothing, so its light adds to what lies below the group as well.
  bool fades = false, mixes = false;
  std::int32_t clip = -1, mask = -1;
  S::BlendMode draw_blend() const { return picture ? S::BlendMode::Normal : blend; }

  bool sheet = false;  // a Surface that bounds nothing, whose two sides are told apart
  bool double_sided = false, closed = false;  // a Surface's; closed only where it is not double_sided (inside.h)
  Bounds closed_box;                          // of a closed one that is a side of something: round the whole; else empty
  bool body = false;                   // a Surface that bounds a body, or is the first of those that do together
  std::uint32_t body_with = kNone;     // of another of them, that first one
  std::vector<std::uint32_t> cut_by;   // the Cutters that act on the node, by itself and all above it, ascending
  S::CutterShape cutter = S::CutterShape::HalfSpace;
  std::vector<std::uint32_t> marks;    // of a Surface what lies painted on it: places in Impl::marks, ascending
  /// The box that the camera is in or not, of a closed one, `n`, at the time and with the reads that it sees.
  Bounds closed_in(const EvaluatedNode& n, std::int64_t time, std::span<const double> reads) const;
  S::Projection projection = S::Projection::Perspective;
  S::LightKind light = S::LightKind::Directional;
  bool casts_shadows = false;  // a Surface or a Light: package.fbs
  float lights_others = 1;     // a Surface
  float angular_size = 0, width = 0, height = 0;
  bool two_sided = false;
  bool parted = false;          // a Light that states its LightSpecular or LightDiffuse; a track may move them as well
  std::int32_t stands_in = -1;  // a Ball's, a node; or -1
  bool houses = false;          // some Ball stands in the node
  bool automatic = false;  // a Fill's
  struct SkyImage {
    ir::Hash image;
    bool seen = true;
    std::vector<std::array<double, 5>> caps;  // a unit direction, half an angle and a level
    struct Part {
      std::array<double, 3> to, light;  // the mean of a part's directions, and its radiance times its share of all of them
    };
    std::vector<Part> parts;  // the whole picture, its caps down to their levels (sky_parts)
  };
  std::shared_ptr<const SkyImage> sky_image;  // an Environment's
  struct {
    S::DensityKind kind = S::DensityKind::Ball;
    bool covers = false;
    float core = 0, height = 0;
    std::uint32_t divide = 1;  // of what a shader draws, the pixels to a line of sight along a side; and its box, if it has one
    bool boxed = false;
    std::array<float, 3> low{}, high{};
    /// Of a Cloud: the table whose rows are its balls, by which columns (cloud_columns), and what it is like all over.
    struct Cloud : RowsUse {
      std::uint32_t table = kNone;
      std::array<std::uint32_t, kCloudColumns> columns{};
      float heads = 0, edge = 0, thick = 0, ragged = 0;
      bool base = false;
      std::array<float, 2> wind{1, 0};
      std::array<float, 3> seed{};
    };
    std::shared_ptr<const Cloud> cloud;
  } density;  // a Density's
  const RowsUse* uses_rows() const {
    if (const RowsPrep* rows = by_rows()) return rows;
    return density.cloud.get();
  }

  /// It is drawn in the 3D scene, by itself and not as a card's content.
  bool in_space() const { return kind == S::NodeKind::Surface || kind == S::NodeKind::Density || kind == S::NodeKind::Lines; }
  bool draws_2d() const {
    return kind == S::NodeKind::Path2D || kind == S::NodeKind::Text || kind == S::NodeKind::Equation ||
           kind == S::NodeKind::Glyph;
  }
  bool flat_copies() const { return copies && copies->flat; }
  /// Whether the 2D paint order gives it draws of its own: a Copies of 2D nodes has those of all its copies.
  bool paints_2d() const { return draws_2d() || flat_copies(); }
};

/// Whether a node's Gradient step follows something that varies: its geometry where a use lies in its box, and the
/// properties of what it uses. `any(node, ids)`: whether one of these properties of that node does.
template <class Any>
bool gradient_follows(const NodePrep& p, bool geometry, Any&& any) {
  bool follows = geometry && p.repaints();
  p.each_paint([&](const NodePrep::PaintPrep& use) {
    follows = follows || ((use.boxed() || use.shader) && geometry);
    if (use.seen_from != kHere) return;  // at the user's own time alone, whatever becomes of it in the scene (own_time.h)
    follows = follows ||
              any(use.node, use.image || use.soft ? std::span<const S::PropertyId>(kImageProps) : std::span<const S::PropertyId>(kGradientProps)) ||
              (use.field && any(use.node, std::span<const S::PropertyId>(kFieldProps))) ||
              (use.footage != 0xFFFFFFFFu && any(use.footage, std::span<const S::PropertyId>(kFootageProps)));
    for (std::uint32_t s : use.stops) follows = follows || any(s, std::span<const S::PropertyId>(kStopProps));
    for (std::uint32_t s : use.sets) follows = follows || any(s, std::span<const S::PropertyId>(kSetProps));
  });
  if (p.shader_from == kHere)
    for (std::uint32_t v : p.shader_values) follows = follows || any(v, std::span<const S::PropertyId>(kShaderProps));
  if (p.edge && p.edge->seen_from == kHere)
    p.edge->each_value([&](std::uint32_t n, std::span<const S::PropertyId> ids) { follows = follows || any(n, ids); });
  return follows;
}

/// What `use`, a paint of node `user`, takes from elsewhere in the scene at its user's time, part by part: `values(node, ids)`
/// of these properties of a node, `points(node)` of its geometry, and `place(node)` of its place in its parent's coordinates,
/// a layout pose's or a travel's too. Of a SoftPicture its own alone: what it shows is drawn as that stands in the frame.
template <class Values, class Points, class Place>
void each_taken(const std::vector<NodePrep>& nodes, std::uint32_t user, const PaintPrep& use, Values&& values, Points&& points,
                Place&& place) {
  using Ids = std::span<const S::PropertyId>;
  if (use.shader) return;  // it takes its values, which are NodePrep::shader_values
  if (use.rest != 0xFFFFFFFFu) points(use.rest);
  for (const std::uint32_t s : use.stops) values(s, Ids(kStopProps));
  if (use.form != 0xFFFFFFFFu) {
    const auto lies = [&](std::uint32_t n, const auto& prep) {  // reads.cpp
      constexpr S::PropertyId stands[] = {S::PropertyId::WorldChoice, S::PropertyId::Distance, S::PropertyId::PlaneTurn};
      const bool sheets = nodes[user].card != nodes[n].card;  // each up to its own (sheets_of)
      for (const std::uint32_t from : {user, n})
        for (std::int32_t m = std::int32_t(from), to = sheets ? nodes[from].card : prep.apart ? -1 : prep.common; m != to; m = nodes[std::size_t(m)].parent) place(std::uint32_t(m));
      if (sheets) return;
      for (const std::uint32_t l : prep.layers) values(l, Ids(stands));
    };
    const auto sheet = [&](const PaintPrep::Sheet& s) {
      points(s.node);
      lies(s.node, s);
    };
    if (use.stands) sheet(*use.stands);
    values(use.node, Ids(kFormPaintProps)), values(use.form, Ids(kFormProps)), points(use.form);
    for (const PaintPrep::LightPrep& l : use.lights) {
      values(l.node, Ids(kLightProps)), values(l.lamp, Ids(kLampProps));
      for (const std::uint32_t s : l.stops) values(s, Ids(kStopProps));
      constexpr S::PropertyId direction[] = {S::PropertyId::Translation};
      if (l.light.far) values(l.lamp, Ids(direction));  // wherever it stands (reads.cpp)
      lies(l.lamp, l);
    }
    for (const PaintPrep::CasterPrep& c : use.casters) {
      constexpr S::PropertyId fades[] = {S::PropertyId::Opacity, S::PropertyId::Visible, S::PropertyId::LayerOpacity, S::PropertyId::Brightness};
      constexpr S::PropertyId choice[] = {S::PropertyId::Choice}, fill[] = {S::PropertyId::FillOpacity};
      lies(c.node, c);
      if (c.common == std::int32_t(c.node)) place(c.node);
      for (std::int32_t m = std::int32_t(c.node); m != c.common && !c.placed; m = nodes[std::size_t(m)].parent) values(std::uint32_t(m), Ids(fades));
      values(c.node, Ids(choice));
      if (c.stands) sheet(*c.stands);
      if (c.picture) {
        each_taken(nodes, user, *c.picture, values, points, place);
        for (const auto& by : c.softer) each_taken(nodes, user, *by, values, points, place);
        continue;
      }
      if (c.filled) values(c.node, Ids(fill));
      if (c.lies) points(use.ground->form);
      if (c.pieces) points(c.form);
      else nodes[c.node].any_source([&](const SourcePrep& s) {
        if (s.fill_paint && s.fill_paint->form != 0xFFFFFFFFu) points(s.fill_paint->form);
        return false;
      });
    }
    if (use.base) each_taken(nodes, user, *use.base, values, points, place);
    return;
  }
  values(use.node, use.image || use.soft ? Ids(kImageProps) : use.field ? Ids(kFieldProps) : Ids(kGradientProps));
  if (use.soft) values(use.node, Ids(kBlurProps));
  if (use.footage != 0xFFFFFFFFu) values(use.footage, Ids(kFootageProps));
  for (const std::uint32_t s : use.sets) values(s, Ids(kSetProps));
}
/// The same of the edge of a path: `values` of the nodes it is made of, and `points` of the nets that its grain may lie on.
template <class Values, class Points>
void each_edge_taken(const NodePrep& path, Values&& values, Points&& points) {
  path.edge->each_value(values);
  path.any_source([&](const SourcePrep& s) {
    if (s.grain_rest != 0xFFFFFFFFu) points(s.grain_rest);
    return false;
  });
}

/// Whether where `o`'s node stands lets it show: every node its picks lead to, one after the other, under parents that
/// do. `at(i)` is node i's EvaluatedNode, its Order and its parent's paint in it. The picks make no circle
/// (validate.cpp check_orders).
template <class NodeAt>
bool place_shows(const std::vector<NodePrep>& nodes, const Ordered& o, const NodeAt& at) {
  for (const Ordered* x = &o; x;) {
    const Ordered::Entry* e = x->at(at(x->node)[S::PropertyId::Order][0]);
    if (!e) return true;
    const NodePrep& by = nodes[e->node];
    if (by.parent >= 0 && !at(std::uint32_t(by.parent)).visible) return false;
    x = by.ordered;
  }
  return true;
}

/// The node whose Opacity reaches node i: its parent, but for a mask or a clip (package.fbs Part).
inline std::int32_t faded_by(const std::vector<NodePrep>& nodes, std::uint32_t i) {
  return takes_room(nodes[i].part) ? nodes[i].parent : -1;
}
/// EvaluatedNode::within of `o`'s node where it stands beside another: what fades that one's pictures fades it there.
/// `at` as place_shows takes it, with the Opacity of every node above the node.
template <class NodeAt>
double within_place(const std::vector<NodePrep>& nodes, const Ordered& o, const NodeAt& at) {
  const auto host = [&](std::uint32_t i) -> std::optional<std::uint32_t> {
    const Ordered* x = nodes[i].ordered;
    const Ordered::Entry* e = x ? x->at(at(i)[S::PropertyId::Order][0]) : nullptr;
    return e ? std::optional(e->node) : std::nullopt;
  };
  const auto fades = [&](std::uint32_t i) { return nodes[i].fades; };
  const auto above = [&](std::uint32_t i) { return faded_by(nodes, i); };
  std::vector<std::uint32_t> around;
  opacities_around(o.node, [&](std::uint32_t i) { return nodes[i].parent; }, host, fades, above, around);
  return opacity_apart(o.node, around, true, fades, above, [&](std::uint32_t i) { return at(i)[S::PropertyId::Opacity][0]; });
}

/// Whether that follows something that varies: `order(node)`, the node's Order; `shows(node)`, of its paint step, whether
/// it is visible.
template <class OrderVaries, class ShowsVaries>
bool place_follows(const std::vector<NodePrep>& nodes, const Ordered& o, OrderVaries&& order, ShowsVaries&& shows) {
  if (order(o.node)) return true;
  for (std::uint32_t by : o.reach) {
    if (nodes[by].ordered && order(by)) return true;
    if (nodes[by].parent >= 0 && shows(std::uint32_t(nodes[by].parent))) return true;
  }
  return false;
}

/// What a Content step, or a Gradient step whose node paints with a SoftPicture, a FormPaint or at rest, waits for: the steps (places in
/// Impl::order), and the nodes whose place a layout pose or a travel may move, which no step holds.
struct PictureWaits {
  std::vector<std::uint32_t> steps, placed;
};

/// The scene the step functions run in (run_step, run_geometry, both take_reads, relative,
/// base_value, subtree_box, and track_value, take_in_force and warp_at, which pass it on): a
/// whole EvaluatedScene, or one that owns a subset of the nodes over a shared, read-only base
/// (C12 N1's worker, whose state follows the nodes that can vary). It has no `nodes`: a step
/// reads node i through node(i) and writes it through write(i), so a step function that indexes
/// a node any other way does not compile.
class StepScene {
 public:
  /// A whole scene, every node its own. Implicit: a caller holding an EvaluatedScene passes it.
  StepScene(EvaluatedScene& whole)  // NOLINT(google-explicit-constructor)
      : state(whole), reader(whole.domain), time(whole.time), reads(whole.reads), has_read(whole.has_read),
        in_frame(whole.in_frame), own_(whole.nodes.data()) {}
  /// A subset: node i is `owned.nodes[place[i]]` where place[i] >= 0, else base[i], read-only.
  /// Each owned node starts as a copy of its base node; `owned`'s time, reads, has_read and
  /// in_frame are this scene's own, as a whole scene's. `base` (the resident scene's nodes) and
  /// `place` are shared between scenes and outlive this one.
  StepScene(EvaluatedScene& owned, std::span<const EvaluatedNode> base, std::span<const std::int32_t> place)
      : StepScene(owned) {
    if (base.size() != place.size()) mismatch(base.size(), place.size());
    base_ = base.data();
    place_ = place.data();
  }

  const EvaluatedNode& node(std::uint32_t i) const {
    if (!place_) return own_[i];
    const std::int32_t k = place_[i];
    return k >= 0 ? own_[k] : base_[i];
  }
  /// Node i to write: aborts, in every build, when the scene does not own it.
  EvaluatedNode& write(std::uint32_t i) const {
    if (!place_) return own_[i];
    const std::int32_t k = place_[i];
    if (k < 0) outside(i);
    return own_[k];
  }

  /// The same scene as the steps of a node of domain `d` take it (Impl::seen_by): `time` is that domain's, which has been
  /// worked out, and `reads` those that its nodes take.
  StepScene seen_from(std::uint32_t d) const { return StepScene(*this, d); }
  /// The scene, of which only its own nodes are in `nodes`.
  EvaluatedScene& state;
  std::uint32_t reader;  // the domain as whose nodes take it this is

  std::int64_t& time;  // Flicks
  std::vector<double>& reads;
  std::vector<char>& has_read;
  std::unordered_map<std::uint64_t, Mat4>& in_frame;

 private:
  StepScene(const StepScene& s, std::uint32_t d)
      : state(s.state), reader(d), time(d == s.state.domain ? s.state.time : s.state.domains[d].time),
        reads(own_reads(s.state, d) ? s.state.domains[d].reads : s.state.reads),
        has_read(own_reads(s.state, d) ? s.state.domains[d].has_read : s.state.has_read), in_frame(s.in_frame),
        own_(s.own_), base_(s.base_), place_(s.place_) {}
  static bool own_reads(const EvaluatedScene& s, std::uint32_t d) { return d != s.domain && !s.domains[d].reads.empty(); }
  [[noreturn]] static void outside(std::uint32_t i);
  [[noreturn]] static void mismatch(std::size_t base, std::size_t place);
  EvaluatedNode* own_;
  const EvaluatedNode* base_ = nullptr;
  const std::int32_t* place_ = nullptr;  // null for a whole scene
};

/// A frame's shutter steps on the static path (static_path.cpp evaluate_steps): step 0's whole
/// scene and, at each later step, a scene that owns only the nodes of the steps that ran again
/// (`place`), every other node read from step 0's, whose values it holds bit for bit there. With
/// `place` empty every scene is whole: one scene (a held frame), or a scene per step evaluated
/// in full (the reference path).
struct FrameSteps {
  /// One per step evaluated: [0] whole; a later one's `nodes` its owned nodes alone, in `place`'s
  /// order, and its time, reads, has_read and in_frame its own.
  std::vector<EvaluatedScene> scenes;
  std::vector<std::int32_t> place;    // node -> its index in a later scene's `nodes`, else -1
  std::vector<std::uint32_t> rerun;   // the steps of `order` each later step ran again (varying_steps)
  /// The frame's opening where what is read there differs from the first step's (evaluate_opening): owning, as a later
  /// step does, the nodes of the steps that vary between the two (`opening_place`, empty for a whole scene).
  EvaluatedScene opening;
  std::vector<std::int32_t> opening_place;
  bool opens_apart = false;

  std::size_t size() const { return scenes.size(); }
  /// Node i at the opening, for what is read there (read_at_opening).
  const EvaluatedNode& opened(std::uint32_t i) const {
    if (!opens_apart) return scenes[0].nodes[i];
    if (opening_place.empty()) return opening.nodes[i];
    const std::int32_t at = opening_place[i];
    return at >= 0 ? opening.nodes[std::size_t(at)] : scenes[0].nodes[i];
  }
  /// Node i at step k.
  const EvaluatedNode& node(std::size_t k, std::uint32_t i) const {
    if (k == 0 || place.empty()) return scenes[k].nodes[i];
    const std::int32_t at = place[i];
    return at >= 0 ? scenes[k].nodes[std::size_t(at)] : scenes[0].nodes[i];
  }
  /// Step k as the step functions take it (whole, or the subset over step 0's nodes).
  StepScene step(std::size_t k) {
    if (k == 0 || place.empty()) return StepScene(scenes[k]);
    return StepScene(scenes[k], scenes[0].nodes, place);
  }

  /// `scenes` made `n` long, its scenes' storage kept for reuse: a scene past `n` waits in
  /// `spare`, and one added takes the spare that last held its index, so step k's node
  /// vector keeps step k's capacity from one frame to the next. A scene taken holds what it
  /// held: evaluate_steps overwrites every field it reads. Never between the StepScenes a
  /// frame makes (they bind to the scenes' addresses).
  void resize(std::size_t n) {
    scenes.reserve(n);
    while (scenes.size() > n) {
      spare.push_back(std::move(scenes.back()));
      scenes.pop_back();
    }
    while (scenes.size() < n) {
      if (spare.empty()) {
        scenes.emplace_back();
      } else {
        scenes.push_back(std::move(spare.back()));
        spare.pop_back();
      }
    }
  }
  /// Every scene's values dropped, its storage kept (resize): what a frame's steps hold
  /// between snapshots (Impl::step_scratch). Drops the geometry the nodes share.
  void release() {
    for (EvaluatedScene& s : scenes) {
      s.nodes.clear();
      s.in_frame.clear();
      s.views.reset();
    }
    opening.nodes.clear();
    opening.in_frame.clear();
    opening.views.reset();
    opens_apart = false;
  }

 private:
  std::vector<EvaluatedScene> spare;  // resize's: the later steps' scenes a shorter frame left
};

/// The form the writer takes (Switch, the default, decides by the magnitude; Plain and Rebased,
/// for tests, force one for every draw the switch reaches). An evaluator's own
/// (SceneEvaluator::Impl::rebase), never ambient: a frame is a function of the package, the
/// instant and the settings.
enum class RebaseForm : std::uint8_t { Switch, Plain, Rebased };

/// Marks the subtree of `node` (through `children`) under a box read in a frame: `mark(m)` for
/// each node not `marked(m)` already, whose subtree is then marked too. True when it marked one.
template <class Marked, class Mark>
bool mark_framed_subtree(std::uint32_t node, const std::vector<std::vector<std::uint32_t>>& children, Marked&& marked,
                         Mark&& mark) {
  bool any = false;
  for (std::vector<std::uint32_t> stack{node}; !stack.empty();) {
    const std::uint32_t m = stack.back();
    stack.pop_back();
    if (marked(m)) continue;  // its subtree is marked
    mark(m);
    any = true;
    stack.insert(stack.end(), children[m].begin(), children[m].end());
  }
  return any;
}

/// The placed paths of an evaluator's redraw slots (C3's redraw floor; path_place.h), by (node, alternate):
/// made at an entry's use and kept while their bytes stay under the cap (EvaluatorOptions::placed_bytes).
/// Past it the clock hand evicts (second chance: an entry used since the hand last passed is kept once
/// more), so a few alternates a Choice revisits stay while a walk through many cycles through; an evicted
/// or uncached entry is placed again, the same bits (placement is pure), never refused. One larger than
/// the cap is placed for its use and not kept. Freed with the evaluator. Thread-safe.
class PlacedMemo {
 public:
  explicit PlacedMemo(std::size_t cap = 0) : cap_(cap) {}
  /// The path for `key`, made by `make` where it is not kept.
  std::shared_ptr<const EvaluatedPath> get(std::uint64_t key,
                                           const std::function<std::shared_ptr<const EvaluatedPath>()>& make) const;
  std::size_t bytes() const;    // the bytes kept: each path's verbs and points
  std::size_t entries() const;  // the paths kept
  std::uint64_t made() const;   // paths made (a miss), over the evaluator's life
  std::size_t cap() const { return cap_; }
  /// Sets the cap, before the evaluator's first use.
  void set_cap(std::size_t cap) { cap_ = cap; }
  /// A path's bytes as the cap counts them.
  static std::size_t bytes_of(const EvaluatedPath& p) {
    return sizeof(EvaluatedPath) + p.verbs.size() + (p.points.size() + p.widths.size()) * sizeof(double);
  }

 private:
  struct Slot {
    std::uint64_t key = 0;
    std::shared_ptr<const EvaluatedPath> path;
    std::size_t bytes = 0;
    bool used = false;
  };
  std::size_t cap_;
  mutable std::mutex mutex_;
  mutable std::unordered_map<std::uint64_t, std::size_t> index_;  // key -> its slot in ring_
  mutable std::vector<Slot> ring_;          // kept paths, and empty slots (no path) evicted ones left
  mutable std::vector<std::size_t> free_;   // the empty slots
  mutable std::size_t hand_ = 0, bytes_ = 0, live_ = 0;
  mutable std::uint64_t made_ = 0;
};

/// A ValueSource at `t` (Flicks), with the scene's read values (scene.cpp).
void read(const ValueSource& v, std::int64_t t, std::span<const double> reads, std::uint32_t components, Vec4& out);

/// Whether `step` writes what a frame has once, whatever its shutter's steps, and reads as the shutter opens: which
/// surfaces and in-world cards show, what a surface is made of, what lies on a card, a shader's values. Not where a
/// surface or a card stands, nor what a surface's formula is given: those a frame has for each step.
bool read_at_opening(std::span<const NodePrep> nodes, const EvalStep& step);
/// The name of what Footage node `node` shows at the instant that `at`, itself evaluated, is of.
/// Of a view it is one that no picture has: its frame's is known to who describes that (scene/writer.h).
ir::Hash view_name(std::uint32_t node, double seconds);
inline ir::Hash footage_picture(std::span<const NodePrep> nodes, std::uint32_t node, const EvaluatedNode& at) {
  if (nodes[node].footage->view) return view_name(node, at[schema::PropertyId::SampleTime][0]);
  const ir::FootageClip& clip = nodes[node].footage->clip;
  return clip.picture(clip.frame_at(at[schema::PropertyId::SampleTime][0]));
}

struct TimeSpan;  // own_time.h

/// What the scene's lamps light and what stands in their way (package.fbs Light.lights, casts and stands_in), found once. The
/// nodes that no set tells apart are of one sort; a scene without sets has none of it.
struct LampReach {
  struct Of {
    std::int32_t lights = -1, casts = -1;  // of `sets`; or everything
  };
  std::vector<std::vector<bool>> sets;    // by node
  std::vector<Of> of;                     // by node: a lamp's
  std::vector<std::uint32_t> sort;        // by node; empty where every lamp has to do with everything
  std::vector<std::uint32_t> first;       // one node of each sort
  bool lights(std::uint32_t lamp, std::uint32_t s) const { return holds(of[lamp].lights, s); }
  bool casts(std::uint32_t lamp, std::uint32_t s) const { return holds(of[lamp].casts, s); }
  bool holds(std::int32_t set, std::uint32_t s) const { return set < 0 || sets[std::size_t(set)][first[s]]; }
};

struct SceneEvaluator::Impl {
  const ir::Container* container = nullptr;  // `verified`, or the caller's when it was Full
  ir::Container verified;
  const S::ScenePackage* pkg = nullptr;
  FrameGrid grid{1, 1};
  std::int64_t duration = 0;
  Graph graph;
  bool copies = false;                    // a package with copies or lines in space, or a cloud of points
  std::shared_ptr<const RowTables> rows;  // of one, or of one in which a formula reads a row
  /// Of a package with copies whose rows are worked out here: `content` without what lies below them, whose box is the copies'.
  std::vector<std::vector<std::uint32_t>> uncopied;
  std::shared_ptr<const SentLight> sent;  // what the surfaces send on, where the build measured it
  std::vector<NodeFacts> facts;  // of the graph's nodes (validate)
  std::vector<NodePrep> nodes;
  LampReach lamp_reach;
  /// What of a SurfaceMark holds for good; its look, its place and its order are its node's at the frame.
  struct Mark {
    std::uint32_t node = 0;
    std::int64_t laid_at = 0;  // the instant
    /// package.fbs LaidOn and TakenAlong, at instants.
    std::vector<std::pair<std::uint32_t, std::array<double, 12>>> laid;
    struct Taken {
      std::int64_t since = 0, until = 0;
      std::uint32_t by = 0;
      std::optional<std::array<double, 12>> way;
      std::vector<std::uint32_t> on;  // ascending
    };
    std::vector<Taken> taken;
    bool sticks = true, sheer = false, multiplies = false;  // `sticks` is false too where what places it goes along with what it lies on
    bool shades = false;                                    // it is no paint but takes from the light that leaves, after all paint
    std::uint32_t copies = kNone;                           // the Copies that has it once a row, on what stands elsewhere
    S::MarkSides sides = S::MarkSides::Front;
    std::array<double, 2> size{};  // 0: it has no edge and no picture
    double near = 0, far = 0, full = 0, none = 0, soft = 0;
    std::array<bool, 7> states{};  // by Mark::kStates: its node does, or a track moves it; of BaseColor an image too
    static constexpr std::array kStates{S::PropertyId::BaseColor, S::PropertyId::Metalness, S::PropertyId::Roughness, S::PropertyId::Emission, S::PropertyId::Coat, S::PropertyId::CoatRoughness, S::PropertyId::Opacity};
  };
  std::vector<Mark> marks;  // in the nodes' order
  std::vector<Ordered> ordered;  // the nodes with an order_by (NodePrep::ordered)
  /// The nodes with an `ops_source` that can switch between the resource and its cut, ascending.
  std::vector<std::uint32_t> ops_on_resources;
  std::vector<std::uint32_t> roots;
  std::vector<TrackEval> tracks;
  std::int32_t camera = -1;  // the scene's Camera node (scene_camera)
  bool seen_by_several = false;  // a view shows it through another camera, or it is such a view's scene: all count from few places (counted_from)
  std::uint32_t view_group = kWorldFrame;  // Composition.view_group: the 2D camera's, or none
  std::array<double, 3> background{};
  std::uint32_t background_of = kWorldFrame;  // Composition.background_of: the node whose FillColor it is, or none
  S::Look look = S::Look::Film;
  std::array<double, 2> frame_size{};
  double curve_tolerance = 0;                             // frame units (scene.cpp)
  std::map<ir::Hash, std::vector<std::uint8_t>> derived;  // kernels, and skins whose faces are divided with their meshes
  std::map<ir::Hash, std::uint32_t> picture_files;        // the resources of pictures that are files, by ir::picture_file_name
  std::map<ir::Hash, OpenedSkin> skins;                   // by the package's
  std::array<bool, kPropertyCount> active{};               // properties evaluation computes (scene.cpp)
  bool blends = false;  // some node's blend is not Normal
  /// The nodes that are a picture, a clip or a mask, or may stand beside another, ascending; per node the innermost of
  /// them at or above it, and per one of them the next above it, as indices into `grouped`, or -1. All empty in a scene
  /// without groups.
  std::vector<std::uint32_t> grouped;
  std::vector<std::int32_t> group_of, group_up;
  /// `children` without clips and masks: what a box read's subtree is.
  std::vector<std::vector<std::uint32_t>> content;
  EvaluatedNode blank;  // every property at its unset value: the start of each evaluated node
  /// The redraw slots' placed paths (PlacedMemo), under EvaluatorOptions::placed_bytes.
  PlacedMemo placed{kPlacedBytes};
  /// Slot `i`'s item k placed (NodePrep::ChoiceItem): the memo's, or made again.
  std::shared_ptr<const EvaluatedPath> placed_path_of(std::uint32_t i, std::uint32_t k) const;

  // Bakes missing, accepted under EvaluatorOptions::defer_missing_bakes: each Spring's
  // and StepClip's node, property, track and clip; the NaN bakes in their place (one sample), and what reaches what; the
  // nodes a snapshot reads (its draws, camera, lights and cards). Empty when every
  // spring and step clip has its bake.
  bool defer_missing_bakes = false;
  struct Unbaked {
    std::uint32_t node = 0, track = 0, clip = 0;
    S::PropertyId property = S::PropertyId::Translation;
    S::ClipContent kind = S::ClipContent::Spring;  // the clip's: a Spring or a StepClip (C3 AD13)
    bool planned = false;  // a StepClip that the plan of names writes: 1 until then, and no node is masked by it
    bool roll = false;   // what a camera's Upright gives: `node` alone names it
  };
  std::vector<Unbaked> unbaked;
  std::vector<std::vector<std::uint8_t>> nan_bakes;
  std::optional<NodeReach> reach;
  std::vector<char> masked;  // per node: it reaches an unbaked spring or step clip, so its values are NaN (run_step)
  std::vector<char> box_masked;  // per node: its subtree holds a masked node, so a box read of it is NaN
  std::vector<std::uint32_t> snapshot_nodes;  // what a snapshot reads: its draws, and the camera and lights Tier 1 reads

  // The step stage (EvaluatorOptions::step_stage, step_bake.h): each StepClip without its bake
  // reads the samples the stage has written of it (ClipEval::store), never one not yet
  // written. Only the stage appends to them, a whole order group at a time, on one thread.
  bool step_stage = false;
  bool curves_in_lines = false;  // EvaluatorOptions::curves_in_lines
  struct StepSamples {
    std::vector<double> values;  // samples 0.. written so far, `components` each
  };
  mutable std::vector<StepSamples> step_samples;
  /// The first read of a sample not yet written (a defect of the stage: its rule takes no
  /// such read), or none: its clip and the sample's index. The read gives NaN.
  struct StepDefect {
    bool set = false;
    std::uint32_t track = 0, clip = 0;
    std::int64_t sample = 0;
  };
  mutable StepDefect step_defect;
  /// For tests (step_bake_test.cpp, through impl_of): the stage takes read `read` of the step
  /// of Composition.tracks[`track`] clip `clip` at frame `frame` in the other frame from the
  /// one its rule gives (step_bake.h). Off unless set.
  struct StepMisread {
    bool on = false;
    std::uint32_t track = 0, clip = 0, read = 0;
    std::int64_t frame = 0;
  };
  mutable StepMisread step_misread;
  /// Per node (empty for none), whether it lies under a box read in a frame that the external
  /// step stage first met in a query (step_bake.h): that read marks it as a declared one marks
  /// NodePrep::in_framed_box, so the two agree. Only the stage sets it, on one thread.
  mutable std::vector<char> query_framed_box;
  /// Under a box read in a frame, declared or queried: run_geometry's stretch.
  bool framed_box(std::uint32_t i) const {
    return nodes[i].in_framed_box || (!query_framed_box.empty() && query_framed_box[i]);
  }
  /// Marks the subtree of `node`, as under a box read in a frame that a query names; true when
  /// a node was not marked before (what this state has computed may then differ).
  bool mark_query_framed_box(std::uint32_t node) const;
  /// A StepClip's value at clip-local `local` from its samples in the step stage, by
  /// sample_step's rule: sample 0 is its start (start_of); a sample not yet written records
  /// `step_defect` and gives NaN.
  void step_value(const TrackEval& tr, const ClipEval& c, std::int64_t local, std::span<double> out) const;
  /// For each unbaked spring or step clip one of `from` reaches, BAKE_INPUT_UNAVAILABLE
  /// naming the chain (one traversal); with `all`, `from` is every node and each is
  /// reached from its own. True when none is reached.
  bool missing_bakes(std::span<const std::uint32_t> from, ir::Diagnostics& diagnostics, bool all = false, std::span<const std::uint32_t> placed = {}) const;

  // Reads (C3 AD6, reads.h): the steps in order, what each read reads, and which
  // reads share a box (one subtree walk serves them all).
  struct ReadEntry {
    std::uint32_t node = 0;
    S::ReadChannel channel = S::ReadChannel::Property;
    S::PropertyId property = S::PropertyId::Translation;
    std::uint32_t component = 0;
    bool captured = false;  // read only by captures, at clip starts: never taken in a frame
    std::uint32_t frame = kWorldFrame;  // Read.frame: the node whose coordinates it answers in
    std::uint32_t drawing = kAnyDrawing;  // Read.drawing
  };
  std::vector<EvalStep> order;
  std::vector<ReadEntry> read_entries;
  /// The reads that share one computation, by (node, channel, frame, drawing): a box's (one subtree
  /// walk serves them all), and a World read's in a frame (one product of locals).
  std::map<std::tuple<std::uint32_t, S::ReadChannel, std::uint32_t, std::uint32_t>, std::vector<std::uint32_t>> read_groups;
  /// Of the reads of rigs' numbers: what their inputs read, and what of the rig's program gives each (by read; empty without any).
  std::vector<std::vector<std::uint32_t>> rig_reads;
  std::vector<std::shared_ptr<const RigPartOf>> rig_parts;
  std::vector<std::vector<std::uint32_t>> children;

  // Captures (captures.h): the clips with the read graph's steps, and each of its
  // steps' position in `order` (-1 for a property step evaluation drops). Set when
  // the package has reads, a Geometry track or a captured outline.
  std::optional<ClipGraph> clip_graph;
  std::vector<std::int32_t> order_of;
  // The captured outlines without their bakes, as ClipGraph::outlines names them: made when first drawn.
  std::vector<std::shared_ptr<OutlineMemo>> outlines;
  std::vector<std::array<std::shared_ptr<const Program>, 2>> outline_moves;  // of each, its ends' moves (OutlineEnd.move)
  /// In the step stage, a captured outline met without its bake: it waits for the stage's own samples (or null).
  mutable const ClipGraph::Outline* late_outline = nullptr;
  /// Per step of `order`, its place in `picture_waits`, or -1; empty in a package without a SoftPicture in use.
  std::vector<std::int32_t> picture_waits_at;
  std::vector<PictureWaits> picture_waits;
  const PictureWaits* waits_for_picture(std::size_t s) const {
    return picture_waits_at.empty() || picture_waits_at[s] < 0 ? nullptr : &picture_waits[std::size_t(picture_waits_at[s])];
  }
  /// A node paints with a SoftPicture, an ImagePaint or a FieldPaint, which no FrameSnapshot holds.
  bool pictures = false;
  /// The scene has effects (Composition.effects), which none holds either.
  bool effects = false;
  /// A light with a picture, or -1: no snapshot holds one.
  std::int32_t sky_picture = -1;
  /// Whether the camera sees it, wherever it is visible.
  bool draws_3d() const;
  bool sees_sky() const { return sky_picture >= 0 && nodes[std::size_t(sky_picture)].sky_image->seen; }
  /// It has a Density, a Lines (which has `rows`), or a Cutter, and none holds any of them either.
  bool densities = false, space_lines = false;
  bool cutters = false;
  /// Whether node i is a density that is drawn. A point of light is one in a scene in space; in a flat one, and among layers in the
  /// world, the drawing under it is.
  bool holds_density(std::size_t i) const { return nodes[i].kind == schema::NodeKind::Density && (nodes[i].density.kind != schema::DensityKind::Point || (camera >= 0 && !in_world)); }
  /// A surface's material is a shader's, which none holds either.
  bool materials = false;  // or a surface's formula reads a field of its own
  /// A mesh whose points are given over time, or worked out by a rig, which none holds either.
  bool shapes = false;
  /// A surface has a bend, and is coloured by where it is at rest, which none holds either.
  bool bends = false;
  /// It has a ColorScale, whose colours on a surface none holds either; and one of which some value has no colour, so that a
  /// colour that is no number is one that nothing is painted in.
  bool scales = false, colourless = false;
  /// A surface is coloured by a number of its formula or of its vertices, which none holds either.
  bool valued = false;
  /// A surface is a clear solid, which none holds either.
  bool clears = false;
  /// A surface states its Specular or what lies over it, which none holds either.
  bool glosses = false;
  /// First mesh drawn with colours at its vertices, or -1. A snapshot has no such colours.
  std::int32_t vertex_paint = -1;
  bool has_snapshots() const { return vertex_paint < 0 && !pictures && !effects && !materials && !clears && !shapes && !bends && !rows && !densities && !cutters && marks.empty() && !scales && !valued && !glosses && !planes && sky_picture < 0; }
  /// The scene's FrameFinish node, or -1; and by entity, whether that is of what it says is fixed to the frame (finish.h
  /// over_finish), empty for none.
  std::int32_t finish = -1;
  std::vector<char> fixed_entity;
  bool fixed(std::uint32_t entity) const { return entity < fixed_entity.size() && fixed_entity[entity]; }
  /// Whether what is fixed to the frame lies over the finish in the frames too in which that rests: over light above white it
  /// mixes otherwise there than under the bend, and would jump as the finish comes in.
  bool captions_over() const { return finish >= 0 && (above_white || draws_3d()); }
  /// By entity, the layer it is of, counted from 1, where one of the layer's entries fixes it to the frame (frame_layers.h
  /// fixed); empty for none.
  std::vector<std::uint32_t> fixes_entity;
  /// The mark of every frame of the scene (finish.h may_pass_white), and whether one may have grain.
  bool above_white = false, grain = false;
  bool overlaid = false;  // some surface is (NodePrep::overlaid)
  /// The mark of its overlays (finish.h may_shine); and the light of a draw in one: no more than white without it, and never
  /// more of what is fixed over the finish.
  bool shines = false;
  double overlay_light(double v, bool is_fixed) const { return shines && !is_fixed ? std::max(v, 0.0) : std::clamp(v, 0.0, 1.0); }
  /// The nodes with entries (package.fbs Node.world), and per entry how it is laid out (LayoutMemo), at entry_at[layer] on.
  /// `in_world`: an entry stands in the world, so the camera is asked for its pose and its lens.
  std::vector<LayerPrep> layers;
  std::vector<std::uint32_t> entry_at;
  mutable std::vector<std::shared_ptr<LayoutMemo>> layouts;
  bool in_world = false, planes = false;  // some entry stands in the world, and some on a plane there
  /// What a frame's layers are placed by (frame_layers.h): positions in ReadGraph::order.
  std::vector<std::uint32_t> layer_steps;
  std::vector<std::uint32_t> layer_run;  // steps_of(layer_steps): positions in `order`
  double frame_distance = 20;  // package.fbs Camera.frame_distance
  /// How entry `entry` of layer `layer` is laid out; computed when first asked.
  const LayoutMemo& layout_of(std::uint32_t layer, std::uint32_t entry) const;
  void make_layout(std::uint32_t layer, std::uint32_t entry) const;
  void make_before(std::uint32_t layer, std::uint32_t entry) const;
  /// An entry on a plane as it stands in `scene`; nothing, and `why`, where its ground is on none there.
  std::optional<OnPlane> on_plane(std::uint32_t layer, std::uint32_t entry, const StepScene& scene, std::string& why) const;
  /// The same of the ground of an entry that lies, by the entry in force of it, which comes first in its `grounds`.
  std::optional<OnPlane> under(const LayerPrep::Entry& lies, const StepScene& scene, std::string& why) const;
  /// Takes a place on the plane of what `lies` lies on along, from when that and what it lies on in turn had the entries
  /// `from`, at frame `since`, to when they have `to`: wherever one of them was laid out again, to where it was seen on the
  /// new plane.
  bool carry(const LayerPrep::Entry& lies, std::int64_t since, std::span<const std::uint32_t> from, std::span<const std::uint32_t> to, std::optional<Homography>& place,
             std::string& why) const;
  /// The camera of `scene` as layers are seen by it, the steps of ClipGraph::layout_steps having run there; nothing and
  /// `why` where it shows none.
  std::optional<SeeingCamera> seeing(const StepScene& scene, const Viewer& eye, std::string& why) const;
  Viewer eye, laid_eye;  // what the frame is seen by, and what its layers were laid out for
  /// A layer's entry in force by its WorldChoice: 0 for plain flat, k for the entry k - 1; nothing where it names none.
  std::optional<std::uint32_t> choice_of(std::uint32_t layer, const EvaluatedNode& n) const;
  /// A PlaceIn read (package.fbs): the origin of `lamp` for `part`. NaN where the part has no size, or either's layer is laid
  /// out nowhere (check_layouts).
  std::array<double, 3> place_in(std::uint32_t lamp, std::uint32_t part, const StepScene& scene, const Activation& activation) const;
  /// How a 2D node lies: its own space in its layout's, and the plane that the layout lies on.
  struct Lying {
    S::Stands stands = S::Stands::Flat;
    LaidPlane plane;  // of its layout, in the world, or of the layout or the frame itself
    std::array<double, 6> own{};
    std::uint32_t space = kWorldFrame;  // whose space the layout is
    std::int32_t layer = -1;            // the node
    /// Of a part on a plan in the world: the picture of its layout's eye, and `plane` (world_layers.h picture_of).
    std::optional<std::array<LaidPlane, 2>> on_plan;
  };
  /// Of the two, each on its own plane, or both on one where one stands in the world and the other doesn't; nullopt where
  /// either's layer is laid out nowhere. `sheet`: `lamp` is what a drawing stands in, and has the axes of a part.
  std::optional<std::array<Lying, 2>> lying(std::uint32_t lamp, std::uint32_t part, const StepScene& scene, const Activation& activation, bool sheet = false) const;
  /// The space of `part` in that of the node `sheet`, which lies on a plane of its own (world_layers.h space_between).
  std::optional<std::array<Vec3d, 4>> room_in(std::uint32_t part, std::uint32_t sheet, const StepScene& scene) const;
  /// The place of `lamp`'s origin, by how the two lie.
  std::array<double, 3> place_by(const std::array<Lying, 2>& two, std::uint32_t lamp, const StepScene& scene, const Activation& activation) const;
  /// A FormLamp in the space of `part`: a near one's place, and what a unit of its own is there; a far one's direction, as
  /// long as its Translation. `under`: the nodes that the lamp and the part are placed under for one another, one that holds both
  /// or the sheet of each (reads.h sheets_of), or nothing where they lie apart (lie_apart), as place_in has it. NaN where the part has no size.
  struct LampIn {
    std::array<double, 3> at;
    double unit = 1;
  };
  /// How `caster`'s space lies in that of `part`, `under` as a lamp_in's: its map, and how high its origin stands over it;
  /// and what a unit of the space that it stands in, its parent's, is there. NaN as there.
  struct CasterIn {
    std::array<double, 6> place{};
    double height = 0, unit = 1;
  };
  CasterIn caster_in(std::uint32_t caster, std::uint32_t part, std::optional<std::array<std::uint32_t, 2>> under, const StepScene& scene) const;
  /// The two, each in its space of `under`, or, without them, as `lying` has it.
  std::optional<std::array<Lying, 2>> two_of(std::uint32_t n, std::uint32_t part, std::optional<std::array<std::uint32_t, 2>> under, const StepScene& scene) const;
  LampIn lamp_in(std::uint32_t lamp, bool far, std::uint32_t part, std::optional<std::array<std::uint32_t, 2>> under, const StepScene& scene) const;
  /// A Seen read (package.fbs). NaN where the frame could not show it.
  std::array<double, 10> seen(std::uint32_t node, std::uint32_t through, const StepScene& scene) const;
  /// Every layout made, refused by name where one is none, or begins as seen where the film shows another entry just before.
  bool check_layouts(ir::Diagnostics& diagnostics);
  /// The scene at `t` with the steps `from` (positions in ReadGraph::order) and all they wait for run there; `domain` as
  /// nodes_at takes it.
  std::shared_ptr<const EvaluatedScene> steps_at(std::int64_t t, const Activation& activation, std::vector<std::uint32_t> from,
                                                 std::uint32_t domain = 0) const;
  /// The steps of `order`, ascending, that `from` (positions in ReadGraph::order) are and wait for: what steps_at runs, for
  /// one that asks for the same ones at many instants.
  std::vector<std::uint32_t> steps_of(std::vector<std::uint32_t> from) const;
  std::shared_ptr<const EvaluatedScene> run_at(std::int64_t t, const Activation& activation, std::span<const std::uint32_t> steps,
                                               std::uint32_t domain = 0) const;
  // Scenes the computations of captures.h run their steps in, reused: a free one
  // has every node blank and no read taken.
  struct Scratch {
    std::mutex mutex;
    std::vector<std::unique_ptr<EvaluatedScene>> free;
    std::vector<std::vector<char>> free_done;  // SharedState::done tables, all zero
  };
  mutable Scratch scratch;
  // An instant's state (1 or 2: `steps`) that computations independent of their
  // reader read, by (Flicks, steps): evaluated once for them, each running the steps
  // it needs that no earlier one ran. The few latest used are kept (in_state).
  struct SharedState {
    std::mutex mutex;
    std::unique_ptr<EvaluatedScene> scene;  // a scratch scene, back to `scratch` when dropped
    // By index in `order`, whether it ran here; and those that did, to clear it
    // (as few as a computation runs) before it goes back to `scratch`.
    std::vector<char> done;
    std::vector<std::uint32_t> ran;
    std::set<std::shared_ptr<const ClipGraph::Walk>> complete;  // walks already run whole
  };
  struct SharedStates {
    std::mutex mutex;
    std::vector<std::pair<std::pair<std::int64_t, bool>, std::shared_ptr<SharedState>>> kept;  // latest first
  };
  mutable SharedStates states;

  /// K5.d's writer (frame_snapshot.cpp rebased_draws), for tests: the form it takes, set between
  /// snapshots (Switch by default), and the draws its snapshots wrote re-based, left out as off
  /// the view, and took past the switch (counted at the decision). A snapshot counts in locals and adds them here once, when not zero (one evaluator
  /// takes snapshots from several threads, scene.h, so these are atomic; the cull path itself
  /// touches no atomic). The reference path under the self-check (snapshot()) is not counted.
  struct Rebase {
    std::atomic<RebaseForm> form{RebaseForm::Switch};
    std::atomic<std::uint64_t> rebased{0}, culled{0}, switched{0};
  };
  mutable Rebase rebase;

  /// The static path's frame steps, kept between snapshots so that a frame reuses the storage
  /// of an earlier one's (a deep scene's step is hundreds of MB, which a fresh allocation maps
  /// and the kernel zeroes every frame). One evaluator takes snapshots from several threads
  /// (scene.h), so a snapshot takes a FrameSteps of its own (take_steps) and gives it back
  /// released (give_steps): never two snapshots in one. Held at rest: one per snapshot that
  /// ran at once, each its largest frame's capacity, until the evaluator goes.
  struct StepScratch {
    std::mutex mutex;
    std::vector<std::unique_ptr<FrameSteps>> free;
  };
  mutable StepScratch step_scratch;
  /// A FrameSteps no other caller holds: a free one, else a new one.
  std::unique_ptr<FrameSteps> take_steps() const;
  /// `steps` released (FrameSteps::release) and kept for the next take_steps.
  void give_steps(std::unique_ptr<FrameSteps> steps) const noexcept;

  /// The builders a snapshot packs its frame in, kept between snapshots as the steps are
  /// (step_scratch) and for the same reason: a frame's FlatBufferBuilder grows to the frame's
  /// size, which a fresh builder maps and the kernel zeroes every frame. A snapshot takes one
  /// of its own (take_builder) and gives it back cleared (give_builder), which keeps its buffer;
  /// the bytes a builder writes do not depend on what it held or on its buffer's size. Held at
  /// rest: one per realize() that ran at once, each its largest frame's size.
  struct BuilderScratch {
    std::mutex mutex;
    std::vector<std::unique_ptr<flatbuffers::FlatBufferBuilder>> free;
  };
  mutable BuilderScratch builder_scratch;
  /// A cleared builder no other caller holds: a free one, else a new one of `size` bytes
  /// (writing defaults, as every snapshot does).
  std::unique_ptr<flatbuffers::FlatBufferBuilder> take_builder(std::size_t size) const;
  /// `fbb` cleared and kept for the next take_builder.
  void give_builder(std::unique_ptr<flatbuffers::FlatBufferBuilder> fbb) const noexcept;

  /// The tracks where two absolute clips that are not equal steps start and end alike, ascending: the
  /// only ones a state can hold with a tie (ClipIndex::Selection::tie).
  std::vector<std::uint32_t> may_tie;
  /// evaluate_in's AMBIGUOUS_PREDECESSOR diagnostics.
  void ties_in(std::int64_t t, InstantState state, ir::Diagnostics& diagnostics) const;
  /// The cuts that a curve has in a frame's state at `t`, where it reads `values` (curve_split) and is sampled at
  /// 2^exponent (SourcePrep::TimedCuts), or none.
  std::shared_ptr<const SourcePrep::TimedCuts> timed_cuts(const SourcePrep& curve, std::int64_t t, std::span<const double> values,
                                                          int exponent) const;
  /// The ends of the run that `frame` lies in, of clips in force since frame `since` and until `until`.
  std::array<std::int64_t, 2> run_ends(std::int64_t frame, std::int64_t since, std::int64_t until) const {
    const std::int64_t first = since + (frame - since) / ReadsAhead::kFrames * ReadsAhead::kFrames, over = first + ReadsAhead::kFrames;
    return {grid.frame_start(first) - (first == since ? 0 : 1), until <= over ? grid.frame_start(until) - 1 : grid.frame_start(over)};
  }
  /// The ends of the run that `frame` lies in, or none where more than properties and places gives what the curve reads.
  std::optional<std::array<std::int64_t, 2>> run_about(const SourcePrep::TimedCurve& curve, std::int64_t frame) const;
  /// What is read at them.
  std::shared_ptr<const ReadsAhead::Run> run_of(ReadsAhead& ahead, std::int64_t frame, const std::array<std::int64_t, 2>& ends) const;
  /// Under its lock.
  const ReadsAhead::InForce& in_force(ReadsAhead& ahead, std::int64_t frame) const;
  ReadsAhead::InForce in_force_at(const ReadsAhead& ahead, std::int64_t frame) const;
  /// The curves that have them, and what they read, those with the same reads together; forget_instants empties both.
  std::vector<std::shared_ptr<SourcePrep::TimedCurve>> timed_curves;
  std::vector<std::shared_ptr<ReadsAhead>> reads_ahead;
  /// How many walk through the scene's frames now, often each in a run of its own: a Worker of cpp/scene is counted for as
  /// long as it lives. A run is kept for each, and eight more.
  mutable std::atomic<std::uint32_t> walkers{0};
  std::size_t runs_kept() const { return 8 + walkers.load(std::memory_order_relaxed); }
  /// Every step at `t`, the clips `activation` leaves out left out (none for a frame).
  /// `domain`: the one as whose nodes see it, at its own time `t`.
  EvaluatedScene evaluate(std::int64_t t, const Activation& activation = {}, std::uint32_t domain = 0, double told = 1) const;
  /// The same into `scene`, whose storage it reuses (whatever it held is overwritten).
  void evaluate_into(std::int64_t t, EvaluatedScene& scene) const;

  // Time of its own (own_time.h, own_time.cpp). Both are empty in a package where no node has it, and nothing below is
  // then looked at.
  std::vector<TimeDomain> domains;
  std::vector<std::uint32_t> domain_of;  // per node
  /// Makes the two from the package, its nodes, tracks and reads prepared.
  bool prepare_domains(const std::function<std::shared_ptr<const Program>(std::uint32_t output, std::uint32_t params,
                                                                          std::uint32_t node)>& compile);
  /// `scene` at instant `t` of domain `d`'s time, in the state `activation` gives: its time and its domains', whose reads
  /// are all to be taken anew. Its nodes and the values of the reads taken stay as they are. Whoever writes a scene's
  /// time writes it with this.
  void stand_at(EvaluatedScene& scene, std::int64_t t, const Activation& activation = {}, std::uint32_t d = 0) const;
  /// `later`, another instant of the scene `first` holds: its reads' values, to be taken anew at `t`.
  void follow(EvaluatedScene& later, const EvaluatedScene& first, std::int64_t t) const;
  /// `to`, a scene that owns some of the nodes of `from` or none: its time and the reads taken in it.
  void shell_of(const EvaluatedScene& from, EvaluatedScene& to) const;
  /// Where domain `d` stands in `scene`, worked out if it hasn't been.
  const DomainState& domain(EvaluatedScene& scene, std::uint32_t d) const;
  /// `scene` as a step of node `i` takes it: at the node's time, with the reads its domain takes.
  StepScene seen_by(const StepScene& scene, std::uint32_t i) const {
    if (domains.empty()) return scene;
    const std::uint32_t d = domain_of[i];
    if (d != scene.state.domain) domain(scene.state, d);
    return scene.seen_from(d);
  }
  /// The state of `scene`, evaluated with `activation`, that node `i` is in.
  Activation activation_at(const StepScene& scene, std::uint32_t i, const Activation& activation) const {
    if (domains.empty() || domain_of[i] == scene.state.domain) return activation;
    return activation_of(domain(scene.state, domain_of[i]));
  }
  /// The instant of node `i` in `scene`, and its place in its parent's coordinates there (local_of): where a frame shows it.
  std::int64_t instant_of(const StepScene& scene, std::uint32_t i) const {
    return domains.empty() || domain_of[i] == scene.state.domain ? scene.time : domain(scene.state, domain_of[i]).time;
  }
  Mat4 local_in(const StepScene& scene, std::uint32_t i) const {
    return local_of(scene.node(i), i, instant_of(scene, i), Activation{});
  }
  /// The same in the state that `activation` gives the scene's own domain.
  Mat4 local_in(const StepScene& scene, std::uint32_t i, const Activation& activation) const {
    if (domains.empty() || domain_of[i] == scene.state.domain) return local_of(scene.node(i), i, scene.state.time, activation);
    return local_of(scene.node(i), i, domain(scene.state, domain_of[i]).time, activation_at(scene, i, activation));
  }
  /// Every domain of `scene` worked out, so that it can be asked without the views.
  void settle(EvaluatedScene& scene) const {
    for (std::uint32_t d = 0; d < scene.domains.size(); ++d) domain(scene, d);
  }
  /// Whether a step takes something of what lies outside its domain as that is at the domain's own time: nothing in the
  /// scene says when it changes, and it can where that time does, and not where that stands.
  bool sees_outside(const EvalStep& step) const;
  /// The same of read `r`, taken by a node of domain `d`.
  bool seen_outside(std::uint32_t d, std::uint32_t r) const {
    return !domains.empty() && !domains[d].seen_from.empty() && domains[d].seen_from[r] != kHere;
  }
  /// The domain from which a reader in `scene` takes what its domain has as `seen_from` and `further_in`: kHere where the
  /// scene itself holds it.
  std::uint32_t taken_from(const StepScene& scene, std::uint32_t seen_from, bool further_in) const;
  /// Where domain `d` stands in a scene that domain `from` sees at `at`.
  DomainState carried(const DomainState& at, std::uint32_t from, std::uint32_t d, DomainViews& views) const;
  /// Where domain `d` stands as the film shows instant `t`.
  DomainState shown_in(std::int64_t t, std::uint32_t d, DomainViews& views) const;
  bool by_openings = false;             // whether a domain is at_opening
  /// What a step takes from outside its own domain of what goes by the film's frame: nothing, something, or all that it
  /// takes from there, which is then the same over a whole frame.
  enum class Opened : char { None, Some, All };
  Opened opened(std::size_t s) const { return opened_outside.empty() ? Opened::None : opened_outside[s]; }
  std::vector<Opened> opened_outside;   // per step, or empty
  /// Per domain, what of its own time the scene's own time from `t0` to `t1` shows. Empty without domains.
  std::vector<TimeSpan> domain_spans(std::int64_t t0, std::int64_t t1) const;
  /// The instants of domain `d`'s own time that `times` of the scene's show, each once and in their order: none where one
  /// takes a read of the scene to say, or is no time.
  std::vector<std::int64_t> shown_at(std::uint32_t d, std::span<const std::int64_t> times) const;
  /// Whether every domain's expressions give a time at each of `times`, instants of frame `frame`: OWN_TIME_INVALID, for
  /// the first that doesn't, and false otherwise.
  bool times_known(std::span<const std::int64_t> times, std::int64_t frame, ir::Diagnostics& diagnostics) const;
  /// Whether nothing that a clip takes once was found to need itself through another time: else EXPR_READ_CYCLE, and false.
  bool memos_hold(ir::Diagnostics& diagnostics) const;
  /// The instant and the reads that node `node`'s expressions took in `scene`, which has been evaluated (seen_by, for one
  /// that has).
  std::pair<std::int64_t, std::span<const double>> taken_by(std::uint32_t node, const EvaluatedScene& scene) const {
    if (domains.empty() || domain_of[node] == scene.domain) return {scene.time, scene.reads};
    const DomainState& at = scene.domains[domain_of[node]];
    return {at.time, at.reads.empty() ? scene.reads : at.reads};
  }
  /// A formula surface's inputs (leaf_values) in `scene`, or those of the bend of a mesh.
  std::vector<double> surface_values(std::uint32_t node, const EvaluatedScene& scene) const {
    const auto [time, reads] = taken_by(node, scene);
    return leaf_values(nodes[node].shape ? nodes[node].bend_kernel : nodes[node].kernel, time, reads);
  }
  /// What a clip takes once is computed one at a time in a package with domains; `making` are those under way.
  mutable std::recursive_mutex own_memos;
  mutable std::vector<Memo> making;
  mutable std::optional<Memo> circular;  // the first found to need itself

  // The static path (K1.e, static_path.cpp): the steps of `order` that may vary
  // within a frame, found at creation.
  struct StaticPlan {
    std::vector<std::uint32_t> maybe;  // positions in `order`, ascending
    bool opening = false;              // one of them is read_at_opening
    struct Track {                     // parallel to `tracks`
      std::vector<std::int64_t> bounds;                            // clip starts and ends, sorted, unique
      std::vector<std::pair<std::int64_t, std::int64_t>> moving;  // [start, end) a moving clip runs, merged
      // [start, end) of the clips that hold in a frame and may change from one to the next. The scene's own time is in
      // one frame for a whole shutter; a domain's may pass from one into another.
      std::vector<std::pair<std::int64_t, std::int64_t>> stepping;
    };
    std::vector<Track> tracks;
  };
  StaticPlan static_plan;
  void plan_static_path();
  /// The steps of `order` whose values change between instants t0 and t1 of one
  /// frame (ascending): those whose own inputs change, and those that wait on one. With `first`, the scene at t0, a node
  /// that chooses is asked of what it draws there; else of every drawing it has.
  std::vector<std::uint32_t> varying_steps(std::int64_t t0, std::int64_t t1, const EvaluatedScene* first = nullptr, bool frames = false) const;
  /// Whether what surfaces send on is another at instant `to` than as the frame that `from` lies in opens; and whether that frame, whose
  /// instants lie between the two, shows it change. Where nothing of the scene varies among them, shown or hidden, it doesn't: it goes on
  /// to what is there from the next frame on.
  bool sent_changes(std::int64_t from, std::int64_t to) const;
  bool sent_goes_on(std::int64_t from, std::int64_t to) const { return sent_changes(from, to) && !varying_steps(from, to).empty(); }
  /// The scene at each of a frame's shutter step `times` (FrameSteps): the first in full, each
  /// later one owning only the nodes of the varying steps, which it runs again over the
  /// first's; the first alone when no step varies (the others would equal it).
  void evaluate_steps(std::span<const std::int64_t> times, FrameSteps& out) const;
  /// The scene at each of `times` (ascending, of any frames): the first in full, and each later one with what varies among them run
  /// again. Of the nodes that `asked` leaves out, and that no other may read, a later one has the first's values. `begin` is told
  /// before the first which nodes any later one writes.
  void evaluate_stretch(std::span<const std::int64_t> times, std::span<const char> asked, const std::function<void(std::span<const char> written)>& begin,
                        const std::function<void(std::size_t k, const EvaluatedScene&)>& each) const;
  /// `steps`, evaluated for a frame that opens at `t`, with the opening's values (FrameSteps::opened): a scene of its own
  /// only where a step read there varies between it and the first step's instant.
  void evaluate_opening(std::int64_t t, FrameSteps& steps) const;
  /// The same with every later scene whole: the first's nodes with the later step's own over them.
  void evaluate_steps(std::span<const std::int64_t> times, std::vector<EvaluatedScene>& out) const;
  /// A scene with every node blank and no read taken, for `run_step`.
  EvaluatedScene blank_scene(std::int64_t t) const;
  /// `scene` made blank_scene(t) in place, its storage reused.
  void blank_into(std::int64_t t, EvaluatedScene& scene) const;
  /// Runs step `s` of `order` at `t` in `scene`, the clips `activation` leaves out left out.
  /// `formulas`: a worker's table of formula values (formulas.h), which gives the step's value where it
  /// holds it, the same bits; null: every value is evaluated here.
  /// `t` and `activation` are the scene's: a step of a node with time of its own runs at that (run_step_at).
  void run_step(const StepScene& scene, std::size_t s, std::int64_t t, const Activation& activation,
                FormulaTable* formulas = nullptr) const;
  void run_step_at(const StepScene& scene, std::size_t s, std::int64_t t, const Activation& activation,
                   FormulaTable* formulas) const;
  /// Node i's transform in its parent's frame at `t` (EvaluatedNode::local) from its
  /// evaluated properties `n`: T * R * Rz(angle) * K * S, a Glyph's item placement and the
  /// layout origin in force. The one list of the factors the world transform and a read in
  /// a frame compose (relative).
  Mat4 local_of(const EvaluatedNode& n, std::uint32_t i, std::int64_t t, const Activation& activation) const;
  /// Node n's transform in the coordinates of its ancestor-or-self `frame` (Read.frame):
  /// the locals of the nodes below `frame` down to n, each composed below the product
  /// above it (below()), top-down as the transform step composes the world transform, so
  /// that relative(n, kWorldFrame) is world(n) bit for bit; the identity for n = frame.
  /// From the nodes' properties alone: no transform step need have run.
  /// Each product it composes is kept in `scene.in_frame`, so a chain or a subtree costs
  /// one product per node in a state, whatever reads it.
  const Mat4& relative(const StepScene& scene, std::uint32_t n, std::uint32_t frame,
                       const Activation& activation) const;
  /// Node i's geometry and bounds at `t` into `n`, its evaluated node, whose Choice says what it draws; its trim and dash
  /// only when `ops` is set.
  /// `points`, `box`: an ExprPath's points at `t` where the caller has them (run_step), else null.
  void run_geometry(const StepScene& scene, EvaluatedNode& n, std::uint32_t i, std::int64_t t, const Activation& activation,
                    bool ops, const std::shared_ptr<EvaluatedPath>* points = nullptr,
                    const Bounds* box = nullptr) const;
  /// Node i of `scene` as it is where it draws drawing k (reads.h drawings_of) whatever its Choice holds, its transform
  /// with it; kShown: as it is. Its geometry is still to be made.
  EvaluatedNode as_drawing(const StepScene& scene, std::uint32_t i, std::int32_t k, const Activation& activation) const;
  /// `n`, node i as as_drawing gave it, with that drawing's points, its live reads taken into `scene`.
  void draw(const StepScene& scene, EvaluatedNode& n, std::uint32_t i, const Activation& activation, bool ops) const;
  /// Its transform in the coordinates of its ancestor-or-self `frame` (relative).
  Mat4 place_of(const StepScene& scene, const EvaluatedNode& n, std::uint32_t i, std::uint32_t frame,
                const Activation& activation) const;
  /// The points of `n`, node i, as they stand, before what run_geometry was not asked for: an inline path, or its path
  /// resource's; null for geometry without points (a surface, a group).
  std::shared_ptr<const EvaluatedPath> points_of(const EvaluatedNode& n, std::uint32_t i) const;
  /// Whether what node i draws at `n` is a curve sampled in cubics (reads.h LocalPath::traced).
  bool traced(std::uint32_t i, const EvaluatedNode& n) const;
  /// Takes the values of the reads `step` waits for into `scene`, in the state
  /// `activation` evaluates (a layout pose in a read in a frame follows it).
  void take_reads(const EvalStep& step, const StepScene& scene, const Activation& activation) const;
  /// The reads `step` takes at an instant: those it waits for, but of a node with alternates the drawn one's.
  std::span<const std::uint32_t> reads_taken(const EvalStep& step, const StepScene& scene) const {
    const NodePrep& p = nodes[step.node];
    if (step.kind != EvalStep::Kind::Geometry || p.alternates.empty()) return step.reads;
    return p.drawn(scene.node(step.node)).reads;
  }
  void take_reads(std::span<const std::uint32_t> reads, const StepScene& scene, const Activation& activation) const;
  /// The box of a box read `e` (all six components), as take_reads takes it.
  std::array<double, 6> read_box(const ReadEntry& e, const StepScene& scene, const Activation& activation) const;
  /// One read's value, from the steps it waits for having run in `scene`: a read the package
  /// does not declare (the external step stage, step_bake.h) is taken through this, as
  /// take_reads takes a declared one.
  double read_value(const ReadEntry& e, const StepScene& scene, const Activation& activation) const;
  /// Read `r`'s number of a rig, what its inputs read having been taken.
  double rig_number(std::uint32_t r, const StepScene& scene) const;
  /// The base value of node `node`'s `property` at `t`: what holds where no clip of its track
  /// is in force or held, and what a clip that starts from the current value with no
  /// predecessor starts from: the node's value as it sets it, its reads taken from `scene`.
  void base_value(std::uint32_t node, schema::PropertyId property, std::int64_t t, const StepScene& scene,
                  Vec4& out) const {
    const NodePrep& p = nodes[node];
    if (p.footage && p.footage->own_clock && property == schema::PropertyId::SampleTime) {
      out = {p.footage->view ? 0 : p.footage->clip.slot_seconds(grid.frame_at(t))};
      return;
    }
    read(p.base[std::size_t(property)], t, scene.reads, property_info(property)->components, out);
  }

  // captures.cpp: what a clip computes once (captures.h).
  /// A clip's start (from the current value) and end values.
  const Vec4& start_of(const TrackEval& tr, const ClipEval& c) const;
  const Vec4& end_of(const TrackEval& tr, const ClipEval& c) const;
  /// Whether some opacity that a surface is drawn with, its own or one above it, is below 1 whenever it rests: as it is
  /// stated, and where each clip on it leaves it. What a formula of time gives is not looked at, and counts as 1.
  bool never_opaque(std::uint32_t node) const;
  /// A clip's captured read values, parallel to its ClipGraph::Clip::captured.
  const ClipMemo& captures_of(const TrackEval& tr, const ClipEval& c) const;
  /// A clip's captured reads (Composition.reads indices), empty when it has none.
  const std::vector<std::uint32_t>& captured_reads(const TrackEval& tr, const ClipEval& c) const;
  /// Takes into `scene` the live reads of clip `c` of `tr`, or of its base when `c`
  /// is null: the reads of the value in force (ClipGraph::in_force).
  void take_in_force(const TrackEval& tr, const ClipEval* c, const StepScene& scene,
                     const Activation& activation) const;
  /// A WarpClip's geometry at `t` inside its span, its live reads taken into `scene`; and after it.
  std::shared_ptr<const EvaluatedPath> warp_at(const TrackEval& tr, const ClipEval& c, std::int64_t t,
                                               const StepScene& scene, const Activation& activation) const;
  std::shared_ptr<const EvaluatedPath> warp_end(const TrackEval& tr, const ClipEval& c) const;
  /// The drawing a WarpClip of a node that chooses began on: it warps no other.
  std::int32_t warp_drawing(const TrackEval& tr, const ClipEval& c) const;
  /// A fixed-map warp's points (ClipEval::warp_fixed): one path for the clip and its
  /// hold, from its captures, with no evaluation of the scene at another instant.
  std::shared_ptr<const EvaluatedPath> fixed_warp(const TrackEval& tr, const ClipEval& c) const;
  /// Computes `m` if it is not yet, and first everything it needs (not recursively).
  void ensure(const Memo& m) const;
  bool made(const Memo& m) const;
  void make(const Memo& m) const;  // `m`, its needs made
  void make_start(const TrackEval& tr, const ClipEval& c) const;
  void make_end(const TrackEval& tr, const ClipEval& c) const;
  void make_captures(const TrackEval& tr, const ClipEval& c) const;
  void make_warp_end(const TrackEval& tr, const ClipEval& c) const;
  /// A shared state dropped from `states`: its scene back to `scratch` when no
  /// computation still holds it.
  void recycle(std::shared_ptr<SharedState> st) const;
  /// Runs computation `m`, a clip's or an outline's: what it needs first, then its steps in
  /// its state, and `take` on that scene, which other computations share: it writes no node.
  void in_state(const Memo& m, const std::function<void(EvaluatedScene&, const Activation&)>& take) const;
  // outline_capture.cpp: a captured outline's two computations, and outline `k` made.
  void make_places(std::uint32_t k) const;
  void make_outline(std::uint32_t k) const;
  const OutlineMemo& outline(std::uint32_t k) const;
  /// The computations `plan` needs, made.
  void ensure_needs(const ClipGraph::Plan& plan) const;
  /// `take` on a scene in which the steps of `m`, a layer's computation, have run.
  void at_moment(const Memo& m, const std::function<void(EvaluatedScene&)>& take) const;
  Memo memo_of(const TrackEval& tr, const ClipEval& c, Memo::Kind kind) const;
  /// Drops every value computed since creation that a node's layout origin can change: what each
  /// clip took once (ClipMemo), which walks have their needs made, and the instants' shared states;
  /// it costs what was made since it last ran (`taken`), nothing the size of the scene.
  /// What is kept does not depend on a placement: a curve's samplings and a slot's placed paths are
  /// keyed by the values they were made from, and which memos a state needs is the clips' spans'.
  /// A value kept between queries that a placement can change must be dropped here.
  void forget_instants();
  /// What forget_instants drops: each clip's memo made in part, and each walk marked ensured.
  struct Taken {
    std::mutex mutex;
    std::vector<Memo> memos;
    std::vector<std::shared_ptr<const ClipGraph::Walk>> walks;
  };
  mutable Taken taken;
  /// Whether some frame state can need `m` (SceneEvaluator::clip_memo), from the set
  /// found once, when first asked: what the states select, closed under ClipGraph::plan.
  bool needed(const Memo& m) const;
  mutable std::once_flag needed_once;
  mutable std::set<std::tuple<std::uint32_t, std::uint32_t, int>> needed_memos;
};

/// A clip's captured values written over its captured reads in `reads` for the
/// lifetime of this object, then the values there before restored.
class CapturesIn {
 public:
  CapturesIn(const SceneEvaluator::Impl& e, const TrackEval& tr, const ClipEval& c, std::span<double> reads);
  ~CapturesIn();
  CapturesIn(const CapturesIn&) = delete;
  CapturesIn& operator=(const CapturesIn&) = delete;

 private:
  std::span<double> reads_;
  const std::vector<std::uint32_t>* captured_;
  std::vector<double> saved_;
};

/// A clip's end value (bake.h's rule) from the value it starts from, with `reads`
/// (its captures in place) at its end (scene.cpp).
void end_value_of(const TrackEval& tr, const ClipEval& ce, const Vec4& start_value,
                  std::span<const double> reads, Vec4& out);
/// Whether SceneEvaluator::snapshot takes the static path (K1.e, on by default) or the
/// reference path: every shutter step evaluated in full and the overlay's steps
/// compared by canonical encoding, as before it. The same bytes and diagnostics
/// either way; for tests (static_path_test.cpp), which compare the two.
void set_static_path(bool on);

/// A path's points narrowed to float32 as the snapshot writes an InlinePath
/// (frame_snapshot.cpp): a segment with a point float32 does not hold is left out. Into `g`, whose
/// vectors keep the room they have, or by value.
void narrowed_path(const EvaluatedPath& p, S::InlinePathT& g);
S::InlinePathT narrowed_path(const EvaluatedPath& p);
/// One point as narrowed_path narrows each: each coordinate cast to float32. A writer that
/// stores a trail's head point by itself (N1) narrows it so, and equals the narrowed path there.
inline S::Vec2f narrowed_point(double x, double y) { return S::Vec2f(static_cast<float>(x), static_cast<float>(y)); }
/// Node i's Path as the snapshot draws it (frame_snapshot.cpp), before narrowed_path: a
/// clipped curve (NodePrep::clipped) cut to the box about the view through its world
/// transform (curve_clip.h), else its evaluated path itself. The scene keeps the whole
/// curve for every reader; only the drawing is cut. `to_scene`: the draw's scene map
/// (draw_scene_map), which the clip's weld tests a cut subpath's ends through (curve_clip.h).
/// Where `bounds` is given, it receives the drawn path's bounds (clip_curve's `cut_bounds`;
/// the node's local bounds for a path drawn as it is). Where `seams` is given, it receives the
/// cut's seams (clip_curve's), which a writer keeps wherever it keeps the cut, for
/// RebaseInput::seams; none for a path drawn as it is.
std::shared_ptr<const EvaluatedPath> drawn_path(const SceneEvaluator::Impl& e, const EvaluatedNode& n,
                                                std::uint32_t i, const curve::Affine& to_scene,
                                                Bounds* bounds = nullptr, std::vector<CutSeam>* seams = nullptr);
/// The map the stroker's coincidence test reads for an overlay draw (curve::scene_map), as each
/// snapshot writer writes it: the draw's scene map where it carries one (a node under the view
/// group: `relative`, the locals below the group composed, Impl::relative), else its transform;
/// either one's 2D affine narrowed once to float32. Both writers write Draw2D.scene_map from it
/// and pass it to drawn_path, so what the clip's weld tests and what the stroker reads cannot
/// drift; and every reuse of a cut keys on it by its bits.
curve::Affine draw_scene_map(const Mat4& transform, const Mat4* relative);
/// The half extents of the box drawn_path cuts what `drawn` draws to: curve_clip_half_extents for the
/// composition's frame, grown by the reach of the stroke the snapshot writes (its width,
/// in frame units, as the writer writes it, halved, times its join's or cap's factor).
std::array<double, 2> drawn_half_extents(const SceneEvaluator::Impl& e, const StrokeValues& s, const SourcePrep& drawn);
/// The reach of a stroke as the snapshot writes it, frame units: its width as float32,
/// halved, times its join's or cap's factor (a Miter join's limit, sqrt 2 for a square cap, else 1).
/// Both read of the node's evaluated values only `s` (StrokeValues, scene.h), and its
/// prepared join, cap and miter limit: `drawn`, the source it draws (NodePrep::drawn).
double stroke_reach(const StrokeValues& s, const SourcePrep& drawn);
/// Whether the snapshot cuts a clipped curve once within a frame while its path and world are
/// unchanged between shutter steps (on by default), or at every step: the same bytes either
/// way; for tests (curve_clip_test.cpp), which compare the two. And the number of times
/// drawn_path has entered the clip, for tests that count them.
void set_clip_reuse(bool on);
std::uint64_t clip_entries();

/// K5.d (C3 V7): an overlay draw of a node under the view group is written in its plain form
/// (as before K5.d) or re-based (frame_snapshot.cpp draws(): cut to a box about the view in
/// double, its points written less q0 and its maps composed with T(q0)), by whether its
/// magnitude exceeds kRebaseM0 frame units. The magnitude of a draw whose 2D world is `a`
/// (affine2's order) and whose plain geometry has local bounds `b`:
/// max over frame axes i of (sum_k |A_ik| P_k + |t_i|), P_k the largest |coordinate k| of `b`:
/// the largest magnitude float32 carries for that draw on a frame axis. NaN where `b` is
/// empty or a term is NaN (the comparison then keeps the plain form).
inline constexpr double kRebaseM0 = 0x1p10;
/// The q0 a re-based draw is written about (frame_snapshot.cpp): the local point `world` draws at
/// the frame's centre, clamped axis by axis into `b`: the cut geometry's bounds, and for a stroke
/// with seams (RebaseInput::seams) the bounds of each seam's closing piece as the stroke's cut
/// keeps it, whatever the seam's decision (b not empty). So the anchor never depends on a seam's
/// decision.
std::array<double, 2> rebase_anchor(const Mat4& world, const Bounds& b);
inline double overlay_magnitude(const std::array<double, 6>& a, const Bounds& b) {
  if (b.empty()) return std::numeric_limits<double>::quiet_NaN();
  const double px = std::max(std::abs(b.min[0]), std::abs(b.max[0]));
  const double py = std::max(std::abs(b.min[1]), std::abs(b.max[1]));
  const double mx = std::abs(a[0]) * px + std::abs(a[2]) * py + std::abs(a[4]);
  const double my = std::abs(a[1]) * px + std::abs(a[3]) * py + std::abs(a[5]);
  return std::isnan(mx) || std::isnan(my) ? std::numeric_limits<double>::quiet_NaN() : std::max(mx, my);
}

/// K5.d's switch, its cheap half: true where a 2D overlay draw under the view group keeps its plain
/// form, from its world's 2D affine (affine2's order) and the bounds of what the plain form writes
/// (RebaseInput::bounds' contract). NaN keeps plain. It knows no form: a caller uses it under
/// RebaseForm::Switch only, before looking up any geometry, and asks decide_rebase where it is false.
inline bool overlay_keeps_plain(const std::array<double, 6>& world, const Bounds& bounds) {
  return !(overlay_magnitude(world, bounds) > kRebaseM0);
}

/// Everything decide_rebase reads, all of it the caller's.
struct RebaseInput {
  /// The draw's transform's 2D affine, in affine2's order (m0, m1, m4, m5, m12, m13): whichever
  /// product the caller composes (the snapshot: the node's world). Nothing else of a Mat4 is read.
  std::array<double, 6> world{};
  /// The bounds of the geometry the plain form writes: for a clipped plot, its cut's, as the clip
  /// takes them while it writes the cut (clip_curve's `cut_bounds`: the node's local bounds when
  /// the cut is the path itself); otherwise the node's local bounds. A cut plot's local bounds in
  /// their place would flip the form at exactly kRebaseM0. They are the cut's as written: no
  /// rectangle derived from the node's bounds and the clip's box stands in for them, since the
  /// points the clip places can pass both, by its placement error (curve_clip.h).
  Bounds bounds;
  /// The source's doubles: exactly one of `path` (a drawn path) and `data` (a resource's PathData,
  /// read in place and copied only past the cull) is non-null; both null answers Plain, and so does
  /// a path that is not drawable, so the plain form records it.
  const EvaluatedPath* path = nullptr;
  const S::PathData* data = nullptr;
  /// A clipped plot's seams (clip_curve's `seams`, kept by the writer with the cut `path` is): the
  /// subpaths of `path` whose closure decide_rebase decides again at the re-based scale. Empty for
  /// any other draw. Read only within decide_rebase, while the caller holds their owner.
  std::span<const CutSeam> seams;
  /// The draw's scene map in double, affine2's order: the view map (the relative transform under
  /// the view group, Impl::relative), filled at every call. A Written draw's `scene_map` is it
  /// composed with T(q0) (rebased_affine); decide_rebase reads it for the seams' decisions.
  std::array<double, 6> to_scene{};
  bool fill = false, stroke = false;  // whether each draw shows (the caller's opacity and width gates)
  double soft = 0;                    // how wide the fill's edge is, in the draw's own units (EvaluatedEdge::widest)
  double reach = 0;                   // the stroke's: stroke_reach's value
  std::array<double, 2> frame_size{};
  RebaseForm form = RebaseForm::Switch;  // the tests force the other two; Plain answers Plain, no work
};

/// What K5.d writes for one node's draws at one step. Its counts are the caller's to take: the draws
/// past the switch (Impl::rebase.switched) are fill + stroke unless the form is Plain; the culled,
/// the parts Culled; the re-based, the parts Written.
struct RebaseDecision {
  enum class Form : std::uint8_t {
    Plain,            // below the switch (NaN included), a world with an entry that is not finite, no
                      // source, or RebaseForm::Plain: the plain form, no part
    PlainPastSwitch,  // past the switch but refused (a stroke's reach past float32's, or the fill's
                      // cut refusing a subpath): the plain form for the whole draw, its stroke too
    Rebased,          // past the switch: each draw that shows is Culled, Empty or Written
  } form = Form::Plain;
  /// The outcomes that occur (the struct can hold others; decide_rebase returns none of them): no
  /// part under Plain and PlainPastSwitch; under Rebased: Absent where that draw does not show;
  /// Culled where its bounds miss its box (a stroke's box holds the fill's, so a culled stroke has
  /// its fill culled or absent); Empty where its cut, or the cut narrowed, holds nothing (written
  /// nowhere, counted neither culled nor re-based); Written otherwise. Any other pair can occur,
  /// both Culled (the draw absent from the frame) and both Empty included.
  enum class Part : std::uint8_t { Absent, Culled, Empty, Written };
  struct Draw {
    Part part = Part::Absent;
    S::InlinePathT points;        // Written: the cut less q0, narrowed (narrowed_path), not empty
    std::array<double, 2> q0{};   // its anchor: the frame centre's local point clamped into the cut
                                  // and its seams' closing pieces (rebase_anchor)
  } fill, stroke;
};

/// K5.d's whole order for one node at one step, pure (values in, values out; no state; any thread):
/// the form; the source; the magnitude test (Switch only); a world entry that is not finite; the
/// stroke's reach; the cull, on `bounds` (for the stroke, united with each seam's closing piece),
/// against the fill's box and the stroke's (2H, and 2H + r, about the frame's centre); the fill's
/// cut, whose refusal makes the whole draw PlainPastSwitch; the stroke's cut; each cut's anchor
/// (rebase_anchor); for the stroke, each seam's closure by the stroker's test on its ends re-based
/// and narrowed (curve_clip.h rebased_seam_closes), unless what the view cut leaves of its closed
/// form's run would give the draw a chord that can reach the frame (rebased_seam_shows_chord), and
/// where that differs from the plain form's, the seam's subpath recut (recut_seams) before the
/// stroke is cut again; the points re-based and narrowed. A writer composes a
/// Written draw's `transform` = world T(q0) and `scene_map` = relative T(q0) with rebased_affine.
RebaseDecision decide_rebase(const RebaseInput& in);
/// `a` (affine2's order) composed with T(q0), in double.
std::array<double, 6> rebased_affine(const std::array<double, 6>& a, const std::array<double, 2>& q0);

/// Whether a ParametricCurve that varies by its reads alone takes its last sampling
/// again when the values it was sampled from are the same bits (NodePrep::LastSampling,
/// on by default), or samples at every instant, as before it. The same bytes either
/// way; for tests (curve_reuse_test.cpp's cost row), which time the two.
void set_curve_reuse(bool on);
/// The number of times the scene evaluator has sampled a ParametricCurve (sample_curve, in any
/// evaluator of the process), for tests that count samplings.
std::uint64_t curve_samplings();
/// How often a curve was cut for a run of frames (Impl::timed_cuts), since the process began. For tests.
std::uint64_t curves_cut();

/// subtree_box (reads.h) over a step's scene, as take_reads takes a box read.
std::array<double, 6> subtree_box(std::uint32_t node, bool anchors, const StepScene& scene,
                                  std::span<const std::vector<std::uint32_t>> children,
                                  const std::function<std::optional<LocalPath>(std::uint32_t)>& path,
                                  const std::function<const Mat4&(std::uint32_t)>& in_frame);

/// The memos and walks forget_instants has dropped on this thread, for tests that count its work.
std::uint64_t instants_dropped();
/// Places `node` by these rows from now on, in place of its Baked.layout and layout_travel rows (all
/// of them: poses by frame, travels by start and disjoint, as creation leaves them): every answer is
/// then a fresh evaluator's on the package with those rows baked, at the cost of the values already
/// made at an instant and not of a creation. For the range evaluator, which places many nodes in turn
/// (range.h place); not for an evaluator that realizes snapshots (the static path's plan is of the
/// rows it was created with) nor the step stage's, and no other thread may be asking.
void set_layout(SceneEvaluator& scene, std::uint32_t node,
                std::vector<std::pair<std::int64_t, std::array<double, 2>>> poses,
                std::vector<NodePrep::Travel> travels);
/// The evaluator's prepared state, for tests (scene.cpp).
const SceneEvaluator::Impl& impl_of(const SceneEvaluator& e);
/// For tests: K5.d's form for `e`'s snapshots, and its counts (Impl::rebase).
inline void set_rebase_form(const SceneEvaluator& e, RebaseForm form) {
  impl_of(e).rebase.form.store(form, std::memory_order_relaxed);
}
inline std::uint64_t rebased_draws(const SceneEvaluator& e) {
  return impl_of(e).rebase.rebased.load(std::memory_order_relaxed);
}
inline std::uint64_t culled_draws(const SceneEvaluator& e) { return impl_of(e).rebase.culled.load(std::memory_order_relaxed); }
/// The draws past the switch: counted at the decision, whatever is then written (none, culled,
/// re-based, or plain again where the fill's cut refuses).
inline std::uint64_t switched_draws(const SceneEvaluator& e) {
  return impl_of(e).rebase.switched.load(std::memory_order_relaxed);
}

/// What a Brightness multiplies light by.
inline double light_value(double v) { return v < 0 ? 0.0 : v; }
/// The 2D affine [a b c d e f] of a world matrix's x and y (z dropped).
std::array<double, 6> affine2(const Mat4& m);
Mat4 multiply(const Mat4& a, const Mat4& b);
Mat4 inverse(const Mat4& m);
/// A node's transform composed below the product `above` of the transforms above it, or
/// its `local` alone where nothing is above (a root's world, or the first node below a
/// read's frame): the one step of composition the world transform and a read in a frame
/// share (SceneEvaluator::Impl::relative).
inline Mat4 below(const Mat4* above, const Mat4& local) { return above ? multiply(*above, local) : local; }

}  // namespace palladion::eval
