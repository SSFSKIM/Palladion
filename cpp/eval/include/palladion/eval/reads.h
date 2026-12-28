// Reads (C3 AD6): expressions that read another node's evaluated state, the order
// that evaluates what is read before what reads it, and the binding times a read
// carries from what it reads.
//
// Evaluation at an instant runs in steps (scene.cpp): a node's property (its base
// value with every track applied), its transform (local and world), its paint state
// (visibility, opacity, inherited from its parent's), and its geometry with its
// bounds. Without reads the steps run node by node, each node's properties,
// transform, paint, then geometry, as evaluation always has. A read adds edges:
//
// - a property step waits for what the reads of its base value and clips read;
// - a transform step waits for the node's translation, rotation, angle and scale
//   (a Glyph's Choice too: the chosen item's placement is in it, C3 AD9) and its
//   parent's transform;
// - a paint step waits for the node's visibility, opacity and stroke scale and its
//   parent's paint;
// - a geometry step waits for the node's transform, for the properties that change
//   its points (trim, dash offset, geometry), and for
//   what the reads of its geometry's expressions read; a node under a box read in a
//   frame whose points do not follow its current placement (ReadGraph::unplaced) does
//   not wait for its transform (a warp's placement is its start capture's:
//   ReadGraph::warp_waits);
// - a read of a property waits for that property's step; of a world element, for the node's transform step; of a
//   box, for the geometry steps of the node and of every descendant (and the
//   transform steps of those unplaced).
//
// A World or box read in a frame (Read.frame) answers in the coordinates of an
// ancestor-or-self of its node: through R(m), the product of the local transforms of
// the nodes below the frame down to m, composed as the world transform is
// (SceneEvaluator::Impl::relative). It waits for the transform properties of the nodes
// that product holds instead of a transform step, so it reaches nothing at or above
// the frame: a world element, those of the node and its ancestors below the frame; a
// box, those and the subtree's geometry steps (a box of the frame itself, none of the
// frame's own). Two kinds of points follow placement further (point_frames): a
// curve's follow the stretch of its world transform (scene.cpp samples it at the
// frame tolerance through it), so its geometry step still waits for its transform and
// its box in a frame reaches the whole chain; a warp's were mapped through the
// transform into its embedding that the warp captured at its start (captures.h), so
// its box reaches up to its card's root, or the whole chain on the screen.
//
// The order is the steps' topological order, ties broken by node order then step
// kind, so it does not depend on how the graph was found. A cycle is the build error
// EXPR_READ_CYCLE, naming its nodes. A captured read (Read.captured) is no edge: a
// capture looks only backwards (AD7).
//
// Binding times: a read carries both flags of what it reads, independently and
// transitively (AD6): a property read, the union over the property's base value and
// every clip on it (a clip makes it time-varying), and what those read; a world
// read, that of the transform properties of the node and its ancestors (a Glyph's
// Choice among them; and time
// where a node on its chain that states no avoid is a child of a flex or grid container,
// whose key poses lay it out; where a re-choice pose names a node on its chain that states
// avoid; or where a travel places a node on its chain: Baked.layout_travel); a box
// read, that of the world and of
// the point-changing properties and geometry expressions of the node's subtree. In a
// frame, only the node and its ancestors below the frame count for the transform; a
// curve's box adds the rotation, angle and scale of the frame and every node above it,
// which set its sampling's stretch, and a warped node's box the transform its warp
// captures. They are computed to a fixpoint over the graph.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// The outlines a node's Choice picks among besides its own: a PathSwitch's alternates, a Glyph's outlines; null for any
/// other node.
inline const flatbuffers::Vector<flatbuffers::Offset<schema::PathAlternate>>* alternates_of(const schema::Node& n) {
  if (const auto* g = n.kind_as_Glyph()) return g->outlines();
  const auto* path = n.kind_as_Path2D();
  const auto* s = path ? path->source_as_PathSwitch() : nullptr;
  return s ? s->alternates() : nullptr;
}

/// Calls `visit(node, alternate, capture)` for each outline the build captures (package.fbs OutlineCapture), by node and
/// alternate.
template <class F>
void each_captured(const schema::Composition& comp, F&& visit) {
  for (std::uint32_t i = 0; comp.nodes() && i < comp.nodes()->size(); ++i)
    if (const auto* alternates = alternates_of(*comp.nodes()->Get(i)))
      for (std::uint32_t k = 0; k < alternates->size(); ++k)
        if (const auto* l = alternates->Get(k)->source_as_LinearPath(); l && l->captured()) visit(i, k, *l->captured());
}
/// Its bake, or null.
const schema::OutlineBake* outline_bake(const schema::ScenePackage& package, std::uint32_t node, std::uint32_t alternate);

/// Calls `visit(expression)` for every ExprGraph node that the points of a path are computed from: a Path2D's source,
/// each of a PathSwitch's alternates (`path` then a PathAlternate). kNone where a ParametricCurve has no z.
template <class Path, class F>
void each_point_root(const Path& path, F&& visit) {
  const auto ref = [&](const schema::ExprRef* r) {
    if (r && r->outputs())
      for (std::uint32_t o : *r->outputs()) visit(o);
  };
  if (const auto* c = path.source_as_ParametricCurve()) {
    visit(c->x());
    visit(c->y());
    visit(c->z());
  } else if (const auto* e = path.source_as_ExprPath()) {
    ref(e->points());
  } else if (const auto* l = path.source_as_LinearPath()) {
    if (l->terms())
      for (const auto* t : *l->terms()) ref(t->values());
  } else if (const auto* m = path.source_as_MappedPath()) {
    ref(m->map());
    ref(m->keep());
  } else if (const auto* s = path.source_as_PathSwitch()) {
    if (s->alternates())
      for (const auto* a : *s->alternates()) each_point_root(*a, visit);
  }
}
/// The same of a node: a Path2D's, a Glyph's outlines'.
template <class F>
void each_point_root(const schema::Node& n, F&& visit) {
  if (const auto* path = n.kind_as_Path2D())
    each_point_root(*path, visit);
  else if (const auto* alternates = alternates_of(n))
    for (const auto* a : *alternates) each_point_root(*a, visit);
}

