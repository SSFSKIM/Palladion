// Scene evaluation, FrameSnapshot and frame keys (K1.d): transforms and tracks at
// any time; the snapshot's one encoding; equal bytes in any frame order and from
// fresh evaluators; equal keys over a hold; a beat's key sequence kept under a
// whole-frame shift; every semantic snapshot field in the frame key; sampled and
// traced curves and kernels from the package alone.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <array>
#include <bit>
#include <functional>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <random>
#include <set>
#include <tuple>
#include <type_traits>
#include <vector>

#include "../src/scene_impl.h"
#include "palladion/eval/bake.h"
#include "palladion/eval/captures.h"
#include "palladion/eval/curve_clip.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/range.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/light_colour.h"
#include "palladion/ir/snapshot.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using V = S::PathVerb;

/// A vector's length; an empty vector is stored absent.
template <class V>
std::size_t count(const V* v) {
  return v ? v->size() : 0;
}

double prop(const EvaluatedScene& s, std::uint32_t node, P p, int k = 0) { return s.nodes[node][p][std::size_t(k)]; }

// ------------------------------------------------------------------ evaluation

TEST(SceneEvaluation, TransformsOpacityAndVisibilityComposeDownTheTree) {
  Package s;
  const auto parent = s.group();
  s.base(parent, P::Translation, constant({1, 2, 0}));
  s.base(parent, P::Opacity, constant({0.5}));
  const auto child = s.path(parent, unit_square());
  s.base(child, P::Angle, constant({std::numbers::pi / 2}));
  s.base(child, P::Scale, constant({2, 3, 1}));
  s.base(child, P::Opacity, constant({0.5}));
  const auto hidden = s.group(parent);
  s.base(hidden, P::Visible, constant({0}));
  const auto under = s.path(hidden, unit_square());
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(0);
  const Mat4& w = sc.nodes[child].world;
  // T(1, 2) * Rz(pi/2) * S(2, 3): x -> (0, 2), y -> (-3, 0).
  EXPECT_NEAR(w[0], 0, 1e-15);
  EXPECT_DOUBLE_EQ(w[1], 2);
  EXPECT_DOUBLE_EQ(w[4], -3);
  EXPECT_NEAR(w[5], 0, 1e-15);
  EXPECT_DOUBLE_EQ(w[12], 1);
  EXPECT_DOUBLE_EQ(w[13], 2);
  EXPECT_DOUBLE_EQ(sc.nodes[child].opacity, 0.25);
  EXPECT_TRUE(sc.nodes[child].visible);
  EXPECT_FALSE(sc.nodes[hidden].visible);
  EXPECT_FALSE(sc.nodes[under].visible);
  // The square's bounds: x in 1 +- 3, y in 2 +- 2.
  EXPECT_NEAR(sc.nodes[child].bounds.min[0], -2, 1e-12);
  EXPECT_NEAR(sc.nodes[child].bounds.max[0], 4, 1e-12);
  EXPECT_NEAR(sc.nodes[child].bounds.min[1], 0, 1e-12);
  EXPECT_NEAR(sc.nodes[child].bounds.max[1], 4, 1e-12);
  EXPECT_TRUE(sc.nodes[parent].bounds.empty());
  EXPECT_EQ(sc.nodes[child].embedding, S::Embedding::Screen);
  // Every property is evaluated, its unset value where none is set.
  EXPECT_EQ(prop(sc, child, P::StrokeWidth), 0.04);
  EXPECT_EQ(prop(sc, child, P::Rotation, 3), 1.0);

  // In the snapshot: the hidden subtree draws nothing; the stroke (unset width
  // 0.04, opacity 1) draws, the fill (unset opacity 0) does not.
  const auto bytes = snapshot_of(*e, 0);
  const auto& o = *root(bytes).overlay();
  ASSERT_EQ(o.steps()->size(), 1u);
  ASSERT_EQ(o.steps()->Get(0)->draws()->size(), 1u);
  const S::Draw2D& d = *o.steps()->Get(0)->draws()->Get(0);
  EXPECT_NE(d.stroke(), nullptr);
  EXPECT_EQ(d.opacity(), 0.25f);
  EXPECT_EQ(d.transform()->m()->Get(4), 1.0f);
  EXPECT_EQ(d.transform()->m()->Get(5), 2.0f);
  EXPECT_EQ(d.entity(), child + 1);  // the build's entity table: entry i + 1 names node i
}

// A sub-element entity (a later stage's, such as a chart's mark) on a node that is
// not a glyph does not take the node's own entity id, wherever the table holds it.
TEST(SceneEvaluation, ASubElementEntityIsNotItsNodesEntity) {
  Package s;
  const auto parent = s.group();
  const auto child = s.path(parent, unit_square());
  auto b = build(s, [&](ir::PackageBuild& pb) {
    auto mark = std::make_unique<S::EntityT>();
    mark->node = child;
    mark->sub_element = 0;
    auto& entities = pb.object().entities;
    entities.insert(entities.begin() + 1, std::move(mark));
  });
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 0);
  const auto& o = *root(bytes).overlay();
  ASSERT_EQ(o.steps()->Get(0)->draws()->size(), 1u);
  EXPECT_EQ(o.steps()->Get(0)->draws()->Get(0)->entity(), child + 2);  // past the inserted entry
}

/// A lead of `lead` frames, then a beat of clips on two nodes (FD6's shift fixture).
struct Beat {
  Package s;
  std::uint32_t lead_iv, a, gap, c, shape, mover, cam, surf;

  Beat(std::int64_t lead, std::int64_t num = 60, std::int64_t den = 1, bool time_leaf = false) : s(num, den) {
    lead_iv = s.frames(lead, "lead");
    a = s.frames(10, "a");
    gap = s.frames(5, "gap");
    c = s.frames(10, "c");
    const auto tail = s.frames(6, "tail");
    s.t().root = s.seq({lead_iv, a, gap, c, tail});

    shape = s.path(0, unit_square(), S::FillRule::EvenOdd);
    s.base(shape, P::FillOpacity, constant({1}));
    s.base(shape, P::Opacity, constant({0.2}));
    // a: opacity 0 -> 0.8, linear; gap: an additive 0 -> 0.1; c: from_current() -> 0.5, rate p^2.
    s.tween(shape, P::Opacity, a, constant({0}), constant({0.8}));
    s.tween(shape, P::Opacity, gap, constant({0}), constant({0.1}), S::ClipMode::Additive);
    const E p = s.b.param(0);
    s.tween(shape, P::Opacity, c, from_current(), constant({0.5}), S::ClipMode::Absolute, 0, (p * p).id);
    // An ExprClip of clip-local seconds on a, then a spring from the end value on c.
    const E local = s.b.param(0);
    const E zero = s.b.constant(0);
    s.expr_clip(shape, P::Translation, a, {(local * 3.0).id, zero.id, zero.id});
    s.spring(shape, P::Translation, c, constant({-1, 0.5, 0}), 120, 22);
    if (time_leaf) s.base(shape, P::FillColor, expr({(s.b.time() * 0.0 + s.b.time()).id, zero.id, zero.id}));

    // 3D: a camera that holds, a surface whose translation follows an ExprClip.
    cam = s.camera();
    s.base(cam, P::Translation, constant({0, -6, 1}));
    s.base(cam, P::Rotation, constant({std::sin(std::numbers::pi / 4), 0, 0, std::cos(std::numbers::pi / 4)}));
    const E u = s.b.param(0), v = s.b.param(1);
    surf = s.surface(0, u, v, u * v);
    mover = surf;
    s.expr_clip(surf, P::Translation, c, {zero.id, (local * 0.5).id, zero.id});
    s.light();
  }
};

/// K9's layout stage, as far as evaluation reads it: one LayoutBox per (node, frame).
struct Box {
  std::uint32_t node;
  std::int64_t frame;
  std::array<double, 2> origin, min, max;
  double baseline = 0;
};
std::function<void(ir::PackageBuild&)> layout(std::vector<Box> boxes, bool with_origin = true) {
  return [boxes = std::move(boxes), with_origin](ir::PackageBuild& pb) {
    auto& baked = pb.object().baked;
    for (const Box& x : boxes) {
      auto box = std::make_unique<S::LayoutBoxT>();
      box->node = x.node;
      box->frame = x.frame;
      box->min = std::make_unique<S::Vec2>(x.min[0], x.min[1]);
      box->max = std::make_unique<S::Vec2>(x.max[0], x.max[1]);
      box->baseline = x.baseline;
      if (with_origin) box->origin = std::make_unique<S::Vec2>(x.origin[0], x.origin[1]);
      baked->layout.push_back(std::move(box));
    }
  };
}

TEST(SceneEvaluation, LayoutBoxesPlaceNodesAtTheirKeyPoses) {
  // A row at (1, 2) of three leaves (unit squares): `plain`; `offset`, with an
  // authored translation and a quarter turn; `padded`, whose content origin lies
  // inside its border box. Two key poses, frames 10 and 40; `free` has no box.
  Package s;
  S::NodeKindUnion flex;
  flex.Set(S::FlexContainerT{});
  const auto row = s.add(std::move(flex), 0, "Row");
  s.base(row, P::Translation, constant({1, 2, 0}));
  const auto plain = s.path(row, unit_square());
  const auto offset = s.path(row, unit_square());
  s.base(offset, P::Translation, constant({0.25, 0.5, 0}));
  s.base(offset, P::Angle, constant({std::numbers::pi / 2}));
  const auto padded = s.path(row, unit_square());
  const auto free = s.path(row, unit_square());
  s.base(free, P::Translation, constant({5, 5, 0}));
  s.t().root = s.frames(60);
  auto b = build(s, layout({
                        {plain, 10, {1, 0}, {0, -1}, {2, 1}},
                        {offset, 10, {4, 0}, {3, -1}, {5, 1}},
                        {padded, 10, {7.5, -0.5}, {6, -1.5}, {9, 1.5}},
                        {plain, 40, {1, 0}, {0, -1}, {2, 1}},
                        {offset, 40, {4.5, 0}, {3.5, -1}, {5.5, 1}},
                        {padded, 40, {8.5, -0.5}, {7, -1.5}, {10, 1.5}},
                    }));
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  auto at = [&](std::int64_t t, std::uint32_t n) {
    const Mat4 w = e->evaluate(t).nodes[n].world;
    return std::array<double, 2>{w[12], w[13]};
  };
  using XY = std::array<double, 2>;
  const std::int64_t f = s.frame;
  // Before the first pose the first applies; a pose holds, unblended, until the next.
  for (std::int64_t t : {std::int64_t(0), 10 * f, 25 * f, 40 * f - 1}) {
    EXPECT_EQ(at(t, plain), (XY{2, 2})) << t;
    EXPECT_EQ(at(t, padded), (XY{8.5, 1.5})) << t;
    // Container, then the origin, then the authored translation and turn.
    EXPECT_EQ(at(t, offset), (XY{5.25, 2.5})) << t;
  }
  for (std::int64_t t : {40 * f, 59 * f}) {
    EXPECT_EQ(at(t, plain), (XY{2, 2})) << t;
    EXPECT_EQ(at(t, padded), (XY{9.5, 1.5})) << t;
    EXPECT_EQ(at(t, offset), (XY{5.75, 2.5})) << t;
  }
  EXPECT_EQ(at(25 * f, free), (XY{6, 7}));
  // The authored turn is about the node's local origin, which sits at `origin`.
  const EvaluatedScene sc = e->evaluate(0);
  EXPECT_NEAR(sc.nodes[offset].world[0], 0, 1e-15);
  EXPECT_DOUBLE_EQ(sc.nodes[offset].world[1], 1);
  // Bounds follow the placed geometry, not [min, max]: the padded square at 8.5.
  EXPECT_DOUBLE_EQ(sc.nodes[padded].bounds.min[0], 7.5);
  EXPECT_DOUBLE_EQ(sc.nodes[padded].bounds.max[1], 2.5);
  // The snapshot follows: a held pose keeps its key, a new pose changes it.
  EXPECT_EQ(key_of(*e, 0), key_of(*e, 25));
  EXPECT_NE(key_of(*e, 39), key_of(*e, 40));
}

TEST(SceneEvaluation, MalformedLayoutBoxesAreRefused) {
  auto refused = [](bool with_origin, std::vector<Box> boxes) {
    Package s;
    const auto leaf = s.path(0, unit_square());
    for (Box& x : boxes)
      if (x.node == 1) x.node = leaf;
    auto b = build(s, layout(std::move(boxes), with_origin));
    if (!b) return std::string("no build");
    ir::Diagnostics d;
    EXPECT_FALSE(SceneEvaluator::create(*b->container, d));
    return messages(d);
  };
  EXPECT_NE(refused(true, {{1, 0, {}, {}, {}}, {1, 0, {}, {}, {}}}).find("two layout boxes"), std::string::npos);
  EXPECT_NE(refused(false, {{1, 0, {}, {}, {}}}).find("no origin"), std::string::npos);
  EXPECT_NE(refused(true, {{7, 0, {}, {}, {}}}).find("out of range"), std::string::npos);
}

/// The layout stage's travels (package.fbs LayoutTravel), hand-made rows: node, start,
/// end, until (frames), from, to, and the rate's expression node.
struct Travel {
  std::uint32_t node;
  std::int64_t start, end, until;
  std::array<double, 2> from, to;
  std::uint32_t rate = kNone;
};
std::function<void(ir::PackageBuild&)> travel(std::vector<Box> boxes, std::vector<Travel> travels) {
  return [boxes = std::move(boxes), travels = std::move(travels)](ir::PackageBuild& pb) {
    layout(boxes)(pb);
    for (const Travel& x : travels) {
      auto row = std::make_unique<S::LayoutTravelT>();
      row->node = x.node;
      row->start = x.start;
      row->end = x.end;
      row->until = x.until;
      row->from = std::make_unique<S::Vec2>(x.from[0], x.from[1]);
      row->to = std::make_unique<S::Vec2>(x.to[0], x.to[1]);
      row->rate = x.rate;
      pb.object().baked->layout_travel.push_back(std::move(row));
    }
  };
}

/// A node's world x and y at `t`, in S3 or in an instant's state.
std::array<double, 2> world_xy(const SceneEvaluator& e, std::int64_t t, std::uint32_t n,
                               std::optional<InstantState> state = {}) {
  ir::Diagnostics d;
  const EvaluatedScene sc = state ? e.evaluate_in(t, *state, d) : e.evaluate(t);
  EXPECT_TRUE(d.items().empty()) << messages(d);
  return {sc.nodes[n].world[12], sc.nodes[n].world[13]};
}

TEST(SceneEvaluation, ATravelPlacesItsNodeOverItsFramesAtEveryInstant) {
  // At 10 fps: a row at (1, 2) holds `lin`, travelling (1, 0) -> (2, 0) over frames
  // 10 to 30, linear; and `eased`, (0, 1) -> (4, 1) at rate p^2. `loose`, under a plain
  // group, travels too: travels are the node's, whatever its parent.
  Package s(10);
  S::NodeKindUnion flex;
  flex.Set(S::FlexContainerT{});
  const auto row = s.add(std::move(flex), 0, "Row");
  s.base(row, P::Translation, constant({1, 2, 0}));
  const auto lin = s.path(row, unit_square());
  const auto eased = s.path(row, unit_square());
  const auto loose = s.path(s.group(), unit_square());
  const E p = s.b.param(0);
  const std::uint32_t squared = (p * p).id;
  s.t().root = s.frames(40);
  auto b = build(s, travel(
                        {
                            {lin, 0, {1, 0}, {0, -1}, {2, 1}},
                            {lin, 30, {2, 0}, {1, -1}, {3, 1}},
                            {eased, 0, {0, 1}, {-1, 0}, {1, 2}},
                            {eased, 30, {4, 1}, {3, 0}, {5, 2}},
                            {loose, 0, {0, 0}, {-1, -1}, {1, 1}},
                            {loose, 20, {-2, 0}, {-3, -1}, {-1, 1}},
                        },
                        {
                            {lin, 10, 30, 30, {1, 0}, {2, 0}},
                            {eased, 10, 30, 30, {0, 1}, {4, 1}, squared},
                            {loose, 0, 20, 20, {0, 0}, {-2, 0}},
                        }));
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  using XY = std::array<double, 2>;
  const std::int64_t f = s.frame;
  // Before the span the box in force; at its start `from`; then from + (to - from) * rate(p).
  EXPECT_EQ(world_xy(*e, 5 * f, lin), (XY{2, 2}));
  EXPECT_EQ(world_xy(*e, 10 * f, lin), (XY{2, 2}));
  EXPECT_EQ(world_xy(*e, 20 * f, lin), (XY{2.5, 2}));
  EXPECT_EQ(world_xy(*e, 20 * f, eased), (XY{1 + 0 + 4 * 0.25, 3}));
  // At every shutter step, p from Flicks: a quarter of a frame into frame 20 is p = 10.25 / 20.
  EXPECT_DOUBLE_EQ(world_xy(*e, 20 * f + f / 4, lin)[0], 1 + 1 + 10.25 / 20);
  EXPECT_DOUBLE_EQ(world_xy(*e, 20 * f + f / 4, eased)[0], 1 + 4 * ((10.25 / 20) * (10.25 / 20)));
  EXPECT_DOUBLE_EQ(world_xy(*e, 30 * f - 1, lin)[0], 1 + 1 + double(20 * f - 1) / double(20 * f));
  // From `until` the box in force again.
  EXPECT_EQ(world_xy(*e, 30 * f, lin), (XY{3, 2}));
  EXPECT_EQ(world_xy(*e, 35 * f, eased), (XY{5, 3}));
  EXPECT_EQ(world_xy(*e, 10 * f, loose), (XY{-1, 0}));
  EXPECT_EQ(world_xy(*e, 20 * f, loose), (XY{-2, 0}));
  // The frame key follows the travel: every frame of it differs, and the hold after it does not.
  EXPECT_NE(key_of(*e, 19), key_of(*e, 20));
  EXPECT_EQ(key_of(*e, 30), key_of(*e, 35));
}

TEST(SceneEvaluation, ALaterTravelTakesTheNodeOverAtTheEarliersUntil) {
  // `first` would run frames 0 to 40 at rate p^2 but `second` takes the node over at 20,
  // from a point of its own: each travel is evaluated alone, the earlier one never past
  // its `until`. The rows are hand-made; a build's take-over starts where the earlier
  // one left the node.
  Package s(10);
  const auto sq = s.path(0, unit_square());
  const E p = s.b.param(0);
  const std::uint32_t squared = (p * p).id;
  s.t().root = s.frames(70);
  auto b = build(s, travel(
                        {
                            {sq, 0, {1, 0}, {0, -1}, {2, 1}},
                            {sq, 40, {3, 0}, {2, -1}, {4, 1}},
                            {sq, 60, {7, 0}, {6, -1}, {8, 1}},
                        },
                        {
                            {sq, 0, 40, 20, {1, 0}, {3, 0}, squared},
                            {sq, 20, 60, 60, {1.75, 0}, {7, 0}},
                        }));
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const std::int64_t f = s.frame;
  EXPECT_EQ(world_xy(*e, 0, sq)[0], 1);
  EXPECT_EQ(world_xy(*e, 10 * f, sq)[0], 1 + 2 * 0.0625);
  EXPECT_EQ(world_xy(*e, 20 * f, sq)[0], 1.75);               // the second, at p = 0
  EXPECT_EQ(world_xy(*e, 40 * f, sq)[0], 1.75 + 5.25 * 0.5);  // the box at 40 never shows
  EXPECT_EQ(world_xy(*e, 60 * f, sq)[0], 7);
  // At the hand-over instant the left limit is the first travel's own, at p = 0.5;
  // with the steps applied, the second's `from`.
  EXPECT_EQ(world_xy(*e, 20 * f, sq, InstantState::LeftLimit)[0], 1 + 2 * 0.25);
  EXPECT_EQ(world_xy(*e, 20 * f, sq, InstantState::StepsApplied)[0], 1.75);
}

TEST(SceneEvaluation, BothStatesOfATravelsStartAreItsFromAndItsUntilsLeftLimitIsItsOwn) {
  // A pose lands exactly at frame 10, where the travel starts from a point of its own
  // (hand-made: neither box), and the travel ends on the scene's last frame: its
  // `until` is the scene's end, frame 30.
  Package s(10);
  const auto sq = s.path(0, unit_square());
  s.t().root = s.frames(30);
  auto b = build(s, travel(
                        {
                            {sq, 0, {0, 0}, {-1, -1}, {1, 1}},
                            {sq, 10, {3, 0}, {2, -1}, {4, 1}},
                            {sq, 30, {5, 0}, {4, -1}, {6, 1}},
                        },
                        {{sq, 10, 30, 30, {1, 0}, {5, 0}}}));
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  ASSERT_EQ(e->duration(), 30);
  const std::int64_t f = s.frame;
  using XY = std::array<double, 2>;
  EXPECT_EQ(world_xy(*e, 10 * f - 1, sq), (XY{0, 0}));  // the box before the pose
  for (auto st : {InstantState::LeftLimit, InstantState::StepsApplied})
    EXPECT_EQ(world_xy(*e, 10 * f, sq, st), (XY{1, 0})) << int(st);
  EXPECT_EQ(world_xy(*e, 10 * f, sq), (XY{1, 0}));
  EXPECT_EQ(world_xy(*e, 15 * f, sq), (XY{2, 0}));  // the box at 10 never shows
  // The last frame is inside the travel; at the scene's end its left limit is the
  // travel's own at p = 1, and the state with the steps applied the box at 30.
  EXPECT_DOUBLE_EQ(world_xy(*e, 29 * f, sq)[0], 1 + 4 * 0.95);
  EXPECT_EQ(world_xy(*e, 30 * f, sq, InstantState::LeftLimit), (XY{5, 0}));
  EXPECT_EQ(world_xy(*e, 30 * f, sq, InstantState::StepsApplied), (XY{5, 0}));
  // Inside a frame the left limit is the value there.
  EXPECT_EQ(world_xy(*e, 20 * f + 7, sq, InstantState::LeftLimit), world_xy(*e, 20 * f + 7, sq));
  // The last frame's snapshot, at 8 steps, moves.
  EXPECT_GT(root(snapshot_of(*e, 29, 8)).overlay()->steps()->size(), 1u);
}

TEST(SceneEvaluation, TheLayoutStagesTravelVectorsPlaceTheirNode) {
  // V8's vectors (the layout stage's fixtures at 10 fps): an item of a row at the
  // origin, its baked boxes and travels, and its origin x at five times (seconds).
  struct Fixture {
    const char* name;
    std::vector<std::pair<std::int64_t, double>> boxes;  // frame, origin x (y 0)
    double baseline;                                     // every box's, as the stage wrote it
    std::vector<Travel> travels;                         // node 0 stands for the item
    bool squared_first = false;                          // the first travel's rate is p^2
    std::vector<std::pair<double, double>> origins;      // seconds, origin x
  };
  const std::vector<Fixture> fixtures = {
      {"simple span", {{0, 1}, {30, 2}}, -1, {{0, 10, 30, 30, {1, 0}, {2, 0}}}, false,
       {{0.5, 1}, {1.0, 1}, {2.0, 1.5}, {2.05, 1.525}, {3.0, 2}, {3.5, 2}}},
      {"simple span, rate p^2", {{0, 1}, {30, 2}}, -1, {{0, 10, 30, 30, {1, 0}, {2, 0}}}, true,
       {{0.5, 1}, {1.0, 1}, {2.0, 1.25}, {3.0, 2}, {3.5, 2}}},
      {"take-over", {{0, 1}, {40, 2}, {60, 4}}, 0, {{0, 0, 40, 20, {1, 0}, {2, 0}}, {0, 20, 60, 60, {1.25, 0}, {4, 0}}},
       true, {{0.0, 1}, {1.0, 1.0625}, {2.0, 1.25}, {4.0, 2.625}, {6.0, 4}, {6.5, 4}}},
      {"absorbed", {{0, -1.5}, {40, -0.5}, {60, -1}}, 0, {{0, 0, 60, 60, {-1.5, 0}, {-1, 0}}}, false,
       {{0.0, -1.5}, {2.0, -1.5 + 0.5 / 3}, {4.0, -1.5 + 0.5 * (2.0 / 3)}, {6.0, -1}, {6.5, -1}}},
  };
  for (const Fixture& x : fixtures) {
    Package s(10);
    S::NodeKindUnion flex;
    flex.Set(S::FlexContainerT{});
    const auto row = s.add(std::move(flex), 0, "Row");
    const auto item = s.path(row, unit_square());
    const E p = s.b.param(0);
    const std::uint32_t squared = (p * p).id;
    s.t().root = s.frames(70);
    std::vector<Box> boxes;
    for (const auto& [f, ox] : x.boxes) boxes.push_back({item, f, {ox, 0}, {ox - 1, -1}, {ox + 1, 1}, x.baseline});
    std::vector<Travel> travels = x.travels;
    for (Travel& t : travels) t.node = item;
    if (x.squared_first) travels[0].rate = squared;
    auto b = build(s, travel(boxes, travels));
    ASSERT_TRUE(b) << x.name;
    auto e = evaluator(*b);
    ASSERT_TRUE(e) << x.name;
    for (const auto& [seconds, ox] : x.origins) {
      const std::int64_t t = std::int64_t(std::llround(seconds * 20)) * (s.frame / 2);  // whole half-frames
      const auto xy = world_xy(*e, t, item);
      EXPECT_DOUBLE_EQ(xy[0], ox) << x.name << " at " << seconds << " s";
      EXPECT_EQ(xy[1], 0) << x.name << " at " << seconds << " s";
    }
  }
}

