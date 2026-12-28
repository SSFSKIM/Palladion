// The range evaluator (range.h): enclosures over [t0, t1) that follow scene.cpp's
// computation of an instant step by step, with intervals in place of values.
//
// For V1's read, in the order scene.cpp computes an instant:
//
// - Expressions: the package's graph (package_graph), each Sampled node bound to its
//   table from the container's resources, as the scene evaluator binds it.
// - Base values (Preparer::value): a Constant, or an expression kept as a program when
//   it varies (Time or a read) and otherwise evaluated once; the same rule builds each
//   Source here, so a constant is the evaluator's own double. A varying one is
//   Program::evaluate(Box) over the range's seconds with its live reads as intervals.
// - A track (track_value): the range is cut at every clip boundary inside it; in each
//   piece ClipIndex::select (captures.h, the evaluator's own selection, with its equal
//   steps from equal_steps.h) picks the same active or held clip at every instant. Active: the clip's value over the piece;
//   held: its end value as a point; neither: the base. Additive clips add their value
//   while they run and their end after, in track order, released ones nothing after
//   their end. A Rotation is taken at length 1, mixed along the arc and composed, as
//   unit_quaternion, tween_value and compose_rotations do; a tween between turns that change is refused.
// - A clip's value (clip_value): a Tween's from + ((to - from) * r) with r the progress
//   interval through the rate program; an ExprClip at clip-local seconds; a
//   ProgressClip at progress, its start value and elapsed seconds, with its captures in
//   place of their reads. A Spring or a StepClip (its bake is a later stage's), a WarpClip and a clip
//   with no content are refused.
// - What a clip computes once (captures.h): its start, its captures and its held end
//   are the evaluator's own (SceneEvaluator::clip_memo, called in memo() alone), taken
//   in their states: the start and captures in state 2 at its start, the end in state
//   1 at its end (a step's in state 2), the clip itself always left out. Before one is
//   taken, instant_read walks what its reads depend on in that state (the clips
//   ClipIndex selects there, held ends, the geometry and transforms a box or world
//   read reaches) and refuses what a range over it would refuse; trial_free refuses
//   one that may read a node on trial; and clip_memo itself refuses one whose node
//   reaches a Spring without its bake (forwarded as the one message). A memo the
//   evaluator gives nothing for (no frame state needs it) is refused by name.
//   Two need no scene evaluator: a start from a constant base (its own double), and a
//   read-free clip's end (no live reads, no captures): end_value_of restated in f64
//   through the same programs' point kernels and tween_value, bit for bit the
//   evaluator's (signed zeros included), else the memo. Both are outside the memo's
//   bake gate by construction: neither reads anything, so on a node the deferred
//   evaluator masks (an ancestor follows a Spring without its bake) they give the
//   value the clip has once the bake exists, where clip_memo would refuse.
// - Progress, clip-local seconds and time: one ulp outward at each end, then no
//   further than their real values reach ([0, 1]; at or above 0).
// - The transform (run_step): local_transform's T * R * Rz(angle) * K * S, a layout
//   origin added to its translation (at each frame of the range the travel over it,
//   from + (to - from) * rate(p) with p and the rate as intervals, else the pose in
//   force; or a trial's origin), world = parent world * local, all mirrored op for op through
//   the table's rules. A trial origin reaches everything that reads the node on trial;
//   what may depend on it is cached apart (Impl::Trial).
// - Frames and the view group (Read.frame; Composition.view_group, the 2D camera's): world()
//   composes up to a stop, the root or any frame a read names, as scene.cpp's relative() does, and every answer that composes keys
//   it by its stop. A World or box read in a frame (Read.frame, the node or an ancestor)
//   composes below that frame; one unframed composes to the root (validation refuses that for
//   camera content). A box or footprint asked of a node below the group is answered in the
//   group's coordinates (frame_of): its points, its stroke's reach (StrokeWidth times the
//   StrokeScale below the group, which the group's own factor cancels by the structure
//   view_group_stroke_problem checks) and a function curve's chords, so no answer for camera
//   content reads the camera.
// - Geometry and box reads (run_geometry, subtree_box): a path resource's points;
//   an ExprPath's coordinate intervals, evaluated together over time and live reads;
//   a sampled curve's polyline from its resource, as Preparer::geometry realizes it; a
//   trimmed or dashed path's points where its source and trim are constant, from the
//   evaluator's own scene. Every control point (or anchor) through its world interval,
//   min and max per axis. A PathSwitch draws the alternate its Choice picks: a range is
//   cut where that turns, each stretch enclosed by itself (turns(), drawing()); a
//   captured outline's matrix is the evaluator's own, at its instant (outline()).
//   Everything else that draws is refused by name.
// - Paint (the paint step, frame_snapshot.cpp's draws): presence is the conjunction of
//   the chain's Visible on the pieces between their tracks' steps; a footprint applies
//   the snapshot's draw tests (opacity_shows, fill_shows, stroke_shows) to upper bounds
//   and inflates by half the width the stroke is drawn at, its StrokeWidth times the
//   StrokeScale inherited down the tree (drawn_stroke_width, the one place a drawn width
//   is formed here); a function curve's footprint is chords
//   sampled here (sample_curve), inflated by its own tolerance and a bound of the one
//   playback selects (curve_chords states playback's branches); refused where playback
//   may fall back to the unscaled tolerance through a stretch that is not finite.
#include "palladion/eval/range.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>

#include "palladion/eval/bake.h"
#include "palladion/eval/captures.h"
#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_path.h"
#include "palladion/eval/linear_path.h"
#include "palladion/eval/mapped_path.h"
#include "palladion/eval/outline_capture.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/glyph_nodes.h"
#include "palladion/eval/lattice_lines.h"
#include "palladion/eval/plot.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/resources.h"
#include "palladion/eval/scene.h"
#include "palladion/eval/time.h"
#include "palladion/eval/validate.h"
#include "palladion/ir/named.h"
// The evaluator's own equal-step classification, a private header of this library (one
// definition with tracks.cpp, captures.cpp, scene.cpp). Asked of V1: a public accessor;
// the include stays until then.
#include "equal_steps.h"
#include "scene_impl.h"  // set_layout, for the nodes place() places

namespace palladion::eval {

namespace S = palladion::schema;

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
using Vec4 = std::array<double, 4>;

constexpr const char* kCurveBox =
    "a function curve (ParametricCurve) is realized at a tolerance its transform sets, so a box read of it is not "
    "enclosed (its footprint is)";

// ------------------------------------------------------------------ arithmetic

/// The operation table's interval rule for `op`: an enclosure of every f64 result of
/// the operation over its operands' intervals (expr_ops.h). Each operation this file
/// performs on endpoints goes through one, in the order scene.cpp performs it.
Interval rule(ExprOp op, const Interval& a, const Interval& b = {}) {
  const Interval x[2] = {a, b};
  return op_row(op).interval(x, OpContext{});
}
/// What nearly all of them are, with the rule's own numbers worked out in place: matrices are made of hundreds.
bool usual(const Interval& a) { return a.lo <= a.hi && a.lo > -kInf && a.hi < kInf && !a.may_be_nan; }
Interval marked(double lo, double hi, const Interval& a, const Interval& b) {
  Interval r = Interval::of(lo, hi);
  r.may_jump = a.may_jump || b.may_jump;
  return r;
}
Interval add(const Interval& a, const Interval& b) {
  return usual(a) && usual(b) ? marked(a.lo + b.lo, a.hi + b.hi, a, b) : rule(ExprOp::Add, a, b);
}
Interval sub(const Interval& a, const Interval& b) {
  return usual(a) && usual(b) ? marked(a.lo - b.hi, a.hi - b.lo, a, b) : rule(ExprOp::Sub, a, b);
}
Interval mul(const Interval& a, const Interval& b) {
  if (!usual(a) || !usual(b)) return rule(ExprOp::Mul, a, b);
  const double p = a.lo * b.lo, q = a.lo * b.hi, r = a.hi * b.lo, s = a.hi * b.hi;
  return marked(std::min(std::min(p, q), std::min(r, s)), std::max(std::max(p, q), std::max(r, s)), a, b);
}
Interval neg(const Interval& a) { return rule(ExprOp::Neg, a); }

/// One ulp outward: what time, progress and seconds are widened by, so that an
/// instant between two Flicks (and its exact real value) lies inside.
double below(double v) { return std::isfinite(v) ? std::nextafter(v, -kInf) : v; }
double above(double v) { return std::isfinite(v) ? std::nextafter(v, kInf) : v; }

/// std::cos or std::sin of the angle as local_transform takes them: the table's rule
/// over an interval; at a point, the value playback computes, from the one function
/// local_transform calls (turn_of, properties.h: separate calls here could round
/// differently from a fused sincos there), so that a constant turn is the evaluator's
/// matrix itself (range.h: a point where everything is constant). The test
/// ConstantTurnsAreTheEvaluatorsMatrix holds the two equal.
Interval trig(const Interval& angle, bool is_sin) {
  if (angle.is_point() && !angle.may_be_nan) {
    const Turn turn = turn_of(angle.lo);
    Interval r = Interval::point(is_sin ? turn.sin : turn.cos);
    r.may_jump = angle.may_jump;
    return r;
  }
  return rule(is_sin ? ExprOp::Sin : ExprOp::Cos, angle);
}

/// The hull of two enclosures, marks carried; an empty one (no value) adds none.
Interval hull(const Interval& a, const Interval& b) {
  Interval r = a.empty() ? b : b.empty() ? a : Interval::of(std::min(a.lo, b.lo), std::max(a.hi, b.hi));
  r.may_jump = a.may_jump || b.may_jump;
  r.may_be_nan = a.may_be_nan || b.may_be_nan;
  return r;
}

/// Whether two pieces' enclosures are provably one value over both: the same number
/// throughout, or NaN throughout (is_point alone compares only the numbers, so a piece
/// that may be NaN beside one that is 1 would read as one value).
bool same_value(const Interval& a, const Interval& b) {
  if (a.empty() || b.empty()) return a.empty() && b.empty() && a.may_be_nan && b.may_be_nan;
  return a.is_point() && b.is_point() && a.lo == b.lo && !a.may_be_nan && !b.may_be_nan;
}

/// Two pieces of a range joined (a selection, a pose or a travel that changes between
/// them): their hull, a possible jump unless they are provably one value.
Interval joined(const Interval& a, const Interval& b) {
  Interval h = hull(a, b);
  h.may_jump = h.may_jump || !same_value(a, b);
  return h;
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

/// scene.cpp's local_transform, over intervals: T * R * Rz(angle) * K * S, `q` a unit quaternion.
Mat4i local_transform(const Vec4i& t, const Vec4i& q, const Interval& angle, const Vec4i& skew, const Vec4i& s) {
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
  // linear_part leaves K out where it is the identity: so does this where it is that throughout.
  const bool skewed = !std::all_of(skew.begin(), skew.begin() + 3, [](const Interval& k) {
    return k.is_point() && k.lo == 0 && !k.may_be_nan;
  });
  for (int row = 0; row < 3; ++row) {
    Interval v[3];
    for (int col = 0; col < 3; ++col) {
      v[col] = zero;
      for (int k = 0; k < 3; ++k) v[col] = add(v[col], mul(r[row][k], rz[k][col]));
    }
    if (skewed) {
      v[2] = add(add(mul(v[0], skew[1]), mul(v[1], skew[2])), v[2]);
      v[1] = add(mul(v[0], skew[0]), v[1]);
    }
    for (int col = 0; col < 3; ++col) m[std::size_t(col * 4 + row)] = mul(v[col], s[std::size_t(col)]);
  }
  m[12] = t[0];
  m[13] = t[1];
  m[14] = t[2];
  return m;
}

// ------------------------------------------------------------------ what the package holds

/// A Value as the evaluator prepares it (Preparer::value): its constant components, or
/// its program where it varies (Time or a read).
struct RangeValue {
  Vec4 values{};
  std::shared_ptr<const Program> program;
};

/// A Value with what it reaches.
struct Source {
  RangeValue v;
  std::vector<std::uint32_t> live, captured;  // the reads it reaches (Composition.reads)
};

/// What a clip's own expressions reach.
struct ClipInfo {
  std::vector<std::uint32_t> live, captured;
  std::string what;  // "Node (node 3).translation clip 1"
};

/// A clip as a range reads it: its span in Flicks, half-open, and its content.
struct RangeClip {
  std::int64_t start = 0, end = 0;
  bool absolute = true;
  bool released = false;  // Clip.release: absent from its end (ClipIndex)
  std::int32_t equal_step = -1;  // equal_steps.h: equal steps share an id, and are no tie (ClipIndex)
  S::ClipContent kind = S::ClipContent::NONE;
  bool from_current = false;    // a Tween from the current value
  bool starts_current = false;  // from_current, or a ProgressClip: it has a Start
  std::int32_t pred = -1;       // the clip whose end it starts from, or -1 for the base
  RangeValue from, to;                   // Tween
  std::shared_ptr<const Program> rate;   // Tween: null for linear progress
  std::shared_ptr<const Program> expr;   // ExprClip (Param 0 seconds), ProgressClip
  const S::BakedTrackData* baked = nullptr;  // Spring, StepClip: once the bake stage has run
  bool copies = false;                       // StepClip: samples held, not mixed (step_copies)
};

struct RangeTrack {
  std::uint32_t node = 0;
  S::PropertyId property = S::PropertyId::Translation;
  std::uint32_t components = 0;
  std::vector<RangeClip> clips;
  ClipIndex index;  // the evaluator's own selection rule (captures.h)
};

struct TrackInfo {
  RangeTrack eval;
  std::vector<ClipInfo> info;
  std::vector<std::int64_t> bounds;  // every clip's start and end, sorted, unique: where a range is cut
};

/// Keep fixed paths as views. Only expression paths need storage per query:
/// one interval per coordinate, in the same order as the evaluator's local points.
struct RangePath {
  std::span<const std::uint8_t> verbs;
  std::span<const double> fixed;
  std::vector<Interval> varying;

  std::size_t count() const { return (varying.empty() ? fixed.size() : varying.size()) / 2; }
  Interval coordinate(std::size_t i) const { return varying.empty() ? Interval::point(fixed[i]) : varying[i]; }
  // A fixed non-finite point never contributes. Varying points must be proven
  // finite in path_of: dropping one on a range could lose it at some instants.
  bool missing(std::size_t k) const {
    return varying.empty() && (!std::isfinite(fixed[2 * k]) || !std::isfinite(fixed[2 * k + 1]));
  }
};

/// The sum of a LinearPath (linear_path.h) over intervals of its values: the evaluator's own points where every value is
/// one number, else each rounded sum enclosed (a product or a sum of doubles lies within one step of the exact one).
std::vector<Interval> linear_enclosure(const LinearMatrix& sum, std::span<const Interval> values) {
  const std::size_t rows = sum.rows;
  std::vector<Interval> out(2 * rows, Interval::point(0));
  if (std::all_of(values.begin(), values.end(), [](const Interval& v) { return v.is_point() && !v.may_be_nan; })) {
    std::vector<double> at, points(2 * rows);
    for (const Interval& v : values) at.push_back(v.lo);
    linear_sum(sum.terms, at, rows, points);
    for (std::size_t i = 0; i < points.size(); ++i) out[i] = Interval::point(points[i]);
    return out;
  }
  constexpr double inf = std::numeric_limits<double>::infinity();
  const auto down = [](double v) { return std::nextafter(v, -inf); };
  const auto up = [](double v) { return std::nextafter(v, inf); };
  const Interval* v = values.data();
  for (const LinearColumns& t : sum.terms)
    for (std::uint32_t k = 0; k < t.columns; ++k, v += 2)
      for (std::size_t c = 0; c < 2; ++c) {
        if (v[c].is_point() && v[c].lo == 0 && !v[c].may_be_nan) continue;
        for (std::size_t i = 0; i < rows; ++i) {
          const double m = t.wide ? t.wide[k * rows + i] : double(t.narrow[k * rows + i]);
          const double a = m * v[c].lo, b = m * v[c].hi;
          Interval& o = out[2 * i + c];
          o.lo = down(o.lo + down(std::min(a, b)));
          o.hi = up(o.hi + up(std::max(a, b)));
          o.may_be_nan = o.may_be_nan || v[c].may_be_nan;
          o.may_jump = o.may_jump || v[c].may_jump;
        }
      }
  return out;
}

// ------------------------------------------------------------------ turns

/// So much further each way, and no further than a unit quaternion's component goes.
Interval of_unit(double lo, double hi, bool jumps, bool nan = false) {
  Interval out = Interval::of(std::max(lo - 0x1p-48, -1.0), std::min(hi + 0x1p-48, 1.0));
  out.may_jump = jumps, out.may_be_nan = nan;
  return out;
}

/// unit_quaternion over intervals. Where the four may all be 0 at once every turn is possible.
Vec4i unit(const Vec4i& q) {
  Vec4 at{};
  bool one = true, jumps = false, nan = false;
  double least = 0, most = 0;
  for (std::size_t j = 0; j < 4; ++j) {
    one = one && q[j].is_point() && !q[j].may_be_nan;
    at[j] = q[j].lo, jumps = jumps || q[j].may_jump, nan = nan || q[j].may_be_nan || q[j].empty();
    const double a = std::abs(q[j].lo), b = std::abs(q[j].hi), near = q[j].lo <= 0 && q[j].hi >= 0 ? 0 : std::min(a, b);
    least += near * near, most += std::max(a, b) * std::max(a, b);
  }
  Vec4i out;
  if (one) {
    out = points(unit_quaternion(at));
    for (Interval& v : out) v.may_jump = jumps;
    return out;
  }
  least = std::sqrt(least) * (1 - 0x1p-48), most = std::sqrt(most) * (1 + 0x1p-48);
  for (std::size_t j = 0; j < 4; ++j) {
    if (nan || !(least > 0) || !std::isfinite(most)) out[j] = of_unit(-1, 1, true, false);  // a NaN's is the identity
    else out[j] = of_unit(q[j].lo / (q[j].lo < 0 ? least : most), q[j].hi / (q[j].hi < 0 ? most : least), jumps);
  }
  return out;
}

/// tween_value's turn from one quaternion to another, at length 1, over the progress `r`.
Vec4i turned(const Vec4& from, const Vec4& to, const Interval& r) {
  const Vec4 a = unit_quaternion(from);
  Vec4 b = unit_quaternion(to);
  double d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
  if (d < 0) {
    for (double& v : b) v = -v;
    d = -d;
  }
  if (a == b) return points(a);  // to rounding: what a thing that isn't turned by its tween shows
  Vec4i out;
  if (d < 0.9995) {
    // On the arc each component is a cosine: a cos x + e sin x, with x the way gone and e at a right angle to a.
    const double theta = std::acos(d), s = std::sin(theta);
    const Interval way = mul(r, Interval::point(theta));
    for (std::size_t j = 0; j < 4; ++j) {
      const double e = (b[j] - a[j] * d) / s;
      const Interval v = mul(trig(sub(way, Interval::point(std::atan2(e, a[j]))), false), Interval::point(std::hypot(a[j], e)));
      out[j] = finite(v) ? of_unit(v.lo - 0x1p-46, v.hi + 0x1p-46, v.may_jump) : of_unit(-1, 1, true, v.may_be_nan);
    }
    return out;
  }
  // Of a chord: its length squared is 1 - 2 r (1 - r) (1 - d).
  const Interval off = mul(mul(r, sub(Interval::point(1), r)), Interval::point(2 * (1 - std::min(d, 1.0))));
  const double least = std::sqrt(std::max(0.0, 1 - off.hi)), most = std::sqrt(1 - off.lo);
  for (std::size_t j = 0; j < 4; ++j) {
    const Interval v = add(Interval::point(a[j]), mul(r, sub(Interval::point(b[j]), Interval::point(a[j]))));
    if (!finite(v) || !(least > 0) || !std::isfinite(most)) out[j] = of_unit(-1, 1, true, v.may_be_nan);
    else out[j] = of_unit(v.lo / (v.lo < 0 ? least : most), v.hi / (v.hi < 0 ? most : least), v.may_jump);
  }
  return out;
}

/// compose_rotations over intervals, both of length 1.
Vec4i composed(const Vec4i& p, const Vec4i& q) {
  if (std::ranges::all_of(q, [](const Interval& v) { return v.is_point() && !v.may_be_nan; }) && q[0].lo == 0 && q[1].lo == 0 && q[2].lo == 0 && std::abs(q[3].lo) == 1) return p;
  const auto sum = [&](std::array<std::pair<int, int>, 4> of, std::array<bool, 4> less) {
    Interval v = Interval::point(0);
    for (std::size_t k = 0; k < 4; ++k) {
      const Interval m = mul(p[std::size_t(of[k].first)], q[std::size_t(of[k].second)]);
      v = less[k] ? sub(v, m) : add(v, m);
    }
    return of_unit(v.lo, v.hi, v.may_jump, v.may_be_nan);
  };
  return {sum({{{3, 0}, {0, 3}, {1, 2}, {2, 1}}}, {false, false, false, true}), sum({{{3, 1}, {0, 2}, {1, 3}, {2, 0}}}, {false, true, false, false}),
          sum({{{3, 2}, {0, 1}, {1, 0}, {2, 3}}}, {false, false, true, false}), sum({{{3, 3}, {0, 0}, {1, 1}, {2, 2}}}, {false, true, true, true})};
}

/// sample_baked over the clip's Flicks [a, b]: of each piece the hull of its Bezier points, or the values at its ends where they are one.
void spring_over(const S::BakedTrackData& data, std::int64_t a, std::int64_t b, std::span<Interval> out) {
  const std::size_t dims = data.dims();
  const auto* values = data.values();
  const auto* slopes = data.derivatives();
  const std::int64_t last = std::int64_t(values->size() / dims) - 1, step = data.step();
  const std::int64_t i0 = std::clamp<std::int64_t>(a / step, 0, last), i1 = std::clamp<std::int64_t>((b + step - 1) / step, i0, last);
  const double third = FrameGrid::seconds(step) / 3;
  for (std::size_t j = 0; j < dims; ++j) {
    double lo = values->Get(std::size_t(i0) * dims + j), hi = lo;
    for (std::int64_t i = i0; i < i1; ++i) {
      const std::size_t k = std::size_t(i) * dims + j;
      const double from = values->Get(k), to = values->Get(k + dims);
      for (const double v : {from, from + third * slopes->Get(k), to - third * slopes->Get(k + dims), to}) lo = std::min(lo, v), hi = std::max(hi, v);
    }
    const double off = i0 == i1 ? 0 : 0x1p-48 * std::max(std::abs(lo), std::abs(hi));
    out[j] = Interval::of(lo - off, hi + off);
    if (!std::isfinite(lo) || !std::isfinite(hi)) out[j] = Interval::of(-kInf, kInf), out[j].may_be_nan = true;
  }
}

/// sample_step over the clip's Flicks [a, b].
void steps_over(const S::BakedTrackData& data, S::PropertyId id, bool copies, std::int64_t a, std::int64_t b, std::span<Interval> out) {
  const std::int64_t step = data.step();
  const std::size_t dims = data.dims();
  std::array<double, 4> before{}, now{};
  const auto at = [&](std::int64_t local, std::array<double, 4>& to) { sample_step(data, id, local, std::span<double>(to.data(), dims), copies); };
  at(a, before);
  for (std::size_t j = 0; j < dims; ++j) out[j] = Interval::point(before[j]);
  const bool mixed = !copies && !(property_info(id) && property_info(id)->discrete);
  const auto jumps = [&](std::int64_t i) {
    const auto* all = data.jumps();
    return all && i >= data.first() && std::binary_search(all->begin(), all->end(), std::uint32_t(i - data.first()));
  };
  // The instants at which another sample is reached, and the end.
  for (std::int64_t t = a; t < b;) {
    const std::int64_t i = t / step, next = std::min((i + 1) * step, b);
    at(next, now);
    const bool goes = mixed && !jumps(i);
    Vec4i way{};
    if (goes && id == S::PropertyId::Rotation && before != now) way = turned(before, now, Interval::of(0, 1));
    for (std::size_t j = 0; j < dims; ++j) {
      Interval v = Interval::point(now[j]);
      if (goes && id == S::PropertyId::Rotation && before != now) v = way[j];
      if (goes && before[j] != now[j]) {
        const double off = 0x1p-48 * std::max(std::abs(before[j]), std::abs(now[j]));
        v = hull(v, Interval::of(std::min(before[j], now[j]) - off, std::max(before[j], now[j]) + off));
      }
      if (std::isnan(now[j]) || std::isnan(before[j])) v = Interval::of(-kInf, kInf), v.may_be_nan = true;
      out[j] = goes ? hull(out[j], v) : joined(out[j], v);
    }
    before = now, t = next;
  }
}

/// Where a node's points come from, for a box read and a footprint.
enum class Geo : std::uint8_t {
  None,      // no geometry: a group, container, tracker, camera or light; a typeset node drawn by glyphs
  Resource,  // path data of the package: a Path2D's PathResource, a Text's or Equation's outlines
  Expr,      // an ExprPath: fixed points, or the program of their x, y outputs; a LinearPath: fixed points, or the
             // program of its values, whose sum they are
  Sampled,   // a SampledCurve: the polyline of its SampledFunction resource
  Curve,     // a ParametricCurve of its parameter alone: its footprint from chords sampled here
  Lattice,   // a LatticeLines path (C3 V7): its constant read path (level 0's lines) for a box read; a
             // footprint only where the drawn lines are those (no view group marked, not follows_view)
  Refused,   // geometry this file does not enclose: `refusal` says why
};

/// Where one drawing's points come from: a node's own, or an alternate's of a PathSwitch.
struct Drawing {
  Geo geo = Geo::None;
  const ir::DiagnosticCode* refusal_code = nullptr;
  std::string refusal;
  std::span<const std::uint8_t> verbs;  // Resource and Expr: the package's; Sampled and Lattice: polyline's
  std::span<const double> points;
  double widest = 1;  // how much wider than its width a stroke of the resource gets (path_ops.h widest)
  std::unique_ptr<const LinearPathPrep> linear;  // Expr of a LinearPath: `expr`'s outputs are its values, and it their sum
  std::unique_ptr<Source> expr;  // Expr: the varying points' program and reads (no four-component limit)
  std::int32_t captured = -1;  // Expr: the alternate whose captured outline it is, with no bake: the evaluator makes it
  EvaluatedPath polyline;  // Sampled; Lattice: the read path; Expr: fixed coordinates
  bool lattice_moves = false;  // Lattice: its drawn lines depend on the view (a marked view group, follows_view)
  std::shared_ptr<const Program> curve;  // Curve: x, y of Param 0 over [t_min, t_max]
  const S::ParametricCurve* curve_source = nullptr;
  bool ops = false;  // a trim or dash is declared: a box read takes what apply_path_ops leaves
  bool has_points() const { return expr || points.size() >= 2; }
};

struct NodeInfo : Drawing {
  std::int32_t parent = -1;
  std::vector<std::uint32_t> children;
  S::NodeKind kind = S::NodeKind::NONE;
  S::Part part = S::Part::Content;
  S::Embedding embedding = S::Embedding::Screen;  // resolved
  std::string name;
  std::array<Source, kPropertyCount> base{};
  std::array<std::int32_t, kPropertyCount> track{};
  std::vector<std::pair<std::int64_t, std::array<double, 2>>> poses;  // by frame
  /// LayoutTravel rows, by start, disjoint in [start, until) (frames): the origin over
  /// a travel is from + (to - from) * rate(p), p = (t - t(start)) / (t(end) - t(start)).
  struct Travel {
    std::int64_t start = 0, end = 0, until = 0;  // frames
    std::array<double, 2> from{}, to{};
    std::shared_ptr<const Program> rate;  // null: linear
  };
  std::vector<Travel> travels;
  std::vector<Drawing> alternates;  // a PathSwitch's: its Choice k draws alternates[k - 1], and it has no points of its own
  std::uint32_t choices = 1;  // a Glyph's: its own item, its alternates and its outlines (Choice k < choices draws one)
};

struct ReadInfo {
  std::uint32_t node = 0;
  S::ReadChannel channel = S::ReadChannel::Property;
  S::PropertyId property = S::PropertyId::Translation;
  std::uint32_t component = 0;
  bool captured = false;
  std::uint32_t frame = kWorldFrame;  // Read.frame: the world, or the node or an ancestor answers are composed below
  std::uint32_t drawing = kAnyDrawing;  // Read.drawing: the box of one drawing alone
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
    case S::ReadChannel::Seen: return "place before the camera";
    case S::ReadChannel::PlaceIn: return "place in another node's space";
    case S::ReadChannel::RigNumber: return "number of a rig";
  }
  return "unknown channel";
}

/// What is cached per (node, range): with a trial origin, what depends on the node
/// on trial is kept apart (RangeEvaluator::Impl::Trial).
struct Answers {
  std::map<std::tuple<std::uint32_t, std::uint32_t, std::int64_t, std::int64_t>, Vec4i> props;
  std::map<RangeKey, Mat4i> locals;
  // A world transform and a box, keyed by the frame their composition stops at (kWorldFrame for
  // the root, or the view group): (node, stop, range) and (node, anchors, stop, range).
  std::map<std::tuple<std::uint32_t, std::uint32_t, std::int64_t, std::int64_t>, Mat4i> worlds;
  std::map<std::tuple<std::uint32_t, bool, std::uint32_t, std::int64_t, std::int64_t>, SweptBox> boxes;
  void clear() {
    props.clear();
    locals.clear();
    worlds.clear();
    boxes.clear();
  }
};

}  // namespace

