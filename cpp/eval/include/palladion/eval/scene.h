// Scene evaluation (C1 FD6; root I3): a built package at any time, in any order,
// with no Python and no GPU. Two levels:
//
// - EvaluatedScene(t): view-independent and float64. Per node, its world transform,
//   every property's value, its visibility and opacity through its ancestors, its
//   resolved embedding and radiometric domain, its geometry (a resource hash, or
//   arrays evaluated for this instant) and the bounds of that geometry. Lint and the
//   layout dump read it.
// - FrameSnapshot(frame, shutter steps): the view-realized payload of one frame's
//   shutter interval, narrowed to float32 (snapshot.fbs), in its one encoding
//   (validate_snapshot), which keys.h hashes into the frame key.
//
// Any frame is a pure function of (package, time): a SceneEvaluator holds
// what it derived from the package at creation, plus, computed at first use, the
// start and end values of clips whose values read another node (C3 AD6). Each of
// those is the value at the clip's own solved instant, evaluated from the package
// alone, never from the frame that asked; so frames come out
// identical in any order, from any number of evaluators, from several threads and
// from a fresh process.
//
// Time (FD6, binding). Absolute time enters only through an explicit Time leaf. A
// clip is evaluated at clip-local time, t - t_start in integer Flicks, converted to
// seconds or to progress only after the subtraction; a bake is sampled at
// domain-local Flicks. A ProgressClip's Param n+1 (n the property's components) is
// that elapsed time, (t - start) Flicks / 705,600,000 seconds, at each shutter step's
// own t; its end value takes it at the clip's length in seconds; and an expression
// reading it is time-varying, never static (C3 AD13). Every frame is a whole number of Flicks (the build refuses
// any other rate), so a beat shifted by whole frames sees the same clip-local times
// and keeps its keys.
//
// Track semantics on the solved spans (root I3, tracks.h): a clip spans [start, end)
// in Flicks. The absolute layer takes the clip that spans t, else the end value of
// the latest absolute clip that ended at or before t (by end, then start), else the
// base value. Each additive clip adds its value while it runs and its end value
// after it ends (an additive shift stays shifted), and nothing before it starts. A
// released clip (Clip.release) holds nothing: from its end, on either layer, the
// property is what it would be without it. A
// clip's end value is the one the build used (bake.h): a Tween's from + (to - from) *
// rate(1) with its values read at the end's time, an ExprClip at its clip-local
// length, a ProgressClip at progress 1 with the captures it took at its start
// (captures.h) and its elapsed parameter at the clip's length in seconds, a Spring's
// bake at its length; a from_current() Tween and a
// ProgressClip start from their predecessor's end value, or from the base value at
// their own start.
//
// An instant t has three states, in Manim's order (C3 AD7, captures.h). S1, the left
// limit: every clip that ends at t at its end value (a released clip is already
// absent there: the hold or base under it shows), and every clip that starts at t
// left out, zero-length steps included. S2, the steps applied: S1 with the
// zero-length steps at t applied, in the order of what they read. S3, what a frame
// shows: S2 with the clips of positive length that start at t active. A clip left
// out leaves an absolute property at its current value and adds nothing on the
// additive layer. evaluate(t) is S3; evaluate_in(t, LeftLimit) is S1 and
// evaluate_in(t, StepsApplied) is S2. An end value takes its live reads in S1 of its
// end instant and is then held, so a clip is continuous from the left at its end;
// the frame there shows it with whatever starts there. A clip's start, its current
// value and its captures read S2 of its start instant; a zero-length step reads its
// live reads in S2, with the steps it reads applied. The reading clip is always left
// out.
//
// The local transform is T * R * Rz(angle) * K * S (package.fbs PropertyId), the world
// transform parent world * local. Opacity multiplies down the tree; a Visible of 0
// hides a subtree, and so does a hidden parent of the node it is ordered by (package.fbs
// Node.order_by). An Inherit embedding takes the parent's, Screen at a root; an
// Inherit domain takes the parent's, and at a root the kind's own: SceneReferred for
// a Surface, DisplayReferred for 2D content and in-world cards.
//
// A node with time of its own, and all below it, is evaluated at that time (package.fbs Node.shown_frame states what that
// means; eval/src/own_time.h how it is done).
#pragma once
#include <algorithm>
#include <array>
#include <concepts>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "palladion/eval/time.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"
#include "palladion/ir/soft_reach.h"

