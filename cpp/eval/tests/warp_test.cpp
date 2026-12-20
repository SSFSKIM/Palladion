// C3 V2's warp on built packages (composite AD8): a WarpClip maps a node's geometry as it
// stood at the clip's start, in the coordinates of its embedding, and the result rides the
// node's transform. Against Manim's Homotopy goldens (tests/parity/goldens/v2_warp.json) and
// against curve::warp on the geometry the clip captured.
#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <limits>
#include <string>
#include <thread>

#include "../../curve/tests/json_lite.h"
#include "../src/scene_impl.h"
#include "palladion/curve/morph.h"
#include "palladion/curve/shape_key.h"
#include "palladion/curve/warp.h"
#include "palladion/eval/path_ops.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using C = S::ReadChannel;
using V = S::PathVerb;

constexpr Mat4 kIdentity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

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
std::uint32_t warp(Package& s, std::uint32_t node, std::uint32_t interval, E x, E y, bool smooth = false) {
  S::WarpClipT w;
  w.map = std::make_unique<S::ExprRefT>();
  w.map->outputs = {x.id, y.id};
  w.smooth_handles = smooth;
  S::ClipContentUnion u;
  u.Set(std::move(w));
  return s.clip(node, P::Geometry, interval, std::move(u));
}

ir::Diagnostics refused(Package& s) {
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  return d;
}

const EvaluatedPath& geometry(const EvaluatedScene& s, std::uint32_t node) {
  static const EvaluatedPath none;
  const auto& g = s.nodes[node].geometry;
  EXPECT_EQ(g.kind, NodeGeometry::Kind::Path);
  EXPECT_TRUE(g.path);
  return g.path ? *g.path : none;
}

curve::PathD path_d(const EvaluatedPath& p) { return {p.verbs, p.points}; }

std::vector<std::uint8_t> path_data(const curve::PathD& p) {
  std::vector<V> verbs;
  for (std::uint8_t v : p.verbs) verbs.push_back(V(v));
  return test::path_data(verbs, p.points);
}

double max_diff(const std::vector<double>& a, const std::vector<double>& b) {
  if (a.size() != b.size()) return INFINITY;
  double m = 0;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (!std::isfinite(a[i]) || !std::isfinite(b[i])) return INFINITY;
    m = std::max(m, std::fabs(a[i] - b[i]));
  }
  return m;
}

/// `points` (x, y interleaved) through the x and y rows of `m`.
std::vector<double> through(const Mat4& m, std::vector<double> points) {
  for (std::size_t k = 0; k + 1 < points.size(); k += 2) {
    const double x = points[k], y = points[k + 1];
    points[k] = m[0] * x + m[4] * y + m[12];
    points[k + 1] = m[1] * x + m[5] * y + m[13];
  }
  return points;
}

// The generator's WARP (tests/parity/generators/v2_morph.py), operation for operation, as a
// WarpClip's map: (x + t * 0.25 * y * y, y + t * (0.3 * x * y - 0.1 * x * x)).
void homotopy_clip(Package& s, std::uint32_t node, std::uint32_t interval, bool smooth) {
  const E t = s.b.param(0), x = s.b.param(1), y = s.b.param(2);
  warp(s, node, interval, x + t * 0.25 * y * y, y + t * (0.3 * x * y - 0.1 * x * x), smooth);
}

// A glyph's outline under Manim's Homotopy, through a WarpClip end to end: the clip runs 20
// frames, so frames 0, 5, 10 and 16 are the goldens' progresses 0, 0.25, 0.5 and 0.8 exactly,
// and the geometry held after the clip is progress 1. The map is polynomial, so the engine and
// Manim do the same IEEE operations; 1e-12 leaves room only for the last bits of a handle pushed
// back out a hundredfold.
TEST(Warp, AGlyphOutlineEqualsManimsHomotopy) {
  const auto g = json_lite::read_file(std::string(PALLADION_PARITY_GOLDENS) + "/v2_warp.json");
  ASSERT_EQ(g["manim"].s, "0.20.1");
  int cases = 0;
  double worst = 0;
  for (const std::string shape : {"letter_b", "letter_d_shifted"})
    for (const bool smooth : {false, true}) {
      Package s;
      const auto iv = s.frames(20);
      s.t().root = s.seq({iv, s.frames(4)});
      std::uint32_t node = 0;
      for (const auto& c : g["cases"].a) {
        if (c["shape"].s != shape || (c["kind"].s == "smoothed") != smooth) continue;
        if (node == 0) {
          node = s.path(0, path_data(curve::path_of_manim_points(c["points"].numbers())));
          homotopy_clip(s, node, iv, smooth);
        }
      }
      ASSERT_NE(node, 0u);
      auto built = build(s);
      ASSERT_TRUE(built);
      auto e = evaluator(*built);
      ASSERT_TRUE(e);
      for (const auto& c : g["cases"].a) {
        if (c["shape"].s != shape || (c["kind"].s == "smoothed") != smooth) continue;
        const double t = c["t"].n;
        SCOPED_TRACE(shape + (smooth ? " smoothed" : " homotopy") + " t=" + std::to_string(t));
        const std::int64_t frame = t == 1.0 ? 22 : std::int64_t(std::llround(t * 20));  // 22: held
        const EvaluatedScene scene = e->evaluate(frame * s.frame);
        const double d = max_diff(curve::manim_points(path_d(geometry(scene, node))), c["warped"].numbers());
        EXPECT_LE(d, 1e-12);
        if (std::isfinite(d)) worst = std::max(worst, d);
        ++cases;
      }
    }
  EXPECT_EQ(cases, 20);
  std::printf("largest deviation from Manim's Homotopy through a WarpClip: %.3g units\n", worst);
}

