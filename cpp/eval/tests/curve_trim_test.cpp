// A ParametricCurve's trim measured on its parameter (package.fbs TrimMode, C3 V7's plot reveal):
// cut from the sampling the evaluator keeps (path_ops.h apply_curve_ops), refused under a warp
// (PLOT_TRIM_UNDER_WARP). The properties are checked against the curve itself, evaluated in
// float64 by the node's own program under each instant's context, never against bytes alone.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

#include "../src/scene_impl.h"
#include "palladion/curve/trim.h"
#include "palladion/eval/path_ops.h"
#include "palladion/eval/plot.h"
#include "palladion/ir/self_check.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using C = S::ReadChannel;
using V = S::PathVerb;
using XY = std::array<double, 2>;

E read(Package& s, std::uint32_t node, C channel, std::uint32_t component, P property = P::Translation) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = channel;
  r->property = property;
  r->component = component;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}

std::uint32_t tracker(Package& s) {
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  return s.add(std::move(k), 0, "Tracker");
}

/// A WarpClip whose map is (x, y): expressions of Param 0 (progress) and Params 1, 2 (the point).
std::uint32_t warp(Package& s, std::uint32_t node, std::uint32_t interval, E x, E y) {
  S::WarpClipT w;
  w.map = std::make_unique<S::ExprRefT>();
  w.map->outputs = {x.id, y.id};
  S::ClipContentUnion u;
  u.Set(std::move(w));
  return s.clip(node, P::Geometry, interval, std::move(u));
}

/// The frame tolerance in a curve's local units, as run_geometry takes it for a node whose world
/// stretch is `stretch`.
double tolerance_of(const SceneEvaluator& e, double stretch = 1) {
  int exponent = 0;
  std::frexp(impl_of(e).curve_tolerance / stretch, &exponent);
  return std::ldexp(1.0, exponent - 1);
}

/// The node's curve at parameter t under `scene`'s context (its reads), in float64.
XY curve_at(const SceneEvaluator& e, std::uint32_t node, const EvaluatedScene& scene, double t) {
  XY xy{};
  const double param[1] = {t};
  impl_of(e).nodes[node].curve->evaluate(Point{FrameGrid::seconds(scene.time), param, scene.reads},
                                         std::span<double>(xy.data(), 2));
  return xy;
}

double distance(const XY& a, const XY& b) { return std::hypot(a[0] - b[0], a[1] - b[1]); }

/// A point's distance from a path's segments (and lone points), each cubic taken as chords.
double to_polyline(const XY& q, const EvaluatedPath& path) {
  const EvaluatedPath p = in_chords(path, 32);
  double best = std::numeric_limits<double>::infinity();
  for (std::size_t k = 0; k < p.verbs.size(); ++k) {
    const XY b{p.points[2 * k], p.points[2 * k + 1]};
    if (p.verbs[k] == std::uint8_t(V::MoveTo)) {
      best = std::min(best, distance(q, b));
      continue;
    }
    const XY a{p.points[2 * k - 2], p.points[2 * k - 1]};
    const double dx = b[0] - a[0], dy = b[1] - a[1], l2 = dx * dx + dy * dy;
    const double u = l2 > 0 ? std::clamp(((q[0] - a[0]) * dx + (q[1] - a[1]) * dy) / l2, 0.0, 1.0) : 0.0;
    best = std::min(best, distance(q, {a[0] + u * dx, a[1] + u * dy}));
  }
  return best;
}

XY first_point(const EvaluatedPath& p) { return {p.points[0], p.points[1]}; }
XY last_point(const EvaluatedPath& p) { return {p.points[p.points.size() - 2], p.points.back()}; }
std::size_t runs(const EvaluatedPath& p) {
  return std::size_t(std::count(p.verbs.begin(), p.verbs.end(), std::uint8_t(V::MoveTo)));
}

std::shared_ptr<const EvaluatedPath> path_at(const SceneEvaluator& e, std::uint32_t node, std::int64_t frame) {
  return e.evaluate(e.grid().frame_start(frame)).nodes[node].geometry.path;
}

/// A curve with a constant trim (a base value of each end), alone in a 10-frame scene.
struct Trimmed {
  Package s;
  std::uint32_t plot = 0;
  std::unique_ptr<Built> built;
  std::optional<SceneEvaluator> e;
  template <class F>
  Trimmed(F make, double t0, double t1, double a, double b) {
    s.t().root = s.seq({s.frames(10)});
    const E t = s.b.param(0);
    const auto [x, y] = make(s, t);
    plot = s.curve(0, x, y, t0, t1);
    s.base(plot, P::TrimStart, constant({a}));
    s.base(plot, P::TrimEnd, constant({b}));
    built = build(s);
    if (built) e = evaluator(*built);
  }
  EvaluatedScene scene() const { return e->evaluate(0); }
};

/// The properties of B3 for one constant trim (a, b): each end within the tolerance of the curve's
/// point at t(a) and t(b); every one of 4,000 points of the curve over [t(a), t(b)] within the
/// tolerance of the drawn polyline; the drawn vertices between the ends are a run of the whole
/// sampling's own, in its order.
template <class F>
void expect_visible_part(F make, double t0, double t1, double a, double b, const char* what) {
  SCOPED_TRACE(what);
  Trimmed cut(make, t0, t1, a, b), whole(make, t0, t1, 0, 1);
  ASSERT_TRUE(cut.e && whole.e);
  const EvaluatedScene sc = cut.scene();
  const EvaluatedPath& got = *sc.nodes[cut.plot].geometry.path;
  const EvaluatedPath& all = *whole.scene().nodes[whole.plot].geometry.path;
  ASSERT_TRUE(got.complete);
  ASSERT_GE(got.verbs.size(), 2u);
  const double tol = tolerance_of(*cut.e);
  const double ta = curve_param(a, t0, t1), tb = curve_param(b, t0, t1);
  EXPECT_LE(distance(first_point(got), curve_at(*cut.e, cut.plot, sc, ta)), tol) << "start, s = " << a;
  EXPECT_LE(distance(last_point(got), curve_at(*cut.e, cut.plot, sc, tb)), tol) << "end, s = " << b;
  double worst = 0;
  const EvaluatedPath fine = in_chords(got, 256);
  for (int k = 0; k <= 4000; ++k) {
    const double t = ta + (tb - ta) * (k / 4000.0);
    worst = std::max(worst, to_polyline(curve_at(*cut.e, cut.plot, sc, t), fine));
  }
  EXPECT_LE(worst, tol) << "a point of the curve over the interval is off the drawn part";
  // The interior: a contiguous run of the whole sampling's vertices, in order.
  if (got.verbs.size() > 2) {
    const EvaluatedPath part = in_chords(got), ends = in_chords(all);
    const std::vector<double> inner(part.points.begin() + 2, part.points.end() - 2);
    const auto at = std::search(ends.points.begin(), ends.points.end(), inner.begin(), inner.end());
    EXPECT_NE(at, ends.points.end()) << "the interior vertices are not the sampling's own, in order";
  }
}

// ------------------------------------------------------------------ the sampler's parameters

