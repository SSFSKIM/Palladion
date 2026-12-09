// The range evaluator (range.h): enclosures over [t0, t1) that follow scene.cpp's
// computation of an instant step by step, with intervals in place of values.
//
// For V1's read, in the order scene.cpp computes an instant:
//
// - Base values (Preparer::value): a Constant, or an expression kept as a program when
//   it varies (Time or a read) and otherwise evaluated once; the same rule builds each
//   Source here, so a constant is the evaluator's own double. A varying one is
//   Program::evaluate(Box) over the range's seconds with its live reads as intervals.
// - A track (track_value): the range is cut at every clip boundary inside it; in each
//   piece ClipIndex::select (captures.h, the evaluator's own selection) picks the same
//   active or held clip at every instant. Active: the clip's value over the piece;
//   held: its end value as a point; neither: the base. Additive clips add their value
//   while they run and their end after, in track order, released ones nothing after
//   their end. Rotation: a constant base only (normalized by unit_quaternion, as
//   run_step does); a Rotation track or expression is refused.
// - A clip's value (clip_value): a Tween's from + ((to - from) * r) with r the progress
//   interval through the rate program; an ExprClip at clip-local seconds; a
//   ProgressClip at progress, its start value and elapsed seconds, with its captures in
//   place of their reads. A Spring (its bake is a later stage's), a WarpClip and a clip
//   with no content are refused.
// - What a clip computes once (captures.cpp): its start is its predecessor's end, or
//   the base at its start with the base's live reads taken in state 2 there; its
//   captures are taken in state 2 at its start; its end is end_value_of (scene.cpp)
//   from its start and captures with its live reads in state 1 at its end (a step's in
//   state 2). Each read is computed from SceneEvaluator::evaluate_in's scene, as
//   take_reads does (subtree_box for a box), on the package with every row place()
//   wrote baked in; before that, instant_read walks what the read depends on in that
//   state (the clips selected there, the geometry and transforms it reaches) and
//   refuses what a range over it would refuse. The state leaves the reading clip in
//   where captures.cpp leaves it out; that differs only for a zero-length step whose
//   captures reach the property it writes, which is refused. Everything of this
//   reconstruction is behind start_point, end_point and captures_point.
// - Progress, clip-local seconds and time: one ulp outward at each end, then no
//   further than their real values reach ([0, 1]; at or above 0).
// - Runtime inputs: one in an expression is refused where that expression is used;
//   one reached through reads, where the read leads, so the diagnostic names the node
//   and property that hold it with the chain of reads from the query.
// - The transform (run_step): local_transform's T * R * Rz(angle) * S, a layout
//   origin added to its translation (the pose in force at each frame of the range, or
//   a trial's origin), world = parent world * local, all mirrored op for op through
//   the table's rules. A trial origin reaches everything that reads the node on trial;
//   what may depend on it is cached apart (Impl::Trial).
// - Geometry and box reads (run_geometry, subtree_box): a path resource's points; a
//   sampled curve's polyline from its resource, as Preparer::geometry realizes it; a
//   trimmed or dashed path's points where its trim is constant over the range, from the
//   evaluator's own scene. Every control point (or anchor) through its world interval,
//   min and max per axis. Everything else that draws is refused by name.
// - Paint (the paint step, frame_snapshot.cpp's draws): presence is the conjunction of
//   the chain's Visible on the pieces between their tracks' steps; a footprint applies
//   the caller's draw tests (RangeOptions) to upper bounds and inflates by half the
//   stroke's width.
#include "palladion/eval/range.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>

#include "palladion/eval/captures.h"
#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/glyph_nodes.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/resources.h"
#include "palladion/eval/scene.h"
#include "palladion/eval/time.h"
#include "scene_impl.h"

namespace palladion::eval {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

// ------------------------------------------------------------------ arithmetic

/// The operation table's interval rule for `op`: an enclosure of every f64 result of
/// the operation over its operands' intervals (expr_ops.h). Each operation this file
/// performs on endpoints goes through one, in the order scene.cpp performs it.
Interval rule(ExprOp op, const Interval& a, const Interval& b = {}) {
  const Interval x[2] = {a, b};
  return op_row(op).interval(x, OpContext{});
}
Interval add(const Interval& a, const Interval& b) { return rule(ExprOp::Add, a, b); }
Interval sub(const Interval& a, const Interval& b) { return rule(ExprOp::Sub, a, b); }
Interval mul(const Interval& a, const Interval& b) { return rule(ExprOp::Mul, a, b); }
Interval neg(const Interval& a) { return rule(ExprOp::Neg, a); }

/// One ulp outward: what time, progress and seconds are widened by, so that an
/// instant between two Flicks (and its exact real value) lies inside.
double below(double v) { return std::isfinite(v) ? std::nextafter(v, -kInf) : v; }
double above(double v) { return std::isfinite(v) ? std::nextafter(v, kInf) : v; }

/// std::cos or std::sin of the angle as local_transform takes them: the table's rule
/// over an interval; at a point, the libm value, widened by one ulp except at 0 (a
/// library may compute both through sincos, which need not round alike).
Interval trig(const Interval& angle, bool is_sin) {
  const Interval r = rule(is_sin ? ExprOp::Sin : ExprOp::Cos, angle);
  if (!angle.is_point() || angle.lo == 0 || r.empty()) return r;
  Interval w = r;
  w.lo = below(r.lo);
  w.hi = above(r.hi);
  return w;
}

/// The hull of two enclosures, marks carried; an empty one (no value) adds none.
Interval hull(const Interval& a, const Interval& b) {
  Interval r = a.empty() ? b : b.empty() ? a : Interval::of(std::min(a.lo, b.lo), std::max(a.hi, b.hi));
  r.may_jump = a.may_jump || b.may_jump;
  r.may_be_nan = a.may_be_nan || b.may_be_nan;
  return r;
}

bool finite(const Interval& v) {
  return !v.empty() && !v.may_be_nan && std::isfinite(v.lo) && std::isfinite(v.hi);
}

/// Seconds over [a, b]: FrameGrid::seconds at each end, one ulp outward.
/// Never below 0 where the range starts at or after 0 (seconds(0) is 0 exactly).
Interval seconds_over(std::int64_t a, std::int64_t b) {
  const double lo = below(FrameGrid::seconds(a));
  return Interval::of(a >= 0 ? std::max(0.0, lo) : lo, above(FrameGrid::seconds(b)));
}

using Mat4i = std::array<Interval, 16>;
using Vec4i = std::array<Interval, 4>;

Vec4i points(const Vec4& v) {
  Vec4i out;
  for (int j = 0; j < 4; ++j) out[std::size_t(j)] = Interval::point(v[std::size_t(j)]);
  return out;
}

/// scene.cpp's multiply: s = s + (a[k * 4 + r] * b[c * 4 + k]) from s = 0.
Mat4i multiply(const Mat4i& a, const Mat4i& b) {
  Mat4i out;
  for (int c = 0; c < 4; ++c)
    for (int r = 0; r < 4; ++r) {
      Interval s = Interval::point(0);
      for (int k = 0; k < 4; ++k) s = add(s, mul(a[std::size_t(k * 4 + r)], b[std::size_t(c * 4 + k)]));
      out[std::size_t(c * 4 + r)] = s;
    }
  return out;
}

/// scene.cpp's local_transform: T * R * Rz(angle) * S, `q` a unit quaternion.
Mat4i local_transform(const Vec4i& t, const Vec4i& q, const Interval& angle, const Vec4i& s) {
  const Interval &x = q[0], &y = q[1], &z = q[2], &w = q[3];
  const Interval one = Interval::point(1), two = Interval::point(2), zero = Interval::point(0);
  const Interval r[3][3] = {
      {sub(one, mul(two, add(mul(y, y), mul(z, z)))), mul(two, sub(mul(x, y), mul(z, w))),
       mul(two, add(mul(x, z), mul(y, w)))},
      {mul(two, add(mul(x, y), mul(z, w))), sub(one, mul(two, add(mul(x, x), mul(z, z)))),
       mul(two, sub(mul(y, z), mul(x, w)))},
      {mul(two, sub(mul(x, z), mul(y, w))), mul(two, add(mul(y, z), mul(x, w))),
       sub(one, mul(two, add(mul(x, x), mul(y, y))))},
  };
  const Interval c = trig(angle, false), sn = trig(angle, true);
  const Interval rz[3][3] = {{c, neg(sn), zero}, {sn, c, zero}, {zero, zero, one}};
  Mat4i m;
  for (int k = 0; k < 16; ++k) m[std::size_t(k)] = Interval::point(k % 5 == 0 ? 1 : 0);
  for (int row = 0; row < 3; ++row)
    for (int col = 0; col < 3; ++col) {
      Interval v = zero;
      for (int k = 0; k < 3; ++k) v = add(v, mul(r[row][k], rz[k][col]));
      m[std::size_t(col * 4 + row)] = mul(v, s[std::size_t(col)]);
    }
  m[12] = t[0];
  m[13] = t[1];
  m[14] = t[2];
  return m;
}

// ------------------------------------------------------------------ what the package holds

/// A Value as the evaluator reads it (Preparer::value), with what it reaches.
struct Source {
  ValueSource v;
  std::vector<std::uint32_t> live, captured;  // the reads it reaches (Composition.reads)
  bool input = false;    // a runtime input in its own expression: refused where it is used
  bool through = false;  // one reached through its reads: refused where that read leads
};

/// What a clip's own expressions reach.
struct ClipInfo {
  std::vector<std::uint32_t> live, captured;
  bool input = false, through = false;
  std::string what;  // "Node (node 3).translation clip 1"
};

struct TrackInfo {
  TrackEval eval;  // the evaluator's form of the track, its clips' programs compiled alike
  std::vector<ClipInfo> info;
};

/// Where a node's points come from, for a box read and a footprint.
enum class Geo : std::uint8_t {
  None,      // no geometry: a group, container, tracker, camera or light; a typeset node drawn by glyphs
  Resource,  // path data of the package: a Path2D's PathResource, a Text's or Equation's outlines
  Sampled,   // a SampledCurve: the polyline of its SampledFunction resource
  Refused,   // geometry this file does not enclose: `refusal` says why
};

struct NodeInfo {
  std::int32_t parent = -1;
  std::vector<std::uint32_t> children;
  S::NodeKind kind = S::NodeKind::NONE;
  S::Embedding embedding = S::Embedding::Screen;  // resolved
  std::string name;
  std::array<Source, kPropertyCount> base{};
  std::array<std::int32_t, kPropertyCount> track{};
  std::vector<std::pair<std::int64_t, std::array<double, 2>>> poses;  // by frame
  Geo geo = Geo::None;
  const ir::DiagnosticCode* refusal_code = nullptr;
  std::string refusal;
  std::span<const std::uint8_t> verbs;  // Resource: the package's; Sampled: `polyline`'s
  std::span<const double> points;
  EvaluatedPath polyline;  // Sampled
  bool ops = false;  // a trim or dash is declared: a box read takes what apply_path_ops leaves
};

struct ReadInfo {
  std::uint32_t node = 0;
  S::ReadChannel channel = S::ReadChannel::Property;
  S::PropertyId property = S::PropertyId::Translation;
  std::uint32_t component = 0;
  bool captured = false;
};

using RangeKey = std::tuple<std::uint32_t, std::int64_t, std::int64_t>;

/// A link of the chain a refusal names; popped when the computation returns.
class Link {
 public:
  Link(std::vector<std::string>& chain, std::string what) : chain_(chain) { chain_.push_back(std::move(what)); }
  ~Link() { chain_.pop_back(); }
  Link(const Link&) = delete;
  Link& operator=(const Link&) = delete;

 private:
  std::vector<std::string>& chain_;
};

const char* channel_name(S::ReadChannel c) {
  switch (c) {
    case S::ReadChannel::Property: return "property";
    case S::ReadChannel::World: return "world transform";
    case S::ReadChannel::AnchorBox: return "anchor box";
    case S::ReadChannel::PointsBox: return "points box";
  }
  return "unknown channel";
}

/// What is cached per (node, range): with a trial origin, what depends on the node
/// on trial is kept apart (RangeEvaluator::Impl::Trial).
struct Answers {
  std::map<std::tuple<std::uint32_t, std::uint32_t, std::int64_t, std::int64_t>, Vec4i> props;
  std::map<RangeKey, Mat4i> locals, worlds;
  std::map<std::tuple<std::uint32_t, bool, std::int64_t, std::int64_t>, SweptBox> boxes;
  void clear() {
    props.clear();
    locals.clear();
    worlds.clear();
    boxes.clear();
  }
};

}  // namespace

struct RangeEvaluator::Impl {
  const ir::Container* container = nullptr;
  const S::ScenePackage* pkg = nullptr;
  const S::Composition* comp = nullptr;
  RangeOptions options;
  FrameGrid grid{1, 1};
  std::vector<double> inputs;  // each slot's default: the values a SceneEvaluator takes
  std::vector<Interval> input_box;
  Graph graph;
  std::vector<NodeFacts> facts;    // validate()'s
  std::vector<NodeFacts> through;  // facts_through_reads': a runtime input reached through reads
  std::vector<NodeInfo> nodes;
  std::vector<std::vector<std::uint32_t>> children;
  std::vector<TrackInfo> tracks;
  std::vector<ReadInfo> reads;
  ReadGraph steps;
  std::optional<NodeReach> reach;
  bool unbaked_spring = false;