// The same goldens on a node that is scaled and moved: the map sees the outline where the node
// puts it, and the result, back in local units, draws Manim's points under the node's transform.
TEST(Warp, TheMapSeesEmbeddingCoordinates) {
  const auto g = json_lite::read_file(std::string(PALLADION_PARITY_GOLDENS) + "/v2_warp.json");
  for (const auto& c : g["cases"].a) {
    if (c["shape"].s != "letter_b" || c["kind"].s != "homotopy" || c["t"].n != 0.5) continue;
    std::vector<double> local = c["points"].numbers();  // (golden - translation) / scale
    for (std::size_t k = 0; k + 1 < local.size(); k += 2) {
      local[k] = (local[k] - 0.5) / 2;
      local[k + 1] = (local[k + 1] + 0.25) / 2;
    }
    Package s;
    const auto iv = s.frames(20);
    s.t().root = s.seq({iv});
    const auto node = s.path(0, path_data(curve::path_of_manim_points(local)));
    s.base(node, P::Translation, constant({0.5, -0.25, 0}));
    s.base(node, P::Scale, constant({2, 2, 1}));
    homotopy_clip(s, node, iv, false);
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const EvaluatedScene scene = e->evaluate(10 * s.frame);
    const auto drawn = through(scene.nodes[node].world, curve::manim_points(path_d(geometry(scene, node))));
    EXPECT_LE(max_diff(drawn, c["warped"].numbers()), 1e-12);
    return;
  }
  FAIL() << "the golden case is missing";
}

/// The two-tracker fixture (V2's acceptance): a curve whose points read tracker `a`, which
/// keeps moving, and a runtime input; warped over `clip` by a map whose amplitude reads
/// tracker `b`. `twin` is the same curve with no warp.
struct TwoTrackers {
  Package s;
  std::uint32_t a = 0, b = 0, shape = 0, twin = 0;
  std::int64_t start = 0, end = 0;  // the warp's span, Flicks

  TwoTrackers() {
    a = tracker(s);
    b = tracker(s);
    const E u = s.slider("u");
    const auto pre = s.frames(10), clip = s.frames(20), post = s.frames(10), whole = s.frames(40);
    s.t().root = s.par({s.seq({pre, clip, post}), whole});
    s.tween(a, P::Value, whole, constant({1, 0}), constant({5, 0}));
    s.tween(b, P::Value, clip, constant({1, 0}), constant({3, 0}));
    const E t = s.b.param(0);
    const E height = read(s, a, C::Property, 0, P::Value) + u;
    shape = s.curve(0, t, height * t * t, 0, 1);
    twin = s.curve(0, t, height * t * t, 0, 1);
    const E amp = read(s, b, C::Property, 0, P::Value);
    warp(s, shape, clip, s.b.param(1), s.b.param(2) + amp * s.b.param(0) * s.b.param(1));
    start = 10 * s.frame;
    end = 30 * s.frame;
  }
  /// What the warp gives at progress `p` with amplitude `amp`, from the geometry `from`.
  static curve::PathD expected(const EvaluatedPath& from, double amp, double p) {
    return curve::warp(path_d(from), [=](double x, double y) -> std::array<double, 2> { return {x, y + amp * p * x}; },
                       false);
  }
};