TEST(SceneEvaluation, ACurveThatFollowsATravelIsDrawnAsItWasAfterALongerLead) {
  // Waves that read the place of a laid-out item: its travel is counted from as a clip is (ReadsAhead), and poses that are
  // not in force over it (`more`: one before, one after) say nothing. `on`: the time moves them besides.
  const auto shot = [](std::int64_t lead, bool more = false, bool on = false) {
    Package s(10);
    S::NodeKindUnion flex;
    flex.Set(S::FlexContainerT{});
    const auto row = s.add(std::move(flex), 0, "Row");
    const auto item = s.path(row, unit_square());
    auto place = std::make_unique<S::ReadT>();
    place->node = item;
    place->channel = S::ReadChannel::World;
    place->component = 12;
    s.pkg->composition->reads.push_back(std::move(place));
    const E t = s.b.param(0), at = on ? s.b.read(0) + s.b.time() : s.b.read(0);
    E sum = sin(2 * t);
    for (int k = 1; k < 4; ++k) sum = sum + sin((k + 1) * 2.0 * t + double(k) * at) * std::pow(0.5, k);
    std::vector<std::uint32_t> waves;
    for (const double size : {1.0, 2.0, 3.0}) waves.push_back(s.curve(0, size * t, size * sum, -3, 3));
    s.t().root = s.frames(lead + 50);
    std::vector<Box> poses = {{item, 0, {0, 0}, {-1, -1}, {1, 1}, -1}, {item, lead + 40, {2, 0}, {1, -1}, {3, 1}, -1}};
    if (more) {
      poses.insert(poses.begin() + 1, {item, 3, {0, 0}, {-1, -1}, {1, 1}, -1});
      poses.push_back({item, lead + 45, {4, 0}, {3, -1}, {5, 1}, -1});
    }
    return std::pair{build(s, travel(std::move(poses), {{item, lead, lead + 40, lead + 40, {0, 0}, {2, 0}}})), waves};
  };
  const auto [first, waves] = shot(10);
  ASSERT_TRUE(first);
  const auto as_it_was = evaluator(*first);
  const auto points = [](const SceneEvaluator& e, std::uint32_t n, std::int64_t f) {
    return e.evaluate(e.grid().frame_start(f)).nodes[n].geometry.path->points;
  };
  std::vector<std::vector<std::vector<double>>> want(waves.size());
  const std::uint64_t before = curves_cut();
  for (std::size_t k = 0; k < waves.size(); ++k)
    for (std::int64_t f = 0; f < 50; ++f) want[k].push_back(points(*as_it_was, waves[k], 10 + f));
  // Five runs of eight frames over the travel, two over the rest after it.
  EXPECT_EQ(curves_cut() - before, waves.size() * 7);
  for (const auto [later, more] : {std::pair<std::int64_t, bool>{1, false}, {3, false}, {6, false}, {0, true}, {3, true}}) {
    const auto [longer, same] = shot(10 + later, more);
    ASSERT_TRUE(longer);
    const auto now = evaluator(*longer);
    for (std::int64_t f = 0; f < (more ? 45 : 50); ++f)
      for (std::size_t k = 0; k < waves.size(); ++k)
        EXPECT_EQ(want[k][std::size_t(f)], points(*now, same[k], 10 + later + f)) << "frame " << f << ", " << later << " later" << (more ? ", more poses" : "");
  }
  const auto [plain, moving] = shot(10, false, true);
  const auto [other, same] = shot(10, true, true);
  ASSERT_TRUE(plain && other);
  const auto a = evaluator(*plain), b = evaluator(*other);
  // What it reads in the run of frames about `f`.
  const auto about = [](const SceneEvaluator& e, std::uint32_t n, std::int64_t f) {
    const SceneEvaluator::Impl& impl = impl_of(e);
    const NodePrep& p = impl.nodes[n];
    const std::int64_t t = e.grid().frame_start(f);
    std::vector<double> values(p.curve_split->instant.output_count()), out;
    p.curve_split->instant.evaluate(Point{FrameGrid::seconds(t), {}, e.evaluate(t).reads}, std::span<double>(values));
    if (const auto cuts = impl.timed_cuts(p, t, values, p.last->latest().exponent))
      for (const Interval& v : cuts->around) out.push_back(v.lo), out.push_back(v.hi);
    return out;
  };
  for (std::int64_t f = 11; f < 55; ++f) {
    const auto want = about(*a, moving[0], f);
    EXPECT_EQ(want.empty(), f == 50) << f;  // where it may have stood before
    EXPECT_EQ(want, about(*b, same[0], f)) << "frame " << f << " on the clock";
  }
}

TEST(SceneEvaluation, AStepAtATravelsStartIsWhereTheTravelLeavesFrom) {
  // A box at frame 10 and a travel from that box's origin starting at 10 (the layout
  // stage's ordinary case): the step shows at 10, in every state of the instant.
  Package s(10);
  const auto sq = s.path(0, unit_square());
  s.t().root = s.frames(30);
  auto b = build(s, travel({{sq, 0, {0, 0}, {-1, -1}, {1, 1}},
                            {sq, 10, {3, 0}, {2, -1}, {4, 1}},
                            {sq, 20, {5, 0}, {4, -1}, {6, 1}}},
                           {{sq, 10, 20, 20, {3, 0}, {5, 0}}}));
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  using XY = std::array<double, 2>;
  const std::int64_t f = s.frame;
  EXPECT_EQ(world_xy(*e, 10 * f - 1, sq), (XY{0, 0}));
  for (auto st : {InstantState::LeftLimit, InstantState::StepsApplied})
    EXPECT_EQ(world_xy(*e, 10 * f, sq, st), (XY{3, 0})) << int(st);
  EXPECT_EQ(world_xy(*e, 10 * f, sq), (XY{3, 0}));
  EXPECT_EQ(world_xy(*e, 15 * f, sq), (XY{4, 0}));
  EXPECT_EQ(world_xy(*e, 20 * f, sq, InstantState::LeftLimit), (XY{5, 0}));
  EXPECT_EQ(world_xy(*e, 20 * f, sq), (XY{5, 0}));
}

TEST(SceneEvaluation, TheLeftLimitAtATravelsStartIsItsFromWhateverItsRate) {
  // Rate 1 - p, which the validator allows: the travel shows `to` at its start, but
  // the left limit there, with no travel before it, is its `from`.
  Package s(10);
  const auto sq = s.path(0, unit_square());
  const std::uint32_t back = (1.0 - s.b.param(0)).id;
  s.t().root = s.frames(30);
  auto b = build(s, travel({{sq, 0, {0, 0}, {-1, -1}, {1, 1}}, {sq, 20, {5, 0}, {4, -1}, {6, 1}}},
                           {{sq, 10, 20, 20, {1, 0}, {5, 0}, back}}));
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  using XY = std::array<double, 2>;
  const std::int64_t f = s.frame;
  EXPECT_EQ(world_xy(*e, 10 * f, sq, InstantState::LeftLimit), (XY{1, 0}));
  EXPECT_EQ(world_xy(*e, 10 * f, sq), (XY{5, 0}));
  EXPECT_EQ(world_xy(*e, 15 * f, sq), (XY{3, 0}));
  EXPECT_EQ(world_xy(*e, 20 * f, sq, InstantState::LeftLimit), (XY{1, 0}));  // its own limit, p = 1
}

TEST(SceneEvaluation, ATravellingNodesChildAndAWorldReadOfItFollowIt) {
  Package s(10);
  const auto sq = s.path(s.group(), unit_square());
  const auto child = s.path(sq, unit_square());
  s.base(child, P::Translation, constant({0, 1, 0}));
  auto r = std::make_unique<S::ReadT>();
  r->node = child;
  r->channel = S::ReadChannel::World;
  r->component = 12;
  s.pkg->composition->reads.push_back(std::move(r));
  const auto reader = s.path(0, unit_square());
  s.base(reader, P::Translation, expr({s.b.read(0).id, s.b.constant(0).id, s.b.constant(0).id}));
  s.t().root = s.frames(20);
  auto b = build(s, travel({{sq, 0, {0, 0}, {-1, -1}, {1, 1}}, {sq, 10, {2, 0}, {1, -1}, {3, 1}}},
                           {{sq, 0, 10, 10, {0, 0}, {2, 0}}}));
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  using XY = std::array<double, 2>;
  const std::int64_t f = s.frame;
  EXPECT_EQ(world_xy(*e, 5 * f, child), (XY{1, 1}));
  EXPECT_EQ(world_xy(*e, 5 * f, reader), (XY{1, 0}));
  EXPECT_DOUBLE_EQ(world_xy(*e, 5 * f + f / 2, reader)[0], 1.1);
  EXPECT_EQ(world_xy(*e, 10 * f, reader), (XY{2, 0}));
}

TEST(SceneEvaluation, MalformedTravelsAreRefused) {
  auto refused = [](Travel t, std::function<void(S::LayoutTravelT&)> spoil = {}, bool reading_rate = false) {
    Package s(10);
    const auto leaf = s.path(0, unit_square());
    if (t.node == 1) t.node = leaf;
    const auto reader = s.path(0, unit_square());
    s.base(reader, P::Translation, constant({1, 0, 0}));
    auto r = std::make_unique<S::ReadT>();
    r->node = reader;
    r->channel = S::ReadChannel::Property;
    r->property = P::Translation;
    s.pkg->composition->reads.push_back(std::move(r));
    if (reading_rate) t.rate = (s.b.param(0) * s.b.read(0)).id;
    s.t().root = s.frames(20);
    auto b = build(s, [&](ir::PackageBuild& pb) {
      travel({}, {t})(pb);
      if (spoil) spoil(*pb.object().baked->layout_travel.back());
    });
    if (!b) return std::string("no build");
    ir::Diagnostics d;
    EXPECT_FALSE(SceneEvaluator::create(*b->container, d));
    return messages(d);
  };
  // The validator's checks run first (check_layout, and a baked sink that reads); the
  // evaluator's own: frames it can place in Flicks.
  EXPECT_NE(refused({7, 0, 10, 10, {}, {}}).find("node 7 does not exist"), std::string::npos);
  EXPECT_NE(refused({1, 0, 10, 10, {}, {}}, [](S::LayoutTravelT& t) { t.from.reset(); }).find("from and to"),
            std::string::npos);
  EXPECT_NE(refused({1, 0, std::int64_t(1) << 62, 10, {}, {}}).find("Baked.layout_travel[0]: its frames are out of"),
            std::string::npos);
  // Each frame in range, but t(end) - t(start) past int64: refused, not overflowed.
  const std::int64_t far = 100'000'000'000;
  EXPECT_NE(refused({1, -far, far, 10, {}, {}}).find("Baked.layout_travel[0]: its span does not fit in int64 Flicks"),
            std::string::npos);
  const std::string reads = refused({1, 0, 10, 10, {}, {}}, {}, true);
  EXPECT_NE(reads.find("baked.layout_travel[0].rate) reads another node"), std::string::npos)
      << reads;
}

// ------------------------------------------------------------------ a spring not baked yet

/// A scene of two squares, one tweened, then (with `tracker`) a Tracker whose Value
/// follows a spring, last; `read` makes the second square's x read it. Built with the
/// spring's bake removed: a package between the layout stage and the spring bake.
std::unique_ptr<Built> unbaked_spring(bool tracker, bool read) {
  Package s;
  const auto iv = s.frames(12);
  s.t().root = iv;
  const auto a = s.path(0, unit_square());
  s.tween(a, P::Translation, iv, constant({0, 0, 0}), constant({1, 0, 0}));
  const auto b = s.path(0, unit_square());
  if (read) {
    auto r = std::make_unique<S::ReadT>();
    r->node = b + 1;  // the tracker
    r->channel = S::ReadChannel::Property;
    r->property = P::Value;
    s.pkg->composition->reads.push_back(std::move(r));
    s.base(b, P::Translation, expr({s.b.read(0).id, s.b.constant(0).id, s.b.constant(0).id}));
  } else {
    s.base(b, P::Translation, constant({0, 2, 0}));
  }
  if (tracker) {
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    const auto t = s.add(std::move(k), 0, "Tracker");
    s.base(t, P::Value, constant({0, 0}));
    s.spring(t, P::Value, iv, constant({1, 0}), 120, 22);
  }
  return build(s, [](ir::PackageBuild& pb) { pb.object().baked->tracks.clear(); });
}

std::optional<SceneEvaluator> deferred(const Built& b) {
  ir::Diagnostics d;
  auto e = SceneEvaluator::create(*b.container, d, EvaluatorOptions{.defer_missing_bakes = true});
  EXPECT_TRUE(e) << messages(d);
  return e;
}

TEST(SceneEvaluation, AMissingSpringBakeIsRefusedAtCreationByDefault) {
  auto b = unbaked_spring(true, false);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  EXPECT_FALSE(SceneEvaluator::create(*b->container, d));
  EXPECT_NE(messages(d).find("the Spring has no bake"), std::string::npos) << messages(d);
}

TEST(SceneEvaluation, AQueryReachingASpringNotBakedYetIsRefusedNamingTheChain) {
  auto b = unbaked_spring(true, true);
  ASSERT_TRUE(b);
  auto e = deferred(*b);
  ASSERT_TRUE(e);
  const std::string chain =
      "BAKE_INPUT_UNAVAILABLE: Path (node 2) reaches a value not baked yet, through Path (node 2) -> Tracker "
      "(node 3): Tracker (node 3).value follows a Spring (Composition.tracks[1] clip 0) that is not baked yet: "
      "springs are baked after this stage\n";
  ir::Diagnostics d;
  EXPECT_FALSE(e->snapshot(3, {1}, d));
  EXPECT_EQ(messages(d), chain);
  ir::Diagnostics q;
  const std::uint32_t reader[] = {2}, other[] = {1};
  EXPECT_FALSE(e->bakes_available(reader, q));
  EXPECT_EQ(messages(q), chain);
  ir::Diagnostics none;
  EXPECT_TRUE(e->bakes_available(other, none));
  EXPECT_TRUE(none.items().empty());
  // Nothing stands in for the bake: what reaches it is NaN, the rest is evaluated.
  const EvaluatedScene sc = e->evaluate(3 * kFlicksPerSecond / 60);
  EXPECT_TRUE(std::isnan(sc.nodes[2].world[12]));
  EXPECT_EQ(sc.nodes[1].world[12], 0.25);
  // evaluate_in holds every node: it reports the spring, on its own node.
  ir::Diagnostics in;
  (void)e->evaluate_in(0, InstantState::StepsApplied, in);
  EXPECT_EQ(messages(in),
            "BAKE_INPUT_UNAVAILABLE: Tracker (node 3).value follows a Spring (Composition.tracks[1] clip 0) that is "
            "not baked yet: springs are baked after this stage\n");
  // A once-per-clip value of the spring is refused, not given as NaN; the tween's is given.
  ir::Diagnostics memo;
  EXPECT_FALSE(e->clip_memo({Memo::Kind::End, 1, 0}, memo));
  EXPECT_EQ(messages(memo), messages(in));
  ir::Diagnostics clean;
  const auto tween_end = e->clip_memo({Memo::Kind::End, 0, 0}, clean);
  ASSERT_TRUE(tween_end);
  EXPECT_EQ(tween_end->values, (std::vector<double>{1, 0, 0}));
  EXPECT_TRUE(clean.items().empty());
}

TEST(SceneEvaluation, AStepClipNotBakedYetIsDeferredAsASpringIs) {
  // C3 AD13: a package before the step clips are baked. By default refused at creation; with
  // defer_missing_bakes, what reaches the stepped tracker is NaN and every query that reaches
  // it is refused naming the StepClip, a clip's start that reads it included.
  Package s;
  const auto iv = s.frames(12);
  s.t().root = iv;
  const auto a = s.path(0, unit_square());
  s.tween(a, P::Translation, iv, constant({0, 0, 0}), constant({1, 0, 0}));  // track 0
  const auto b = s.path(0, unit_square());
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  const auto t = s.add(std::move(k), 0, "Tracker");
  auto rd = std::make_unique<S::ReadT>();
  rd->node = t;
  rd->channel = S::ReadChannel::Property;
  rd->property = P::Value;
  s.pkg->composition->reads.push_back(std::move(rd));
  s.base(b, P::Translation, expr({s.b.read(0).id, s.b.constant(0).id, s.b.constant(0).id}));
  s.base(t, P::Value, constant({0, 0}));
  s.step(t, P::Value, iv, {(s.b.param(1) + s.b.param(4)).id, s.b.param(2).id});  // track 1
  const auto c = s.path(0, unit_square());  // starts from a value that reads the tracker
  s.base(c, P::Translation, expr({s.b.read(0).id, s.b.constant(0).id, s.b.constant(0).id}));
  S::ProgressClipT pc;
  pc.value = std::make_unique<S::ExprRefT>();
  pc.value->outputs = {s.b.param(1).id, s.b.param(2).id, s.b.param(3).id};
  S::ClipContentUnion u;
  u.Set(std::move(pc));
  s.clip(c, P::Translation, iv, std::move(u));  // track 2
  // The package as a stage before the step stage sees it: the step clip's row taken out.
  auto built = build(s, [](ir::PackageBuild& pb) {
    std::erase_if(pb.object().baked->tracks, [](const auto& row) { return row->track == 1; });
  });
  ASSERT_TRUE(built);
  {
    ir::Diagnostics d;
    EXPECT_FALSE(SceneEvaluator::create(*built->container, d));
    EXPECT_NE(messages(d).find("the StepClip has no bake; the package skipped the bake stage"), std::string::npos)
        << messages(d);
  }
  auto e = deferred(*built);
  ASSERT_TRUE(e);
  const std::string step = "Tracker (node 3).value follows a StepClip (Composition.tracks[1] clip 0) that is not "
                           "baked yet: step clips are baked after this stage\n";
  ir::Diagnostics q;
  const std::uint32_t reader[] = {b}, other[] = {a};
  EXPECT_FALSE(e->bakes_available(reader, q));
  EXPECT_EQ(messages(q), "BAKE_INPUT_UNAVAILABLE: Path (node 2) reaches a value not baked yet, through Path (node 2) "
                         "-> Tracker (node 3): " + step);
  ir::Diagnostics none;
  EXPECT_TRUE(e->bakes_available(other, none));
  const EvaluatedScene sc = e->evaluate(3 * s.frame);
  EXPECT_TRUE(std::isnan(sc.nodes[t][P::Value][0]));
  EXPECT_TRUE(std::isnan(sc.nodes[b].world[12]));
  EXPECT_EQ(sc.nodes[a].world[12], 0.25);
  ir::Diagnostics in;
  (void)e->evaluate_in(0, InstantState::StepsApplied, in);
  EXPECT_NE(messages(in).find("BAKE_INPUT_UNAVAILABLE: " + step), std::string::npos) << messages(in);
  // Once-per-clip values: the step clip's end and the start of a clip whose value reads the
  // tracker are refused, not given as NaN; the tween's end is given.
  ir::Diagnostics end, start, clean;
  EXPECT_FALSE(e->clip_memo({Memo::Kind::End, 1, 0}, end));
  EXPECT_NE(messages(end).find(step), std::string::npos) << messages(end);
  EXPECT_FALSE(e->clip_memo({Memo::Kind::Start, 2, 0}, start));
  EXPECT_NE(messages(start).find(step), std::string::npos) << messages(start);
  const auto tween_end = e->clip_memo({Memo::Kind::End, 0, 0}, clean);
  ASSERT_TRUE(tween_end);
  EXPECT_EQ(tween_end->values, (std::vector<double>{1, 0, 0}));
}

TEST(SceneEvaluation, ASnapshotReachesOnlyTheCameraAndLightsItReads) {
  auto snapshot_ok = [](Package& s) {
    auto b = build(s, [](ir::PackageBuild& pb) { pb.object().baked->tracks.clear(); });
    if (!b) return std::string("no build");
    auto e = deferred(*b);
    if (!e) return std::string("no evaluator");
    ir::Diagnostics d;
    return e->snapshot(3, {1}, d) ? std::string() : messages(d);
  };
  {  // screen content alone: Tier 1 reads no light, so a light's spring is not reached
    Package s;
    const auto iv = s.frames(10);
    s.t().root = iv;
    (void)s.path(0, unit_square());
    const auto light = s.light();
    s.spring(light, P::Illuminance, iv, constant({2}), 120, 22);
    EXPECT_EQ(snapshot_ok(s), "");
  }
  for (const bool first : {false, true}) {  // a surface: the first camera is read, a second is not
    Package s;
    const auto iv = s.frames(10);
    s.t().root = iv;
    const E u = s.b.param(0), v = s.b.param(1);
    (void)s.surface(0, u, v, u * v);
    const auto used = s.camera();
    s.base(used, P::Translation, constant({0, -6, 1}));
    const auto spare = s.camera();
    s.spring(first ? used : spare, P::Translation, iv, constant({0, -5, 1}), 120, 22);
    s.light();
    const std::string got = snapshot_ok(s);
    if (first)
      EXPECT_NE(got.find("BAKE_INPUT_UNAVAILABLE"), std::string::npos) << got;
    else
      EXPECT_EQ(got, "");
  }
}

/// Whether every value of node `i` is NaN: each property's components, its local and
/// world transforms, its opacity.
bool all_nan(const EvaluatedScene& sc, std::uint32_t i) {
  const EvaluatedNode& n = sc.nodes[i];
  auto nan = [](const auto& v) { return std::all_of(v.begin(), v.end(), [](double x) { return std::isnan(x); }); };
  return std::all_of(n.properties.begin(), n.properties.end(), nan) && nan(n.local) && nan(n.world) &&
         std::isnan(n.opacity);
}