  // Point evaluation, made when first needed, on the package with every row place()
  // wrote baked into it (`placed`: the package unpacked, the rows added, packed again).
  std::unique_ptr<S::ScenePackageT> placed;
  std::vector<std::uint8_t> placed_ir;
  std::optional<ir::Container> placed_container;
  mutable std::optional<SceneEvaluator> scene;
  mutable bool scene_tried = false;
  mutable std::vector<ir::Diagnostic> scene_failure;
  mutable std::map<std::pair<std::int64_t, int>, EvaluatedScene> states;  // 0 frame, 1 left limit, 2 steps applied

  // A trial origin (box() with an origin): the node on trial and its origin, and which
  // nodes' values (`value`) and boxes (`box`) may depend on its origin: the node, what
  // reaches it (NodeReach), and a box over any of those.
  struct Trial {
    std::uint32_t node = 0;
    std::array<Interval, 2> origin{};
    const std::vector<char>* value = nullptr;
    const std::vector<char>* box = nullptr;
  };
  mutable std::optional<Trial> trial;
  mutable std::set<std::pair<std::uint32_t, std::uint32_t>> trial_free_ends;  // this trial's verdicts
  mutable RangeWork work;
  mutable std::map<std::uint32_t, std::pair<std::vector<char>, std::vector<char>>> trial_reach;

  // Answers, by (node, range); place() clears them.
  mutable Answers plain, tried;
  mutable std::map<std::pair<std::uint32_t, std::uint32_t>, Vec4> starts, ends;
  mutable std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<double>> captures;
  mutable std::map<RangeKey, std::vector<FootprintBox>> footprints;
  mutable std::set<std::tuple<int, std::uint32_t, std::uint32_t, std::int64_t, std::int64_t>> busy, checked;
  mutable std::vector<std::string> chain;

  Answers& value_answers(std::uint32_t node) const {
    return trial && (*trial->value)[node] ? tried : plain;
  }
  Answers& box_answers(std::uint32_t node) const { return trial && (*trial->box)[node] ? tried : plain; }

  // ---------------------------------------------------------------- refusals

  std::string name(std::uint32_t i) const { return i < nodes.size() ? nodes[i].name : "node " + std::to_string(i); }

  bool refuse(ir::Diagnostics& d, const ir::DiagnosticCode& code, std::int64_t node, std::string message,
              std::int64_t t0 = 0, std::int64_t t1 = 0) const {
    if (!chain.empty()) {
      message += "; reached through ";
      for (std::size_t k = 0; k < chain.size(); ++k) message += (k ? ", then " : "") + chain[k];
    }
    ir::Diagnostic& diag = d.add(code, std::move(message));
    if (node >= 0 && comp && comp->nodes() && std::uint32_t(node) < comp->nodes()->size()) {
      const S::Node& n = *comp->nodes()->Get(std::uint32_t(node));
      diag.node_id = n.id();
      if (const auto* p = n.provenance()) {
        if (p->file()) diag.file = p->file()->str();
        diag.line = p->line();
      }
    }
    if (t1 > t0) {
      diag.time_start = t0;
      diag.time_end = t1;
    }
    return false;
  }
  bool unsupported(ir::Diagnostics& d, std::uint32_t node, const std::string& what) const {
    return refuse(d, ir::code("LAYOUT_UNSUPPORTED"), node, name(node) + ": " + what);
  }
  bool unavailable(ir::Diagnostics& d, std::uint32_t node, const std::string& what) const {
    return refuse(d, ir::code("BAKE_INPUT_UNAVAILABLE"), node, name(node) + ": " + what);
  }
  bool invalid(ir::Diagnostics& d, std::int64_t node, const std::string& what) const {
    return refuse(d, ir::code("PACKAGE_INVALID"), node, (node >= 0 ? name(std::uint32_t(node)) + ": " : "") + what);
  }
  bool runtime_input(ir::Diagnostics& d, std::uint32_t node, const std::string& what) const {
    return refuse(d, ir::code("RUNTIME_INPUT_IN_BAKED_SINK"), node,
                  name(node) + ": " + what + " depends on a runtime input, and a range at build has no slider's value");
  }

  // ---------------------------------------------------------------- creation

  bool prepare(ir::Diagnostics& d);
  bool make_source(S::Value type, const void* v, std::uint32_t components, std::uint32_t params, Source& out,
                   const std::string& what, std::uint32_t node, ir::Diagnostics& d);
  std::shared_ptr<const Program> compile(std::span<const std::uint32_t> outputs, std::uint32_t params,
                                         const std::string& what, std::uint32_t node, ir::Diagnostics& d) {
    std::string error;
    auto p = Program::compile(graph, outputs, params, std::uint32_t(inputs.size()), error);
    if (!p) {
      invalid(d, node, what + ": " + error);
      return nullptr;
    }
    return std::make_shared<const Program>(std::move(*p));
  }
  void reached(std::span<const std::uint32_t> outputs, std::vector<std::uint32_t>& live,
               std::vector<std::uint32_t>& captured, bool& input, bool& input_through) const {
    for (std::uint32_t r : reads_of(graph, outputs)) (reads[r].captured ? captured : live).push_back(r);
    for (std::uint32_t o : outputs) {
      input = input || facts[o].has_runtime_input;
      input_through = input_through || through[o].has_runtime_input;
    }
  }
  void geometry(std::uint32_t i, const TypesetIndex& typeset, const std::set<std::uint32_t>& warped,
                const std::set<std::uint32_t>& trim_tracked, const std::set<std::int32_t>& glyph_parents);

  // ---------------------------------------------------------------- point evaluation

  const SceneEvaluator* evaluator(ir::Diagnostics& d) const;
  /// The scene evaluator's state `which` at `t` (0 a frame, 1 the left limit, 2 the
  /// steps applied).
  const EvaluatedScene* state(std::int64_t t, int which, ir::Diagnostics& d) const;
  /// The values read `rs` take in state `which` at `t`, each first checked to reach
  /// only what a range encloses (instant_read), and none on trial (trial_free); `rd`
  /// holds them by read index.
  bool read_points(std::span<const std::uint32_t> rs, std::int64_t t, int which, std::vector<double>& rd,
                   ir::Diagnostics& d) const;
  std::optional<double> read_value(const EvaluatedScene& sc, std::uint32_t r, ir::Diagnostics& d) const;
  /// Whether what a value read in state `which` at `t` depends on is what a range
  /// over it would enclose, with the same refusals: the clips selected there (a
  /// Spring, a warp, a runtime input, a tie), the geometry and transforms a box or
  /// world read reaches. Values are not compared: at an instant they are the evaluator's.
  bool instant_read(std::uint32_t r, std::int64_t t, int which, ir::Diagnostics& d) const;
  bool instant_property(std::uint32_t node, S::PropertyId id, std::int64_t t, int which, ir::Diagnostics& d) const;
  bool instant_source(const Source& s, std::uint32_t node, const std::string& what, std::int64_t t, int which,
                      ir::Diagnostics& d) const;
  bool instant_clip(std::uint32_t k, std::uint32_t c, std::int64_t t, int which, ir::Diagnostics& d) const;
  bool instant_world(std::uint32_t node, std::int64_t t, int which, ir::Diagnostics& d) const;
  bool instant_box(std::uint32_t node, std::int64_t t, int which, ir::Diagnostics& d) const;
  /// Under a trial origin, whether reads `rs` (a value a clip takes once) may depend
  /// on it: refused by name, since no scene holds a trial.
  bool trial_free(std::span<const std::uint32_t> rs, std::uint32_t reader, ir::Diagnostics& d) const;
  std::optional<Vec4> start_point(std::uint32_t k, std::uint32_t c, ir::Diagnostics& d) const;
  std::optional<Vec4> end_point(std::uint32_t k, std::uint32_t c, ir::Diagnostics& d) const;
  std::optional<std::vector<double>> captures_point(std::uint32_t k, std::uint32_t c, ir::Diagnostics& d) const;
  bool kind_enclosed(std::uint32_t k, std::uint32_t c, ir::Diagnostics& d) const;
  bool reaches_step(std::span<const std::uint32_t> reads, std::uint32_t node, S::PropertyId property) const;

  // ---------------------------------------------------------------- ranges

  std::optional<Vec4i> property(std::uint32_t node, S::PropertyId id, std::int64_t a, std::int64_t b,
                                ir::Diagnostics& d) const;
  std::optional<Vec4i> generic(std::uint32_t node, S::PropertyId id, std::int64_t a, std::int64_t b,
                               ir::Diagnostics& d) const;
  std::optional<Vec4i> source(const Source& s, std::uint32_t components, std::uint32_t node, const std::string& what,
                              std::int64_t a, std::int64_t b, ir::Diagnostics& d) const;
  std::optional<Vec4i> clip(std::uint32_t k, std::uint32_t c, std::int64_t a, std::int64_t b,
                            ir::Diagnostics& d) const;
  bool live_reads(std::span<const std::uint32_t> live, std::int64_t a, std::int64_t b, std::vector<Interval>& out,
                  ir::Diagnostics& d) const;
  std::optional<Interval> read_range(std::uint32_t r, std::int64_t a, std::int64_t b, ir::Diagnostics& d) const;
  std::optional<std::array<Interval, 2>> origin(std::uint32_t node, std::int64_t a, std::int64_t b) const;
  std::optional<Mat4i> authored(std::uint32_t node, std::int64_t a, std::int64_t b, ir::Diagnostics& d) const;
  std::optional<Mat4i> local(std::uint32_t node, std::int64_t a, std::int64_t b, ir::Diagnostics& d) const;
  std::optional<Mat4i> world(std::uint32_t node, std::int64_t a, std::int64_t b, ir::Diagnostics& d) const;
  bool path_of(std::uint32_t node, std::int64_t a, std::int64_t b, bool trimmed, LocalPath& out,
               ir::Diagnostics& d) const;
  std::optional<SweptBox> box(std::uint32_t node, std::int64_t a, std::int64_t b, bool anchors,
                              ir::Diagnostics& d) const;
  bool has_points(std::uint32_t node) const {
    return (nodes[node].geo == Geo::Resource || nodes[node].geo == Geo::Sampled) && nodes[node].points.size() >= 2;
  }
  /// The trial's dependence (Trial::value, Trial::box) for a node on trial, made once.
  void begin_trial(std::uint32_t node, const std::array<Interval, 2>& origin) const;
  std::optional<std::vector<FootprintBox>> footprint(std::uint32_t node, std::int64_t a, std::int64_t b,
                                                     ir::Diagnostics& d) const;
  std::optional<Presence> visible(std::uint32_t node, std::int64_t a, std::int64_t b, ir::Diagnostics& d) const;
  bool range_ok(std::uint32_t node, std::int64_t t0, std::int64_t t1, ir::Diagnostics& d) const {
    if (node >= nodes.size()) return invalid(d, -1, "node " + std::to_string(node) + " is out of range");
    if (!(t0 < t1))
      return unsupported(d, node, "the range [" + std::to_string(t0) + ", " + std::to_string(t1) + ") is empty");
    return true;
  }
  void clear() const {
    plain.clear();
    tried.clear();
    starts.clear();
    ends.clear();
    captures.clear();
    footprints.clear();
    checked.clear();
    states.clear();
    scene.reset();
    scene_tried = false;
    scene_failure.clear();
  }
};

namespace {

/// The subtree of `node`, itself first.
void subtree_of(std::uint32_t node, const std::vector<std::vector<std::uint32_t>>& children,
                std::vector<std::uint32_t>& out) {
  out.push_back(node);
  for (std::size_t k = out.size() - 1; k < out.size(); ++k)
    for (std::uint32_t c : children[out[k]]) out.push_back(c);
}

}  // namespace

// ------------------------------------------------------------------ creation

bool RangeEvaluator::Impl::make_source(S::Value type, const void* v, std::uint32_t components, std::uint32_t params,
                                       Source& out, const std::string& what, std::uint32_t node,
                                       ir::Diagnostics& d) {
  switch (type) {
    case S::Value::Constant: {
      const auto* values = static_cast<const S::Constant*>(v)->values();
      if (!values || values->size() != components) return invalid(d, node, what + ": its component count");
      for (std::uint32_t j = 0; j < components; ++j) out.v.values[j] = values->Get(j);
      return true;
    }
    case S::Value::ExprRef: {
      const auto* o = v ? static_cast<const S::ExprRef*>(v)->outputs() : nullptr;
      const std::vector<std::uint32_t> outputs = o ? std::vector<std::uint32_t>(o->begin(), o->end())
                                                   : std::vector<std::uint32_t>{};
      if (outputs.size() != components) return invalid(d, node, what + ": its component count");
      for (std::uint32_t x : outputs)
        if (x >= graph.nodes.size()) return invalid(d, node, what + ": an expression node out of range");
      auto program = compile(outputs, params, what, node, d);
      if (!program) return false;
      reached(outputs, out.live, out.captured, out.input, out.through);
      bool varies = false;  // Preparer::varies: Time or a read, from the graph's own facts
      for (std::uint32_t x : outputs) {
        varies = varies || facts[x].has_time || facts[x].has_read;
        out.v.reads = out.v.reads || facts[x].has_read;
      }
      if (varies)
        out.v.program = std::move(program);
      else if (out.input)  // never a slot's default: NaN, and refused wherever it is used
        out.v.values.fill(std::numeric_limits<double>::quiet_NaN());
      else  // evaluated once, as the evaluator does
        program->evaluate(Point{0.0, inputs, {}, {}}, std::span<double>(out.v.values.data(), components));
      return true;
    }
    case S::Value::FromCurrent:
    case S::Value::NONE:
      return invalid(d, node, what + ": not a constant or an expression");
  }
  return invalid(d, node, what + ": an unknown kind of value");
}