namespace palladion::eval {

/// Column-major 4x4 acting on column vectors: m[column * 4 + row].
using Mat4 = std::array<double, 16>;

/// A frame's shutter as it is drawn: the first `angle` / 360 of the frame in `steps` equal parts, each shown as it is in
/// its middle; one step shows the frame's start. They travel together, since steps alone do not say when they are.
struct Shutter {
  std::uint32_t steps = 1;
  std::uint32_t angle = 360;  // whole degrees, 1 to 360; 360 is the whole frame
  static Shutter of(const schema::PresetSettingsT& settings);
  /// Why no frame can be drawn with it; empty when one can.
  std::string fault() const;
  bool operator==(const Shutter&) const = default;
};

/// Writes into a preset's settings what is drawn for the shutter a caller asks for, 0 being "not given". The one place
/// that chooses the steps of motion blur: called where a preset is resolved, before its key is taken, so the key covers
/// what is drawn. An angle alone leaves the method to the engine: eight steps, whose moving 3D the frame loop on Linux
/// looks up in two views (daemon/jobs/src/loop_request.cpp, which has a finished video's default too). Steps alone cover
/// 180 degrees. One step shows the frame's start whatever the angle, so it is always the whole frame's, and has the key of
/// no blur.
void choose_shutter(schema::PresetSettingsT& settings, std::uint32_t steps, std::uint32_t angle);

/// The instant that step `step` of `frame`'s shutter shows: the middle of its part, floor((2 step + 1) * angle * frame
/// length / (720 * steps)) after the frame's start, and so before the next frame's at any angle. One step shows the
/// frame's start. The shutter's opening is the frame's start whatever its steps: what a frame has once and not for each
/// step is read there (FrameSnapshot, cpp/eval/src/frame_snapshot.cpp), so it is the same under any shutter.
std::int64_t step_time(const FrameGrid& grid, std::int64_t frame, const Shutter& shutter, std::uint32_t step);

inline constexpr std::size_t kPropertyCount = std::size_t(schema::PropertyId::MAX) + 1;

/// An axis-aligned box in world coordinates (frame units for Screen content). Empty
/// only when there is no geometry; an extent is infinite where the geometry is
/// unbounded (a surface through a pole).
struct Bounds {
  std::array<double, 3> min{std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(),
                            std::numeric_limits<double>::infinity()};
  std::array<double, 3> max{-std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
                            -std::numeric_limits<double>::infinity()};
  bool empty() const { return !(min[0] <= max[0]); }
};

/// A local box's bounds through `m`, axis by axis: each axis sums the local extents its
/// matrix row weighs, skipping zero weights, so an infinite extent (unbounded geometry)
/// stays infinite where it reaches and makes no NaN where it does not.
Bounds world_bounds(const Bounds& local, const Mat4& m);

/// Path data evaluated for an instant: PathVerb values, and x, y per point in local units.
struct EvaluatedPath {
  std::vector<std::uint8_t> verbs;
  std::vector<double> points;
  /// False when the points are not shown to be what the package means, for `refusal`'s reason.
  bool complete = true;
  enum class Refusal : std::uint8_t {
    /// A curve's sampling ran out of its limits (plot.h sample_curve: a budget of segment
    /// visits per piece, a depth of bisection, and no parameter left between a segment's ends).
    /// The points are the best it came to, `loose` says how good that is, and they are drawn, with
    /// PLOT_APPROXIMATE for the frame, or PLOT_EMPTY where the curve has none (loose_curves.h). What is made
    /// from such a path keeps this.
    Unresolved,
    /// A ParametricCurve's partial trim under a Warp clip, active or held (C3 V7): the trim is
    /// measured on the curve's parameter (package.fbs TrimMode), which this evaluator does not
    /// keep through a warp's capture (PLOT_TRIM_UNDER_WARP). Set by run_geometry alone.
    TrimUnderWarp,
    /// More than the 2^20 dashes a path may have (curve/dash.h): none of them is laid (PLOT_UNRESOLVED).
    Dashes,
  };
  Refusal refusal = Refusal::Unresolved;  // read only where `complete` is false
  /// None, or for each point the stroke's width there as a share of StrokeWidth (resources.fbs PathData).
  std::vector<double> widths = {};
  /// Of an Unresolved curve: how far it is from its points, and where.
  struct Loose {
    /// No finite point of it was found at this instant: a frame that shows it draws nothing of it. Set by
    /// run_geometry, on a sampling of the curve's whole range.
    bool nothing = false;
    /// The farthest the curve may be from the line drawn (infinite: no bound is known), and the
    /// farthest it was found at the points looked at between those drawn. From sample_curve in the
    /// curve's units; on an evaluated node as shares of the frame's height, up to twice too large
    /// (the sampling is shared by every scale in an octave, and so is what it says).
    double bound = 0, seen = 0;
    double t0 = 0, t1 = 0;  // the curve's parameters between which every such part lies
    bool operator==(const Loose&) const = default;
  };
  Loose loose;
  /// Where its curves were cut into shorter ones, how many each became (package.fbs PathVerbs.pieces); null where none
  /// was. The path operations (path_ops.h) cut and warp by it, and a captured outline pairs by it (outline_capture.h).
  /// What a dash makes has none.
  std::shared_ptr<const std::vector<std::uint32_t>> pieces = nullptr;
  /// Whether it has a line, not single points alone.
  bool joined() const {
    return std::any_of(verbs.begin(), verbs.end(), [](std::uint8_t v) { return v != std::uint8_t(schema::PathVerb::MoveTo); });
  }
  /// Whether its points may be drawn: they are the curve, or as near as its sampling came, or it has none.
  bool drawable() const { return complete || refusal == Refusal::Unresolved; }
};

class LooseCurves;  // loose_curves.h

/// The diagnostic a frame is refused with where it reads a path that is not complete and not
/// drawable, for `why` at `time` (Flicks): its code, and its message after "frame F, node N: "
/// (loose_curves.h settle_incomplete). bake_outlines, which refuses an end of a captured outline,
/// names the same two codes in words of its own (outline_capture.h).
struct PathRefusal {
  const ir::DiagnosticCode& code;
  std::string text;
};
PathRefusal path_refusal(EvaluatedPath::Refusal why, std::int64_t time);

/// A node's geometry at an instant.
struct NodeGeometry {
  enum class Kind : std::uint8_t {
    None,          // a group, container, camera or light
    PathResource,  // a PathData resource of the package: a Path2D's, a Glyph's outline, or a Text's or
                   // Equation's outlines; under a trim, where it is the whole range (path_ops.h draws_as_source)
    Path,          // evaluated for this instant: a ParametricCurve, a SampledCurve, an ExprPath, a LinearPath or
                   // a warp, or a path trimmed or dashed; a LatticeLines' constant read path (its drawn
                   // lines are the snapshot's, lattice_lines.h). A Screen curve that cannot show a fill and has
                   // no dash has its drawn points, after any trim, cut to a box about the view through its
                   // world transform (curve_clip.h): by the snapshot alone, never here, so every reader of
                   // the scene sees the whole curve
    Mesh,          // a MeshData resource of the package
    Kernel,        // a ParametricSurface: an ExprGraph resource the evaluator derived (resource())
    Shape,         // a SampledMesh: `resource` is its ShapeMesh, and `along` where it stands along its samples; or a
                   // SkinnedMesh: `resource` likewise, and `bent` what its rig makes of it
    Trail,         // a StepTrail (C3 V7, trail.h): a range of its polyline (`resource`, Baked.trails'), not
                   // its points: segments `first`..`last` (nothing when `last` is 0), then the head point's
                   // LineTo where `head` is set; drawn by its hash where whole, else materialised
  };
  Kind kind = Kind::None;
  ir::Hash resource;                          // PathResource, Mesh, Kernel, Trail
  std::shared_ptr<const EvaluatedPath> path;  // Path: shared while it does not change
  // Trail (trail.h): the range, its head point, and the drawn window's box in local units, head
  // included, for a trail some box read of the package names (empty otherwise; NaN for a trail not
  // baked yet, EvaluatorOptions::defer_missing_bakes). Its local bounds are the whole polyline's.
  std::uint64_t first = 0, last = 0;
  bool head = false;
  std::array<double, 2> head_point{};
  Bounds window_bounds{};
  double along = 0;  // Shape: in samples from the first; between two of them the share of the way is its fraction
  /// Shape of a SkinnedMesh: what its skin's stages take, each joint's matrix (twelve numbers) and then the others. `along` is then 0.
  std::shared_ptr<const std::vector<float>> bent;
};

/// A definition as its user paints with it at an instant (package.fbs PaintUse), a gradient's degenerate cases taken as
/// SVG 2 has them.
struct EvaluatedPaint {
  static constexpr std::uint32_t kNone = 0xFFFFFFFFu;  // no node
  enum class Kind : std::uint8_t {
    None,   // nothing is painted
    Solid,  // one colour everywhere: `color`
    Linear,
    Radial,
    Soft,   // the blurred picture of node `source`, whose space `place` takes on
    Image,  // the image `image`, whose unit square `place` takes on
    Form,   // light on a form: `form`, over `color`
    Field,  // the light between the sets of `field`; `stops`, `interpolation`, `premultiplied` and `place` are its too
    Shader,  // Shader node `source`, whose own space `place` takes on; `box` is the user's
  };
  struct Stop {
    double place = 0;              // in [0, 1], never falling
    std::array<double, 4> color{};  // sRGB-encoded, straight alpha
    bool operator==(const Stop&) const = default;
  };
  /// A FieldPaint's sets, without those of weight 0, and what is added to their mix.
  struct FieldSet {
    ir::Hash picture;
    std::uint8_t distance = 0, softness = 255;
    double weight = 0, low = 0, high = 1, softness_high = 0;
    bool operator==(const FieldSet&) const = default;
  };
  struct Field {
    double from = -.5, to = .5, width = 1, height = 1, offset = 0, softness = 0;
    std::vector<FieldSet> sets;
    ir::Hash grain;  // zero: none
    std::array<double, 6> grain_place{1, 0, 0, 1, 0, 0};
    std::array<std::uint32_t, 2> grain_size{};
    schema::Spread grain_u = schema::Spread::Pad, grain_v = schema::Spread::Pad;
    double grain_strength = 0;
    bool keeps_width = true;
  };
  /// A FormPaint's (package.fbs): its form as the marks stand, four numbers each, and its lights, their lamps in the form's
  /// space and their gains with the lamps'. `place` takes that space on. All finite, but the marks of a piece that isn't there.
  struct FormPiece {
    schema::FormShape shape = schema::FormShape::Capsule;
    std::uint32_t from = 0, to = 0;
    double flat = 1;
    ir::Hash picture;
    std::uint8_t channel = 0;
    std::array<double, 6> place{1, 0, 0, 1, 0, 0};
    double width = 1, height = 1, low = 0, high = 1;
    /// Whether it is there, by the marks' radii.
    bool there(std::span<const double> marks) const {
      return shape == schema::FormShape::Plane || shape == schema::FormShape::Picture || (marks[4 * from + 3] >= 0 && (shape == schema::FormShape::Swell || marks[4 * to + 3] >= 0));
    }
  };
  struct FormLight {
    std::vector<Stop> stops;
    schema::Interpolation interpolation = schema::Interpolation::Encoded;
    bool premultiplied = false, far = false, add = false;
    double from = -.5, to = .5, cut = 0, rim_from = 0, rim_to = 0, grain = 0;
    std::array<double, 3> lamp{};
    double at = 0, softness = 0, gain = 1, reach = 0;
    /// Its colour comes from that of `Form::base`, by `factor` in linear light, and its stops give their alpha alone.
    bool on_base = false;
    std::array<double, 3> factor{1, 1, 1};
    double sheen = 0;
    double shadowed = 0;
    std::uint32_t node = 0;  // the lamp's
  };
  /// What shades it: a form, its capsules alone, as its marks stand. `place` takes its space to that of the form it shades,
  /// where a height is the square root of that map's area times as much and `rise` more; `alpha` is how much of it is there.
  /// Or in place of a form the `picture` of a node, a Soft paint, that lies `rise` over that form's plane, or where it `lies` over each
  /// place of the form, with a shadow no longer than `far` where that isn't 0. It takes the light that it covers, or as an `inverse` the
  /// rest, whose picture may be of nothing; that of `lamp`, a node, where it has one, and then with `over_all` a place that is higher
  /// than it is as if right under it.
  struct FormCaster {
    std::shared_ptr<const std::vector<FormPiece>> pieces;
    std::shared_ptr<const EvaluatedPath> marks;
    std::array<double, 6> place{1, 0, 0, 1, 0, 0};
    double rise = 0, alpha = 1;
    std::shared_ptr<const EvaluatedPaint> picture;
    bool lies = false;
    double far = 0;
    bool inverse = false;
    std::uint32_t lamp = kNone;
    bool over_all = false;
    /// A picture's sheet: plane, three rows taking the meeting point to its drawing, and (much, crisp, gains,
    /// clear), all in the lit form's space. Capsules have already been lifted onto theirs.
    std::shared_ptr<const std::array<double, 20>> stands{};
    std::vector<std::shared_ptr<const EvaluatedPaint>> softer{};
    bool shadow = false;
  };
  /// How much of the way to a stroke's middle its light and its shadows are read at (package.fbs FormPaint).
  static double share_of_way(double stroke_share, double torn) { return stroke_share + torn * (1 - stroke_share); }
  struct Form {
    double wide_gain = 1;
    std::uint32_t wide = kNone;  // the room; its pictures are made only once the frame is evaluated
    std::array<double, 4> standing{0, 0, 0, 1};  // offset and scale of the sheet holding this figure
    std::shared_ptr<const std::vector<FormPiece>> pieces;
    std::shared_ptr<const EvaluatedPath> marks;
    double melt = 0;
    std::vector<FormLight> lights;
    ir::Hash strokes;  // zero: none
    std::array<double, 6> strokes_place{1, 0, 0, 1, 0, 0};
    std::array<std::uint32_t, 2> strokes_size{};
    schema::Spread strokes_u = schema::Spread::Pad, strokes_v = schema::Spread::Pad;
    double stroke_reach = 0, stroke_share = 0, torn = 0;
    /// What the lights lie on, where it is no single colour that covers, with its alpha times `color`'s; null: `color`.
    std::shared_ptr<const EvaluatedPaint> base;
    bool base_at_rest = false;  // on the net that the paint has
    std::array<double, 3> shade{1, 1, 1};  // with a base: linear
    double shade_sheen = 0;
    std::vector<FormCaster> casters;
    double shadow_reach = 0, shadow_softness = 0, shadow_lift = 0, shadow_spread = 0;
  };
  /// An image whose light breaks up what it lies on, and how strongly, 0 to 1. `place` takes its unit square to the user's
  /// coordinates, or to its drawing at rest.
  struct Grain {
    ir::Hash image;  // zero: none
    std::array<double, 6> place{1, 0, 0, 1, 0, 0};
    std::array<std::uint32_t, 2> size{};
    schema::Spread wrap_u = schema::Spread::Pad, wrap_v = schema::Spread::Pad;
    double strength = 0;
  };
  Kind kind = Kind::None;
  std::array<double, 4> color{};
  std::shared_ptr<const Form> form;
  std::vector<Stop> stops;
  schema::Spread spread = schema::Spread::Pad;
  schema::Interpolation interpolation = schema::Interpolation::Encoded;
  bool premultiplied = false;
  std::array<double, 6> place{1, 0, 0, 1, 0, 0};  // the gradient's coordinates to the node's local ones
  std::array<double, 3> from{}, to{};              // x, y, radius (0 for a Linear)
  std::array<double, 4> box{};                     // of a Shader: the least x and y and the greatest, a side over 0 each
  Grain grain;                                     // of a gradient
  // Of a Soft and an Image. `interpolation` is a Soft's too.
  std::uint32_t source = 0;
  /// Of a Soft that shades a form its SoftPicture: what it is of is then by what it covers, or where it isn't `tinted` by its colours, each form in it by its surface alone,
  /// and is followed by that node's Content step and not by its source's. Its source may be none, which shows nothing.
  std::uint32_t shades = kNone;
  std::array<double, 2> sigma{};
  ir::Growth growth;  // of it over a Soft
  double alpha = 1;  // what its source's fades leave of it
  double brightness = 1;  // of a Soft that is not tinted: its source's, as EvaluatedNode::brightness has it
  bool tinted = false, inverse = false, pixelated = false;
  ir::Hash image;
  std::uint32_t footage = 0xFFFFFFFFu;  // the Footage node whose picture at this instant `image` names (ir/footage.h); a frame shows that of its opening
  std::array<double, 2> size{};  // the image's, in pixels; of a view its frame's, in units
  Field field;
  /// Of one that lies on its user's drawing at rest: the net, in the package's resources, and x, y of each of its corners
  /// now, in the user's coordinates. `place` then goes to the drawing at rest; so do a Form's strokes and the places of its
  /// pictures, but not its own `place`, marks or lamps.
  const schema::RestPlaces* net = nullptr;
  std::shared_ptr<const EvaluatedPath> corners;
  schema::Spread wrap_u = schema::Spread::Pad, wrap_v = schema::Spread::Pad;  // past the image's edges
};
/// A fill's soft edge (package.fbs Edge), all of its numbers finite. Its places are in the node's local coordinates, `share`
/// 0 at least; with `net` its grain lies at rest.
struct EvaluatedEdge {
  struct Place {
    std::array<double, 2> at{};
    double share = 0;
    bool operator==(const Place&) const = default;
  };
  double softness = 0;
  std::vector<Place> places;
  std::vector<EvaluatedPaint::Stop> stops;  // none: the share alone
  double from = -.5, to = .5;
  schema::Interpolation interpolation = schema::Interpolation::Encoded;
  bool premultiplied = false;
  EvaluatedPaint::Grain grain;
  const schema::RestPlaces* net = nullptr;
  std::shared_ptr<const EvaluatedPath> corners;