TEST(Warp, StartsFromTheShapeAtTheClipsStartAndFollowsTheMapsTracker) {
  TwoTrackers f;
  auto built = build(f.s);
  ASSERT_TRUE(built);
  for (const double u : {0.0, 0.5}) {
    SCOPED_TRACE("u=" + std::to_string(u));
    const double inputs[1] = {u};
    auto e = evaluator(*built, inputs);
    ASSERT_TRUE(e);
    // The shape at the clip's start, for this runtime input: what the warp captured.
    const EvaluatedScene at_start = e->evaluate(f.start);
    const EvaluatedPath captured = geometry(at_start, f.twin);
    ASSERT_GT(captured.points.size(), 4u);
    // Before the clip the node draws its source, moving with the first tracker.
    EXPECT_EQ(geometry(e->evaluate(5 * f.s.frame), f.shape).points, geometry(e->evaluate(5 * f.s.frame), f.twin).points);
    // Inside the clip, at the four shutter steps of a frame: the captured shape under the map
    // with the second tracker's value at that step, not the source as the first tracker has
    // moved it since.
    std::vector<std::vector<double>> seen;
    for (const std::int64_t t : e->step_times(20, 4)) {
      const EvaluatedScene scene = e->evaluate(t);
      const double amp = scene.nodes[f.b][P::Value][0];
      const double p = double(t - f.start) / double(f.end - f.start);
      const curve::PathD want = TwoTrackers::expected(captured, amp, p);
      const EvaluatedPath& got = geometry(scene, f.shape);
      EXPECT_EQ(got.verbs, want.verbs);
      EXPECT_EQ(got.points, want.points);
      EXPECT_NE(geometry(scene, f.twin).points, captured.points);  // the first tracker moved on
      for (const auto& earlier : seen) EXPECT_NE(earlier, got.points);  // each step has its own amplitude
      seen.push_back(got.points);
    }
    // After the clip: the map at progress 1 with the second tracker at the clip's end, held.
    const curve::PathD held = TwoTrackers::expected(captured, 3.0, 1.0);
    for (const std::int64_t frame : {30, 35}) {
      const EvaluatedPath& got = geometry(e->evaluate(frame * f.s.frame), f.shape);
      EXPECT_EQ(got.verbs, held.verbs);
      EXPECT_EQ(got.points, held.points);
    }
    // A frame inside the clip renders, at several shutter steps.
    EXPECT_FALSE(snapshot_of(*e, 20, 4).empty());
  }
  // The runtime input in force chose the start: the two evaluators captured different shapes.
  const double half[1] = {0.5};
  auto e0 = evaluator(*built), e1 = evaluator(*built, half);
  ASSERT_TRUE(e0 && e1);
  EXPECT_NE(geometry(e0->evaluate(20 * f.s.frame), f.shape).points, geometry(e1->evaluate(20 * f.s.frame), f.shape).points);
}

TEST(Warp, AShardInsideTheClipCapturesTheSameStart) {
  // A fresh evaluator asked first for a frame late in the clip gives what one that walked
  // there gives: the capture is the clip's start, whatever was evaluated before.
  TwoTrackers f;
  auto built = build(f.s);
  ASSERT_TRUE(built);
  auto walked = evaluator(*built), fresh = evaluator(*built);
  ASSERT_TRUE(walked && fresh);
  for (std::int64_t frame = 0; frame < 25; ++frame) walked->evaluate(frame * f.s.frame);
  EXPECT_EQ(geometry(walked->evaluate(25 * f.s.frame), f.shape).points,
            geometry(fresh->evaluate(25 * f.s.frame), f.shape).points);
}

TEST(Warp, ANodeShiftedDuringAWarpCarriesTheWarpedShape) {
  // A square scaled by 2 at (1, 2), sheared over the clip while the node moves 3 units right:
  // the drawn points are the sheared embedding points of the start, moved with the node.
  Package s;
  const auto clip = s.frames(20);
  s.t().root = s.seq({clip, s.frames(5)});
  const auto node = s.path(0, unit_square());
  s.base(node, P::Translation, constant({1, 2, 0}));
  s.base(node, P::Scale, constant({2, 2, 1}));
  s.tween(node, P::Translation, clip, constant({1, 2, 0}), constant({4, 2, 0}));
  warp(s, node, clip, s.b.param(1) + s.b.param(0) * s.b.param(2), s.b.param(2));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  curve::PathD at_start{{0, 1, 1, 1, 4}, {-1, 0, 3, 0, 3, 4, -1, 4}};  // the square where the node stood
  for (const std::int64_t frame : {0, 5, 10, 20, 24}) {
    SCOPED_TRACE(frame);
    const double p = frame >= 20 ? 1.0 : double(frame) / 20, shift = 3 * p;
    curve::PathD want = curve::warp(at_start, [=](double x, double y) -> std::array<double, 2> { return {x + p * y, y}; },
                                    false);
    for (std::size_t k = 0; k < want.points.size(); k += 2) want.points[k] += shift;
    const EvaluatedScene scene = e->evaluate(frame * s.frame);
    const EvaluatedPath& got = geometry(scene, node);
    EXPECT_EQ(got.verbs, want.verbs);
    EXPECT_LE(max_diff(through(scene.nodes[node].world, got.points), want.points), 1e-12);
  }
}

TEST(Warp, LinesAndQuadraticsComeOutAsCubics) {
  Package s;
  const auto clip = s.frames(10);
  s.t().root = s.seq({clip});
  const auto node = s.path(0, test::path_data({V::MoveTo, V::LineTo, V::QuadTo, V::Close}, {0, 0, 1, 0, 1, 1, 0, 1}));
  warp(s, node, clip, s.b.param(1), s.b.param(2) + s.b.param(0));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  // Before any progress too: the clip's geometry is the map's, at progress 0. The line the
  // close draws is a curve of its own, as it bends under a map that bends.
  EXPECT_EQ(geometry(e->evaluate(0), node).verbs, (std::vector<std::uint8_t>{0, 3, 3, 3, 4}));
}