void RangeEvaluator::Impl::geometry(std::uint32_t i, const TypesetIndex& typeset,
                                    const std::set<std::uint32_t>& warped, const std::set<std::uint32_t>& trim_tracked,
                                    const std::set<std::int32_t>& glyph_parents) {
  const S::Node& n = *comp->nodes()->Get(i);
  NodeInfo& p = nodes[i];
  auto refused = [&](const ir::DiagnosticCode& code, std::string why) {
    p.geo = Geo::Refused;
    p.refusal_code = &code;
    p.refusal = std::move(why);
  };
  // Path data of the package, verified as the evaluator verifies it.
  auto resource = [&](const S::ResourceRef* ref, const char* what) {
    if (ref == nullptr || ref->index() >= container->resources.size())
      return refused(ir::code("PACKAGE_INVALID"), std::string("its ") + what + " resource is missing or out of range");
    const auto bytes = container->resource(ref->index());
    flatbuffers::Verifier verifier(bytes.data(), bytes.size());
    if (!verifier.VerifyBuffer<S::PathData>(nullptr))
      return refused(ir::code("PACKAGE_INVALID"), std::string("its ") + what + " resource is not PathData");
    const auto* data = flatbuffers::GetRoot<S::PathData>(bytes.data());
    p.geo = Geo::Resource;
    if (data->verbs()) p.verbs = {data->verbs()->data(), data->verbs()->size()};
    if (data->points()) p.points = {data->points()->data(), data->points()->size()};
  };
  if (warped.count(i))
    return refused(ir::code("LAYOUT_UNSUPPORTED"), "a WarpClip moves its points, and a warp is not enclosed yet");
  switch (p.kind) {
    case S::NodeKind::Group:
    case S::NodeKind::FlexContainer:
    case S::NodeKind::GridContainer:
    case S::NodeKind::Tracker:
    case S::NodeKind::Camera:
    case S::NodeKind::Light:
      p.geo = Geo::None;
      return;
    case S::NodeKind::Path2D: {
      const S::Path2D& path = *n.kind_as_Path2D();
      // Preparer::geometry's test for trim and dash: a box read then reads what they leave.
      bool declared = trim_tracked.count(i) != 0 || path.dash() != nullptr ||
                      path.trim_mode() != S::TrimMode::Proportion;
      if (const auto* props = n.properties())
        for (const S::Property* prop : *props)
          declared = declared || prop->id() == S::PropertyId::TrimStart || prop->id() == S::PropertyId::TrimEnd;
      p.ops = declared;
      switch (path.source_type()) {
        case S::PathSource::PathResource:
          return resource(path.source_as_PathResource()->data(), "path");
        case S::PathSource::SampledCurve: {
          // The polyline scene.cpp realizes (Preparer::geometry): sample k at
          // numpy.linspace's k * step + min (the last at max), y = f(x) or (x, y), a
          // non-finite sample lifting the pen. Restated, and held to the evaluator's
          // points by the differential test; the ask is a declared function.
          const S::ResourceRef* ref = path.source_as_SampledCurve()->data();
          if (ref == nullptr || ref->index() >= container->resources.size())
            return refused(ir::code("PACKAGE_INVALID"), "its sampled function resource is missing or out of range");
          const auto bytes = container->resource(ref->index());
          if (auto why = sampled_function_problem(bytes); !why.empty())
            return refused(ir::code("PACKAGE_INVALID"), "its sampled function resource " + why);
          const auto* f = flatbuffers::GetRoot<S::SampledFunction>(bytes.data());
          const std::uint32_t dims = f->dims();
          const std::uint32_t samples = std::uint32_t(f->values()->size() / dims);
          const double step = (f->domain_max() - f->domain_min()) / double(samples - 1);
          bool open = false;
          for (std::uint32_t k = 0; k < samples; ++k) {
            const double x = dims == 1 ? (k == samples - 1 ? f->domain_max() : (double(k) * step) + f->domain_min())
                                       : f->values()->Get(2 * k);
            const double y = dims == 1 ? f->values()->Get(k) : f->values()->Get(2 * k + 1);
            if (!std::isfinite(x) || !std::isfinite(y)) {
              open = false;
              continue;
            }
            p.polyline.verbs.push_back(std::uint8_t(open ? S::PathVerb::LineTo : S::PathVerb::MoveTo));
            p.polyline.points.push_back(x);
            p.polyline.points.push_back(y);
            open = true;
          }
          p.geo = Geo::Sampled;
          p.verbs = p.polyline.verbs;
          p.points = p.polyline.points;
          return;
        }
        case S::PathSource::ParametricCurve:
          return refused(ir::code("LAYOUT_UNSUPPORTED"),
                         "a function curve (ParametricCurve) is realized at a tolerance its transform sets, and its "
                         "chords are not enclosed until the evaluator's sample_curve is declared for this file");
        case S::PathSource::ExprPath:
          return refused(ir::code("LAYOUT_UNSUPPORTED"), "an ExprPath's points are not enclosed");
        case S::PathSource::Morph:
          return refused(ir::code("BAKE_INPUT_UNAVAILABLE"),
                         "a Morph's geometry is the morph stage's output, which runs after layout");
        case S::PathSource::NONE:
          return refused(ir::code("PACKAGE_INVALID"), "a Path2D with no source");
      }
      return refused(ir::code("LAYOUT_UNSUPPORTED"), "a path source this file does not know");
    }
    case S::NodeKind::Text:
    case S::NodeKind::Equation: {
      if (glyph_parents.count(std::int32_t(i)) && declares_glyphs(typeset, i)) {
        p.geo = Geo::None;  // drawn by its Glyph children
        return;
      }
      const S::TypesetResult* t = typeset.of(i);
      if (t == nullptr) return refused(ir::code("PACKAGE_INVALID"), "no typeset result");
      return resource(t->outlines(), "outline");
    }
    case S::NodeKind::Glyph:
      return refused(ir::code("LAYOUT_UNSUPPORTED"),
                     "a Glyph's points and placement are its typeset item's, which are not enclosed yet");
    case S::NodeKind::Surface:
      return refused(ir::code("LAYOUT_UNSUPPORTED"), "a Surface is 3D content; answers are in the Screen frame");
    case S::NodeKind::SubdivMesh:
    case S::NodeKind::VolumeField:
    case S::NodeKind::PointSplatCloud:
    case S::NodeKind::ImplicitExpr:
    case S::NodeKind::Sliced4D:
    case S::NodeKind::SpaceDescriptor:
    case S::NodeKind::AudioStemNode:
      return refused(ir::code("LAYOUT_UNSUPPORTED"),
                     std::string("the node kind ") + S::EnumNameNodeKind(p.kind) + " is reserved for a later phase");
    case S::NodeKind::NONE:
      return refused(ir::code("PACKAGE_INVALID"), "no kind");
  }
  refused(ir::code("LAYOUT_UNSUPPORTED"), "a node kind this file does not know");
}