  /// How wide it is where it is widest.
  double widest() const {
    double most = places.empty() ? 1 : 0;
    for (const Place& p : places) most = std::max(most, p.share);
    return softness * most;
  }
};
/// What a node's fill and stroke use, each absent where its own colour paints it, and what a surface's maps do, by kind, and
/// its shader is given.
struct NodePaints {
  std::optional<EvaluatedPaint> fill, stroke;
  std::shared_ptr<const EvaluatedEdge> edge;  // the fill's, where it is not a plain one
  std::vector<EvaluatedPaint> maps;
  std::vector<std::array<double, 4>> shader;  // what its shader is given (given_by): by NodePrep::shader_values
};

struct EvaluatedNode {
  Mat4 world{};
  /// The node's transform in its parent's frame (its layout origin and a Glyph's item
  /// placement included): world = parent's world * local.
  Mat4 local{};
  /// Every property's value (properties.h order), the unset value where none is set;
  /// a property of n components uses the first n entries.
  std::array<std::array<double, 4>, kPropertyCount> properties{};
  bool visible = true;
  double opacity = 1;
  /// The part of `opacity` that its own draws have, or as a group its picture: the product from below the nearest node
  /// above that is a group of its own (package.fbs Opacity), which has the rest.
  double within = 1;
  /// The product of Brightness over the node and its ancestors, each below 0 as 0: not held to 1, which what is drawn
  /// flat is (drawn_brightness).
  double brightness = 1;
  /// The product of StrokeScale over the node and its ancestors, root-down as
  /// opacity's: what its stroke width is multiplied by (stroke_width).
  double stroke_scale = 1;
  schema::Embedding embedding = schema::Embedding::Screen;
  /// Inherit only where no ancestor sets one: the kind's own default applies.
  schema::RadiometricDomain domain = schema::RadiometricDomain::Inherit;
  NodeGeometry geometry;
  /// The geometry's bounds in world coordinates (control points; strokes not included).
  Bounds bounds;
  /// The same in the node's local units (`geometry.path`'s, when it is a Path): `bounds` is
  /// this box carried through `world` (world_bounds), and a read in a frame carries it
  /// through the frame's product.
  Bounds local_bounds;
  /// Of a node that uses a gradient in its box (package.fbs PaintUnit::Box), or a form that others shade: that box, x and y of its lowest corner and
  /// then of its highest; empty (lowest above highest) where it has no point. Zeros on any other node.
  std::array<double, 4> paint_box{};
  /// Of a node that uses a gradient; null on any other.
  std::shared_ptr<const NodePaints> paints;
  /// Of a Copies, a Lines or a Cloud whose rows come from samples: where each table of the package stands along its own (its SampleTime), as this node
  /// sees it, in the order of RowTables::nodes, those that its rows aren't made from at 0; null on any other.
  std::shared_ptr<const std::vector<double>> along;