TEST(Warp, InSequenceTheSecondStartsFromTheFirstsResult) {
  Package s;
  const auto one = s.frames(10), two = s.frames(10);
  s.t().root = s.seq({one, two, s.frames(2)});
  const auto node = s.path(0, unit_square());
  warp(s, node, one, s.b.param(1) + s.b.param(0) * s.b.param(2) * s.b.param(2), s.b.param(2));
  warp(s, node, two, s.b.param(1), s.b.param(2) + s.b.param(0) * s.b.param(1) * s.b.param(1));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const curve::PathD square{{0, 1, 1, 1, 4}, {-1, -1, 1, -1, 1, 1, -1, 1}};
  const curve::PathD first =
      curve::warp(square, [](double x, double y) -> std::array<double, 2> { return {x + 1.0 * y * y, y}; }, false);
  const curve::PathD second =
      curve::warp(first, [](double x, double y) -> std::array<double, 2> { return {x, y + 0.5 * x * x}; }, false);
  EXPECT_EQ(geometry(e->evaluate(10 * s.frame), node).points, curve::warp(first, [](double x, double y) {
              return std::array<double, 2>{x, y + 0.0 * x * x};
            }, false).points);
  EXPECT_EQ(geometry(e->evaluate(15 * s.frame), node).points, second.points);
}

// A map that reads neither its progress, time nor a live read gives the same points at every
// instant of its clip: the warp is realized once, and every step of every frame takes that
// one path, the one the clip holds after its end. A map that reads its progress or time is
// realized at each instant, as before.
TEST(Warp, AMapThatIsFixedOverItsClipIsRealizedOnce) {
  Package s;
  const auto iv = s.frames(10);
  s.t().root = s.seq({s.frames(2), iv, s.frames(2)});
  const auto fixed = s.path(0, unit_square()), by_progress = s.path(0, unit_square()), by_time = s.path(0, unit_square());
  warp(s, fixed, iv, s.b.param(1) + s.b.param(2) * s.b.param(2), s.b.param(2));
  warp(s, by_progress, iv, s.b.param(1) + s.b.param(0) * s.b.param(2) * s.b.param(2), s.b.param(2));
  warp(s, by_time, iv, s.b.param(1) + s.b.time() * s.b.param(2) * s.b.param(2), s.b.param(2));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const curve::PathD square{{0, 1, 1, 1, 4}, {-1, -1, 1, -1, 1, 1, -1, 1}};
  auto bent = [&](double k) {
    return curve::warp(square, [k](double x, double y) -> std::array<double, 2> { return {x + k * y * y, y}; }, false).points;
  };
  const EvaluatedScene early = e->evaluate(4 * s.frame), mid = e->evaluate(7 * s.frame), held = e->evaluate(13 * s.frame);
  // One path object while the clip runs and after it.
  EXPECT_EQ(geometry(early, fixed).points, bent(1));
  EXPECT_EQ(early.nodes[fixed].geometry.path, mid.nodes[fixed].geometry.path);
  EXPECT_EQ(early.nodes[fixed].geometry.path, held.nodes[fixed].geometry.path);
  // The others move: by the clip's progress (0.2, then 0.5), by the scene's seconds.
  EXPECT_EQ(geometry(early, by_progress).points, bent(0.2));
  EXPECT_EQ(geometry(mid, by_progress).points, bent(0.5));
  EXPECT_NE(early.nodes[by_progress].geometry.path, mid.nodes[by_progress].geometry.path);
  EXPECT_EQ(geometry(early, by_time).points, bent(FrameGrid::seconds(4 * s.frame)));
  EXPECT_EQ(geometry(mid, by_time).points, bent(FrameGrid::seconds(7 * s.frame)));
}