struct RangeEvaluator::Impl {
  using NodeInfoTravel = NodeInfo::Travel;
  const ir::Container* container = nullptr;
  const S::ScenePackage* pkg = nullptr;
  const S::Composition* comp = nullptr;
  FrameGrid grid{1, 1};
  Graph graph;
  std::vector<NodeFacts> facts;    // validate()'s
  std::vector<NodeInfo> nodes;
  std::vector<std::vector<std::uint32_t>> children;
  std::vector<std::vector<std::uint32_t>> content;  // without clips and masks (package.fbs Part), which no box counts
  std::vector<TrackInfo> tracks;
  std::vector<ReadInfo> reads;
  ReadGraph steps;
  std::optional<NodeReach> reach;
  double curve_tolerance = 0;  // the evaluator's, in frame units (run_geometry)
  // The 2D camera's view group (Composition.view_group), or kWorldFrame; `in_view` marks the
  // nodes strictly below it, whose box and footprint are answered in its coordinates (frame_of).
  std::uint32_t view_group = kWorldFrame;
  std::vector<char> in_view;
  // Why a stroke's reach in the view group's coordinates is not StrokeWidth times the StrokeScale
  // below the group (view_group_stroke_problem), or empty where it is.
  std::string stroke_problem;

  // Point evaluation, made once, when first needed, on the creation package; each node in
  // `placed` (those place() placed, once each) then takes its rows in `nodes`: at the
  // evaluator's making for those placed before it, at place() after.
  std::vector<std::uint32_t> placed;
  bool verified_full = false;  // the creation package's bytes were verified in full
  void lay_out(std::uint32_t node) const;  // gives `scene` the node's rows
  // What place() leaves cached: the answers of nodes the placed node's origin cannot
  // change (no value of theirs reaches it, no box of theirs holds one that does).
  void forget(std::uint32_t node) const;
  mutable std::optional<SceneEvaluator> scene;
  mutable bool scene_tried = false;
  mutable std::vector<ir::Diagnostic> scene_failure;
  // A trimmed path's points from the evaluator, kept per (node, range start): the node's
  // trim as the scene holds it and its path, not the scene. One evaluated frame is kept
  // (the last), so a stage pass asking many nodes at one start evaluates it once.
  struct Trimmed {
    std::array<double, 3> trim{};  // TrimStart, TrimEnd, DashOffset in the scene
    NodeGeometry::Kind kind = NodeGeometry::Kind::None;
    std::shared_ptr<const EvaluatedPath> path;
  };
  mutable std::map<std::pair<std::uint32_t, std::int64_t>, Trimmed> trimmed_paths;
  mutable std::optional<std::pair<std::int64_t, EvaluatedScene>> last_state;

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

  // Answers, by (node, range); place() forgets those of the nodes it may change.
  mutable Answers plain, tried;
  mutable std::map<std::pair<std::uint32_t, std::uint32_t>, Vec4> starts, ends;
  mutable std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<double>> captures;
  mutable std::map<RangeKey, std::vector<FootprintBox>> footprints;
  mutable std::map<std::pair<const Drawing*, int>, std::shared_ptr<const EvaluatedPath>> curve_samples;
  mutable std::set<std::tuple<int, std::uint32_t, std::uint32_t, std::int64_t, std::int64_t>> busy;
  mutable std::set<std::tuple<int, std::uint32_t, std::uint32_t, std::int64_t, std::int64_t, std::int64_t>> checked;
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
  /// The frame `node`'s box and footprint are answered in: the view group for a node strictly
  /// below it, else the world (kWorldFrame).
  std::uint32_t frame_of(std::uint32_t node) const {
    return !in_view.empty() && in_view[node] ? view_group : kWorldFrame;
  }
  bool invalid(ir::Diagnostics& d, std::int64_t node, const std::string& what) const {
    return refuse(d, ir::code("PACKAGE_INVALID"), node, (node >= 0 ? name(std::uint32_t(node)) + ": " : "") + what);
  }
  // ---------------------------------------------------------------- creation

  bool prepare(ir::Diagnostics& d);
  bool make_source(S::Value type, const void* v, std::uint32_t components, std::uint32_t params, Source& out,
                   const std::string& what, std::uint32_t node, ir::Diagnostics& d);
  std::shared_ptr<const Program> compile(std::span<const std::uint32_t> outputs, std::uint32_t params,
                                         const std::string& what, std::uint32_t node, ir::Diagnostics& d) {
    std::string error;
    auto p = Program::compile(graph, outputs, params, error);
    if (!p) {
      invalid(d, node, what + ": " + error);
      return nullptr;
    }
    return std::make_shared<const Program>(std::move(*p));
  }
  void reached(std::span<const std::uint32_t> outputs, std::vector<std::uint32_t>& live,
               std::vector<std::uint32_t>& captured) const {
    for (std::uint32_t r : reads_of(graph, outputs)) (reads[r].captured ? captured : live).push_back(r);
  }
  /// A travel row checked and prepared: frames in order and in range, from and to
  /// finite, its rate a program of progress alone.
  bool travel(std::uint32_t node, std::int64_t start, std::int64_t end, std::int64_t until, const S::Vec2* from,
              const S::Vec2* to, std::uint32_t rate, NodeInfo::Travel& out, ir::Diagnostics& d) const;
  void geometry(std::uint32_t i, const TypesetIndex& typeset, const std::set<std::uint32_t>& warped,
                const std::set<std::uint32_t>& trim_tracked, const std::set<std::int32_t>& glyph_parents);
  /// A drawing's points from path data of the package, verified as the evaluator verifies it.
  void path_data(Drawing& p, const S::ResourceRef* ref, const char* what) const;
  /// Node `i`'s drawing `p` from a path source (package.fbs PathSource): the node's own, or its alternate `alternate`.
  void path_source(std::uint32_t i, std::int32_t alternate, S::PathSource type, const void* source, Drawing& p) const;

  // ---------------------------------------------------------------- point evaluation

  const SceneEvaluator* evaluator(ir::Diagnostics& d) const;
  /// The frame the scene evaluator shows at `t` (its state 3).
  const EvaluatedScene* state(std::int64_t t, ir::Diagnostics& d) const;
  /// Whether no Spring without its bake reaches `targets` (bakes_available):
  /// else BAKE_INPUT_UNAVAILABLE, the evaluator's chain to it and ours.
  bool baked_nodes(std::vector<std::uint32_t> targets, ir::Diagnostics& d) const;
  /// The scene evaluator's refusals in `why`, each with this answer's chain added: one
  /// message per cause, never a second of this file's beside it.
  void forward(const ir::Diagnostics& why, ir::Diagnostics& d) const;
  /// The evaluator's value of a memo (SceneEvaluator::clip_memo), the one call of it.
  std::optional<std::vector<double>> memo(Memo::Kind kind, std::uint32_t k, std::uint32_t c,
                                          ir::Diagnostics& d) const;
  /// An instant's state a value is read in (captures.h): `which` 0 the frame, 1 the
  /// left limit, 2 the steps applied; `self` the reading clip, left out (self_of), or -1.
  struct At {
    std::int64_t t = 0;
    std::int64_t which = 0;
    std::int64_t self = -1;
  };
  static std::int64_t self_of(std::uint32_t k, std::uint32_t c) { return (std::int64_t(k) << 32) | c; }
  /// Whether what a value read in that state depends on is what a range over it would
  /// enclose, with the same refusals: the clips selected there (a Spring, a warp, a
  /// tie), the geometry and transforms a box or world read reaches.
  /// Values are not compared: at an instant they are the evaluator's.
  bool instant_read(std::uint32_t r, const At& at, ir::Diagnostics& d) const;
  bool instant_property(std::uint32_t node, S::PropertyId id, const At& at, ir::Diagnostics& d) const;
  bool instant_source(const Source& s, std::uint32_t node, const std::string& what, const At& at,
                      ir::Diagnostics& d) const;
  bool instant_clip(std::uint32_t k, std::uint32_t c, const At& at, ir::Diagnostics& d) const;
  /// What `node`'s transform in frame `stop` (the world, kWorldFrame, or an ancestor) is made
  /// of at that instant: the nodes from it up to below `stop`.
  bool instant_world(std::uint32_t node, const At& at, std::uint32_t stop, ir::Diagnostics& d) const;
  bool instant_box(std::uint32_t node, const At& at, std::uint32_t stop, ir::Diagnostics& d) const;
  /// The same of one drawing of node `m`; `ops`: what its trim and dash leave of it.
  bool instant_drawing(std::uint32_t m, const Drawing& n, bool ops, const At& at, std::uint32_t stop, ir::Diagnostics& d) const;
  /// Under a trial origin, whether reads `rs` (a value a clip takes once) may depend
  /// on it: refused by name, since no scene holds a trial.
  bool trial_free(std::span<const std::uint32_t> rs, std::uint32_t reader, ir::Diagnostics& d) const;
  /// A clip's start, captures and held end, the evaluator's own (memo()), each after
  /// what it is computed from has been checked.
  std::optional<Vec4> start_point(std::uint32_t k, std::uint32_t c, ir::Diagnostics& d) const;
  std::optional<Vec4> end_point(std::uint32_t k, std::uint32_t c, ir::Diagnostics& d) const;
  std::optional<std::vector<double>> captures_point(std::uint32_t k, std::uint32_t c, ir::Diagnostics& d) const;
  bool kind_enclosed(std::uint32_t k, std::uint32_t c, ir::Diagnostics& d) const;

  // ---------------------------------------------------------------- ranges