  const std::array<double, 4>& operator[](schema::PropertyId id) const { return properties[std::size_t(id)]; }
};

struct ClipEval;    // scene_impl.h
class DomainViews;  // own_time.h

/// Where a domain (package.fbs Node.shown_frame, Node.own_time: a node with time of its own and all below it) stands in an
/// evaluated scene: its nodes are evaluated at this instant of its own time.
struct DomainState {
  std::int64_t time = 0;  // Flicks
  /// Its time at the opening of the film's frame that is asked about (package.fbs Node.at_opening): `time` where none is, and
  /// in a package in which nothing goes by it.
  std::int64_t opening = 0;
  /// Which of that instant's states (the track-semantics paragraph above): none left out, or the clips that start at
  /// `before`, with `steps` the zero-length ones too, and the clip `self`; `as_of`, the clips in force at that instant.
  std::int64_t before = std::numeric_limits<std::int64_t>::min();
  const ClipEval* self = nullptr;
  bool steps = false;
  std::optional<std::int64_t> as_of;  // Activation::as_of
  bool made = false;   // worked out (SceneEvaluator::Impl::domain), as it is when a step of a node in it runs
  bool known = true;   // false where its expressions give no time: `time` is then that around it
  /// The reads its nodes take, as EvaluatedScene's, where some of them are not what the scene's own hold; else empty.
  std::vector<double> reads;
  std::vector<char> has_read;
  bool same_instant(const DomainState& o) const {
    return time == o.time && opening == o.opening && before == o.before && self == o.self && steps == o.steps && as_of == o.as_of;
  }
};

struct EvaluatedScene {
  std::int64_t time = 0;             // Flicks
  std::vector<EvaluatedNode> nodes;  // parallel to Composition.nodes
  /// The value of each read (Composition.reads, C3 AD6) that some step took, at this
  /// instant; `has_read` marks which. A read no expression of the scene takes live
  /// (a captured one, say) holds 0 and is unmarked.
  std::vector<double> reads;
  std::vector<char> has_read;
  /// R(n) of the reads in a frame (Read.frame) taken in this state, by frame << 32 | n:
  /// the evaluator's, dropped with the reads taken (a copy for another instant, a
  /// scratch scene given back), so no two states share one.
  std::unordered_map<std::uint64_t, Mat4> in_frame;
  /// The domain as whose nodes see it the scene stands, `time` being that domain's: 0, the scene's own, for a frame.
  std::uint32_t domain = 0;
  /// By domain; empty in a package where no node has time of its own. `domains[domain]` is `time`.
  std::vector<DomainState> domains;
  std::shared_ptr<DomainViews> views;  // the evaluator's, while it evaluates
  /// Whether all that a step waits for has run before it. Where only what a frame shows does (cpp/scene's workers), what a
  /// domain sees outside it is taken from a view though it may stand at the scene's own time.
  bool waited = true;
  /// How far the figures are from their rest to what the scene says, from 0 to 1 (evaluate_as).
  double told = 1;
};

struct Memo;  // captures.h

/// A value the evaluator computes once per clip (captures.h Memo), as frames use it.
struct ClipMemoValue {
  /// A Start or an End: the property's value, its components. A Capture: the values of
  /// the clip's captured reads, in ClipGraph::Clip::captured's order.
  std::vector<double> values;
  /// A WarpClip's, whose values are geometry: its End, the geometry after it; its
  /// Capture, the geometry at its start (local units), and `frame`, the node's
  /// transform into its embedding then.
  std::shared_ptr<const EvaluatedPath> geometry;
  Mat4 frame{};
};

/// Whether SceneEvaluator::snapshot draws a 2D node, from its evaluated values (one
/// definition of each test, which the snapshot calls): its inherited opacity shows,
/// and then a fill, a stroke or both. An opacity is clamped to [0, 1] and each value
/// rounded to f32 first, as the snapshot holds it: a value that rounds to 0 draws
/// nothing.
bool opacity_shows(double opacity);
bool fill_shows(double fill_opacity);
bool stroke_shows(double stroke_width, double stroke_opacity);

/// What stroke_width, stroke_reach and drawn_half_extents (scene_impl.h) read of an
/// evaluated node, and nothing more: its StrokeWidth and its inherited stroke scale. (The
/// join, cap and miter limit they also read are the node's prepared values, NodePrep, not
/// evaluated ones.) A node converts to it whole, so a caller holding an EvaluatedNode passes
/// it as it is. A caller that has only these values (cpp/scene's per-thread stroke proxy,
/// which skips copying a whole node) builds one from both: there is no default and no
/// partial form, and the members are const, so each constructor must set every one. A
/// function here that comes to read another value of a node adds it here, and every caller
/// that builds the view by hand then fails to compile until it supplies it.
struct StrokeValues {
  /// From an EvaluatedNode itself, implicitly; never from a braced list (EvaluatedNode is an
  /// aggregate, so `{w}` would build a node whose matrix holds w), nor from a type derived
  /// from or convertible to a node: T is deduced, and must be EvaluatedNode.
  template <std::same_as<EvaluatedNode> T>
  // NOLINTNEXTLINE(google-explicit-constructor): a node converts to its stroke values whole.
  StrokeValues(const T& n) : width(n[schema::PropertyId::StrokeWidth][0]), scale(n.stroke_scale) {}
  StrokeValues(double stroke_width, double stroke_scale) : width(stroke_width), scale(stroke_scale) {}
  const double width;  // StrokeWidth's value
  const double scale;  // EvaluatedNode::stroke_scale
};

/// The width a node's stroke is drawn at: its StrokeWidth times its inherited
/// stroke scale, the one value the snapshot writes and stroke_shows is asked of.
double stroke_width(const StrokeValues& s);

/// S1 and S2 of an instant, for SceneEvaluator::evaluate_in (the track-semantics
/// paragraph above).
enum class InstantState { LeftLimit, StepsApplied };

/// How SceneEvaluator::create takes a package.
/// EvaluatorOptions::placed_bytes' default.
inline constexpr std::size_t kPlacedBytes = std::size_t(64) << 20;

struct EvaluatorOptions {
  /// For a build stage that runs before the spring and step-clip bakes (the layout
  /// stage), never for a package that is rendered. A Spring clip or a StepClip (C3 AD13)
  /// without its bake is then accepted at creation instead of refused (PACKAGE_INVALID),
  /// and the rest of this comment says of a spring holds of a step clip. A captured outline without its bake is
  /// made by the evaluator itself where it is drawn (outline_capture.h). Each query whose result its value can reach (reads.h
  /// NodeReach: the nodes queried, their ancestors and what their values read) refuses
  /// it as BAKE_INPUT_UNAVAILABLE, naming the chain of nodes from the query to the
  /// spring's node: `snapshot` (its draws, camera, lights and cards),
  /// `bakes_available` (the nodes named, with their subtrees), `clip_memo`, and
  /// `evaluate_in` (every node, which reports each one). Nothing stands in for the
  /// missing bake: a node that reaches such a spring (its own node included)
  /// has every property component, its local and world transforms, its opacity and its
  /// bounds NaN at every instant, and so does
  /// a box read of any subtree holding it, in `evaluate` (which reports nothing) and in
  /// `evaluate_in`; every other node evaluates exactly as without the option. A caller
  /// of `evaluate` asks `bakes_available` for the nodes it reads before it trusts their
  /// values.
  bool defer_missing_bakes = false;
  /// For the step stage alone (step_bake.h), with `defer_missing_bakes`: a StepClip without
  /// its bake is neither deferred nor masked; its value is read from the samples the stage
  /// writes as it goes, and its start and end are computed on first need, as a clip that
  /// reads is.
  bool step_stage = false;
  /// For bake_outlines alone (outline_capture.h), with `defer_missing_bakes`: no node is masked, since an outline takes a
  /// part of the scene at two instants alone. What it does take of a missing bake is NaN, and refuses it.
  bool unmasked = false;
  /// For a build stage, whose bakes hold a curve's vertices or its box: a ParametricCurve is sampled in
  /// chords alone (plot.h CurveForm::Lines), not in the cubics a frame draws. A captured outline pairs its ends'
  /// points by their number, so its picture between them, and the package's bytes, are the chords'.
  bool curves_in_lines = false;
  /// The bytes an evaluator keeps of its redraw slots' placed paths (C3's redraw floor; scene_impl.h
  /// PlacedMemo): past them an entry is placed again at its use, the same bits, never refused. 0 keeps
  /// none.
  std::size_t placed_bytes = kPlacedBytes;
};

class SceneEvaluator {
 public:
  /// Prepares a built package: verifies it in full unless `package.verified` says
  /// parse_container already did (every resource against its digest, and the package
  /// hash), checks every index and resource evaluation reads, compiles its
  /// expressions and computes what does not change with time. Adds
  /// PACKAGE_INVALID, or EVAL_UNSUPPORTED for content evaluation does not support yet,
  /// and returns nothing on error. `package` and its bytes must outlive the evaluator.
  static std::optional<SceneEvaluator> create(const ir::Container& package, ir::Diagnostics& diagnostics,
                                              EvaluatorOptions options = {});
  SceneEvaluator(SceneEvaluator&&) noexcept;
  SceneEvaluator& operator=(SceneEvaluator&&) noexcept;
  ~SceneEvaluator();