/// And for every one that the points of a surface, and the number that its colour follows at them, are computed from.
template <class F>
void each_surface_root(const schema::Surface& s, F&& visit) {
  if (const auto* f = s.source_as_ParametricSurface()) {
    visit(f->x()), visit(f->y()), visit(f->z());
    if (const auto* c = s.color_by(); c && c->value() == schema::SurfaceValue::Formula) visit(c->formula());
  }
  if (s.bend() && s.bend()->outputs())
    for (const std::uint32_t o : *s.bend()->outputs()) visit(o);
}

/// Read.frame's default: the world (no frame).
inline constexpr std::uint32_t kWorldFrame = 0xFFFFFFFFu;
/// Read.drawing's default: what the node and its descendants draw.
inline constexpr std::uint32_t kAnyDrawing = 0xFFFFFFFFu;

/// The drawings a node's Choice picks among, numbered from 0: a PathSwitch's alternates (its Choice 1 and up); a Glyph's
/// items, then its outlines (its Choice 0 and up); a node that does not choose has none. `kNothing`: none of them.
inline constexpr std::int32_t kNothing = -1;
/// How many a node has, and the one its Choice picks where it is `choice`.
std::uint32_t drawings_of(const schema::Node& n);
std::int32_t drawing_of(const schema::Node& n, double choice);
/// The outline one of them is, or null: kNothing, a Glyph's item, a PathChoice's entry.
const schema::PathAlternate* alternate_of(const schema::Node& n, std::int32_t drawing);

/// A read by what it names, Composition.reads' fields but its component and `captured`: a
/// declared read's, or one the external step stage first meets in a query (step_bake.h).
struct ReadAt {
  std::uint32_t node = 0;
  schema::ReadChannel channel = schema::ReadChannel::Property;
  schema::PropertyId property = schema::PropertyId::Translation;
  std::uint32_t frame = kWorldFrame;
  std::uint32_t drawing = kAnyDrawing;
  static ReadAt of(const schema::Read& r) { return {r.node(), r.channel(), r.property(), r.frame(), r.drawing()}; }
};

/// How many components a read channel has: a property's own count, 16 for a world
/// transform, 6 for a box (min x, y, z, max x, y, z), 7 for how a layer is seen (its map, and how far ahead). Of a rig, more
/// than any has: how many it has is its own (check_rigs).
inline constexpr std::uint32_t kMostRigNumbers = 1u << 20;
std::uint32_t read_components(schema::ReadChannel channel, schema::PropertyId property);

/// Graph facts with every Read leaf carrying the binding times of what it reads,
/// transitively (the header); `facts` are validate()'s for `graph`. Nothing, with a
/// PACKAGE_INVALID diagnostic, when a read entry or a Read leaf is malformed (a node,
/// channel, property or component out of range; a frame on a Property read, or a frame
/// that is neither the node nor an ancestor of it) or a parent does not precede its child.
std::optional<std::vector<NodeFacts>> facts_through_reads(const schema::ScenePackage& package, const Graph& graph,
                                                          std::span<const NodeFacts> facts,
                                                          ir::Diagnostics& diagnostics);

/// Evaluates outputs whose binding time is Constant through the reads they reach, before any
/// solve: a read of a base value nothing animates is resolved, in turn. Nothing for outputs that
/// reach a world or box read, or anything else the build does not know yet. `package` and
/// `graph` outlive the returned function, which keeps what it has resolved.
std::function<std::optional<std::vector<double>>(std::span<const std::uint32_t>)> constant_evaluator(
    const schema::ScenePackage& package, const Graph& graph);