  std::optional<Vec4i> property(std::uint32_t node, S::PropertyId id, std::int64_t a, std::int64_t b,
                                ir::Diagnostics& d) const;
  std::optional<Vec4i> generic(std::uint32_t node, S::PropertyId id, std::int64_t a, std::int64_t b,
                               ir::Diagnostics& d) const;
  bool evaluate_source(const Source& s, std::span<Interval> out, std::uint32_t node, const std::string& what,
                       std::int64_t a, std::int64_t b, ir::Diagnostics& d) const;
  std::optional<Vec4i> source(const Source& s, std::uint32_t components, std::uint32_t node, const std::string& what,
                              std::int64_t a, std::int64_t b, ir::Diagnostics& d) const;
  std::optional<Vec4i> clip(std::uint32_t k, std::uint32_t c, std::int64_t a, std::int64_t b,
                            ir::Diagnostics& d) const;
  bool live_reads(std::span<const std::uint32_t> live, std::int64_t a, std::int64_t b, std::vector<Interval>& out,
                  ir::Diagnostics& d) const;
  std::optional<Interval> read_range(std::uint32_t r, std::int64_t a, std::int64_t b, ir::Diagnostics& d) const;
  std::optional<std::array<Interval, 2>> origin(std::uint32_t node, std::int64_t a, std::int64_t b) const;
  /// A travel's origin over [a, b) within its span (NodePrep::Travel::at, through the
  /// operation table's rules).
  std::array<Interval, 2> travel_origin(const NodeInfo::Travel& tr, std::int64_t a, std::int64_t b) const;
  std::optional<Mat4i> authored(std::uint32_t node, std::int64_t a, std::int64_t b, ir::Diagnostics& d) const;
  /// Nothing of its own places it differently at one instant and at another.
  bool stands(std::uint32_t node) const;
  std::optional<Mat4i> local(std::uint32_t node, std::int64_t a, std::int64_t b, ir::Diagnostics& d) const;
  /// `node`'s transform in the coordinates of `stop` (kWorldFrame: the world; else an ancestor
  /// or itself): the locals strictly below `stop` composed top-down, as scene.cpp's relative()
  /// composes them, so that the world's is world() bit for bit and the identity for node = stop.
  std::optional<Mat4i> world(std::uint32_t node, std::uint32_t stop, std::int64_t a, std::int64_t b,
                             ir::Diagnostics& d) const;
  /// The points of node `node`'s drawing `n` over [a, b), over all of which the node draws it.
  bool path_of(std::uint32_t node, const Drawing& n, std::int64_t a, std::int64_t b, bool trimmed, RangePath& out,
               ir::Diagnostics& d) const;
  /// A captured outline's matrix without its bake, the evaluator's own (outline_capture.h).
  const LinearMatrix* outline(std::uint32_t node, const Drawing& n, ir::Diagnostics& d) const;
  /// The instants in (a, b) at which a node of `sub` may turn to another of its drawings, after a and before b.
  std::vector<std::int64_t> turns(std::span<const std::uint32_t> sub, std::int64_t a, std::int64_t b) const;
  /// What a node draws over [a, b), a stretch without a turn: its own drawing, the alternate its Choice picks, or null.
  std::optional<const Drawing*> drawing(std::uint32_t node, std::int64_t a, std::int64_t b, ir::Diagnostics& d) const;
  /// The box of `node`'s subtree in the coordinates of `stop` (world()'s).
  std::optional<SweptBox> box(std::uint32_t node, std::int64_t a, std::int64_t b, bool anchors, std::uint32_t stop,
                              ir::Diagnostics& d) const;
  using Drawn = std::pair<std::uint32_t, const Drawing*>;  // a node, and the drawing of it
  std::optional<SweptBox> box_of(std::span<const Drawn> drawn, std::int64_t a, std::int64_t b, bool anchors, bool trimmed,
                                 std::uint32_t stop, ir::Diagnostics& d) const;
  /// The drawing a box read names alone (Read.drawing), or null with a refusal.
  const Drawing* one_drawing(const ReadInfo& e, ir::Diagnostics& d) const;
  /// The trial's dependence (Trial::value, Trial::box) for a node on trial, made once.
  void begin_trial(std::uint32_t node, const std::array<Interval, 2>& origin) const;
  /// The nodes whose values (first) and boxes (second) may depend on `node`'s origin.
  std::pair<std::vector<char>, std::vector<char>> reach_sets(std::uint32_t node) const;
  /// reach_sets, made once per node and kept for its trials.
  const std::pair<std::vector<char>, std::vector<char>>& reach_of(std::uint32_t node) const;
  /// Whether `origin` may stand in for `node`'s own (finite; no Glyph), else refused.
  bool trial_ok(std::uint32_t node, const std::array<Interval, 2>& origin, ir::Diagnostics& d) const {
    if (!finite(origin[0]) || !finite(origin[1]))
      return unsupported(d, node, "the origin given in place of its own is not finite");
    if (nodes[node].kind == S::NodeKind::Glyph)
      return unsupported(d, node, "a Glyph is placed by its typeset item, not by a layout origin");
    return true;
  }
  /// A trial for one answer (box() or visible() with an origin), ended with it.
  struct TrialScope {
    const Impl& e;
    TrialScope(const Impl& impl, std::uint32_t node, const std::array<Interval, 2>& origin) : e(impl) {
      e.begin_trial(node, origin);
    }
    ~TrialScope() {
      e.trial.reset();
      e.tried.clear();
      e.trial_free_ends.clear();
    }
  };
  std::optional<std::vector<FootprintBox>> footprint(std::uint32_t node, std::int64_t a, std::int64_t b,
                                                     ir::Diagnostics& d) const;
  /// A product down the tree as scene.cpp's paint step forms it (opacity, stroke_scale): the
  /// parent's times the node's own `id`, top-down from the node strictly below `stop` (the
  /// root's for kWorldFrame), each product through the table's rule. `memo` holds each node's
  /// product over [a, b), for one property, one range and one stop.
  std::optional<Interval> inherited(std::uint32_t node, S::PropertyId id, std::int64_t a, std::int64_t b,
                                    std::uint32_t stop, std::map<std::uint32_t, Interval>& memo,
                                    ir::Diagnostics& d) const;
  /// The width `node`'s stroke is drawn at over [a, b), in the units of frame `stop`, the one
  /// value its stroke test and its reach are asked of: StrokeWidth times the StrokeScale
  /// inherited from below `stop` (`scales`, inherited()'s memo). In the world (kWorldFrame) it
  /// is the snapshot's (frame_snapshot.cpp stroke_width), enclosing both that f64 product and
  /// its f32 narrowing, which the snapshot writes. Below the view group it is that product
  /// with no narrowing: the group's own factor, which view_group_stroke_problem holds to its
  /// magnification by structure, cancels against the group's scale (footprint states the
  /// bound). Every use of a drawn stroke's width here takes it from this.
  std::optional<Interval> drawn_stroke_width(std::uint32_t node, std::int64_t a, std::int64_t b, std::uint32_t stop,
                                             std::map<std::uint32_t, Interval>& scales, ir::Diagnostics& d) const;
  /// Why the stroke a node below the view group draws is not, in the group's coordinates,
  /// StrokeWidth times the StrokeScale strictly below the group; empty where it is. Read from
  /// the package's structure alone, never from values (prepare() calls it once).
  std::string view_group_stroke_problem() const;
  /// A function curve's chords for a footprint under world transform `w` (over the
  /// range), and the slack (frame units) a drawn point may lie from them.
  struct Chords {
    std::shared_ptr<const EvaluatedPath> path;
    double slack = 0;
  };
  std::optional<Chords> curve_chords(std::uint32_t node, const Drawing& n, const Mat4i& w, ir::Diagnostics& d) const;
  /// A read-free clip's end (no live reads, no captures), end_value_of restated in f64
  /// through the same point kernels: the evaluator's value bit for bit; nothing for NaN.
  std::optional<Vec4> own_end(std::uint32_t k, std::uint32_t c, const Vec4& start) const;
  std::optional<Presence> visible(std::uint32_t node, std::int64_t a, std::int64_t b, ir::Diagnostics& d) const;
  /// The track's clip boundaries strictly inside (a, b), appended in order: a binary
  /// search of its sorted bounds, so that cutting a range costs what it holds.
  void cut_between(const TrackInfo& tr, std::int64_t a, std::int64_t b, std::vector<std::int64_t>& out) const {
    const auto lo = std::upper_bound(tr.bounds.begin(), tr.bounds.end(), a);
    const auto hi = std::lower_bound(lo, tr.bounds.end(), b);
    work.boundaries += std::uint64_t(hi - lo);
    out.insert(out.end(), lo, hi);
  }
  bool range_ok(std::uint32_t node, std::int64_t t0, std::int64_t t1, ir::Diagnostics& d) const {
    if (node >= nodes.size()) return invalid(d, -1, "node " + std::to_string(node) + " is out of range");
    if (!(t0 < t1))
      return unsupported(d, node, "the range [" + std::to_string(t0) + ", " + std::to_string(t1) + ") is empty");
    return true;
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
      reached(outputs, out.live, out.captured);
      bool varies = false;  // Preparer::varies: Time or a read, from the graph's own facts
      for (std::uint32_t x : outputs) {
        varies = varies || facts[x].has_time || facts[x].has_read;
      }
      if (varies)
        out.v.program = std::move(program);
      else  // evaluated once, as the evaluator does
        program->evaluate(Point{0.0, {}, {}}, std::span<double>(out.v.values.data(), components));
      return true;
    }
    case S::Value::FromCurrent:
    case S::Value::NONE:
      return invalid(d, node, what + ": not a constant or an expression");
  }
  return invalid(d, node, what + ": an unknown kind of value");
}

bool RangeEvaluator::Impl::travel(std::uint32_t node, std::int64_t start, std::int64_t end, std::int64_t until,
                                  const S::Vec2* from, const S::Vec2* to, std::uint32_t rate, NodeInfo::Travel& out,
                                  ir::Diagnostics& d) const {
  const std::string what = "a layout travel from frame " + std::to_string(start);
  if (from == nullptr || to == nullptr) return invalid(d, node, what + " has no from or to");
  if (!(start < until && until <= end) || !grid.frame_in_range(start) || !grid.frame_in_range(end))
    return invalid(d, node, what + ": its frames are out of order or out of range");
  std::int64_t length = 0;  // t(end) - t(start), the divisor of its progress (scene.cpp's check)
  if (__builtin_sub_overflow(grid.frame_start(end), grid.frame_start(start), &length))
    return invalid(d, node, what + ": its span does not fit in int64 Flicks");
  if (!std::isfinite(from->x()) || !std::isfinite(from->y()) || !std::isfinite(to->x()) || !std::isfinite(to->y()))
    return invalid(d, node, what + ": its from or to is not finite");
  out.start = start;
  out.end = end;
  out.until = until;
  out.from = {from->x(), from->y()};
  out.to = {to->x(), to->y()};
  if (rate != kNone) {
    if (rate >= graph.nodes.size()) return invalid(d, node, what + ": its rate is out of range");
    if (facts[rate].has_read)
      return invalid(d, node, what + ": its rate reads a node (a baked sink's reads nothing)");
    const std::uint32_t outputs[1] = {rate};
    std::string error;
    auto p = Program::compile(graph, outputs, 1, error);
    if (!p) return invalid(d, node, what + " rate: " + error);
    out.rate = std::make_shared<const Program>(std::move(*p));
  }
  return true;
}

void RangeEvaluator::Impl::path_data(Drawing& p, const S::ResourceRef* ref, const char* what) const {
  auto refused = [&](std::string why) {
    p.geo = Geo::Refused;
    p.refusal_code = &ir::code("PACKAGE_INVALID");
    p.refusal = std::string("its ") + what + " resource is " + why;
  };
  if (ref == nullptr || ref->index() >= container->resources.size()) return refused("missing or out of range");
  const auto bytes = container->resource(ref->index());
  flatbuffers::Verifier verifier(bytes.data(), bytes.size());
  if (!verifier.VerifyBuffer<S::PathData>(nullptr)) return refused("not PathData");
  const auto* data = flatbuffers::GetRoot<S::PathData>(bytes.data());
  p.geo = Geo::Resource;
  if (data->verbs()) p.verbs = {data->verbs()->data(), data->verbs()->size()};
  if (data->points()) p.points = {data->points()->data(), data->points()->size()};
  p.widest = widest(*data);
}