  const FrameGrid& grid() const;
  /// The scene's length in frames: the solved end of its root interval.
  std::int64_t duration() const;
  /// Whether it has a node that is drawn in the 3D pass: a surface, or a card.
  bool draws_3d() const;
  /// Whether a layer of it stands in the world.
  bool has_world() const;
  /// The first node whose mesh has a colour at each vertex, which the package's own table does not say; -1: none.
  std::int32_t colored_by_vertices() const;

  /// The entity a frame's entity buffer and its snapshot's draws hold for `node` (FD5; the
  /// entries are package.fbs's table Entity): the lowest entry naming the node with sub_element
  /// -1, or for a Glyph the lowest naming it at all, the build's one naming its item (C3 AD9);
  /// 0, the null entity, for a node out of range or none. Consumers read this, not the table.
  std::uint32_t entity(std::uint32_t node) const;

  /// The scene at `flicks`: S3, what a frame shows (the track-semantics paragraph above).
  /// Under EvaluatorOptions::defer_missing_bakes, a node that reaches a Spring or StepClip
  /// without its bake holds NaN throughout (EvaluatorOptions): check `bakes_available`.
  EvaluatedScene evaluate(std::int64_t flicks) const;

  /// The scene as `node` sees it when its own time (package.fbs Node.shown_frame) is `flicks`: `evaluate` in a package
  /// where it has none. `told`: how far the figures that have a rest (Rig.rest) are on the way from it to what the scene tells them, from 0 to 1, and
  /// so all that goes with a rig's bones.
  EvaluatedScene evaluate_as(std::uint32_t node, std::int64_t flicks, double told = 1) const;
  /// The instant, in Flicks, at which `node` is evaluated in `scene`: the scene's, or its own.
  std::int64_t time_of(std::uint32_t node, const EvaluatedScene& scene) const;
  /// The values of the reads that its expressions took there, the scene's or those of its own time; they live as long as `scene`.
  std::span<const double> reads_at(std::uint32_t node, const EvaluatedScene& scene) const;
  /// Whether every node's own time is a time at every frame of the scene (OWN_TIME_INVALID, at the first where one isn't),
  /// and nothing that a clip takes once needs itself by way of a node that shows another time (EXPR_READ_CYCLE). A
  /// snapshot refuses the frames that meet either; the build asks for all of them. Free in a package without such a node.
  bool own_times_hold(ir::Diagnostics& diagnostics) const;