// Realizing a fixed map once changes no output. Each shutter step of the frame holds what
// apply_warp gives at that step's instant, and the frame is byte for byte the frame of a twin
// scene whose map computes the same numbers but reads time, and so is realized at every
// step: with one shutter step and with eight.
TEST(Warp, AFixedMapsFrameEqualsTheFrameRealizedAtEveryStep) {
  struct Scene {
    Package s;
    std::uint32_t node = 0;
    explicit Scene(bool reads_time) {
      const auto iv = s.frames(10);
      s.t().root = s.seq({s.frames(2), iv, s.frames(2)});
      node = s.path(0, unit_square());
      s.base(node, P::Translation, constant({0.5, -0.25, 0}));
      s.base(node, P::Scale, constant({1.5, 0.75, 1}));
      s.base(node, P::FillOpacity, constant({1}));  // a fill and the default stroke: two draws
      E x = s.b.param(1) + s.b.param(2) * s.b.param(2) + 3.0;  // never zero: a sum with 0 keeps its bits
      if (reads_time) x = x + s.b.time() * 0.0;
      warp(s, node, iv, x, s.b.param(2));
    }
  };
  Scene once(false), every(true);
  auto built_once = build(once.s), built_every = build(every.s);
  ASSERT_TRUE(built_once && built_every);
  auto e = evaluator(*built_once), twin = evaluator(*built_every);
  ASSERT_TRUE(e && twin);
  // The twin is realized at each instant, the fixed map once.
  const std::int64_t f = once.s.frame;
  EXPECT_NE(twin->evaluate(4 * f).nodes[every.node].geometry.path, twin->evaluate(7 * f).nodes[every.node].geometry.path);
  EXPECT_EQ(e->evaluate(4 * f).nodes[once.node].geometry.path, e->evaluate(7 * f).nodes[once.node].geometry.path);

  const EvaluatedPath square{{0, 1, 1, 1, 4}, {-1, -1, 1, -1, 1, 1, -1, 1}, true};
  const WarpMap map = [](double x, double y) -> std::array<double, 2> { return {x + y * y + 3.0, y}; };
  for (const std::uint32_t steps : {1u, 8u}) {
    SCOPED_TRACE(steps);
    for (const std::int64_t frame : {2, 6, 11}) {  // the clip's first frame, one inside it, its last
      SCOPED_TRACE(frame);
      for (const std::int64_t t : e->step_times(frame, steps)) {
        const EvaluatedScene scene = e->evaluate(t);
        const EvaluatedPath want = apply_warp(square, scene.nodes[once.node].world, map, false);
        EXPECT_EQ(geometry(scene, once.node).verbs, want.verbs);
        EXPECT_EQ(geometry(scene, once.node).points, want.points);
      }
      const auto bytes = snapshot_of(*e, frame, steps);
      ASSERT_FALSE(bytes.empty());
      EXPECT_EQ(root(bytes).overlay()->steps()->Get(0)->draws()->size(), 2u);  // the warped fill and stroke
      EXPECT_EQ(bytes, snapshot_of(*twin, frame, steps));
    }
  }
}

// A capture of a group's box runs its members' geometry while it holds the state of its own
// instant. Ten members are mid-warp then, each with a fixed map and its own later end. Their
// one realization comes from each clip's captures, so it asks for no state of another
// instant: asking for ten of them from inside the capture would drop the state the capture
// holds, and wait on it for ever. On an evaluator that has computed nothing yet.
TEST(Warp, ACaptureOverMembersWithFixedWarpsFinishes) {
  Package s;
  std::vector<std::uint32_t> branches;  // each 40 frames
  // Before the group in node order: the frame evaluates the tracker, and so its capture,
  // before any member's own step has realized that member's warp.
  const auto t = tracker(s);
  const auto g = s.group();
  for (std::int64_t k = 0; k < 10; ++k) {
    const auto member = s.path(g, unit_square());
    s.base(member, P::Translation, constant({3.0 * double(k), 0, 0}));
    const auto iv = s.frames(18 + k);  // frames 2 to 20 + k
    branches.push_back(s.seq({s.frames(2), iv, s.frames(20 - k)}));
    warp(s, member, iv, s.b.param(1) + s.b.param(2) * s.b.param(2), s.b.param(2));
  }
  // The tracker takes the right edge of the group's box, captured at frame 5.
  const auto hold = s.frames(5);
  branches.push_back(s.seq({s.frames(5), hold, s.frames(30)}));
  auto r = std::make_unique<S::ReadT>();
  r->node = g;
  r->channel = C::AnchorBox;
  r->component = 3;
  r->captured = true;
  s.pkg->composition->reads.push_back(std::move(r));
  S::ProgressClipT pc;
  pc.value = std::make_unique<S::ExprRefT>();
  pc.value->outputs = {s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1)).id, s.b.constant(0).id};
  S::ClipContentUnion u;
  u.Set(std::move(pc));
  s.clip(t, P::Value, hold, std::move(u));
  s.t().root = s.par(branches);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);

  // On a thread, so that waiting for ever fails the test here and does not hang the run.
  std::promise<double> value;
  std::future<double> result = value.get_future();
  std::thread worker([&] { value.set_value(e->evaluate(6 * s.frame).nodes[t][P::Value][0]); });
  if (result.wait_for(std::chrono::seconds(60)) != std::future_status::ready) {
    std::fprintf(stderr, "Warp.ACaptureOverMembersWithFixedWarpsFinishes: the evaluation did not return in 60 s\n");
    std::abort();  // the worker cannot be joined
  }
  worker.join();
  // The last member stands at x = 27, and its warped square reaches x + y^2 = 2.
  EXPECT_EQ(result.get(), 29);
}