TEST(CurveTrim, TheSamplerRecordsEachVertexParameter) {
  // Parallel to the vertices, the curve's own point at each, monotone in the range's direction
  // across a pole's pieces too, ending on the authored numbers.
  Builder b;
  const E t = b.param(0);
  auto program_of = [&](E x, E y) {
    std::string error;
    const std::uint32_t out[2] = {x.id, y.id};
    auto program = Program::compile(b.graph, out, 1, error);
    EXPECT_TRUE(program) << error;
    return program;
  };
  struct Case {
    E x, y;
    double t0, t1;
    std::size_t pieces;
  };
  const Case cases[] = {{t, sin(t * 3.0), -3, 3, 1}, {t, sin(t * 3.0), 3, -3, 1}, {t, 1.0 / (t - 0.5), 0, 1, 2}};
  for (const Case& c : cases) {
    const auto program = program_of(c.x, c.y);
    ASSERT_TRUE(program);
    std::vector<double> params;
    const EvaluatedPath p = sample_curve(*program, c.t0, c.t1, 0, {}, 0x1p-10, &params);
    ASSERT_EQ(params.size(), p.verbs.size());
    EXPECT_EQ(runs(p), c.pieces);
    EXPECT_EQ(params.front(), c.t0);
    EXPECT_EQ(params.back(), c.t1);
    for (std::size_t k = 0; k < params.size(); ++k) {
      if (k) EXPECT_TRUE(c.t0 < c.t1 ? params[k - 1] < params[k] : params[k - 1] > params[k]) << k;
      XY xy{};
      const double param[1] = {params[k]};
      program->evaluate(Point{0, param, {}}, std::span<double>(xy.data(), 2));
      EXPECT_DOUBLE_EQ(xy[0], p.points[2 * k]) << k;
      EXPECT_DOUBLE_EQ(xy[1], p.points[2 * k + 1]) << k;
    }
    // The same bytes with or without the parameters.
    const EvaluatedPath plain = sample_curve(*program, c.t0, c.t1, 0, {}, 0x1p-10);
    EXPECT_EQ(plain.points, p.points);
    EXPECT_EQ(plain.verbs, p.verbs);
  }
}

// ------------------------------------------------------------------ cost (B1) and the moving trim

/// A reveal: TrimEnd tweened from 0 to 1 over frames [0, 60) of a constant curve, with nothing
/// else moving unless `parent_move` sets a tween of the parent (a pan or a zoom).
struct Reveal {
  Package s;
  std::uint32_t parent = 0, plot = 0;
  std::unique_ptr<Built> built;
  explicit Reveal(bool revealed = true, int parent_move = 0) {
    const auto iv = s.frames(60);
    s.t().root = s.seq({iv, s.frames(10)});
    parent = s.group();
    if (parent_move == 1) s.tween(parent, P::Translation, iv, constant({0, 0, 0}), constant({3, 1, 0}));
    if (parent_move == 2) s.tween(parent, P::Scale, iv, constant({1, 1, 1}), constant({4, 4, 1}));
    const E t = s.b.param(0);
    plot = s.curve(parent, t * 2.0 - 2.0, t * t * 0.75 - 1.5, 0, 2);
    if (revealed) s.tween(plot, P::TrimEnd, iv, constant({0}), constant({1}));
    built = build(s);
  }
};

TEST(CurveTrim, AMovingTrimCutsTheKeptSamplingFrameByFrame) {
  // The trim moves and nothing else does: ops.any holds for the node (its trim is tracked), the
  // cut changes at every frame of the reveal, every frame equals a fresh evaluator's, and after
  // the first frame no frame samples the curve, at 1 and at 8 shutter steps.
  for (std::uint32_t steps : {1u, 8u}) {
    SCOPED_TRACE(steps);
    Reveal r;
    ASSERT_TRUE(r.built);
    auto e = evaluator(*r.built);
    ASSERT_TRUE(e);
    EXPECT_TRUE(impl_of(*e).nodes[r.plot].ops.any);
    EXPECT_EQ(impl_of(*e).nodes[r.plot].ops.mode, curve::TrimMode::Proportion);
    snapshot_of(*e, 0, steps);
    const std::uint64_t after_first = curve_samplings();
    std::vector<double> previous;
    for (std::int64_t f = 1; f <= 60; ++f) {
      snapshot_of(*e, f, steps);
      const auto got = path_at(*e, r.plot, f);
      ASSERT_TRUE(got);
      EXPECT_NE(got->points, previous) << "the cut moves at frame " << f;
      previous = got->points;
      auto fresh = evaluator(*r.built);
      EXPECT_EQ(snapshot_of(*e, f, steps), snapshot_of(*fresh, f, steps)) << f;
    }
    // The fresh evaluators sampled; this one did not: count it alone.
    auto again = evaluator(*r.built);
    snapshot_of(*again, 0, steps);
    const std::uint64_t first = curve_samplings();
    for (std::int64_t f = 1; f <= 60; ++f) snapshot_of(*again, f, steps);
    EXPECT_EQ(curve_samplings(), first) << "a frame of the reveal sampled the curve";
    (void)after_first;
  }
}

TEST(CurveTrim, UnderAPanNoSamplingAndUnderAZoomOnePerExponentAsUnrevealed) {
  // The reveal samples exactly what the same plot never revealed samples: none under a pan, one
  // per tolerance exponent met under a zoom.
  for (int move : {1, 2}) {
    SCOPED_TRACE(move == 1 ? "pan" : "zoom");
    auto count = [&](bool revealed) {
      Reveal r(revealed, move);
      auto e = evaluator(*r.built);
      const std::uint64_t before = curve_samplings();
      for (std::int64_t f = 0; f <= 60; ++f) snapshot_of(*e, f, 2);
      return curve_samplings() - before;
    };
    const std::uint64_t revealed = count(true), unrevealed = count(false);
    EXPECT_EQ(revealed, unrevealed);
    // A zoom to 4x meets two exponents past its start, where no step stands; the self-check evaluates the start too.
    EXPECT_EQ(revealed, move == 1 ? 1u : ir::self_check() ? 3u : 2u);
  }
}

// ------------------------------------------------------------------ the visible part (B3, B6)

TEST(CurveTrim, TheVisibleRangeIsCompleteInOrderAndEndsWhereItShould) {
  auto sine = [](Package&, E t) { return std::pair{t, sin(t)}; };
  auto parabola = [](Package&, E t) { return std::pair{t * 2.0 - 2.0, t * t * 0.75 - 1.5}; };
  // A line traversed unevenly, where the chord's linear share would drift (page 5.2).
  auto uneven = [](Package&, E t) { return std::pair{t * t * t * t * t * t * t * t * 10.0 - 5.0, t * 0.5}; };
  for (auto [a, b] : {std::pair{0.0, 0.1}, {0.0, 0.5}, {0.25, 0.75}, {0.37, 1.0}, {0.9, 1.0}}) {
    expect_visible_part(sine, -3, 3, a, b, "sin");
    expect_visible_part(parabola, 0, 2, a, b, "parabola");
    expect_visible_part(uneven, 0, 1, a, b, "uneven");
  }
}