bool RangeEvaluator::Impl::prepare(ir::Diagnostics& d) {
  if (!container->built()) return invalid(d, -1, "the package is the wire form; ranges are read from a built package");
  pkg = container->package();
  comp = pkg ? pkg->composition() : nullptr;
  if (comp == nullptr) return invalid(d, -1, "the package has no composition");
  const S::Rational* fps = pkg->frame_rate();
  if (fps == nullptr || fps->num() <= 0 || fps->den() <= 0 || fps->num() > (std::int64_t(1) << 20) ||
      fps->den() > (std::int64_t(1) << 20))
    return invalid(d, -1, "the frame rate is missing or out of range");
  grid = FrameGrid(fps->num(), fps->den());
  if (!grid.whole_flicks_per_frame()) return invalid(d, -1, "the frame rate does not give whole Flicks per frame");
  if (const auto* slots = pkg->runtime_inputs())
    for (const S::RuntimeInputSlot* s : *slots) inputs.push_back(s->default_value());
  for (double v : inputs) input_box.push_back(Interval::point(v));

  // Expressions, reads and their order, as the build's validation checked them.
  graph = from_schema(comp->expr());
  std::string error;
  facts = validate(graph, std::uint32_t(inputs.size()), error);
  if (facts.empty() && !graph.nodes.empty()) return invalid(d, -1, error);
  auto th = facts_through_reads(*pkg, graph, facts, d);
  if (!th) return false;
  through = std::move(*th);
  auto order = read_graph(*pkg, graph, d);
  if (!order) return false;
  steps = std::move(*order);
  reach = NodeReach::of(*pkg, d);
  if (!reach) return false;
  const std::uint32_t count = comp->nodes() ? comp->nodes()->size() : 0;
  if (const auto* rs = comp->reads())
    for (const S::Read* r : *rs) {
      if (r->node() >= count) return invalid(d, -1, "a read names a node out of range");
      reads.push_back({r->node(), r->channel(), r->property(), r->component(), r->captured()});
    }

  // Nodes, parents first.
  nodes.resize(count);
  children.resize(count);
  std::set<std::uint32_t> warped, trim_tracked;
  std::set<std::int32_t> glyph_parents;
  if (const auto* trs = comp->tracks())
    for (const S::Track* tr : *trs) {
      if (tr->node() >= count) return invalid(d, -1, "a track names a node out of range");
      if (tr->property() == S::PropertyId::TrimStart || tr->property() == S::PropertyId::TrimEnd)
        trim_tracked.insert(tr->node());
      if (tr->property() == S::PropertyId::Geometry && tr->clips() && tr->clips()->size()) warped.insert(tr->node());
    }
  for (std::uint32_t i = 0; i < count; ++i)
    if (comp->nodes()->Get(i)->kind_type() == S::NodeKind::Glyph) glyph_parents.insert(comp->nodes()->Get(i)->parent());
  const TypesetIndex typeset(*pkg);
  for (std::uint32_t i = 0; i < count; ++i) {
    const S::Node& n = *comp->nodes()->Get(i);
    NodeInfo& p = nodes[i];
    p.name = (n.type_name() ? n.type_name()->str() : std::string("node")) + (n.key() ? "[" + n.key()->str() + "]" : "") +
             " (node " + std::to_string(i) + ")";
    p.parent = n.parent();
    if (p.parent < -1 || p.parent >= std::int32_t(i)) return invalid(d, i, "its parent does not precede it");
    if (p.parent >= 0) children[std::size_t(p.parent)].push_back(i);
    p.kind = n.kind_type();
    p.track.fill(-1);
    p.embedding = n.embedding() != S::Embedding::Inherit ? n.embedding()
                  : p.parent >= 0                         ? nodes[std::size_t(p.parent)].embedding
                                                          : S::Embedding::Screen;
    for (const PropertyInfo& info : properties())
      std::copy(info.unset.begin(), info.unset.begin() + info.components, p.base[std::size_t(info.id)].v.values.begin());
    if (const auto* props = n.properties())
      for (const S::Property* prop : *props) {
        const PropertyInfo* info = property_info(prop->id());
        if (info == nullptr) return invalid(d, i, "an unknown property");
        if (!make_source(prop->value_type(), prop->value(), info->components, 0, p.base[std::size_t(prop->id())],
                         p.name + "." + std::string(info->name), i, d))
          return false;
      }
    geometry(i, typeset, warped, trim_tracked, glyph_parents);
  }
  for (std::uint32_t i = 0; i < count; ++i) nodes[i].children = children[i];

  // Layout poses (LayoutBox): by frame, one per frame.
  const S::Baked* baked = pkg->baked();
  if (baked && baked->layout())
    for (const S::LayoutBox* box : *baked->layout()) {
      if (box->node() >= count) return invalid(d, -1, "a layout box names a node out of range");
      if (box->origin() == nullptr) return invalid(d, box->node(), "a layout box has no origin");
      nodes[box->node()].poses.push_back({box->frame(), {box->origin()->x(), box->origin()->y()}});
    }
  for (std::uint32_t i = 0; i < count; ++i) {
    auto& poses = nodes[i].poses;
    std::stable_sort(poses.begin(), poses.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (std::size_t k = 1; k < poses.size(); ++k)
      if (poses[k].first == poses[k - 1].first)
        return invalid(d, i, "two layout boxes at frame " + std::to_string(poses[k].first));
  }

  // Tracks, on the solved spans (Preparer::tracks).
  const std::size_t intervals = comp->timing() && comp->timing()->intervals() ? comp->timing()->intervals()->size() : 0;
  const std::size_t solved = baked && baked->solved() ? baked->solved()->size() : 0;
  if (solved != intervals) return invalid(d, -1, "the package was not built through the timing solve");
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::int32_t> resolved;
  if (baked && baked->resolved_from())
    for (const S::ResolvedFrom* r : *baked->resolved_from()) resolved[{r->track(), r->clip()}] = r->predecessor();
  std::set<std::pair<std::uint32_t, std::uint32_t>> bakes;
  if (baked && baked->tracks())
    for (const S::BakedTrack* b : *baked->tracks()) bakes.insert({b->track(), b->clip()});
  const auto* trs = comp->tracks();
  for (std::uint32_t t = 0; trs && t < trs->size(); ++t) {
    const S::Track& str = *trs->Get(t);
    const PropertyInfo* info = property_info(str.property());
    if (info == nullptr) return invalid(d, str.node(), "a track of an unknown property");
    TrackInfo ti;
    TrackEval& tr = ti.eval;
    tr.node = str.node();
    tr.property = info->id;
    tr.components = info->components;
    NodeInfo& node = nodes[tr.node];
    if (node.track[std::size_t(info->id)] >= 0) return invalid(d, tr.node, "two tracks of one property");
    node.track[std::size_t(info->id)] = std::int32_t(t);
    const std::string where = node.name + "." + std::string(info->name);
    for (std::uint32_t c = 0; str.clips() && c < str.clips()->size(); ++c) {
      const S::Clip& sc = *str.clips()->Get(c);
      if (sc.interval() >= solved) return invalid(d, tr.node, where + " clip " + std::to_string(c) + ": no interval");
      const S::SolvedInterval& span = *baked->solved()->Get(sc.interval());
      ClipEval ce;
      ClipInfo ci;
      ci.what = where + " clip " + std::to_string(c);
      ce.start = grid.frame_start(span.start());
      ce.end = grid.frame_start(span.end());
      if (ce.end < ce.start) return invalid(d, tr.node, ci.what + " ends before it starts");
      bool mode_known = false;
      switch (sc.mode()) {
        case S::ClipMode::Absolute:
        case S::ClipMode::Additive:
          ce.absolute = sc.mode() == S::ClipMode::Absolute;
          mode_known = true;
          break;
      }
      if (!mode_known) return invalid(d, tr.node, ci.what + ": a clip mode this file does not know");
      ce.released = sc.release();
      ce.kind = sc.content_type();
      const auto resolve = [&]() -> bool {
        auto it = resolved.find({t, c});
        if (it == resolved.end()) return invalid(d, tr.node, ci.what + ": its current value was not resolved");
        ce.pred = it->second;
        return true;
      };
      switch (ce.kind) {
        case S::ClipContent::Tween: {
          const S::Tween& tw = *sc.content_as_Tween();
          ce.from_current = tw.from_type() == S::Value::FromCurrent;
          Source from, to;
          if (ce.from_current) {
            if (!resolve()) return false;
          } else if (!make_source(tw.from_type(), tw.from(), tr.components, 0, from, ci.what + " from", tr.node, d)) {
            return false;
          }
          if (!make_source(tw.to_type(), tw.to(), tr.components, 0, to, ci.what + " to", tr.node, d)) return false;
          ce.from = from.v;
          ce.to = to.v;
          for (const Source* s : {&from, &to}) {
            ci.live.insert(ci.live.end(), s->live.begin(), s->live.end());
            ci.captured.insert(ci.captured.end(), s->captured.begin(), s->captured.end());
            ci.input = ci.input || s->input;
            ci.through = ci.through || s->through;
          }
          if (tw.rate() != kNone) {
            if (tw.rate() >= graph.nodes.size()) return invalid(d, tr.node, ci.what + ": its rate is out of range");
            const std::uint32_t rate[1] = {tw.rate()};
            ce.rate = compile(rate, 1, ci.what + " rate", tr.node, d);
            if (!ce.rate) return false;
            reached(rate, ci.live, ci.captured, ci.input, ci.through);
          }
          break;
        }
        case S::ClipContent::ExprClip:
        case S::ClipContent::ProgressClip: {
          const bool progress = ce.kind == S::ClipContent::ProgressClip;
          const S::ExprRef* ref =
              progress ? sc.content_as_ProgressClip()->value() : sc.content_as_ExprClip()->value();
          const auto* o = ref ? ref->outputs() : nullptr;
          const std::vector<std::uint32_t> outputs = o ? std::vector<std::uint32_t>(o->begin(), o->end())
                                                       : std::vector<std::uint32_t>{};
          if (outputs.size() != tr.components) return invalid(d, tr.node, ci.what + ": its component count");
          for (std::uint32_t x : outputs)
            if (x >= graph.nodes.size()) return invalid(d, tr.node, ci.what + ": an expression node out of range");
          ce.expr = compile(outputs, progress ? 2 + tr.components : 1, ci.what, tr.node, d);
          if (!ce.expr) return false;
          reached(outputs, ci.live, ci.captured, ci.input, ci.through);
          if (progress && !resolve()) return false;
          break;
        }
        case S::ClipContent::Spring:
          unbaked_spring = unbaked_spring || !bakes.count({t, c});
          break;
        case S::ClipContent::WarpClip:
          break;  // refused where reached: a warp moves geometry (Geo::Refused)
        case S::ClipContent::NONE:
          return invalid(d, tr.node, ci.what + ": no content");
      }
      for (auto* v : {&ci.live, &ci.captured}) {
        std::sort(v->begin(), v->end());
        v->erase(std::unique(v->begin(), v->end()), v->end());
      }
      ce.starts_current = ce.from_current || ce.kind == S::ClipContent::ProgressClip;
      tr.clips.push_back(std::move(ce));
      ti.info.push_back(std::move(ci));
    }
    for (std::uint32_t c = 0; c < tr.clips.size(); ++c) {
      const ClipEval& ce = tr.clips[c];
      if (!ce.starts_current || ce.pred < 0) continue;
      const std::uint32_t pc = std::uint32_t(ce.pred);
      if (pc >= tr.clips.size() || pc == c || tr.clips[pc].end > ce.start || tr.clips[pc].released)
        return invalid(d, tr.node, ti.info[c].what + ": its predecessor does not end at or before its start");
    }
    tr.index = ClipIndex::of(tr.clips);
    for (std::size_t k = 1; k < tr.index.by_start.size(); ++k)
      if (tr.clips[tr.index.by_start[k]].start < tr.clips[tr.index.by_start[k - 1]].end)
        return invalid(d, tr.node, where + ": absolute clips overlap");
    tracks.push_back(std::move(ti));
  }
  return true;
}

// ------------------------------------------------------------------ point evaluation

const SceneEvaluator* RangeEvaluator::Impl::evaluator(ir::Diagnostics& d) const {
  if (!scene_tried) {
    scene_tried = true;
    ir::Diagnostics why;
    scene = SceneEvaluator::create(placed_container ? *placed_container : *container, why);
    if (!scene) scene_failure = why.items();
  }
  if (scene) return &*scene;
  std::string what;
  for (const ir::Diagnostic& x : scene_failure)
    what += std::string(what.empty() ? "" : "; ") + std::string(x.code->code) + ": " + x.message;
  refuse(d, ir::code("BAKE_INPUT_UNAVAILABLE"), -1,
         "this answer needs a value at an instant (a clip's start, captures or held end that reads another node, or "
         "a trimmed path's points), and the scene evaluator refuses this package (" + what + ")" +
             (unbaked_spring ? "; it refuses any package with an unbaked Spring, which a range at layout has: this "
                               "waits for SceneEvaluator::create to defer that refusal to a query that reaches the "
                               "spring"
                             : ""));
  return nullptr;
}

const EvaluatedScene* RangeEvaluator::Impl::state(std::int64_t t, int which, ir::Diagnostics& d) const {
  const SceneEvaluator* e = evaluator(d);
  if (!e) return nullptr;
  auto it = states.find({t, which});
  if (it == states.end()) {
    // A tie that state holds is refused by instant_read wherever a value read there
    // depends on it, and is the build's AMBIGUOUS_PREDECESSOR wherever a clip's
    // computation reads it (ClipGraph::check).
    ir::Diagnostics ties;
    EvaluatedScene sc = which == 0   ? e->evaluate(t)
                        : which == 1 ? e->evaluate_in(t, InstantState::LeftLimit, ties)
                                     : e->evaluate_in(t, InstantState::StepsApplied, ties);
    it = states.emplace(std::pair{t, which}, std::move(sc)).first;
  }
  return &it->second;
}

bool RangeEvaluator::Impl::read_points(std::span<const std::uint32_t> rs, std::int64_t t, int which,
                                       std::vector<double>& rd, ir::Diagnostics& d) const {
  if (rs.empty()) return true;
  for (std::uint32_t r : rs)
    if (!instant_read(r, t, which, d)) return false;
  const EvaluatedScene* sc = state(t, which, d);
  if (!sc) return false;
  for (std::uint32_t r : rs) {
    auto v = read_value(*sc, r, d);
    if (!v) return false;
    rd[r] = *v;
  }
  return true;
}

bool RangeEvaluator::Impl::trial_free(std::span<const std::uint32_t> rs, std::uint32_t reader,
                                      ir::Diagnostics& d) const {
  if (!trial) return true;
  for (std::uint32_t r : rs) {
    const ReadInfo& e = reads[r];
    const bool box = e.channel == S::ReadChannel::AnchorBox || e.channel == S::ReadChannel::PointsBox;
    if ((box ? *trial->box : *trial->value)[e.node])
      return unsupported(d, reader,
                         "a value it takes once (at an instant) may read " + name(trial->node) +
                             ", whose origin is on trial, and no scene holds a trial origin");
  }
  return true;
}

std::optional<double> RangeEvaluator::Impl::read_value(const EvaluatedScene& sc, std::uint32_t r,
                                                       ir::Diagnostics& d) const {
  // take_reads (scene.cpp): what a read takes from the scene it is taken in.
  const ReadInfo& e = reads[r];
  switch (e.channel) {
    case S::ReadChannel::Property:
      if (std::size_t(e.property) >= kPropertyCount || e.component >= 4) break;
      return sc.nodes[e.node].properties[std::size_t(e.property)][e.component];
    case S::ReadChannel::World:
      if (e.component >= 16) break;
      return sc.nodes[e.node].world[e.component];
    case S::ReadChannel::AnchorBox:
    case S::ReadChannel::PointsBox: {
      if (e.component >= 6) break;
      const SceneEvaluator* ev = &*scene;  // a scene exists only where the evaluator does
      const std::array<double, 6> box =
          subtree_box(e.node, e.channel == S::ReadChannel::AnchorBox, sc, children,
                      [&](std::uint32_t m) -> std::optional<LocalPath> {
                        const NodeGeometry& g = sc.nodes[m].geometry;
                        if (g.kind == NodeGeometry::Kind::Path && g.path)
                          return LocalPath{g.path->verbs, g.path->points};
                        if (g.kind != NodeGeometry::Kind::PathResource) return std::nullopt;
                        const auto bytes = ev->resource(g.resource);
                        if (!bytes) return std::nullopt;
                        const auto* data = flatbuffers::GetRoot<S::PathData>(bytes->data());
                        return LocalPath{data->verbs() ? std::span<const std::uint8_t>(data->verbs()->data(),
                                                                                         data->verbs()->size())
                                                       : std::span<const std::uint8_t>{},
                                         data->points() ? std::span<const double>(data->points()->data(),
                                                                                    data->points()->size())
                                                        : std::span<const double>{}};
                      });
      return box[e.component];
    }
  }
  invalid(d, e.node, "read " + std::to_string(r) + " has a channel or component out of range");
  return std::nullopt;
}

bool RangeEvaluator::Impl::kind_enclosed(std::uint32_t k, std::uint32_t c, ir::Diagnostics& d) const {
  const TrackInfo& tr = tracks[k];
  const ClipInfo& ci = tr.info[c];
  switch (tr.eval.clips[c].kind) {
    case S::ClipContent::Tween:
    case S::ClipContent::ExprClip:
    case S::ClipContent::ProgressClip:
      if (ci.input) return runtime_input(d, tr.eval.node, ci.what);
      return true;
    case S::ClipContent::Spring:
      return unavailable(d, tr.eval.node,
                         ci.what + " is a Spring, whose values are its bake, made by the bake stage after layout");
    case S::ClipContent::WarpClip:
      return unsupported(d, tr.eval.node, ci.what + " is a WarpClip, which is not enclosed yet");
    case S::ClipContent::NONE:
      return invalid(d, tr.eval.node, ci.what + ": no content");
  }
  return unsupported(d, tr.eval.node, ci.what + ": a clip kind this file does not know");
}

bool RangeEvaluator::Impl::reaches_step(std::span<const std::uint32_t> rs, std::uint32_t node,
                                        S::PropertyId property) const {
  if (steps.waits.empty()) return false;
  const std::uint32_t target = steps.position[step_index(node, EvalStep::Kind::Property, property)];
  std::vector<char> seen(steps.order.size(), 0);
  std::vector<std::uint32_t> stack;
  for (std::uint32_t r : rs) stack.insert(stack.end(), steps.read_steps[r].begin(), steps.read_steps[r].end());
  while (!stack.empty()) {
    const std::uint32_t s = stack.back();
    stack.pop_back();
    if (s == target) return true;
    if (seen[s]) continue;
    seen[s] = 1;
    stack.insert(stack.end(), steps.waits[s].begin(), steps.waits[s].end());
  }
  return false;
}

std::optional<std::vector<double>> RangeEvaluator::Impl::captures_point(std::uint32_t k, std::uint32_t c,
                                                                        ir::Diagnostics& d) const {
  ++work.memo_calls;
  const TrackInfo& tr = tracks[k];
  const ClipEval& ce = tr.eval.clips[c];
  const ClipInfo& ci = tr.info[c];
  const Link link(chain, "the captures of " + ci.what);
  if (!trial_free(ci.captured, tr.eval.node, d)) return std::nullopt;
  if (auto it = captures.find({k, c}); it != captures.end()) return it->second;
  // State 2 at its start, the reading clip left out (captures.h). evaluate_in leaves out
  // every clip of positive length that starts then, this one included; a zero-length
  // step it holds applied, which matters only where what it captures reaches it.
  if (ce.end == ce.start && reaches_step(ci.captured, tr.eval.node, tr.eval.property))
    return unsupported(d, tr.eval.node,
                       ci.what + " is a step that captures what it writes; that state (the step left out of its own "
                                 "instant) is not one the scene evaluator gives"),
           std::nullopt;
  std::vector<double> rd(reads.size(), 0.0);
  if (!read_points(ci.captured, ce.start, 2, rd, d)) return std::nullopt;
  std::vector<double> out;
  for (std::uint32_t r : ci.captured) out.push_back(rd[r]);
  return captures.emplace(std::pair{k, c}, std::move(out)).first->second;
}

std::optional<Vec4> RangeEvaluator::Impl::start_point(std::uint32_t k, std::uint32_t c, ir::Diagnostics& d) const {
  ++work.memo_calls;
  const TrackInfo& tr = tracks[k];
  const ClipEval& ce = tr.eval.clips[c];
  const Link link(chain, "the value " + tr.info[c].what + " starts from");
  if (ce.pred >= 0) return end_point(k, std::uint32_t(ce.pred), d);
  // The base value at its start, its live reads in state 2 there (make_start).
  const Source& base = nodes[tr.eval.node].base[std::size_t(tr.eval.property)];
  if (base.input) return runtime_input(d, tr.eval.node, "its base value"), std::nullopt;
  if (!base.captured.empty()) return invalid(d, tr.eval.node, "a base value holds a captured read"), std::nullopt;
  if (!trial_free(base.live, tr.eval.node, d)) return std::nullopt;
  if (auto it = starts.find({k, c}); it != starts.end()) return it->second;
  std::vector<double> rd(reads.size(), 0.0);
  if (!read_points(base.live, ce.start, 2, rd, d)) return std::nullopt;
  Vec4 out{};
  read(base.v, ce.start, inputs, rd, tr.eval.components, out);
  return starts.emplace(std::pair{k, c}, out).first->second;
}

std::optional<Vec4> RangeEvaluator::Impl::end_point(std::uint32_t k, std::uint32_t c, ir::Diagnostics& d) const {
  ++work.memo_calls;
  // A cached end is returned at once; under a trial, once this trial has found it
  // free of the trial (its start's chain walked once, its verdict kept).
  const auto key = std::pair{k, c};
  const auto cached = ends.find(key);
  if (cached != ends.end() && (!trial || trial_free_ends.count(key))) return cached->second;
  const TrackInfo& tr = tracks[k];
  const ClipEval& ce = tr.eval.clips[c];
  const ClipInfo& ci = tr.info[c];
  const Link link(chain, "the end value of " + ci.what);
  if (!kind_enclosed(k, c, d)) return std::nullopt;
  if (!trial_free(ci.live, tr.eval.node, d)) return std::nullopt;
  // make_end: from its start and captures, its live reads in state 1 at its end (a
  // step's in state 2), through end_value_of, the evaluator's own rule. Start and
  // captures are asked first: under a trial they say whether they may depend on it.
  Vec4 start{};
  if (ce.starts_current) {
    auto s = start_point(k, c, d);
    if (!s) return std::nullopt;
    start = *s;
  }
  std::vector<double> rd(reads.size(), 0.0);
  if (!ci.captured.empty()) {
    auto caps = captures_point(k, c, d);
    if (!caps) return std::nullopt;
    for (std::size_t j = 0; j < ci.captured.size(); ++j) rd[ci.captured[j]] = (*caps)[j];
  }
  if (trial) trial_free_ends.insert(key);
  if (cached != ends.end()) return cached->second;
  if (!read_points(ci.live, ce.end, ce.end > ce.start ? 1 : 2, rd, d)) return std::nullopt;
  Vec4 out{};
  end_value_of(tr.eval, ce, start, inputs, rd, out);
  return ends.emplace(std::pair{k, c}, out).first->second;
}

// ------------------------------------------------------------------ what a value at an instant depends on

bool RangeEvaluator::Impl::instant_read(std::uint32_t r, std::int64_t t, int which, ir::Diagnostics& d) const {
  const ReadInfo& e = reads[r];
  const Link link(chain, "read " + std::to_string(r) + " (the " + channel_name(e.channel) + " of " + name(e.node) +
                             ")");
  switch (e.channel) {
    case S::ReadChannel::Property: {
      const PropertyInfo* info = property_info(e.property);
      if (info == nullptr || e.component >= info->components) break;
      return instant_property(e.node, e.property, t, which, d);
    }
    case S::ReadChannel::World:
      if (e.component >= 16) break;
      return instant_world(e.node, t, which, d);
    case S::ReadChannel::AnchorBox:
    case S::ReadChannel::PointsBox:
      if (e.component >= 6) break;
      return instant_box(e.node, t, which, d);
  }
  return invalid(d, e.node, "read " + std::to_string(r) + " has a channel or component this file does not know");
}

bool RangeEvaluator::Impl::instant_source(const Source& s, std::uint32_t node, const std::string& what,
                                          std::int64_t t, int which, ir::Diagnostics& d) const {
  if (s.input) return runtime_input(d, node, what);
  if (!s.captured.empty()) return invalid(d, node, what + " holds a captured read outside a clip");
  for (std::uint32_t r : s.live)
    if (!instant_read(r, t, which, d)) return false;
  if (s.through) return runtime_input(d, node, what + " (through its reads)");
  return true;
}

bool RangeEvaluator::Impl::instant_clip(std::uint32_t k, std::uint32_t c, std::int64_t t, int which,
                                        ir::Diagnostics& d) const {
  const TrackInfo& tr = tracks[k];
  const ClipInfo& ci = tr.info[c];
  const Link link(chain, ci.what);
  if (!kind_enclosed(k, c, d)) return false;
  for (std::uint32_t r : ci.live)
    if (!instant_read(r, t, which, d)) return false;
  if (tr.eval.clips[c].starts_current && !start_point(k, c, d)) return false;
  if (!ci.captured.empty() && !captures_point(k, c, d)) return false;
  if (ci.through) return runtime_input(d, tr.eval.node, ci.what + " (through its reads)");
  return true;
}

bool RangeEvaluator::Impl::instant_property(std::uint32_t node, S::PropertyId id, std::int64_t t, int which,
                                            ir::Diagnostics& d) const {
  const auto key = std::tuple{0, node, std::uint32_t(id), t, std::int64_t(which)};
  if (checked.count(key)) return true;
  const PropertyInfo* info = property_info(id);
  if (info == nullptr) return invalid(d, node, "an unknown property");
  const NodeInfo& n = nodes[node];
  const std::string what = n.name + "." + std::string(info->name);
  const Link link(chain, what + " at " + std::to_string(t));
  const Source& base = n.base[std::size_t(id)];
  const std::int32_t k = n.track[std::size_t(id)];
  bool ok = false, known = false;  // the cases of property(), at an instant
  switch (id) {
    case S::PropertyId::Translation:
    case S::PropertyId::Angle:
    case S::PropertyId::Scale:
    case S::PropertyId::Opacity:
    case S::PropertyId::Visible:
    case S::PropertyId::ZIndex:
    case S::PropertyId::FillColor:
    case S::PropertyId::FillOpacity:
    case S::PropertyId::StrokeColor:
    case S::PropertyId::StrokeOpacity:
    case S::PropertyId::StrokeWidth:
    case S::PropertyId::BaseColor:
    case S::PropertyId::Metalness:
    case S::PropertyId::Roughness:
    case S::PropertyId::Emission:
    case S::PropertyId::LightColor:
    case S::PropertyId::Illuminance:
    case S::PropertyId::VerticalFov:
    case S::PropertyId::OrthoHeight:
    case S::PropertyId::NearClip:
    case S::PropertyId::FarClip:
    case S::PropertyId::ExposureEv100:
    case S::PropertyId::Value:
    case S::PropertyId::StrokeScale:
    case S::PropertyId::TrimStart:
    case S::PropertyId::TrimEnd:
    case S::PropertyId::DashOffset:
    case S::PropertyId::MorphProgress: {
      known = true;
      if (k < 0) {
        ok = instant_source(base, node, what, t, which, d);
        break;
      }
      // track_value's selection in that state: what it leaves out (Activation).
      const TrackInfo& tr = tracks[std::size_t(k)];
      const Activation activation{which == 0 ? std::numeric_limits<std::int64_t>::min() : t, nullptr, which == 1};
      const auto out = [&](std::uint32_t c) { return activation.leaves_out(tr.eval.clips[c]); };
      const ClipIndex::Selection sel = tr.eval.index.select(tr.eval.clips, t, out);
      if (sel.active < 0 && sel.tie >= 0) {
        refuse(d, ir::code("AMBIGUOUS_PREDECESSOR"), node,
               what + ": clips " + std::to_string(sel.held) + " and " + std::to_string(sel.tie) +
                   " set it at one instant and neither comes first, and a value read there holds theirs");
        break;
      }
      ok = sel.active >= 0 ? instant_clip(std::uint32_t(k), std::uint32_t(sel.active), t, which, d)
           : sel.held >= 0 ? bool(end_point(std::uint32_t(k), std::uint32_t(sel.held), d))
                           : instant_source(base, node, what, t, which, d);
      for (std::uint32_t c : tr.eval.index.additive) {
        if (!ok) break;
        const ClipEval& ce = tr.eval.clips[c];
        if (t < ce.start || (ce.released && t >= ce.end) || out(c)) continue;
        ok = t < ce.end ? instant_clip(std::uint32_t(k), c, t, which, d) : bool(end_point(std::uint32_t(k), c, d));
      }
      break;
    }
    case S::PropertyId::Rotation:
      known = true;
      ok = base.input ? runtime_input(d, node, what)
           : k >= 0   ? unsupported(d, node, "a Rotation track is not enclosed (a turn in the plane animates Angle)")
           : base.v.program ? unsupported(d, node, "a Rotation that is an expression is not enclosed")
                            : true;
      break;
    case S::PropertyId::Geometry:
      known = true;
      ok = unsupported(d, node, "Geometry has no value: only a WarpClip writes it");
      break;
  }
  if (!known) ok = unsupported(d, node, "a property this file does not know");
  if (ok) checked.insert(key);
  return ok;
}

bool RangeEvaluator::Impl::instant_world(std::uint32_t node, std::int64_t t, int which, ir::Diagnostics& d) const {
  const auto key = std::tuple{1, node, 0u, t, std::int64_t(which)};
  if (checked.count(key)) return true;
  const Link link(chain, "the world transform of " + name(node));
  if (nodes[node].kind == S::NodeKind::Glyph)
    return unsupported(d, node, "a Glyph's placement is its typeset item's, which is not enclosed yet");
  for (S::PropertyId id : {S::PropertyId::Translation, S::PropertyId::Rotation, S::PropertyId::Angle,
                           S::PropertyId::Scale})
    if (!instant_property(node, id, t, which, d)) return false;
  if (nodes[node].parent >= 0 && !instant_world(std::uint32_t(nodes[node].parent), t, which, d)) return false;
  checked.insert(key);
  return true;
}

bool RangeEvaluator::Impl::instant_box(std::uint32_t node, std::int64_t t, int which, ir::Diagnostics& d) const {
  const auto key = std::tuple{2, node, 0u, t, std::int64_t(which)};
  if (checked.count(key)) return true;
  const Link link(chain, "the box of " + name(node));
  std::vector<std::uint32_t> sub;
  subtree_of(node, children, sub);
  for (std::uint32_t m : sub) {
    const NodeInfo& n = nodes[m];
    if (n.geo == Geo::Refused) return refuse(d, *n.refusal_code, m, n.name + ": " + n.refusal);
    if (!has_points(m)) continue;
    if (n.embedding != S::Embedding::Screen)
      return unsupported(d, m, std::string("it is ") + S::EnumNameEmbedding(n.embedding) +
                                   " content; answers are in the Screen frame");
    if (!instant_world(m, t, which, d)) return false;
    if (n.ops)
      for (S::PropertyId id : {S::PropertyId::TrimStart, S::PropertyId::TrimEnd, S::PropertyId::DashOffset})
        if (!instant_property(m, id, t, which, d)) return false;
  }
  checked.insert(key);
  return true;
}

// ------------------------------------------------------------------ properties over a range

bool RangeEvaluator::Impl::live_reads(std::span<const std::uint32_t> live, std::int64_t a, std::int64_t b,
                                      std::vector<Interval>& out, ir::Diagnostics& d) const {
  out.assign(reads.size(), Interval::point(0));
  for (std::uint32_t r : live) {
    auto v = read_range(r, a, b, d);
    if (!v) return false;
    out[r] = *v;
  }
  return true;
}

std::optional<Vec4i> RangeEvaluator::Impl::source(const Source& s, std::uint32_t components, std::uint32_t node,
                                                  const std::string& what, std::int64_t a, std::int64_t b,
                                                  ir::Diagnostics& d) const {
  // A runtime input in its own expression is refused here; one its reads reach, where
  // the read leads (the node and property that hold it, this one in the chain).
  if (s.input) return runtime_input(d, node, what), std::nullopt;
  if (!s.v.program) return points(s.v.values);
  if (!s.captured.empty()) return invalid(d, node, what + " holds a captured read outside a clip"), std::nullopt;
  std::vector<Interval> rd;
  if (!live_reads(s.live, a, b, rd, d)) return std::nullopt;
  if (s.through) return runtime_input(d, node, what + " (through its reads)"), std::nullopt;
  Vec4i out;
  s.v.program->evaluate(Box{seconds_over(a, b), input_box, {}, rd}, std::span<Interval>(out.data(), components));
  return out;
}

std::optional<Vec4i> RangeEvaluator::Impl::clip(std::uint32_t k, std::uint32_t c, std::int64_t a, std::int64_t b,
                                                ir::Diagnostics& d) const {
  const TrackInfo& tr = tracks[k];
  const ClipEval& ce = tr.eval.clips[c];
  const ClipInfo& ci = tr.info[c];
  const std::uint32_t dims = tr.eval.components;
  const Link link(chain, ci.what);
  if (!kind_enclosed(k, c, d)) return std::nullopt;
  std::vector<Interval> rd;
  if (!live_reads(ci.live, a, b, rd, d)) return std::nullopt;
  // clip_value at every t of [a, b) (inside the clip's [start, end)): clip-local Flicks
  // first, then progress and seconds, each one ulp outward at the ends and no further
  // than they reach: progress stays in [0, 1] and the clip's seconds at or above 0, so
  // a rate or an expression defined there (sqrt(p), sqrt(1 - p)) stays defined.
  const double length = double(ce.end - ce.start);
  const Interval progress = Interval::of(std::max(0.0, below(double(a - ce.start) / length)),
                                         std::min(1.0, above(double(b - ce.start) / length)));
  const Interval time = seconds_over(a, b);
  const Interval local = seconds_over(a - ce.start, b - ce.start);
  // A progress clip's captures in place of their reads while it evaluates (CapturesIn).
  if (ce.kind == S::ClipContent::ProgressClip && !ci.captured.empty()) {
    auto caps = captures_point(k, c, d);
    if (!caps) return std::nullopt;
    for (std::size_t j = 0; j < ci.captured.size(); ++j) rd[ci.captured[j]] = Interval::point((*caps)[j]);
  }
  if (ci.through) return runtime_input(d, tr.eval.node, ci.what + " (through its reads)"), std::nullopt;
  Vec4i out;
  switch (ce.kind) {
    case S::ClipContent::Tween: {
      Vec4i from, to;
      if (ce.from_current) {
        auto s = start_point(k, c, d);
        if (!s) return std::nullopt;
        from = points(*s);
      } else if (ce.from.program) {
        ce.from.program->evaluate(Box{time, input_box, {}, rd}, std::span<Interval>(from.data(), dims));
      } else {
        from = points(ce.from.values);
      }
      if (ce.to.program)
        ce.to.program->evaluate(Box{time, input_box, {}, rd}, std::span<Interval>(to.data(), dims));
      else
        to = points(ce.to.values);
      Interval r = progress;
      if (ce.rate) {
        const Interval p[1] = {progress};
        ce.rate->evaluate(Box{time, input_box, p, rd}, std::span<Interval>(&r, 1));
      }
      // tween_value, every property but Rotation (refused before a clip is reached).
      for (std::uint32_t j = 0; j < dims; ++j) out[j] = add(from[j], mul(sub(to[j], from[j]), r));
      return out;
    }
    case S::ClipContent::ExprClip: {
      const Interval p[1] = {local};
      ce.expr->evaluate(Box{time, input_box, p, rd}, std::span<Interval>(out.data(), dims));
      return out;
    }
    case S::ClipContent::ProgressClip: {
      auto current = start_point(k, c, d);
      if (!current) return std::nullopt;
      Interval p[6];
      p[0] = progress;
      for (std::uint32_t j = 0; j < dims; ++j) p[1 + j] = Interval::point((*current)[j]);
      p[1 + dims] = local;
      ce.expr->evaluate(Box{time, input_box, std::span<const Interval>(p, 2 + dims), rd},
                        std::span<Interval>(out.data(), dims));
      return out;
    }
    case S::ClipContent::Spring:
    case S::ClipContent::WarpClip:
    case S::ClipContent::NONE:
      break;  // kind_enclosed refused each
  }
  return unsupported(d, tr.eval.node, ci.what + ": a clip kind this file does not know"), std::nullopt;
}

std::optional<Vec4i> RangeEvaluator::Impl::generic(std::uint32_t node, S::PropertyId id, std::int64_t a,
                                                   std::int64_t b, ir::Diagnostics& d) const {
  const NodeInfo& n = nodes[node];
  const PropertyInfo& info = *property_info(id);
  const std::string what = n.name + "." + std::string(info.name);
  const Source& base = n.base[std::size_t(id)];
  const std::int32_t t = n.track[std::size_t(id)];
  if (t < 0) return source(base, info.components, node, what, a, b, d);
  // track_value: cut where a clip starts or ends, so each piece selects one way.
  const TrackInfo& tr = tracks[std::size_t(t)];
  std::vector<std::int64_t> cuts = {a, b};
  for (const ClipEval& c : tr.eval.clips)
    for (std::int64_t x : {c.start, c.end})
      if (a < x && x < b) cuts.push_back(x);
  std::sort(cuts.begin(), cuts.end());
  cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
  std::optional<Vec4i> acc;
  for (std::size_t p = 0; p + 1 < cuts.size(); ++p) {
    const std::int64_t pa = cuts[p], pb = cuts[p + 1];
    const ClipIndex::Selection sel = tr.eval.index.select(tr.eval.clips, pa, [](std::uint32_t) { return false; });
    if (sel.active < 0 && sel.tie >= 0)
      return refuse(d, ir::code("AMBIGUOUS_PREDECESSOR"), node,
                    what + ": clips " + std::to_string(sel.held) + " and " + std::to_string(sel.tie) +
                        " set it at one instant and neither comes first, and the range holds their value",
                    pa, pb),
             std::nullopt;
    std::optional<Vec4i> v;
    if (sel.active >= 0) {
      v = clip(std::uint32_t(t), std::uint32_t(sel.active), pa, pb, d);
    } else if (sel.held >= 0) {
      auto e = end_point(std::uint32_t(t), std::uint32_t(sel.held), d);
      if (e) v = points(*e);
    } else {
      v = source(base, info.components, node, what, pa, pb, d);
    }
    if (!v) return std::nullopt;
    for (std::uint32_t k : tr.eval.index.additive) {
      const ClipEval& c = tr.eval.clips[k];
      if (pa < c.start || (c.released && pa >= c.end)) continue;
      std::optional<Vec4i> add_v;
      if (pa < c.end) {
        add_v = clip(std::uint32_t(t), k, pa, pb, d);
      } else if (auto e = end_point(std::uint32_t(t), k, d)) {
        add_v = points(*e);
      }
      if (!add_v) return std::nullopt;
      for (std::uint32_t j = 0; j < info.components; ++j) (*v)[j] = add((*v)[j], (*add_v)[j]);
    }
    if (!acc) {
      acc = v;
      continue;
    }
    for (std::uint32_t j = 0; j < info.components; ++j) {
      Interval h = hull((*acc)[j], (*v)[j]);
      // A selection that changes inside the range may jump there.
      h.may_jump = h.may_jump || !h.is_point();
      (*acc)[j] = h;
    }
  }
  return acc;
}

std::optional<Vec4i> RangeEvaluator::Impl::property(std::uint32_t node, S::PropertyId id, std::int64_t a,
                                                    std::int64_t b, ir::Diagnostics& d) const {
  const auto key = std::tuple{node, std::uint32_t(id), a, b};
  auto& props = value_answers(node).props;
  if (auto it = props.find(key); it != props.end()) return it->second;
  const PropertyInfo* info = property_info(id);
  if (info == nullptr) return invalid(d, node, "an unknown property"), std::nullopt;
  const NodeInfo& n = nodes[node];
  const Link link(chain, n.name + "." + std::string(info->name));
  const auto busy_key = std::tuple{0, node, std::uint32_t(id), a, b};
  if (!busy.insert(busy_key).second)
    return refuse(d, ir::code("EXPR_READ_CYCLE"), node, n.name + "." + std::string(info->name) + " reads itself"),
           std::nullopt;
  std::optional<Vec4i> out;
  bool known = false;  // a property appended to the schema is refused until it has its case
  switch (id) {
    case S::PropertyId::Translation:
    case S::PropertyId::Angle:
    case S::PropertyId::Scale:
    case S::PropertyId::Opacity:
    case S::PropertyId::Visible:
    case S::PropertyId::ZIndex:
    case S::PropertyId::FillColor:
    case S::PropertyId::FillOpacity:
    case S::PropertyId::StrokeColor:
    case S::PropertyId::StrokeOpacity:
    case S::PropertyId::StrokeWidth:
    case S::PropertyId::BaseColor:
    case S::PropertyId::Metalness:
    case S::PropertyId::Roughness:
    case S::PropertyId::Emission:
    case S::PropertyId::LightColor:
    case S::PropertyId::Illuminance:
    case S::PropertyId::VerticalFov:
    case S::PropertyId::OrthoHeight:
    case S::PropertyId::NearClip:
    case S::PropertyId::FarClip:
    case S::PropertyId::ExposureEv100:
    case S::PropertyId::Value:
    case S::PropertyId::StrokeScale:
    case S::PropertyId::TrimStart:
    case S::PropertyId::TrimEnd:
    case S::PropertyId::DashOffset:
    case S::PropertyId::MorphProgress:
      // Componentwise: a tween's linear mix, additive clips summed (tween_value).
      known = true;
      out = generic(node, id, a, b, d);
      break;
    case S::PropertyId::Rotation: {
      // A quaternion mixes by slerp and composes by product: only a constant one is
      // enclosed, normalized as run_step normalizes it.
      const Source& base = n.base[std::size_t(id)];
      known = true;
      if (base.input)
        runtime_input(d, node, n.name + ".rotation");
      else if (n.track[std::size_t(id)] >= 0)
        unsupported(d, node, "a Rotation track is not enclosed (a turn in the plane animates Angle)");
      else if (base.v.program)
        unsupported(d, node, "a Rotation that is an expression is not enclosed");
      else
        out = points(unit_quaternion(base.v.values));
      break;
    }
    case S::PropertyId::Geometry:
      known = true;
      unsupported(d, node, "Geometry has no value: only a WarpClip writes it");
      break;
  }
  if (!known) unsupported(d, node, "a property this file does not know");
  busy.erase(busy_key);
  if (out) props.emplace(key, *out);
  return out;
}

std::optional<Interval> RangeEvaluator::Impl::read_range(std::uint32_t r, std::int64_t a, std::int64_t b,
                                                         ir::Diagnostics& d) const {
  // AD6: a live read over a range is what it reads over that range.
  const ReadInfo& e = reads[r];
  const Link link(chain, "read " + std::to_string(r) + " (the " + channel_name(e.channel) + " of " + name(e.node) +
                             ")");
  switch (e.channel) {
    case S::ReadChannel::Property: {
      const PropertyInfo* info = property_info(e.property);
      if (info == nullptr || e.component >= info->components) break;
      auto v = property(e.node, e.property, a, b, d);
      if (!v) return std::nullopt;
      return (*v)[e.component];
    }
    case S::ReadChannel::World: {
      if (e.component >= 16) break;
      auto w = world(e.node, a, b, d);
      if (!w) return std::nullopt;
      return (*w)[e.component];
    }
    case S::ReadChannel::AnchorBox:
    case S::ReadChannel::PointsBox: {
      if (e.component >= 6) break;
      auto bx = box(e.node, a, b, e.channel == S::ReadChannel::AnchorBox, d);
      if (!bx) return std::nullopt;
      return bx->components[e.component];
    }
  }
  return invalid(d, e.node, "read " + std::to_string(r) + " has a channel or component this file does not know"),
         std::nullopt;
}

// ------------------------------------------------------------------ transforms over a range

std::optional<std::array<Interval, 2>> RangeEvaluator::Impl::origin(std::uint32_t node, std::int64_t a,
                                                                     std::int64_t b) const {
  // The pose in force at each frame of [a, b): the latest at or before the frame, the
  // first before any (run_step); on trial, the trial's origin in its place.
  if (trial && node == trial->node) return trial->origin;
  const auto& poses = nodes[node].poses;
  if (poses.empty()) return std::nullopt;
  const std::int64_t f0 = grid.frame_at(a), f1 = grid.frame_at(b - 1);
  auto at = std::upper_bound(poses.begin(), poses.end(), f0, [](std::int64_t f, const auto& p) { return f < p.first; });
  std::size_t k = at == poses.begin() ? 0 : std::size_t(at - poses.begin()) - 1;
  std::array<Interval, 2> out = {Interval::point(poses[k].second[0]), Interval::point(poses[k].second[1])};
  for (++k; k < poses.size() && poses[k].first <= f1; ++k)
    for (int j = 0; j < 2; ++j) {
      Interval h = hull(out[std::size_t(j)], Interval::point(poses[k].second[std::size_t(j)]));
      h.may_jump = h.may_jump || !h.is_point();  // a pose changes at a frame: a step
      out[std::size_t(j)] = h;
    }
  return out;
}

std::optional<Mat4i> RangeEvaluator::Impl::authored(std::uint32_t node, std::int64_t a, std::int64_t b,
                                                    ir::Diagnostics& d) const {
  if (nodes[node].kind == S::NodeKind::Glyph)
    return unsupported(d, node, "a Glyph's placement is its typeset item's, which is not enclosed yet"), std::nullopt;
  auto t = property(node, S::PropertyId::Translation, a, b, d);
  if (!t) return std::nullopt;
  auto q = property(node, S::PropertyId::Rotation, a, b, d);
  if (!q) return std::nullopt;
  auto angle = property(node, S::PropertyId::Angle, a, b, d);
  if (!angle) return std::nullopt;
  auto s = property(node, S::PropertyId::Scale, a, b, d);
  if (!s) return std::nullopt;
  return local_transform(*t, *q, (*angle)[0], *s);
}

std::optional<Mat4i> RangeEvaluator::Impl::local(std::uint32_t node, std::int64_t a, std::int64_t b,
                                                 ir::Diagnostics& d) const {
  const RangeKey key{node, a, b};
  auto& locals = value_answers(node).locals;
  if (auto it = locals.find(key); it != locals.end()) return it->second;
  auto m = authored(node, a, b, d);
  if (!m) return std::nullopt;
  // T(origin) * local: the origin added to the translation (run_step).
  if (const auto o = origin(node, a, b)) {
    (*m)[12] = add((*m)[12], (*o)[0]);
    (*m)[13] = add((*m)[13], (*o)[1]);
  }
  return locals.emplace(key, *m).first->second;
}

std::optional<Mat4i> RangeEvaluator::Impl::world(std::uint32_t node, std::int64_t a, std::int64_t b,
                                                 ir::Diagnostics& d) const {
  const RangeKey key{node, a, b};
  auto& worlds = value_answers(node).worlds;
  if (auto it = worlds.find(key); it != worlds.end()) return it->second;
  const Link link(chain, "the world transform of " + name(node));
  auto m = local(node, a, b, d);
  if (!m) return std::nullopt;
  if (nodes[node].parent >= 0) {
    auto p = world(std::uint32_t(nodes[node].parent), a, b, d);
    if (!p) return std::nullopt;
    m = multiply(*p, *m);
  }
  return worlds.emplace(key, *m).first->second;
}

// ------------------------------------------------------------------ geometry and boxes over a range

bool RangeEvaluator::Impl::path_of(std::uint32_t node, std::int64_t a, std::int64_t b, bool trimmed, LocalPath& out,
                                   ir::Diagnostics& d) const {
  const NodeInfo& n = nodes[node];
  switch (n.geo) {
    case Geo::None:
      out = {};
      return true;
    case Geo::Refused:
      return refuse(d, *n.refusal_code, node, n.name + ": " + n.refusal);
    case Geo::Resource:
    case Geo::Sampled:
      break;
  }
  if (!(trimmed && n.ops)) {
    out = LocalPath{n.verbs, n.points};
    return true;
  }
  // A trimmed or dashed path's points are what apply_path_ops leaves (run_geometry):
  // the evaluator's own, where trim and dash offset are constant over the range.
  std::array<double, 3> held{};
  int k = 0;
  for (S::PropertyId id : {S::PropertyId::TrimStart, S::PropertyId::TrimEnd, S::PropertyId::DashOffset}) {
    auto v = property(node, id, a, b, d);
    if (!v) return false;
    if (!(*v)[0].is_point() || (*v)[0].may_be_nan)
      return unsupported(d, node,
                         "its " + std::string(property_info(id)->name) +
                             " varies over the range, and a trimmed box is enclosed only where the trim is constant");
    held[std::size_t(k++)] = (*v)[0].lo;
  }
  const EvaluatedScene* sc = state(a, 0, d);  // its trim is compared below
  if (!sc) return false;
  k = 0;
  for (S::PropertyId id : {S::PropertyId::TrimStart, S::PropertyId::TrimEnd, S::PropertyId::DashOffset})
    if (sc->nodes[node][id][0] != held[std::size_t(k++)])
      return unsupported(d, node,
                         "its trim in the scene differs from the range's (its trim reads a value on trial), and a "
                         "trimmed box is enclosed only from the evaluator's own trimmed path");
  const NodeGeometry& g = sc->nodes[node].geometry;
  if (g.kind == NodeGeometry::Kind::Path && g.path)
    out = LocalPath{g.path->verbs, g.path->points};
  else if (g.kind == NodeGeometry::Kind::PathResource)
    out = LocalPath{n.verbs, n.points};
  else
    out = {};
  return true;
}

std::optional<SweptBox> RangeEvaluator::Impl::box(std::uint32_t node, std::int64_t a, std::int64_t b, bool anchors,
                                                  ir::Diagnostics& d) const {
  const auto key = std::tuple{node, anchors, a, b};
  auto& boxes = box_answers(node).boxes;
  if (auto it = boxes.find(key); it != boxes.end()) return it->second;
  const Link link(chain, std::string(anchors ? "the anchor box" : "the box") + " of " + name(node));
  const auto busy_key = std::tuple{1, node, std::uint32_t(anchors), a, b};
  if (!busy.insert(busy_key).second)
    return refuse(d, ir::code("EXPR_READ_CYCLE"), node, name(node) + "'s box reads itself"), std::nullopt;
  struct Release {
    std::set<std::tuple<int, std::uint32_t, std::uint32_t, std::int64_t, std::int64_t>>& s;
    std::tuple<int, std::uint32_t, std::uint32_t, std::int64_t, std::int64_t> k;
    ~Release() { s.erase(k); }
  } release{busy, busy_key};

  // subtree_box: every control point (or anchor) through its node's world transform. A
  // node without points needs no world (a camera's 3D turn does not stop a box it adds
  // nothing to).
  std::vector<std::uint32_t> sub;
  subtree_of(node, children, sub);
  SweptBox out;
  std::array<Interval, 3> lo, hi;
  bool any = false;
  for (std::uint32_t m : sub) {
    LocalPath p;
    if (!path_of(m, a, b, true, p, d)) return std::nullopt;
    if (p.points.size() < 2) continue;
    if (nodes[m].embedding != S::Embedding::Screen)
      return unsupported(d, m, std::string("it is ") + S::EnumNameEmbedding(nodes[m].embedding) +
                                   " content; answers are in the Screen frame"),
             std::nullopt;
    const std::optional<Mat4i> world_m = world(m, a, b, d);
    if (!world_m) return std::nullopt;
    const Mat4i& wm = *world_m;
    bool ok = true;
    auto put = [&](std::size_t k) {
      if (2 * k + 1 >= p.points.size() || !ok) return;
      const double x = p.points[2 * k], y = p.points[2 * k + 1];
      if (!std::isfinite(x) || !std::isfinite(y)) return;  // the world point is not finite: never added
      const Interval px = Interval::point(x), py = Interval::point(y);
      std::array<Interval, 3> v;
      for (int j = 0; j < 3; ++j) {
        v[std::size_t(j)] = add(add(mul(wm[std::size_t(j)], px), mul(wm[std::size_t(4 + j)], py)),
                                wm[std::size_t(12 + j)]);
        if (!finite(v[std::size_t(j)])) {
          ok = unsupported(d, m, "a point of its geometry may be NaN or leave the finite range over the range");
          return;
        }
      }
      for (std::size_t j = 0; j < 3; ++j) {
        if (!any) {
          lo[j] = v[j];
          hi[j] = v[j];
          continue;
        }
        lo[j] = Interval{std::min(lo[j].lo, v[j].lo), std::min(lo[j].hi, v[j].hi), lo[j].may_jump || v[j].may_jump,
                         false};
        hi[j] = Interval{std::max(hi[j].lo, v[j].lo), std::max(hi[j].hi, v[j].hi), hi[j].may_jump || v[j].may_jump,
                         false};
      }
      any = true;
    };
    if (!anchors) {
      for (std::size_t k = 0; 2 * k + 1 < p.points.size(); ++k) put(k);
    } else {
      std::size_t at = 0;
      for (std::uint8_t v : p.verbs) {
        std::size_t count = 4;  // stays 4 for a verb appended to the schema: refused below
        switch (S::PathVerb(v)) {
          case S::PathVerb::Close: count = 0; break;
          case S::PathVerb::MoveTo:
          case S::PathVerb::LineTo: count = 1; break;
          case S::PathVerb::QuadTo: count = 2; break;
          case S::PathVerb::CubicTo: count = 3; break;
        }
        if (count == 4)
          return unsupported(d, m, "a path verb this file does not know (" + std::to_string(v) + ")"), std::nullopt;
        if (count) put(at + count - 1);  // the segment's end: an anchor
        at += count;
      }
    }
    if (!ok) return std::nullopt;
  }
  if (!any) {
    out.empty = true;  // Manim's empty box: zeros
    for (Interval& c : out.components) c = Interval::point(0);
  } else {
    for (std::size_t j = 0; j < 3; ++j) {
      out.components[j] = lo[j];
      out.components[3 + j] = hi[j];
      out.may_jump = out.may_jump || lo[j].may_jump || hi[j].may_jump;
    }
  }
  return boxes.emplace(key, out).first->second;
}

void RangeEvaluator::Impl::begin_trial(std::uint32_t node, const std::array<Interval, 2>& origin) const {
  auto it = trial_reach.find(node);
  if (it == trial_reach.end()) {
    // A value depends on the node's origin where it is the node's or reaches the node
    // (its ancestors, what its reads target: NodeReach); a box where its subtree holds
    // such a node (parents precede children).
    const std::uint32_t count = std::uint32_t(nodes.size());
    std::vector<char> value(count, 0), box(count, 0);
    for (std::uint32_t m = 0; m < count; ++m) {
      ir::Diagnostics none;
      const auto r = reach->reached(m, none);
      value[m] = m == node || !r || std::binary_search(r->begin(), r->end(), node);
    }
    for (std::uint32_t m = count; m-- > 0;) {
      box[m] = box[m] || value[m];
      if (box[m] && nodes[m].parent >= 0) box[std::size_t(nodes[m].parent)] = 1;
    }
    it = trial_reach.emplace(node, std::pair{std::move(value), std::move(box)}).first;
  }
  tried.clear();
  trial_free_ends.clear();
  trial = Trial{node, origin, &it->second.first, &it->second.second};
}

// ------------------------------------------------------------------ footprints and presence

std::optional<std::vector<FootprintBox>> RangeEvaluator::Impl::footprint(std::uint32_t node, std::int64_t a,
                                                                         std::int64_t b, ir::Diagnostics& d) const {
  const RangeKey key{node, a, b};
  if (auto it = footprints.find(key); it != footprints.end()) return it->second;
  const Link link(chain, "the footprint of " + name(node));
  const DrawTests& tests = options.draws;
  // An upper bound to a draw test: NaN where the value can only be NaN (a test that
  // is monotone in its input answers for every value up to it).
  auto top = [](const Interval& v) { return v.empty() ? std::numeric_limits<double>::quiet_NaN() : v.hi; };
  std::vector<std::uint32_t> sub;
  subtree_of(node, children, sub);
  std::vector<FootprintBox> out;
  std::map<std::uint32_t, Interval> opacity;  // each node's effective opacity: its parent's times its own
  for (std::uint32_t m : sub) {
    const NodeInfo& n = nodes[m];
    if (n.geo == Geo::Refused) return refuse(d, *n.refusal_code, m, n.name + ": " + n.refusal), std::nullopt;
    if (!has_points(m)) continue;
    if (n.embedding != S::Embedding::Screen)
      return unsupported(d, m, std::string("it is ") + S::EnumNameEmbedding(n.embedding) +
                                   " content; answers are in the Screen frame"),
             std::nullopt;
    // Every value the answer takes, whether it shapes a box or decides that one exists,
    // carries its jump mark into it.
    bool jump = false;
    auto value = [&](std::uint32_t at, S::PropertyId id) -> std::optional<Interval> {
      auto v = property(at, id, a, b, d);
      if (v) jump = jump || (*v)[0].may_jump;
      return v ? std::optional<Interval>((*v)[0]) : std::nullopt;
    };
    if (tests.node) {
      // scene.cpp's paint step: opacity = parent opacity * Opacity, down from the root.
      std::vector<std::uint32_t> path;
      for (std::int64_t i = m; i >= 0; i = nodes[std::size_t(i)].parent) path.push_back(std::uint32_t(i));
      std::optional<Interval> o;
      for (auto i = path.rbegin(); i != path.rend(); ++i) {
        if (auto it = opacity.find(*i); it != opacity.end()) {
          o = it->second;
          continue;
        }
        auto own = value(*i, S::PropertyId::Opacity);
        if (!own) return std::nullopt;
        o = o ? mul(*o, *own) : *own;
        opacity.emplace(*i, *o);
      }
      jump = jump || o->may_jump;
      if (!tests.node(top(*o))) continue;
    }
    bool fill = true, stroke = true;
    if (tests.fill) {
      auto f = value(m, S::PropertyId::FillOpacity);
      if (!f) return std::nullopt;
      fill = tests.fill(top(*f));
    }
    auto width = value(m, S::PropertyId::StrokeWidth);
    if (!width) return std::nullopt;
    if (tests.stroke) {
      auto so = value(m, S::PropertyId::StrokeOpacity);
      if (!so) return std::nullopt;
      stroke = tests.stroke(top(*width), top(*so));
    }
    if (!fill && !stroke) continue;
    // A stroke reaches half its width (as the snapshot narrows it, float) from the path,
    // in frame units whatever the transform: the ruled proxy. A mitred corner's tip
    // reaches further (range.h); the caller's clearance margin stands in front of it.
    double reach = 0;
    if (stroke && width->hi > 0) {
      if (!finite(*width))
        return unsupported(d, m, "its stroke width may be NaN or unbounded over the range"), std::nullopt;
      reach = above(std::max(width->hi, double(float(width->hi))) * 0.5);
      if (!std::isfinite(reach))
        return unsupported(d, m, "its stroke's reach over the range is not finite"), std::nullopt;
    }
    auto w = world(m, a, b, d);
    if (!w) return std::nullopt;
    jump = jump || std::any_of(w->begin(), w->end(), [](const Interval& v) { return v.may_jump; });
    // Boxes of the world points of local points [first, last), each inflated by the reach.
    bool ok = true;
    auto emit = [&](std::span<const std::size_t> at) {
      FootprintBox f{m, {kInf, kInf}, {-kInf, -kInf}, jump};
      for (std::size_t k : at) {
        const double x = n.points[2 * k], y = n.points[2 * k + 1];
        if (!std::isfinite(x) || !std::isfinite(y)) continue;  // a non-finite point is never drawn
        for (std::size_t j = 0; j < 2; ++j) {
          const Interval v = add(add(mul((*w)[j], Interval::point(x)), mul((*w)[4 + j], Interval::point(y))),
                                 (*w)[12 + j]);
          if (!finite(v)) {
            ok = unsupported(d, m, "a point of its geometry may be NaN or leave the finite range over the range");
            return;
          }
          f.min[j] = std::min(f.min[j], v.lo);
          f.max[j] = std::max(f.max[j], v.hi);
        }
      }
      if (f.min[0] > f.max[0]) return;  // no finite point
      for (std::size_t j = 0; j < 2 && reach > 0; ++j) {
        f.min[j] = below(f.min[j] - reach);
        f.max[j] = above(f.max[j] + reach);
        if (!std::isfinite(f.min[j]) || !std::isfinite(f.max[j])) {
          ok = unsupported(d, m, "its footprint inflated by its stroke leaves the finite range");
          return;
        }
      }
      out.push_back(f);
    };
    const std::size_t count = n.points.size() / 2;
    std::vector<std::size_t> at;
    if (fill) {
      // A fill covers what its outline encloses, inside the hull of every point.
      for (std::size_t k = 0; k < count; ++k) at.push_back(k);
      emit(at);
    } else if (n.geo == Geo::Sampled) {
      // A polyline's chords in runs of kChordsPerRun, a run ending where the pen lifts.
      constexpr std::size_t kChordsPerRun = 8;
      for (std::size_t k = 0; k < count && ok; ++k) {
        if (n.verbs[k] == std::uint8_t(S::PathVerb::MoveTo) && !at.empty()) {
          emit(at);
          at.clear();
        }
        if (at.size() == kChordsPerRun + 1) {
          emit(at);
          at = {at.back()};
        }
        at.push_back(k);
      }
      if (ok && !at.empty()) emit(at);
    } else {
      // A segment's hull: the pen and the points its verb takes; a Close, the chord back
      // to where its subpath started. A subpath with a point that is not finite (the
      // snapshot resumes it elsewhere) is one hull of all its points.
      std::vector<std::vector<std::size_t>> segments;
      std::size_t next = 0, pen = 0, start = 0;
      bool broken = false;
      std::vector<std::size_t> subpath;
      auto close_subpath = [&]() {
        if (broken || segments.empty()) {  // a lone point draws a dot: its own box
          if (!subpath.empty()) emit(subpath);
        } else {
          for (const auto& sgm : segments) emit(sgm);
        }
        segments.clear();
        subpath.clear();
        broken = false;
      };
      for (std::uint8_t v : n.verbs) {
        std::size_t take = 4;  // stays 4 for a verb appended to the schema: refused below
        switch (S::PathVerb(v)) {
          case S::PathVerb::Close: take = 0; break;
          case S::PathVerb::MoveTo:
          case S::PathVerb::LineTo: take = 1; break;
          case S::PathVerb::QuadTo: take = 2; break;
          case S::PathVerb::CubicTo: take = 3; break;
        }
        if (take == 4)
          return unsupported(d, m, "a path verb this file does not know (" + std::to_string(v) + ")"), std::nullopt;
        if (next + take > count) break;  // a malformed tail draws nothing
        if (S::PathVerb(v) == S::PathVerb::MoveTo) {
          close_subpath();
          pen = start = next;
        } else if (S::PathVerb(v) == S::PathVerb::Close) {
          segments.push_back({pen, start});
          pen = start;
        } else {
          std::vector<std::size_t> sgm = {pen};
          for (std::size_t j = 0; j < take; ++j) sgm.push_back(next + j);
          segments.push_back(std::move(sgm));
          pen = next + take - 1;
        }
        for (std::size_t j = 0; j < take; ++j) {
          subpath.push_back(next + j);
          broken = broken || !std::isfinite(n.points[2 * (next + j)]) || !std::isfinite(n.points[2 * (next + j) + 1]);
        }
        next += take;
      }
      close_subpath();
    }
    if (!ok) return std::nullopt;
  }
  return footprints.emplace(key, std::move(out)).first->second;
}

std::optional<Presence> RangeEvaluator::Impl::visible(std::uint32_t node, std::int64_t a, std::int64_t b,
                                                      ir::Diagnostics& d) const {
  // The paint step: visible where the parent is and its own Visible is not 0 (NaN is
  // not 0, so it shows). The chain's values are taken together on the pieces between
  // the steps of their tracks, so that a parent hiding where its child shows is never
  // read as both shown.
  std::vector<std::uint32_t> path;
  std::vector<std::int64_t> cuts = {a, b};
  for (std::int64_t i = node; i >= 0; i = nodes[std::size_t(i)].parent) {
    path.push_back(std::uint32_t(i));
    if (const std::int32_t k = nodes[std::size_t(i)].track[std::size_t(S::PropertyId::Visible)]; k >= 0)
      for (const ClipEval& c : tracks[std::size_t(k)].eval.clips)
        for (std::int64_t x : {c.start, c.end})
          if (a < x && x < b) cuts.push_back(x);
  }
  std::sort(cuts.begin(), cuts.end());
  cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
  Presence out{false, true, false, false};
  for (std::size_t p = 0; p + 1 < cuts.size(); ++p) {
    bool may = true, always = true;
    for (std::uint32_t i : path) {
      auto v = property(i, S::PropertyId::Visible, cuts[p], cuts[p + 1], d);
      if (!v) return std::nullopt;
      const Interval& x = (*v)[0];
      may = may && (x.may_be_nan || (!x.empty() && !(x.lo == 0 && x.hi == 0)));
      always = always && (x.empty() ? x.may_be_nan : !(x.lo <= 0 && 0 <= x.hi));
      out.may_jump = out.may_jump || x.may_jump;
      out.may_be_nan = out.may_be_nan || x.may_be_nan;
    }
    out.may = out.may || may;
    out.always = out.always && always;
  }
  out.may_jump = out.may_jump || (out.may && !out.always);
  return out;
}

// ------------------------------------------------------------------ RangeEvaluator

RangeEvaluator::RangeEvaluator(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
RangeEvaluator::RangeEvaluator(RangeEvaluator&&) noexcept = default;
RangeEvaluator& RangeEvaluator::operator=(RangeEvaluator&&) noexcept = default;
RangeEvaluator::~RangeEvaluator() = default;

std::optional<RangeEvaluator> RangeEvaluator::create(const ir::Container& so_far, ir::Diagnostics& diagnostics,
                                                     RangeOptions options) {
  auto impl = std::make_unique<Impl>();
  impl->container = &so_far;
  impl->options = std::move(options);
  if (!impl->prepare(diagnostics)) return std::nullopt;
  return RangeEvaluator(std::move(impl));
}

std::optional<Interval> RangeEvaluator::property(std::uint32_t node, schema::PropertyId id, std::uint32_t component,
                                                 std::int64_t t0, std::int64_t t1, ir::Diagnostics& d) const {
  const Impl& e = *impl_;
  if (!e.range_ok(node, t0, t1, d)) return std::nullopt;
  const PropertyInfo* info = property_info(id);
  if (info == nullptr || component >= info->components)
    return e.invalid(d, node, "no component " + std::to_string(component) + " of that property"), std::nullopt;
  auto v = e.property(node, id, t0, t1, d);
  if (!v) return std::nullopt;
  return (*v)[component];
}

std::optional<SweptBox> RangeEvaluator::box(std::uint32_t node, std::int64_t t0, std::int64_t t1,
                                            ir::Diagnostics& d, const std::array<Interval, 2>* origin) const {
  const Impl& e = *impl_;
  if (!e.range_ok(node, t0, t1, d)) return std::nullopt;
  if (!origin) return e.box(node, t0, t1, false, d);
  if (!finite((*origin)[0]) || !finite((*origin)[1]))
    return e.unsupported(d, node, "the origin given in place of its own is not finite"), std::nullopt;
  if (e.nodes[node].kind == S::NodeKind::Glyph)
    return e.unsupported(d, node, "a Glyph is placed by its typeset item, not by a layout origin"), std::nullopt;
  e.begin_trial(node, *origin);
  struct End {
    const Impl& e;
    ~End() {
      e.trial.reset();
      e.tried.clear();
      e.trial_free_ends.clear();
    }
  } end{e};
  return e.box(node, t0, t1, false, d);
}

RangeWork RangeEvaluator::work() const { return impl_->work; }

std::optional<std::vector<FootprintBox>> RangeEvaluator::footprint(std::uint32_t node, std::int64_t t0,
                                                                   std::int64_t t1, ir::Diagnostics& d) const {
  const Impl& e = *impl_;
  if (!e.range_ok(node, t0, t1, d)) return std::nullopt;
  return e.footprint(node, t0, t1, d);
}

std::optional<Presence> RangeEvaluator::visible(std::uint32_t node, std::int64_t t0, std::int64_t t1,
                                                ir::Diagnostics& d) const {
  const Impl& e = *impl_;
  if (!e.range_ok(node, t0, t1, d)) return std::nullopt;
  return e.visible(node, t0, t1, d);
}

bool RangeEvaluator::place(std::uint32_t node, std::span<const PlacedPose> poses, ir::Diagnostics& d) {
  Impl& e = *impl_;
  if (node >= e.nodes.size()) return e.invalid(d, -1, "node " + std::to_string(node) + " is out of range");
  if (e.nodes[node].kind == S::NodeKind::Glyph)
    return e.unsupported(d, node, "a Glyph is placed by its typeset item, not by a layout pose");
  // The whole batch is checked before any row is published.
  auto& list = e.nodes[node].poses;
  std::set<std::int64_t> frames;
  for (const auto& q : list) frames.insert(q.first);
  for (const PlacedPose& p : poses) {
    if (!std::isfinite(p.origin[0]) || !std::isfinite(p.origin[1]))
      return e.invalid(d, node, "a placed origin is not finite");
    if (!frames.insert(p.frame).second)
      return e.invalid(d, node, "two layout boxes at frame " + std::to_string(p.frame));
  }
  if (poses.empty()) return true;
  // The package with the rows baked: what point evaluation reads from now on. Its
  // bytes were verified in full (by the caller's parse, or here once); the rows added
  // change no resource.
  if (!e.placed) {
    std::optional<ir::Container> full;
    if (e.container->verified != ir::Verify::Full) {
      full = ir::parse_container(e.container->file, ir::Verify::Full, d);
      if (!full) return false;
    }
    e.placed.reset(e.pkg->UnPack());
    e.placed_container = full ? *full : *e.container;
  }
  if (!e.placed->baked) e.placed->baked = std::make_unique<S::BakedT>();
  for (const PlacedPose& p : poses) {
    auto row = std::make_unique<S::LayoutBoxT>();
    row->node = node;
    row->frame = p.frame;
    row->origin = std::make_unique<S::Vec2>(p.origin[0], p.origin[1]);
    row->min = std::make_unique<S::Vec2>(p.origin[0], p.origin[1]);
    row->max = std::make_unique<S::Vec2>(p.origin[0], p.origin[1]);
    e.placed->baked->layout.push_back(std::move(row));
    list.push_back({p.frame, p.origin});
  }
  std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  e.clear();  // whatever reads the node, transitively, may change; the scene is made again
  flatbuffers::FlatBufferBuilder fbb(e.container->ir.size() + 1024);
  fbb.ForceDefaults(true);
  fbb.Finish(S::ScenePackage::Pack(fbb, e.placed.get()), S::ScenePackageIdentifier());
  e.placed_ir.assign(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
  e.placed_container->ir = e.placed_ir;
  e.placed_container->verified = ir::Verify::Full;
  return true;
}

}  // namespace palladion::eval