/// The expressions evaluation computes a node's values from, the ones facts_through_reads
/// carries into a read of it: per property, its base value and every clip on its track
/// (a tween's ends and rate, a clip's value or map, a spring's target); per node, its
/// geometry's own expressions (a curve's or a surface's coordinates, an ExprPath's
/// points).
class ValueRoots {
 public:
  explicit ValueRoots(const schema::Composition& composition);
  ~ValueRoots();
  ValueRoots(const ValueRoots&) = delete;
  ValueRoots& operator=(const ValueRoots&) = delete;
  std::span<const std::uint32_t> property(std::uint32_t node, schema::PropertyId property) const;
  std::span<const std::uint32_t> geometry(std::uint32_t node) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

/// What a read's value is computed from, as facts_through_reads carries its binding times:
/// each (node, property) whose base value and clips it carries, and each node whose
/// geometry's own expressions it carries (`property` empty), with a frame's boundary and a
/// box's curve and warp terms as the header says.
struct ReadSource {
  std::uint32_t node = 0;
  std::optional<schema::PropertyId> property;
};
/// For any read by what it names (in range: read_entry_invalid).
std::vector<ReadSource> read_sources(const schema::Composition& composition, const ReadAt& read);

/// The Read leaves an expression reaches, by Composition.reads index (sorted, unique). With `reading`, reading_nodes of
/// the graph, only what holds one is walked: for a caller that asks of every expression of a package.
std::vector<std::uint32_t> reads_of(const Graph& graph, std::span<const std::uint32_t> roots,
                                    std::span<const char> reading = {});
/// Per node of the graph, whether it is a Read or reaches one.
std::vector<char> reading_nodes(const Graph& graph);

/// The binding time of a ProgressClip's value over its span, for the static path
/// (K1.e): Time when its expression (`outputs`, on a property of `components`)
/// reads Time, a live read that `facts` (facts_through_reads') mark time-varying,
/// or a parameter that runs with the clip: its progress (Param 0) or its elapsed
/// seconds (Param components + 1, C3 AD13). Its current value and its captured
/// reads are fixed over it, however the node they read moves.
bool progress_clip_varies(const schema::ScenePackage& package, const Graph& graph, std::span<const NodeFacts> facts,
                          std::span<const std::uint32_t> outputs, std::uint32_t components);

/// A step of evaluation at an instant (the header).
struct EvalStep {
  /// Gradient: the gradients a node's fill and stroke use (scene.h NodePaints), which follow their definitions'
  /// properties and the node's geometry; nothing but a Content step waits for it. Evaluation drops it on a node that uses
  /// none. One that uses a SoftPicture follows the Content step of its source too, and what places the source to it.
  /// Content: what the picture of a node and its subtree shows, in the node's own space. It computes nothing: it varies
  /// where that does. Evaluation drops it on a node that no SoftPicture names and that has no entries in Node.world.
  enum class Kind : std::uint8_t { Property, Transform, Paint, Geometry, Gradient, Content };
  Kind kind = Kind::Property;
  std::uint32_t node = 0;
  schema::PropertyId property = schema::PropertyId::Translation;  // Kind::Property only
  /// The live reads its expressions read: their values are taken before it runs.
  std::vector<std::uint32_t> reads;
  bool operator==(const EvalStep&) const = default;
};

/// Lists of steps in one table, for the thousands of steps of a scene.
struct StepLists {
  std::vector<std::uint32_t> starts, steps;  // list i is steps[starts[i]] up to steps[starts[i + 1]]
  std::size_t size() const { return starts.empty() ? 0 : starts.size() - 1; }
  bool empty() const { return size() == 0; }
  std::span<const std::uint32_t> operator[](std::size_t i) const {
    return {steps.data() + starts[i], steps.data() + starts[i + 1]};
  }
  bool operator==(const StepLists&) const = default;
};

/// Kahn's order of the steps `deps` lists (with `users`, its transpose): among the steps ready, the earliest first, as a
/// heap of them gives it, in about linear time where nearly every step becomes ready in its natural place. Fewer than
/// every step where the lists hold a cycle.
std::vector<std::uint32_t> earliest_ready_order(const StepLists& deps, const StepLists& users);

struct ReadGraph {
  /// Every step, dependencies first.
  std::vector<EvalStep> order;
  /// Per node, the nodes its live reads read (sorted, unique): what reads what.
  std::vector<std::vector<std::uint32_t>> reads_nodes;
  /// What each step of `order` waits for, and what each read (Composition.reads,
  /// captured ones included) waits for, as positions in `order`; and each step's
  /// position by step_index. Empty when the package has no read, no layer in the world, no Geometry
  /// track, no captured outline and no external StepClip (the steps then run node by node,
  /// and nothing runs part of a scene: captures.h).
  StepLists waits;
  std::vector<std::vector<std::uint32_t>> read_steps;
  std::vector<std::uint32_t> position;
  /// Per node, whether its geometry step does not wait for its transform step: a node
  /// in the subtree of a box read in a frame whose points do not follow its world
  /// transform (not a curve, not warped), so that read reaches nothing at or above its
  /// frame. Empty when no node is.
  std::vector<char> unplaced;
  /// Per node, for an unplaced warped node and for one under the view group
  /// (capture_in_view), what its warp's start capture waits for besides its geometry
  /// step's waits, as positions in `order`: its placement in its embedding (captures.cpp
  /// embedding_frame), the transform step on the screen, the transform properties below
  /// its card's root on a card or below the view group under it. Empty when no node needs it.
  std::vector<std::vector<std::uint32_t>> warp_waits;
  /// Per node, whether it is a warped node under the view group (Composition.view_group),
  /// not a curve: its warp's start capture takes its placement in the group's coordinates,
  /// so it waits for its geometry step's waits but its transform step (whose world holds the
  /// camera), and for warp_waits. Empty when no node is.
  std::vector<char> capture_in_view;
  bool operator==(const ReadGraph&) const = default;
};

/// A node a read reaches, and the frame its ancestors stop at: those strictly below
/// `frame` come with it (none when it is the frame; kWorldFrame: all of them).
struct ReadTarget {
  std::uint32_t node = 0, frame = kWorldFrame;
  auto operator<=>(const ReadTarget&) const = default;
};

/// point_frames' value for a node whose points are its own, whatever its placement.
inline constexpr std::uint32_t kOwnPoints = 0xFFFFFFFEu;

/// The frame of what a node draws among what is drawn with it: the root of the card it lies on, the view group it lies
/// under (Composition.view_group), or kWorldFrame on the screen. A warp's points and a captured outline's are taken there.
std::uint32_t embedding_of(const schema::Composition& comp, std::uint32_t node);

/// Per node, the frame its warp's start captures its placement in (embedding_of) for a warped
/// node (a Geometry track with clips); kOwnPoints for a node without a warp.
std::vector<std::uint32_t> warp_frames(const schema::Composition& comp);

/// Per node, how far up its own points follow its placement (the header): kWorldFrame
/// for a curve (its sampling's stretch); the higher of that and its warp frame for a warped
/// node (at any instant, so that one of its warps may hold); kOwnPoints for any other.
std::vector<std::uint32_t> point_frames(const schema::Composition& comp);
/// Whether some drawing of the node is a ParametricCurve, whose sampling follows its stretch in the world.
bool draws_curve(const schema::Node& n);

/// Whether `p` places a node in its parent (its transform's own factors): a node in its
/// own frame (a box read whose frame is its node) follows none of them.
bool places(schema::PropertyId p);

/// Appends what `read` targets: its node, and for a box read every node under it, each
/// with the read's frame, or a higher one where the node's points follow placement
/// further (`frames`: point_frames). A World read in its own node's frame targets
/// nothing (it is the identity). A target that is its own frame brings what makes its
/// points, nothing of what places it (places). NodeReach follows it.
void read_targets(const schema::Composition& comp, const schema::Read& read,
                  std::span<const std::vector<std::uint32_t>> children, std::span<const std::uint32_t> frames,
                  std::vector<ReadTarget>& out);

/// The node whose place at its start an outline captured for `node` is made in (OutlineCapture.place).
inline std::uint32_t outline_place(std::uint32_t node, const schema::OutlineCapture& capture) {
  return capture.place() == kNone ? node : capture.place();
}
/// Whether `end`, one that is the drawing node `n`'s own, may draw an item of a Glyph that does not stand where the
/// Glyph's outlines do, in the place of its item 0. Every other end of a node's own is in its coordinates as it is.
bool own_end_apart(const schema::Node& n, const schema::OutlineEnd& end);
/// Appends what an outline the build captures for `node` is made from, but for what its ends' moves read: its ends, in
/// the frame they are taken in, and there the place it is made in (outline_place).
void outline_targets(const schema::Composition& comp, std::uint32_t node, const schema::OutlineCapture& capture,
                     std::span<const std::vector<std::uint32_t>> children, std::span<const std::uint32_t> frames,
                     std::vector<ReadTarget>& out);

/// A step's index in node-major order: per node, its properties by id, then its
/// transform, paint and geometry (`property` counts for Kind::Property only).
/// What a node's Gradient step reads of the gradient it uses, and of each stop of that one's list.
inline constexpr schema::PropertyId kGradientProps[] = {schema::PropertyId::GradientFrom, schema::PropertyId::GradientTo, schema::PropertyId::Grain};
/// An ImagePaint's and a SoftPicture's, which move it before a use's place.
inline constexpr schema::PropertyId kImageProps[] = {schema::PropertyId::Translation, schema::PropertyId::Angle, schema::PropertyId::Scale};
/// The same of a SoftPicture alone: its blur.
inline constexpr schema::PropertyId kBlurProps[] = {schema::PropertyId::BlurSigma, schema::PropertyId::BlurGrowth, schema::PropertyId::BlurHorizon};
inline constexpr schema::PropertyId kStopProps[] = {schema::PropertyId::StopOffset, schema::PropertyId::FillColor,
                                                    schema::PropertyId::Opacity};
/// The same of a FieldPaint, and of each FieldSet under it.
inline constexpr schema::PropertyId kFieldProps[] = {schema::PropertyId::FieldOffset, schema::PropertyId::FieldSoftness};
inline constexpr schema::PropertyId kSetProps[] = {schema::PropertyId::FieldWeight};
/// The same of a FormPaint, of its Form (whose marks are its geometry step's), of each FormLight under it, and of a FormLamp.
inline constexpr schema::PropertyId kFormPaintProps[] = {schema::PropertyId::FillColor, schema::PropertyId::Opacity, schema::PropertyId::Shade, schema::PropertyId::LightGain};
inline constexpr schema::PropertyId kFormProps[] = {schema::PropertyId::FormMelt};
inline constexpr schema::PropertyId kLightProps[] = {schema::PropertyId::LightGain, schema::PropertyId::LightAt, schema::PropertyId::LightSoftness, schema::PropertyId::LightShadowed};
inline constexpr schema::PropertyId kLampProps[] = {schema::PropertyId::LightGain, schema::PropertyId::LampReach, schema::PropertyId::FillColor};
/// The same of an Edge and of each EdgePlace under it.
inline constexpr schema::PropertyId kEdgeProps[] = {schema::PropertyId::EdgeSoftness, schema::PropertyId::Grain};
inline constexpr schema::PropertyId kEdgePlaceProps[] = {schema::PropertyId::Translation, schema::PropertyId::EdgeSoftness};
/// Light from a form (package.fbs Form, FormLamp, FormPaint, FormLight).
inline bool is_form(schema::NodeKind k) {
  return k == schema::NodeKind::Form || k == schema::NodeKind::FormLamp || k == schema::NodeKind::FormPaint || k == schema::NodeKind::FormLight;
}
/// Of a Footage, for whoever shows it.
inline constexpr schema::PropertyId kFootageProps[] = {schema::PropertyId::SampleTime};
/// What gives a surface what it is coloured by: to a shader's fields a ShaderValue its numbers, a SampledField the moment
/// along its samples and a Footage that along it, to a colour by value a ColorScale its range.
inline schema::PropertyId given_by(schema::NodeKind k) {
  return k == schema::NodeKind::SampledField || k == schema::NodeKind::Footage ? schema::PropertyId::SampleTime
         : k == schema::NodeKind::ColorScale                                   ? schema::PropertyId::ScaleRange
                                                                               : schema::PropertyId::ShaderElement;
}
inline constexpr schema::PropertyId kShaderProps[] = {schema::PropertyId::ShaderElement, schema::PropertyId::SampleTime, schema::PropertyId::ScaleRange};
/// A shader of the package, or what gives one a field (package.fbs Shader).
inline bool is_shader(schema::NodeKind k) { return k == schema::NodeKind::Shader || k == schema::NodeKind::ShaderValue || k == schema::NodeKind::SampledField || k == schema::NodeKind::Inside; }
/// A simulation, and what acts on one (package.fbs Bake, Wind, Pin, Vent).
inline bool is_bake(schema::NodeKind k) { return k == schema::NodeKind::Bake || k == schema::NodeKind::Wind || k == schema::NodeKind::Pin || k == schema::NodeKind::Vent; }
/// A node that only what uses it sees (package.fbs LinearGradient).
inline bool is_definition(schema::NodeKind k) {
  return k == schema::NodeKind::GradientStop || k == schema::NodeKind::StopList || k == schema::NodeKind::LinearGradient ||
         k == schema::NodeKind::RadialGradient || k == schema::NodeKind::SoftPicture || k == schema::NodeKind::ImagePaint ||
          k == schema::NodeKind::FieldPaint || k == schema::NodeKind::FieldSet || k == schema::NodeKind::Table || k == schema::NodeKind::Rig || k == schema::NodeKind::RestMesh || k == schema::NodeKind::Edge || k == schema::NodeKind::EdgePlace ||
         k == schema::NodeKind::Footage || k == schema::NodeKind::ColorScale || k == schema::NodeKind::WideLight || is_shader(k) || is_form(k) || is_bake(k);
}
/// Whether a node stands before the camera in ways of its own (package.fbs Node.world): a layer.
inline bool has_layers(const schema::Node& n) { return n.world() && n.world()->size() > 0; }
/// The layer that holds node `n`, itself or the nearest above it, or -1. No layer lies in another.
inline std::int32_t layer_holding(const schema::Composition& comp, std::uint32_t n) {
  std::int32_t m = std::int32_t(n);
  while (m >= 0 && !has_layers(*comp.nodes()->Get(std::uint32_t(m)))) m = comp.nodes()->Get(std::uint32_t(m))->parent();
  return m;
}
/// layer_holding's layer, and those on whose planes it lies by some entry (package.fbs WorldLayer.on), and those on which they
/// do, each once.
std::vector<std::uint32_t> layers_under(const schema::Composition& comp, std::uint32_t n);
/// The node whose space a 2D node is laid out in: the view group where that is above it, else the scene (0xFFFFFFFF).
inline std::uint32_t layout_space(const schema::Composition& comp, std::uint32_t n) {
  for (std::int32_t m = comp.nodes()->Get(n)->parent(); m >= 0; m = comp.nodes()->Get(std::uint32_t(m))->parent())
    if (std::uint32_t(m) == comp.view_group()) return std::uint32_t(m);
  return 0xFFFFFFFFu;
}
/// Whether two 2D nodes lie on planes that may differ: in different layers, or one in the view group and one not. Where
/// one stands for the other is then a PlaceIn read's answer (package.fbs), and else what is between them alone.
inline bool lie_apart(const schema::Composition& comp, std::uint32_t a, std::uint32_t b) {
  return layer_holding(comp, a) != layer_holding(comp, b) || layout_space(comp, a) != layout_space(comp, b);
}
/// By node, the Space that it lies in or is (package.fbs Space), 0xFFFFFFFF for the scene itself.
inline std::vector<std::uint32_t> spaces_of(const schema::Composition& comp) {
  std::vector<std::uint32_t> out(comp.nodes() ? comp.nodes()->size() : 0, 0xFFFFFFFFu);
  for (std::uint32_t i = 0; i < out.size(); ++i) {
    const std::int32_t up = comp.nodes()->Get(i)->parent();
    if (up >= 0 && std::uint32_t(up) < i) out[i] = out[std::size_t(up)];
    if (const schema::Group* g = comp.nodes()->Get(i)->kind_as_Group(); g && g->space() && out[i] == 0xFFFFFFFFu) out[i] = i;
  }
  return out;
}
/// The Camera node a frame is seen by, the one that Composition.camera names or the first that stands in no Space, or -1.
inline std::int32_t scene_camera(const schema::Composition& comp) {
  if (comp.camera() != 0xFFFFFFFFu) return comp.nodes() && comp.camera() < comp.nodes()->size() ? std::int32_t(comp.camera()) : -1;
  for (std::uint32_t i = 0; comp.nodes() && i < comp.nodes()->size(); ++i)
    if (comp.nodes()->Get(i)->kind_type() == schema::NodeKind::Camera) {
      std::int32_t m = std::int32_t(i);
      for (; m >= 0; m = comp.nodes()->Get(std::uint32_t(m))->parent())
        if (const schema::Group* g = comp.nodes()->Get(std::uint32_t(m))->kind_as_Group(); g && g->space()) break;
      if (m < 0) return std::int32_t(i);
    }
  return -1;
}
/// What something is seen by: a Camera and the group whose transform is its in the frame, 0xFFFFFFFF where there is none, and
/// how high the frame is.
struct Viewer {
  std::uint32_t camera = 0xFFFFFFFFu, group = 0xFFFFFFFFu;
  double height = 0;
};
/// The one that the scene's frame is seen by; that its layers are laid out for (Composition.laid_for); and that a Seen
/// read's place is told by, `through` a Footage's view (Read.frame) or the scene's own.
Viewer eye_of(const schema::Composition& comp);
Viewer laid_for(const schema::Composition& comp);
Viewer asked_of(const schema::Composition& comp, std::uint32_t through);
/// Whether a node counts in its parent's box and layout (package.fbs Part).
inline bool takes_room(schema::Part part) { return part == schema::Part::Content || part == schema::Part::Source; }
/// The nearest node that is `user` or above it and also `source` or above it (each parent before its children), or -1.
template <class Parent>
std::int32_t common_above(std::uint32_t user, std::uint32_t source, Parent&& parent) {
  std::int32_t a = std::int32_t(user), b = std::int32_t(source);
  while (a != b) (a > b ? a : b) = parent(std::uint32_t(a > b ? a : b));
  return a;
}
/// The node that a lamp's place and its user's are taken under: as common_above, but above the lamp itself.
template <class Parent>
std::int32_t lit_above(std::uint32_t user, std::uint32_t lamp, Parent&& parent) {
  const std::int32_t common = common_above(user, lamp, parent);
  return common == std::int32_t(lamp) ? parent(lamp) : common;
}
/// The sheet that a node lies on: the in-world card that it is or is on, or -1, the scene's.
inline std::int32_t sheet_of(const schema::Composition& comp, std::uint32_t node) {
  for (std::int32_t m = std::int32_t(node); m >= 0; m = comp.nodes()->Get(std::uint32_t(m))->parent()) {
    const schema::Embedding own = comp.nodes()->Get(std::uint32_t(m))->embedding();
    if (own != schema::Embedding::Inherit) return own == schema::Embedding::PlanarInWorld ? m : -1;
  }
  return -1;
}
/// Under which nodes a paint's user and the source or lamp that it takes are placed for one another: `common`, the one above
/// both; or, on two sheets, each under its own.
inline std::array<std::int32_t, 2> sheets_of(const schema::Composition& comp, std::uint32_t user, std::uint32_t from, std::int32_t common) {
  const std::int32_t a = sheet_of(comp, user), b = sheet_of(comp, from);
  return a == b ? std::array{common, common} : std::array{a, b};
}
/// A sibling's key in the 2D paint order (its ZIndex, then its PaintRank, a NaN as 0; ties by node order): a clip below
/// its siblings and a mask above them, whatever they hold (package.fbs Part).
inline std::pair<double, double> paint_key(schema::Part part, double z, double rank) {
  constexpr double inf = std::numeric_limits<double>::infinity();
  if (part == schema::Part::Clip) return {-inf, -inf};
  if (part == schema::Part::Mask) return {inf, inf};
  return {std::isnan(z) ? 0.0 : z, std::isnan(rank) ? 0.0 : rank};
}
/// Calls `visit` with a path, which is drawn, and with each alternate it may draw in place of its own (package.fbs
/// PathAlternate), all of which have a rest, a fill_paint and a stroke_paint.
template <class F>
void each_drawing(const schema::Path2D& path, F&& visit) {
  visit(path);
  const auto* s = path.source_as_PathSwitch();
  if (s && s->alternates())
    for (const schema::PathAlternate* a : *s->alternates()) visit(*a);
}
/// The images on a surface, or on what is painted onto surfaces; null for none.
inline const flatbuffers::Vector<flatbuffers::Offset<schema::SurfaceMap>>* maps_of(const schema::Node& n) {
  if (const schema::SurfaceMark* m = n.kind_as_SurfaceMark()) return m->maps();
  const schema::Surface* s = n.kind_as_Surface();
  return s ? s->maps() : nullptr;
}
/// The uses of definitions a node paints with (package.fbs PaintUse).
inline std::vector<const schema::PaintUse*> paint_uses(const schema::Node& n) {
  std::vector<const schema::PaintUse*> out;
  if (const schema::Path2D* path = n.kind_as_Path2D())
    each_drawing(*path, [&](const auto& drawing) {
      for (const schema::PaintUse* use : {drawing.fill_paint(), drawing.stroke_paint()})
        if (use) out.push_back(use);
    });
  if (const auto* maps = maps_of(n))
    for (const schema::SurfaceMap* m : *maps)
      if (m->paint()) out.push_back(m->paint());
  return out;
}
/// The FormPaints that a path may fill with, itself or by an alternate.
inline std::vector<const schema::PaintUse*> fill_forms(const schema::Composition& comp, const schema::Node& n) {
  std::vector<const schema::PaintUse*> out;
  if (const schema::Path2D* path = n.kind_as_Path2D())
    each_drawing(*path, [&](const auto& drawing) {
      const schema::PaintUse* use = drawing.fill_paint();
      if (use && use->node() < comp.nodes()->size() && comp.nodes()->Get(use->node())->kind_as_FormPaint()) out.push_back(use);
    });
  return out;
}
/// The Shader node that gives a surface's material (package.fbs Surface.shader); 0xFFFFFFFF for none, and for any other node.
inline std::uint32_t material_of(const schema::Node& n) {
  if (const schema::Density* d = n.kind_as_Density()) return d->shader();
  const schema::Surface* s = n.kind_as_Surface();
  return s ? s->shader() : 0xFFFFFFFFu;
}
/// The Inside that a surface's body is made of (package.fbs Surface.inside); 0xFFFFFFFF for none, and for any other node.
inline std::uint32_t inside_of(const schema::Node& n) {
  const schema::Surface* s = n.kind_as_Surface();
  return s ? s->inside() : 0xFFFFFFFFu;
}
/// And the Shader node of that; 0xFFFFFFFF for none.
inline std::uint32_t matter_of(const schema::Composition& comp, const schema::Node& n) {
  const std::uint32_t inside = inside_of(n);
  const schema::Inside* of = inside < comp.nodes()->size() ? comp.nodes()->Get(inside)->kind_as_Inside() : nullptr;
  return of ? of->shader() : 0xFFFFFFFFu;
}
/// The ColorScale that a surface is coloured by (package.fbs ColorBy.scale); 0xFFFFFFFF for none, and for any other node.
inline std::uint32_t scale_of(const schema::Node& n) {
  const schema::Surface* s = n.kind_as_Surface();
  return s && s->color_by() ? s->color_by()->scale() : 0xFFFFFFFFu;
}
/// `paint_uses`, and what lies under the lights of each that is a FormPaint.
inline std::vector<const schema::PaintUse*> paint_uses_under(const schema::Composition& comp, std::uint32_t i) {
  std::vector<const schema::PaintUse*> out = paint_uses(*comp.nodes()->Get(i));
  for (std::size_t k = 0, own = out.size(); k < own; ++k)
    if (const schema::FormPaint* lit = out[k]->node() < comp.nodes()->size() ? comp.nodes()->Get(out[k]->node())->kind_as_FormPaint() : nullptr; lit && lit->base()) out.push_back(lit->base());
  return out;
}
/// The Shader nodes that give a node its look: a surface's material and what its body is made of inside, and what a path's fill and stroke use, by itself or under a
/// form's lights, each once.
inline std::vector<std::uint32_t> shaders_worn(const schema::Composition& comp, std::uint32_t i) {
  const schema::Node& n = *comp.nodes()->Get(i);
  std::vector<std::uint32_t> out;
  for (const std::uint32_t shader : {material_of(n), matter_of(comp, n)})
    if (shader != 0xFFFFFFFFu && std::find(out.begin(), out.end(), shader) == out.end()) out.push_back(shader);
  if (n.kind_as_Path2D())
    for (const schema::PaintUse* use : paint_uses_under(comp, i))
      if (use->node() < comp.nodes()->size() && comp.nodes()->Get(use->node())->kind_as_Shader() && std::find(out.begin(), out.end(), use->node()) == out.end()) out.push_back(use->node());
  return out;
}
/// The Edge of a path's fill; 0xFFFFFFFF for none, and for any other node.
inline std::uint32_t edge_of(const schema::Node& n) {
  const schema::Path2D* path = n.kind_as_Path2D();
  return path ? path->edge() : 0xFFFFFFFFu;
}
/// Whether it has a definition to paint with, an edge, a shader's material, an inside, or a scale that its colours come from.
inline bool uses_paint(const schema::Node& n) {
  return edge_of(n) != 0xFFFFFFFFu || material_of(n) != 0xFFFFFFFFu || scale_of(n) != 0xFFFFFFFFu || inside_of(n) != 0xFFFFFFFFu || !paint_uses(n).empty();
}
/// The StopList of a gradient, a ColorScale, a FieldPaint, a FormLight or an Edge; 0xFFFFFFFF for none, and for any other node.
inline std::uint32_t stops_of(const schema::Node& n) {
  if (const auto* g = n.kind_as_LinearGradient()) return g->stops();
  if (const auto* g = n.kind_as_RadialGradient()) return g->stops();
  if (const auto* s = n.kind_as_ColorScale()) return s->stops();
  if (const auto* f = n.kind_as_FieldPaint()) return f->stops();
  if (const auto* f = n.kind_as_FormLight()) return f->stops();
  if (const auto* e = n.kind_as_Edge()) return e->stops();
  return 0xFFFFFFFFu;
}

/// The nodes, over all instants, whose state a read of `node` on `channel` (in `frame`) takes, each with its ancestors; of a
/// box the subtree is left to the asker. A Seen and a PlaceIn read take the layers they ask of, and the layouts of those,
/// each made for the camera and the view group at a moment of its own: so both, also where the frame's are not in the read.
std::vector<std::uint32_t> nodes_read(const schema::Composition& comp, std::uint32_t node, schema::ReadChannel channel, std::uint32_t frame);

std::size_t step_index(std::uint32_t node, EvalStep::Kind kind, schema::PropertyId property = {});
/// Why component `component` of `read` is malformed, or
/// nothing: the rule each Composition.reads entry is held to, and a read first met at the
/// external step stage (step_bake.h). Its node's parents must precede it.
std::optional<std::string> read_entry_invalid(const schema::Composition& comp, const ReadAt& read, std::uint32_t component);
/// The steps (step_index) `read` waits for: the one per-channel rule, for the read
/// graph's reads and for a read first met at the external step stage (step_bake.h).
/// `unplaced` is ReadGraph::unplaced (empty for none). Of a read of one drawing (Read.drawing), all but what the
/// expressions of that drawing read, which read_graph adds. What a RigNumber read waits for hangs on which number it is:
/// rig_waits has that, and this gives none.
std::vector<std::size_t> read_dependencies(const schema::Composition& comp, const ReadAt& read,
                                           std::span<const std::vector<std::uint32_t>> children,
                                           std::span<const char> unplaced);
/// The steps the place of a node in `frame` waits for, as it is where the node draws one drawing whatever its Choice
/// holds: a World read's there, but for a Glyph's Choice.
std::vector<std::size_t> drawing_place(const schema::Composition& comp, std::uint32_t node, std::uint32_t frame);
/// Per node, its children in node order, but for clips and masks (package.fbs Part), which no box but their own counts: a
/// clip or a mask may be placed by the box of its group.
std::vector<std::vector<std::uint32_t>> content_of(const schema::Composition& comp);

/// Of each RigNumber read (package.fbs Rig.readings), by its index, the live reads that the inputs which reach it take: `own`, the
/// numbers of rigs among them, and `all`, what those take in turn in their place. Empty lists of any other read, and none at all
/// where nothing reads a rig. Nothing, with EXPR_READ_CYCLE, where a number comes back to itself.
struct RigWaits {
  std::vector<std::vector<std::uint32_t>> own, all;
};
std::optional<RigWaits> rig_waits(const schema::ScenePackage& package, const Graph& graph, ir::Diagnostics& diagnostics);
/// The outputs of `values` that reach number `component` of a rig, or nothing where it has no such number.
std::optional<std::vector<std::uint32_t>> rig_inputs(const schema::Rig& rig, std::uint32_t component);

/// The order of a package whose expressions validated: EXPR_READ_CYCLE (naming the
/// nodes of one cycle) when the live reads make one, and nothing then.
std::optional<ReadGraph> read_graph(const schema::ScenePackage& package, const Graph& graph,
                                    ir::Diagnostics& diagnostics);

/// The nodes whose evaluated state can change a node's points, style or transform,
/// prepared once per package. From a node: its ancestors, and every node a read in
/// its own or its ancestors' values targets (base values, every clip on its tracks,
/// its geometry's expressions; captured reads included), a box read reaching its
/// target's whole subtree; and so on from each node reached, transitively. A node a
/// read in a frame reaches brings its ancestors only up to below the frame (a curve
/// in a box read's subtree, all of them: reads.h's header).
class NodeReach {
 public:
  /// The package's reach, its expressions and reads checked as the build's
  /// validation does (facts_through_reads: read entries, Read leaves and parent
  /// order; PACKAGE_INVALID) and its live reads free of a cycle between evaluation
  /// steps (read_graph: EXPR_READ_CYCLE); nothing, with the diagnostics, otherwise.
  /// A loop of nodes is no error (a capture looks only backwards, and a node may
  /// read itself).
  static std::optional<NodeReach> of(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

  /// What `node` reaches: sorted, unique, without `node`. Costs what it visits: a
  /// package without reads follows the parent chain. PACKAGE_INVALID, and nothing,
  /// for a node past the package's node count.
  std::optional<std::vector<std::uint32_t>> reached(std::uint32_t node, ir::Diagnostics& diagnostics) const;

  /// What a set of nodes reaches, found in one traversal, with a shortest chain to each:
  /// what `reached` follows, but a read's target with all its ancestors whatever its
  /// frame (the evaluator's mask is per node: reads.cpp).
  class Chains {
   public:
    /// From one of the nodes to `target`, `target` last: each node reaches the next
    /// through what `reached` follows (its parent, or a node its values' reads
    /// target). Empty when none of them reaches `target`; one node when it is one.
    std::vector<std::uint32_t> to(std::uint32_t target) const;

   private:
    friend class NodeReach;
    std::vector<std::uint32_t> by_;  // per node: the node it was reached from, or a sentinel
  };
  /// The chains from `from`, and from where the nodes of `placed` stand: what their placing values, and those of their
  /// ancestors, reach, and not what else they show (every node in range).
  Chains chains(std::span<const std::uint32_t> from, std::span<const std::uint32_t> placed = {}) const;

  /// Per node, whether it reaches one of `targets` or is one (every node in range), as
  /// `chains` follows it, walked backwards once from all of them.
  std::vector<char> reaching(std::span<const std::uint32_t> targets) const;

 private:
  std::vector<std::int32_t> parent_;
  std::vector<std::uint32_t> depth_;               // per node: its ancestors' count
  std::vector<std::vector<ReadTarget>> targets_;  // per node: what its values' reads target; empty without reads
  std::vector<std::vector<ReadTarget>> place_;    // per node: those of its placing values' only (places)
};

/// A node's path geometry in local units, for box reads: verbs and x, y per point.
struct LocalPath {
  std::span<const std::uint8_t> verbs;
  std::span<const double> points;
  std::span<const double> solid = {};  // a surface's points instead: x, y and z of each
  /// A curve sampled in cubics (plot.h CurveForm): neither its handles nor where one cubic ends and the
  /// next begins are its author's, so its box, of either kind, is of the line itself.
  bool traced = false;
};

/// The box of node `node`'s subtree in `scene` (the header): over every control
/// point, or only the anchors (the on-curve points), or of a `traced` path its line, each carried through its node's
/// world transform, or through `in_frame(m)` when it is given (R(m) of a read in a
/// frame); min x, y, z then max x, y, z, and zeros when the subtree has no point.
/// `children` lists each node's children; `path(i)` gives node i's path, or nothing
/// for a node without one, whose bounds' corners stand in: its world
/// bounds, or its local bounds through `in_frame(m)`. For a surface it gives the points it
/// is drawn by (`solid`: a mesh's, asked for only under a transform that turns it, or a
/// formula's over its grid), since the box of a turned box is larger than the turned solid's;
/// with none given, its local bounds stand in. For a StepTrail (trail.h) it gives
/// the whole polyline's points (no verbs), which the box indexes by segment: the drawn
/// window's box carried through serves where each output coordinate takes one input
/// coordinate, and those points, the window's and the head, under any other transform.
std::array<double, 6> subtree_box(std::uint32_t node, bool anchors, const EvaluatedScene& scene,
                                  std::span<const std::vector<std::uint32_t>> children,
                                  const std::function<std::optional<LocalPath>(std::uint32_t)>& path,
                                  const std::function<const Mat4&(std::uint32_t)>& in_frame = {});
/// The box of one path's points through `in_frame` by the same rule: over every control point or only the
/// anchors, zeros for a path with none.
std::array<double, 6> path_box(const LocalPath& path, bool anchors, const Mat4& in_frame);

}  // namespace palladion::eval