// A fixed map may read what its clip captured: the capture is taken once, at the clip's
// start, so the map is still the same at every instant. Among other reads of the package,
// before and after it, the map finds its own.
TEST(Warp, AFixedMapReadsWhatItsClipCaptured) {
  Package s;
  const auto iv = s.frames(10);
  s.t().root = s.seq({s.frames(2), iv, s.frames(2)});
  const auto t = tracker(s);
  // 3 when the warp starts (a capture leaves out the clips that start with it), then moving.
  s.base(t, P::Value, constant({3, 0}));
  s.tween(t, P::Value, iv, constant({5, 0}), constant({7, 0}));
  const auto node = s.path(0, unit_square());
  for (int k = 0; k < 5; ++k) read(s, t, C::Property, 1, P::Value);
  auto r = std::make_unique<S::ReadT>();
  r->node = t;
  r->channel = C::Property;
  r->property = P::Value;
  r->captured = true;
  s.pkg->composition->reads.push_back(std::move(r));
  const E at_start = s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
  for (int k = 0; k < 5; ++k) read(s, t, C::Property, 1, P::Value);
  warp(s, node, iv, s.b.param(1) + at_start, s.b.param(2));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const curve::PathD square{{0, 1, 1, 1, 4}, {-1, -1, 1, -1, 1, 1, -1, 1}};
  const std::vector<double> want =
      curve::warp(square, [](double x, double y) -> std::array<double, 2> { return {x + 3.0, y}; }, false).points;
  const EvaluatedScene early = e->evaluate(4 * s.frame), late = e->evaluate(9 * s.frame), held = e->evaluate(13 * s.frame);
  EXPECT_EQ(geometry(early, node).points, want);
  EXPECT_EQ(early.nodes[node].geometry.path, late.nodes[node].geometry.path);
  EXPECT_EQ(early.nodes[node].geometry.path, held.nodes[node].geometry.path);
}

// Not a check: what the first frame costs when many nodes are mid-warp with fixed maps that
// capture nothing, in a package that holds many reads the maps do not use.
TEST(WarpCost, DISABLED_FixedWarpsBesideManyReads) {
  for (const std::uint32_t reads : {0u, 20000u}) {
    Package s;
    const auto iv = s.frames(10);
    s.t().root = s.seq({iv, s.frames(2)});
    const auto t = tracker(s);
    for (std::uint32_t k = 0; k < reads; ++k) read(s, t, C::Property, 0, P::Value);  // entries no expression uses
    const std::uint32_t warps = 2000;
    for (std::uint32_t k = 0; k < warps; ++k)
      warp(s, s.path(0, unit_square()), iv, s.b.param(1) + s.b.param(2) * s.b.param(2), s.b.param(2));
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    using clock = std::chrono::steady_clock;
    const auto t0 = clock::now();
    const EvaluatedScene first = e->evaluate(4 * s.frame);
    const auto t1 = clock::now();
    const EvaluatedScene second = e->evaluate(5 * s.frame);
    const auto t2 = clock::now();
    ASSERT_FALSE(first.nodes.empty() || second.nodes.empty());
    auto ms = [](clock::duration x) { return std::chrono::duration<double, std::milli>(x).count(); };
    std::printf("%u fixed warps beside %u reads: the first frame %.1f ms, the next %.1f ms\n", warps, reads,
                ms(t1 - t0), ms(t2 - t1));
  }
}

TEST(Warp, OverlappingWarpsOfOneNodeConflict) {
  Package s;
  const auto one = s.frames(10), two = s.frames(10);
  s.t().root = s.par({one, two});
  const auto node = s.path(0, unit_square());
  warp(s, node, one, s.b.param(1), s.b.param(2) + s.b.param(0));
  warp(s, node, two, s.b.param(1) + s.b.param(0), s.b.param(2));
  const ir::Diagnostics d = refused(s);
  EXPECT_TRUE(d.contains("PROPERTY_CONFLICT")) << messages(d);
}

TEST(Warp, ANodeWithoutControlPointsIsRefusedAtValidation) {
  // By the kind's name, as malformed and not as a member waiting for its evaluator.
  Package s;
  const auto group = s.group();
  s.t().root = s.frames(10);
  warp(s, group, 0, s.b.param(1), s.b.param(2));
  const ir::Diagnostics d = refused(s);
  EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
  EXPECT_FALSE(d.contains("SCHEMA_MEMBER_UNIMPLEMENTED")) << messages(d);
  EXPECT_NE(messages(d).find("Group, which has none"), std::string::npos) << messages(d);
}

// A start transform that cannot be inverted, a 2D determinant that is zero or not finite,
// gives no geometry: during the clip and after it, whatever the transform becomes.
TEST(Warp, AStartTransformThatCannotBeInvertedGivesNoGeometry) {
  Package s;
  const auto clip = s.frames(10);
  s.t().root = s.seq({clip, s.frames(5)});
  const auto node = s.path(0, unit_square());
  s.base(node, P::Scale, constant({0, 1, 1}));
  s.tween(node, P::Scale, clip, constant({0, 1, 1}), constant({1, 1, 1}));  // it opens up during the clip
  warp(s, node, clip, s.b.param(1), s.b.param(2) + s.b.param(0));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (const std::int64_t frame : {0, 5, 10, 14}) {
    SCOPED_TRACE(frame);
    const EvaluatedScene scene = e->evaluate(frame * s.frame);
    EXPECT_TRUE(geometry(scene, node).verbs.empty());
    EXPECT_TRUE(geometry(scene, node).points.empty());
    EXPECT_TRUE(scene.nodes[node].bounds.empty());
    EXPECT_FALSE(snapshot_of(*e, frame).empty());  // the frame renders, drawing nothing of it
  }
}