TEST(SceneEvaluation, EveryValueOfANodeReachingASpringNotBakedYetIsNaN) {
  // A square turned by a spring over frames 0 to 10, then from where the spring left
  // it back to upright over 10 to 20, with a turn added on top over 0 to 20. Nodes
  // reach it: its child; a node whose turn's rate reads its rotation; one turned by
  // (its world x, 0, 0, 1); one moved by its world x axis. A free node reaches nothing.
  Package s;
  const auto first = s.frames(10), second = s.frames(10), whole = s.frames(20);
  s.t().root = s.par({s.seq({first, second}), whole});
  const auto sq = s.path(0, unit_square());
  const auto child = s.path(sq, unit_square());
  const double h = std::sqrt(0.5);
  s.base(sq, P::Rotation, constant({0, 0, 0, 1}));
  s.spring(sq, P::Rotation, first, constant({0, 0, h, h}), 120, 22);
  s.tween(sq, P::Rotation, second, from_current(), constant({0, 0, 0, 1}));
  s.tween(sq, P::Rotation, whole, constant({0, 0, 0, 1}), constant({0, 0, std::sin(0.1), std::cos(0.1)}),
          S::ClipMode::Additive);
  auto read = [&](S::ReadChannel channel, std::uint32_t component, P property = P::Translation) {
    auto r = std::make_unique<S::ReadT>();
    r->node = sq;
    r->channel = channel;
    r->property = property;
    r->component = component;
    s.pkg->composition->reads.push_back(std::move(r));
    return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
  };
  const auto rated = s.path(0, unit_square());
  s.tween(rated, P::Rotation, whole, constant({0, 0, 0, 1}), constant({0, 0, h, h}), S::ClipMode::Absolute, 0,
          (s.b.param(0) + read(S::ReadChannel::Property, 2, P::Rotation) * 0.0).id);
  const auto turned = s.path(0, unit_square());
  s.base(turned, P::Rotation,
         expr({read(S::ReadChannel::World, 12).id, s.b.constant(0).id, s.b.constant(0).id, s.b.constant(1).id}));
  const auto reader = s.path(0, unit_square());
  s.base(reader, P::Translation, expr({read(S::ReadChannel::World, 0).id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto free = s.path(0, unit_square());
  s.base(free, P::Translation, constant({1, 2, 0}));
  auto b = build(s, [](ir::PackageBuild& pb) { pb.object().baked->tracks.clear(); });
  ASSERT_TRUE(b);
  auto e = deferred(*b);
  ASSERT_TRUE(e);
  for (std::int64_t frame : {0, 5, 10, 15, 25}) {
    const EvaluatedScene sc = e->evaluate(frame * s.frame);
    for (std::uint32_t n : {sq, child, rated, turned, reader}) EXPECT_TRUE(all_nan(sc, n)) << frame << " " << n;
    EXPECT_EQ(sc.nodes[free].world[12], 1) << frame;
    EXPECT_FALSE(std::isnan(sc.nodes[free].opacity)) << frame;
  }
  for (auto st : {InstantState::LeftLimit, InstantState::StepsApplied}) {
    ir::Diagnostics d;
    const EvaluatedScene sc = e->evaluate_in(10 * s.frame, st, d);
    for (std::uint32_t n : {sq, child, rated, turned, reader}) EXPECT_TRUE(all_nan(sc, n)) << n;
  }
  for (std::uint32_t n : {child, rated, turned, reader}) {
    const std::uint32_t asked[] = {n};
    ir::Diagnostics d;
    EXPECT_FALSE(e->bakes_available(asked, d)) << n;
  }
}

TEST(SceneEvaluation, ABoxReadOfASubtreeHoldingANodeNotBakedYetIsNaN) {
  // A group of two squares, the second moved by an unbaked spring; a reader takes the
  // group's points box. The read is NaN in every component, not the first square's
  // box alone, and bakes_available refuses the group (its box covers its subtree).
  Package s;
  const auto iv = s.frames(10);
  s.t().root = iv;
  const auto g = s.group();
  const auto still = s.path(g, unit_square());
  const auto moved = s.path(g, unit_square());
  s.spring(moved, P::Translation, iv, constant({2, 0, 0}), 120, 22);
  std::vector<std::uint32_t> components;
  for (std::uint32_t c = 0; c < 6; ++c) {
    auto r = std::make_unique<S::ReadT>();
    r->node = g;
    r->channel = S::ReadChannel::PointsBox;
    r->component = c;
    s.pkg->composition->reads.push_back(std::move(r));
    components.push_back(s.b.read(c).id);
  }
  const auto reader = s.group();
  s.base(reader, P::Opacity, expr({components[0]}));
  s.base(reader, P::Scale, expr({components[3], components[4], components[5]}));
  s.base(reader, P::Translation, expr({components[1], components[2], s.b.constant(0).id}));
  auto b = build(s, [](ir::PackageBuild& pb) { pb.object().baked->tracks.clear(); });
  ASSERT_TRUE(b);
  auto e = deferred(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(5 * s.frame);
  for (std::size_t r = 0; r < 6; ++r) {
    EXPECT_TRUE(sc.has_read[r]) << r;
    EXPECT_TRUE(std::isnan(sc.reads[r])) << r;
  }
  EXPECT_FALSE(std::isnan(sc.nodes[still].world[12]));  // the still square is not masked
  const std::uint32_t group[] = {g}, alone[] = {still};
  ir::Diagnostics d, none;
  EXPECT_FALSE(e->bakes_available(group, d));
  EXPECT_NE(messages(d).find("BAKE_INPUT_UNAVAILABLE"), std::string::npos) << messages(d);
  EXPECT_TRUE(e->bakes_available(alone, none));
}

TEST(SceneEvaluation, ABoxReadOfATurnedSurfaceIsTheBoxOfItsPoints) {
  // A triangle (0,0,0), (1,0,0), (0,1,0) and a formula's sheet over the diagonal, each turned 45 degrees about z in a
  // group: the box of what is drawn, not of its own box turned.
  Package s;
  const double h = std::sin(std::numbers::pi / 8), c = std::cos(std::numbers::pi / 8), r = std::sqrt(0.5);
  const auto turned = [&] {
    const auto g = s.group();
    s.base(g, P::Rotation, constant({0, 0, h, c}));
    return g;
  };
  s.camera();
  const auto flat = turned(), formula = turned(), plain = s.group();
  s.mesh(flat);
  s.mesh(plain);
  // (u, u, v): a sheet over the diagonal, which the turn lays along y.
  s.surface(formula, s.b.param(0), s.b.param(0), s.b.param(1));
  std::vector<std::vector<std::uint32_t>> boxes;
  for (std::uint32_t of : {flat, formula, plain}) {
    boxes.emplace_back();
    for (std::uint32_t k = 0; k < 6; ++k) {
      auto rd = std::make_unique<S::ReadT>();
      rd->node = of;
      rd->channel = S::ReadChannel::PointsBox;
      rd->component = k;
      s.pkg->composition->reads.push_back(std::move(rd));
      boxes.back().push_back(s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1)).id);
    }
    const auto low = s.group(), high = s.group();
    s.base(low, P::Translation, expr({boxes.back()[0], boxes.back()[1], boxes.back()[2]}));
    s.base(high, P::Translation, expr({boxes.back()[3], boxes.back()[4], boxes.back()[5]}));
  }
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(0);
  const double want[3][6] = {{-r, 0, 0, r, r, 0}, {0, 0, 0, 0, 2 * r, 2}, {0, 0, 0, 1, 1, 0}};
  for (std::size_t n = 0; n < 3; ++n)
    for (std::size_t k = 0; k < 6; ++k) EXPECT_NEAR(sc.reads[6 * n + k], want[n][k], 1e-12) << n << " " << k;
}

TEST(SceneEvaluation, AFullyBakedPackageEvaluatesAloneAsWithoutTheDeferringOption) {
  // A turn of (0, 0, sqrt(1 - t), 1), NaN past t = 1 s, which the rotation rule makes
  // the identity, and a spring, baked: with the option, the same values and bytes.
  Package s;
  const auto iv = s.frames(120);
  s.t().root = iv;
  const auto sq = s.path(0, unit_square());
  s.base(sq, P::Rotation,
         expr({s.b.constant(0).id, s.b.constant(0).id, sqrt(1.0 - s.b.time()).id, s.b.constant(1).id}));
  const auto other = s.path(0, unit_square());
  s.spring(other, P::Translation, iv, constant({2, 0, 0}), 120, 22);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto plain = evaluator(*b);
  auto opted = deferred(*b);
  ASSERT_TRUE(plain && opted);
  for (std::int64_t frame : {0, 30, 59, 60, 61, 90, 119}) {
    const EvaluatedScene x = plain->evaluate(frame * s.frame), y = opted->evaluate(frame * s.frame);
    for (std::uint32_t n : {sq, other}) {
      EXPECT_EQ(std::memcmp(&x.nodes[n].properties, &y.nodes[n].properties, sizeof x.nodes[n].properties), 0) << frame;
      EXPECT_EQ(std::memcmp(&x.nodes[n].world, &y.nodes[n].world, sizeof x.nodes[n].world), 0) << frame;
    }
    EXPECT_EQ(snapshot_of(*plain, frame, 4), snapshot_of(*opted, frame, 4)) << frame;
  }
  // Past 1 s the turn is the identity, as without the option.
  EXPECT_EQ(opted->evaluate(90 * s.frame).nodes[sq][P::Rotation], (std::array<double, 4>{0, 0, 0, 1}));
}

TEST(SceneEvaluation, AFrameNotReachingASpringNotBakedYetIsTheFrameWithoutIt) {
  auto with = unbaked_spring(true, false), without = unbaked_spring(false, false);
  ASSERT_TRUE(with && without);
  auto e = deferred(*with), f = deferred(*without);
  ASSERT_TRUE(e && f);
  for (std::uint32_t steps : {1u, 4u})
    for (std::int64_t frame = 0; frame < 14; ++frame) {
      ir::Diagnostics d;
      const auto got = e->snapshot(frame, {steps}, d);
      ASSERT_TRUE(got) << messages(d);
      EXPECT_TRUE(d.items().empty()) << messages(d);
      EXPECT_EQ(*got, snapshot_of(*f, frame, steps)) << frame << " " << steps;
    }
}

TEST(SceneEvaluation, WhatASnapshotDrawsIsWhatItsTestsSay) {
  // Clamped to [0, 1] and rounded to f32: below f32's least value is nothing.
  EXPECT_FALSE(fill_shows(1e-46));
  EXPECT_TRUE(fill_shows(1e-40));
  EXPECT_FALSE(fill_shows(-1));
  EXPECT_TRUE(fill_shows(2));
  EXPECT_FALSE(opacity_shows(0));
  EXPECT_FALSE(stroke_shows(1e-46, 1));
  EXPECT_FALSE(stroke_shows(0.1, 1e-46));
  EXPECT_TRUE(stroke_shows(0.1, 1));
  // The snapshot follows them: a square whose fill rounds to 0 and whose stroke shows
  // draws its stroke alone; one whose stroke width rounds to 0 draws nothing.
  Package s;
  const auto a = s.path(0, unit_square());
  s.base(a, P::FillOpacity, constant({1e-46}));
  s.base(a, P::StrokeOpacity, constant({1}));
  const auto b = s.path(0, unit_square());
  s.base(b, P::StrokeWidth, constant({1e-46}));
  s.t().root = s.frames(2);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 0);
  const auto* draws = root(bytes).overlay()->steps()->Get(0)->draws();
  ASSERT_EQ(count(draws), 1u);
  EXPECT_NE(draws->Get(0)->stroke(), nullptr);
  EXPECT_EQ(draws->Get(0)->entity(), a + 1);
}

// ------------------------------------------------------------------ stroke scale

TEST(SceneEvaluation, StrokeScaleMultipliesDownTheTreeAndScalesTheStroke) {
  // Three scales whose product depends on its order: the inherited scale is the
  // product root-down, ((a * b) * c), as opacity's is, and the stroke the snapshot
  // writes is the width times it, rounded once.
  constexpr double a = 0.1, b = 0.3, c = 0.7, width = 0.5;
  ASSERT_NE(std::bit_cast<std::uint64_t>((a * b) * c), std::bit_cast<std::uint64_t>(a * (b * c)));
  Package s;
  const auto outer = s.group();
  s.base(outer, P::StrokeScale, constant({a}));
  const auto inner = s.group(outer);
  s.base(inner, P::StrokeScale, constant({b}));
  const auto shape = s.path(inner, unit_square());
  s.base(shape, P::StrokeScale, constant({c}));
  s.base(shape, P::StrokeWidth, constant({width}));
  const auto beside = s.path(outer, unit_square());  // under `outer` alone
  s.base(beside, P::StrokeWidth, constant({width}));
  const auto plain = s.path(0, unit_square());  // under none
  s.base(plain, P::StrokeWidth, constant({width}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(0);
  const double product = (a * b) * c;
  EXPECT_EQ(std::bit_cast<std::uint64_t>(sc.nodes[shape].stroke_scale), std::bit_cast<std::uint64_t>(product));
  EXPECT_EQ(sc.nodes[beside].stroke_scale, a);
  EXPECT_EQ(sc.nodes[plain].stroke_scale, 1.0);
  EXPECT_EQ(prop(sc, shape, P::StrokeWidth), width);  // the property is the authored width
  EXPECT_EQ(std::bit_cast<std::uint64_t>(stroke_width(sc.nodes[shape])), std::bit_cast<std::uint64_t>(width * product));
  const auto bytes = snapshot_of(*e, 0);
  const auto* draws = root(bytes).overlay()->steps()->Get(0)->draws();
  ASSERT_EQ(count(draws), 3u);
  std::map<std::uint32_t, float> widths;
  for (const S::Draw2D* d : *draws) widths[d->entity() - 1] = d->stroke()->width();
  EXPECT_EQ(std::bit_cast<std::uint32_t>(widths[shape]), std::bit_cast<std::uint32_t>(float(width * product)));
  EXPECT_EQ(widths[beside], float(width * a));
  EXPECT_EQ(widths[plain], float(width));
}

TEST(SceneEvaluation, StrokeScaleScalesAStrokeOnAnInWorldCard) {
  // The card's content takes the scale of every ancestor, the card's own and those above it.
  Package s;
  s.camera();
  const auto zoom = s.group();
  s.base(zoom, P::StrokeScale, constant({3}));
  const auto card = s.group(zoom, S::Embedding::PlanarInWorld);
  s.base(card, P::StrokeScale, constant({0.5}));
  const auto label = s.path(card, unit_square());
  s.base(label, P::StrokeWidth, constant({0.1}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 0);
  ASSERT_EQ(count(root(bytes).tier1()->cards()), 1u);
  const auto* draws = root(bytes).tier1()->cards()->Get(0)->draws();
  ASSERT_EQ(count(draws), 1u);
  EXPECT_EQ(draws->Get(0)->stroke()->width(), float(0.1 * (3 * 0.5)));
}

TEST(SceneEvaluation, AStrokeScaleOfZeroOrNaNDrawsNoStroke) {
  // The stroke shows as its scaled width does (stroke_shows): a scale of 0, or NaN,
  // leaves the fill alone; a scale that keeps the width above f32's least shows it.
  for (double scale : {0.0, std::numeric_limits<double>::quiet_NaN(), -1.0, 1e-30}) {
    Package s;
    const auto zoom = s.group();
    s.base(zoom, P::StrokeScale, constant({scale}));
    const auto shape = s.path(zoom, unit_square());
    s.base(shape, P::FillOpacity, constant({1}));
    s.base(shape, P::StrokeWidth, constant({0.1}));
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const auto bytes = snapshot_of(*e, 0);
    const auto* draws = root(bytes).overlay()->steps()->Get(0)->draws();
    const bool shows = scale > 0;
    ASSERT_EQ(count(draws), shows ? 2u : 1u) << scale;
    EXPECT_EQ(draws->Get(0)->stroke(), nullptr) << scale;  // the fill
    if (shows) EXPECT_EQ(draws->Get(1)->stroke()->width(), float(0.1 * scale));
  }
}

// StrokeValues (scene.h) is the whole of what the stroke functions read of a node: it has no
// default, no one-value form and no room for a value its constructors leave unset.
static_assert(!std::is_default_constructible_v<StrokeValues>);
static_assert(!std::is_constructible_v<StrokeValues, double>);
static_assert(std::is_convertible_v<const EvaluatedNode&, StrokeValues>);
static_assert(sizeof(StrokeValues) == 2 * sizeof(double),
              "a value added to StrokeValues is set by both its constructors, and this count follows");
// Nor a braced one-value form, which would reach the node conversion through EvaluatedNode's
// aggregate initialisation (a matrix holding the value), nor a node by another type.
template <class V>
constexpr bool braced_one = requires { V{{0.3}}; };
template <class V>
constexpr bool plain_one = requires { V{0.3}; };
static_assert(!braced_one<StrokeValues> && !plain_one<StrokeValues>);
struct DerivedNode : EvaluatedNode {};
struct ConvertsToNode {
  operator EvaluatedNode() const { return {}; }  // NOLINT(google-explicit-constructor)
};
static_assert(!std::is_constructible_v<StrokeValues, const DerivedNode&>);
static_assert(!std::is_constructible_v<StrokeValues, const ConvertsToNode&>);
static_assert(!std::is_convertible_v<const DerivedNode&, StrokeValues>);
// StrokeValues{{w, s}} is left unchecked: the standard makes it ill-formed (over.best.ics.general
// 4.5: no user-defined conversion to the copy's own class from a nested list), compilers have
// differed on it, and the only conversion one could take is the two-value constructor.

TEST(SceneEvaluation, AStrokesValuesAloneGiveItsWidthReachAndBox) {
  // Every stroke value off its default: StrokeWidth, a StrokeScale on the node and on its
  // group, StrokeOpacity, and each node's join, cap and miter limit. A view built from the
  // node, one built from its two values by hand, and a node holding only those two values
  // (every other field at its default, as cpp/scene's per-thread proxy is) give the same bits.
  using J = S::LineJoin;
  using C = S::LineCap;
  Package s;
  const auto all = s.frames(10);
  s.t().root = all;
  const auto g = s.group();
  s.base(g, P::StrokeScale, constant({1.5}));
  s.base(g, P::Scale, constant({3, 3, 1}));
  std::vector<std::uint32_t> shapes;
  for (auto [join, cap, limit] : {std::tuple{J::Miter, C::Butt, 7.0}, {J::Round, C::Square, 4.0},
                                  {J::Bevel, C::Round, 1e300}, {J::Miter, C::Square, 1e300}}) {
    const auto shape = s.path(g, unit_square());
    s.pkg->composition->nodes[shape]->kind.AsPath2D()->join = join;
    s.pkg->composition->nodes[shape]->kind.AsPath2D()->cap = cap;
    s.pkg->composition->nodes[shape]->kind.AsPath2D()->miter_limit = limit;
    s.tween(shape, P::StrokeWidth, all, constant({0.3}), constant({0.7}));
    s.base(shape, P::StrokeScale, constant({0.75}));
    s.base(shape, P::StrokeOpacity, constant({0.6}));
    shapes.push_back(shape);
  }
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto& impl = impl_of(*e);
  auto bits = [](double v) { return std::bit_cast<std::uint64_t>(v); };
  for (std::int64_t f : {0, 4, 9}) {
    const EvaluatedScene sc = e->evaluate(f * s.frame);
    for (std::uint32_t i : shapes) {
      SCOPED_TRACE(testing::Message() << "frame " << f << " node " << i);
      const EvaluatedNode& n = sc.nodes[i];
      ASSERT_NE(n[P::StrokeWidth][0], 0.04);  // off its default
      ASSERT_NE(n.stroke_scale, 1.0);
      const StrokeValues by_hand(n[P::StrokeWidth][0], n.stroke_scale);
      EXPECT_EQ(bits(by_hand.width), bits(n[P::StrokeWidth][0]));  // each value in its own field
      EXPECT_EQ(bits(by_hand.scale), bits(n.stroke_scale));
      EvaluatedNode proxy;
      proxy.properties[std::size_t(P::StrokeWidth)][0] = n[P::StrokeWidth][0];
      proxy.stroke_scale = n.stroke_scale;
      const double width = stroke_width(n), reach = stroke_reach(n, impl.nodes[i]);
      const std::array<double, 2> half = drawn_half_extents(impl, n, impl.nodes[i]);
      EXPECT_EQ(bits(width), bits(n[P::StrokeWidth][0] * n.stroke_scale));
      EXPECT_GT(reach, 0);
      for (const StrokeValues& v : {by_hand, StrokeValues(proxy)}) {
        EXPECT_EQ(bits(stroke_width(v)), bits(width));
        EXPECT_EQ(bits(stroke_reach(v, impl.nodes[i])), bits(reach));
        EXPECT_EQ(bits(drawn_half_extents(impl, v, impl.nodes[i])[0]), bits(half[0]));
        EXPECT_EQ(bits(drawn_half_extents(impl, v, impl.nodes[i])[1]), bits(half[1]));
      }
    }
  }
}

TEST(SceneEvaluation, AStrokeScaleOfOneChangesNoByte) {
  // A package stating every scale 1 gives the snapshot and the keys of one that states none.
  auto make = [](bool stated) {
    Package s;
    const auto all = s.frames(10);
    s.t().root = all;
    const auto g = s.group();
    const auto shape = s.path(g, unit_square());
    s.base(shape, P::StrokeWidth, constant({0.1}));
    s.tween(shape, P::Opacity, all, constant({1}), constant({0.5}));
    if (stated) {
      s.base(g, P::StrokeScale, constant({1}));
      s.base(shape, P::StrokeScale, constant({1}));
    }
    return build(s);
  };
  const auto a = make(false), b = make(true);
  ASSERT_TRUE(a && b);
  auto ea = evaluator(*a), eb = evaluator(*b);
  ASSERT_TRUE(ea && eb);
  for (std::int64_t f : {0, 3, 9})
    for (std::uint32_t steps : {1u, 4u}) {
      EXPECT_EQ(snapshot_of(*ea, f, steps), snapshot_of(*eb, f, steps)) << f << " " << steps;
      EXPECT_EQ(key_of(*ea, f, steps), key_of(*eb, f, steps)) << f << " " << steps;
    }
}

TEST(SceneEvaluation, RotationTweensFollowTheShortestArcAtUnitLength) {
  // a: identity -> a half turn about Z, linear. b: a quarter turn about X from the
  // negated identity (the same rotation), so the shortest arc is the quarter turn.
  // c: identity -> half turn at rate p / 2, so it ends at the quarter turn; a spring
  // then starts from that end value (the bake's predecessor evaluation).
  Package s;
  const auto a = s.frames(10, "a");
  const auto b = s.frames(10, "b");
  const auto c = s.frames(10, "c");
  const auto d = s.frames(10, "d");
  s.t().root = s.seq({a, b, c, d});
  const double h = std::sqrt(0.5);
  const auto turn = s.path(0, unit_square());
  s.tween(turn, P::Rotation, a, constant({0, 0, 0, 1}), constant({0, 0, 1, 0}));
  const auto flip = s.path(0, unit_square());
  s.tween(flip, P::Rotation, b, constant({0, 0, 0, -1}), constant({h, 0, 0, h}));
  const auto eased = s.path(0, unit_square());
  const E p = s.b.param(0);
  s.tween(eased, P::Rotation, c, constant({0, 0, 0, 1}), constant({0, 0, 1, 0}), S::ClipMode::Absolute, 0,
          (p * 0.5).id);
  s.spring(eased, P::Rotation, d, constant({0, 0, 1, 0}), 120, 22);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto& g = e->grid();
  auto q = [&](std::int64_t frame, std::uint32_t n) -> std::array<double, 4> {
    return e->evaluate(g.frame_start(frame)).nodes[n][P::Rotation];
  };
  auto unit = [](const std::array<double, 4>& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2] + v[3] * v[3]); };
  for (std::int64_t f = 0; f <= 40; ++f) {
    for (std::uint32_t n : {turn, flip, eased}) EXPECT_NEAR(unit(q(f, n)), 1.0, 1e-12) << "frame " << f;
  }
  // Midpoints: a quarter turn about Z; an eighth turn about X.
  const auto mid = q(5, turn);
  EXPECT_NEAR(mid[2], h, 1e-12);
  EXPECT_NEAR(mid[3], h, 1e-12);
  const Mat4 w = e->evaluate(g.frame_start(5)).nodes[turn].world;
  EXPECT_NEAR(w[0], 0, 1e-12);  // x -> y
  EXPECT_NEAR(w[1], 1, 1e-12);
  const auto half = q(15, flip);
  const double angle = 2 * std::atan2(std::abs(half[0]), std::abs(half[3]));
  EXPECT_NEAR(angle, std::numbers::pi / 4, 1e-12);
  // Constant angular rate: a quarter of the way is a quarter of the half turn.
  const std::array<double, 4> quarter =
      e->evaluate((g.frame_start(10) - g.frame_start(0)) / 4).nodes[turn][P::Rotation];
  EXPECT_NEAR(2 * std::atan2(quarter[2], quarter[3]), std::numbers::pi / 4, 1e-12);
  // c ends at the quarter turn, held into the spring's start.
  const auto end = q(30, eased);
  EXPECT_NEAR(end[2], h, 1e-12);
  EXPECT_NEAR(end[3], h, 1e-12);
}

TEST(SceneEvaluation, AdditiveRotationsComposeOntoTheValueBeneath) {
  // A base quarter turn about Z under an additive tween of the offset from the
  // neutral start (the identity, or a zero vector, which normalizes to it) to a
  // further quarter turn: the base at the start, three eighths of a turn midway, a
  // half turn at the end, held after it.
  for (const std::vector<double>& start : {std::vector<double>{0, 0, 0, 1}, std::vector<double>{0, 0, 0, 0}}) {
    Package s;
    const auto a = s.frames(10, "a");
    const auto tail = s.frames(5, "tail");
    s.t().root = s.seq({a, tail});
    const double h = std::sqrt(0.5);
    const auto n = s.path(0, unit_square());
    s.base(n, P::Rotation, constant({0, 0, h, h}));
    s.tween(n, P::Rotation, a, constant(start), constant({0, 0, h, h}), S::ClipMode::Additive);
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    auto angle = [&](std::int64_t frame) {
      const std::array<double, 4> q = e->evaluate(e->grid().frame_start(frame)).nodes[n][P::Rotation];
      EXPECT_NEAR(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3], 1.0, 1e-12);
      return 2 * std::atan2(q[2], q[3]);
    };
    EXPECT_NEAR(angle(0), std::numbers::pi / 2, 1e-12) << start[3];
    EXPECT_NEAR(angle(5), 3 * std::numbers::pi / 4, 1e-12) << start[3];
    EXPECT_NEAR(angle(10), std::numbers::pi, 1e-12) << start[3];
    EXPECT_NEAR(angle(14), std::numbers::pi, 1e-12) << start[3];
  }
  // The offset turns in the node's local frame first (base ⊗ offset): a quarter turn
  // about X under a base quarter turn about Z sends local y to world z.
  Package s;
  const auto a = s.frames(10, "a");
  s.t().root = a;
  const double h = std::sqrt(0.5);
  const auto n = s.path(0, unit_square());
  s.base(n, P::Rotation, constant({0, 0, h, h}));
  s.tween(n, P::Rotation, a, constant({h, 0, 0, h}), constant({h, 0, 0, h}), S::ClipMode::Additive);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const Mat4 w = e->evaluate(0).nodes[n].world;
  EXPECT_NEAR(w[4], 0, 1e-12);
  EXPECT_NEAR(w[5], 0, 1e-12);
  EXPECT_NEAR(w[6], 1, 1e-12);
}

TEST(SceneEvaluation, AnIdentityAdditiveRotationChangesNoBit) {
  // An off-unit base under an identity offset: the rotation, and so the key, are
  // those of the base alone.
  auto run = [](bool with_clip) {
    Package s;
    const auto a = s.frames(10, "a");
    s.t().root = a;
    const auto n = s.path(0, unit_square());
    s.base(n, P::Rotation, constant({-0.54, 0.89, 0.8, -0.94}));
    if (with_clip) s.tween(n, P::Rotation, a, constant({0, 0, 0, 1}), constant({0, 0, 0, 1}), S::ClipMode::Additive);
    auto b = build(s);
    auto e = evaluator(*b);
    return std::pair{e->evaluate(e->grid().frame_start(3)).nodes[n][P::Rotation], key_of(*e, 3)};
  };
  const auto [q0, k0] = run(false);
  const auto [q1, k1] = run(true);
  for (int j = 0; j < 4; ++j) EXPECT_EQ(std::bit_cast<std::uint64_t>(q0[j]), std::bit_cast<std::uint64_t>(q1[j]));
  EXPECT_EQ(k0, k1);
}

TEST(SceneEvaluation, TracksFollowRootI3OnSolvedSpans) {
  Beat f(3);
  auto b = build(f.s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto& g = e->grid();
  auto opacity = [&](std::int64_t frame) { return prop(e->evaluate(g.frame_start(frame)), f.shape, P::Opacity); };
  // Before any clip: the base value.
  EXPECT_EQ(opacity(0), 0.2);
  EXPECT_EQ(opacity(2), 0.2);
  // a [3, 13): linear from 0 to 0.8.
  EXPECT_EQ(opacity(3), 0.0);
  EXPECT_DOUBLE_EQ(opacity(8), 0.4);
  // gap [13, 18): a holds 0.8, the additive runs 0 -> 0.1.
  EXPECT_DOUBLE_EQ(opacity(13), 0.8);
  EXPECT_DOUBLE_EQ(opacity(15), 0.8 + 0.1 * 2 / 5);
  // c [18, 28): from a's end value 0.8 (the additive is no writer) to 0.5 at p^2; the
  // additive's end value stays added.
  EXPECT_DOUBLE_EQ(opacity(18), 0.8 + 0.1);
  EXPECT_DOUBLE_EQ(opacity(23), (0.8 + (0.5 - 0.8) * 0.25) + 0.1);
  // After c: its end value, held, under the additive's.
  EXPECT_DOUBLE_EQ(opacity(28), 0.5 + 0.1);
  EXPECT_DOUBLE_EQ(opacity(1000), 0.5 + 0.1);
  // Between frames: progress at the exact Flick.
  EXPECT_DOUBLE_EQ(prop(e->evaluate(g.frame_start(3) + g.frame_start(1) / 4), f.shape, P::Opacity), 0.02);

  // The ExprClip reads clip-local seconds; after it, its end value at its length holds
  // until the spring, which starts from it at rest.
  auto x = [&](std::int64_t frame) { return prop(e->evaluate(g.frame_start(frame)), f.shape, P::Translation); };
  EXPECT_EQ(x(3), 0.0);
  EXPECT_DOUBLE_EQ(x(9), 3.0 * 6 / 60);
  EXPECT_DOUBLE_EQ(x(15), 3.0 * 10 / 60);
  EXPECT_EQ(std::bit_cast<std::uint64_t>(x(18)),
            std::bit_cast<std::uint64_t>(3.0 * FrameGrid::seconds(g.frame_start(10))));
  // The spring's value is its bake, sampled at domain-local Flicks.
  const S::ScenePackage& pkg = *b->container->package();
  const S::BakedTrack* baked = pkg.baked()->tracks()->Get(0);
  const auto data = flatbuffers::GetRoot<S::BakedTrackData>(b->container->resource(baked->data()->index()).data());
  double want[3];
  sample_baked(*data, g.frame_start(4), want);
  EXPECT_EQ(x(22), want[0]);
  EXPECT_EQ(prop(e->evaluate(g.frame_start(22)), f.shape, P::Translation, 1), want[1]);
  // The bake started at rest from the value evaluation holds at the spring's start.
  sample_baked(*data, 0, want);
  EXPECT_EQ(std::bit_cast<std::uint64_t>(want[0]), std::bit_cast<std::uint64_t>(x(17)));
}

// ------------------------------------------------------------------ keys

std::vector<ir::Hash> keys(const SceneEvaluator& e, std::int64_t from, std::int64_t to, std::uint32_t steps = 1) {
  std::vector<ir::Hash> out;
  for (std::int64_t f = from; f < to; ++f) out.push_back(key_of(e, f, steps));
  return out;
}

TEST(FrameKeys, AHoldGivesEqualKeys) {
  Beat f(3);
  auto b = build(f.s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  EXPECT_EQ(e->duration(), 3 + 10 + 5 + 10 + 6);
  for (std::uint32_t steps : {1u, 2u}) {
    const auto k = keys(*e, 0, 40, steps);
    // Before the first clip, and after the last (the tail and past the scene's end).
    EXPECT_EQ(k[0], k[1]);
    EXPECT_EQ(k[1], k[2]);
    for (std::int64_t frame = 29; frame < 40; ++frame) EXPECT_EQ(k[std::size_t(frame)], k[28]) << frame;
    // While clips run, every frame differs.
    for (std::int64_t frame = 3; frame < 28; ++frame)
      EXPECT_NE(k[std::size_t(frame)], k[std::size_t(frame + 1)]) << frame;
  }
}

TEST(FrameKeys, ABeatShiftedByWholeFramesKeepsItsKeySequence) {
  for (auto [num, den] : {std::pair<std::int64_t, std::int64_t>{60, 1}, {24000, 1001}, {25, 1}}) {
    Beat early(4, num, den), late(11, num, den);
    auto be = build(early.s), bl = build(late.s);
    ASSERT_TRUE(be && bl);
    auto ee = evaluator(*be), el = evaluator(*bl);
    ASSERT_TRUE(ee && el);
    for (std::uint32_t steps : {1u, 2u, 3u}) {
      const auto a = keys(*ee, 4, 4 + 31, steps), b = keys(*el, 11, 11 + 31, steps);
      EXPECT_EQ(a, b) << num << "/" << den << " fps, " << steps << " steps";
      EXPECT_NE(a.front(), a[5]);
    }
  }
  // The control: an explicit Time leaf is absolute time, so the same shift moves keys.
  Beat early(4, 60, 1, true), late(11, 60, 1, true);
  auto be = build(early.s), bl = build(late.s);
  ASSERT_TRUE(be && bl);
  auto ee = evaluator(*be), el = evaluator(*bl);
  EXPECT_NE(keys(*ee, 4, 8), keys(*el, 11, 15));
}

TEST(FrameKeys, EqualBytesInAnyFrameOrderAndFromAnyEvaluator) {
  Beat f(3);
  auto b = build(f.s);
  ASSERT_TRUE(b);
  for (std::uint32_t steps : {1u, 2u}) {
    auto first = evaluator(*b);
    ASSERT_TRUE(first);
    std::vector<std::vector<std::uint8_t>> in_order;
    for (std::int64_t frame = 0; frame < 36; ++frame) in_order.push_back(snapshot_of(*first, frame, steps));
    std::vector<std::int64_t> order(36);
    for (std::int64_t i = 0; i < 36; ++i) order[std::size_t(i)] = i;
    std::mt19937 rng(7);
    std::shuffle(order.begin(), order.end(), rng);
    auto second = evaluator(*b);  // a fresh evaluator, frames shuffled, some twice
    for (std::int64_t frame : order) {
      EXPECT_EQ(snapshot_of(*second, frame, steps), in_order[std::size_t(frame)]) << frame;
      EXPECT_EQ(snapshot_of(*first, 35 - frame, steps), in_order[std::size_t(35 - frame)]);
    }
  }
  // The same package built twice evaluates to the same bytes.
  Beat g(3);
  auto b2 = build(g.s);
  ASSERT_TRUE(b2);
  EXPECT_EQ(b2->file, b->file);
}

// ------------------------------------------------------------------ one encoding

TEST(FrameSnapshot, OneEncodingForPathsStrokesAndSteps) {
  Package s;
  const auto shape = s.path(0, unit_square(), S::FillRule::EvenOdd);
  s.base(shape, P::FillOpacity, constant({1}));
  s.base(shape, P::StrokeWidth, constant({0.1}));
  const E t = s.b.param(0);
  s.curve(0, t, t * 0.5, -1, 1);
  const auto all = s.frames(4);
  s.t().root = all;
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (std::uint32_t steps : {1u, 2u, 4u}) {
    const auto bytes = snapshot_of(*e, 1, steps);
    const auto& snap = root(bytes);
    // Nothing moves: every per-step vector collapses; no 3D: the sentinel camera.
    ASSERT_EQ(snap.overlay()->steps()->size(), 1u);
    ASSERT_EQ(snap.view()->steps()->size(), 1u);
    EXPECT_EQ(snap.view()->exposure_ev100(), 0.0f);
    EXPECT_EQ(count(snap.tier1()->draws()), 0u);
    const auto& draws = *snap.overlay()->steps()->Get(0)->draws();
    ASSERT_EQ(draws.size(), 3u);  // the shape's fill and stroke, the plot's stroke
    // The fill keeps the path's rule; the stroke holds NonZero; a package path goes out
    // as PathGeometry by the resource's hash.
    EXPECT_EQ(draws.Get(0)->stroke(), nullptr);
    EXPECT_EQ(draws.Get(0)->fill_rule(), S::FillRule::EvenOdd);
    EXPECT_NE(draws.Get(1)->stroke(), nullptr);
    EXPECT_EQ(draws.Get(1)->fill_rule(), S::FillRule::NonZero);
    EXPECT_EQ(draws.Get(1)->stroke()->width(), 0.1f);
    ASSERT_EQ(draws.Get(0)->geometry_type(), S::Geometry2D::PathGeometry);
    ir::Hash h;
    std::copy_n(draws.Get(0)->geometry_as_PathGeometry()->path()->bytes()->data(), 32, h.bytes.begin());
    EXPECT_EQ(h, ir::blake3(unit_square()));
    ASSERT_TRUE(e->resource(h));
    EXPECT_TRUE(std::ranges::equal(*e->resource(h), unit_square()));
    // A frame-evaluated path goes out inline.
    ASSERT_EQ(draws.Get(2)->geometry_type(), S::Geometry2D::InlinePath);
    const auto* inline_path = draws.Get(2)->geometry_as_InlinePath();
    EXPECT_EQ(inline_path->verbs()->Get(0), std::uint8_t(V::MoveTo));
    EXPECT_EQ(inline_path->points()->Get(0)->x(), -1.0f);
    EXPECT_EQ(inline_path->points()->Get(inline_path->points()->size() - 1)->y(), 0.5f);
    EXPECT_TRUE(ir::validate_snapshot(bytes, steps).items().empty());
  }
}

// ------------------------------------------------------------------ stroke style

/// The snapshot at frame 0 of a stroked unit square whose Path2D `style` edits.
std::vector<std::uint8_t> stroked(const std::function<void(S::Path2DT&)>& style = {}) {
  Package s;
  const auto shape = s.path(0, unit_square());
  s.base(shape, P::StrokeWidth, constant({0.1}));
  if (style) style(*s.pkg->composition->nodes[shape]->kind.AsPath2D());
  auto b = build(s);
  if (!b) return {};
  auto e = evaluator(*b);
  if (!e) return {};
  return snapshot_of(*e, 0);
}

const S::Stroke& stroke_of(const std::vector<std::uint8_t>& bytes) {
  return *root(bytes).overlay()->steps()->Get(0)->draws()->Get(0)->stroke();
}

TEST(FrameSnapshot, APathsJoinCapAndMiterLimitReachItsStroke) {
  using J = S::LineJoin;
  using C = S::LineCap;
  for (auto [join, cap] : {std::pair{J::Round, C::Round}, {J::Bevel, C::Square}, {J::Miter, C::Round}}) {
    const auto bytes = stroked([&](S::Path2DT& p) {
      p.join = join;
      p.cap = cap;
    });
    ASSERT_FALSE(bytes.empty());
    EXPECT_EQ(stroke_of(bytes).join(), join);
    EXPECT_EQ(stroke_of(bytes).cap(), cap);
    EXPECT_EQ(stroke_of(bytes).miter_limit(), 4.0f);
  }
  const auto ten = stroked([](S::Path2DT& p) { p.miter_limit = 10; });
  ASSERT_FALSE(ten.empty());
  EXPECT_EQ(stroke_of(ten).join(), J::Miter);
  EXPECT_EQ(stroke_of(ten).miter_limit(), 10.0f);
  // Past float's range: float's largest, which bevels the same corners.
  const auto huge = stroked([](S::Path2DT& p) { p.miter_limit = 1e300; });
  ASSERT_FALSE(huge.empty());
  EXPECT_EQ(stroke_of(huge).miter_limit(), std::numeric_limits<float>::max());
}

TEST(FrameSnapshot, AMiterLimitNoJoinReadsChangesNoByte) {
  // snapshot.fbs: the limit holds its default unless the join is Miter.
  for (S::LineJoin join : {S::LineJoin::Round, S::LineJoin::Bevel}) {
    const auto plain = stroked([&](S::Path2DT& p) { p.join = join; });
    const auto stated = stroked([&](S::Path2DT& p) {
      p.join = join;
      p.miter_limit = 10;
    });
    ASSERT_FALSE(plain.empty());
    EXPECT_EQ(plain, stated);
  }
}

TEST(FrameSnapshot, APathStatingNoStrokeStyleGivesTheStrokeItAlwaysGave) {
  // Before the Path2D's style reached the snapshot (trunk c3fdac9a), every stroke was
  // written as a fresh Stroke with its width: Miter, Butt and the default limit. A
  // package that states nothing gives those bytes still: the fixture's snapshot as
  // c3fdac9a wrote it. A later change to the snapshot that moves these bytes on
  // purpose re-pins the digest; the rest of the test still checks the stroke.
  const auto bytes = stroked();
  ASSERT_FALSE(bytes.empty());
  EXPECT_EQ(ir::blake3(bytes).hex(), "dc49ea5a4e741f8cd563847ea261753100f788c9d40c078d265efb3be4730f8f");
  std::unique_ptr<S::FrameSnapshotT> snap(root(bytes).UnPack());
  auto pack = [&] {
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    fbb.Finish(S::FrameSnapshot::Pack(fbb, snap.get()));
    return std::vector<std::uint8_t>(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
  };
  ASSERT_EQ(pack(), bytes);  // the evaluator's own packing
  auto& d = *snap->overlay->steps[0]->draws[0];
  ASSERT_TRUE(d.stroke);
  auto before = std::make_unique<S::StrokeT>();
  before->width = d.stroke->width;
  before->join = S::LineJoin::Miter;
  before->cap = S::LineCap::Butt;
  d.stroke = std::move(before);
  EXPECT_EQ(pack(), bytes);
}

TEST(FrameSnapshot, EachPerStepVectorCollapsesOnItsOwn) {
  Package s;
  const auto all = s.frames(30);
  s.t().root = all;
  const auto cam = s.camera();
  s.base(cam, P::Translation, constant({0, -5, 0}));
  s.base(cam, P::ExposureEv100, constant({2}));
  const E u = s.b.param(0), v = s.b.param(1);
  const auto still = s.surface(0, u, v, u);
  const auto waving = s.surface(0, u, v, sin(u + s.b.time()));
  const auto moving = s.mesh(0);
  s.tween(moving, P::Translation, all, constant({0, 0, 0}), constant({3, 0, 0}));
  const auto shape = s.path(0, unit_square());
  s.tween(shape, P::Translation, all, constant({0, 0, 0}), constant({1, 0, 0}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 5, 2);
  const auto& snap = root(bytes);
  EXPECT_EQ(snap.view()->steps()->size(), 1u);  // the camera holds
  EXPECT_EQ(snap.view()->exposure_ev100(), 2.0f);
  EXPECT_EQ(snap.overlay()->steps()->size(), 2u);  // the shape moves within the shutter
  const auto& draws = *snap.tier1()->draws();
  ASSERT_EQ(draws.size(), 3u);
  EXPECT_EQ(draws.Get(0)->model()->size(), 1u);
  EXPECT_EQ(draws.Get(1)->model()->size(), 1u);
  EXPECT_EQ(draws.Get(2)->model()->size(), 2u);
  // Kernel leaves: none for the still surface; Time for the waving one, per step.
  const auto* k0 = draws.Get(0)->geometry_as_KernelGeometry();
  const auto* k1 = draws.Get(1)->geometry_as_KernelGeometry();
  ASSERT_TRUE(k0 && k1);
  EXPECT_EQ(k0->leaf_count(), 0u);
  EXPECT_EQ(count(k0->params()), 0u);
  EXPECT_EQ(k1->leaf_count(), 1u);
  ASSERT_EQ(k1->params()->size(), 2u);
  const auto times = e->step_times(5, {2});
  EXPECT_EQ(k1->params()->Get(0), float(FrameGrid::seconds(times[0])));
  EXPECT_EQ(k1->params()->Get(1), float(FrameGrid::seconds(times[1])));
  EXPECT_EQ(times[1] - times[0], e->grid().frame_start(1) / 2);
  EXPECT_EQ(draws.Get(2)->geometry_type(), S::Tier1Geometry::MeshGeometry);
  EXPECT_TRUE(draws.Get(2)->double_sided());
  EXPECT_EQ(draws.Get(0)->domain(), S::RadiometricDomain::SceneReferred);
  (void)still;
  (void)waving;
  // One step: everything holds one entry.
  const auto one = snapshot_of(*e, 5, 1);
  EXPECT_EQ(root(one).overlay()->steps()->size(), 1u);
  EXPECT_EQ(root(one).tier1()->draws()->Get(1)->geometry_as_KernelGeometry()->params()->size(), 1u);
}

TEST(Shutter, ItsStepsStandInTheMiddleOfEqualPartsOfTheAngle) {
  Package s;
  s.path(0, unit_square());
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const std::int64_t start = e->grid().frame_start(7), length = e->grid().frame_start(8) - start;
  for (std::uint32_t angle : {1u, 90u, 180u, 359u, 360u}) {
    const auto times = e->step_times(7, {8, angle});
    ASSERT_EQ(times.size(), 8u);
    for (std::int64_t k = 0; k < 8; ++k) EXPECT_EQ(times[std::size_t(k)], start + (2 * k + 1) * angle * length / (8 * 720)) << angle;
    EXPECT_EQ(e->step_times(7, {1, angle}), std::vector<std::int64_t>{start}) << "one step shows the frame's start";
  }
  EXPECT_LT(e->step_times(7, {8, 360}).back(), start + length);
  // At a rate whose frames are no whole number of Flicks (1e9 / 7 a second) or a broadcast one, too.
  for (const auto& [num, den] : {std::pair<std::int64_t, std::int64_t>{1'000'000'000, 7'000'000}, {24000, 1001}, {60, 1}}) {
    const FrameGrid grid(num, den);
    for (std::int64_t f : {0, 1, 2, 12345})
      for (std::uint32_t steps : {2u, 3u, 8u, 64u}) {
        EXPECT_GE(step_time(grid, f, {steps, 1}, 0), grid.frame_start(f));
        EXPECT_LT(step_time(grid, f, {steps, 360}, steps - 1), grid.frame_start(f + 1));
        EXPECT_EQ(grid.frame_at(step_time(grid, f, {steps, 360}, steps - 1)), f);
      }
  }
  for (const Shutter& bad : {Shutter{0}, Shutter{8, 0}, Shutter{8, 361}}) {
    ir::Diagnostics d;
    EXPECT_FALSE(e->snapshot(7, bad, d));
    EXPECT_TRUE(d.contains("SNAPSHOT_INVALID"));
  }
}

TEST(FrameSnapshot, AFrameWithNoTier1ContentHoldsTheEmptySection) {
  Package s;
  const auto cam = s.camera();
  s.base(cam, P::ExposureEv100, constant({3}));
  s.light();
  const auto env = s.light(0, S::LightKind::Environment);
  s.base(env, P::Illuminance, constant({2}));
  const auto surf = s.mesh(0);
  s.base(surf, P::Visible, constant({0}));  // hidden: the section is empty
  s.path(0, unit_square());
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 0);
  const auto& snap = root(bytes);
  EXPECT_EQ(count(snap.tier1()->draws()), 0u);
  EXPECT_EQ(count(snap.tier1()->lamps()), 0u);
  EXPECT_EQ(snap.tier1()->sky(), nullptr);
  EXPECT_EQ(snap.view()->exposure_ev100(), 0.0f);
  ASSERT_EQ(snap.view()->steps()->size(), 1u);
  EXPECT_EQ(snap.view()->steps()->Get(0)->near(), 0.0f);
  EXPECT_EQ(snap.view()->steps()->Get(0)->view_from_world()->m()->Get(0), 1.0f);

  // Shown, the surface brings the camera, the exposure and the lights.
  Package t;
  const auto cam2 = t.camera();
  t.base(cam2, P::ExposureEv100, constant({3}));
  t.base(cam2, P::Translation, constant({1, 2, 3}));
  const auto sun = t.light();
  t.base(sun, P::Rotation, constant({std::sin(std::numbers::pi / 4), 0, 0, std::cos(std::numbers::pi / 4)}));
  const auto env2 = t.light(0, S::LightKind::Environment);
  t.base(env2, P::Illuminance, constant({2}));
  t.base(env2, P::LightColor, constant({0.5, 1, 1}));
  const auto mesh = t.mesh(0);
  t.base(mesh, P::Translation, constant({1, 3, 3}));
  auto b2 = build(t);
  ASSERT_TRUE(b2);
  auto e2 = evaluator(*b2);
  ASSERT_TRUE(e2);
  const auto bytes2 = snapshot_of(*e2, 0);
  const auto& snap2 = root(bytes2);
  EXPECT_EQ(snap2.view()->exposure_ev100(), 3.0f);
  const S::CameraStep& c = *snap2.view()->steps()->Get(0);
  EXPECT_EQ(c.near(), 0.1f);
  EXPECT_EQ(c.far(), 1000.0f);
  EXPECT_EQ(c.vertical_fov(), float(std::numbers::pi / 4));
  EXPECT_EQ(c.ortho_height(), 0.0f);
  // View-relative: counted from the cell next to the camera (lens.h, of 4 here), which sits at (1, 2, -1) from (0, 0, 4);
  // the mesh one metre ahead of it.
  const auto& eye = *c.view_from_world()->m();
  EXPECT_EQ(eye.Get(12), -1.0f);
  EXPECT_EQ(eye.Get(13), -2.0f);
  EXPECT_EQ(eye.Get(14), 1.0f);
  const auto& model = *snap2.tier1()->draws()->Get(0)->model()->Get(0)->m();
  EXPECT_EQ(model.Get(12), 1.0f);
  EXPECT_EQ(model.Get(13), 3.0f);
  EXPECT_EQ(model.Get(14), -1.0f);
  ASSERT_EQ(count(snap2.tier1()->lamps()), 1u);
  // Rotated a quarter turn about +X, the sun's +Z (towards it) points along -Y.
  EXPECT_NEAR(snap2.tier1()->lamps()->Get(0)->values()->Get(0)->direction()->y(), -1.0f, 1e-6);
  const S::SkyValue& sky = *snap2.tier1()->sky()->values()->Get(0);
  EXPECT_EQ(snap2.tier1()->fill(), nullptr);  // what things send on of it is measured beside it
  for (const S::Vec3f& side : {sky.overhead(), sky.horizon(), sky.ground()}) {
    const auto stated = palladion::ir::to_light(std::array<float, 3>{1, 2, 2});
    EXPECT_FLOAT_EQ(side.x(), stated[0]);
    EXPECT_FLOAT_EQ(side.y(), stated[1]);
  }
}

TEST(FrameSnapshot, PaintOrderFollowsZIndexAmongSiblings) {
  Package s;
  const auto a = s.path(0, unit_square());
  const auto g = s.group();
  const auto b1 = s.path(g, unit_square());
  const auto c = s.path(0, unit_square());
  for (auto [n, z] : {std::pair{a, 2.0}, {g, 1.0}, {c, 1.0}}) s.base(n, P::ZIndex, constant({z}));
  (void)b1;
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 0);
  const auto& draws = *root(bytes).overlay()->steps()->Get(0)->draws();
  ASSERT_EQ(draws.size(), 3u);  // strokes only
  // g's subtree (z 1), then c (z 1, later in node order), then a (z 2).
  EXPECT_EQ(draws.Get(0)->entity(), b1 + 1);
  EXPECT_EQ(draws.Get(1)->entity(), c + 1);
  EXPECT_EQ(draws.Get(2)->entity(), a + 1);
}

/// The entities of the overlay's draws at `frame`'s first step, in paint order.
std::vector<std::uint32_t> painted(const SceneEvaluator& e, std::int64_t frame, std::uint32_t steps = 1,
                                   std::uint32_t step = 0) {
  const auto bytes = snapshot_of(e, frame, steps);
  std::vector<std::uint32_t> out;
  const auto* st = root(bytes).overlay()->steps();
  if (const auto* draws = st->Get(std::min<std::uint32_t>(step, st->size() - 1))->draws())
    for (const auto* d : *draws) out.push_back(d->entity());
  return out;
}

TEST(FrameSnapshot, PaintOrderAmongSiblingsOfEqualZIndexFollowsPaintRank) {
  // Siblings sort by (z_index, paint_rank), both NaN as 0, node order last: a lower z_index
  // first whatever its rank, a higher one last whatever its rank; at z_index 0 a negative
  // rank, then NaN read as 0, then two equal ranks in node order, then the highest rank.
  // A group's children follow it, ordered among themselves, ahead of a later sibling of
  // its z_index whose rank is below theirs. Strokes only: one draw per path.
  Package s;
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const auto a = s.path(0, unit_square());   // z 0, rank 2
  const auto b = s.path(0, unit_square());   // z 0, rank 1
  const auto c = s.path(0, unit_square());   // z 0, rank 1: after b
  const auto d = s.path(0, unit_square());   // z 0, rank NaN: as 0
  const auto e = s.path(0, unit_square());   // z 0, rank -1
  const auto lo = s.path(0, unit_square());  // z -1, rank 5: first
  const auto g = s.group();                  // z 1, rank -5: after every z 0
  const auto g1 = s.path(g, unit_square());  // rank 1 under g
  const auto g2 = s.path(g, unit_square());  // rank 0 under g: before g1
  const auto h = s.path(0, unit_square());   // z 1, rank 0: after g's subtree
  const auto z0 = s.path(0, unit_square());  // z NaN (as 0), rank 0: d's key, so after d
  for (auto [n, z, rank] : {std::tuple{a, 0.0, 2.0}, {b, 0.0, 1.0}, {c, 0.0, 1.0}, {d, 0.0, nan}, {e, 0.0, -1.0},
                            {lo, -1.0, 5.0}, {g, 1.0, -5.0}, {h, 1.0, 0.0}, {z0, nan, 0.0}}) {
    s.base(n, P::ZIndex, constant({z}));
    s.base(n, P::PaintRank, constant({rank}));
  }
  s.base(g1, P::PaintRank, constant({1}));
  s.base(g2, P::PaintRank, constant({0}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto ev = evaluator(*built);
  ASSERT_TRUE(ev);
  EXPECT_TRUE(std::isnan(ev->evaluate(0).nodes[d][P::PaintRank][0])) << "held as NaN; only the order reads it as 0";
  const std::vector<std::uint32_t> want = {lo + 1, e + 1, d + 1, z0 + 1, b + 1, c + 1, a + 1, g2 + 1, g1 + 1, h + 1};
  EXPECT_EQ(painted(*ev, 0), want);
}

TEST(FrameSnapshot, ANodeWithNoPaintRankPaintsAsRankZero) {
  // Unset, the rank is 0: a sibling ranked -1 goes before it, one ranked 0 after it (node order).
  Package s;
  const auto a = s.path(0, unit_square());
  const auto b = s.path(0, unit_square());
  const auto c = s.path(0, unit_square());
  s.base(b, P::PaintRank, constant({-1}));
  s.base(c, P::PaintRank, constant({0}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto ev = evaluator(*built);
  ASSERT_TRUE(ev);
  EXPECT_EQ(ev->evaluate(0).nodes[a][P::PaintRank][0], 0.0);
  EXPECT_EQ(painted(*ev, 0), (std::vector<std::uint32_t>{b + 1, a + 1, c + 1}));
}

TEST(FrameSnapshot, APaintRankStepFlipsTheOrderAtItsFrame) {
  // p and q at rank 0 paint in node order; a step at frame 10 raises p to 1. Frames up to 9
  // paint p then q, at every shutter step; frame 10 and after, q then p.
  Package s;
  const auto p = s.path(0, unit_square());
  const auto q = s.path(0, unit_square());
  const auto step = s.elastic(0);
  s.t().root = s.seq({s.frames(10), step, s.frames(10)});
  s.tween(p, P::PaintRank, step, constant({1}), constant({1}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto ev = evaluator(*built);
  ASSERT_TRUE(ev);
  const std::vector<std::uint32_t> before = {p + 1, q + 1}, after = {q + 1, p + 1};
  for (std::int64_t f : {0, 9}) {
    EXPECT_EQ(painted(*ev, f), before) << "frame " << f;
    for (std::uint32_t k = 0; k < 8; ++k) EXPECT_EQ(painted(*ev, f, 8, k), before) << "frame " << f << " step " << k;
  }
  for (std::int64_t f : {10, 11, 19}) EXPECT_EQ(painted(*ev, f), after) << "frame " << f;
}

TEST(FrameSnapshot, PlanarInWorldContentLiesOnItsCard) {
  Package s;
  s.camera();
  const auto card = s.group(0, S::Embedding::PlanarInWorld);
  s.base(card, P::Translation, constant({0, 4, 1}));
  s.base(card, P::Scale, constant({0.5, 0.5, 0.5}));
  const auto label = s.path(card, unit_square());
  s.base(label, P::Translation, constant({2, 0, 0}));
  s.base(label, P::FillOpacity, constant({1}));
  const auto overlay = s.path(0, unit_square());
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 0);
  const auto& snap = root(bytes);
  ASSERT_EQ(count(snap.tier1()->cards()), 1u);
  const S::InWorldCard& cd = *snap.tier1()->cards()->Get(0);
  EXPECT_EQ(cd.entity(), card + 1);
  EXPECT_EQ(cd.domain(), S::RadiometricDomain::DisplayReferred);
  ASSERT_EQ(cd.plane()->size(), 1u);
  EXPECT_EQ(cd.plane()->Get(0)->m()->Get(0), 0.5f);
  EXPECT_EQ(cd.plane()->Get(0)->m()->Get(13), 4.0f);
  // The label in card-plane units: its own transform relative to the card.
  ASSERT_EQ(cd.draws()->size(), 2u);
  EXPECT_EQ(cd.draws()->Get(0)->entity(), label + 1);
  EXPECT_EQ(cd.draws()->Get(0)->transform()->m()->Get(0), 1.0f);
  EXPECT_EQ(cd.draws()->Get(0)->transform()->m()->Get(4), 2.0f);
  // The screen overlay holds only the Screen node.
  ASSERT_EQ(snap.overlay()->steps()->Get(0)->draws()->size(), 1u);
  EXPECT_EQ(snap.overlay()->steps()->Get(0)->draws()->Get(0)->entity(), overlay + 1);
}

TEST(FrameSnapshot, ANestedExplicitPlanarInWorldGroupIsItsOwnCard) {
  // An outer card at z = 0 holds a label and an inner explicit PlanarInWorld group
  // lifted to z = 2, scene-referred, with a label of its own: two cards, each with
  // its plane, its domain and only its own draws.
  Package s;
  s.camera();
  const auto outer = s.group(0, S::Embedding::PlanarInWorld);
  const auto a = s.path(outer, unit_square());
  s.base(a, P::FillOpacity, constant({1}));
  const auto inner = s.group(outer, S::Embedding::PlanarInWorld, S::RadiometricDomain::SceneReferred);
  s.base(inner, P::Translation, constant({0, 0, 2}));
  const auto b_label = s.path(inner, unit_square());
  s.base(b_label, P::FillOpacity, constant({1}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 0);
  const auto& snap = root(bytes);
  ASSERT_EQ(count(snap.tier1()->cards()), 2u);
  const S::InWorldCard& o = *snap.tier1()->cards()->Get(0);
  const S::InWorldCard& i = *snap.tier1()->cards()->Get(1);
  EXPECT_EQ(o.entity(), outer + 1);
  EXPECT_EQ(o.domain(), S::RadiometricDomain::DisplayReferred);
  EXPECT_EQ(o.plane()->Get(0)->m()->Get(14), 0.0f);
  ASSERT_EQ(count(o.draws()), 2u);  // a's fill and stroke
  EXPECT_EQ(o.draws()->Get(0)->entity(), a + 1);
  EXPECT_EQ(i.entity(), inner + 1);
  EXPECT_EQ(i.domain(), S::RadiometricDomain::SceneReferred);
  EXPECT_EQ(i.plane()->Get(0)->m()->Get(14), 2.0f);
  ASSERT_EQ(count(i.draws()), 2u);
  EXPECT_EQ(i.draws()->Get(0)->entity(), b_label + 1);
  EXPECT_EQ(i.draws()->Get(0)->transform()->m()->Get(4), 0.0f);  // at the inner plane's origin
}

TEST(FrameSnapshot, ASurfaceThatSetsPlanarInWorldIsBothADrawAndACard) {
  // A mesh that sets PlanarInWorld carries a label on its plane: the mesh is a
  // Tier-1 draw and the label is on the mesh's card, neither dropped.
  Package s;
  s.camera();
  const auto m = s.mesh(0);
  s.pkg->composition->nodes[m]->embedding = S::Embedding::PlanarInWorld;
  s.base(m, P::Translation, constant({0, 0, 2}));
  const auto label = s.path(m, unit_square());
  s.base(label, P::FillOpacity, constant({1}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 0);
  const auto& snap = root(bytes);
  ASSERT_EQ(count(snap.tier1()->draws()), 1u);
  EXPECT_EQ(snap.tier1()->draws()->Get(0)->entity(), m + 1);
  ASSERT_EQ(count(snap.tier1()->cards()), 1u);
  const S::InWorldCard& c = *snap.tier1()->cards()->Get(0);
  EXPECT_EQ(c.entity(), m + 1);
  EXPECT_EQ(c.plane()->Get(0)->m()->Get(14), 2.0f);
  ASSERT_EQ(count(c.draws()), 2u);
  EXPECT_EQ(c.draws()->Get(0)->entity(), label + 1);
}

TEST(FrameSnapshot, OverlayStepsThatDifferOnlyInEntityIdsCollapseToTheFirst) {
  // Two identical squares, one visible at the shutter's first step and the other at
  // its second: the steps' pixels are the same, so the overlay is one step,
  // carrying the first step's entity id.
  Package s;
  const E second = floor(s.b.time() * 120.0);  // 0 at step 0 (1/240 s), 1 at step 1 (3/240 s)
  const auto a = s.path(0, unit_square());
  s.base(a, P::Visible, expr({(1.0 - second).id}));
  const auto b_node = s.path(0, unit_square());
  s.base(b_node, P::Visible, expr({second.id}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 0, 2);
  const auto& o = *root(bytes).overlay();
  ASSERT_EQ(o.steps()->size(), 1u);
  ASSERT_EQ(count(o.steps()->Get(0)->draws()), 1u);  // the stroke (the fill's opacity is 0)
  EXPECT_EQ(o.steps()->Get(0)->draws()->Get(0)->entity(), a + 1);
  // Each step alone shows its own square.
  EXPECT_FALSE(e->evaluate(e->step_times(0, {2})[1]).nodes[a].visible);
  EXPECT_TRUE(e->evaluate(e->step_times(0, {2})[1]).nodes[b_node].visible);
}

TEST(FrameSnapshot, ACardFlattenedAlongZStillPlacesItsDraws) {
  // A card of scale (1, 1, 0) has a singular world matrix; its draws' card-plane
  // transforms are their transforms relative to the card, composed down from it,
  // never an inverse: the label at (2, 0) scaled by 3, and the root's own draw at
  // the identity.
  Package s;
  s.camera();
  const auto card = s.path(0, unit_square(), S::FillRule::NonZero, S::Embedding::PlanarInWorld);
  s.base(card, P::Scale, constant({1, 1, 0}));
  s.base(card, P::FillOpacity, constant({1}));
  const auto group = s.group(card);
  s.base(group, P::Translation, constant({2, 0, 0}));
  const auto label = s.path(group, unit_square());
  s.base(label, P::Scale, constant({3, 3, 1}));
  s.base(label, P::FillOpacity, constant({1}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 0);
  ASSERT_FALSE(bytes.empty());
  const S::InWorldCard& c = *root(bytes).tier1()->cards()->Get(0);
  ASSERT_EQ(count(c.draws()), 4u);  // fill and stroke of each
  auto affine = [&](std::uint32_t k) {
    std::array<float, 6> a{};
    for (int j = 0; j < 6; ++j) a[j] = c.draws()->Get(k)->transform()->m()->Get(j);
    return a;
  };
  EXPECT_EQ(affine(0), (std::array<float, 6>{1, 0, 0, 1, 0, 0}));
  EXPECT_EQ(affine(2), (std::array<float, 6>{3, 0, 0, 3, 2, 0}));
}

TEST(FrameSnapshot, ADrawWhoseDomainDiffersFromItsCardsIsNamed) {
  // A card carries one domain for all its draws, so a label inside a display-referred
  // card that is itself scene-referred cannot be represented: it is refused.
  Package s;
  s.camera();
  const auto card = s.group(0, S::Embedding::PlanarInWorld);
  s.path(card, unit_square());
  const auto odd = s.path(card, unit_square());
  s.pkg->composition->nodes[odd]->domain = S::RadiometricDomain::SceneReferred;
  auto b = build(s);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  EXPECT_FALSE(SceneEvaluator::create(*b->container, d));
  EXPECT_NE(messages(d).find("EVAL_UNSUPPORTED"), std::string::npos) << messages(d);
  EXPECT_NE(messages(d).find("its in-world card"), std::string::npos) << messages(d);
}

TEST(FrameSnapshot, ADisplayReferredDrawHoldsZeroForItsLitParameters) {
  // While display-referred Tier-1 draws render unlit, their emission, metalness
  // and roughness show nothing: each holds zero, so changing them moves no key.
  auto key = [](double emission, double roughness, double metalness, S::RadiometricDomain domain) {
    Package s;
    s.camera();
    s.light();
    const auto m = s.mesh(0);
    s.pkg->composition->nodes[m]->domain = domain;
    s.base(m, P::Emission, constant({emission, 0, 0}));
    s.base(m, P::Roughness, constant({roughness}));
    s.base(m, P::Metalness, constant({metalness}));
    auto b = build(s);
    auto e = evaluator(*b);
    const auto bytes = snapshot_of(*e, 0);
    const S::Material& mat = *root(bytes).tier1()->draws()->Get(0)->material();
    if (domain == S::RadiometricDomain::DisplayReferred) {
      EXPECT_EQ(mat.emission()->x(), 0.0f);
      EXPECT_EQ(mat.roughness(), 0.0f);
      EXPECT_EQ(mat.metalness(), 0.0f);
    }
    return ir::frame_key(root(bytes));
  };
  const auto display = S::RadiometricDomain::DisplayReferred, scene = S::RadiometricDomain::SceneReferred;
  EXPECT_EQ(key(0, 0.5, 0, display), key(2, 0.9, 1, display));
  EXPECT_NE(key(0, 0.5, 0, scene), key(2, 0.5, 0, scene));
}

// ------------------------------------------------------------------ the frame key

/// The byte offsets of every stored scalar, struct byte and vector element under a
/// table, with a name for each, found through the binary schema.
void stored_bytes(const reflection::Object& o, const flatbuffers::Table& t, const std::uint8_t* base,
                  const std::string& path, std::vector<std::pair<std::string, std::size_t>>& out,
                  std::set<std::string>& fields) {
  const reflection::Schema& schema = ir::schema();
  for (const reflection::Field* f : ir::fields_by_id(o)) {
    const reflection::Type& type = *f->type();
    const std::string name = o.name()->str() + "." + f->name()->str();
    const std::string at = path + "." + f->name()->str();
    switch (type.base_type()) {
      case reflection::UType:
        continue;  // a union's member is its value's change, not a byte
      case reflection::Obj: {
        const reflection::Object& sub = *schema.objects()->Get(type.index());
        if (sub.is_struct()) {
          const std::uint8_t* p = t.GetStruct<const std::uint8_t*>(f->offset());
          if (!p) continue;
          fields.insert(name);
          for (std::size_t k = 0; k < std::size_t(sub.bytesize()); ++k)
            out.emplace_back(at + "[byte " + std::to_string(k) + "]", std::size_t(p + k - base));
        } else if (const auto* child = t.GetPointer<const flatbuffers::Table*>(f->offset())) {
          fields.insert(name);
          stored_bytes(sub, *child, base, at, out, fields);
        }
        break;
      }
      case reflection::Union: {
        const auto tag = t.GetField<std::uint8_t>(std::uint16_t(f->offset() - 2), 0);
        const auto* child = t.GetPointer<const flatbuffers::Table*>(f->offset());
        if (!child || tag == 0) continue;
        const reflection::EnumVal* member = schema.enums()->Get(type.index())->values()->LookupByKey(tag);
        fields.insert(name);
        stored_bytes(*schema.objects()->Get(member->union_type()->index()), *child, base, at, out, fields);
        break;
      }
      case reflection::Vector: {
        const auto* v = t.GetPointer<const flatbuffers::VectorOfAny*>(f->offset());
        if (!v || v->size() == 0) continue;
        fields.insert(name);
        if (type.element() == reflection::Obj && !schema.objects()->Get(type.index())->is_struct()) {
          const auto* tables = reinterpret_cast<const flatbuffers::Vector<flatbuffers::Offset<flatbuffers::Table>>*>(v);
          for (flatbuffers::uoffset_t k = 0; k < tables->size(); ++k)
            stored_bytes(*schema.objects()->Get(type.index()), *tables->Get(k), base,
                         at + "[" + std::to_string(k) + "]", out, fields);
        } else {
          const std::size_t elem = type.element() == reflection::Obj
                                       ? std::size_t(schema.objects()->Get(type.index())->bytesize())
                                       : flatbuffers::GetTypeSize(type.element());
          for (std::size_t k = 0; k < v->size() * elem; ++k)
            out.emplace_back(at + "[byte " + std::to_string(k) + "]", std::size_t(v->Data() + k - base));
        }
        break;
      }
      default: {
        const std::uint8_t* p = t.GetAddressOf(f->offset());
        if (!p) continue;
        fields.insert(name);
        for (std::size_t k = 0; k < flatbuffers::GetTypeSize(type.base_type()); ++k)
          out.emplace_back(at + "[byte " + std::to_string(k) + "]", std::size_t(p + k - base));
      }
    }
  }
}

/// Every table type a FrameSnapshot can hold, and each one's fields.
void reachable(const reflection::Object& o, std::set<std::string>& fields, std::set<const reflection::Object*>& seen) {
  if (!seen.insert(&o).second) return;
  const reflection::Schema& schema = ir::schema();
  for (const reflection::Field* f : ir::fields_by_id(o)) {
    const reflection::Type& t = *f->type();
    if (t.base_type() == reflection::UType) continue;
    fields.insert(o.name()->str() + "." + f->name()->str());
    if (t.base_type() == reflection::Union) {
      for (const reflection::EnumVal* v : *schema.enums()->Get(t.index())->values())
        if (v->value() != 0) reachable(*schema.objects()->Get(v->union_type()->index()), fields, seen);
    } else if ((t.base_type() == reflection::Obj ||
                (t.base_type() == reflection::Vector && t.element() == reflection::Obj)) &&
               !schema.objects()->Get(t.index())->is_struct()) {
      reachable(*schema.objects()->Get(t.index()), fields, seen);
    }
  }
}

/// A frame that holds every field of the snapshot's schema.
std::vector<std::uint8_t> rich_snapshot(Package& s, std::unique_ptr<Built>& b, std::optional<SceneEvaluator>& e) {
  const auto all = s.frames(10);
  s.t().root = all;
  const auto cam = s.camera();
  s.tween(cam, P::Translation, all, constant({0, -5, 0}), constant({0, -4, 0}));
  s.base(cam, P::LensShift, constant({0.5, 0.25}));
  s.base(cam, P::Aperture, constant({0.1}));
  s.base(cam, P::FocusDistance, constant({4}));
  s.pkg->composition->look = S::Look::Soft;
  s.tween(s.light(), P::Illuminance, all, constant({1}), constant({2}));
  const auto panel = s.light(0, S::LightKind::Rectangle);
  auto& sides = *s.pkg->composition->nodes[panel]->kind.AsLight();
  sides.width = 2, sides.height = 1;
  s.base(panel, P::Power, constant({500}));
  for (const auto kind : {S::LightKind::Sky, S::LightKind::Fill}) {
    const auto all_round = s.light(0, kind);
    s.base(all_round, P::LightColor, constant({0.2, 0.3, 0.4}));
    s.tween(all_round, P::Illuminance, all, constant({1}), constant({2}));
  }
  {
    auto& fill = *s.pkg->composition->nodes[s.light(0, S::LightKind::Fill)]->kind.AsLight();  // what the surfaces send on, measured
    fill.automatic = true, fill.mean_color = std::make_unique<S::Vec3>(0.5, 0.5, 0.5), fill.area = 20, fill.middle = std::make_unique<S::Vec3>(0, 0, 0), fill.reach = 3;
  }
  const E u = s.b.param(0), v = s.b.param(1);
  const auto valued = s.surface(0, u, v, sin(u * 0.5 + s.b.time()));
  auto by = std::make_unique<S::ColorByT>();
  by->value = S::SurfaceValue::Z;
  by->palette = {S::PaletteStop(0, S::Vec3(0, 0, 1)), S::PaletteStop(1, S::Vec3(1, 0.5, 0))};
  by->automatic = false, by->low = -1, by->high = 1;
  s.pkg->composition->nodes[valued]->kind.AsSurface()->color_by = std::move(by);
  s.base(valued, P::ColorByShare, constant({0.5}));
  const auto mesh = s.mesh(0);
  s.base(mesh, P::Opacity, constant({0.5}));
  s.base(mesh, P::Emission, constant({1, 2, 3}));
  s.tween(mesh, P::Translation, all, constant({0, 0, 0}), constant({1, 0, 0}));
  const auto spot = s.light(0, S::LightKind::Ball);
  s.pkg->composition->nodes[spot]->kind.AsLight()->stands_in = mesh;
  s.base(spot, P::Translation, constant({1, 2, 3})), s.base(spot, P::Power, constant({500})), s.base(spot, P::LampRadius, constant({0.1}));
  s.base(spot, P::ConeAngle, constant({1})), s.base(spot, P::ConeSoftness, constant({0.25}));
  const auto card = s.group(0, S::Embedding::PlanarInWorld);
  s.tween(card, P::Translation, all, constant({0, 1, 0}), constant({0, 2, 0}));
  const auto faded = s.group(card);
  s.base(faded, P::LayerOpacity, constant({0.5}));
  const auto label = s.path(faded, unit_square());
  s.base(label, P::StrokeWidth, constant({0.25}));
  const auto shape = s.path(0, unit_square(), S::FillRule::EvenOdd);
  s.base(shape, P::FillOpacity, constant({0.75}));
  s.tween(shape, P::Translation, all, constant({0, 0, 0}), constant({1, 0, 0}));
  const E t = s.b.param(0);
  s.pkg->composition->nodes[s.curve(0, t, t * t, -1, 1)]->blend = S::BlendMode::Plus;
  const auto stops = s.stop_list({{0, {1, 0, 0}}, {0.5, {0, 1, 0}, 0.5}, {1, {0, 0, 1}}});
  s.base(shape, P::LayerOpacity, constant({0.5}));  // its fill and stroke as one picture
  s.paint_with(shape, true, s.gradient<S::LinearGradientT>(stops, {0, 0, 0}, {1, 1, 0}, S::Spread::Repeat));
  s.paint_with(shape, false, s.gradient<S::RadialGradientT>(stops, {0.5, 0.5, 0.25}, {0.5, 0.75, 2}), S::PaintUnit::Box);
  // A draw under the 2D camera's view group: it carries Draw2D.scene_map.
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.base(view, P::Scale, constant({1.5, 1.5, 1}));
  const auto framed = s.path(view, unit_square());
  s.base(framed, P::Translation, constant({0.5, 0, 0}));
  s.base(framed, P::Brightness, constant({0.5}));
  using V = S::PathVerb;
  const auto pressed = s.path(0, path_data({V::MoveTo, V::LineTo, V::LineTo}, {0, 0, 1, 0, 1, 1}, {0.5f, 1, 0.25f}));
  s.base(pressed, P::TrimEnd, constant({0.75}));  // cut, so its points are the frame's
  const auto finish = s.picture_finish({pressed});
  s.base(finish, P::Bloom, constant({0.25}));
  s.base(finish, P::FilmGrain, constant({0.01}));  // so that it holds the frame's time
  s.pkg->composition->background = std::make_unique<S::Vec3>(0.1, 0.2, 0.3);
  b = build(s);
  if (!b) return {};
  e = evaluator(*b);
  if (!e) return {};
  return snapshot_of(*e, 3, 2);
}

TEST(FrameKeys, EverySemanticSnapshotFieldChangesTheKeyAndEntityIdsDoNot) {
  Package s;
  std::unique_ptr<Built> b;
  std::optional<SceneEvaluator> e;
  const auto bytes = rich_snapshot(s, b, e);
  ASSERT_FALSE(bytes.empty());
  ASSERT_TRUE(ir::validate_snapshot(bytes, 2).items().empty());
  const ir::Hash base = ir::frame_key(root(bytes));

  std::vector<std::pair<std::string, std::size_t>> positions;
  std::set<std::string> fields;
  stored_bytes(ir::object_of<S::FrameSnapshot>(), *flatbuffers::GetRoot<flatbuffers::Table>(bytes.data()), bytes.data(),
               "snapshot", positions, fields);
  // The frame held every field a snapshot can hold, so each is flipped below.
  std::set<std::string> all;
  std::set<const reflection::Object*> seen;
  reachable(ir::object_of<S::FrameSnapshot>(), all, seen);
  all.erase("palladion.schema.OverlayStep.base");  // of a frame without 3D alone (paint_test.cpp)
  // Nor may a layer in the world stand beside 3D: cpp/scene's bridge_test.cpp flips its bytes and key_contract.h its key.
  std::erase_if(all, [](const std::string& f) {
    if (f.starts_with("palladion.schema.SentAround.") || f == "palladion.schema.Tier1Section.sent") return true;  // held and flipped there, too
    return f.starts_with("palladion.schema.WorldSection.") || f.starts_with("palladion.schema.SeenLayer.") ||
           f.starts_with("palladion.schema.LayerMap.") || f == "palladion.schema.FrameSnapshot.world";
  });
  for (const std::string& f : all) EXPECT_TRUE(fields.count(f)) << f << " is not held by the test's frame";
  // Every snapshot field is semantic but the entity ids (snapshot.fbs).
  const std::set<std::string> entity_ids = {"palladion.schema.Draw2D.entity", "palladion.schema.Tier1Draw.entity",
                                            "palladion.schema.InWorldCard.entity"};
  std::set<std::string> non_semantic;
  for (const std::string& f : all) {
    const reflection::Object& o = ir::object(f.substr(0, f.rfind('.')));
    for (const reflection::Field* field : *o.fields())
      if (field->name()->str() == f.substr(f.rfind('.') + 1) && ir::has_attribute(*field, "non_semantic"))
        non_semantic.insert(f);
  }
  EXPECT_EQ(non_semantic, entity_ids);

  // Each stored byte flipped: a semantic one changes the key; an entity id changes
  // the bytes and leaves the key.
  std::size_t checks = 0, entity_checks = 0;
  for (const auto& [where, offset] : positions) {
    std::vector<std::uint8_t> changed = bytes;
    changed[offset] ^= 0x01;
    if (where.find(".entity[") != std::string::npos) {
      EXPECT_EQ(ir::frame_key(root(changed)), base) << where << " changes the frame key";
      ++entity_checks;
    } else {
      EXPECT_NE(ir::frame_key(root(changed)), base) << where << " does not change the frame key";
      ++checks;
    }
  }
  EXPECT_GT(checks, 1000u);
  EXPECT_GE(entity_checks, 3u * 4u);  // each of the three fields, every byte, at least once
}

// ------------------------------------------------------------------ from the package alone

TEST(SceneEvaluation, ASampledCurveEvaluatesFromItsResource) {
  Package s;
  // y = x^2 at 5 samples over [-1, 1], and a second curve with a gap at a NaN sample.
  const auto parabola = s.sampled(0, -1, 1, 1, {1, 0.25, 0, 0.25, 1});
  const auto gapped = s.sampled(0, 0, 4, 1, {0, 1, std::nan(""), 3, 4});
  const auto pairs = s.sampled(0, 0, 0, 2, {0, 0, 1, 1, 2, 0});
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(0);
  ASSERT_EQ(sc.nodes[parabola].geometry.kind, NodeGeometry::Kind::Path);
  const EvaluatedPath& p = *sc.nodes[parabola].geometry.path;
  EXPECT_EQ(p.points, (std::vector<double>{-1, 1, -0.5, 0.25, 0, 0, 0.5, 0.25, 1, 1}));
  EXPECT_EQ(p.verbs, (std::vector<std::uint8_t>{0, 1, 1, 1, 1}));
  const EvaluatedPath& q = *sc.nodes[gapped].geometry.path;
  EXPECT_EQ(q.verbs, (std::vector<std::uint8_t>{0, 1, 0, 1}));
  EXPECT_EQ(q.points, (std::vector<double>{0, 0, 1, 1, 3, 3, 4, 4}));
  EXPECT_EQ(sc.nodes[pairs].geometry.path->points, (std::vector<double>{0, 0, 1, 1, 2, 0}));
  EXPECT_DOUBLE_EQ(sc.nodes[parabola].bounds.max[1], 1);
  // In the snapshot: inline, narrowed.
  const auto bytes = snapshot_of(*e, 0);
  const auto* inline_path = root(bytes).overlay()->steps()->Get(0)->draws()->Get(0)->geometry_as_InlinePath();
  ASSERT_NE(inline_path, nullptr);
  EXPECT_EQ(inline_path->points()->Get(1)->x(), -0.5f);
  EXPECT_EQ(inline_path->points()->Get(1)->y(), 0.25f);
}

/// The farthest the curve strays from a path of chords and cubics: for each, at 15
/// points between its ends, the distance to it (a cubic in 64 chords) and the two beside it. `curve`
/// gives the point at a parameter, `param` the parameter of a vertex's x.
template <class Curve, class Param>
double stray(const EvaluatedPath& p, Curve curve, Param param) {
  const EvaluatedPath ends = in_chords(p), fine = in_chords(p, 64);
  std::vector<std::size_t> at{0};  // each verb's vertex in `fine`
  for (std::size_t i = 1; i < p.verbs.size(); ++i) at.push_back(at.back() + (p.verbs[i] == std::uint8_t(V::CubicTo) ? 64 : 1));
  double worst = 0;
  for (std::size_t i = 1; i < p.verbs.size(); ++i) {
    if (p.verbs[i] == std::uint8_t(V::MoveTo)) continue;
    const double u0 = param(ends.points[2 * i - 2]), u1 = param(ends.points[2 * i]);
    for (int j = 1; j < 16; ++j) {
      const std::array<double, 2> xy = curve(u0 + (u1 - u0) * (j / 16.0));
      if (std::isnan(xy[1])) continue;
      double least = std::numeric_limits<double>::infinity();
      for (std::size_t k = at[i < 2 ? 0 : i - 2] + 1; k <= at[std::min(i + 1, p.verbs.size() - 1)]; ++k) {
        if (fine.verbs[k] == std::uint8_t(V::MoveTo)) continue;
        const double ax = fine.points[2 * k - 2], ay = fine.points[2 * k - 1];
        const double cx = fine.points[2 * k] - ax, cy = fine.points[2 * k + 1] - ay, length2 = cx * cx + cy * cy;
        const double along = length2 > 0 ? std::clamp(((xy[0] - ax) * cx + (xy[1] - ay) * cy) / length2, 0.0, 1.0) : 0;
        least = std::min(least, std::hypot(xy[0] - ax - along * cx, xy[1] - ay - along * cy));
      }
      worst = std::max(worst, least);
    }
  }
  return worst;
}

TEST(SceneEvaluation, ATracedCurveBreaksAtDiscontinuitiesAndMeetsItsTolerance) {
  Package s;
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t, tan(t), -3, 3);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(0);
  const auto path = drawn_path(impl_of(*e), sc.nodes[plot], plot,
                               draw_scene_map(sc.nodes[plot].world, nullptr));  // held: a cut is its only owner
  EXPECT_LT(path->verbs.size(), 300u);
  const EvaluatedPath p = in_chords(*path);
  // Three pieces, split at -pi/2 and pi/2. The snapshot's clip (curve_clip.h) cuts each
  // branch where it leaves the box 2^7 frame heights (1024 units) about the view's centre,
  // so the middle piece starts on the box's lower edge, just right of the pole.
  std::vector<std::size_t> starts;
  for (std::size_t k = 0; k < p.verbs.size(); ++k)
    if (p.verbs[k] == std::uint8_t(V::MoveTo)) starts.push_back(k);
  ASSERT_EQ(starts.size(), 3u);
  // (The cut lies on a chord, so within the tolerance of where the curve meets the edge.)
  EXPECT_LT(p.points[2 * starts[1]], -std::numbers::pi / 2 + std::atan(1.0 / 1024) + 8 * 0x1p-16);
  EXPECT_GT(p.points[2 * starts[1]], -std::numbers::pi / 2);
  EXPECT_NEAR(p.points[2 * starts[1] + 1], -1024, 1e-9);
  EXPECT_GT(p.points[2 * starts[2]], std::numbers::pi / 2);
  // Every vertex of the sampling is on the curve, those drawn are in the box, and the curve is within the
  // tolerance of what is drawn throughout (the frame's 8 units * 2^-16), steep runs by the poles too.
  for (std::size_t k = 0; k < p.verbs.size(); ++k) EXPECT_LE(std::abs(p.points[2 * k + 1]), 1024 * (1 + 1e-15));
  const EvaluatedPath whole = in_chords(*sc.nodes[plot].geometry.path);
  for (std::size_t k = 0; k < whole.verbs.size(); ++k) EXPECT_EQ(whole.points[2 * k + 1], std::tan(whole.points[2 * k]));
  const double tolerance = 8 * 0x1p-16;
  EXPECT_LE(stray(*path, [](double u) { return std::array{u, std::tan(u)}; }, [](double x) { return x; }), tolerance);
}

TEST(SceneEvaluation, ATracedCurveFindsExcursionsBetweenItsProbes) {
  // sin(256 pi t) on [0, 1] crosses zero at every uniform probe and every midpoint
  // of the first bisection; the interval evaluator sees the excursions between them.
  Package s;
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t, sin(t * (256 * std::numbers::pi)), 0, 1);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto path = e->evaluate(0).nodes[plot].geometry.path;  // held: the scene is a temporary
  const EvaluatedPath& p = *path;
  EXPECT_TRUE(p.complete);
  double lo = 0, hi = 0;
  const auto fine = in_chords(p, 64).points;
  for (std::size_t k = 1; k < fine.size(); k += 2) {
    lo = std::min(lo, fine[k]);
    hi = std::max(hi, fine[k]);
  }
  EXPECT_GT(hi, 0.999);
  EXPECT_LT(lo, -0.999);
  EXPECT_LE(stray(p, [](double u) { return std::array{u, std::sin(u * (256 * std::numbers::pi))}; }, [](double x) { return x; }),
            8 * 0x1p-16);
}

TEST(SceneEvaluation, AnExcursionOnOneAxisIsNotMaskedByTheOthersSpan) {
  // (8t - 4, 0.1 sin(256 pi t)): x spans 1/8 per uniform segment, more than the
  // 0.1 the y probes miss, so the excursion is judged against y's own span.
  Package s;
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t * 8.0 - 4.0, sin(t * (256 * std::numbers::pi)) * 0.1, 0, 1);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto path = e->evaluate(0).nodes[plot].geometry.path;  // held: the scene is a temporary
  const EvaluatedPath& p = *path;
  EXPECT_TRUE(p.complete);
  double lo = 0, hi = 0;
  const auto fine = in_chords(p, 64).points;
  for (std::size_t k = 1; k < fine.size(); k += 2) {
    lo = std::min(lo, fine[k]);
    hi = std::max(hi, fine[k]);
  }
  EXPECT_GT(hi, 0.0999);
  EXPECT_LT(lo, -0.0999);
}

TEST(SceneEvaluation, AnOscillationAlongASlopeIsFound) {
  // (8t, 8t + 0.1 sin(128 pi t)) over [-1/2, 1/2]: every uniform probe and midpoint
  // lies on y = x, and the wiggle is smaller than either axis's span per segment;
  // the curve still comes out within tolerance of its chords.
  Package s;
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t * 8.0, t * 8.0 + sin(t * (128 * std::numbers::pi)) * 0.1, -0.5, 0.5);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto path = e->evaluate(0).nodes[plot].geometry.path;  // held: the scene is a temporary
  const EvaluatedPath& p = *path;
  EXPECT_TRUE(p.complete);
  double off = 0;
  for (std::size_t k = 0; k < p.points.size(); k += 2) off = std::max(off, std::abs(p.points[k + 1] - p.points[k]));
  EXPECT_GT(off, 0.0999);
  EXPECT_LE(stray(p, [](double u) { return std::array{8 * u, 8 * u + 0.1 * std::sin(u * (128 * std::numbers::pi))}; },
                  [](double x) { return x / 8; }),
            8 * 0x1p-16);
}

TEST(SceneEvaluation, ACurvesToleranceIsInFrameUnits) {
  // (1e-5 t, 1e-5 sin(128 pi t)) under a group scaled by 1e5: in the frame, a sine
  // of amplitude 1 across [0, 1]. Flattened at the frame's tolerance in local units
  // it would be a flat line; through the world scale it keeps its amplitude.
  for (bool varies : {false, true}) {
    Package s;
    const E t = s.b.param(0);
    const auto group = s.group();
    s.base(group, P::Scale, constant({1e5, 1e5, 1}));
    const E phase = varies ? s.b.time() * 0.0 : s.b.constant(0.0);
    const auto plot = s.curve(group, t * 1e-5, sin(t * (128 * std::numbers::pi) + phase) * 1e-5, 0, 1);
    auto b = build(s);
    ASSERT_TRUE(b);
    auto e = evaluator(*b);
    ASSERT_TRUE(e);
    const EvaluatedScene sc = e->evaluate(0);
    const EvaluatedPath& p = *sc.nodes[plot].geometry.path;
    double hi = 0;
    for (std::size_t k = 1; k < p.points.size(); k += 2) hi = std::max(hi, p.points[k] * 1e5);
    EXPECT_GT(hi, 0.999) << varies;
  }
}

TEST(SceneEvaluation, ACurvesToleranceCountsStretchAlongWorldZ) {
  // A card turned a quarter about X, its local y along world Z, and the curve
  // (t, 1e-5 sin(128 pi t)) scaled by 1e5 along local y: in the world (and in the
  // frame of a camera facing the card) a sine of amplitude 1. The stretch along Z
  // counts, so it is not flattened at the tolerance of an unscaled curve.
  for (bool varies : {false, true}) {
    Package s;
    s.camera();
    const E t = s.b.param(0);
    const auto card = s.group(0, S::Embedding::PlanarInWorld);
    s.base(card, P::Rotation, constant({std::numbers::sqrt2 / 2, 0, 0, std::numbers::sqrt2 / 2}));
    s.base(card, P::Scale, constant({1, 1e5, 1}));
    const E phase = varies ? s.b.time() * 0.0 : s.b.constant(0.0);
    const auto plot = s.curve(card, t, sin(t * (128 * std::numbers::pi) + phase) * 1e-5, 0, 1);
    auto b = build(s);
    ASSERT_TRUE(b);
    auto e = evaluator(*b);
    ASSERT_TRUE(e);
    const EvaluatedScene sc = e->evaluate(0);
    const EvaluatedPath& p = *sc.nodes[plot].geometry.path;
    double hi = 0;
    for (std::size_t k = 1; k < p.points.size(); k += 2) hi = std::max(hi, p.points[k] * 1e5);
    EXPECT_GT(hi, 0.999) << varies;
  }
}

TEST(SceneEvaluation, AnOverlayCurvesToleranceIsThroughItsTwoDAffine) {
  // A Screen overlay draws through the 2D affine of its world transform (x and y
  // rows only). (t, 0.01 sin(128 pi t)) turned by the quaternion (0.5, 0.5, 0.5,
  // 0.5), which takes local y to world z, and scaled 1e4 along local y: its affine
  // is line-like, so the scale along z must not shrink its tolerance (sampling it
  // 1e4 times finer would exceed the bisections and refuse the frame).
  Package s;
  s.camera();
  const E t = s.b.param(0);
  const auto group = s.group();
  s.base(group, P::Rotation, constant({0.5, 0.5, 0.5, 0.5}));
  s.base(group, P::Scale, constant({1, 1e4, 1}));
  const auto plot = s.curve(group, t, sin(t * (128 * std::numbers::pi)) * 0.01, 0, 1);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  EXPECT_TRUE(e->evaluate(0).nodes[plot].geometry.path->complete);
  ir::Diagnostics d;
  EXPECT_TRUE(e->snapshot(0, {1}, d)) << messages(d);
}

TEST(SceneEvaluation, IntervalOvershootOnASmoothCurveIsNotAnExcursion) {
  // t sin t over [0, 100]: the enclosure of t * sin(t) overshoots its probes near
  // every extremum (t appears twice), by about the segment's size; that is no
  // excursion, and the plot is complete and within tolerance.
  Package s;
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t, t * sin(t), 0, 100);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto path = e->evaluate(0).nodes[plot].geometry.path;  // held: the scene is a temporary
  const EvaluatedPath& p = *path;
  EXPECT_TRUE(p.complete);
  const double tolerance = 8 * 0x1p-16;
  EXPECT_LE(stray(p, [](double u) { return std::array{u, u * std::sin(u)}; }, [](double x) { return x; }), tolerance);
  EXPECT_LT(p.verbs.size(), 200000u);
}

TEST(SceneEvaluation, AWaveEveryProbeMissesIsCertifiedNotGuessed) {
  // (8 (t - 8), t (16 - t) - 64 + 0.04 sin(512 pi t)) over [8, 9]: a parabola with a
  // wave of 256 periods whose zeros fall on every probe of the first bisections.
  // A chord stands only where a bound shows the curve within the tolerance of it,
  // so the wave is drawn: everywhere between the points, the curve is within the
  // tolerance of the polyline.
  Package s;
  const E t = s.b.param(0);
  const double k = 512 * std::numbers::pi;
  const auto plot = s.curve(0, (t - 8.0) * 8.0, t * (16.0 - t) - 64.0 + sin(t * k) * 0.04, 8, 9);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto path = e->evaluate(0).nodes[plot].geometry.path;  // held: the scene is a temporary
  const EvaluatedPath& p = *path;
  EXPECT_TRUE(p.complete);
  double wave = 0;
  for (std::size_t i = 0; i < p.points.size(); i += 2) {
    const double u = p.points[i] / 8 + 8;
    wave = std::max(wave, std::abs(p.points[i + 1] - (u * (16 - u) - 64)));
  }
  EXPECT_GT(wave, 0.039);
  const double tolerance = 8 * 0x1p-16;
  EXPECT_LE(stray(
                p, [&](double u) { return std::array{8 * (u - 8), u * (16 - u) - 64 + 0.04 * std::sin(u * k)}; },
                [](double x) { return x / 8 + 8; }),
            tolerance);
}

TEST(SceneEvaluation, AHeldCurveIsReusedWithItsBounds) {
  // A constant curve is sampled once per tolerance and held: every frame reads the
  // same sampling, and the bounds held with it are its points' bounds.
  Package s;
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t, sin(t * (2 * std::numbers::pi)) * 3.0, 0, 1);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene first = e->evaluate(0);
  const EvaluatedPath* held = first.nodes[plot].geometry.path.get();
  ASSERT_NE(held, nullptr);
  double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
  for (std::size_t k = 0; k < held->points.size(); ++k) {
    lo[k % 2] = std::min(lo[k % 2], held->points[k]);
    hi[k % 2] = std::max(hi[k % 2], held->points[k]);
  }
  for (std::int64_t f : {1, 2, 100}) {
    const EvaluatedScene later = e->evaluate(e->grid().frame_start(f));
    EXPECT_EQ(later.nodes[plot].geometry.path.get(), held) << f;
    const Bounds& bounds = later.nodes[plot].bounds;
    EXPECT_EQ(bounds.min[0], lo[0]);
    EXPECT_EQ(bounds.max[0], hi[0]);
    EXPECT_EQ(bounds.min[1], lo[1]);
    EXPECT_EQ(bounds.max[1], hi[1]);
  }
}

TEST(SceneEvaluation, AVerticalEndTangentIsCertifiedByTheValueBox) {
  // (t, sqrt t) on [0, 1] and (t, arcsin t) on [-1, 1]: the derivative is unbounded
  // (or, for a length through the origin, undefined) at an end at every depth, but the curve lies in the box the interval evaluator
  // encloses it in, and that box comes within the tolerance of the chord.
  struct Case {
    const char* name;
    double t0, t1;
    E (*y)(E);
    double (*f)(double);
  };
  const Case cases[] = {
      {"sqrt", 0, 1, [](E t) { return sqrt(t); }, [](double u) { return std::sqrt(u); }},
      {"arcsin", -1, 1, [](E t) { return t.b->op(ExprOp::Asin, t); }, [](double u) { return std::asin(u); }},
      // A length through the origin: the derivative holds 0 x inf there (no
      // enclosure at all), and the value box alone certifies the straight line.
      {"sqrt(t t)", 0, 1, [](E t) { return sqrt(t * t); }, [](double u) { return u; }},
      {"length", 0, 1, [](E t) { return sqrt(t * t + (t * 2.0) * (t * 2.0)); },
       [](double u) { return std::sqrt(5.0) * u; }},
  };
  for (const Case& c : cases) {
    Package s;
    s.camera();
    const E t = s.b.param(0);
    const auto plot = s.curve(0, t, c.y(t), c.t0, c.t1);
    auto b = build(s);
    ASSERT_TRUE(b);
    auto e = evaluator(*b);
    ASSERT_TRUE(e);
    const auto path = e->evaluate(0).nodes[plot].geometry.path;  // held: the scene is a temporary
    EXPECT_TRUE(path->complete) << c.name;
    const double tolerance = 8 * 0x1p-16;
    EXPECT_LE(stray(*path, [&](double u) { return std::array{u, c.f(u)}; }, [](double x) { return x; }), tolerance)
        << c.name;
    ir::Diagnostics d;
    EXPECT_TRUE(e->snapshot(0, {1}, d)) << c.name << ": " << messages(d);
  }
}

TEST(SceneEvaluation, TheMeanValueBoundDoesNotUnderflow) {
  // (1e-200 t, sin(128 pi 1e-200 t)) on [0, 1e200]: a sine of amplitude 1 over
  // x in [0, 1], whose derivatives are of order 1e-200; their product must not round
  // to zero and certify a flat line.
  Package s;
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t * 1e-200, sin(t * 1e-200 * (128 * std::numbers::pi)), 0, 1e200);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto path = e->evaluate(0).nodes[plot].geometry.path;  // held: the scene is a temporary
  double hi = 0;
  for (std::size_t k = 1; k < path->points.size(); k += 2) hi = std::max(hi, path->points[k]);
  EXPECT_GT(hi, 0.999);
  EXPECT_TRUE(path->complete);
}

TEST(SceneEvaluation, ADescendingCurveIsDrawnInItsDirection) {
  // t from 1 down to -1, through a break at 0: the same pieces as ascending, in
  // reverse, each from its higher end.
  auto path = [](double t0, double t1) {
    Package s;
    const E t = s.b.param(0);
    const auto plot = s.curve(0, t, 1.0 / t, t0, t1);
    auto b = build(s);
    auto e = evaluator(*b);
    return *e->evaluate(0).nodes[plot].geometry.path;
  };
  const EvaluatedPath down = path(1, -1), up = path(-1, 1);
  ASSERT_FALSE(down.verbs.empty());
  EXPECT_EQ(down.points.front(), 1.0);
  EXPECT_EQ(down.points[down.points.size() - 2], -1.0);
  EXPECT_EQ(std::count(down.verbs.begin(), down.verbs.end(), std::uint8_t(V::MoveTo)), 2);
  EXPECT_EQ(down.verbs.size(), up.verbs.size());
}

/// The path a curve under a group scaled by `scale` evaluates to at time 0.
template <class Make>
std::shared_ptr<const EvaluatedPath> scaled_curve(Make make, double t0, double t1, double scale) {
  Package s;
  const E t = s.b.param(0);
  const auto group = s.group();
  if (scale != 1) s.base(group, P::Scale, constant({scale, scale, 1}));
  const auto [x, y] = make(t);
  const auto plot = s.curve(group, x, y, t0, t1);
  auto b = build(s);
  EXPECT_TRUE(b);
  if (!b) return nullptr;
  auto e = evaluator(*b);
  EXPECT_TRUE(e);
  if (!e) return nullptr;
  return e->evaluate(0).nodes[plot].geometry.path;
}

TEST(SceneEvaluation, APoleUnderZoomResolvesWithinTheTolerance) {
  // Beside a pole only the monotone box certifies, on a segment no wider than the
  // tolerance; a zoom shrinks the tolerance in local units, so the bisection goes as
  // deep as that needs. tan t, 1/t and t tan t, each at four zooms (a scale on a
  // parent group): complete, every vertex on the curve, and the curve within the
  // local tolerance of its path. The last is measured on what the curve clip leaves of it, in the
  // box of 2^7 frames each way about the view's centre: beside a pole the
  // path reaches |y| ~ 1e9, where neighbouring doubles are farther apart than the
  // tolerance at a zoom of 1000 (1.2e-7 local units), so `stray`'s own probes cannot
  // resolve the bound there.
  struct Case {
    const char* name;
    double t0, t1;
    E (*y)(E);
    double (*f)(double);
  };
  const Case cases[] = {
      {"tan", -3, 3, [](E t) { return tan(t); }, [](double u) { return std::tan(u); }},
      {"1/t", -3, 3, [](E t) { return 1.0 / t; }, [](double u) { return 1.0 / u; }},
      {"t tan t", -7, 7, [](E t) { return t * tan(t); }, [](double u) { return u * std::tan(u); }},
  };
  for (const Case& c : cases)
    for (double scale : {1.0, 4.0, 16.0, 1000.0}) {
      const auto path = scaled_curve([&](E t) { return std::pair{t, c.y(t)}; }, c.t0, c.t1, scale);
      ASSERT_TRUE(path);
      EXPECT_TRUE(path->complete) << c.name << " x" << scale;
      const double hx = 128 * (8.0 * 16 / 9) / scale, hy = 128 * 8 / scale;
      const EvaluatedPath whole = in_chords(*path);
      for (std::size_t k = 0; k < whole.verbs.size(); ++k)
        EXPECT_EQ(whole.points[2 * k + 1], c.f(whole.points[2 * k])) << c.name << " x" << scale;
      const double tolerance = 8 * 0x1p-16 / scale;
      Bounds all{{-1e300, -1e300, 0}, {1e300, 1e300, 0}};
      const Mat4 identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
      const EvaluatedPath drawn = *clip_curve(path, all, identity, {hx, hy});
      EXPECT_GT(drawn.verbs.size(), 20u) << c.name << " x" << scale;
      // Up to a quarter from the box's edge, at which the clip draws what crosses it as chords.
      const auto inside = [&](double u) { return std::abs(u) < 0.7 * hx && std::abs(c.f(u)) < 0.7 * hy ? c.f(u) : std::nan(""); };
      EXPECT_LE(stray(drawn, [&](double u) { return std::array{u, inside(u)}; }, [](double x) { return x; }), tolerance)
          << c.name << " x" << scale;
    }
}

TEST(SceneEvaluation, ACurveThatExhaustsTheBudgetIsTheSameEachTime) {
  // sin(2^20 pi t) on [0, 1] needs some 10^8 segments; the budget of 2^17 visits a
  // piece stops it, unresolved, after the same visits each time: two evaluators give
  // the same bytes. The polyline holds the piece's first point and two for each segment
  // left at the end: its 64, and one more for each bisection, which is a visit, so at
  // most twice the budget plus 129.
  auto sampled = [] {
    return scaled_curve([](E t) { return std::pair{t, sin(t * std::ldexp(std::numbers::pi, 20))}; }, 0, 1, 1);
  };
  const auto first = sampled(), second = sampled();
  ASSERT_TRUE(first && second);
  EXPECT_FALSE(first->complete);
  EXPECT_EQ(first->verbs, second->verbs);
  EXPECT_EQ(first->points, second->points);
  EXPECT_LE(first->verbs.size(), (1u << 18) + 129u);
}

TEST(SceneEvaluation, AToleranceBelowTheParameterSpacingStillEnds) {
  // A parabola under a scale of 2^100: the local tolerance (2^-113) is below what a
  // chord between neighbouring doubles near 1 can be certified to, so the bisection
  // meets a segment with no double between its ends and stops there. The sampling
  // ends, unresolved, within the budget.
  const auto path = scaled_curve([](E t) { return std::pair{t, t * t}; }, 1, 2, 0x1p100);
  ASSERT_TRUE(path);
  EXPECT_FALSE(path->complete);
  EXPECT_LE(path->verbs.size(), (1u << 18) + 129u);
}

TEST(SceneEvaluation, ACurveBeyondTheSamplingLimitsIsDrawnAndNamed) {
  // A curve is sampled at evaluation (its tolerance comes from its world transform),
  // so the snapshot of a frame that draws it names it, whether or not it moves
  // (loose_curves_test.cpp has the rest).
  auto said = [](auto make) {
    Package s;
    const E t = s.b.param(0);
    const auto [x, y] = make(s, t);
    s.curve(0, x, y, 0, 1);
    auto b = build(s);
    if (!b) return std::string("no build");
    ir::Diagnostics d;
    auto e = SceneEvaluator::create(*b->container, d);
    EXPECT_TRUE(e) << messages(d);
    if (!e) return messages(d);
    EXPECT_FALSE(e->evaluate(0).nodes[1].geometry.path->complete);
    EXPECT_TRUE(e->snapshot(0, {1}, d));
    return messages(d);
  };
  // An oscillation too fine for the budget of segment visits (2^19 periods: the
  // probes of the first ten bisections, the multiples of 2^-16, all meet a zero).
  const double f = std::ldexp(std::numbers::pi, 20);
  const std::string fast = said([f](Package&, E t) { return std::pair{t, sin(t * f)}; });
  EXPECT_EQ(fast.find("PLOT_APPROXIMATE"), 0u) << fast;
  // The same, moving with time.
  const std::string moving =
      said([f](Package& s, E t) { return std::pair{t, sin(t * f + s.b.time() * 0.0)}; });
  EXPECT_EQ(moving.find("PLOT_APPROXIMATE"), 0u) << moving;
  // More jumps than the break search's budget resolves.
  const std::string stairs = said([](Package&, E t) { return std::pair{t, floor(t * 1e5) - floor(t * 5e4) * 2.0}; });
  EXPECT_EQ(stairs.find("PLOT_APPROXIMATE"), 0u) << stairs;
  // Nothing of it to draw.
  const std::string none = said([](Package&, E t) { return std::pair{t, no_finite_point(t)}; });
  EXPECT_EQ(none.find("PLOT_EMPTY"), 0u) << none;
}

TEST(FrameSnapshot, OnlyGeometryADrawUsesMustBeDrawable) {
  // A curve with more dashes than a path may have at a time no draw reads it: a zero-opacity overlay
  // curve, and a card's curve at every step of the frame but not at its start (a card's content is read
  // at the shutter's opening). Both frames snapshot; the same card curve at the frame's start does not.
  auto snap = [&](bool on_card, double from) {
    Package s;
    s.camera();
    const E t = s.b.param(0);
    // 2^21 units long from `from` (0 the frame's start, 1 its first step, at 1/240 s) on, a unit before it: in dashes of a unit.
    const E on = floor(s.b.time() * 240.0 + 0.5) - (from - 1.0);
    const E far = select(lt(s.b.constant(0.5), on), t * 0x1p21, t);
    const auto parent = on_card ? s.group(0, S::Embedding::PlanarInWorld) : 0u;
    const auto c = s.curve(parent, t, far, 0, 1);
    s.pkg->composition->nodes[c]->kind.AsPath2D()->dash = std::make_unique<S::DashT>();
    s.pkg->composition->nodes[c]->kind.AsPath2D()->dash->pattern = {0.5, 0.5};
    if (!on_card) s.base(c, P::Opacity, constant({0}));
    auto b = build(s);
    auto e = evaluator(*b);
    ir::Diagnostics d;
    return e->snapshot(0, {2}, d).has_value();
  };
  EXPECT_TRUE(snap(false, 0));  // too many at both steps, but drawn at neither
  EXPECT_TRUE(snap(true, 1));   // too many at both steps, read at the frame's start
  EXPECT_FALSE(snap(true, 0));  // too many at the frame's start, drawn
}

/// Overlay draw `d` of step `k`: what it draws by.
const S::Draw2D& overlay_draw(const std::vector<std::uint8_t>& bytes, std::uint32_t k, std::uint32_t d) {
  const auto* steps = root(bytes).overlay()->steps();
  return *steps->Get(std::min(k, steps->size() - 1))->draws()->Get(d);
}

TEST(FrameSnapshot, WhatChangesAtAFramesStartIsSeenByAllItsStepsAndNoOther) {
  // A clip one frame long, frame 3 alone: a square at x = 5 while it runs, held, else at 0. And a camera that jumps as
  // frame 5 starts: no step of frame 5 is the camera of before, no step of frame 4 the one after.
  Package s;
  const auto from = [&](std::int64_t frame, std::uint32_t iv) { return s.seq({s.frames(frame), iv}); };
  const auto blip = s.frames(1);
  const auto cut = s.elastic(0);
  const auto n = s.path(0, unit_square());
  s.base(n, P::FillOpacity, constant({1}));
  s.expr_clip(n, P::Translation, blip, {s.b.constant(5).id, s.b.constant(0).id, s.b.constant(0).id});
  s.pkg->composition->tracks.back()->clips.back()->release = true;
  const auto cam = s.camera();
  s.tween(cam, P::Translation, cut, constant({0, 0, 9}), constant({4, 0, 9}));
  s.mesh(0);
  s.t().root = s.par({from(3, blip), from(5, cut), s.frames(8)});
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (std::int64_t f = 0; f < 8; ++f) {
    const auto bytes = snapshot_of(*e, f, 8);
    ASSERT_EQ(root(bytes).overlay()->steps()->size(), 1u) << f;
    EXPECT_EQ(overlay_draw(bytes, 0, 0).transform()->m()->Get(4), f == 3 ? 5.0f : 0.0f) << f;
    ASSERT_EQ(root(bytes).view()->steps()->size(), 1u) << f;
    // The camera is the origin, so the still mesh shows where it stands.
    EXPECT_EQ(root(bytes).tier1()->draws()->Get(0)->model()->Get(0)->m()->Get(12), f < 5 ? 0.0f : -4.0f) << f;
  }
}

TEST(FrameSnapshot, WhatIsSampledIsReadAtEachStepsInstant) {
  // A spring, an updater's samples (mixed between frames), a held step clip whose steps follow another node, and one that
  // follows it live: each step of a frame draws what evaluate gives at its instant, and the held one one value a frame.
  Package s;
  const auto lead = s.path(0, unit_square()), sprung = s.path(0, unit_square()), slid = s.path(0, unit_square()),
             held = s.path(0, unit_square());
  for (const auto n : {lead, sprung, slid, held}) s.base(n, P::StrokeWidth, constant({0.05}));
  const auto iv = s.frames(6);
  s.t().root = s.par({iv, s.frames(8)});
  s.tween(lead, P::Translation, iv, constant({0, 0, 0}), constant({3, 0, 0}));
  s.spring(sprung, P::Translation, iv, constant({2, 1, 0}), 120, 8);
  auto r = std::make_unique<S::ReadT>();
  r->node = lead;
  r->channel = S::ReadChannel::Property;
  r->property = P::Translation;
  s.pkg->composition->reads.push_back(std::move(r));
  const E x = s.b.read(0);
  s.step(slid, P::Translation, iv, {(s.b.param(1) + 0.25).id, x.id, s.b.constant(0).id});
  s.step(held, P::Translation, iv, {(s.b.param(1) + 0.5).id, x.id, s.b.constant(0).id});
  s.pkg->composition->tracks.back()->clips.back()->content.AsStepClip()->sample_mode = S::SampleMode::Hold;
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const std::uint32_t nodes[] = {lead, sprung, slid, held};
  for (std::int64_t f = 0; f < 8; ++f)
    for (const Shutter& shutter : {Shutter{8, 180}, Shutter{8, 360}}) {
      ir::Diagnostics d;
      const auto bytes = e->snapshot(f, shutter, d);
      ASSERT_TRUE(bytes) << messages(d);
      const auto times = e->step_times(f, shutter);
      const EvaluatedScene opening = e->evaluate(e->grid().frame_start(f));
      for (std::uint32_t k = 0; k < 8; ++k) {
        const EvaluatedScene now = e->evaluate(times[k]);
        for (std::uint32_t j = 0; j < 4; ++j)
          for (int axis = 0; axis < 2; ++axis)
            EXPECT_EQ(overlay_draw(*bytes, k, j).transform()->m()->Get(std::uint32_t(4 + axis)), float(now.nodes[nodes[j]].world[std::size_t(12 + axis)]))
                << "frame " << f << " step " << k << " node " << j;
        EXPECT_EQ(now.nodes[held].world, opening.nodes[held].world) << "frame " << f << " step " << k;
      }
    }
}

TEST(FrameSnapshot, WhatAFrameHasOnceIsTheOpeningsUnderAnyShutter) {
  // From frame 2 on a surface fades in from nothing and changes its colour, a card shows, and a square on another card goes
  // across it. A frame of eight steps has the draws, materials and cards of the frame's start, as one of one step has: at
  // frame 2 the surface isn't there yet, though it shows at each of the steps.
  Package s;
  const auto iv = s.frames(4);
  const auto cam = s.camera();
  s.tween(cam, P::Translation, iv, constant({0, 0, 9}), constant({3, 0, 9}));
  const auto fading = s.mesh(0);
  s.base(fading, P::Opacity, constant({0}));
  s.tween(fading, P::Opacity, iv, constant({0}), constant({1}));
  s.tween(fading, P::BaseColor, iv, constant({0, 0, 0}), constant({1, 0.5, 0.25}));
  const auto card = s.group(0, S::Embedding::PlanarInWorld);
  s.tween(card, P::Translation, iv, constant({0, 0, 0}), constant({0, 2, 0}));
  const auto crossing = s.path(card, unit_square());
  s.base(crossing, P::FillOpacity, constant({1}));
  s.tween(crossing, P::Translation, iv, constant({0, 0, 0}), constant({1, 0, 0}));
  const auto late = s.group(0, S::Embedding::PlanarInWorld);
  s.base(late, P::Visible, expr({select(lt(s.b.constant(2.0 / 60 + 1e-4), s.b.time()), s.b.constant(1), s.b.constant(0)).id}));
  s.base(s.path(late, unit_square()), P::FillOpacity, constant({1}));
  s.t().root = s.par({s.seq({s.frames(2), iv}), s.frames(8)});
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (std::int64_t f = 0; f < 8; ++f) {
    const auto one = snapshot_of(*e, f, 1), eight = snapshot_of(*e, f, 8);
    const auto &x = *root(one).tier1(), &y = *root(eight).tier1();
    ASSERT_EQ(count(x.draws()), f > 2 ? 1u : 0u) << f;
    ASSERT_EQ(count(y.draws()), count(x.draws())) << f;
    ASSERT_EQ(count(x.cards()), f > 2 ? 2u : 1u) << f;
    ASSERT_EQ(count(y.cards()), count(x.cards())) << f;
    if (count(x.draws())) {
      const auto &m = *x.draws()->Get(0)->material()->base_color(), &w = *y.draws()->Get(0)->material()->base_color();
      EXPECT_EQ(std::memcmp(&m, &w, sizeof m), 0) << f;
    }
    for (std::uint32_t c = 0; c < count(x.cards()); ++c) {
      const auto &p = *x.cards()->Get(c)->draws(), &q = *y.cards()->Get(c)->draws();
      ASSERT_EQ(p.size(), q.size()) << f;
      EXPECT_EQ(std::memcmp(p.Get(0)->transform(), q.Get(0)->transform(), sizeof(S::Affine2f)), 0) << f;
    }
    const bool moves = f >= 2 && f < 6;
    EXPECT_EQ(y.cards()->Get(0)->plane()->size(), moves ? 8u : 1u) << f;
  }
}

TEST(SceneEvaluation, AnUnboundedSurfaceHasInfiniteBoundsNotNone) {
  // (u, 1/(u - 1/2), v) over u in [0, 1] has a pole: y is unbounded. The bounds keep
  // the finite axes finite and the unbounded one infinite, under the identity, a
  // half turn about Z, and a scale that flattens y (an infinite extent times a zero
  // weight is no extent); none is empty.
  Package s;
  s.camera();
  const E u = s.b.param(0), v = s.b.param(1);
  const auto flat = s.surface(0, u, 1.0 / (u - 0.5), v);
  const auto turn = s.group();
  s.base(turn, P::Rotation, constant({0, 0, 1, 0}));
  s.base(turn, P::Translation, constant({0, 0, 3}));
  const auto turned = s.surface(turn, u, 1.0 / (u - 0.5), v);
  const auto squash = s.group();
  s.base(squash, P::Scale, constant({2, 0, 1}));
  const auto squashed = s.surface(squash, u, 1.0 / (u - 0.5), v);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(0);
  const double inf = std::numeric_limits<double>::infinity();
  auto expect = [&](std::uint32_t n, std::array<double, 6> want) {
    const Bounds& x = sc.nodes[n].bounds;
    ASSERT_FALSE(x.empty()) << n;
    for (int j = 0; j < 3; ++j) {
      EXPECT_EQ(x.min[j], want[2 * j]) << n << " axis " << j;
      EXPECT_EQ(x.max[j], want[2 * j + 1]) << n << " axis " << j;
    }
  };
  expect(flat, {0, 1, -inf, inf, 0, 2});
  expect(turned, {-1, 0, -inf, inf, 3, 5});
  expect(squashed, {0, 2, 0, 0, 0, 2});
}

TEST(SceneEvaluation, AKernelIsTheSurfacesSubgraphByHash) {
  Package s;
  s.camera();
  S::NodeKindUnion tracker;
  tracker.Set(S::TrackerT{});
  auto r = std::make_unique<S::ReadT>();
  r->node = s.add(std::move(tracker), 0, "Tracker");
  r->channel = S::ReadChannel::Property;
  r->property = P::Value;
  s.base(r->node, P::Value, constant({0.25, 0}));
  s.pkg->composition->reads.push_back(std::move(r));
  const E lift = s.b.read(0);
  const E u = s.b.param(0), v = s.b.param(1);
  s.b.constant(42);  // a node no surface reads
  const auto surf = s.surface(0, u * 2.0, v + lift, sin(u * v + s.b.time()), 5);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 7);
  const auto* k = root(bytes).tier1()->draws()->Get(0)->geometry_as_KernelGeometry();
  ASSERT_NE(k, nullptr);
  EXPECT_EQ(k->u_samples(), 5u);
  EXPECT_EQ(k->domain()->w(), 2.0f);
  ir::Hash h;
  std::copy_n(k->kernel()->bytes()->data(), 32, h.bytes.begin());
  EXPECT_EQ(h, e->evaluate(0).nodes[surf].geometry.resource);
  const auto kernel_bytes = e->resource(h);
  ASSERT_TRUE(kernel_bytes);
  EXPECT_EQ(ir::blake3(*kernel_bytes), h);
  flatbuffers::Verifier verifier(kernel_bytes->data(), kernel_bytes->size());
  ASSERT_TRUE(verifier.VerifyBuffer<S::ExprGraph>(nullptr));
  const Graph kernel = from_schema(flatbuffers::GetRoot<S::ExprGraph>(kernel_bytes->data()));
  EXPECT_LT(kernel.nodes.size(), s.b.graph.nodes.size());  // the constant 42 is not in it
  // Leaves in node order (the Read was traced first, then Time), with their values.
  ASSERT_EQ(k->leaf_count(), 2u);
  EXPECT_EQ(k->params()->Get(0), 0.25f);
  EXPECT_EQ(k->params()->Get(1), float(FrameGrid::seconds(e->grid().frame_start(7))));
  // The kernel evaluates as the scene's graph does.
  std::string error;
  const std::uint32_t outputs[3] = {k->outputs()->Get(0), k->outputs()->Get(1), k->outputs()->Get(2)};
  auto program = Program::compile(kernel, outputs, 2, error);
  ASSERT_TRUE(program) << error;
  double xyz[3];
  const double params[2] = {0.5, 1.5}, reads[1] = {0.25};
  program->evaluate(Point{0.3, params, reads}, xyz);
  EXPECT_EQ(xyz[0], 1.0);
  EXPECT_EQ(xyz[1], 1.75);
  EXPECT_EQ(xyz[2], std::sin(0.5 * 1.5 + 0.3));
  EXPECT_FALSE(e->resource(ir::Hash{}));
}

TEST(SceneEvaluation, AKernelIsOneWhateverElseItsSceneHas) {
  // The surface alone, and after one that shares a part of it and has a read of its own.
  const auto kernel = [](bool other) {
    Package s;
    s.camera();
    const auto read = [&](double value) {
      S::NodeKindUnion tracker;
      tracker.Set(S::TrackerT{});
      auto r = std::make_unique<S::ReadT>();
      r->node = s.add(std::move(tracker), 0, "Tracker");
      r->channel = S::ReadChannel::Property;
      r->property = P::Value;
      s.base(r->node, P::Value, constant({value, 0}));
      s.pkg->composition->reads.push_back(std::move(r));
      return s.b.read(std::uint32_t(s.pkg->composition->reads.size()) - 1);
    };
    std::vector<E> aside;
    if (other) aside.push_back(read(0.5));
    const E rise = read(0.25);
    if (other) {
      const E u = s.b.param(0), v = s.b.param(1);
      const E shared = rise * 2.0;
      s.surface(0, u * shared, v * aside[0], s.b.time());
    }
    const E u = s.b.param(0), v = s.b.param(1);
    const E x = u + 1.0, y = v * rise, z = u * v * (rise * 2.0) + s.b.time();
    s.surface(0, x, y, z);
    const auto b = build(s);
    EXPECT_TRUE(b);
    auto e = evaluator(*b);
    EXPECT_TRUE(e);
    const auto bytes = snapshot_of(*e, 7);
    const auto* draws = root(bytes).tier1()->draws();
    const auto* k = draws->Get(draws->size() - 1)->geometry_as_KernelGeometry();
    ir::Hash h;
    std::copy_n(k->kernel()->bytes()->data(), 32, h.bytes.begin());
    return std::tuple(h, std::vector(k->outputs()->begin(), k->outputs()->end()),
                      std::vector(k->params()->begin(), k->params()->end()));
  };
  const auto alone = kernel(false);
  EXPECT_EQ(alone, kernel(true));
  EXPECT_EQ(std::get<2>(alone).front(), 0.25f);  // its own read's value, though the scene's first is the other's
}

TEST(SceneEvaluation, WhatASurfaceIsComputedFromIsItsOwn) {
  Package s;
  s.camera();
  const E time = s.b.time();
  std::uint32_t surfaces[2];
  for (int k : {0, 1}) {  // one function, each with a tracker of its own, and the time before it
    S::NodeKindUnion tracker;
    tracker.Set(S::TrackerT{});
    auto r = std::make_unique<S::ReadT>();
    r->node = s.add(std::move(tracker), 0, "Tracker");
    r->channel = S::ReadChannel::Property;
    r->property = P::Value;
    s.base(r->node, P::Value, constant({0.25 + k, 0}));
    s.pkg->composition->reads.push_back(std::move(r));
    surfaces[k] = s.surface(0, s.b.param(0), s.b.param(1), time + s.b.read(std::uint32_t(k)));
  }
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const std::int64_t at = e->grid().frame_start(7);
  const EvaluatedScene scene = e->evaluate(at);
  EXPECT_EQ(scene.nodes[surfaces[0]].geometry.resource, scene.nodes[surfaces[1]].geometry.resource);
  for (int k : {0, 1})
    EXPECT_EQ(e->surface_inputs(surfaces[k], scene), (std::vector<double>{FrameGrid::seconds(at), 0.25 + k}));
  EXPECT_TRUE(e->surface_inputs(0, scene).empty());
}

// ------------------------------------------------------------------ refusals

std::string refusal(Package& s) {
  auto b = build(s);
  if (!b) return "build failed";
  ir::Diagnostics d;
  auto e = SceneEvaluator::create(*b->container, d);
  EXPECT_FALSE(e);
  return messages(d);
}

TEST(BuildStages, AMalformedGeometryResourceIsRefusedByTheBuild) {
  // MoveTo, LineTo with one point: the build refuses it before writing a package,
  // by the rule evaluation applies (resources.h).
  auto refusal = [](auto add) {
    Package s;
    add(s);
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d));
    return messages(d);
  };
  const std::string path = refusal([](Package& s) { s.path(0, path_data({V::MoveTo, V::LineTo}, {0, 0})); });
  EXPECT_NE(path.find("PACKAGE_INVALID"), std::string::npos) << path;
  EXPECT_NE(path.find("verbs and points that disagree"), std::string::npos) << path;
  const std::string sampled = refusal([](Package& s) { s.sampled(0, 0, 1, 1, {0.5}); });
  EXPECT_NE(sampled.find("fewer than 2 samples"), std::string::npos) << sampled;
  flatbuffers::FlatBufferBuilder curve;
  const std::vector<double> three{0, 1, 0};
  curve.Finish(S::CreateSampledFunctionDirect(curve, 0, 1, 1, &three, false, S::SamplesBetween::Curve));
  EXPECT_NE(sampled_function_problem({curve.GetBufferPointer(), curve.GetSize()}).find("a plot joins them straight"), std::string::npos);
  const std::string mesh = refusal([](Package& s) {
    const auto m = s.mesh(0);
    s.resources[s.pkg->composition->nodes[m]->kind.AsSurface()->source.AsMeshResource()->data->index()] =
        mesh_data({0, 0, 0, 1, 0, 0}, {0, 1, 2});
  });
  EXPECT_NE(mesh.find("index past its vertices"), std::string::npos) << mesh;
}

TEST(BuildStages, AnExpressionPathWhoseVerbsAndPointsDisagreeIsRefusedByTheBuild) {
  // MoveTo, LineTo over the outputs of three points (C3 AD6, expr_path.h): refused
  // before a package is written, in the words evaluation uses.
  Package s;
  const E c = s.b.constant(0);
  s.expr_path(0, path_verbs({V::MoveTo, V::LineTo}), {c, c, c, c, c, c});
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  EXPECT_NE(messages(d).find("PACKAGE_INVALID: ExprPath (node 1): its ExprPath has verbs that consume 2 points"),
            std::string::npos)
      << messages(d);
}

TEST(SceneEvaluation, AHeldStepClipCopiesEachSampleOverItsFrameAndAMixedOneMixes) {
  // C3's redraw floor (package.fbs SampleMode): a square whose x steps on by the frame period each frame.
  // Mixed (the default): sample i at frame i's start, and inside a frame sample i mixed with sample i + 1.
  // Held: sample i, copied, at every instant of frame i, built and loaded as any StepClip.
  for (const S::SampleMode mode : {S::SampleMode::Mix, S::SampleMode::Hold}) {
    SCOPED_TRACE(int(mode));
    Package s;
    const auto a = s.path(0, unit_square());
    const auto iv = s.frames(6);
    s.t().root = iv;
    s.step(a, P::Translation, iv, {(s.b.param(1) + s.b.param(5)).id, s.b.param(2).id, s.b.param(3).id});
    s.pkg->composition->tracks[0]->clips[0]->content.AsStepClip()->sample_mode = mode;
    auto b = build(s);
    ASSERT_TRUE(b);
    auto e = evaluator(*b);
    ASSERT_TRUE(e);
    const double period = double(s.frame) / 705'600'000.0;
    const double v3 = ((0 + period) + period) + period, v4 = v3 + period;
    EXPECT_EQ(e->evaluate(e->grid().frame_start(3)).nodes[a][P::Translation][0], v3);
    for (const std::int64_t in : {s.frame / 2, s.frame - 1}) {
      const double mid = e->evaluate(e->grid().frame_start(3) + in).nodes[a][P::Translation][0];
      if (mode == S::SampleMode::Hold) {
        EXPECT_EQ(mid, v3);
      } else {
        EXPECT_GT(mid, v3);
        EXPECT_LT(mid, v4);
      }
    }
    EXPECT_EQ(e->evaluate(e->grid().frame_start(4)).nodes[a][P::Translation][0], v4);
  }
}

TEST(SceneEvaluation, UnsupportedContentIsNamed) {
  {
    Package s;
    s.path(0, unit_square(), S::FillRule::NonZero, S::Embedding::Curve3D);
    EXPECT_NE(refusal(s).find("EVAL_UNSUPPORTED: Path (node 1): Curve3D"), std::string::npos);
  }
  {
    Package s;
    const auto g = s.group(0, S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
    s.path(g, unit_square());
    EXPECT_NE(refusal(s).find("EVAL_UNSUPPORTED: Path (node 2): scene-referred Screen"), std::string::npos);
  }
  {
    Package s;
    s.mesh(0);
    EXPECT_NE(refusal(s).find("EVAL_UNSUPPORTED: the scene has 3D content"), std::string::npos);
  }
  {
    Package s;
    S::NodeKindUnion k;
    k.Set(S::TextT{});
    s.add(std::move(k), 0, "Text");
    EXPECT_NE(refusal(s).find("PACKAGE_INVALID: Text (node 1): no typeset result"), std::string::npos);
  }
  {
    Package s;
    S::NodeKindUnion k;
    k.Set(S::VolumeFieldT{});
    s.add(std::move(k), 0, "Volume");
    EXPECT_NE(refusal(s).find("reserved for a later phase"), std::string::npos);
  }
  {
    // The wire form is not evaluated.
    Package s;
    const auto wire = s.wire();
    ir::Diagnostics d;
    auto c = ir::parse_container(wire, ir::Verify::Structure, d);
    ASSERT_TRUE(c);
    EXPECT_FALSE(SceneEvaluator::create(*c, d));
    EXPECT_NE(messages(d).find("wire form"), std::string::npos);
  }
  {
    // A package parsed at Verify::Structure is verified in full at creation: a
    // resource changed without its digest is refused, since keys name it by digest.
    Package s;
    s.path(0, unit_square());
    auto b = build(s);
    ASSERT_TRUE(b);
    std::vector<std::uint8_t> file = b->file;
    file[b->container->resources[0].offset + b->container->resources[0].size - 1] ^= 0x01;
    ir::Diagnostics d;
    auto c = ir::parse_container(file, ir::Verify::Structure, d);
    ASSERT_TRUE(c);
    EXPECT_FALSE(SceneEvaluator::create(*c, d));
    EXPECT_NE(messages(d).find("do not match its hash"), std::string::npos) << messages(d);
    // Untouched, the same Structure-level container evaluates.
    ir::Diagnostics ok;
    auto c2 = ir::parse_container(b->file, ir::Verify::Structure, ok);
    ASSERT_TRUE(c2);
    EXPECT_TRUE(SceneEvaluator::create(*c2, ok)) << messages(ok);
  }
  {
    // A frame whose span does not fit in Flicks is refused, not overflowed.
    Package s;
    auto b = build(s);
    auto e = evaluator(*b);
    for (std::int64_t f : {std::numeric_limits<std::int64_t>::max(), std::numeric_limits<std::int64_t>::min()}) {
      ir::Diagnostics d;
      EXPECT_FALSE(e->snapshot(f, {2}, d));
      EXPECT_NE(messages(d).find("outside the Flicks range"), std::string::npos) << messages(d);
    }
  }
  {
    // A snapshot under zero shutter steps is refused, not built.
    Package s;
    auto b = build(s);
    auto e = evaluator(*b);
    ir::Diagnostics d;
    EXPECT_FALSE(e->snapshot(0, {0}, d));
    EXPECT_TRUE(d.contains("SNAPSHOT_INVALID"));
  }
}

TEST(Turn, IsTheSineAndCosineOfTwoSeparateCalls) {
  // A node's turn (properties.h turn_of) is std::sin's and std::cos's of its Angle, each its
  // own call, never a fused sincos, so that scene evaluation, the range evaluator and an
  // expression's sin and cos agree bit for bit. Called through volatile pointers, the
  // references below cannot be fused. 0.247 rad is where Apple's fused sine is one ulp above.
  double (*volatile sine)(double) = [](double x) { return std::sin(x); };
  double (*volatile cosine)(double) = [](double x) { return std::cos(x); };
  std::vector<double> angles = {0.0, -0.0, 0.247, -0.247, std::numbers::pi / 3, 1e-300, 1e6, -12.5};
  std::mt19937_64 rng(20261209);
  std::uniform_real_distribution<double> u(-8 * std::numbers::pi, 8 * std::numbers::pi);
  for (int k = 0; k < 200000; ++k) angles.push_back(u(rng));
  for (const double a : angles) {
    const Turn t = turn_of(a);
    ASSERT_EQ(std::bit_cast<std::uint64_t>(t.sin), std::bit_cast<std::uint64_t>(sine(a))) << "sin at " << a;
    ASSERT_EQ(std::bit_cast<std::uint64_t>(t.cos), std::bit_cast<std::uint64_t>(cosine(a))) << "cos at " << a;
  }
}

// ------------------------------------------------------------------ C3 AD13: a step clip's playback
// The bakes are written by hand (add_bakes) until the bake stage makes them: playback reads
// only the samples.

/// A path whose translation a tween takes to (1, 0, 0) over frames [0, 5), then a StepClip
/// steps over [5, 9) (N = 4), then a from_current tween runs over [9, 12); and its Visible
/// stepped over [2, 6). Samples by hand, the first the current value.
struct Stepped {
  Package s;
  std::uint32_t node = 0;
  std::int64_t F = 0;
  std::vector<double> translation{1, 0, 0, 1.1, -0.3, 2, 0.7, 0.2, 1e-9, 2.0 / 3, -5, 4, 0.25, 0.5, 0.125};
  std::vector<double> visible{1, 0, 1, 1, 0};
  Stepped() {
    F = s.frame;
    const auto a = s.frames(5), b = s.frames(4), c = s.frames(3);
    s.t().root = s.seq({a, b, c});
    const auto pre = s.frames(2), v = s.frames(4);
    s.t().root = s.par({s.t().root, s.seq({pre, v})});
    node = s.path(0, unit_square());
    s.tween(node, P::Translation, a, constant({0, 0, 0}), constant({1, 0, 0}));  // track 0
    std::vector<std::uint32_t> prev;
    for (std::uint32_t j = 0; j < 3; ++j) prev.push_back(s.b.param(1 + j).id);
    s.step(node, P::Translation, b, prev);
    s.tween(node, P::Translation, c, from_current(), constant({0, 0, 0}));
    s.step(node, P::Visible, v, {s.b.param(1).id}, 1);  // track 1
  }
  std::vector<HandBake> bakes() const {
    return {{0, 1, F, 3, translation, {}}, {1, 0, F, 1, visible, {}}};
  }
};

std::uint64_t bits_of(double x) { return std::bit_cast<std::uint64_t>(x); }

TEST(StepClip, AContinuousPropertyIsItsSampleAtAFrameAndLinearBetween) {
  Stepped f;
  auto b = build(f.s, [&](ir::PackageBuild& pb) { add_bakes(pb, f.bakes()); });
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const std::int64_t F = f.F, start = 5 * F;
  auto at = [&](std::int64_t t, int k) { return prop(e->evaluate(t), f.node, P::Translation, k); };
  for (std::int64_t i = 0; i < 4; ++i)  // at a frame: the sample, copied
    for (int k = 0; k < 3; ++k)
      EXPECT_EQ(bits_of(at(start + i * F, k)), bits_of(f.translation[std::size_t(i * 3 + k)])) << i << " " << k;
  for (std::int64_t i = 0; i < 4; ++i)  // between: u = r / F, mixed as a tween mixes
    for (std::int64_t r : {std::int64_t(1), F / 3, F - 1}) {
      double want[3];
      tween_value(P::Translation, std::span(f.translation).subspan(std::size_t(i * 3), 3),
                  std::span(f.translation).subspan(std::size_t((i + 1) * 3), 3), double(r) / double(F), want);
      for (int k = 0; k < 3; ++k)
        EXPECT_EQ(bits_of(at(start + i * F + r, k)), bits_of(want[k])) << i << " " << r << " " << k;
    }
  // Its end value is sample N: the next clip starts from it, at frame 9.
  for (int k = 0; k < 3; ++k) EXPECT_EQ(bits_of(at(9 * F, k)), bits_of(f.translation[std::size_t(12 + k)])) << k;
}

TEST(StepClip, ADiscretePropertyHoldsItsSampleForTheWholeFrame) {
  Stepped f;
  auto b = build(f.s, [&](ir::PackageBuild& pb) { add_bakes(pb, f.bakes()); });
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const std::int64_t F = f.F, start = 2 * F;
  auto at = [&](std::int64_t t) { return prop(e->evaluate(t), f.node, P::Visible); };
  for (std::int64_t i = 0; i < 4; ++i)
    for (std::int64_t r : {std::int64_t(0), std::int64_t(1), F / 2, F - 1})
      EXPECT_EQ(at(start + i * F + r), f.visible[std::size_t(i)]) << i << " " << r;
  for (std::int64_t t : {6 * F, 6 * F + F / 2, 40 * F}) EXPECT_EQ(at(t), f.visible[4]) << t;  // v[N] after
  // Every shutter step of a frame sees the same Visible.
  const SceneEvaluator::Impl& impl = impl_of(*e);
  EXPECT_FALSE(impl.tracks[0].clips[1].holds);  // a continuous step clip moves (D2)
  EXPECT_TRUE(impl.tracks[1].clips[0].holds);   // a discrete one holds within a frame
}

TEST(StepClip, ARotationTakesTheShorterArcAtEveryShutterStep) {
  // Consecutive samples that are opposite-sign forms of nearby rotations: every shutter step
  // between them is the tween's slerp, a unit quaternion near both, never the identity a
  // componentwise mix through zero would give.
  Package s;
  const auto iv = s.frames(2);
  s.t().root = iv;
  const auto n = s.path(0, unit_square());
  s.step(n, P::Rotation, iv, {s.b.param(1).id, s.b.param(2).id, s.b.param(3).id, s.b.param(4).id});
  const double h = std::sqrt(0.5), half = (std::numbers::pi / 2 + 0.04) / 2;
  const std::vector<double> v = {0, 0, h, h, 0, 0, -std::sin(half), -std::cos(half), 0, 0, h, h};
  auto b = build(s, [&](ir::PackageBuild& pb) { add_bakes(pb, {{0, 0, s.frame, 4, v, {}}}); });
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (std::int64_t frame : {0, 1})
    for (std::int64_t t : e->step_times(frame, {8})) {
      const std::int64_t i = t / s.frame, r = t - i * s.frame;
      std::array<double, 4> want{};
      if (r == 0)
        std::copy_n(v.begin() + i * 4, 4, want.begin());
      else
        tween_value(P::Rotation, std::span(v).subspan(std::size_t(i * 4), 4),
                    std::span(v).subspan(std::size_t((i + 1) * 4), 4), double(r) / double(s.frame), want);
      want = unit_quaternion(want);  // evaluation keeps a rotation at unit length, whatever its source
      const EvaluatedScene sc = e->evaluate(t);
      double dot = 0;
      for (int k = 0; k < 4; ++k) {
        EXPECT_EQ(bits_of(prop(sc, n, P::Rotation, k)), bits_of(want[k])) << t << " " << k;
        dot += prop(sc, n, P::Rotation, k) * v[std::size_t(k)];
      }
      EXPECT_GT(std::abs(dot), 0.99) << t;  // near the first sample's rotation, not the identity
    }
}

TEST(StepBake, FramesAreSamples) {
  // At every local = j * F, j = 0..N, the stepped read is the bytes of sample j, and so is
  // the end value (end_value_of) at the clip's length: never a mix at u = 0 or 1, on
  // samples where such a mix differs (1e16 then 1: 1e16 + (1 - 1e16) * 1 is 0; Rotation
  // samples off unit length that change sign, where a slerp normalizes and may negate).
  // Through evaluation a Rotation is the sample at unit length.
  struct Case {
    P property;
    std::uint32_t dims;
    std::vector<double> v;
  };
  const std::vector<Case> cases = {
      {P::Opacity, 1, {0.5, 1e16, 1, -3e-300, 1e16, 1}},
      {P::Value, 2, {1e16, -1e16, 1, 1, 1e16, 0.1, 0.7, 0.1, 0.1, 0.7, 1, 1e16}},
      {P::Rotation, 4, {0, 0, 2, 2, 0, 0, -0.3, -0.5, 0, 0, 3, 0.1, 0, 0, -1e-3, -7, 0, 0, 0.5, 0.5, 0, 0, -2, -2}},
  };
  for (const Case& c : cases) {
    Package s;
    const std::int64_t N = std::int64_t(c.v.size() / c.dims) - 1;
    const auto iv = s.frames(N);
    s.t().root = s.seq({iv, s.frames(2)});
    std::uint32_t n;
    if (c.property == P::Value) {
      S::NodeKindUnion k;
      k.Set(S::TrackerT{});
      n = s.add(std::move(k), 0, "Tracker");
    } else {
      n = s.path(0, unit_square());
    }
    std::vector<std::uint32_t> prev;
    for (std::uint32_t j = 0; j < c.dims; ++j) prev.push_back(s.b.param(1 + j).id);
    s.step(n, c.property, iv, prev);
    auto b = build(s, [&](ir::PackageBuild& pb) { add_bakes(pb, {{0, 0, s.frame, c.dims, c.v, {}}}); });
    ASSERT_TRUE(b);
    auto e = evaluator(*b);
    ASSERT_TRUE(e);
    const SceneEvaluator::Impl& impl = impl_of(*e);
    const TrackEval& tr = impl.tracks[0];
    const ClipEval& ce = tr.clips[0];
    std::vector<double> out(c.dims);
    for (std::int64_t j = 0; j <= N; ++j) {
      sample_step(*ce.baked, c.property, j * s.frame, out);
      std::array<double, 4> want{};
      for (std::uint32_t k = 0; k < c.dims; ++k) {
        want[k] = c.v[std::size_t(j * c.dims + k)];
        EXPECT_EQ(bits_of(out[k]), bits_of(want[k])) << int(c.property) << " sample " << j << " component " << k;
      }
      if (c.property == P::Rotation) want = unit_quaternion(want);  // evaluation keeps a rotation at unit length
      const EvaluatedScene sc = e->evaluate(j * s.frame);
      for (std::uint32_t k = 0; k < c.dims; ++k)
        EXPECT_EQ(bits_of(prop(sc, n, c.property, int(k))), bits_of(want[k]))
            << int(c.property) << " evaluated at frame " << j << " component " << k;
    }
    Vec4 end{};
    end_value_of(tr, ce, Vec4{}, {}, end);
    for (std::uint32_t k = 0; k < c.dims; ++k)
      EXPECT_EQ(bits_of(end[k]), bits_of(c.v[std::size_t(N * c.dims + k)])) << int(c.property) << " end " << k;
  }
}

TEST(StepClip, TheLoaderChecksABakeByItsClipsKind) {
  // D3 and refusal 9: a StepClip's bake has no derivatives, a Spring's has one per value;
  // a StepClip's is one sample per frame, of the property's components, N + 1 of them.
  auto refused = [](const std::vector<HandBake>& rows, bool spring = false) {
    Stepped f;
    if (spring) {
      f.s.spring(f.node, P::Opacity, 0, constant({0.5}), 100, 20);  // track 2
    }
    auto b = build(f.s, [&](ir::PackageBuild& pb) {
      pb.object().baked->tracks.clear();
      add_bakes(pb, rows);
    });
    ir::Diagnostics d;
    EXPECT_TRUE(b);
    if (!b) return std::string("not built");
    auto e = SceneEvaluator::create(*b->container, d);
    EXPECT_FALSE(e);
    return messages(d);
  };
  Stepped f;
  const auto good = f.bakes();
  {
    auto rows = good;
    rows[0].derivatives = rows[0].values;
    const std::string m = refused(rows);
    EXPECT_NE(m.find("a baked track's samples are malformed: track 0 clip 1 is a StepClip, whose samples have no "
                     "derivatives"),
              std::string::npos)
        << m;
  }
  {
    auto rows = good;
    rows.push_back({2, 0, kBakeStepFlicks, 1, {0.5, 0.5}, {}});
    const std::string m = refused(rows, true);
    EXPECT_NE(m.find("a baked track's samples are malformed: track 2 clip 0 is a Spring, whose samples have a "
                     "derivative per value"),
              std::string::npos)
        << m;
  }
  {
    auto rows = good;
    rows.erase(rows.begin());
    const std::string m = refused(rows);
    EXPECT_NE(m.find("clip 1: the StepClip has no bake; the package skipped the bake stage"), std::string::npos) << m;
  }
  {
    auto rows = good;
    rows[0].dims = 1;
    const std::string m = refused(rows);
    EXPECT_NE(m.find("clip 1: its bake's dimensions"), std::string::npos) << m;
  }
  {
    auto rows = good;
    rows[0].values.resize(12);  // N samples, not N + 1
    const std::string m = refused(rows);
    EXPECT_NE(m.find("clip 1: its bake has 4 samples, not one per frame of its 4 and its start (5)"),
              std::string::npos)
        << m;
  }
  {
    auto rows = good;
    rows[1].step = f.F / 2;
    const std::string m = refused(rows);
    EXPECT_NE(m.find("clip 0: its bake's samples are " + std::to_string(f.F / 2) + " Flicks apart, not a frame's " +
                     std::to_string(f.F)),
              std::string::npos)
        << m;
  }
}

}  // namespace
}  // namespace palladion::eval::test