  /// The scene at `t` in S1 (LeftLimit) or S2 (StepsApplied), the states of an
  /// instant before what starts there is active (the track-semantics paragraph
  /// above), for every node at once, no reading clip left out. Pure and thread-safe,
  /// as evaluate is.
  ///
  /// A package may hold two writers of a property that neither comes before,
  /// zero-length steps at one instant, where no frame and no reader the build knows
  /// shows their hold; this state may. Each property whose value here is such a
  /// hold is added to `diagnostics` as AMBIGUOUS_PREDECESSOR, naming the node (its
  /// id, and its index in the message) and both clips; its value is then one of the
  /// two. Nothing is added for a property this state does not hold that way. The
  /// caller refuses what depends on a property reported.
  EvaluatedScene evaluate_in(std::int64_t t, InstantState state, ir::Diagnostics& diagnostics) const;

  /// Whether the state of each of `nodes` (in range) can be evaluated, its box over its
  /// subtree included (a PointsBox or AnchorBox read of it): for each Spring or StepClip
  /// without a bake that one of them or a descendant reaches (only under
  /// EvaluatorOptions::defer_missing_bakes), adds BAKE_INPUT_UNAVAILABLE naming the
  /// chain from one of those to that clip's node, and the clip.
  /// True when none does.
  bool bakes_available(std::span<const std::uint32_t> nodes, ir::Diagnostics& diagnostics) const;