// An identity warp, a map that is (x, y) without smoothing, gives its start path as it is: its
// own verbs and points, under the node's transform at every instant, with no dependence on that
// transform at the clip's start. C3's reproduction: Restore after ShrinkToCenter holds the path
// under a released identity warp while the node's scale opens up from zero.
TEST(Warp, AnIdentityWarpIsItsStartPathWhateverTheStartTransform) {
  const std::vector<std::uint8_t> verbs{0, 1, 1, 1, 4};
  const std::vector<double> points{-1, -1, 1, -1, 1, 1, -1, 1};
  struct Case {
    const char* name;
    Vec4 scale, rotation;
  };
  const double h = std::sqrt(0.5);
  for (const Case& c : {Case{"zero scale", {0, 0, 1, 0}, {0, 0, 0, 1}},
                        Case{"near-singular", {1e-9, 1, 1, 0}, {0, 0, 0, 1}},
                        Case{"edge-on", {1, 1, 1, 0}, {0.5, 0.5, 0.5, 0.5}},
                        Case{"turned, stretched", {2, 0.5, 1, 0}, {0, 0, h, h}}}) {
    SCOPED_TRACE(c.name);
    Package s;
    const auto clip = s.frames(10);
    s.t().root = s.seq({clip, s.frames(5)});
    const auto node = s.path(0, unit_square());
    s.base(node, P::Translation, constant({1, 2, 0}));
    s.base(node, P::Rotation, constant(std::vector<double>(c.rotation.begin(), c.rotation.end())));
    s.base(node, P::Scale, constant({c.scale[0], c.scale[1], c.scale[2]}));
    s.tween(node, P::Scale, clip, constant({c.scale[0], c.scale[1], c.scale[2]}), constant({1, 1, 1}));
    warp(s, node, clip, s.b.param(1), s.b.param(2));
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    for (const std::int64_t frame : {0, 5, 10, 14}) {
      SCOPED_TRACE(frame);
      const EvaluatedScene scene = e->evaluate(frame * s.frame);
      EXPECT_EQ(geometry(scene, node).verbs, verbs);
      EXPECT_EQ(geometry(scene, node).points, points);
      if (frame > 0) EXPECT_FALSE(scene.nodes[node].bounds.empty());
    }
  }
}

// The pass-through is the identity alone: an identity map with smoothing recomputes the handles
// (curve/warp.h), and a map that moves no point but is not written as (x, y) is warped as before,
// its lines raised to cubics.
TEST(Warp, OnlyAnIdentityMapWithoutSmoothingPassesThrough) {
  Package s;
  const auto clip = s.frames(10);
  s.t().root = s.seq({clip});
  const auto smooth = s.path(0, unit_square()), written = s.path(0, unit_square());
  warp(s, smooth, clip, s.b.param(1), s.b.param(2), true);
  warp(s, written, clip, s.b.param(1) + s.b.param(0) * 0.0, s.b.param(2));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene scene = e->evaluate(5 * s.frame);
  const std::vector<std::uint8_t> cubics{0, 3, 3, 3, 3, 4};
  EXPECT_EQ(geometry(scene, smooth).verbs, cubics);
  EXPECT_EQ(geometry(scene, written).verbs, cubics);
}

// An identity warp after a warp holds the first one's result, its cubics, as the first one's end
// is held with no clip after it: the path does not step where the clips meet.
TEST(Warp, AnIdentityWarpAfterAWarpHoldsItsResult) {
  auto held = [](bool identity) {
    Package s;
    const auto one = s.frames(10), two = s.frames(10);
    s.t().root = s.seq({one, two});
    const auto node = s.path(0, unit_square());
    s.base(node, P::Scale, constant({2, 3, 1}));
    warp(s, node, one, s.b.param(1) + s.b.param(0) * s.b.param(2) * s.b.param(2), s.b.param(2));
    if (identity) warp(s, node, two, s.b.param(1), s.b.param(2));
    std::vector<EvaluatedPath> out;
    auto built = build(s);
    EXPECT_TRUE(built);
    if (!built) return out;
    auto e = evaluator(*built);
    EXPECT_TRUE(e);
    if (!e) return out;
    for (const std::int64_t frame : {10, 15, 19}) out.push_back(geometry(e->evaluate(frame * s.frame), node));
    return out;
  };
  const std::vector<EvaluatedPath> with = held(true), without = held(false);
  ASSERT_EQ(with.size(), 3u);
  ASSERT_EQ(without.size(), 3u);
  for (std::size_t i = 0; i < 3; ++i) {
    EXPECT_EQ(with[i].verbs, without[i].verbs);
    EXPECT_EQ(with[i].points, without[i].points);
  }
  EXPECT_EQ(with[0].verbs, (std::vector<std::uint8_t>{0, 3, 3, 3, 3, 4}));
}