void RangeEvaluator::Impl::path_source(std::uint32_t i, std::int32_t alternate, S::PathSource type, const void* source,
                                       Drawing& p) const {
  auto refused = [&](const ir::DiagnosticCode& code, std::string why) {
    p.geo = Geo::Refused;
    p.refusal_code = &code;
    p.refusal = std::move(why);
  };
  switch (type) {
    case S::PathSource::PathResource:
      return path_data(p, static_cast<const S::PathResource*>(source)->data(), "path");
    case S::PathSource::SampledCurve: {
      // The polyline scene.cpp realizes (Preparer::geometry): sample k at
      // numpy.linspace's k * step + min (the last at max), y = f(x) or (x, y), a
      // non-finite sample lifting the pen. Restated, and held to the evaluator's
      // points by the differential test; the ask is a declared function.
      const S::ResourceRef* ref = static_cast<const S::SampledCurve*>(source)->data();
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
    case S::PathSource::ParametricCurve: {
      // Realized by the evaluator at a tolerance its transform sets (run_geometry):
      // its footprint is enclosed from chords sampled here, of a curve whose points
      // are fixed (x and y of its parameter alone); a box read of it is not.
      const S::ParametricCurve& c = *static_cast<const S::ParametricCurve*>(source);
      if (c.z() != kNone)
        return refused(ir::code("LAYOUT_UNSUPPORTED"), "a 3D curve (z set) is not Screen content");
      const std::uint32_t outputs[2] = {c.x(), c.y()};
      for (std::uint32_t x : outputs) {
        if (x >= graph.nodes.size())
          return refused(ir::code("PACKAGE_INVALID"), "its curve names an expression node out of range");
        if (facts[x].has_time)
          return refused(ir::code("LAYOUT_UNSUPPORTED"),
                         "a function curve that reads time: its chords move, and are not enclosed");
        if (facts[x].has_read)
          return refused(ir::code("LAYOUT_UNSUPPORTED"),
                         "a function curve that reads another node (a tracker): its chords move, and are not "
                         "enclosed");
      }
      if (!std::isfinite(c.t_min()) || !std::isfinite(c.t_max()))
        return refused(ir::code("PACKAGE_INVALID"), "its curve's parameter range is not finite");
      std::string error;
      auto program = Program::compile(graph, outputs, 1, error);
      if (!program) return refused(ir::code("PACKAGE_INVALID"), "its curve: " + error);
      p.curve = std::make_shared<const Program>(std::move(*program));
      p.curve_source = &c;
      p.geo = Geo::Curve;
      return;
    }
    case S::PathSource::ExprPath: {
      const auto& src = *static_cast<const S::ExprPath*>(source);
      if (auto why = expr_path_refusal(src, std::uint32_t(container->resources.size()),
                                       [&](std::uint32_t r) { return container->resource(r); });
          !why.empty())
        return refused(ir::code("PACKAGE_INVALID"), why);
      const auto bytes = container->resource(src.verbs()->index());
      if (const auto* v = flatbuffers::GetRoot<S::PathVerbs>(bytes.data())->verbs())
        p.verbs = {v->data(), v->size()};
      p.widest = widest(path_widths(bytes));
      p.geo = Geo::Expr;
      const auto* o = src.points() ? src.points()->outputs() : nullptr;
      if (!o || !o->size()) return;
      const std::span<const std::uint32_t> outputs(o->data(), o->size());
      std::string error;
      auto program = Program::compile(graph, outputs, 0, error);
      if (!program) return refused(ir::code("PACKAGE_INVALID"), "its ExprPath: " + error);
      Source xy;
      reached(outputs, xy.live, xy.captured);
      if (!xy.captured.empty()) return refused(ir::code("PACKAGE_INVALID"), "its ExprPath holds a captured read");
      if (!xy.live.empty() || expr_path_varies(facts, outputs)) {
        xy.v.program = std::make_shared<const Program>(std::move(*program));
        p.expr = std::make_unique<Source>(std::move(xy));
      } else {  // As in Preparer::source: realize once, at time zero.
        p.polyline.points.resize(outputs.size());
        program->evaluate(Point{0, {}, {}}, p.polyline.points);
        p.points = p.polyline.points;
        for (double x : p.points)
          if (!std::isfinite(x)) return refused(ir::code("LAYOUT_UNSUPPORTED"), "its ExprPath is not finite");
      }
      return;
    }
    case S::PathSource::LinearPath: {  // linear_path.h: as an ExprPath, whose points the sum gives
      const auto& src = *static_cast<const S::LinearPath*>(source);
      const auto bytes = [&](std::uint32_t r) { return container->resource(r); };
      const S::OutlineBake* bake = src.captured() && alternate >= 0 ? outline_bake(*pkg, i, std::uint32_t(alternate)) : nullptr;
      if (auto why = linear_path_refusal(src, bake, std::uint32_t(container->resources.size()), bytes); !why.empty())
        return refused(ir::code("PACKAGE_INVALID"), why);
      LinearPathPrep sum = prepare_linear_path(src, bake, bytes);
      const bool made = !src.captured() || bake;
      p.widest = sum.widest();
      if (made) {
        p.polyline.verbs = sum.verbs;
        p.verbs = p.polyline.verbs;
      } else {
        p.captured = alternate;
      }
      p.geo = Geo::Expr;
      if (made && !sum.rows) return;
      std::string error;
      auto program = Program::compile(graph, sum.values, 0, error);
      if (!program) return refused(ir::code("PACKAGE_INVALID"), "its LinearPath: " + error);
      Source v;
      reached(sum.values, v.live, v.captured);
      if (!v.captured.empty()) return refused(ir::code("PACKAGE_INVALID"), "its LinearPath holds a captured read");
      sum.program = std::make_shared<const Program>(std::move(*program));
      if (!made || !v.live.empty() || expr_path_varies(facts, sum.values)) {
        v.v.program = sum.program;
        p.expr = std::make_unique<Source>(std::move(v));
        p.linear = std::make_unique<const LinearPathPrep>(std::move(sum));
      } else {
        p.polyline.points = realize_linear_path(sum, 0, {})->points;
        p.points = p.polyline.points;
        for (double x : p.points)
          if (!std::isfinite(x)) return refused(ir::code("LAYOUT_UNSUPPORTED"), "its LinearPath is not finite");
      }
      return;
    }
    case S::PathSource::MappedPath: {  // mapped_path.h: fixed points alone
      const auto& src = *static_cast<const S::MappedPath*>(source);
      const auto bytes = [&](std::uint32_t r) { return container->resource(r); };
      if (auto why = mapped_path_refusal(src, std::uint32_t(container->resources.size()), bytes); !why.empty())
        return refused(ir::code("PACKAGE_INVALID"), why);
      MappedPathPrep m = prepare_mapped_path(src, bytes);
      Source v;
      reached(m.map, v.live, v.captured);
      if (!v.captured.empty()) return refused(ir::code("PACKAGE_INVALID"), "its MappedPath holds a captured read");
      std::string error;
      auto program = Program::compile(graph, m.map, m.columns.columns, error);
      if (!program) return refused(ir::code("PACKAGE_INVALID"), "its MappedPath: " + error);
      if (!m.keep.empty() || !v.live.empty() || expr_path_varies(facts, m.map))
        return refused(ir::code("LAYOUT_UNSUPPORTED"), "the points of a MappedPath that changes are not enclosed");
      m.program = std::make_shared<const Program>(std::move(*program));
      m.formula = std::make_shared<const RowFormula>(m.program);
      if (const auto* w = flatbuffers::GetRoot<S::PathVerbs>(bytes(src.verbs()->index()).data())->verbs())
        p.verbs = {w->data(), w->size()};
      p.geo = Geo::Expr;
      p.polyline.points = realize_mapped_path(m, 0, {})->points;
      p.points = p.polyline.points;
      for (double x : p.points)
        if (!std::isfinite(x)) return refused(ir::code("LAYOUT_UNSUPPORTED"), "its MappedPath is not finite");
      return;
    }
    case S::PathSource::PathSwitch:  // its alternates are drawings of their own (geometry())
      p.geo = Geo::None;
      return;
    case S::PathSource::LatticeLines: {  // its read path (lattice_lines.h), as a PathResource's points
      std::string why;
      const LatticeSpec spec = lattice_spec(*static_cast<const S::LatticeLines*>(source), why);
      if (!why.empty()) return refused(ir::code("PACKAGE_INVALID"), why);
      p.polyline = lattice_read_path(spec);
      p.geo = Geo::Lattice;
      p.verbs = p.polyline.verbs;
      p.points = p.polyline.points;
      p.lattice_moves = spec.follows_view || comp->view_group() != kWorldFrame;
      return;
    }
    case S::PathSource::StepTrail:  // C3 V7: its polyline is Baked.trails', written by a bake
      return refused(ir::code("BAKE_INPUT_UNAVAILABLE"),
                     "a StepTrail's polyline is the trail stage's output, which runs after layout");
    case S::PathSource::PathChoice:  // C3's redraw floor (package.fbs PathChoice)
      return refused(ir::code("LAYOUT_UNSUPPORTED"),
                     "a redraw slot (PathChoice) draws the alternate its Choice selects at each instant, a "
                     "StepClip's sample, which the bake stage makes after layout; its points are not enclosed");
    case S::PathSource::NONE:
      if (!comp->nodes()->Get(i)->kind_as_Path2D()->fill_paint()) return refused(ir::code("PACKAGE_INVALID"), "a Path2D with no source");
      p.geo = Geo::None;  // filled with a whole SoftPicture: no geometry
      return;
  }
  static_assert(S::PathSource::MAX == S::PathSource::MappedPath, "Impl::geometry: a new PathSource member");
  refused(ir::code("LAYOUT_UNSUPPORTED"), "a path source this file does not know");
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
  if (warped.count(i))
    return refused(ir::code("LAYOUT_UNSUPPORTED"), "a WarpClip moves its points, and a warp is not enclosed yet");
  switch (p.kind) {
    case S::NodeKind::Group:
    case S::NodeKind::FlexContainer:
    case S::NodeKind::GridContainer:
    case S::NodeKind::Tracker:
    case S::NodeKind::GradientStop:
    case S::NodeKind::StopList:
    case S::NodeKind::ColorScale:
    case S::NodeKind::LinearGradient:
    case S::NodeKind::RadialGradient:
    case S::NodeKind::SoftPicture:
    case S::NodeKind::ImagePaint:
    case S::NodeKind::Shader:
    case S::NodeKind::Inside:
    case S::NodeKind::ShaderValue:
    case S::NodeKind::FieldPaint:
    case S::NodeKind::FieldSet:
    case S::NodeKind::Form:
    case S::NodeKind::FormLamp:
    case S::NodeKind::FormPaint:
    case S::NodeKind::FormLight:
    case S::NodeKind::RestMesh:
    case S::NodeKind::Edge:
    case S::NodeKind::EdgePlace:
    case S::NodeKind::FrameFinish:
    case S::NodeKind::Table:
    case S::NodeKind::SampledField:
    case S::NodeKind::Wind:
    case S::NodeKind::Pin:
    case S::NodeKind::Vent:
    case S::NodeKind::Bake:
    case S::NodeKind::Footage:
    case S::NodeKind::Rig:
    case S::NodeKind::Camera:
    case S::NodeKind::Light:
    case S::NodeKind::Cutter:
    case S::NodeKind::Density:
    case S::NodeKind::Lines:
      p.geo = Geo::None;
      return;
    case S::NodeKind::Copies:
      return refused(ir::code("LAYOUT_UNSUPPORTED"), "it draws a copy for each row of a table, and where the rows move them is not enclosed "
                                                     "yet: keep clear of a shape that holds them all instead, such as the path they go along");
    case S::NodeKind::Path2D: {
      const S::Path2D& path = *n.kind_as_Path2D();
      // Match PathOpsPrep::any: a mode chooses how to cut, but alone makes no cut.
      bool trims = trim_tracked.count(i) != 0;
      if (const auto* props = n.properties())
        for (const S::Property* prop : *props)
          trims = trims || prop->id() == S::PropertyId::TrimStart || prop->id() == S::PropertyId::TrimEnd;
      p.ops = trims || path.dash() != nullptr;
      path_source(i, -1, path.source_type(), path.source(), p);
      if (const auto* s = path.source_as_PathSwitch(); s && s->alternates()) {
        p.alternates.resize(s->alternates()->size());
        for (std::uint32_t k = 0; k < p.alternates.size(); ++k) {
          const S::PathAlternate& alternate = *s->alternates()->Get(k);
          const S::PathLook* look = alternate.look();
          p.alternates[k].ops = trims || (look ? look->dash() : path.dash()) != nullptr;
          path_source(i, std::int32_t(k), alternate.source_type(), alternate.source(), p.alternates[k]);
        }
      }
      return;
    }
    case S::NodeKind::Text:
    case S::NodeKind::Equation: {
      if (glyph_parents.count(std::int32_t(i)) && declares_glyphs(typeset, i)) {
        p.geo = Geo::None;  // drawn by its Glyph children
        return;
      }
      const S::TypesetResult* t = typeset.of(i);
      if (t == nullptr) return refused(ir::code("PACKAGE_INVALID"), "no typeset result");
      return path_data(p, t->outlines(), "outline");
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
  {  // C3's redraw floor: what a slot may not be (validate.h); layout encloses none (geometry)
    const std::optional<PathPointsMemo> points = hashed_points_memo(*container);
    const PackageResources resources{[&](std::uint32_t r) { return container->resource(r); },
                                     std::uint32_t(container->resources.size()), points ? &*points : nullptr};
    if (!check_redraw_slots(*pkg, d, &resources)) return false;
  }
  const S::Rational* fps = pkg->frame_rate();
  if (fps == nullptr || fps->num() <= 0 || fps->den() <= 0 || fps->num() > (std::int64_t(1) << 20) ||
      fps->den() > (std::int64_t(1) << 20))
    return invalid(d, -1, "the frame rate is missing or out of range");
  grid = FrameGrid(fps->num(), fps->den());
  // Curves are drawn to 2^-16 of the frame's height in frame units, Manim's 8-unit
  // frame where none is set (scene.cpp's rule, restated: ask V1 to declare it).
  {
    const S::Vec2* fs = pkg->composition() ? pkg->composition()->frame_size() : nullptr;
    const double h = fs ? fs->y() : 0.0;
    curve_tolerance = (h > 0 && std::isfinite(h) ? h : 8.0) * 0x1p-16;
  }
  if (!grid.whole_flicks_per_frame()) return invalid(d, -1, "the frame rate does not give whole Flicks per frame");

  // Expressions, reads and their order, as the build's validation checked them; the
  // package's graph, each Sampled node's table bound from the package's resources
  // (those the container holds: the build's so far), as the scene evaluator binds
  // them.
  const PackageResources resources{[&](std::uint32_t r) { return container->resource(r); },
                                   std::uint32_t(container->resources.size())};
  if (!check_sampled_expressions(*pkg, resources.count, resources.bytes, d)) return false;
  graph = package_graph(*pkg, resources);
  std::string error;
  facts = validate(graph, error);
  if (facts.empty() && !graph.nodes.empty()) return invalid(d, -1, error);
  if (!facts_through_reads(*pkg, graph, facts, d)) return false;
  auto order = read_graph(*pkg, graph, d);
  if (!order) return false;
  steps = std::move(*order);
  reach = NodeReach::of(*pkg, d);
  if (!reach) return false;
  const std::uint32_t count = comp->nodes() ? comp->nodes()->size() : 0;
  if (const auto* rs = comp->reads())
    for (const S::Read* r : *rs) {
      if (r->node() >= count) return invalid(d, -1, "a read names a node out of range");
      reads.push_back({r->node(), r->channel(), r->property(), r->component(), r->captured(), r->frame(), r->drawing()});
    }

  // Nodes, parents first.
  nodes.resize(count);
  children.resize(count);
  std::set<std::uint32_t> warped, trim_tracked;
  std::set<std::int32_t> glyph_parents;
  if (const auto* trs = comp->tracks())
    for (const S::Track* tr : *trs) {
      if (tr->node() >= count) return invalid(d, -1, "a track names a node out of range");
      if (!tr->clips() || !tr->clips()->size()) continue;
      if (tr->property() == S::PropertyId::TrimStart || tr->property() == S::PropertyId::TrimEnd)
        trim_tracked.insert(tr->node());
      if (tr->property() == S::PropertyId::Geometry) warped.insert(tr->node());
    }
  for (std::uint32_t i = 0; i < count; ++i)
    if (comp->nodes()->Get(i)->kind_type() == S::NodeKind::Glyph) glyph_parents.insert(comp->nodes()->Get(i)->parent());
  const TypesetIndex typeset(*pkg);
  for (std::uint32_t i = 0; i < count; ++i) {
    const S::Node& n = *comp->nodes()->Get(i);
    NodeInfo& p = nodes[i];
    p.name = ir::named(n, i);
    p.parent = n.parent();
    if (p.parent < -1 || p.parent >= std::int32_t(i)) return invalid(d, i, "its parent does not precede it");
    if (p.parent >= 0) children[std::size_t(p.parent)].push_back(i);
    p.kind = n.kind_type();
    p.part = n.part();
    if (n.kind_as_Glyph()) p.choices = drawings_of(n);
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
  content = children;
  for (auto& below : content)
    std::erase_if(below, [&](std::uint32_t c) { return !takes_room(nodes[c].part); });
  // The view group (validation's check_view_group holds what it may name), and the nodes
  // strictly below it (parents precede children).
  view_group = comp->view_group();
  if (view_group != kWorldFrame) {
    if (view_group >= count) return invalid(d, -1, "Composition.view_group names a node out of range");
    in_view.assign(count, 0);
    for (std::uint32_t i = 0; i < count; ++i)
      if (const std::int32_t p = nodes[i].parent; p >= 0)
        in_view[i] = std::uint32_t(p) == view_group || in_view[std::size_t(p)];
  }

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
  // Travels (LayoutTravel), checked as the evaluator checks them.
  if (baked && baked->layout_travel())
    for (const S::LayoutTravel* row : *baked->layout_travel()) {
      if (row->node() >= count) return invalid(d, -1, "a layout travel names a node out of range");
      NodeInfo::Travel tr;
      if (!travel(row->node(), row->start(), row->end(), row->until(), row->from(), row->to(), row->rate(), tr, d))
        return false;
      nodes[row->node()].travels.push_back(std::move(tr));
    }
  for (std::uint32_t i = 0; i < count; ++i) {
    auto& travels = nodes[i].travels;
    std::stable_sort(travels.begin(), travels.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
    for (std::size_t k = 1; k < travels.size(); ++k)
      if (travels[k].start < travels[k - 1].until)
        return invalid(d, i, "two layout travels overlap at frame " + std::to_string(travels[k].start));
  }

  // Tracks, on the solved spans (Preparer::tracks).
  const std::size_t intervals = comp->timing() && comp->timing()->intervals() ? comp->timing()->intervals()->size() : 0;
  const std::size_t solved = baked && baked->solved() ? baked->solved()->size() : 0;
  if (solved != intervals) return invalid(d, -1, "the package was not built through the timing solve");
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::int32_t> resolved;
  if (baked && baked->resolved_from())
    for (const S::ResolvedFrom* r : *baked->resolved_from()) resolved[{r->track(), r->clip()}] = r->predecessor();
  std::map<std::pair<std::uint32_t, std::uint32_t>, const S::BakedTrackData*> bakes;  // none before the bake stage
  if (baked && baked->tracks())
    for (const S::BakedTrack* b : *baked->tracks()) {
      const S::ResourceRef* ref = b->data();
      if (ref == nullptr || ref->index() >= container->resources.size()) return invalid(d, -1, "a baked track's resource is missing or out of range");
      const auto bytes = container->resource(ref->index());
      flatbuffers::Verifier verifier(bytes.data(), bytes.size());
      const auto* data = verifier.VerifyBuffer<S::BakedTrackData>(nullptr) ? flatbuffers::GetRoot<S::BakedTrackData>(bytes.data()) : nullptr;
      const std::size_t values = data && data->values() ? data->values()->size() : 0;
      if (!values || !data->dims() || data->dims() > 4 || data->step() <= 0 || values % data->dims()) return invalid(d, -1, "a baked track's samples are malformed");
      bakes[{b->track(), b->clip()}] = data;
    }
  const auto* trs = comp->tracks();
  const EqualSteps equal_steps(*comp);
  for (std::uint32_t t = 0; trs && t < trs->size(); ++t) {
    const S::Track& str = *trs->Get(t);
    const PropertyInfo* info = property_info(str.property());
    if (info == nullptr) return invalid(d, str.node(), "a track of an unknown property");
    TrackInfo ti;
    RangeTrack& tr = ti.eval;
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
      RangeClip ce;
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
          }
          if (tw.rate() != kNone) {
            if (tw.rate() >= graph.nodes.size()) return invalid(d, tr.node, ci.what + ": its rate is out of range");
            const std::uint32_t rate[1] = {tw.rate()};
            ce.rate = compile(rate, 1, ci.what + " rate", tr.node, d);
            if (!ce.rate) return false;
            reached(rate, ci.live, ci.captured);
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
          reached(outputs, ci.live, ci.captured);
          if (progress && !resolve()) return false;
          break;
        }
        case S::ClipContent::Spring:
        case S::ClipContent::StepClip:
          // Its values are the bake stage's: refused where reached until that has run.
          if (const auto it = bakes.find({t, c}); it != bakes.end() && it->second->dims() == tr.components) {
            const std::size_t slopes = it->second->derivatives() ? it->second->derivatives()->size() : 0;
            const bool step = ce.kind == S::ClipContent::StepClip;
            if (slopes != (step ? 0 : it->second->values()->size())) return invalid(d, tr.node, ci.what + ": its baked samples are malformed");
            ce.baked = it->second;
            ce.copies = step && step_copies(*sc.content_as_StepClip(), tr.property);
          }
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
      const RangeClip& ce = tr.clips[c];
      if (!ce.starts_current || ce.pred < 0) continue;
      const std::uint32_t pc = std::uint32_t(ce.pred);
      if (pc >= tr.clips.size() || pc == c || tr.clips[pc].end > ce.start || tr.clips[pc].released)
        return invalid(d, tr.node, ti.info[c].what + ": its predecessor does not end at or before its start");
    }
    // Equal steps (zero-length clips at one instant that write one value) are one
    // write, not a tie: the evaluator's own classification (equal_steps.h).
    {
      std::vector<std::int64_t> starts, ends;
      for (const RangeClip& ce : tr.clips) {
        starts.push_back(ce.start);
        ends.push_back(ce.end);
      }
      const std::vector<std::int32_t> equal = equal_step_ids(equal_steps, str, starts, ends);
      for (std::size_t c = 0; c < tr.clips.size(); ++c) tr.clips[c].equal_step = equal[c];
    }
    tr.index = ClipIndex::of(tr.clips);
    for (const RangeClip& ce : tr.clips) ti.bounds.insert(ti.bounds.end(), {ce.start, ce.end});
    std::sort(ti.bounds.begin(), ti.bounds.end());
    ti.bounds.erase(std::unique(ti.bounds.begin(), ti.bounds.end()), ti.bounds.end());
    for (std::size_t k = 1; k < tr.index.by_start.size(); ++k)
      if (tr.clips[tr.index.by_start[k]].start < tr.clips[tr.index.by_start[k - 1]].end)
        return invalid(d, tr.node, where + ": absolute clips overlap");
    tracks.push_back(std::move(ti));
  }
  if (view_group != kWorldFrame) stroke_problem = view_group_stroke_problem();
  return true;
}

// ------------------------------------------------------------------ point evaluation

void RangeEvaluator::Impl::lay_out(std::uint32_t node) const {
  std::vector<NodePrep::Travel> travels;
  for (const NodeInfo::Travel& t : nodes[node].travels)
    travels.push_back({t.start, t.until, grid.frame_start(t.start), grid.frame_start(t.end), t.from, t.to, t.rate});
  set_layout(*scene, node, nodes[node].poses, std::move(travels));
}

const SceneEvaluator* RangeEvaluator::Impl::evaluator(ir::Diagnostics& d) const {
  if (!scene_tried) {
    scene_tried = true;
    ir::Diagnostics why;
    // A package at layout has its springs unbaked: each query that reaches
    // one is refused (clip_memo, bakes_available), and one that reaches none is answered.
    EvaluatorOptions o;
    o.defer_missing_bakes = true;
    o.curves_in_lines = true;
    ++work.scenes;
    scene = SceneEvaluator::create(*container, why, o);
    if (!scene) scene_failure = why.items();
    if (scene)
      for (std::uint32_t node : placed) lay_out(node);
  }
  if (scene) return &*scene;
  std::string what;
  for (const ir::Diagnostic& x : scene_failure)
    what += std::string(what.empty() ? "" : "; ") + std::string(x.code->code) + ": " + x.message;
  refuse(d, ir::code("BAKE_INPUT_UNAVAILABLE"), -1,
         "this answer needs a value at an instant (a value a clip takes once, or a trimmed path's points), and the "
         "scene evaluator refuses this package (" + what + ")");
  return nullptr;
}

bool RangeEvaluator::Impl::baked_nodes(std::vector<std::uint32_t> targets, ir::Diagnostics& d) const {
  if (targets.empty()) return true;
  const SceneEvaluator* e = evaluator(d);
  if (!e) return false;
  std::sort(targets.begin(), targets.end());
  targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
  ir::Diagnostics why;
  if (e->bakes_available(targets, why)) return true;
  forward(why, d);
  return false;
}

void RangeEvaluator::Impl::forward(const ir::Diagnostics& why, ir::Diagnostics& d) const {
  for (const ir::Diagnostic& x : why.items()) {
    ir::Diagnostic& out = d.add(*x.code, x.message) = x;  // its node, chain and provenance
    if (!chain.empty()) {
      out.message += "; reached through ";
      for (std::size_t k = 0; k < chain.size(); ++k) out.message += (k ? ", then " : "") + chain[k];
    }
  }
}

const EvaluatedScene* RangeEvaluator::Impl::state(std::int64_t t, ir::Diagnostics& d) const {
  const SceneEvaluator* e = evaluator(d);
  if (!e) return nullptr;
  if (!last_state || last_state->first != t) {
    last_state.reset();
    last_state.emplace(t, e->evaluate(t));
  }
  return &last_state->second;
}

std::optional<std::vector<double>> RangeEvaluator::Impl::memo(Memo::Kind kind, std::uint32_t k, std::uint32_t c,
                                                              ir::Diagnostics& d) const {
  // The one place a value a clip takes once is read: the evaluator's own (clip_memo),
  // only after what it depends on has been checked (instant_read, trial_free), and
  // never taken where the evaluator gives none. clip_memo refuses, before computing
  // it, a memo whose node reaches a Spring without its bake (its ancestors, its read
  // targets, a box read's subtree, transitively: the condition under which its value
  // is NaN); that refusal is forwarded as the one message. A memo it gives nothing for
  // and refuses nothing is one no frame state needs: refused by name. (A read-free end
  // and a constant start never come here, so that gate does not apply to them: they
  // depend on no bake.)
  const SceneEvaluator* e = evaluator(d);
  if (!e) return std::nullopt;
  ir::Diagnostics why;
  const auto v = e->clip_memo(Memo{kind, k, c}, why);
  const RangeTrack& tr = tracks[k].eval;
  const ClipInfo& ci = tracks[k].info[c];
  const char* name = kind == Memo::Kind::Start ? "start" : kind == Memo::Kind::End ? "end" : "captures";
  if (!v) {
    if (!why.items().empty()) return forward(why, d), std::nullopt;
    return unavailable(d, tr.node,
                       "the evaluator gives no " + std::string(name) + " of " + ci.what +
                           ": no frame state needs it, so no answer should either"),
           std::nullopt;
  }
  const std::size_t want = kind == Memo::Kind::Capture ? ci.captured.size() : tr.components;
  if (v->values.size() != want)
    return invalid(d, tr.node, "the evaluator's " + std::string(name) + " of " + ci.what + " has " +
                                   std::to_string(v->values.size()) + " values, not " + std::to_string(want)),
           std::nullopt;
  return v->values;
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

bool RangeEvaluator::Impl::kind_enclosed(std::uint32_t k, std::uint32_t c, ir::Diagnostics& d) const {
  const TrackInfo& tr = tracks[k];
  const ClipInfo& ci = tr.info[c];
  switch (tr.eval.clips[c].kind) {
    case S::ClipContent::Tween:
    case S::ClipContent::ExprClip:
    case S::ClipContent::ProgressClip:
      return true;
    case S::ClipContent::Spring:
      if (tr.eval.clips[c].baked) return true;
      return unavailable(d, tr.eval.node,
                         ci.what + " is a Spring, whose values are its bake, made by the bake stage after layout");
    case S::ClipContent::StepClip:
      if (tr.eval.clips[c].baked) return true;
      return unavailable(d, tr.eval.node,
                         ci.what + " is a StepClip, whose values are its bake, made by the bake stage after layout");
    case S::ClipContent::WarpClip:
      return unsupported(d, tr.eval.node, ci.what + " is a WarpClip, which is not enclosed yet");
    case S::ClipContent::NONE:
      return invalid(d, tr.eval.node, ci.what + ": no content");
  }
  return unsupported(d, tr.eval.node, ci.what + ": a clip kind this file does not know");
}

std::optional<std::vector<double>> RangeEvaluator::Impl::captures_point(std::uint32_t k, std::uint32_t c,
                                                                        ir::Diagnostics& d) const {
  ++work.memo_calls;
  const RangeTrack& tr = tracks[k].eval;
  const RangeClip& ce = tr.clips[c];
  const ClipInfo& ci = tracks[k].info[c];
  const Link link(chain, "the captures of " + ci.what);
  if (!trial_free(ci.captured, tr.node, d)) return std::nullopt;
  if (auto it = captures.find({k, c}); it != captures.end()) return it->second;
  // State 2 at its start, the clip itself left out (captures.h).
  const At at{ce.start, 2, self_of(k, c)};
  for (std::uint32_t r : ci.captured)
    if (!instant_read(r, at, d)) return std::nullopt;
  auto v = memo(Memo::Kind::Capture, k, c, d);
  if (!v) return std::nullopt;
  return captures.emplace(std::pair{k, c}, std::move(*v)).first->second;
}

std::optional<Vec4> RangeEvaluator::Impl::start_point(std::uint32_t k, std::uint32_t c, ir::Diagnostics& d) const {
  ++work.memo_calls;
  const RangeTrack& tr = tracks[k].eval;
  const RangeClip& ce = tr.clips[c];
  const Link link(chain, "the value " + tracks[k].info[c].what + " starts from");
  if (ce.pred >= 0) return end_point(k, std::uint32_t(ce.pred), d);  // the evaluator's start is that end
  // The base value at its start, its live reads in state 2 there (make_start).
  const Source& base = nodes[tr.node].base[std::size_t(tr.property)];
  if (!base.captured.empty()) return invalid(d, tr.node, "a base value holds a captured read"), std::nullopt;
  if (!base.v.program) {  // a constant base: the evaluator's own double (make_start reads it)
    Vec4 out{};
    std::copy(base.v.values.begin(), base.v.values.end(), out.begin());
    return out;
  }
  if (!trial_free(base.live, tr.node, d)) return std::nullopt;
  if (auto it = starts.find({k, c}); it != starts.end()) return it->second;
  const At at{ce.start, 2, self_of(k, c)};
  for (std::uint32_t r : base.live)
    if (!instant_read(r, at, d)) return std::nullopt;
  auto v = memo(Memo::Kind::Start, k, c, d);
  if (!v) return std::nullopt;
  Vec4 out{};
  std::copy(v->begin(), v->end(), out.begin());
  return starts.emplace(std::pair{k, c}, out).first->second;
}

std::optional<Vec4> RangeEvaluator::Impl::own_end(std::uint32_t k, std::uint32_t c, const Vec4& start) const {
  // end_value_of (scene.cpp), statement for statement, in f64 through the same
  // programs' point kernels (Program::evaluate(Point), the evaluator's own) and the
  // same tween_value: time at the clip's end, progress 1, clip-local seconds its
  // length, no reads. Bit for bit what clip_memo returns, signed zeros included (an
  // interval point would not be: min(+0, -0) is the point [0, 0] whichever sign the
  // kernel returns). A NaN is left to clip_memo.
  const RangeTrack& tr = tracks[k].eval;
  const RangeClip& ce = tr.clips[c];
  const std::uint32_t dims = tr.components;
  const double time = FrameGrid::seconds(ce.end);
  auto read = [&](const RangeValue& v, Vec4& into) {  // scene.cpp's read(v, ce.end, ...)
    if (!v.program)
      into = v.values;
    else
      v.program->evaluate(Point{time, {}, {}}, std::span<double>(into.data(), dims));
  };
  Vec4 out{};
  switch (ce.kind) {
    case S::ClipContent::Tween: {
      Vec4 from{}, to{};
      if (ce.from_current)
        from = start;
      else
        read(ce.from, from);
      read(ce.to, to);
      double r = 1.0;
      if (ce.rate) {
        const double one[1] = {1.0};
        ce.rate->evaluate(Point{time, one, {}}, std::span<double>(&r, 1));
      }
      tween_value(tr.property, std::span(from).first(dims), std::span(to).first(dims), r,
                  std::span(out).first(dims));
      break;
    }
    case S::ClipContent::ExprClip: {
      const double local[1] = {FrameGrid::seconds(ce.end - ce.start)};
      ce.expr->evaluate(Point{time, local, {}}, std::span<double>(out.data(), dims));
      break;
    }
    case S::ClipContent::ProgressClip: {
      double params[6] = {1.0};
      for (std::uint32_t j = 0; j < dims; ++j) params[1 + j] = start[j];
      params[1 + dims] = FrameGrid::seconds(ce.end - ce.start);
      ce.expr->evaluate(Point{time, std::span<const double>(params, 2 + dims), {}},
                        std::span<double>(out.data(), dims));
      break;
    }
    case S::ClipContent::Spring:
      sample_baked(*ce.baked, ce.end - ce.start, std::span<double>(out.data(), dims));
      break;
    case S::ClipContent::StepClip:
      sample_step(*ce.baked, tr.property, ce.end - ce.start, std::span<double>(out.data(), dims), ce.copies);
      break;
    default:
      return std::nullopt;
  }
  for (std::uint32_t j = 0; j < dims; ++j)
    if (std::isnan(out[j])) return std::nullopt;
  return out;
}

std::optional<Vec4> RangeEvaluator::Impl::end_point(std::uint32_t k, std::uint32_t c, ir::Diagnostics& d) const {
  ++work.memo_calls;
  // A cached end is returned at once; under a trial, once this trial has found it
  // free of the trial (its start's chain walked once, its verdict kept).
  const auto key = std::pair{k, c};
  const auto cached = ends.find(key);
  if (cached != ends.end() && (!trial || trial_free_ends.count(key))) return cached->second;
  const RangeTrack& tr = tracks[k].eval;
  const RangeClip& ce = tr.clips[c];
  const ClipInfo& ci = tracks[k].info[c];
  const Link link(chain, "the end value of " + ci.what);
  if (!kind_enclosed(k, c, d)) return std::nullopt;
  if (!trial_free(ci.live, tr.node, d)) return std::nullopt;
  // What it is computed from (make_end): its start and captures, and its live reads in
  // state 1 at its end (a step's in state 2), the clip itself left out.
  std::optional<Vec4> start;
  if (ce.starts_current && !(start = start_point(k, c, d))) return std::nullopt;
  if (!ci.captured.empty() && !captures_point(k, c, d)) return std::nullopt;
  if (trial) trial_free_ends.insert(key);
  if (cached != ends.end()) return cached->second;
  // Read-free: from its own content, with no scene evaluator, where that is exact.
  if (ci.live.empty() && ci.captured.empty())
    if (auto own = own_end(k, c, start ? *start : Vec4{})) {
      ++work.own_ends;
      return ends.emplace(key, *own).first->second;
    }
  const At at{ce.end, ce.end > ce.start ? 1 : 2, self_of(k, c)};
  for (std::uint32_t r : ci.live)
    if (!instant_read(r, at, d)) return std::nullopt;
  auto v = memo(Memo::Kind::End, k, c, d);
  if (!v) return std::nullopt;
  Vec4 out{};
  std::copy(v->begin(), v->end(), out.begin());
  return ends.emplace(key, out).first->second;
}

// ------------------------------------------------------------------ what a value at an instant depends on

bool RangeEvaluator::Impl::instant_read(std::uint32_t r, const At& at, ir::Diagnostics& d) const {
  const ReadInfo& e = reads[r];
  const Link link(chain, "read " + std::to_string(r) + " (the " + channel_name(e.channel) + " of " + name(e.node) +
                             ")");
  switch (e.channel) {
    case S::ReadChannel::Property: {
      const PropertyInfo* info = property_info(e.property);
      if (info == nullptr || e.component >= info->components) break;
      return instant_property(e.node, e.property, at, d);
    }
    case S::ReadChannel::World:
      if (e.component >= 16) break;
      return instant_world(e.node, at, e.frame, d);
    case S::ReadChannel::AnchorBox:
    case S::ReadChannel::PointsBox:
      if (e.component >= 6) break;
      if (e.drawing != kAnyDrawing) {
        const Drawing* one = one_drawing(e, d);
        return one && instant_drawing(e.node, *one, false, at, e.frame, d);
      }
      return instant_box(e.node, at, e.frame, d);
    case S::ReadChannel::Seen: return unsupported(d, e.node, "where a layer is seen, by the camera, is not enclosed");
    case S::ReadChannel::PlaceIn: return unsupported(d, e.node, "where one layer stands for another is not enclosed");
    case S::ReadChannel::RigNumber: return unsupported(d, e.node, "what a rig works out is not enclosed");
  }
  return invalid(d, e.node, "read " + std::to_string(r) + " has a channel or component this file does not know");
}

bool RangeEvaluator::Impl::instant_source(const Source& s, std::uint32_t node, const std::string& what, const At& at,
                                          ir::Diagnostics& d) const {
  if (!s.captured.empty()) return invalid(d, node, what + " holds a captured read outside a clip");
  for (std::uint32_t r : s.live)
    if (!instant_read(r, at, d)) return false;
  return true;
}

bool RangeEvaluator::Impl::instant_clip(std::uint32_t k, std::uint32_t c, const At& at, ir::Diagnostics& d) const {
  const RangeTrack& tr = tracks[k].eval;
  const ClipInfo& ci = tracks[k].info[c];
  const Link link(chain, ci.what);
  if (!kind_enclosed(k, c, d)) return false;
  for (std::uint32_t r : ci.live)
    if (!instant_read(r, at, d)) return false;
  if (tr.clips[c].starts_current && !start_point(k, c, d)) return false;
  if (!ci.captured.empty() && !captures_point(k, c, d)) return false;
  return true;
}

bool RangeEvaluator::Impl::instant_property(std::uint32_t node, S::PropertyId id, const At& at,
                                            ir::Diagnostics& d) const {
  const auto key = std::tuple{0, node, std::uint32_t(id), at.t, at.which, at.self};
  const std::int64_t t = at.t;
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
    case S::PropertyId::Rotation:
    case S::PropertyId::Angle:
    case S::PropertyId::Skew:
    case S::PropertyId::Scale:
    case S::PropertyId::Opacity:
    case S::PropertyId::Visible:
    case S::PropertyId::ZIndex:
    case S::PropertyId::PaintRank:
    case S::PropertyId::Order:
    case S::PropertyId::StopOffset:
    case S::PropertyId::GradientFrom:
    case S::PropertyId::GradientTo:
    case S::PropertyId::ColorByShare:
    case S::PropertyId::ScaleRange:
    case S::PropertyId::Power:
    case S::PropertyId::HorizonColor:
    case S::PropertyId::GroundColor:
    case S::PropertyId::LayerOpacity:
    case S::PropertyId::BlurSigma:
    case S::PropertyId::ShaderElement:
    case S::PropertyId::ShaderReach:
    case S::PropertyId::SampleTime:
    case S::PropertyId::Strength:
    case S::PropertyId::LampRadius:
    case S::PropertyId::ConeAngle:
    case S::PropertyId::ConeSoftness:
    case S::PropertyId::LightSpecular:
    case S::PropertyId::LightDiffuse:
    case S::PropertyId::Specular:
    case S::PropertyId::Coat:
    case S::PropertyId::CoatRoughness:
    case S::PropertyId::Anisotropy:
    case S::PropertyId::AnisotropyTurn:
    case S::PropertyId::Sheen:
    case S::PropertyId::SheenRoughness:
    case S::PropertyId::Velocity:
    case S::PropertyId::Gusts:
    case S::PropertyId::Slack:
    case S::PropertyId::Heat:
    case S::PropertyId::Outward:
    case S::PropertyId::Age:
    case S::PropertyId::FieldOffset:
    case S::PropertyId::FieldSoftness:
    case S::PropertyId::FieldWeight:
    case S::PropertyId::FormMelt:
    case S::PropertyId::LampReach:
    case S::PropertyId::LightGain:
    case S::PropertyId::LightAt:
    case S::PropertyId::LightSoftness:
    case S::PropertyId::LightShadowed:
    case S::PropertyId::WorldChoice:
    case S::PropertyId::Distance:
    case S::PropertyId::Brightness:
    case S::PropertyId::FocusDistance:
    case S::PropertyId::Aperture:
    case S::PropertyId::LensShift:
    case S::PropertyId::EdgeSoftness:
    case S::PropertyId::Grain:
    case S::PropertyId::Shade:
    case S::PropertyId::Bloom:
    case S::PropertyId::BloomFrom:
    case S::PropertyId::Halation:
    case S::PropertyId::Contrast:
    case S::PropertyId::ContrastAround:
    case S::PropertyId::Saturation:
    case S::PropertyId::TintDarks:
    case S::PropertyId::TintLights:
    case S::PropertyId::FilmGrain:
    case S::PropertyId::Exposure:
    case S::PropertyId::CutColor:
    case S::PropertyId::RestSize:
    case S::PropertyId::InsideShare:
    case S::PropertyId::Glare:
    case S::PropertyId::Vignette:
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
    case S::PropertyId::MotionBlur:
    case S::PropertyId::Choice: {
      known = true;
      if (k < 0) {
        ok = instant_source(base, node, what, at, d);
        break;
      }
      // track_value's selection in that state: what it leaves out (captures.h): in
      // state 1 every clip that starts then, in state 2 those of positive length, and
      // the reading clip.
      const TrackInfo& tr = tracks[std::size_t(k)];
      const auto out = [&](std::uint32_t c) {
        const RangeClip& x = tr.eval.clips[c];
        return at.self == self_of(std::uint32_t(k), c) ||
               (at.which != 0 && x.start == t && (at.which == 1 || x.end > x.start));
      };
      const ClipIndex::Selection sel = tr.eval.index.select(tr.eval.clips, t, out);
      if (sel.active < 0 && sel.tie >= 0) {
        refuse(d, ir::code("AMBIGUOUS_PREDECESSOR"), node,
               what + ": clips " + std::to_string(sel.held) + " and " + std::to_string(sel.tie) +
                   " set it at one instant and neither comes first, and a value read there holds theirs");
        break;
      }
      ok = sel.active >= 0 ? instant_clip(std::uint32_t(k), std::uint32_t(sel.active), at, d)
           : sel.held >= 0 ? bool(end_point(std::uint32_t(k), std::uint32_t(sel.held), d))
                           : instant_source(base, node, what, at, d);
      for (std::uint32_t c : tr.eval.index.additive) {
        if (!ok) break;
        const RangeClip& ce = tr.eval.clips[c];
        if (t < ce.start || (ce.released && t >= ce.end) || out(c)) continue;
        ok = t < ce.end ? instant_clip(std::uint32_t(k), c, at, d) : bool(end_point(std::uint32_t(k), c, d));
      }
      break;
    }
    case S::PropertyId::PlaneTurn:
      known = true;
      ok = (k < 0 && !base.v.program) || unsupported(d, node, "the turn of a layer's plane is enclosed only as a constant");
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

bool RangeEvaluator::Impl::instant_world(std::uint32_t node, const At& at, std::uint32_t stop,
                                         ir::Diagnostics& d) const {
  if (node == stop) return true;  // the identity: no local of its own
  const auto key = std::tuple{1, node, stop, at.t, at.which, at.self};
  if (checked.count(key)) return true;
  const Link link(chain, "the world transform of " + name(node));
  if (nodes[node].kind == S::NodeKind::Glyph)
    return unsupported(d, node, "a Glyph's placement is its typeset item's, which is not enclosed yet");
  for (S::PropertyId id : kTransformProps)
    if (!instant_property(node, id, at, d)) return false;
  if (nodes[node].parent >= 0 && !instant_world(std::uint32_t(nodes[node].parent), at, stop, d)) return false;
  checked.insert(key);
  return true;
}

bool RangeEvaluator::Impl::instant_drawing(std::uint32_t m, const Drawing& n, bool ops, const At& at, std::uint32_t stop,
                                           ir::Diagnostics& d) const {
  if (n.geo == Geo::Refused) return refuse(d, *n.refusal_code, m, name(m) + ": " + n.refusal);
  if (n.geo == Geo::Curve) return unsupported(d, m, kCurveBox);
  if (!n.has_points()) return true;
  if (nodes[m].embedding != S::Embedding::Screen)
    return unsupported(d, m, std::string("it is ") + S::EnumNameEmbedding(nodes[m].embedding) +
                                 " content; answers are in the Screen frame");
  if (!instant_world(m, at, stop, d)) return false;
  if (n.expr && !instant_source(*n.expr, m, "its ExprPath", at, d)) return false;
  if (ops && n.ops)
    for (S::PropertyId id : {S::PropertyId::TrimStart, S::PropertyId::TrimEnd, S::PropertyId::DashOffset})
      if (!instant_property(m, id, at, d)) return false;
  return true;
}

const Drawing* RangeEvaluator::Impl::one_drawing(const ReadInfo& e, ir::Diagnostics& d) const {
  const NodeInfo& n = nodes[e.node];
  if (n.geo == Geo::Refused) return refuse(d, *n.refusal_code, e.node, n.name + ": " + n.refusal), nullptr;
  if (n.alternates.empty()) return &n;
  if (const auto k = slot_choice(double(e.drawing), n.alternates.size())) return &n.alternates[*k];
  return invalid(d, e.node, "a read names a drawing it does not have"), nullptr;
}

bool RangeEvaluator::Impl::instant_box(std::uint32_t node, const At& at, std::uint32_t stop, ir::Diagnostics& d) const {
  const auto key = std::tuple{2, node, stop, at.t, at.which, at.self};
  if (checked.count(key)) return true;
  const Link link(chain, "the box of " + name(node));
  std::vector<std::uint32_t> sub;
  subtree_of(node, content, sub);
  for (std::uint32_t m : sub) {
    const NodeInfo& n = nodes[m];
    if (!instant_drawing(m, n, true, at, stop, d)) return false;
    if (n.alternates.empty()) continue;
    if (!instant_property(m, S::PropertyId::Choice, at, d)) return false;
    for (const Drawing& k : n.alternates)
      if (!instant_drawing(m, k, true, at, stop, d)) return false;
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

bool RangeEvaluator::Impl::evaluate_source(const Source& s, std::span<Interval> out, std::uint32_t node,
                                           const std::string& what, std::int64_t a, std::int64_t b,
                                           ir::Diagnostics& d) const {
  if (!s.captured.empty()) return invalid(d, node, what + " holds a captured read outside a clip");
  std::vector<Interval> rd;
  if (!live_reads(s.live, a, b, rd, d)) return false;
  s.v.program->evaluate(Box{seconds_over(a, b), {}, rd}, out);
  return true;
}

std::optional<Vec4i> RangeEvaluator::Impl::source(const Source& s, std::uint32_t components, std::uint32_t node,
                                                  const std::string& what, std::int64_t a, std::int64_t b,
                                                  ir::Diagnostics& d) const {
  if (!s.v.program) return points(s.v.values);
  Vec4i out;
  if (!evaluate_source(s, std::span<Interval>(out.data(), components), node, what, a, b, d)) return std::nullopt;
  return out;
}

std::optional<Vec4i> RangeEvaluator::Impl::clip(std::uint32_t k, std::uint32_t c, std::int64_t a, std::int64_t b,
                                                ir::Diagnostics& d) const {
  const TrackInfo& tr = tracks[k];
  const RangeClip& ce = tr.eval.clips[c];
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
  Vec4i out;
  switch (ce.kind) {
    case S::ClipContent::Tween: {
      Vec4i from, to;
      if (ce.from_current) {
        auto s = start_point(k, c, d);
        if (!s) return std::nullopt;
        from = points(*s);
      } else if (ce.from.program) {
        ce.from.program->evaluate(Box{time, {}, rd}, std::span<Interval>(from.data(), dims));
      } else {
        from = points(ce.from.values);
      }
      if (ce.to.program)
        ce.to.program->evaluate(Box{time, {}, rd}, std::span<Interval>(to.data(), dims));
      else
        to = points(ce.to.values);
      Interval r = progress;
      if (ce.rate) {
        const Interval p[1] = {progress};
        ce.rate->evaluate(Box{time, p, rd}, std::span<Interval>(&r, 1));
      }
      // tween_value.
      if (tr.eval.property == S::PropertyId::Rotation) {
        const auto one = [](const Vec4i& q) { return std::ranges::all_of(q, [](const Interval& v) { return v.is_point() && !v.may_be_nan; }); };
        if (!one(from) || !one(to)) return unsupported(d, tr.eval.node, ci.what + ": a turn between two turns that change is not enclosed"), std::nullopt;
        return turned({from[0].lo, from[1].lo, from[2].lo, from[3].lo}, {to[0].lo, to[1].lo, to[2].lo, to[3].lo}, r);
      }
      for (std::uint32_t j = 0; j < dims; ++j) out[j] = add(from[j], mul(sub(to[j], from[j]), r));
      return out;
    }
    case S::ClipContent::ExprClip: {
      const Interval p[1] = {local};
      ce.expr->evaluate(Box{time, p, rd}, std::span<Interval>(out.data(), dims));
      return out;
    }
    case S::ClipContent::ProgressClip: {
      auto current = start_point(k, c, d);
      if (!current) return std::nullopt;
      Interval p[6];
      p[0] = progress;
      for (std::uint32_t j = 0; j < dims; ++j) p[1 + j] = Interval::point((*current)[j]);
      p[1 + dims] = local;
      ce.expr->evaluate(Box{time, std::span<const Interval>(p, 2 + dims), rd},
                        std::span<Interval>(out.data(), dims));
      return out;
    }
    case S::ClipContent::Spring:
      spring_over(*ce.baked, a - ce.start, b - ce.start, std::span<Interval>(out.data(), dims));
      return out;
    case S::ClipContent::StepClip:
      steps_over(*ce.baked, tr.eval.property, ce.copies, a - ce.start, b - ce.start, std::span<Interval>(out.data(), dims));
      return out;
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
  if (n.kind == S::NodeKind::Footage) return unsupported(d, node, what + ": where a video stands is not enclosed"), std::nullopt;
  // Of a Rotation each part is taken at length 1, as run_step and compose_rotations take it.
  const bool turns = id == S::PropertyId::Rotation;
  const auto at_length = [&](std::optional<Vec4i> v) { return turns && v ? std::optional(unit(*v)) : v; };
  const std::int32_t t = n.track[std::size_t(id)];
  if (t < 0) return at_length(source(base, info.components, node, what, a, b, d));
  // track_value: cut where a clip starts or ends, so each piece selects one way.
  const TrackInfo& tr = tracks[std::size_t(t)];
  std::vector<std::int64_t> cuts = {a};
  cut_between(tr, a, b, cuts);
  cuts.push_back(b);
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
    v = at_length(v);
    for (std::uint32_t k : tr.eval.index.additive) {
      const RangeClip& c = tr.eval.clips[k];
      if (pa < c.start || (c.released && pa >= c.end)) continue;
      std::optional<Vec4i> add_v;
      if (pa < c.end) {
        add_v = clip(std::uint32_t(t), k, pa, pb, d);
      } else if (auto e = end_point(std::uint32_t(t), k, d)) {
        add_v = points(*e);
      }
      if (!add_v) return std::nullopt;
      if (turns) {
        v = composed(*v, unit(*add_v));
        continue;
      }
      for (std::uint32_t j = 0; j < info.components; ++j) (*v)[j] = add((*v)[j], (*add_v)[j]);
    }
    if (!acc) {
      acc = v;
      continue;
    }
    // A selection that changes inside the range may jump there.
    for (std::uint32_t j = 0; j < info.components; ++j) (*acc)[j] = joined((*acc)[j], (*v)[j]);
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
    case S::PropertyId::Skew:
    case S::PropertyId::Scale:
    case S::PropertyId::Opacity:
    case S::PropertyId::Visible:
    case S::PropertyId::ZIndex:
    case S::PropertyId::PaintRank:
    case S::PropertyId::Order:
    case S::PropertyId::StopOffset:
    case S::PropertyId::GradientFrom:
    case S::PropertyId::GradientTo:
    case S::PropertyId::ColorByShare:
    case S::PropertyId::ScaleRange:
    case S::PropertyId::Power:
    case S::PropertyId::HorizonColor:
    case S::PropertyId::GroundColor:
    case S::PropertyId::LayerOpacity:
    case S::PropertyId::BlurSigma:
    case S::PropertyId::ShaderElement:
    case S::PropertyId::ShaderReach:
    case S::PropertyId::SampleTime:
    case S::PropertyId::Strength:
    case S::PropertyId::LampRadius:
    case S::PropertyId::ConeAngle:
    case S::PropertyId::ConeSoftness:
    case S::PropertyId::LightSpecular:
    case S::PropertyId::LightDiffuse:
    case S::PropertyId::Specular:
    case S::PropertyId::Coat:
    case S::PropertyId::CoatRoughness:
    case S::PropertyId::Anisotropy:
    case S::PropertyId::AnisotropyTurn:
    case S::PropertyId::Sheen:
    case S::PropertyId::SheenRoughness:
    case S::PropertyId::Velocity:
    case S::PropertyId::Gusts:
    case S::PropertyId::Slack:
    case S::PropertyId::Heat:
    case S::PropertyId::Outward:
    case S::PropertyId::Age:
    case S::PropertyId::FieldOffset:
    case S::PropertyId::FieldSoftness:
    case S::PropertyId::FieldWeight:
    case S::PropertyId::FormMelt:
    case S::PropertyId::LampReach:
    case S::PropertyId::LightGain:
    case S::PropertyId::LightAt:
    case S::PropertyId::LightSoftness:
    case S::PropertyId::LightShadowed:
    case S::PropertyId::WorldChoice:
    case S::PropertyId::Distance:
    case S::PropertyId::Brightness:
    case S::PropertyId::FocusDistance:
    case S::PropertyId::Aperture:
    case S::PropertyId::LensShift:
    case S::PropertyId::EdgeSoftness:
    case S::PropertyId::Grain:
    case S::PropertyId::Shade:
    case S::PropertyId::Bloom:
    case S::PropertyId::BloomFrom:
    case S::PropertyId::Halation:
    case S::PropertyId::Contrast:
    case S::PropertyId::ContrastAround:
    case S::PropertyId::Saturation:
    case S::PropertyId::TintDarks:
    case S::PropertyId::TintLights:
    case S::PropertyId::FilmGrain:
    case S::PropertyId::Exposure:
    case S::PropertyId::CutColor:
    case S::PropertyId::RestSize:
    case S::PropertyId::InsideShare:
    case S::PropertyId::Glare:
    case S::PropertyId::Vignette:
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
    case S::PropertyId::MotionBlur:
    case S::PropertyId::Choice:  // a scalar like any other; what it selects is visible()'s (a Glyph's)
    case S::PropertyId::Rotation:
      // Componentwise: a tween's linear mix, additive clips summed (tween_value); a Rotation's along the arc, composed.
      known = true;
      out = generic(node, id, a, b, d);
      break;
    case S::PropertyId::PlaneTurn: {
      const Source& base = n.base[std::size_t(id)];
      known = true;
      if (n.track[std::size_t(id)] >= 0 || base.v.program)
        unsupported(d, node, "the turn of a layer's plane is enclosed only as a constant");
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
  // A World or box read in its frame (Read.frame): the locals below the frame, as scene.cpp's
  // relative() composes them; with none, to the root, as playback answers it. In a package with
  // a view group, validation refuses an unframed read of the group or of camera content, so
  // that branch never reaches the camera.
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
      auto w = world(e.node, e.frame, a, b, d);
      if (!w) return std::nullopt;
      return (*w)[e.component];
    }
    case S::ReadChannel::AnchorBox:
    case S::ReadChannel::PointsBox: {
      if (e.component >= 6) break;
      const bool anchors = e.channel == S::ReadChannel::AnchorBox;
      std::optional<SweptBox> bx;
      if (e.drawing != kAnyDrawing) {
        const Drawn one[1] = {{e.node, one_drawing(e, d)}};
        if (one[0].second) bx = box_of(one, a, b, anchors, false, e.frame, d);
      } else {
        bx = box(e.node, a, b, anchors, e.frame, d);
      }
      if (!bx) return std::nullopt;
      return bx->components[e.component];
    }
    case S::ReadChannel::Seen: return unsupported(d, e.node, "where a layer is seen, by the camera, is not enclosed"), std::nullopt;
    case S::ReadChannel::PlaceIn: return unsupported(d, e.node, "where one layer stands for another is not enclosed"), std::nullopt;
    case S::ReadChannel::RigNumber: return unsupported(d, e.node, "what a rig works out is not enclosed"), std::nullopt;
  }
  return invalid(d, e.node, "read " + std::to_string(r) + " has a channel or component this file does not know"),
         std::nullopt;
}

// ------------------------------------------------------------------ transforms over a range

std::array<Interval, 2> RangeEvaluator::Impl::travel_origin(const NodeInfo::Travel& tr, std::int64_t a,
                                                            std::int64_t b) const {
  // p from integer Flicks, one ulp outward, within [0, 1] (start <= t, until <= end).
  const std::int64_t t0 = grid.frame_start(tr.start), length = grid.frame_start(tr.end) - t0;
  Interval r = Interval::of(std::max(0.0, below(double(a - t0) / double(length))),
                            std::min(1.0, above(double(b - t0) / double(length))));
  if (tr.rate) {
    const Interval p[1] = {r};
    tr.rate->evaluate(Box{seconds_over(a, b), p, {}}, std::span<Interval>(&r, 1));
  }
  std::array<Interval, 2> out;
  for (std::size_t j = 0; j < 2; ++j)
    out[j] = add(Interval::point(tr.from[j]), mul(sub(Interval::point(tr.to[j]), Interval::point(tr.from[j])), r));
  return out;
}

std::optional<std::array<Interval, 2>> RangeEvaluator::Impl::origin(std::uint32_t node, std::int64_t a,
                                                                     std::int64_t b) const {
  // At each frame of [a, b) (run_step): the travel over it, evaluated at each instant;
  // else the pose in force, the latest at or before the frame, the first before any;
  // else nothing (0) where the node has travels but no pose. On trial, the trial's
  // origin in its place.
  if (trial && node == trial->node) return trial->origin;
  const NodeInfo& n = nodes[node];
  if (n.poses.empty() && n.travels.empty()) return std::nullopt;
  // The poses over frames [f0, f1], held between them.
  auto poses_over = [&](std::int64_t f0, std::int64_t f1) {
    const auto& poses = n.poses;
    if (poses.empty()) return std::array<Interval, 2>{Interval::point(0), Interval::point(0)};
    auto at = std::upper_bound(poses.begin(), poses.end(), f0,
                               [](std::int64_t f, const auto& p) { return f < p.first; });
    std::size_t k = at == poses.begin() ? 0 : std::size_t(at - poses.begin()) - 1;
    std::array<Interval, 2> out = {Interval::point(poses[k].second[0]), Interval::point(poses[k].second[1])};
    for (++k; k < poses.size() && poses[k].first <= f1; ++k)
      for (std::size_t j = 0; j < 2; ++j)  // a pose changes at a frame: a step
        out[j] = joined(out[j], Interval::point(poses[k].second[j]));
    return out;
  };
  const std::int64_t last = grid.frame_at(b - 1);
  std::optional<std::array<Interval, 2>> out;
  for (std::int64_t f = grid.frame_at(a); f <= last;) {
    // The travel over frame f, or the next one to start after it.
    auto next = std::upper_bound(n.travels.begin(), n.travels.end(), f,
                                 [](std::int64_t x, const NodeInfo::Travel& tr) { return x < tr.start; });
    const NodeInfo::Travel* over =
        next != n.travels.begin() && f < std::prev(next)->until ? &*std::prev(next) : nullptr;
    std::int64_t upto = 0;  // the piece's last frame
    std::array<Interval, 2> v;
    if (over) {
      upto = std::min(last, over->until - 1);
      v = travel_origin(*over, std::max(a, grid.frame_start(f)), std::min(b, grid.frame_start(upto + 1)));
    } else {
      upto = next == n.travels.end() ? last : std::min(last, next->start - 1);
      v = poses_over(f, upto);
    }
    if (!out) {
      out = v;
    } else {
      for (std::size_t j = 0; j < 2; ++j)  // a travel starts or hands over at a frame
        (*out)[j] = joined((*out)[j], v[j]);
    }
    f = upto + 1;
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
  auto skew = property(node, S::PropertyId::Skew, a, b, d);
  if (!skew) return std::nullopt;
  auto s = property(node, S::PropertyId::Scale, a, b, d);
  if (!s) return std::nullopt;
  return local_transform(*t, *q, (*angle)[0], *skew, *s);
}

bool RangeEvaluator::Impl::stands(std::uint32_t node) const {
  const NodeInfo& n = nodes[node];
  using P = S::PropertyId;
  return n.poses.empty() && n.travels.empty() && std::ranges::none_of(std::array{P::Translation, P::Rotation, P::Angle, P::Skew, P::Scale}, [&](P id) {
    return n.track[std::size_t(id)] >= 0 || n.base[std::size_t(id)].v.program;
  });
}

std::optional<Mat4i> RangeEvaluator::Impl::local(std::uint32_t node, std::int64_t a, std::int64_t b,
                                                 ir::Diagnostics& d) const {
  if (stands(node)) a = 0, b = 1;  // one answer for every span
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

std::optional<Mat4i> RangeEvaluator::Impl::world(std::uint32_t node, std::uint32_t stop, std::int64_t a,
                                                 std::int64_t b, ir::Diagnostics& d) const {
  if (node == stop) {  // relative(n, n): the identity
    Mat4i id;
    for (int k = 0; k < 16; ++k) id[std::size_t(k)] = Interval::point(k % 5 == 0 ? 1 : 0);
    return id;
  }
  std::int64_t moves = node;
  while (moves >= 0 && std::uint32_t(moves) != stop && stands(std::uint32_t(moves))) moves = nodes[std::size_t(moves)].parent;
  if (moves < 0 || std::uint32_t(moves) == stop) a = 0, b = 1;  // nothing that places it does: one answer for every span
  const auto key = std::tuple{node, stop, a, b};
  auto& worlds = value_answers(node).worlds;
  if (auto it = worlds.find(key); it != worlds.end()) return it->second;
  const Link link(chain, (stop == kWorldFrame ? "the world transform of " : "the transform in " + name(stop) + " of ") +
                             name(node));
  auto m = local(node, a, b, d);
  if (!m) return std::nullopt;
  // below(): the parent's product times the local, the local alone just below `stop`.
  if (const std::int32_t parent = nodes[node].parent; parent >= 0 && std::uint32_t(parent) != stop) {
    auto p = world(std::uint32_t(parent), stop, a, b, d);
    if (!p) return std::nullopt;
    m = multiply(*p, *m);
  }
  return worlds.emplace(key, *m).first->second;
}

// ------------------------------------------------------------------ geometry and boxes over a range

const LinearMatrix* RangeEvaluator::Impl::outline(std::uint32_t node, const Drawing& n, ir::Diagnostics& d) const {
  if (trial && (*trial->value)[node])
    return unsupported(d, node, "it changes its shape, and what it becomes is taken from where " +
                                    (trial->node == node ? "it" : name(trial->node)) +
                                    " stands, which avoidance is still choosing: change the shape of what does not avoid, or "
                                    "fade from the one to the other"),
           nullptr;
  if (!baked_nodes({node}, d)) return nullptr;
  const SceneEvaluator* e = evaluator(d);
  if (!e) return nullptr;
  const SceneEvaluator::Impl& impl = impl_of(*e);
  const OutlineMemo& made = impl.outline(std::uint32_t(impl.nodes[node].alternates[std::size_t(n.captured)].outline));
  if (!made.refusal) return &made.path;
  return refuse(d, *made.refusal, node, name(node) + ": " + made.why), nullptr;
}

std::vector<std::int64_t> RangeEvaluator::Impl::turns(std::span<const std::uint32_t> sub, std::int64_t a,
                                                      std::int64_t b) const {
  std::vector<std::int64_t> out;
  for (const std::uint32_t m : sub)
    if (!nodes[m].alternates.empty())
      if (const std::int32_t k = nodes[m].track[std::size_t(S::PropertyId::Choice)]; k >= 0)
        cut_between(tracks[std::size_t(k)], a, b, out);
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

std::optional<const Drawing*> RangeEvaluator::Impl::drawing(std::uint32_t node, std::int64_t a, std::int64_t b,
                                                            ir::Diagnostics& d) const {
  const NodeInfo& n = nodes[node];
  if (n.alternates.empty()) return &n;
  const auto choice = property(node, S::PropertyId::Choice, a, b, d);
  if (!choice) return std::nullopt;
  const Interval& c = (*choice)[0];
  if (!c.is_point() || c.may_be_nan)
    return unsupported(d, node, "its choice varies over the range, and what it draws is enclosed where that is one value"),
           std::nullopt;
  const auto k = slot_choice(c.lo, n.alternates.size());
  return k ? &n.alternates[*k] : nullptr;
}

bool RangeEvaluator::Impl::path_of(std::uint32_t node, const Drawing& n, std::int64_t a, std::int64_t b, bool trimmed,
                                   RangePath& out, ir::Diagnostics& d) const {
  std::span<const std::uint8_t> verbs = n.verbs;
  switch (n.geo) {
    case Geo::None:
      out = {};
      return true;
    case Geo::Refused:
      return refuse(d, *n.refusal_code, node, name(node) + ": " + n.refusal);
    case Geo::Curve:
      return unsupported(d, node, kCurveBox);
    case Geo::Expr:
      if (n.expr) {
        const Link link(chain, "the ExprPath points of " + name(node));
        out.varying.resize(n.expr->v.program->output_count());
        if (!evaluate_source(*n.expr, out.varying, node, "its ExprPath", a, b, d)) return false;
        if (n.linear) {
          const LinearMatrix* sum = n.captured < 0 ? n.linear.get() : outline(node, n, d);
          if (!sum) return false;
          verbs = sum->verbs;
          out.varying = linear_enclosure(*sum, out.varying);
        }
        for (const Interval& v : out.varying)
          if (!finite(v)) return unsupported(d, node, "its ExprPath may have a non-finite point over the range");
        if (trimmed && n.ops) {
          // Even a fixed trim or dash cuts different points when its source moves.
          // The evaluator's cut at a is valid only for a held source with no trial reads.
          for (const Interval& v : out.varying)
            if (!v.is_point())
              return unsupported(d, node, "a trimmed or dashed ExprPath's points vary over the range");
          if (!trial_free(n.expr->live, node, d)) return false;
        }
      }
      break;
    case Geo::Resource:
    case Geo::Sampled:
    case Geo::Lattice:
      break;
  }
  if (!(trimmed && n.ops)) {
    out.verbs = verbs;
    out.fixed = n.points;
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
  // The evaluator's own trimmed points at the range's start, once no unbaked spring
  // reaches the node; its trim is compared below.
  if (!baked_nodes({node}, d)) return false;
  auto at = trimmed_paths.find({node, a});
  if (at == trimmed_paths.end()) {
    const EvaluatedScene* sc = state(a, d);
    if (!sc) return false;
    Trimmed x;
    k = 0;
    for (S::PropertyId id : {S::PropertyId::TrimStart, S::PropertyId::TrimEnd, S::PropertyId::DashOffset})
      x.trim[std::size_t(k++)] = sc->nodes[node][id][0];
    x.kind = sc->nodes[node].geometry.kind;
    x.path = sc->nodes[node].geometry.path;
    at = trimmed_paths.emplace(std::pair{node, a}, std::move(x)).first;
  }
  const Trimmed& x = at->second;
  for (std::size_t j = 0; j < 3; ++j)
    if (x.trim[j] != held[j])
      return unsupported(d, node,
                         "its trim in the scene differs from the range's (its trim reads a value on trial), and a "
                         "trimmed box is enclosed only from the evaluator's own trimmed path");
  if (x.kind == NodeGeometry::Kind::Path && x.path)
    out = RangePath{x.path->verbs, x.path->points, {}};
  else if (x.kind == NodeGeometry::Kind::PathResource)
    out = RangePath{n.verbs, n.points, {}};
  else
    out = {};
  return true;
}

std::optional<SweptBox> RangeEvaluator::Impl::box(std::uint32_t node, std::int64_t a, std::int64_t b, bool anchors,
                                                  std::uint32_t stop, ir::Diagnostics& d) const {
  const auto key = std::tuple{node, anchors, stop, a, b};
  auto& boxes = box_answers(node).boxes;
  if (auto it = boxes.find(key); it != boxes.end()) return it->second;
  const Link link(chain, std::string(anchors ? "the anchor box" : "the box") + " of " + name(node));
  const auto busy_key = std::tuple{anchors ? 2 : 1, node, stop, a, b};  // the cache key's: its frame included
  if (!busy.insert(busy_key).second)
    return refuse(d, ir::code("EXPR_READ_CYCLE"), node, name(node) + "'s box reads itself"), std::nullopt;
  struct Release {
    std::set<std::tuple<int, std::uint32_t, std::uint32_t, std::int64_t, std::int64_t>>& s;
    std::tuple<int, std::uint32_t, std::uint32_t, std::int64_t, std::int64_t> k;
    ~Release() { s.erase(k); }
  } release{busy, busy_key};

  std::vector<std::uint32_t> sub;
  subtree_of(node, content, sub);
  if (const std::vector<std::int64_t> at = turns(sub, a, b); !at.empty()) {
    // What a node draws turns from one drawing to another: the hull of the boxes over the stretches between.
    std::optional<SweptBox> hull;
    for (std::size_t k = 0; k <= at.size(); ++k) {
      const auto one = box(node, k ? at[k - 1] : a, k < at.size() ? at[k] : b, anchors, stop, d);
      if (!one) return std::nullopt;
      if (!hull) {
        hull = one;
        hull->may_jump = true;
        continue;
      }
      hull->empty = hull->empty && one->empty;
      for (std::size_t c = 0; c < 6; ++c) {
        Interval& x = hull->components[c];
        const Interval& y = one->components[c];
        x = Interval{std::min(x.lo, y.lo), std::max(x.hi, y.hi), true, x.may_be_nan || y.may_be_nan};
      }
    }
    return boxes.emplace(key, *hull).first->second;
  }
  std::vector<Drawn> drawn;
  for (const std::uint32_t m : sub) {
    const auto n = drawing(m, a, b, d);
    if (!n) return std::nullopt;
    if (*n) drawn.emplace_back(m, *n);
  }
  const auto out = box_of(drawn, a, b, anchors, true, stop, d);
  if (!out) return std::nullopt;
  return boxes.emplace(key, *out).first->second;
}

std::optional<SweptBox> RangeEvaluator::Impl::box_of(std::span<const Drawn> drawn, std::int64_t a, std::int64_t b, bool anchors,
                                                     bool trimmed, std::uint32_t stop, ir::Diagnostics& d) const {
  // subtree_box: every control point (or anchor) through its node's world transform. A
  // node without points needs no world (a camera's 3D turn does not stop a box it adds
  // nothing to).
  SweptBox out;
  std::array<Interval, 3> lo, hi;
  bool any = false;
  for (const Drawn& of : drawn) {
    const std::uint32_t m = of.first;
    RangePath p;
    if (!path_of(m, *of.second, a, b, trimmed, p, d)) return std::nullopt;
    if (!p.count()) continue;
    if (nodes[m].embedding != S::Embedding::Screen)
      return unsupported(d, m, std::string("it is ") + S::EnumNameEmbedding(nodes[m].embedding) +
                                   " content; answers are in the Screen frame"),
             std::nullopt;
    const std::optional<Mat4i> world_m = world(m, stop, a, b, d);
    if (!world_m) return std::nullopt;
    const Mat4i& wm = *world_m;
    bool ok = true;
    auto put = [&](std::size_t k) {
      if (k >= p.count() || !ok || p.missing(k)) return;
      const Interval px = p.coordinate(2 * k), py = p.coordinate(2 * k + 1);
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
      for (std::size_t k = 0; k < p.count(); ++k) put(k);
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
  return out;
}

std::pair<std::vector<char>, std::vector<char>> RangeEvaluator::Impl::reach_sets(std::uint32_t node) const {
  // A value depends on the node's origin where it is the node's or reaches the node (its
  // ancestors, what its reads target: NodeReach); a box where its subtree holds such a
  // node (parents precede children).
  const std::uint32_t count = std::uint32_t(nodes.size());
  const std::uint32_t target[1] = {node};
  std::vector<char> value = reach->reaching(target), box(count, 0);
  for (std::uint32_t m = count; m-- > 0;) {
    box[m] = box[m] || value[m];
    if (box[m] && nodes[m].parent >= 0) box[std::size_t(nodes[m].parent)] = 1;
  }
  return {std::move(value), std::move(box)};
}

const std::pair<std::vector<char>, std::vector<char>>& RangeEvaluator::Impl::reach_of(std::uint32_t node) const {
  auto it = trial_reach.find(node);
  if (it == trial_reach.end()) it = trial_reach.emplace(node, reach_sets(node)).first;
  return it->second;
}

void RangeEvaluator::Impl::begin_trial(std::uint32_t node, const std::array<Interval, 2>& origin) const {
  const auto& sets = reach_of(node);
  tried.clear();
  trial_free_ends.clear();
  trial = Trial{node, origin, &sets.first, &sets.second};
}

void RangeEvaluator::Impl::forget(std::uint32_t node) const {
  // The sets a trial of the node uses (a placed origin changes what a trial one would):
  // a trial's, where one has made them; else made for this call and dropped, so that
  // placing many nodes holds no set per node.
  std::optional<std::pair<std::vector<char>, std::vector<char>>> made;
  const auto held = trial_reach.find(node);
  const auto& [value, box] = held != trial_reach.end() ? held->second : *(made = reach_sets(node));
  const auto by = [](const std::vector<char>& set, auto& map, auto node_of) {
    std::erase_if(map, [&](const auto& x) { return set[node_of(x)] != 0; });
  };
  const auto first = [](const auto& x) { return std::get<0>(x.first); };
  by(value, plain.props, first);
  by(value, plain.locals, first);
  by(value, plain.worlds, first);
  by(box, plain.boxes, first);
  by(box, footprints, first);
  by(value, trimmed_paths, [](const auto& x) { return x.first.first; });
  const auto track_node = [&](const auto& x) { return tracks[x.first.first].eval.node; };
  by(value, starts, track_node);
  by(value, ends, track_node);
  by(value, captures, track_node);
  std::erase_if(checked, [&](const auto& x) {
    const std::uint32_t n = std::get<1>(x);
    return (std::get<0>(x) == 2 ? box : value)[n] != 0;
  });
  tried.clear();
  last_state.reset();  // the evaluated frame may hold the node, or what follows it
}

// ------------------------------------------------------------------ footprints and presence

std::optional<RangeEvaluator::Impl::Chords> RangeEvaluator::Impl::curve_chords(std::uint32_t node, const Drawing& n,
                                                                              const Mat4i& w, ir::Diagnostics& d) const {
  // The tolerance playback selects (scene.cpp run_geometry, Screen content), per
  // instant, from the world matrix w it draws through:
  //   u = (w0, w1, 0 * w2), v = (w4, w5, 0 * w6); uu = u.u, vv = v.v, uv = u.v;
  //   tr = uu + vv; det = uu * vv - uv * uv;
  //   stretch = sqrt((tr + sqrt(max(0, tr * tr - 4 * det))) * 0.5);
  //   local = curve_tolerance / stretch   where stretch > 0 and finite,
  //         = curve_tolerance             otherwise (stretch 0, NaN or infinite);
  //   tolerance = the largest power of two at most max(local, 2^-1000);
  // and draws chords within `tolerance` (local units) of the curve, so within
  // tolerance * sigma of it in frame units, sigma the true largest singular value of
  // w's 2x2 part. Bounds of that, over the range:
  // - The fallback with a stretch that is not finite (0 * w2 NaN, or tr * tr
  //   overflowing) draws at the unscaled tolerance through an unbounded stretch: not
  //   bounded here, refused by name. Below 2^510 for tr, nothing in it overflows.
  // - Otherwise stretch >= sqrt(tr / 2) (the discriminant's root is at least 0), and
  //   sigma <= sqrt(tr), so where local >= 2^-1000, tolerance <= local and tolerance *
  //   sigma <= curve_tolerance * sqrt(2) (1 + 2^-40) wherever the computed tr is within
  //   2^-50 of the true one: wherever tr >= 2^-1000 (subnormal squares lose at most
  //   2^-1072 in all).
  // - The floor: where local < 2^-1000 (a tiny frame height, or a large stretch), the
  //   power of two is taken of 2^-1000 itself, so tolerance = 2^-1000 > local and the
  //   chords' distance is at most 2^-1000 * sigma <= 2^-1000 * stretch (this file's
  //   upper bound). The slack carries both playback bounds, summed.
  // - Where tr < 2^-1000 (a scale through 0: a stretch of 0 takes the fallback too),
  //   sigma < 2^-499.9: every point drawn, and every point of this node's chords, lies
  //   within sigma * R of the translation, R a bound of the curve's local points
  //   (Program::evaluate(Box) over each retained parameter span, enclosing every f64
  //   evaluation): within 2^-498 * R of each other.
  const Interval tr = add(add(mul(w[0], w[0]), mul(w[1], w[1])), add(mul(w[4], w[4]), mul(w[5], w[5])));
  if (!finite(w[2]) || !finite(w[6]) || !finite(tr) || tr.hi > 0x1p510)
    return unsupported(d, node,
                       "its world's stretch may reach where playback's curve tolerance falls back to the unscaled "
                       "one (a stretch that is not finite: tr * tr overflows past 2^1024, or a z entry is not "
                       "finite), whose chords' distance from the curve is not bounded"),
           std::nullopt;
  const double stretch = above(std::sqrt(std::max(0.0, tr.hi)));
  // Sampled here at a power of two at most 16 drawn tolerances in local units (chords
  // within 2^-12 of the frame's height of the curve), one sampling per power.
  const double target = stretch > 0 ? 16 * curve_tolerance / stretch : 16 * curve_tolerance;
  int exponent = 0;
  std::frexp(std::max(target, 0x1p-1000), &exponent);
  const double mine = std::ldexp(1.0, exponent - 1);
  const auto& source = *n.curve_source;
  const auto cuts = curve_cuts(source);
  auto& slot = curve_samples[{&n, exponent}];
  if (!slot)
    slot = std::make_shared<const EvaluatedPath>(
        sample_curve(*n.curve, source.t_min(), source.t_max(), 0.0, {}, mine, nullptr, cuts));
  if (!slot->complete)
    return unsupported(d, node,
                       "its curve's sampling at tolerance " + std::to_string(mine) +
                           " did not complete (an oscillation finer than the bisections reach)"),
           std::nullopt;
  // The curve lies within `mine` of a chord here (`mine` times the stretch in frame
  // units), a drawn point within 1.5 curve tolerances of the curve or, at playback's
  // floor, 2^-1000 times the stretch; and where the
  // scale may pass near 0, within 2^-498 R of every chord point.
  double slack = above(above(mine * stretch) + above(above(curve_tolerance * 1.5) + above(0x1p-1000 * stretch)));
  if (tr.lo < 0x1p-1000) {
    double r = 0;
    retained_spans(source.t_min(), source.t_max(), cuts, [&](double lo, double hi) {
      Interval xy[2];
      const Interval t[1] = {Interval::of(lo, hi)};
      n.curve->evaluate(Box{Interval::point(0), t, {}}, std::span<Interval>(xy, 2));
      double radius = 0;
      for (const Interval& c : xy)
        radius = finite(c) ? above(radius + std::max(std::abs(c.lo), std::abs(c.hi))) : kInf;
      r = std::max(r, radius);
    });
    if (!std::isfinite(r))
      return unsupported(d, node,
                         "its scale may pass through 0, and its curve's points are not bounded over its parameter "
                         "range"),
             std::nullopt;
    slack = above(slack + above(r * 0x1p-498));
  }
  return Chords{slot, slack};
}

std::optional<Interval> RangeEvaluator::Impl::inherited(std::uint32_t node, S::PropertyId id, std::int64_t a,
                                                       std::int64_t b, std::uint32_t stop,
                                                       std::map<std::uint32_t, Interval>& memo,
                                                       ir::Diagnostics& d) const {
  // scene.cpp's paint step: a clip shows nowhere, and no opacity above a mask reaches it.
  const bool opacity = id == S::PropertyId::Opacity;
  if (opacity && nodes[node].part == S::Part::Clip) return Interval::point(0);
  std::vector<std::uint32_t> path;
  for (std::int64_t i = node; i >= 0 && std::uint32_t(i) != stop; i = nodes[std::size_t(i)].parent) {
    path.push_back(std::uint32_t(i));
    if (opacity && nodes[std::size_t(i)].part == S::Part::Mask) break;
  }
  std::optional<Interval> o;
  for (auto i = path.rbegin(); i != path.rend(); ++i) {
    if (auto it = memo.find(*i); it != memo.end()) {
      o = it->second;
      continue;
    }
    auto own = property(*i, id, a, b, d);
    if (!own) return std::nullopt;
    o = o ? mul(*o, (*own)[0]) : (*own)[0];
    memo.emplace(*i, *o);
  }
  return o;
}

std::optional<Interval> RangeEvaluator::Impl::drawn_stroke_width(std::uint32_t node, std::int64_t a, std::int64_t b,
                                                                std::uint32_t stop,
                                                                std::map<std::uint32_t, Interval>& scales,
                                                                ir::Diagnostics& d) const {
  // stroke_width(n) = n[StrokeWidth] * n.stroke_scale, in that order; in the world, then f32
  // (rounding to nearest is monotone, so the narrowed ends bound the narrowed values).
  const auto own = property(node, S::PropertyId::StrokeWidth, a, b, d);
  if (!own) return std::nullopt;
  const auto scale = inherited(node, S::PropertyId::StrokeScale, a, b, stop, scales, d);
  if (!scale) return std::nullopt;
  Interval w = mul((*own)[0], *scale);
  if (stop == kWorldFrame && !w.empty()) {
    w.lo = std::min(w.lo, double(float(w.lo)));
    w.hi = std::max(w.hi, double(float(w.hi)));
  }
  return w;
}

std::string RangeEvaluator::Impl::view_group_stroke_problem() const {
  // The snapshot draws a stroke below the group at f32(StrokeWidth * S) frame units, S the
  // product of the StrokeScales from the root, through the group's transform. That is
  // |StrokeWidth * B| in the group's units (B the product strictly below it) where, by the
  // package's structure and at every instant:
  // - every ancestor of the group adds nothing: its StrokeScale a constant 1 and its linear part
  //   a similarity of magnification 1 (a constant Scale whose x and y are 1 or -1, a Rotation
  //   about z alone, any Angle, no Skew), nothing writing its StrokeScale or Scale, and none a Glyph (whose
  //   transform takes in its selected typeset item's linear part, which its Scale does not show);
  // - the group's transform is a similarity of magnification |g|, g its Scale's x: its Scale's x
  //   and y are one expression's output (or one constant) in its base and in every clip that
  //   writes it, and its Rotation turns about z alone (x and y a constant 0 in its base and in
  //   every clip that writes it; its Angle turns in the plane);
  // - the group's StrokeScale is g or |g|: a live read of its own Scale's x, or the abs of one,
  //   in its base, which nothing else writes; or, with nothing writing its Scale either, the
  //   constant c or |c| where its Scale is the constant (c, c, z).
  // The camera's values are never read here.
  constexpr const char* kRemedy =
      "; write the group's stroke_scale as abs() of a live read of its own scale's x (as the SDK's camera does), "
      "its scale's x and y as one expression, its rotation about z alone, and its ancestors' stroke_scale as 1 "
      "with a scale of 1 and no rotation";
  const std::uint32_t g = view_group;
  const S::Node& gn = *comp->nodes()->Get(g);
  const std::string group = name(g);
  const auto prop = [&](const S::Node& n, S::PropertyId id) -> const S::Property* {
    if (const auto* ps = n.properties())
      for (const S::Property* p : *ps)
        if (p->id() == id) return p;
    return nullptr;
  };
  const auto written = [&](std::uint32_t n, S::PropertyId id) -> const S::Track* {
    const std::int32_t k = nodes[n].track[std::size_t(id)];
    if (k < 0) return nullptr;
    const S::Track* t = comp->tracks()->Get(std::uint32_t(k));
    return t->clips() && t->clips()->size() ? t : nullptr;
  };
  const auto same_bits = [](double x, double y) { return std::bit_cast<std::uint64_t>(x) == std::bit_cast<std::uint64_t>(y); };
  // A constant base (no program): its components.
  const auto constant = [&](std::uint32_t n, S::PropertyId id) -> const Vec4* {
    const Source& src = nodes[n].base[std::size_t(id)];
    return src.v.program ? nullptr : &src.v.values;
  };
  // Whether a value's x and y are one expression's output, or one constant.
  const auto uniform = [&](S::Value type, const void* v) {
    switch (type) {
      case S::Value::Constant: {
        const auto* values = static_cast<const S::Constant*>(v)->values();
        return values && values->size() >= 2 && same_bits(values->Get(0), values->Get(1));
      }
      case S::Value::ExprRef: {
        const auto* o = static_cast<const S::ExprRef*>(v)->outputs();
        if (!o || o->size() < 2 || o->Get(0) >= graph.nodes.size() || o->Get(1) >= graph.nodes.size()) return false;
        if (o->Get(0) == o->Get(1)) return true;
        const ExprNode &x = graph.nodes[o->Get(0)], &y = graph.nodes[o->Get(1)];
        return x.op == ExprOp::Const && y.op == ExprOp::Const && same_bits(x.value, y.value);
      }
      case S::Value::FromCurrent:
        return true;  // the value before it, itself checked
      case S::Value::NONE:
        return false;
    }
    return false;
  };
  // Whether a Rotation value turns about z alone by structure: its x and y a constant 0 (a
  // Constant's components, or an expression's outputs that are Const nodes of 0). Slerp between
  // two such ends and their normalization keep x and y 0 (properties.cpp tween_value).
  const auto zero_xy = [&](S::Value type, const void* v) {
    switch (type) {
      case S::Value::Constant: {
        const auto* values = static_cast<const S::Constant*>(v)->values();
        return values && values->size() >= 2 && values->Get(0) == 0 && values->Get(1) == 0;
      }
      case S::Value::ExprRef: {
        const auto* o = static_cast<const S::ExprRef*>(v)->outputs();
        if (!o || o->size() < 2) return false;
        for (std::uint32_t j = 0; j < 2; ++j)
          if (o->Get(j) >= graph.nodes.size() || graph.nodes[o->Get(j)].op != ExprOp::Const ||
              graph.nodes[o->Get(j)].value != 0)
            return false;
        return true;
      }
      case S::Value::FromCurrent:
        return true;  // the value before it, itself checked
      case S::Value::NONE:
        return false;
    }
    return false;
  };
  // A turn about z alone at every instant (an Angle is one by definition): the base Rotation and
  // every clip of its track, a tween's ends or a progress or expression clip's value; a Spring's,
  // a StepClip's or a warp's is not checked by structure, and refused.
  const auto about_z = [&](std::uint32_t n) {
    const S::Property* r = prop(*comp->nodes()->Get(n), S::PropertyId::Rotation);
    if (r && !zero_xy(r->value_type(), r->value())) return false;
    if (const S::Track* t = written(n, S::PropertyId::Rotation))
      for (const S::Clip* clip : *t->clips()) switch (clip->content_type()) {
          case S::ClipContent::Tween: {
            const S::Tween& tw = *clip->content_as_Tween();
            if (!zero_xy(tw.from_type(), tw.from()) || !zero_xy(tw.to_type(), tw.to())) return false;
            break;
          }
          case S::ClipContent::ExprClip:
            if (!clip->content_as_ExprClip()->value() ||
                !zero_xy(S::Value::ExprRef, clip->content_as_ExprClip()->value()))
              return false;
            break;
          case S::ClipContent::ProgressClip:
            if (!clip->content_as_ProgressClip()->value() ||
                !zero_xy(S::Value::ExprRef, clip->content_as_ProgressClip()->value()))
              return false;
            break;
          case S::ClipContent::Spring:
          case S::ClipContent::StepClip:
          case S::ClipContent::WarpClip:
          case S::ClipContent::NONE:
            return false;
        }
    return true;
  };

  const auto unskewed = [&](std::uint32_t n) {
    const Vec4* k = constant(n, S::PropertyId::Skew);
    return k && (*k)[0] == 0 && (*k)[1] == 0 && (*k)[2] == 0 && !written(n, S::PropertyId::Skew);
  };

  // A Glyph's local transform takes in its selected item's linear part (scene.cpp local_of), a
  // magnification its own Scale does not state: refused by name rather than read off every item.
  const auto glyph = [&](std::uint32_t n) { return comp->nodes()->Get(n)->kind_type() == S::NodeKind::Glyph; };
  if (glyph(g))
    return group + " is a Glyph, whose transform takes in its selected typeset item's, which its scale does not "
                   "state; make the view group a Group";
  for (std::int32_t a = nodes[g].parent; a >= 0; a = nodes[std::size_t(a)].parent) {
    const std::uint32_t n = std::uint32_t(a);
    if (glyph(n))
      return group + " lies under " + name(n) + ", a Glyph, whose transform takes in its selected typeset item's, "
                     "which its scale does not state; take the view group out of the Glyph";
    const Vec4* ss = constant(n, S::PropertyId::StrokeScale);
    const Vec4* sc = constant(n, S::PropertyId::Scale);
    if (!ss || (*ss)[0] != 1 || written(n, S::PropertyId::StrokeScale))
      return group + " lies under " + name(n) + ", whose stroke_scale is not a constant 1" + kRemedy;
    if (!unskewed(n)) return group + " lies under " + name(n) + ", whose skew is not a constant 0" + kRemedy;
    if (!sc || std::abs((*sc)[0]) != 1 || std::abs((*sc)[1]) != 1 || written(n, S::PropertyId::Scale) || !about_z(n))
      return group + " lies under " + name(n) + ", whose scale or rotation is not a constant of magnification 1" +
             kRemedy;
  }
  if (!unskewed(g)) return group + "'s skew is not a constant 0" + kRemedy;
  if (!about_z(g))
    return group + "'s rotation is not a turn about z alone by structure (x and y a constant 0 in its base and in "
                   "every tween's ends and clip's value; a Spring or a StepClip is not checked)" + kRemedy;
  if (written(g, S::PropertyId::StrokeScale)) return group + "'s stroke_scale is written by a track" + kRemedy;
  const S::Property* sp = prop(gn, S::PropertyId::StrokeScale);
  const S::Track* scale_track = written(g, S::PropertyId::Scale);
  // The constant form: (c, c, z) and c or |c|, neither written.
  if (const Vec4 *ss = constant(g, S::PropertyId::StrokeScale), *sc = constant(g, S::PropertyId::Scale); ss && sc) {
    if (scale_track)
      return group + "'s stroke_scale is a constant while a track writes its scale" + kRemedy;
    if (!same_bits((*sc)[0], (*sc)[1]))
      return group + "'s scale is not uniform (its x and y differ)" + kRemedy;
    if ((*ss)[0] != (*sc)[0] && (*ss)[0] != std::abs((*sc)[0]))
      return group + "'s stroke_scale (" + std::to_string((*ss)[0]) + ") is not its scale's x (" +
             std::to_string((*sc)[0]) + ") or its magnitude" + kRemedy;
    return {};
  }
  // The read form: g or abs(g), a live read of the group's own Scale x.
  bool self_read = false;
  if (sp && sp->value_type() == S::Value::ExprRef) {
    const auto* o = sp->value_as_ExprRef()->outputs();
    if (o && o->size() == 1 && o->Get(0) < graph.nodes.size()) {
      const ExprNode* x = &graph.nodes[o->Get(0)];
      if (x->op == ExprOp::Abs && x->a < graph.nodes.size()) x = &graph.nodes[x->a];
      if (x->op == ExprOp::Read && x->index < reads.size()) {
        const ReadInfo& r = reads[x->index];
        self_read = r.node == g && r.channel == S::ReadChannel::Property && r.property == S::PropertyId::Scale &&
                    r.component == 0 && !r.captured;
      }
    }
  }
  if (!self_read)
    return group + "'s stroke_scale is neither a live read of its own scale's x (or the abs of one) nor a constant "
                   "equal to a constant uniform scale" + kRemedy;
  const S::Property* scale = prop(gn, S::PropertyId::Scale);
  if (scale && !uniform(scale->value_type(), scale->value()))
    return group + "'s base scale does not give x and y as one expression or one constant" + kRemedy;
  if (scale_track)
    for (std::uint32_t c = 0; c < scale_track->clips()->size(); ++c) {
      const S::Clip& clip = *scale_track->clips()->Get(c);
      bool ok = false;
      switch (clip.content_type()) {
        case S::ClipContent::Tween: {
          const S::Tween& t = *clip.content_as_Tween();
          ok = uniform(t.from_type(), t.from()) && uniform(t.to_type(), t.to());
          break;
        }
        case S::ClipContent::ExprClip:
          ok = clip.content_as_ExprClip()->value() && uniform(S::Value::ExprRef, clip.content_as_ExprClip()->value());
          break;
        case S::ClipContent::ProgressClip:
          ok = clip.content_as_ProgressClip()->value() &&
               uniform(S::Value::ExprRef, clip.content_as_ProgressClip()->value());
          break;
        case S::ClipContent::Spring:
        case S::ClipContent::StepClip:
        case S::ClipContent::WarpClip:
        case S::ClipContent::NONE:
          ok = false;
          break;
      }
      if (!ok)
        return group + "'s scale clip " + std::to_string(c) +
               " does not give x and y as one expression or one constant (a tween's ends, a progress or expression "
               "clip's value)" + kRemedy;
    }
  return {};
}

std::optional<std::vector<FootprintBox>> RangeEvaluator::Impl::footprint(std::uint32_t node, std::int64_t a,
                                                                         std::int64_t b, ir::Diagnostics& d) const {
  const RangeKey key{node, a, b};
  if (auto it = footprints.find(key); it != footprints.end()) return it->second;
  const Link link(chain, "the footprint of " + name(node));
  // The snapshot's draw tests (scene.h opacity_shows, fill_shows, stroke_shows), each
  // monotone in its inputs, asked of upper bounds: false there is false throughout.
  // NaN where the value can only be NaN.
  auto top = [](const Interval& v) { return v.empty() ? std::numeric_limits<double>::quiet_NaN() : v.hi; };
  std::vector<std::uint32_t> sub;
  subtree_of(node, content, sub);
  std::vector<FootprintBox> out;
  if (const std::vector<std::int64_t> at = turns(sub, a, b); !at.empty()) {  // as box(): each stretch by itself
    for (std::size_t k = 0; k <= at.size(); ++k) {
      const auto some = footprint(node, k ? at[k - 1] : a, k < at.size() ? at[k] : b, d);
      if (!some) return std::nullopt;
      for (FootprintBox f : *some) f.may_jump = true, out.push_back(f);
    }
    return footprints.emplace(key, std::move(out)).first->second;
  }
  // Answered in the view group's coordinates for a node below it (frame_of), so that neither a
  // point nor a stroke's reach reads the camera.
  const std::uint32_t stop = frame_of(node);
  // Each node's effective opacity (from the root, as presence is) and stroke scale (from below
  // `stop`): its parent's times its own.
  std::map<std::uint32_t, Interval> opacity, scales;
  for (std::uint32_t m : sub) {
    const auto drawn = drawing(m, a, b, d);
    if (!drawn) return std::nullopt;
    if (!*drawn) continue;
    const Drawing& n = **drawn;
    if (n.geo == Geo::Refused) return refuse(d, *n.refusal_code, m, name(m) + ": " + n.refusal), std::nullopt;
    if (n.geo == Geo::Lattice && n.lattice_moves) {
      // A member hidden over [a, b) draws nothing there, so it asks no footprint (V8's rule:
      // visible(), not a syntactic test, so a Visible track at 0 and a hidden ancestor count).
      const auto shown = visible(m, a, b, d);
      if (!shown) return std::nullopt;
      if (!shown->may) continue;
      return refuse(d, ir::code("LAYOUT_UNSUPPORTED"), m,
                    name(m) + ": a plane's grid is drawn for the camera's view: its finer levels fade in with the "
                             "magnification, and lines that follow the view go on without end, so no footprint "
                             "encloses them under every camera; take " +
                        (m == node ? std::string("it") : name(node)) + " off the avoider's obstacles"),
             std::nullopt;
    }
    const bool curve = n.geo == Geo::Curve;
    if (!curve && !n.has_points()) continue;
    if (nodes[m].embedding != S::Embedding::Screen)
      return unsupported(d, m, std::string("it is ") + S::EnumNameEmbedding(nodes[m].embedding) +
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
    {
      // scene.cpp's paint step: opacity = parent opacity * Opacity, down from the root.
      const auto o = inherited(m, S::PropertyId::Opacity, a, b, kWorldFrame, opacity, d);
      if (!o) return std::nullopt;
      jump = jump || o->may_jump;
      if (!opacity_shows(top(*o))) continue;
    }
    auto fo = value(m, S::PropertyId::FillOpacity);
    if (!fo) return std::nullopt;
    const bool fill = fill_shows(top(*fo));
    // The width the stroke is drawn at (drawn_stroke_width), which both the stroke test and the
    // reach are asked of; walked only where a stroke may draw on what the node itself holds, so
    // that a scale an ancestor holds (one this file refuses, say) never refuses a footprint no
    // stroke reaches: a stroke opacity the test rejects (its opacity half, stroke_shows at width
    // 1), or a StrokeWidth of 0 throughout (times any scale, 0 or NaN, which the test rejects too).
    auto own = value(m, S::PropertyId::StrokeWidth);
    if (!own) return std::nullopt;
    auto so = value(m, S::PropertyId::StrokeOpacity);
    if (!so) return std::nullopt;
    std::optional<Interval> width;
    bool stroke = false;
    if (stroke_shows(1, top(*so)) && !(own->lo == 0 && own->hi == 0 && !own->may_be_nan)) {
      width = drawn_stroke_width(m, a, b, stop, scales, d);
      if (!width) return std::nullopt;
      jump = jump || width->may_jump;
      // In the world, the snapshot's test itself. Below the view group the drawn width is this
      // times the group's factor (its magnification, by structure, with either sign), which f32
      // may round to 0 or past it: a stroke may show wherever the width may be other than 0
      // (a stroke a tiny zoom underflows, or a mirrored one hides, is counted).
      stroke = stop == kWorldFrame ? stroke_shows(top(*width), top(*so))
                                   : width->may_be_nan || width->empty() || width->lo != 0 || width->hi != 0;
    }
    if (!fill && !stroke) continue;
    // A stroke reaches half its drawn width from the path, in the answer's units whatever the
    // transform: the ruled proxy. A mitred corner's tip reaches further (range.h); the caller's
    // clearance margin stands in front of it.
    // - In the world only a positive width draws (the stroke test), so the upper end alone bounds
    //   the reach.
    // - Below the view group (stop) the snapshot draws f32(StrokeWidth * S), S the product of
    //   the StrokeScales from the root, in frame units, through the group's transform, a
    //   similarity of magnification |g| whose StrokeScale is g or |g| and whose ancestors add
    //   nothing (view_group_stroke_problem). In the group's units that is |StrokeWidth * B| (B
    //   the product below the group) times at most (1 + 2^-24) for the narrowing and (1 +
    //   2^-53) per product taken in another order, under (1 + 2^-22) for any tree under 2^28
    //   deep: the camera's own value is in none of it. A width f32 takes below its normal range
    //   or past its largest is the f32 narrowing range.h names.
    double reach = 0;
    if (stroke) {
      if (stop != kWorldFrame && !stroke_problem.empty())
        return unsupported(d, m, "its stroke's width under the view group is not known in the group's units: " +
                                     stroke_problem),
               std::nullopt;
      if (stop == kWorldFrame && (width->may_be_nan || !std::isfinite(width->hi)))
        return unsupported(d, m,
                           "its stroke's drawn width (its stroke_width times its inherited stroke_scale, as f32) may "
                           "be NaN or not finite over the range"),
               std::nullopt;
      if (stop != kWorldFrame &&
          (width->may_be_nan || width->empty() || !std::isfinite(width->lo) || !std::isfinite(width->hi)))
        return unsupported(d, m,
                           "its stroke's drawn width (its stroke_width times its stroke_scale below the view group) "
                           "may be NaN or not finite over the range"),
               std::nullopt;
      reach = stop == kWorldFrame
                  ? above(width->hi * 0.5)
                  : above(above(std::max(std::abs(width->lo), std::abs(width->hi)) * (1 + 0x1p-22)) * 0.5);
      double widest = n.widest;
      if (n.captured >= 0) {  // its matrix, and its widths, are the evaluator's own
        const LinearMatrix* made = outline(m, n, d);
        if (!made) return std::nullopt;
        widest = made->widest();
      }
      if (widest > 1) reach = above(reach * widest);
      if (!std::isfinite(reach))
        return unsupported(d, m, "its stroke's reach over the range is not finite"), std::nullopt;
    }
    auto w = world(m, stop, a, b, d);
    if (!w) return std::nullopt;
    jump = jump || std::any_of(w->begin(), w->end(), [](const Interval& v) { return v.may_jump; });
    RangePath p;
    if (curve) {
      // A function curve: chords sampled here, each within `mine` (local units) of the
      // curve, the evaluator's drawn chords within its frame tolerance of it (frame
      // units, through its own stretch); both carried into the box. Below the view group
      // `w` is the transform in the group's coordinates, so the chords and their slack are
      // those of the camera at the identity: they enclose the curve as authored, and playback's
      // own departure from it under another camera (its tolerance on screen) is range.h's
      // named exception.
      auto c = curve_chords(m, n, *w, d);
      if (!c) return std::nullopt;
      p.verbs = c->path->verbs;
      p.fixed = c->path->points;
      reach = above(reach + c->slack);
      if (!std::isfinite(reach)) return unsupported(d, m, "its curve's slack is not finite"), std::nullopt;
    } else if (!path_of(m, n, a, b, false, p, d)) {
      return std::nullopt;
    }
    // Boxes of the world points of local points [first, last), each inflated by the reach.
    bool ok = true;
    auto emit = [&](std::span<const std::size_t> at) {
      FootprintBox f{m, {kInf, kInf}, {-kInf, -kInf}, jump};
      for (std::size_t k : at) {
        if (p.missing(k)) continue;
        const Interval x = p.coordinate(2 * k), y = p.coordinate(2 * k + 1);
        f.may_jump = f.may_jump || x.may_jump || y.may_jump;
        for (std::size_t j = 0; j < 2; ++j) {
          const Interval v = add(add(mul((*w)[j], x), mul((*w)[4 + j], y)), (*w)[12 + j]);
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
    const std::size_t count = p.count();
    std::vector<std::size_t> at;
    if (fill) {
      // A fill covers what its outline encloses, inside the hull of every point.
      for (std::size_t k = 0; k < count; ++k) at.push_back(k);
      emit(at);
    } else if (n.geo == Geo::Sampled || curve) {
      // A polyline's chords in runs of kChordsPerRun, a run ending where the pen lifts.
      constexpr std::size_t kChordsPerRun = 8;
      for (std::size_t k = 0; k < count && ok; ++k) {
        if (p.verbs[k] == std::uint8_t(S::PathVerb::MoveTo) && !at.empty()) {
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
      for (std::uint8_t v : p.verbs) {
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
          broken = broken || p.missing(next + j);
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
  // read as both shown. A Glyph draws nothing at the empty choice (a Choice that is not an
  // integer k with 0 <= k < its choices), so it is always visible over a piece only where
  // its Choice is one such integer over all of it (cut at its track's steps too), and a PathSwitch as it. A node that may be
  // ordered by others hides where the parents of the one its Order picks do: it is not claimed always
  // visible over a piece unless its Order is one value there and picks none.
  std::vector<std::uint32_t> path;
  std::vector<std::int64_t> cuts = {a, b};
  for (std::int64_t i = node; i >= 0; i = nodes[std::size_t(i)].parent) {
    path.push_back(std::uint32_t(i));
    if (const std::int32_t k = nodes[std::size_t(i)].track[std::size_t(S::PropertyId::Visible)]; k >= 0)
      cut_between(tracks[std::size_t(k)], a, b, cuts);
  }
  const NodeInfo& own = nodes[node];
  const bool glyph = own.kind == S::NodeKind::Glyph, chooses = glyph || !own.alternates.empty();
  if (chooses)
    if (const std::int32_t k = nodes[node].track[std::size_t(S::PropertyId::Choice)]; k >= 0)
      cut_between(tracks[std::size_t(k)], a, b, cuts);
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
      if (const auto* by = comp->nodes()->Get(i)->order_by(); by && by->size() && always) {
        ir::Diagnostics why;
        const auto order = property(i, S::PropertyId::Order, cuts[p], cuts[p + 1], why);
        always = order && (*order)[0].is_point() && !(*order)[0].may_be_nan && (*order)[0].lo == 0;
      }
    }
    if (chooses && always) {
      // `may` does not read the Choice; where it is refused here, `always` is not claimed.
      ir::Diagnostics why;
      const auto c = property(node, S::PropertyId::Choice, cuts[p], cuts[p + 1], why);
      const Interval* x = c ? &(*c)[0] : nullptr;
      always = x && !x->empty() && !x->may_be_nan && x->is_point() &&
               (glyph ? glyph_choice(x->lo, own.choices) : slot_choice(x->lo, own.alternates.size()));
      out.may_jump = out.may_jump || !x || x->may_jump;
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

std::optional<RangeEvaluator> RangeEvaluator::create(const ir::Container& so_far, ir::Diagnostics& diagnostics) {
  auto impl = std::make_unique<Impl>();
  impl->container = &so_far;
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
  if (!origin) return e.box(node, t0, t1, false, e.frame_of(node), d);
  if (!e.trial_ok(node, *origin, d)) return std::nullopt;
  const Impl::TrialScope scope(e, node, *origin);
  return e.box(node, t0, t1, false, e.frame_of(node), d);
}

std::optional<std::array<Interval, 16>> RangeEvaluator::placed(std::uint32_t node, std::uint32_t from, std::int64_t t0, std::int64_t t1,
                                                              ir::Diagnostics& d) const {
  const Impl& e = *impl_;
  if (!e.range_ok(node, t0, t1, d)) return std::nullopt;
  if (from != kWorldFrame) {
    std::int64_t holds = from < e.nodes.size() ? std::int64_t(node) : -1;
    while (holds >= 0 && std::uint32_t(holds) != from) holds = e.nodes[std::size_t(holds)].parent;
    if (holds < 0) return e.invalid(d, node, "node " + std::to_string(from) + ", which it is to be seen from, doesn't hold it"), std::nullopt;
  }
  return e.world(node, from, t0, t1, d);
}

void RangeEvaluator::let_go(std::size_t most) {
  const Impl& e = *impl_;
  if (e.plain.props.size() + e.plain.locals.size() + e.plain.worlds.size() + e.plain.boxes.size() + e.footprints.size() + e.checked.size() <= most) return;
  e.plain.clear(), e.footprints.clear(), e.checked.clear(), e.trimmed_paths.clear();
}

RangeWork RangeEvaluator::work() const {
  RangeWork w = impl_->work;
  w.frames_held = impl_->last_state ? 1 : 0;
  w.reach_sets_held = impl_->trial_reach.size();
  return w;
}

/// The test's seam (range.h's friend): a clip's end as answers take it, for the
/// bit-for-bit comparison with clip_memo, which alone decides whether it ever holds.
struct RangeProbe {
  static std::optional<std::vector<double>> held_end(const RangeEvaluator& r, std::uint32_t track,
                                                     std::uint32_t clip, ir::Diagnostics& d);
};

std::optional<std::vector<double>> RangeProbe::held_end(const RangeEvaluator& r, std::uint32_t track,
                                                       std::uint32_t clip, ir::Diagnostics& d) {
  const RangeEvaluator::Impl& e = *r.impl_;
  if (track >= e.tracks.size() || clip >= e.tracks[track].eval.clips.size())
    return e.invalid(d, -1, "track " + std::to_string(track) + " clip " + std::to_string(clip) + " is out of range"),
           std::nullopt;
  const auto v = e.end_point(track, clip, d);
  if (!v) return std::nullopt;
  return std::vector<double>(v->begin(), v->begin() + e.tracks[track].eval.components);
}

std::optional<std::vector<FootprintBox>> RangeEvaluator::footprint(std::uint32_t node, std::int64_t t0,
                                                                   std::int64_t t1, ir::Diagnostics& d) const {
  const Impl& e = *impl_;
  if (!e.range_ok(node, t0, t1, d)) return std::nullopt;
  return e.footprint(node, t0, t1, d);
}

std::optional<Presence> RangeEvaluator::visible(std::uint32_t node, std::int64_t t0, std::int64_t t1,
                                                ir::Diagnostics& d, const std::array<Interval, 2>* origin) const {
  const Impl& e = *impl_;
  if (!e.range_ok(node, t0, t1, d)) return std::nullopt;
  if (!origin) return e.visible(node, t0, t1, d);
  if (!e.trial_ok(node, *origin, d)) return std::nullopt;
  const Impl::TrialScope scope(e, node, *origin);
  return e.visible(node, t0, t1, d);
}

bool RangeEvaluator::place(std::uint32_t node, std::span<const PlacedPose> poses, ir::Diagnostics& d,
                           std::span<const PlacedTravel> travels) {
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
  std::vector<Impl::NodeInfoTravel> moving = e.nodes[node].travels;
  for (const PlacedTravel& t : travels) {
    const S::Vec2 from(t.from[0], t.from[1]), to(t.to[0], t.to[1]);
    Impl::NodeInfoTravel tr;
    if (!e.travel(node, t.start, t.end, t.until, &from, &to, t.rate, tr, d)) return false;
    for (const auto& x : moving)
      if (tr.start < x.until && x.start < tr.until)
        return e.invalid(d, node, "two layout travels overlap at frame " + std::to_string(std::max(tr.start, x.start)));
    moving.push_back(std::move(tr));
  }
  if (poses.empty() && travels.empty()) return true;
  // What a package holding the rows would be refused for: a row on the view group or a node that
  // holds it (validate.cpp check_view_group), and bytes that are not what its hashes say (verified
  // by the caller's parse, or here once).
  if (e.view_group != kWorldFrame)
    for (std::int64_t n = e.view_group; n >= 0; n = e.nodes[std::size_t(n)].parent)
      if (std::uint32_t(n) == node)
        return e.invalid(d, node, "a layout row on the view group or a node that holds it: its transform is the "
                                  "camera's alone");
  if (!e.verified_full && e.container->verified != ir::Verify::Full) {
    if (!ir::parse_container(e.container->file, ir::Verify::Full, d)) return false;
  }
  e.verified_full = true;
  for (const PlacedPose& p : poses) list.push_back({p.frame, p.origin});
  std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  std::stable_sort(moving.begin(), moving.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
  e.nodes[node].travels = std::move(moving);
  if (std::find(e.placed.begin(), e.placed.end(), node) == e.placed.end()) e.placed.push_back(node);
  if (e.scene) e.lay_out(node);
  e.forget(node);  // whatever reads the node, transitively, may change
  return true;
}

}  // namespace palladion::eval