  /// The value computed once for clip `memo.clip` of Composition.tracks[`memo.track`]
  /// that frames use: the same value, made by the same computation into the same
  /// store, so asking computes nothing a frame would not, and nothing twice. Each kind
  /// is taken in the state and at the instant captures.h's header gives it. Pure and
  /// thread-safe, as evaluate is.
  ///
  /// Nothing, with nothing computed and nothing added to `diagnostics`, for a memo no
  /// frame state can need: one no state of any instant selects (a clip's Start or
  /// Capture while it runs, an End while it holds or adds), nor one such memo's
  /// computation needs (ClipGraph::plan), transitively. So never the End of a
  /// released clip, nor of a step hidden by clips in force over it until a later one
  /// outranks it; and nothing for a track or clip out of range. Under
  /// EvaluatorOptions::defer_missing_bakes, nothing either, with BAKE_INPUT_UNAVAILABLE
  /// naming the chain, for a memo of a node that reaches a Spring or StepClip without its
  /// bake (as bakes_available for that node).
  std::optional<ClipMemoValue> clip_memo(const Memo& memo, ir::Diagnostics& diagnostics) const;

  /// The times of a frame's shutter steps, in order (step_time). `frame` is in range
  /// (FrameGrid::frame_in_range).
  std::vector<std::int64_t> step_times(std::int64_t frame, const Shutter& shutter) const;