TEST(Warp, ApplyWarpOnATransform) {
  const EvaluatedPath square{{0, 1, 1, 1, 4}, {-1, -1, 1, -1, 1, 1, -1, 1}, true};
  const WarpMap map = [](double x, double y) -> std::array<double, 2> { return {x + 0.25 * y * y, y - 0.1 * x * x}; };
  // No transform: curve::warp's points, bit for bit.
  const EvaluatedPath plain = apply_warp(square, kIdentity, map, false);
  const curve::PathD want = curve::warp(path_d(square), map, false);
  EXPECT_EQ(plain.verbs, want.verbs);
  EXPECT_EQ(plain.points, want.points);
  // A turn, a stretch and a shift: the result under the transform is the warp of the
  // transformed points.
  Mat4 m = kIdentity;
  m[0] = 1.2, m[1] = 0.5, m[4] = -0.7, m[5] = 2.0, m[12] = 3, m[13] = -1;
  const EvaluatedPath back = apply_warp(square, m, map, true);
  const curve::PathD there = curve::warp({square.verbs, through(m, square.points)}, map, true);
  EXPECT_EQ(back.verbs, there.verbs);
  EXPECT_LE(max_diff(through(m, back.points), there.points), 1e-12);
  // Not invertible: a zero determinant (a zero column, parallel columns), and one that is
  // not finite (an infinite scale, a NaN).
  auto empty = [&](Mat4 t) {
    const EvaluatedPath out = apply_warp(square, t, map, false);
    return out.verbs.empty() && out.points.empty();
  };
  Mat4 zero = kIdentity, parallel = kIdentity, infinite = kIdentity, nan = kIdentity;
  zero[0] = 0;
  parallel[0] = 1, parallel[1] = 2, parallel[4] = 2, parallel[5] = 4;
  infinite[0] = std::numeric_limits<double>::infinity();
  nan[5] = std::numeric_limits<double>::quiet_NaN();
  EXPECT_TRUE(empty(zero));
  EXPECT_TRUE(empty(parallel));
  EXPECT_TRUE(empty(infinite));
  EXPECT_TRUE(empty(nan));
  // An incomplete start (a curve whose sampling ran out) stays incomplete: nothing draws it.
  EvaluatedPath partial = square;
  partial.complete = false;
  EXPECT_FALSE(apply_warp(partial, kIdentity, map, false).complete);
}


TEST(Warp, ACurveCapturedOutsideTheClipBoxAndWarpedInIsDrawn) {
  // C3 V7: a SampledCurve 1e5 units right of the view (beyond the curve clip's box of
  // 2^7 frames), warped back by 1e5. The capture sees it whole (only the snapshot's
  // drawing is cut, after the warp), so the warp draws the segment from (0, 0) to (2, 1)
  // in the frame: as the cubic a warp writes, its handles on the chord.
  Package s;
  const auto clip = s.frames(10);
  s.t().root = s.seq({clip});
  const auto line = s.sampled(0, 0, 1, 2, {1e5, 0, 1e5 + 2, 1});
  warp(s, line, clip, s.b.param(1) - 1e5, s.b.param(2));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(e->grid().frame_start(5));
  const auto held = drawn_path(impl_of(*e), sc.nodes[line], line, draw_scene_map(sc.nodes[line].world, nullptr));
  const auto& g = *held;
  ASSERT_EQ(g.verbs, (std::vector<std::uint8_t>{std::uint8_t(V::MoveTo), std::uint8_t(V::CubicTo)}));
  ASSERT_EQ(g.points.size(), 8u);
  EXPECT_EQ(g.points[0], 0.0);
  EXPECT_EQ(g.points[1], 0.0);
  EXPECT_EQ(g.points[6], 2.0);
  EXPECT_EQ(g.points[7], 1.0);
  for (std::size_t k = 2; k < 6; k += 2) EXPECT_NEAR(g.points[k] - 2 * g.points[k + 1], 0.0, 1e-9) << k;
}

TEST(Warp, AWarpedCurveIsNotClipped) {
  // C3 V7 (curve_clip.h): a warp writes cubics, which the curve clip passes as they are,
  // so a curve warped far out of the box reaches the renderer whole: the drawn path
  // (drawn_path, what the snapshot's writer narrows) is the whole cubic.
  Package s;
  const auto clip = s.frames(10);
  s.t().root = s.seq({clip});
  const auto line = s.sampled(0, 0, 1, 2, {0, 0, 1, 0});
  warp(s, line, clip, s.b.param(1) * (s.b.param(0) * 1e9 + 1.0), s.b.param(2));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(e->grid().frame_start(9));
  // what the writer draws
  const auto held = drawn_path(impl_of(*e), sc.nodes[line], line, draw_scene_map(sc.nodes[line].world, nullptr));
  ASSERT_TRUE(held);
  const auto& g = *held;
  EXPECT_EQ(g.verbs, (std::vector<std::uint8_t>{std::uint8_t(V::MoveTo), std::uint8_t(V::CubicTo)}));
  double reach = 0;
  for (std::size_t k = 0; k < g.points.size(); k += 2) reach = std::max(reach, std::abs(g.points[k]));
  EXPECT_EQ(reach, 0.9e9 + 1.0);
}

}  // namespace
}  // namespace palladion::eval::test