TEST(CurveTrim, EqualEndsAreTheCurvesOnePointAndAReadTakesIt) {
  // At (0, 0) the start vertex itself, at (0.5, 0.5) the curve's point at t(0.5): two coincident
  // points; a box read of the node reads that point.
  for (double s : {0.0, 0.5}) {
    Trimmed c([](Package&, E t) { return std::pair{t, sin(t)}; }, -3, 3, s, s);
    ASSERT_TRUE(c.e);
    const EvaluatedScene sc = c.scene();
    const EvaluatedPath& p = *sc.nodes[c.plot].geometry.path;
    ASSERT_EQ(p.verbs, (std::vector<std::uint8_t>{std::uint8_t(V::MoveTo), std::uint8_t(V::LineTo)}));
    EXPECT_EQ(first_point(p), last_point(p));
    const XY want = curve_at(*c.e, c.plot, sc, curve_param(s, -3, 3));
    if (s == 0) EXPECT_EQ(first_point(p), want);
    EXPECT_LE(distance(first_point(p), want), tolerance_of(*c.e));
  }
  // A dot placed on the box: its translation reads the box's min x, at the point.
  Package s;
  s.t().root = s.seq({s.frames(5)});
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t, sin(t), -3, 3);
  s.base(plot, P::TrimEnd, constant({0}));
  const auto dot = s.path(0, unit_square());
  s.base(dot, P::Translation, expr({read(s, plot, C::AnchorBox, 0).id, read(s, plot, C::AnchorBox, 1).id,
                                     s.b.constant(0).id}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  const EvaluatedScene sc = e->evaluate(0);
  EXPECT_EQ(sc.nodes[dot].properties[std::size_t(P::Translation)][0], -3.0);
  EXPECT_EQ(sc.nodes[dot].properties[std::size_t(P::Translation)][1], std::sin(-3.0));
}

TEST(CurveTrim, AReversedRangeIsTheEqualRangeAtItsStartAndAReadTakesIt) {
  // After the clamp, TrimEnd < TrimStart is drawn and read as TrimEnd = TrimStart (package.fbs
  // TrimMode, C3 V1): the verbs of the equal ends at the clamped start, and their points numerically
  // equal, on a range given either way.
  auto sine = [](Package&, E t) { return std::pair{t, sin(t)}; };
  for (auto [t0, t1] : {std::pair{-3.0, 3.0}, {3.0, -3.0}}) {
    for (auto [a, b] : {std::pair{0.5, 0.2}, {0.0, -1.0}, {1.5, 0.8}, {0.7, 0.0}}) {
      SCOPED_TRACE(std::to_string(t0) + " " + std::to_string(a) + " " + std::to_string(b));
      const double start = std::clamp(a, 0.0, 1.0);
      Trimmed reversed(sine, t0, t1, a, b), equal(sine, t0, t1, start, start);
      ASSERT_TRUE(reversed.e && equal.e);
      const EvaluatedScene r = reversed.scene(), q = equal.scene();
      const EvaluatedPath& got = *r.nodes[reversed.plot].geometry.path;
      const EvaluatedPath& want = *q.nodes[equal.plot].geometry.path;
      EXPECT_TRUE(got.complete);
      ASSERT_EQ(got.verbs, (std::vector<std::uint8_t>{std::uint8_t(V::MoveTo), std::uint8_t(V::LineTo)}));
      EXPECT_EQ(got.verbs, want.verbs);
      EXPECT_EQ(got.points, want.points);
    }
  }
  // A dot placed on the box of a curve trimmed (1, 0.25): it reads the curve's end point.
  Package s;
  s.t().root = s.seq({s.frames(5)});
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t, sin(t), -3, 3);
  s.base(plot, P::TrimStart, constant({1}));
  s.base(plot, P::TrimEnd, constant({0.25}));
  const auto dot = s.path(0, unit_square());
  s.base(dot, P::Translation, expr({read(s, plot, C::AnchorBox, 0).id, read(s, plot, C::AnchorBox, 1).id,
                                     s.b.constant(0).id}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  const EvaluatedScene sc = e->evaluate(0);
  EXPECT_EQ(sc.nodes[dot].properties[std::size_t(P::Translation)][0], 3.0);
  EXPECT_EQ(sc.nodes[dot].properties[std::size_t(P::Translation)][1], std::sin(3.0));
}

TEST(CurveTrim, AnEndInABreakTakesTheNeighbouringPiecesEnd) {
  // 1/(t - 1/2) on [0, 1]: two pieces either side of the pole at t = 1/2, which t(0.5) falls in.
  auto pole = [](Package&, E t) { return std::pair{t, 1.0 / (t - 0.5)}; };
  Trimmed whole(pole, 0, 1, 0, 1);
  ASSERT_TRUE(whole.e);
  const EvaluatedPath all = in_chords(*whole.scene().nodes[whole.plot].geometry.path);
  ASSERT_EQ(runs(all), 2u);
  const std::size_t second = std::size_t(std::find(all.verbs.begin() + 1, all.verbs.end(), std::uint8_t(V::MoveTo)) -
                                         all.verbs.begin());
  const XY end_before{all.points[2 * second - 2], all.points[2 * second - 1]};
  const XY start_after{all.points[2 * second], all.points[2 * second + 1]};
  {
    Trimmed c(pole, 0, 1, 0, 0.5);  // the end in the break: the last point of the piece before
    const EvaluatedPath& p = *c.scene().nodes[c.plot].geometry.path;
    EXPECT_EQ(runs(p), 1u);
    EXPECT_EQ(last_point(p), end_before);
  }
  {
    Trimmed c(pole, 0, 1, 0.5, 1);  // the start in the break: the first point of the piece after
    const EvaluatedPath& p = *c.scene().nodes[c.plot].geometry.path;
    EXPECT_EQ(runs(p), 1u);
    EXPECT_EQ(first_point(p), start_after);
    EXPECT_EQ(last_point(p), last_point(all));
  }
  {
    Trimmed c(pole, 0, 1, 0.5, 0.5);  // both in it: the point that ends the piece before
    const EvaluatedPath& p = *c.scene().nodes[c.plot].geometry.path;
    ASSERT_EQ(p.verbs.size(), 2u);
    EXPECT_EQ(first_point(p), end_before);
    EXPECT_EQ(last_point(p), end_before);
  }
  {
    Trimmed c(pole, 0, 1, 0.25, 0.75);  // across it: the break is the visible part's, nothing inside it
    const EvaluatedPath p = in_chords(*c.scene().nodes[c.plot].geometry.path);
    EXPECT_EQ(runs(p), 2u);
    const std::size_t k = std::size_t(std::find(p.verbs.begin() + 1, p.verbs.end(), std::uint8_t(V::MoveTo)) -
                                      p.verbs.begin());
    EXPECT_EQ(XY({p.points[2 * k - 2], p.points[2 * k - 1]}), end_before);
    EXPECT_EQ(XY({p.points[2 * k], p.points[2 * k + 1]}), start_after);
  }
}

// The exact parameter ends of every run on a graph whose x is Param 0.
std::vector<double> run_ends(const EvaluatedPath& path) {
  const EvaluatedPath p = in_chords(path);
  std::vector<double> ends;
  for (std::size_t k = 0; k < p.verbs.size(); ++k) {
    if (p.verbs[k] == std::uint8_t(V::MoveTo)) {
      if (k) ends.push_back(p.points[2 * k - 2]);
      ends.push_back(p.points[2 * k]);
    }
  }
  if (!p.verbs.empty()) ends.push_back(last_point(p)[0]);
  return ends;
}

TEST(CurveCuts, ZoomSeekAndRetrimALiveDescendingGraph) {
  Package s;
  const auto iv = s.frames(16);
  s.t().root = s.seq({iv, s.frames(1)});
  const auto g = s.group(), w = tracker(s);
  s.tween(g, P::Scale, iv, constant({1, 1, 1}), constant({32, 32, 1}));
  s.tween(w, P::Value, iv, constant({1, 0}), constant({3, 0}));
  const E t = s.b.param(0);
  const auto plot = s.curve(g, t, read(s, w, C::Property, 0, P::Value) * t * t, 1, -1,
                            {-0.625, -0.375, 0.125, 0.375});
  s.tween(plot, P::TrimEnd, iv, constant({0}), constant({1}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (int f : {16, 6, 12, 16}) {
    SCOPED_TRACE(f);
    const auto p = path_at(*e, plot, f);
    ASSERT_TRUE(p && p->complete);
    std::vector<double> expected{1, 0.375};
    if (f >= 12) expected.insert(expected.end(), {0.125, -0.375});
    if (f == 16) expected.insert(expected.end(), {-0.625, -1});
    EXPECT_EQ(run_ends(*p), expected);
    EXPECT_EQ(last_point(*p)[1], (1 + f / 8.0) * expected.back() * expected.back());
    auto fresh = evaluator(*built);
    ASSERT_TRUE(fresh);
    EXPECT_EQ(snapshot_of(*e, f), snapshot_of(*fresh, f));
  }
}

TEST(CurveCuts, InsideOneGapUsesThePreviousRunElseTheNext) {
  Package s;
  s.t().root = s.seq({s.frames(1)});
  const E t = s.b.param(0);
  const auto up = s.curve(0, t, t, -1, 1, {-0.5, 0.5});
  const auto down = s.curve(0, t, t, 1, -1, {-0.5, 0.5});
  const auto no_before = s.curve(0, t, sqrt(t), -1, 1, {-0.5, 0.5});
  for (auto n : {up, down, no_before}) {
    s.base(n, P::TrimStart, constant({0.375}));
    s.base(n, P::TrimEnd, constant({0.625}));
  }
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (auto n : {up, down, no_before}) {
    const auto p = path_at(*e, n, 0);
    ASSERT_TRUE(p && p->complete);
    ASSERT_EQ(p->verbs.size(), 2u);
    EXPECT_EQ(first_point(*p), last_point(*p));
    EXPECT_EQ(first_point(*p)[0], n == up ? -0.5 : 0.5);
  }
}

TEST(CurveCuts, ADeclaredEndThatJumpsFromTheRetainedSideIsADot) {
  // Mirror the parameter to exercise both sides of a gap in the ascending break search.
  Package s;
  const auto iv = s.frames(1);
  s.t().root = s.seq({iv, s.frames(1)});
  const E t = s.b.param(0);
  const auto up = s.curve(0, t, floor(t), 0, 2, {1, 1.5});
  const auto down = s.curve(0, -t, floor(-t), 0, -2, {-1.5, -1});
  for (auto n : {up, down}) s.tween(n, P::TrimEnd, iv, constant({1}), constant({0.625}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (auto n : {up, down}) {
    SCOPED_TRACE(n);
    const auto whole = path_at(*e, n, 0), trim = path_at(*e, n, 1);
    ASSERT_TRUE(whole && whole->complete && trim && trim->complete);
    ASSERT_GE(trim->verbs.size(), 2u);
    EXPECT_EQ(last_point(*trim), XY({1, 1}));  // trim ends inside the gap
    const auto ends = run_ends(*whole);
    ASSERT_EQ(ends.size(), 6u);
    EXPECT_LT(ends[1], 1);
    EXPECT_EQ(ends[2], 1);
    EXPECT_EQ(ends[3], 1);
    EXPECT_EQ(ends[4], 1.5);
    EXPECT_LT(ends[5], 2);  // an automatic jump, not a declared endpoint
    EXPECT_EQ(run_ends(*trim), (std::vector<double>{0, ends[1], 1, 1}));
    EXPECT_EQ(to_polyline({1, 1}, *whole), 0);
    EXPECT_GT(to_polyline({1, 0.5}, *whole), 0.4);  // no vertical chord across the jump
  }
}

TEST(CurveCuts, AdjacentDeclaredEndsSurviveAnEntirelyUnresolvedSpan) {
  // There is no double to bisect at. Both sides of the jump are isolated vertices.
  Package s;
  s.t().root = s.seq({s.frames(1)});
  const E t = s.b.param(0);
  const double before = std::nextafter(1.0, 0.0);
  const auto plot = s.curve(0, t, floor(t), 0, 2, {0.5, before, 1, 1.5});
  s.base(plot, P::TrimStart, constant({0.375}));
  s.base(plot, P::TrimEnd, constant({0.625}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto p = path_at(*e, plot, 0);
  ASSERT_TRUE(p && p->complete);
  EXPECT_EQ(p->verbs, (std::vector<std::uint8_t>{std::uint8_t(V::MoveTo), std::uint8_t(V::LineTo),
                                                 std::uint8_t(V::MoveTo), std::uint8_t(V::LineTo)}));
  EXPECT_EQ(p->points, (std::vector<double>{before, 0, before, 0, 1, 1, 1, 1}));
}

TEST(CurveCuts, ADeclaredEndAtAPoleStaysExcluded) {
  Package s;
  s.t().root = s.seq({s.frames(1)});
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t, 1.0 / (t - 1), 0, 2, {1, 1.5});
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto p = path_at(*e, plot, 0);
  ASSERT_TRUE(p && p->complete);
  const auto ends = run_ends(*p);
  ASSERT_EQ(ends.size(), 4u);
  EXPECT_LT(ends[1], 1);
  EXPECT_EQ(ends[2], 1.5);
  for (double value : p->points) EXPECT_TRUE(std::isfinite(value));
}

TEST(CurveCuts, OnlyRetainedSpansSpendBreakSearchAndTheyKeepTheirOwnBreaks) {
  // Thousands of jumps inside the gap would exhaust the break search. One pole outside remains.
  Package s;
  s.t().root = s.seq({s.frames(1)});
  const E t = s.b.param(0);
  const E stairs = floor(min(max(t, s.b.constant(-0.2)), s.b.constant(0.2)) * 8192.0 + 0.5);
  const auto plot = s.curve(0, t, stairs / 8192.0 + 1.0 / (t - 0.75), -1, 1, {-0.25, 0.25});
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto p = path_at(*e, plot, 0);
  ASSERT_TRUE(p && p->complete);
  const auto ends = run_ends(*p);
  ASSERT_EQ(ends.size(), 6u);
  EXPECT_EQ(ends[1], -0.25);
  EXPECT_EQ(ends[2], 0.25);
  EXPECT_LT(ends[3], 0.75);
  EXPECT_GT(ends[4], 0.75);
  EXPECT_LT(ends[4] - ends[3], 1e-8);
}

TEST(CurveCuts, AnIncompleteWholeResamplesOnlyVisiblePiecesIncludingIsolatedEnds) {
  // The oscillation after t = 1/2 exhausts the whole sampling. Resampling [a,b] must still obey the
  // gap, even when only a single point is left of either run.
  Package s;
  const auto iv = s.frames(8);
  s.t().root = s.seq({iv, s.frames(1)});
  const E t = s.b.param(0);
  const E y = sin(max(t - 0.5, s.b.constant(0)) * std::ldexp(std::numbers::pi, 20));
  const auto plot = s.curve(0, t, y, 0, 1, {0.125, 0.375});
  s.tween(plot, P::TrimStart, iv, constant({0}), constant({0.25}));
  s.tween(plot, P::TrimEnd, iv, constant({0.5}), constant({0.25}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto before = curve_samplings();
  const auto both = path_at(*e, plot, 0);
  ASSERT_TRUE(both && both->complete);
  EXPECT_GT(curve_samplings() - before, 1u);  // reached the incomplete-path fallback
  EXPECT_EQ(run_ends(*both), (std::vector<double>{0, 0.125, 0.375, 0.5}));
  const auto edges = path_at(*e, plot, 4);
  ASSERT_TRUE(edges && edges->complete);
  EXPECT_EQ(edges->verbs, (std::vector<std::uint8_t>{std::uint8_t(V::MoveTo), std::uint8_t(V::LineTo),
                                                     std::uint8_t(V::MoveTo), std::uint8_t(V::LineTo)}));
  EXPECT_EQ(run_ends(*edges), (std::vector<double>{0.125, 0.125, 0.375, 0.375}));
  for (int f : {6, 8}) {
    const auto dot = path_at(*e, plot, f);
    ASSERT_TRUE(dot && dot->complete);
    EXPECT_EQ(dot->verbs.size(), 2u);
    EXPECT_EQ(run_ends(*dot), (std::vector<double>{0.125, 0.125})) << f;
  }
}

TEST(CurveTrim, TheRangesEndsAreItsAuthoredNumbers) {
  // A descending range reveals from its first parameter.
  {
    Trimmed c([](Package&, E t) { return std::pair{t, t * t}; }, 1, -1, 0, 0.25);
    ASSERT_TRUE(c.e);
    const EvaluatedScene sc = c.scene();
    const EvaluatedPath& p = *sc.nodes[c.plot].geometry.path;
    EXPECT_EQ(first_point(p), XY({1.0, 1.0}));
    EXPECT_LE(distance(last_point(p), XY({0.5, 0.25})), tolerance_of(*c.e));
  }
  // On [-1e16, 1], t_min + 1 (t_max - t_min) is 0; s = 1 is the authored 1, with a start above 0.
  {
    auto f = [](Package&, E t) { return std::pair{t * 1e-16, t * 0.0}; };
    Trimmed c(f, -1e16, 1, 0.5, 1);
    ASSERT_TRUE(c.e);
    const EvaluatedScene sc = c.scene();
    const EvaluatedPath& p = *sc.nodes[c.plot].geometry.path;
    EXPECT_EQ(last_point(p), curve_at(*c.e, c.plot, sc, 1.0));
    EXPECT_EQ(last_point(p)[0], 1e-16);
  }
  // A zero span: every s is its one parameter (the whole curve samples to no point, as on trunk).
  {
    Trimmed c([](Package&, E t) { return std::pair{t, t * t}; }, 0.3, 0.3, 0.2, 0.6);
    ASSERT_TRUE(c.e);
    const EvaluatedScene sc = c.scene();
    const EvaluatedPath& p = *sc.nodes[c.plot].geometry.path;
    ASSERT_EQ(p.verbs, (std::vector<std::uint8_t>{std::uint8_t(V::MoveTo), std::uint8_t(V::LineTo)}));
    EXPECT_EQ(first_point(p), XY({0.3, 0.3 * 0.3}));
    EXPECT_EQ(last_point(p), XY({0.3, 0.3 * 0.3}));
    Trimmed w([](Package&, E t) { return std::pair{t, t * t}; }, 0.3, 0.3, 0, 1);
    EXPECT_TRUE(w.scene().nodes[w.plot].geometry.path->verbs.empty());
  }
}

TEST(CurveTrim, TwoFunctionsWithOneSamplingsBytesAreEachCutByTheirOwn) {
  // Ruling 1's function: x = 8t - 4 + w max(0, min(t, 1/64 - t)), y = 0, w a tracker from 0 to 4.
  // At every w the sampling is the same 65 points, bit for bit; the function at t = 1/128 is
  // -3.9375 at w = 0 and -3.90625 at w = 4. The trim ends there: each frame's end is its own
  // function's, and a walk forward, one in reverse and a fresh evaluator per frame give the same
  // bytes.
  Package s;
  const auto iv = s.frames(60);
  s.t().root = s.seq({iv, s.frames(2)});
  const auto w = tracker(s);
  s.base(w, P::Value, constant({0, 0}));
  s.tween(w, P::Value, iv, constant({0, 0}), constant({4, 0}));
  const E t = s.b.param(0);
  const E wv = read(s, w, C::Property, 0, P::Value);
  const auto plot = s.curve(0, t * 8.0 - 4.0 + wv * max(s.b.constant(0), min(t, 1.0 / 64 - t)), t * 0.0, 0, 1);
  s.base(plot, P::TrimEnd, constant({1.0 / 128}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto forward = evaluator(*built), reverse = evaluator(*built);
  ASSERT_TRUE(forward && reverse);
  std::vector<std::vector<double>> by_forward(61), by_reverse(61);
  for (std::int64_t f = 0; f <= 60; ++f) by_forward[std::size_t(f)] = path_at(*forward, plot, f)->points;
  for (std::int64_t f = 60; f >= 0; --f) by_reverse[std::size_t(f)] = path_at(*reverse, plot, f)->points;
  for (std::int64_t f = 0; f <= 60; ++f) {
    auto fresh = evaluator(*built);
    const EvaluatedScene sc = fresh->evaluate(fresh->grid().frame_start(f));
    const EvaluatedPath& p = *sc.nodes[plot].geometry.path;
    EXPECT_EQ(p.points, by_forward[std::size_t(f)]) << f;
    EXPECT_EQ(p.points, by_reverse[std::size_t(f)]) << f;
    EXPECT_LE(distance(last_point(p), curve_at(*fresh, plot, sc, 1.0 / 128)), tolerance_of(*fresh)) << f;
  }
  // The premise: the untrimmed samplings at the two ends of the tween are the same bytes, and the
  // two ends of the trim are 4.22 px apart.
  auto e = evaluator(*built);
  const EvaluatedScene s0 = e->evaluate(0), s60 = e->evaluate(e->grid().frame_start(60));
  EXPECT_EQ(by_forward[0].back(), 0.0);
  EXPECT_NEAR(last_point(*s0.nodes[plot].geometry.path)[0], -3.9375, 1e-12);
  EXPECT_NEAR(last_point(*s60.nodes[plot].geometry.path)[0], -3.90625, 1e-12);
}

// ------------------------------------------------------------------ steps, views and the dash

TEST(CurveTrim, EachShutterStepsCutIsThatInstantsAlone) {
  // At 8 steps, each step's path (the static path's scenes) is the path of that instant
  // evaluated alone.
  Reveal r;
  auto e = evaluator(*r.built);
  for (std::int64_t f : {7, 30, 59}) {
    const std::vector<std::int64_t> times = e->step_times(f, {8});
    std::vector<EvaluatedScene> scenes;
    impl_of(*e).evaluate_steps(times, scenes);
    ASSERT_EQ(scenes.size(), times.size());
    for (std::size_t k = 0; k < times.size(); ++k) {
      auto alone = evaluator(*r.built);
      const auto want = alone->evaluate(times[k]).nodes[r.plot].geometry.path;
      EXPECT_EQ(scenes[k].nodes[r.plot].geometry.path->points, want->points) << f << " step " << k;
    }
  }
}

TEST(CurveTrim, ARevealUnderAZoomAndAPanAcrossTheRebaseSwitchIsEachFramesOwn) {
  // The reveal while the view zooms across tolerance exponents, and while a view group pans the
  // curve past K5.d's switch (kRebaseM0): every frame is a fresh evaluator's, and the cut's end
  // is within the frame's tolerance of the curve's point at t(TrimEnd).
  {
    Reveal r(true, 2);
    auto e = evaluator(*r.built);
    for (std::int64_t f = 0; f <= 60; f += 3) {
      auto fresh = evaluator(*r.built);
      EXPECT_EQ(snapshot_of(*e, f, 2), snapshot_of(*fresh, f, 2)) << f;
    }
  }
  Package s;
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  const std::uint32_t pan = s.frames(20);
  s.t().root = s.seq({pan, s.frames(1)});
  s.tween(view, P::Translation, pan, constant({0, 0, 0}), constant({0, 1000, 0}));
  const E t = s.b.param(0);
  const auto plot = s.curve(view, t * 0.5, t * 500.0, -1, 1);
  s.tween(plot, P::TrimEnd, pan, constant({0}), constant({1}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  const std::uint64_t switched = switched_draws(*e);
  for (std::int64_t f = 0; f <= 20; ++f) {
    auto fresh = evaluator(*built);
    EXPECT_EQ(snapshot_of(*e, f), snapshot_of(*fresh, f)) << f;
    const EvaluatedScene sc = e->evaluate(e->grid().frame_start(f));
    const double end = sc.nodes[plot][P::TrimEnd][0];
    EXPECT_LE(distance(last_point(*sc.nodes[plot].geometry.path), curve_at(*e, plot, sc, curve_param(end, -1, 1))),
              tolerance_of(*e))
        << f;
  }
  EXPECT_GT(switched_draws(*e), switched) << "the reveal passed the switch";
}

TEST(CurveTrim, AHalfTrimAtTwoViewScalesEndsWithinTheirTwoTolerances) {
  // At scales 1 and 4 the end of a half trim is within each tolerance of the curve's point at
  // t(0.5), so within their sum of each other (today's Proportion of chords: 0.6 to 3.6 px).
  auto end_at = [](double scale, double& tol) {
    Package s;
    s.t().root = s.seq({s.frames(4)});
    const auto parent = s.group();
    s.base(parent, P::Scale, constant({scale, scale, 1}));
    const E t = s.b.param(0);
    const auto plot = s.curve(parent, t * 2.0 - 2.0, t * t * 0.75 - 1.5, 0, 2);
    s.base(plot, P::TrimEnd, constant({0.5}));
    auto built = build(s);
    auto e = evaluator(*built);
    const EvaluatedScene sc = e->evaluate(0);
    tol = tolerance_of(*e, scale);
    const XY end = last_point(*sc.nodes[plot].geometry.path);
    EXPECT_LE(distance(end, curve_at(*e, plot, sc, 1.0)), tol) << scale;
    return end;
  };
  double t1 = 0, t4 = 0;
  const XY e1 = end_at(1, t1), e4 = end_at(4, t4);
  EXPECT_LE(distance(e1, e4), t1 + t4);
}

TEST(CurveTrim, AnEndBesideACuspIsWhereTheCurveIs) {
  // At a cusp a curve's slope passes 0, and the step to the nearest point of its cubic with it. A reveal past the
  // cusps of a cycloid, an astroid and a deltoid, in steps down to a millionth of the range on either side of each.
  using Shape = std::pair<E, E> (*)(Package&, E);
  using Exact = std::array<double, 2> (*)(double);
  const std::pair<Shape, Exact> shapes[] = {
      {[](Package&, E t) { return std::pair{t - sin(t), 1.0 - cos(t)}; },
       [](double t) { return std::array{t - std::sin(t), 1 - std::cos(t)}; }},
      {[](Package&, E t) { return std::pair{cos(t) * 3.0 + cos(t * 3.0), sin(t) * 3.0 - sin(t * 3.0)}; },
       [](double t) { return std::array{3 * std::cos(t) + std::cos(3 * t), 3 * std::sin(t) - std::sin(3 * t)}; }},
      {[](Package&, E t) { return std::pair{cos(t) * 2.0 + cos(t * 2.0), sin(t) * 2.0 - sin(t * 2.0)}; },
       [](double t) { return std::array{2 * std::cos(t) + std::cos(2 * t), 2 * std::sin(t) - std::sin(2 * t)}; }}};
  constexpr double kEnd = 6.9;  // past the cusp at 2 pi of each, and those of the last two before it
  std::vector<double> ends;
  for (const double cusp : {std::numbers::pi / 2, 2 * std::numbers::pi / 3, std::numbers::pi, 4 * std::numbers::pi / 3,
                            3 * std::numbers::pi / 2, 2 * std::numbers::pi})
    for (double away = 1e-6; away < 0.1; away *= 1.7)
      for (const double t : {cusp - away, cusp + away}) ends.push_back(t / kEnd);
  for (const auto& [make, exact] : shapes) {
    Package s;
    const E t = s.b.param(0), frame = floor(s.b.time() * 60.0 + 0.5);
    s.t().root = s.frames(std::int64_t(ends.size()));
    const auto [x, y] = make(s, t);
    const auto plot = s.curve(0, x, y, 0, kEnd);
    SampledTable table{0, double(ends.size() - 1), 1, ends};
    const auto r = s.resource(sampled_function(table.domain_min, table.domain_max, 1, ends));
    s.base(plot, P::TrimEnd, expr({s.b.sampled(std::make_shared<const SampledTable>(table), r, frame).id}));
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    double worst = 0;
    for (std::size_t f = 0; f < ends.size(); ++f) {
      const EvaluatedScene sc = e->evaluate(e->grid().frame_start(std::int64_t(f)));
      const auto& p = sc.nodes[plot].geometry.path->points;
      ASSERT_GE(p.size(), 2u);
      const auto at = exact(ends[f] * kEnd);
      worst = std::max(worst, std::hypot(p[p.size() - 2] - at[0], p[p.size() - 1] - at[1]));
    }
    EXPECT_LT(worst, 0x1p-13);  // the sampling's tolerance in a frame 8 units high, an 0.016th of a pixel
  }
}

TEST(CurveTrim, ADashedCurvesDashesDoNotMoveAsTheTrimMoves) {
  // Manim's 20 dashes laid along the whole sampling: every dash end the trimmed path draws is
  // the untrimmed path's own, except where the trim itself cuts a dash, which is within the
  // tolerance of the curve's point at that parameter.
  auto dashed = [](double a, double b, XY* ta_point = nullptr, XY* tb_point = nullptr, double* tol = nullptr) {
    Package s;
    s.t().root = s.seq({s.frames(4)});
    const E t = s.b.param(0);
    const auto plot = s.curve(0, t * 2.0 - 2.0, sin(t * 3.0), 0, 2);
    S::DashT dash;
    dash.count = 20;
    dash.ratio = 0.5;
    s.pkg->composition->nodes[plot]->kind.AsPath2D()->dash = std::make_unique<S::DashT>(std::move(dash));
    s.base(plot, P::TrimStart, constant({a}));
    s.base(plot, P::TrimEnd, constant({b}));
    auto built = build(s);
    auto e = evaluator(*built);
    const EvaluatedScene sc = e->evaluate(0);
    if (ta_point) *ta_point = curve_at(*e, plot, sc, curve_param(a, 0, 2));
    if (tb_point) *tb_point = curve_at(*e, plot, sc, curve_param(b, 0, 2));
    if (tol) *tol = tolerance_of(*e);
    return in_chords(*sc.nodes[plot].geometry.path);
  };
  const EvaluatedPath whole = dashed(0, 1);
  ASSERT_EQ(runs(whole), 20u);
  std::vector<XY> starts, ends;
  for (std::size_t k = 0; k < whole.verbs.size(); ++k) {
    if (whole.verbs[k] != std::uint8_t(V::MoveTo)) continue;
    starts.push_back({whole.points[2 * k], whole.points[2 * k + 1]});
    if (k) ends.push_back({whole.points[2 * k - 2], whole.points[2 * k - 1]});
  }
  ends.push_back(last_point(whole));
  for (auto [a, b] : {std::pair{0.0, 0.3}, {0.0, 0.62}, {0.21, 0.9}, {0.4, 1.0}}) {
    SCOPED_TRACE(a);
    XY pa{}, pb{};
    double tol = 0;
    const EvaluatedPath p = dashed(a, b, &pa, &pb, &tol);
    ASSERT_GT(runs(p), 0u);
    for (std::size_t k = 0; k < p.verbs.size(); ++k) {
      const bool start = p.verbs[k] == std::uint8_t(V::MoveTo);
      const bool end = k + 1 == p.verbs.size() || p.verbs[k + 1] == std::uint8_t(V::MoveTo);
      const XY q{p.points[2 * k], p.points[2 * k + 1]};
      if (start)
        EXPECT_TRUE(std::find(starts.begin(), starts.end(), q) != starts.end() || distance(q, pa) <= tol)
            << "a dash starts at (" << q[0] << ", " << q[1] << ")";
      if (end)
        EXPECT_TRUE(std::find(ends.begin(), ends.end(), q) != ends.end() || distance(q, pb) <= tol)
            << "a dash ends at (" << q[0] << ", " << q[1] << ")";
    }
  }
}

// ------------------------------------------------------------------ an incomplete sampling (B8)

TEST(CurveTrim, AWholeSamplingThatDoesNotResolveIsCutBySamplingTheVisibleRange) {
  // sin(2^19 pi t) on [0, 1] is finer than its sampling reaches; its reveal to the first 1% samples
  // that range alone, and is drawn within the tolerance.
  Package s;
  const auto iv = s.frames(60);
  s.t().root = s.seq({iv});
  const E t = s.b.param(0);
  const auto wave = [](E u) { return sin(u * std::ldexp(std::numbers::pi, 19)) / 8.0; };
  const auto plot = s.curve(0, t, wave(t), 0, 1);
  s.tween(plot, P::TrimEnd, iv, constant({0}), constant({0.01}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  for (std::int64_t f : {1, 30, 59}) {
    ir::Diagnostics d;
    EXPECT_TRUE(e->snapshot(f, {1}, d)) << f << ": " << messages(d);
    const auto p = path_at(*e, plot, f);
    EXPECT_TRUE(p->complete);
    EXPECT_GT(p->verbs.size(), 2u);
    EXPECT_EQ(messages(d), "") << f;
  }
  Trimmed whole([&](Package&, E t) { return std::pair{t, wave(t)}; }, 0, 1, 0, 1);
  ir::Diagnostics d;
  EXPECT_TRUE(whole.e->snapshot(0, {1}, d));
  EXPECT_EQ(messages(d).find("PLOT_APPROXIMATE"), 0u) << messages(d);
}

TEST(CurveTrim, AVisiblePartThatDoesNotResolveEitherIsCutFromTheWholeCurvesLine) {
  // sin(2^20 pi t) is finer than the sampling of any part this large: sampled anew, each frame of a
  // reveal would draw another line, and none the one that stays when it is over.
  const auto wave = [](Package&, E t) { return std::pair{t, sin(t * std::ldexp(std::numbers::pi, 20))}; };
  Trimmed whole(wave, 0, 1, 0, 1);
  const auto all = path_at(*whole.e, whole.plot, 0);
  ASSERT_FALSE(all->complete);
  std::vector<double> before;
  for (const double shown : {0.5, 0.625, 0.75}) {
    Trimmed part(wave, 0, 1, 0, shown);
    const auto p = path_at(*part.e, part.plot, 0);
    EXPECT_FALSE(p->complete);
    EXPECT_TRUE(p->drawable());
    EXPECT_EQ(p->loose, all->loose);
    ASSERT_GT(p->points.size(), before.size());
    // All but the point it is cut at are the whole line's.
    EXPECT_TRUE(std::equal(p->points.begin(), p->points.end() - 2, all->points.begin())) << shown;
    EXPECT_NEAR(p->points[p->points.size() - 2], shown, 0x1p-9);  // on the line, whose strips are that wide
    before = p->points;
  }
}

// ------------------------------------------------------------------ a warp (B7)

/// A curve sheared by a warp over frames [5, 15), held after; its trim a constant (a, b).
struct Warped {
  Package s;
  std::uint32_t plot = 0, reader = 0;
  std::unique_ptr<Built> built;
  Warped(double a, double b, double opacity = 1, bool with_reader = false, bool with_trim = true) {
    const auto iv = s.frames(10);
    s.t().root = s.seq({s.frames(5), iv, s.frames(10)});
    const E t = s.b.param(0);
    plot = s.curve(0, t * 2.0 - 2.0, sin(t * 3.0), 0, 2);
    if (with_trim) {
      s.base(plot, P::TrimStart, constant({a}));
      s.base(plot, P::TrimEnd, constant({b}));
    }
    s.base(plot, P::Opacity, constant({opacity}));
    warp(s, plot, iv, s.b.param(1) + s.b.param(0) * 0.5 * s.b.param(2), s.b.param(2));
    if (with_reader) {
      reader = s.path(0, unit_square());
      s.base(reader, P::Translation, expr({read(s, plot, C::PointsBox, 3).id, read(s, plot, C::PointsBox, 4).id,
                                           s.b.constant(0).id}));
    }
    built = build(s);
  }
};

std::vector<std::string> codes(const ir::Diagnostics& d) {
  std::vector<std::string> out;
  for (const ir::Diagnostic& x : d.items()) out.emplace_back(x.code->code);
  return out;
}

TEST(CurveTrim, APartialTrimUnderAWarpIsRefusedWhereItDraws) {
  // Once per (node, shutter step time) under the warp, active and held; not before it; not for a
  // hidden node; and never for a whole trim, whose frames are those of the curve with no trim.
  Warped partial(0, 0.5);
  ASSERT_TRUE(partial.built);
  auto e = evaluator(*partial.built);
  ASSERT_TRUE(e);
  EXPECT_TRUE(snapshot_of(*e, 2).size());  // before the warp: the parameter's cut, drawn
  for (std::int64_t f : {5, 10, 15, 20}) {
    for (std::uint32_t steps : {1u, 2u}) {
      ir::Diagnostics d;
      EXPECT_FALSE(e->snapshot(f, {steps}, d)) << f;
      EXPECT_EQ(codes(d), std::vector<std::string>(steps, "PLOT_TRIM_UNDER_WARP")) << f << ": " << messages(d);
      EXPECT_NE(messages(d).find("node " + std::to_string(partial.plot)), std::string::npos) << messages(d);
    }
  }
  Warped hidden(0, 0.5, 0);
  auto h = evaluator(*hidden.built);
  for (std::int64_t f : {5, 10, 20}) EXPECT_TRUE(snapshot_of(*h, f, 2).size()) << f;
  // Create then ApplyMatrix: whole when the warp holds, and drawn as the untrimmed curve is.
  Warped whole(0, 1), none(0, 1, 1, false, false);
  auto w = evaluator(*whole.built), n = evaluator(*none.built);
  for (std::int64_t f : {0, 5, 10, 20})
    for (std::uint32_t steps : {1u, 2u}) EXPECT_EQ(snapshot_of(*w, f, steps), snapshot_of(*n, f, steps)) << f;
}

TEST(CurveTrim, AHeldCurvesRefusalIsNamedAtEveryStepItIsReplayed) {
  // A curve whose partial trim is under a held warp, beside a mover: its evaluation does not run
  // again after the first shutter step, so later steps replay its step-0 draw (frame_snapshot.cpp
  // overlay), and each replays the refusal by its own name, not as an unresolved curve.
  Package s;
  const auto iv = s.frames(10), moving = s.frames(10);
  s.t().root = s.par({s.seq({s.frames(5), iv, s.frames(10)}), s.seq({s.frames(15), moving})});
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t * 2.0 - 2.0, sin(t * 3.0), 0, 2);
  s.base(plot, P::TrimEnd, constant({0.5}));
  warp(s, plot, iv, s.b.param(1) + s.b.param(0) * 0.5 * s.b.param(2), s.b.param(2));
  const auto mover = s.path(0, unit_square());
  s.tween(mover, P::Translation, moving, constant({0, 0, 0}), constant({3, 1, 0}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  ir::Diagnostics d;
  EXPECT_FALSE(e->snapshot(20, {8}, d));
  EXPECT_EQ(codes(d), std::vector<std::string>(8, "PLOT_TRIM_UNDER_WARP")) << messages(d);
  // Each replay names its own step's time, in step order: a replay stamped with step 0's time
  // would name one time eight times.
  const std::vector<std::int64_t> times = e->step_times(20, {8});
  ASSERT_EQ(d.items().size(), times.size());
  for (std::size_t k = 0; k < times.size(); ++k)
    EXPECT_NE(d.items()[k].message.find("t = " + std::to_string(times[k]) + " Flicks"), std::string::npos)
        << "step " << k << ": " << d.items()[k].message;
}

TEST(CurveTrim, AReadOfARefusedTrimSeesTheWarpsSegmentsTrimmed) {
  // What a box read takes of a curve whose partial trim is under a warp (pinned, not endorsed; the
  // read hole is #2's, issuecomment-7664983952): trunk's proportion of the warp output's segments,
  // flagged incomplete, which is what the node's refused path holds.
  Warped r(0, 0.5, 0, true);  // hidden: its frames are not refused, and the read is taken
  ASSERT_TRUE(r.built);
  auto e = evaluator(*r.built);
  Warped whole(0, 1, 0, false);
  auto w = evaluator(*whole.built);
  const EvaluatedScene sc = e->evaluate(e->grid().frame_start(20));
  const EvaluatedPath& got = *sc.nodes[r.plot].geometry.path;
  EXPECT_FALSE(got.complete);
  EXPECT_EQ(got.refusal, EvaluatedPath::Refusal::TrimUnderWarp);
  const EvaluatedPath& warped = *w->evaluate(w->grid().frame_start(20)).nodes[whole.plot].geometry.path;
  const curve::PathD want = curve::trim(curve::PathD{warped.verbs, warped.points}, 0, 0.5, curve::TrimMode::Proportion);
  EXPECT_EQ(got.points, want.points);
  double max_x = -std::numeric_limits<double>::infinity(), max_y = max_x;
  for (std::size_t k = 0; k + 1 < want.points.size(); k += 2) {
    max_x = std::max(max_x, want.points[k]);
    max_y = std::max(max_y, want.points[k + 1]);
  }
  EXPECT_EQ(sc.nodes[r.reader].properties[std::size_t(P::Translation)][0], max_x);
  EXPECT_EQ(sc.nodes[r.reader].properties[std::size_t(P::Translation)][1], max_y);
}

TEST(CurveTrim, AMorphOfACurveWhosePartialTrimIsUnderAWarpIsRefusedByName) {
  // The morph's bake takes its source at the morph's instant, under the held warp: its own report.
  Package s;
  const auto iv = s.frames(5), later = s.frames(10);
  s.t().root = s.seq({iv, later, s.frames(2)});
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t * 2.0 - 2.0, sin(t * 3.0), 0, 2);
  s.base(plot, P::TrimEnd, constant({0.5}));
  warp(s, plot, iv, s.b.param(1) + s.b.param(0) * 0.5 * s.b.param(2), s.b.param(2));
  const auto square = s.path(0, unit_square());
  S::MorphT m;
  m.source = plot;
  m.target = square;
  m.interval = later;
  S::Path2DT p;
  p.source.Set(std::move(m));
  S::NodeKindUnion k;
  k.Set(std::move(p));
  s.add(std::move(k), 0, "Morph");
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  EXPECT_NE(messages(d).find("PLOT_TRIM_UNDER_WARP"), std::string::npos) << messages(d);
}

}  // namespace
}  // namespace palladion::eval::test