  /// The FrameSnapshot of `frame` under the preset's `shutter`, serialized
  /// (root FrameSnapshot), which validate_snapshot accepts; nothing, with the
  /// diagnostics, otherwise: a frame out of range or a shutter at fault (SNAPSHOT_INVALID),
  /// a path that is not drawable (EvaluatedPath::Refusal), a transform that is not finite at
  /// this frame (an overflowing scale, a camera of zero scale; SNAPSHOT_INVALID naming
  /// the field), or else a defect of the evaluator. The curves it drew unresolved, or as nothing, go to
  /// `loose` where given, to be reported over many frames, and are reported here otherwise
  /// (PLOT_APPROXIMATE, PLOT_EMPTY, loose_curves.h).
  std::optional<std::vector<std::uint8_t>> snapshot(std::int64_t frame, const Shutter& shutter,
                                                    ir::Diagnostics& diagnostics, LooseCurves* loose = nullptr) const;

  /// Bytes a snapshot names by hash: a resource of the package, or a kernel the
  /// evaluator derived from it (an ExprGraph buffer). Nothing for any other hash.
  std::optional<std::span<const std::uint8_t>> resource(const ir::Hash& hash) const;

  /// What the points of `node`'s surface are computed from in `scene` beside its own parameters: the time and the values
  /// it reads, in its kernel's order. Empty for any other node. The kernel itself names none of them: surfaces of one
  /// function have one kernel, whatever each reads.
  std::vector<double> surface_inputs(std::uint32_t node, const EvaluatedScene& scene) const;
  /// The points of a surface that is given by a formula, in `scene`: x, y and z of each over its grid, along u first, in its own
  /// units. None for any other node.
  std::vector<double> surface_points(std::uint32_t node, const EvaluatedScene& scene) const;
  /// Of a mesh that a rig bends (package.fbs SkinnedMesh), what its skin's stages take in `scene`, as NodeGeometry::bent has it; empty for
  /// any other node.
  std::vector<float> skin_inputs(std::uint32_t node, const EvaluatedScene& scene) const;
  /// And its points for such numbers, x, y, z each, in its own units.
  std::vector<float> skin_points(std::uint32_t node, std::span<const float> inputs) const;
  /// By which function they are given, whatever it reads, and from which numbers in `scene`: two surfaces of one function, one grid
  /// and the same numbers have the same points, to the bit. Neither says anything of what colours it.
  ir::Hash surface_function(std::uint32_t node) const;
  std::vector<double> surface_points_inputs(std::uint32_t node, const EvaluatedScene& scene) const;
  /// Of a surface that is copied (package.fbs Copies): each copy of it that is there in `scene`, by its row, and what leads from the
  /// surface's own space to where that copy is in the Copies' space; and what decides all that. None for any other node.
  struct Copy {
    std::uint32_t row = 0;
    Mat4 at{};
  };
  std::vector<Copy> copies_of(std::uint32_t node, const EvaluatedScene& scene) const;
  ir::Hash copies_key(std::uint32_t node, const EvaluatedScene& scene) const;
  std::optional<std::uint32_t> copied_by(std::uint32_t node) const;
  /// Where the Copies' places are known only by the frame: no copies_of or copies_key on the processor.
  bool places_on_card(std::uint32_t copies) const;
  /// Whether it is certain that `node` lies, turns and is as large in the scene, or in `within` above it, at one time as at any other.
  bool stands_still(std::uint32_t node, std::int32_t within = -1) const;

  /// Whether `node` is a group whose Opacity, with what reaches it from above, fades the picture of what it holds and not
  /// each draw of it (package.fbs Opacity).
  bool fades_as_one(std::uint32_t node) const;

  /// Of a Copies (package.fbs), what decides at `scene`'s instant where its copies stand and what each has of its own: two
  /// instants with one are alike in that. Zero for any other node.
  ir::Hash copied_rows(std::uint32_t node, const EvaluatedScene& scene) const;

  /// Lets go of the storage kept for the next frames (their steps' scenes, the builders, the instants' states), which grows
  /// with the scene and the steps: hundreds of MB for a large one. For an evaluator kept with nobody asking it. It changes
  /// no value, and is safe beside other calls, which keep what they hold.
  void release_scratch() const;

  struct Impl;
  friend const Impl& impl_of(const SceneEvaluator&);  // for tests (scene_impl.h)
  friend Impl& layout_impl_of(SceneEvaluator&);       // for set_layout alone (scene_impl.h)

 private:
  explicit SceneEvaluator(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}  // namespace palladion::eval
