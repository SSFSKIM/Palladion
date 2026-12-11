// Reads (C3 AD6, reads.h) on packages built through the build's stages: a tracker
// driving another node through a read; both binding times carried through reads; the
// cycle check; world and box reads, an ancestor's layout origin included; keys under
// a whole-frame shift; the nodes a node's state can depend on (NodeReach); reads in
// an ancestor's coordinates (Read.frame); paths whose points are expressions (expr_path.h).
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <numbers>
#include <string_view>
#include <thread>

#include "../src/scene_impl.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/validate.h"
#include "palladion/ir/self_check.h"
#include "palladion/ir/snapshot.h"
#include "hand_glyphs.h"
#include "scene_build.h"
#include "subset_scene.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using C = S::ReadChannel;

/// Adds a read to the package and returns its leaf.
E read(Package& s, std::uint32_t node, C channel, std::uint32_t component, P property = P::Translation,
       bool captured = false) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = channel;
  r->property = property;
  r->component = component;
  r->captured = captured;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}

std::uint32_t tracker(Package& s, std::uint32_t parent = 0) {
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  return s.add(std::move(k), parent, "Tracker");
}

/// The build's diagnostics for a package expected to fail.
ir::Diagnostics refused(Package& s) {
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  return d;
}

std::vector<ir::Hash> keys(const SceneEvaluator& e, std::int64_t from, std::int64_t to) {
  std::vector<ir::Hash> k;
  for (std::int64_t f = from; f < to; ++f) k.push_back(key_of(e, f));
  return k;
}

TEST(Reads, ATrackerDrivesATranslationThroughARead) {
  // ValueTracker(0) tweened to 3 over 30 frames; b.translation = (2 * value, 1, 0).
  Package s;
  const auto t = tracker(s);
  const auto iv = s.frames(30);
  s.t().root = s.seq({s.frames(5), iv, s.frames(5)});
  s.base(t, P::Value, constant({0, 0}));
  s.tween(t, P::Value, iv, from_current(), constant({3, 0}));
  const auto b = s.path(0, unit_square());
  s.base(b, P::Translation, expr({(read(s, t, C::Property, 0, P::Value) * 2.0).id, s.b.constant(1).id,
                                  s.b.constant(0).id}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t f : {0, 5, 12, 20, 35, 39}) {
    const EvaluatedScene sc = e->evaluate(f * s.frame);
    EXPECT_DOUBLE_EQ(sc.nodes[b].world[12], 2 * sc.nodes[t][P::Value][0]) << f;
    EXPECT_DOUBLE_EQ(sc.nodes[b].world[13], 1) << f;
  }
  EXPECT_DOUBLE_EQ(e->evaluate(39 * s.frame).nodes[b].world[12], 6);
  // A tracker draws nothing; b's draw moves with it.
  const auto bytes = snapshot_of(*e, 20);
  const auto& o = *root(bytes).overlay();
  ASSERT_EQ(o.steps()->Get(0)->draws()->size(), 1u);
  EXPECT_NE(key_of(*e, 10), key_of(*e, 20));
}

TEST(Reads, AReadOfALaterNodeIsEvaluatedFirst) {
  // a (node 1) reads b (node 2), which is evaluated in node order after it.
  Package s;
  const auto a = s.group();
  const auto b = s.group();
  s.t().root = s.frames(10);
  s.base(a, P::Opacity, expr({(read(s, b, C::Property, 0, P::Opacity) * 0.5).id}));
  s.base(b, P::Opacity, expr({(s.b.time() * 0.0 + 0.8).id}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  EXPECT_DOUBLE_EQ(e->evaluate(0).nodes[a][P::Opacity][0], 0.4);
}

TEST(Reads, ACycleNamesItsNodes) {
  Package s;
  const auto a = s.group();
  const auto b = s.group();
  const auto c = s.group();
  s.t().root = s.frames(10);
  s.base(a, P::Opacity, expr({read(s, b, C::Property, 0, P::Opacity).id}));
  s.base(b, P::Opacity, expr({read(s, a, C::Property, 0, P::Opacity).id}));
  s.base(c, P::Opacity, expr({read(s, a, C::Property, 0, P::Opacity).id}));  // reads the cycle, is not in it
  const ir::Diagnostics d = refused(s);
  ASSERT_TRUE(d.contains("EXPR_READ_CYCLE")) << messages(d);
  const std::string m = messages(d);
  EXPECT_NE(m.find("(node " + std::to_string(a) + ")"), std::string::npos) << m;
  EXPECT_NE(m.find("(node " + std::to_string(b) + ")"), std::string::npos) << m;
  EXPECT_EQ(m.find("(node " + std::to_string(c) + ")"), std::string::npos) << m;
  // A node reading its own world through its translation is a cycle too.
  Package w;
  const auto n = w.group();
  w.t().root = w.frames(10);
  w.base(n, P::Translation, expr({read(w, n, C::World, 13).id, w.b.constant(0).id, w.b.constant(0).id}));
  EXPECT_TRUE(refused(w).contains("EXPR_READ_CYCLE"));
}

TEST(Reads, PaintThatReadsAChildsPlaceIsNoCycle) {
  // A group's opacity from its child's world x and its points box: neither the
  // child's world nor its points use opacity.
  Package s;
  const auto g = s.group();
  const auto child = s.path(g, unit_square());
  s.base(child, P::Translation, constant({0.25, 0, 0}));
  s.t().root = s.frames(10);
  s.base(g, P::Opacity, expr({(read(s, child, C::World, 12) + read(s, g, C::PointsBox, 3) * 0.0).id}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(0);
  EXPECT_DOUBLE_EQ(sc.nodes[g][P::Opacity][0], 0.25);
  EXPECT_DOUBLE_EQ(sc.nodes[child].opacity, 0.25);  // the child inherits it
}

TEST(Reads, AStrokeScaleThatReadsAChildsPlaceIsTakenBeforeThePaint) {
  // A group's stroke scale from its child's world x: the group's paint waits for the
  // value, which waits for the child's transform, so the child inherits the value.
  Package s;
  const auto g = s.group();
  const auto child = s.path(g, unit_square());
  s.base(child, P::Translation, constant({0.25, 0, 0}));
  s.base(child, P::StrokeWidth, constant({0.5}));
  s.t().root = s.frames(10);
  s.base(g, P::StrokeScale, expr({read(s, child, C::World, 12).id}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(0);
  EXPECT_EQ(sc.nodes[g].stroke_scale, 0.25);
  EXPECT_EQ(sc.nodes[child].stroke_scale, 0.25);
  EXPECT_EQ(stroke_width(sc.nodes[child]), 0.125);
}

TEST(Reads, AStrokeWidthFromItsOwnBoxIsNoCycle) {
  // A path's stroke width from its own points box: its points do not use its width.
  Package s;
  const auto p = s.path(0, unit_square());
  s.t().root = s.frames(10);
  s.base(p, P::StrokeWidth, expr({((read(s, p, C::PointsBox, 3) - read(s, p, C::PointsBox, 0)) * 0.01).id}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  EXPECT_DOUBLE_EQ(e->evaluate(0).nodes[p][P::StrokeWidth][0], 0.02);
}

TEST(Reads, AMalformedReadIsRefusedWithoutExpressions) {
  // An unused read of a node that does not exist, in a package with no expression.
  Package s;
  s.group();
  s.t().root = s.frames(10);
  auto r = std::make_unique<S::ReadT>();
  r->node = 99;
  r->channel = C::PointsBox;
  s.pkg->composition->reads.push_back(std::move(r));
  EXPECT_TRUE(refused(s).contains("PACKAGE_INVALID"));
}

TEST(Reads, BothBindingTimesCarryThroughReads) {
  // A runtime input reaches a flex gap (a baked sink) through two reads.
  Package s;
  const auto t1 = tracker(s), t2 = tracker(s);
  s.t().root = s.frames(10);
  s.base(t1, P::Value, expr({(s.slider("k") * 2.0).id, s.b.constant(0).id}));
  s.base(t2, P::Value, expr({read(s, t1, C::Property, 0, P::Value).id, s.b.constant(0).id}));
  S::FlexContainerT flex;
  S::ExprRefT gap;
  gap.outputs = {read(s, t2, C::Property, 0, P::Value).id};
  flex.gap.Set(std::move(gap));
  S::NodeKindUnion k;
  k.Set(std::move(flex));
  s.add(std::move(k), 0, "Row");
  const ir::Diagnostics d = refused(s);
  EXPECT_TRUE(d.contains("RUNTIME_INPUT_IN_BAKED_SINK")) << messages(d);

  // Time: a read of a tracked property is time-varying though its expression holds no
  // Time leaf, as is a world read under a moving ancestor; a constant read is not.
  Package u;
  const auto mover = u.group();
  const auto iv = u.frames(10);
  u.t().root = iv;
  u.tween(mover, P::Opacity, iv, constant({0}), constant({1}));
  const auto child = u.group(mover);
  const auto still = u.group();
  const E tracked = read(u, mover, C::Property, 0, P::Opacity);
  const E world = read(u, child, C::World, 12);
  const E fixed = read(u, still, C::Property, 0, P::Opacity);
  u.tween(mover, P::Translation, iv, constant({0, 0, 0}), constant({1, 0, 0}));
  u.base(u.group(), P::Opacity, expr({(tracked + world + fixed).id}));
  const S::ScenePackage& pkg = u.pack();
  const Graph g = from_schema(pkg.composition()->expr());
  std::string err;
  const auto plain = validate(g, 1, err);
  ASSERT_FALSE(plain.empty()) << err;
  ir::Diagnostics d2;
  const auto through = facts_through_reads(pkg, g, plain, d2);
  ASSERT_TRUE(through) << messages(d2);
  const auto& facts = *through;
  EXPECT_TRUE(facts[tracked.id].has_time);
  EXPECT_TRUE(facts[world.id].has_time);
  EXPECT_FALSE(facts[fixed.id].has_time);
  EXPECT_FALSE(plain[tracked.id].has_time);
}

TEST(Reads, AWorldOrBoxReadUnderATravelVariesWithTime) {
  // A plain group (no container) holds `sq`, which has a child; a travel places `sq`.
  // Reads of its world, its child's world and the group's points box vary with time;
  // without the travel none does.
  for (const bool travels : {true, false}) {
    Package u;
    const auto g = u.group();
    const auto sq = u.path(g, unit_square());
    const auto child = u.path(sq, unit_square());
    u.t().root = u.frames(10);
    const E world = read(u, sq, C::World, 12);
    const E under = read(u, child, C::World, 12);
    const E box = read(u, g, C::PointsBox, 3);
    u.base(u.group(), P::Opacity, expr({(world + under + box).id}));
    u.pkg->baked = std::make_unique<S::BakedT>();
    if (travels) {
      auto row = std::make_unique<S::LayoutTravelT>();
      row->node = sq;
      row->start = 2;
      row->end = 8;
      row->until = 8;
      row->from = std::make_unique<S::Vec2>(0, 0);
      row->to = std::make_unique<S::Vec2>(1, 0);
      u.pkg->baked->layout_travel.push_back(std::move(row));
    }
    const S::ScenePackage& pkg = u.pack();
    const Graph gr = from_schema(pkg.composition()->expr());
    std::string err;
    const auto plain = validate(gr, 0, err);
    ASSERT_FALSE(plain.empty()) << err;
    ir::Diagnostics d;
    const auto through = facts_through_reads(pkg, gr, plain, d);
    ASSERT_TRUE(through) << messages(d);
    EXPECT_EQ((*through)[world.id].has_time, travels);
    EXPECT_EQ((*through)[under.id].has_time, travels);
    EXPECT_EQ((*through)[box.id].has_time, travels);
  }
}

TEST(Reads, AReadOfANodeThatAvoidsVariesWithTimeWhenARechoiceNamesIt) {
  // A label outside any container states avoid, and holds a child. Before the build bakes its
  // rows, its place changes at each re-choice pose and over its span: reads of its world, of its
  // child's world and of its points box vary with time where a re-choice names it, and a read of
  // what reads it does too. Without one its place is chosen once, and nothing varies.
  for (const bool rechosen : {true, false}) {
    Package u;
    const auto label = u.path(u.group(), unit_square());
    const auto child = u.path(label, unit_square());
    const auto other = u.path(0, unit_square());
    const auto iv = u.frames(10);
    u.t().root = iv;
    auto avoid = std::make_unique<S::AvoidT>();
    avoid->candidates = {S::Vec2(0, 0), S::Vec2(2, 0)};
    avoid->obstacles = {other};
    avoid->clearance = 0.1;
    u.pkg->composition->nodes[label]->avoid = std::move(avoid);
    if (rechosen) {
      auto pose = std::make_unique<S::LayoutPoseT>();
      pose->node = label;
      pose->interval = iv;
      pose->rate = kNone;
      u.pkg->composition->layout_poses.push_back(std::move(pose));
    }
    const E world = read(u, label, C::World, 12);
    const E under = read(u, child, C::World, 12);
    const E box = read(u, label, C::PointsBox, 3);
    const auto follower = u.group();
    u.base(follower, P::Opacity, expr({(world + under + box).id}));
    const E second = read(u, follower, C::Property, 0, P::Opacity);
    u.base(u.group(), P::Opacity, expr({second.id}));
    const E still = read(u, other, C::World, 12);
    u.base(u.group(), P::Opacity, expr({still.id}));
    const S::ScenePackage& pkg = u.pack();
    const Graph gr = from_schema(pkg.composition()->expr());
    std::string err;
    const auto plain = validate(gr, 0, err);
    ASSERT_FALSE(plain.empty()) << err;
    ir::Diagnostics d;
    const auto through = facts_through_reads(pkg, gr, plain, d);
    ASSERT_TRUE(through) << messages(d);
    EXPECT_EQ((*through)[world.id].has_time, rechosen);
    EXPECT_EQ((*through)[under.id].has_time, rechosen);
    EXPECT_EQ((*through)[box.id].has_time, rechosen);
    EXPECT_EQ((*through)[second.id].has_time, rechosen);
    EXPECT_FALSE((*through)[still.id].has_time);
  }
}

TEST(Reads, ANodeThatAvoidsUnderAStillContainerVariesOnlyWhenRechosen) {
  // A label avoids from inside a row that does not move: out of the row's flow and set by no pose,
  // so the row does not place it; its place is chosen once unless a re-choice names it. A sibling
  // in the flow still varies with the row's key poses.
  for (const bool rechosen : {false, true}) {
    Package u;
    S::NodeKindUnion flex;
    flex.Set(S::FlexContainerT{});
    const auto row = u.add(std::move(flex), 0, "Row");
    const auto item = u.path(row, unit_square());
    const auto label = u.path(row, unit_square());
    const auto other = u.path(0, unit_square());
    const auto iv = u.frames(10);
    u.t().root = iv;
    u.pkg->composition->nodes[label]->layout_item = std::make_unique<S::LayoutItemT>();
    u.pkg->composition->nodes[label]->layout_item->in_flow = false;
    auto avoid = std::make_unique<S::AvoidT>();
    avoid->candidates = {S::Vec2(0, 0), S::Vec2(2, 0)};
    avoid->obstacles = {other};
    avoid->clearance = 0.1;
    u.pkg->composition->nodes[label]->avoid = std::move(avoid);
    if (rechosen) {
      auto pose = std::make_unique<S::LayoutPoseT>();
      pose->node = label;
      pose->interval = iv;
      pose->rate = kNone;
      u.pkg->composition->layout_poses.push_back(std::move(pose));
    }
    const E world = read(u, label, C::World, 12);
    const E box = read(u, label, C::PointsBox, 3);
    const E flowing = read(u, item, C::World, 12);
    u.base(u.group(), P::Opacity, expr({(world + box + flowing).id}));
    const S::ScenePackage& pkg = u.pack();
    const Graph gr = from_schema(pkg.composition()->expr());
    std::string err;
    const auto plain = validate(gr, 0, err);
    ASSERT_FALSE(plain.empty()) << err;
    ir::Diagnostics d;
    const auto through = facts_through_reads(pkg, gr, plain, d);
    ASSERT_TRUE(through) << messages(d);
    EXPECT_EQ((*through)[world.id].has_time, rechosen);
    EXPECT_EQ((*through)[box.id].has_time, rechosen);
    EXPECT_TRUE((*through)[flowing.id].has_time);
  }
}

TEST(Reads, WorldAndBoxReadsSeeTheAncestorsLayoutOrigin) {
  // A row at x = 1 holds a square laid out at origin (3, 0); b reads the square's
  // world x, its anchor box and the row's points box.
  Package s;
  S::NodeKindUnion flex;
  flex.Set(S::FlexContainerT{});
  const auto row = s.add(std::move(flex), 0, "Row");
  s.base(row, P::Translation, constant({1, 0, 0}));
  const auto sq = s.path(row, unit_square());
  s.t().root = s.frames(20);
  const auto b = s.group();
  s.base(b, P::Translation, expr({read(s, sq, C::World, 12).id, read(s, sq, C::AnchorBox, 4).id,
                                  read(s, row, C::PointsBox, 3).id}));
  auto built = build(s, [&](ir::PackageBuild& pb) {
    auto box = std::make_unique<S::LayoutBoxT>();
    box->node = sq;
    box->frame = 0;
    box->origin = std::make_unique<S::Vec2>(3, 0);
    box->min = std::make_unique<S::Vec2>(2.5, -0.5);
    box->max = std::make_unique<S::Vec2>(3.5, 0.5);
    pb.object().baked->layout.push_back(std::move(box));
  });
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(0);
  EXPECT_DOUBLE_EQ(sc.nodes[sq].world[12], 4);  // row (1) + the layout origin (3)
  EXPECT_DOUBLE_EQ(sc.nodes[b].world[12], 4);   // the world read
  // unit_square spans -1 .. 1 in local units (scene_build.h): the anchor box's max y
  // is 1, the row's points box's max x is 4 + 1.
  EXPECT_DOUBLE_EQ(sc.nodes[b].world[13], 1);
  EXPECT_DOUBLE_EQ(sc.nodes[b].world[14], 5);
}

TEST(Reads, ReadDependentClipEndsGiveTheSameFramesInAnyOrder) {
  // A clip whose end reads a tracker (computed at first use, ClipMemo), a from_current
  // tween after it and a spring-free chain: snapshots forward, in reverse, from two
  // evaluators and from several threads on one evaluator are the same bytes.
  Package s;
  const auto t = tracker(s);
  const auto a = s.frames(12), b = s.frames(12), c = s.frames(12);
  s.t().root = s.seq({a, b, c});
  s.base(t, P::Value, constant({0, 0}));
  // The tracker moves during b, so the value of b's end differs from what it reads at any
  // frame that first asks for it but the last: a memo of the asking frame's read fails.
  s.tween(t, P::Value, b, from_current(), constant({3, 0}));
  const auto n = s.path(0, unit_square());
  s.tween(n, P::Translation, b, from_current(),
          expr({(read(s, t, C::Property, 0, P::Value) * 2.0).id, s.b.constant(1).id, s.b.constant(0).id}));
  s.tween(n, P::Translation, c, from_current(), constant({0, 0, 0}));
  s.tween(n, P::Opacity, c, expr({(read(s, t, C::Property, 0, P::Value) / 6.0).id}), constant({0}));
  auto built = build(s);
  ASSERT_TRUE(built);
  const std::int64_t frames = 40;
  for (std::uint32_t steps : {1u, 3u}) {
    auto forward = evaluator(*built), backward = evaluator(*built), other = evaluator(*built),
         shared = evaluator(*built);
    ASSERT_TRUE(forward && backward && other && shared);
    std::vector<std::vector<std::uint8_t>> want(frames), back(frames), from_other(frames), threaded(frames);
    for (std::int64_t f = 0; f < frames; ++f) want[std::size_t(f)] = snapshot_of(*forward, f, steps);
    for (std::int64_t f = frames; f-- > 0;) back[std::size_t(f)] = snapshot_of(*backward, f, steps);
    for (std::int64_t f : {30, 5, 20, 39, 0, 13}) from_other[std::size_t(f)] = snapshot_of(*other, f, steps);
    std::vector<std::thread> pool;
    for (int k = 0; k < 4; ++k)
      pool.emplace_back([&, k] {
        for (std::int64_t f = frames - 1 - k; f >= 0; f -= 4) {
          ir::Diagnostics d;
          if (auto bytes = shared->snapshot(f, steps, d)) threaded[std::size_t(f)] = std::move(*bytes);
        }
      });
    for (auto& th : pool) th.join();
    for (std::int64_t f = 0; f < frames; ++f) {
      EXPECT_EQ(back[std::size_t(f)], want[std::size_t(f)]) << f << ", " << steps << " steps";
      EXPECT_EQ(threaded[std::size_t(f)], want[std::size_t(f)]) << f << ", " << steps << " steps";
      if (!from_other[std::size_t(f)].empty()) EXPECT_EQ(from_other[std::size_t(f)], want[std::size_t(f)]) << f;
    }
    // The read end lands: at the end of b the square is at x = 2 * 3.
    EXPECT_DOUBLE_EQ(forward->evaluate(24 * s.frame).nodes[n].world[12], 6);
  }
}

TEST(Reads, ABeatShiftedByWholeFramesKeepsItsKeys) {
  // The tracker's tween and the read move together under a shift of the beat.
  auto make = [](std::int64_t lead) {
    auto s = std::make_unique<Package>();
    const auto t = tracker(*s);
    const auto iv = s->frames(20);
    s->t().root = s->seq({s->frames(lead), iv, s->frames(4)});
    s->base(t, P::Value, constant({0, 0}));
    s->tween(t, P::Value, iv, from_current(), constant({2, 0}));
    const auto b = s->path(0, unit_square());
    s->base(b, P::Translation, expr({read(*s, t, C::Property, 0, P::Value).id, s->b.constant(0).id,
                                     s->b.constant(0).id}));
    return s;
  };
  auto early = make(3), late = make(9);
  auto be = build(*early), bl = build(*late);
  ASSERT_TRUE(be && bl);
  auto ee = evaluator(*be), el = evaluator(*bl);
  ASSERT_TRUE(ee && el);
  const auto a = keys(*ee, 3, 27), b = keys(*el, 9, 33);
  EXPECT_EQ(a, b);
  EXPECT_NE(a.front(), a[10]);
}


// ------------------------------------------------------------------ nodes reached

E captured(Package& s, std::uint32_t node, C channel, std::uint32_t component, P property = P::Translation) {
  return read(s, node, channel, component, property, true);
}

/// A ProgressClip: Param 0 is progress, Params 1.. the current value.
void progress(Package& s, std::uint32_t node, P property, std::uint32_t interval, const std::vector<E>& value) {
  S::ProgressClipT pc;
  pc.value = std::make_unique<S::ExprRefT>();
  for (const E& e : value) pc.value->outputs.push_back(e.id);
  S::ClipContentUnion u;
  u.Set(std::move(pc));
  s.clip(node, property, interval, std::move(u));
}

std::optional<std::vector<std::uint32_t>> reached(Package& s, std::uint32_t node, ir::Diagnostics& d) {
  const auto r = NodeReach::of(s.pack(), d);
  if (!r) return std::nullopt;
  return r->reached(node, d);
}

TEST(NodesReached, AncestorsAndWhatTheirValuesRead) {
  // root 0 > g > m; m reads p's opacity, g reads w's world; w > w1 is not reached
  // (a world read reaches w and its ancestors, not its children); q's subtree is
  // reached through a box read in p; p's opacity reads r live, captured.
  Package s;
  const auto g = s.group(), w = s.group(), p = s.group(), q = s.group(), r = s.group(), lone = s.group();
  const auto m = s.path(g, unit_square());
  const auto w1 = s.group(w);
  const auto q1 = s.path(q, unit_square());
  const auto q2 = s.group(q1);
  s.t().root = s.frames(10);
  s.base(m, P::Opacity, expr({read(s, p, C::Property, 0, P::Opacity).id}));
  s.base(g, P::Translation, expr({read(s, w, C::World, 12).id, s.b.constant(0).id, s.b.constant(0).id}));
  const E box = read(s, q, C::PointsBox, 3);
  s.tween(p, P::Opacity, s.frames(5), constant({0}), expr({box.id}));
  s.base(p, P::Scale, expr({read(s, r, C::Property, 0, P::Opacity, true).id, s.b.constant(1).id,
                            s.b.constant(1).id}));
  ir::Diagnostics d;
  const auto out = reached(s, m, d);
  ASSERT_TRUE(out) << messages(d);
  std::vector<std::uint32_t> expect{0, g, w, p, q, r, q1, q2};
  std::sort(expect.begin(), expect.end());
  EXPECT_EQ(*out, expect);
  for (std::uint32_t x : {m, w1, lone}) EXPECT_EQ(std::count(out->begin(), out->end(), x), 0) << x;
  // From g: its parent and w only (m is its child, not what it reads).
  const auto from_g = reached(s, g, d);
  ASSERT_TRUE(from_g);
  EXPECT_EQ(*from_g, (std::vector<std::uint32_t>{0, w}));
  // The root reaches nothing.
  EXPECT_EQ(*reached(s, 0, d), std::vector<std::uint32_t>{});
}

TEST(NodesReached, AChainIsFollowedAndALoopOfCapturesEnds) {
  // a reads b, b reads c, c captures a (a capture looks only backwards: no cycle),
  // and a reads its own scale.
  Package s;
  const auto a = s.group(), b = s.group(), c = s.group();
  s.t().root = s.frames(10);
  s.base(a, P::Opacity, expr({(read(s, b, C::Property, 0, P::Opacity) * read(s, a, C::Property, 0, P::Scale)).id}));
  s.base(b, P::Opacity, expr({read(s, c, C::Property, 0, P::Opacity).id}));
  progress(s, c, P::Opacity, s.frames(10), {captured(s, a, C::Property, 0, P::Opacity)});
  ir::Diagnostics d;
  EXPECT_EQ(*reached(s, a, d), (std::vector<std::uint32_t>{0, b, c}));
  EXPECT_EQ(*reached(s, c, d), (std::vector<std::uint32_t>{0, a, b}));
  EXPECT_TRUE(d.items().empty()) << messages(d);
}

TEST(NodesReached, ACycleOfLiveReadsIsRefused) {
  Package s;
  const auto a = s.group(), b = s.group(), c = s.group();
  s.t().root = s.frames(10);
  s.base(a, P::Opacity, expr({read(s, b, C::Property, 0, P::Opacity).id}));
  s.base(b, P::Opacity, expr({read(s, a, C::Property, 0, P::Opacity).id}));
  ir::Diagnostics d;
  EXPECT_FALSE(reached(s, c, d));
  EXPECT_TRUE(d.contains("EXPR_READ_CYCLE")) << messages(d);
}

TEST(NodesReached, AMalformedPackageIsInvalid) {
  // An expression reading entry 1 of a table of one; a parent that does not precede
  // its child (out of range). Refused as the build refuses them, never read.
  {
    Package s;
    const auto a = s.group(), b = s.group();
    s.t().root = s.frames(10);
    (void)read(s, b, C::Property, 0, P::Opacity);
    s.base(a, P::Opacity, expr({s.b.read(1).id}));
    ir::Diagnostics d;
    EXPECT_FALSE(NodeReach::of(s.pack(), d));
    EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
  }
  for (bool reads : {false, true}) {
    Package s;
    const auto a = s.group(), b = s.group();
    s.t().root = s.frames(10);
    if (reads) s.base(a, P::Opacity, expr({read(s, b, C::Property, 0, P::Opacity).id}));
    s.pkg->composition->nodes[b]->parent = 7;
    ir::Diagnostics d;
    EXPECT_FALSE(NodeReach::of(s.pack(), d)) << reads;
    EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
  }
}

TEST(NodesReached, WithoutReadsAncestorsOnly) {
  Package s;
  const auto g = s.group();
  const auto m = s.group(g), other = s.group();
  s.t().root = s.frames(10);
  ir::Diagnostics d;
  const auto r = NodeReach::of(s.pack(), d);
  ASSERT_TRUE(r) << messages(d);
  EXPECT_EQ(*r->reached(m, d), (std::vector<std::uint32_t>{0, g}));
  EXPECT_EQ(*r->reached(other, d), std::vector<std::uint32_t>{0});
  EXPECT_EQ(*r->reached(0, d), std::vector<std::uint32_t>{});
  EXPECT_TRUE(d.items().empty()) << messages(d);
}

TEST(NodesReached, ANodePastTheCountIsInvalid) {
  for (bool reads : {false, true}) {
    Package s;
    const auto a = s.group(), b = s.group();
    s.t().root = s.frames(10);
    if (reads) s.base(a, P::Opacity, expr({read(s, b, C::Property, 0, P::Opacity).id}));
    ir::Diagnostics d;
    const auto r = NodeReach::of(s.pack(), d);
    ASSERT_TRUE(r) << messages(d);
    const std::uint32_t count = std::uint32_t(s.pkg->composition->nodes.size());
    EXPECT_FALSE(r->reached(count, d)) << reads;
    EXPECT_FALSE(r->reached(count + 100, d)) << reads;
    EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
    EXPECT_TRUE(r->reached(count - 1, d)) << reads;
  }
}

// ------------------------------------------------------------------ reads in a frame (Read.frame)

/// A read of `node` in the coordinates of `frame`; its index in Composition.reads in `index`.
E framed(Package& s, std::uint32_t node, C channel, std::uint32_t component, std::uint32_t frame,
         std::uint32_t* index = nullptr, bool captured = false) {
  const E leaf = read(s, node, channel, component, P::Translation, captured);
  s.pkg->composition->reads.back()->frame = frame;
  if (index) *index = std::uint32_t(s.pkg->composition->reads.size() - 1);
  return leaf;
}

/// The local transforms of the nodes below `frame` (-1: the world) down to `n`, composed
/// top-down: each below the product above it, as the world transform composes them.
Mat4 product_below(Package& s, const EvaluatedScene& sc, std::uint32_t n, std::int32_t frame) {
  std::vector<std::uint32_t> chain;
  for (std::int32_t m = std::int32_t(n); m >= 0 && m != frame; m = s.pkg->composition->nodes[std::size_t(m)]->parent)
    chain.push_back(std::uint32_t(m));
  if (chain.empty()) return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  Mat4 out = sc.nodes[chain.back()].local;
  for (std::size_t k = chain.size() - 1; k-- > 0;) out = multiply(out, sc.nodes[chain[k]].local);
  return out;
}

/// The nodes of `node`'s subtree in `s`.
std::vector<std::uint32_t> subtree_of(Package& s, std::uint32_t node) {
  std::vector<std::uint32_t> out{node};
  for (std::size_t at = 0; at < out.size(); ++at)
    for (std::uint32_t i = 0; i < s.pkg->composition->nodes.size(); ++i)
      if (s.pkg->composition->nodes[i]->parent == std::int32_t(out[at])) out.push_back(i);
  return out;
}

/// Extends box (min x, y, z, max x, y, z) by local point (x, y, z) through m.
void extend_box(std::array<double, 6>& box, const Mat4& m, double x, double y, double z) {
  for (int j = 0; j < 3; ++j) {
    const double v = m[j] * x + m[4 + j] * y + m[8 + j] * z + m[12 + j];
    box[std::size_t(j)] = std::min(box[std::size_t(j)], v);
    box[std::size_t(j) + 3] = std::max(box[std::size_t(j) + 3], v);
  }
}

/// A group whose opacity reads every leaf (times 0): each read is taken at every step.
void take_all(Package& s, const std::vector<E>& leaves) {
  E sum = s.b.constant(1);
  for (const E& l : leaves) sum = sum + l * 0.0;
  s.base(s.group(), P::Opacity, expr({sum.id}));
}

TEST(ReadFrame, AReadInAFrameIsTheWorldReadThroughTheFramesInverse) {
  // A rotated, unevenly scaled frame under a turned ancestor; below it a laid-out square
  // in a row, and a turned group holding a square, a mesh and a curve. Each world and box
  // read in a frame is the world one carried back through the frame's world inverse; a
  // world element is, bit for bit, the product of the locals below the frame, composed as
  // the world transform composes them (which is that product from the root, bit for bit).
  Package s;
  const auto top = s.group();
  s.base(top, P::Translation, constant({0.5, -0.25, 0}));
  s.base(top, P::Angle, constant({0.3}));
  s.base(top, P::Scale, constant({1.5, 1.5, 1}));
  const auto f = s.group(top);
  s.base(f, P::Translation, constant({1, 2, 0}));
  s.base(f, P::Angle, constant({0.7}));
  s.base(f, P::Scale, constant({2, 0.5, 1}));
  S::NodeKindUnion flex;
  flex.Set(S::FlexContainerT{});
  const auto row = s.add(std::move(flex), f, "Row");
  s.base(row, P::Translation, constant({0.25, 0, 0}));
  const auto sq = s.path(row, unit_square());  // laid out at (3, 0)
  s.base(sq, P::Angle, constant({0.2}));
  const auto inner = s.group(f);
  s.base(inner, P::Translation, constant({-1, 0.5, 0}));
  s.base(inner, P::Angle, constant({-0.4}));
  s.base(inner, P::Scale, constant({0.8, 1.2, 1}));
  const auto p = s.path(inner, unit_square());
  s.base(p, P::Translation, constant({0.3, 0.1, 0}));
  const auto mesh = s.mesh(inner);  // a box's corners stand in for its points
  const E t = s.b.param(0);
  const auto curve = s.curve(inner, t, sin(t * 3.0), 0, 2);
  s.camera();  // the mesh is 3D content
  s.light();
  s.t().root = s.frames(10);
  struct Q {
    std::uint32_t node;
    C channel;
    std::uint32_t frame;
    std::vector<std::uint32_t> reads;
  };
  std::vector<Q> qs = {{sq, C::World, f, {}},          {p, C::World, f, {}},           {p, C::World, inner, {}},
                       {p, C::World, p, {}},           {sq, C::World, row, {}},        {f, C::AnchorBox, f, {}},
                       {f, C::PointsBox, f, {}},       {inner, C::PointsBox, inner, {}}, {inner, C::AnchorBox, f, {}},
                       {f, C::PointsBox, top, {}},     {mesh, C::PointsBox, inner, {}}, {sq, C::World, top, {}},
                       {p, C::World, top, {}}};
  std::vector<E> leaves;
  for (Q& q : qs)
    for (std::uint32_t c = 0; c < (q.channel == C::World ? 16u : 6u); ++c) {
      q.reads.push_back(0);
      leaves.push_back(framed(s, q.node, q.channel, c, q.frame, &q.reads.back()));
    }
  take_all(s, leaves);
  auto built = build(s, [&](ir::PackageBuild& pb) {
    auto box = std::make_unique<S::LayoutBoxT>();
    box->node = sq;
    box->frame = 0;
    box->origin = std::make_unique<S::Vec2>(3, 0);
    box->min = std::make_unique<S::Vec2>(2, -1);
    box->max = std::make_unique<S::Vec2>(4, 1);
    pb.object().baked->layout.push_back(std::move(box));
  });
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(3 * s.frame);
  EXPECT_EQ(sc.nodes[sq].local[12], 3);  // its layout origin, in its local
  for (std::uint32_t n = 0; n < sc.nodes.size(); ++n) EXPECT_EQ(product_below(s, sc, n, -1), sc.nodes[n].world) << n;
  constexpr double inf = std::numeric_limits<double>::infinity();
  for (const Q& q : qs) {
    const Mat4 back = inverse(sc.nodes[q.frame].world);
    const std::string what = "node " + std::to_string(q.node) + " channel " + std::to_string(int(q.channel)) +
                             " frame " + std::to_string(q.frame);
    if (q.channel == C::World) {
      const Mat4 bits = product_below(s, sc, q.node, std::int32_t(q.frame));
      const Mat4 near = multiply(back, sc.nodes[q.node].world);
      for (std::uint32_t c = 0; c < 16; ++c) {
        ASSERT_TRUE(sc.has_read[q.reads[c]]) << what;
        EXPECT_EQ(sc.reads[q.reads[c]], bits[c]) << what << " element " << c;
        EXPECT_NEAR(sc.reads[q.reads[c]], near[c], 1e-12) << what << " element " << c;
      }
      continue;
    }
    std::array<double, 6> want{inf, inf, inf, -inf, -inf, -inf};
    for (std::uint32_t m : subtree_of(s, q.node)) {
      const Mat4 to = multiply(back, sc.nodes[m].world);
      if (m == sq || m == p) {
        for (auto [x, y] : {std::pair{-1.0, -1.0}, {1.0, -1.0}, {1.0, 1.0}, {-1.0, 1.0}}) extend_box(want, to, x, y, 0);
      } else if (m == curve) {
        const auto& pts = sc.nodes[m].geometry.path->points;
        for (std::size_t k = 0; k + 1 < pts.size(); k += 2) extend_box(want, to, pts[k], pts[k + 1], 0);
      } else if (m == mesh) {  // its local box's corners: [0, 1]^2 at z = 0
        for (auto [x, y] : {std::pair{0.0, 0.0}, {1.0, 0.0}, {0.0, 1.0}, {1.0, 1.0}}) extend_box(want, to, x, y, 0);
      }
    }
    for (std::uint32_t c = 0; c < 6; ++c) EXPECT_NEAR(sc.reads[q.reads[c]], want[c], 1e-12) << what << " component " << c;
  }
}

TEST(ReadFrame, AReadInAMovingFrameHoldsBitForBit) {
  // A view group that pans, zooms and turns (a camera's content group), a group and a
  // square under it, and a curve under a group that only pans. Reads in those groups'
  // coordinates hold bit for bit through the moves, and their binding time is constant;
  // the same reads in the world move. A curve's box in a zooming frame is time-varying:
  // its sampling follows the zoom.
  Package s;
  const auto iv = s.frames(20);
  s.t().root = s.seq({s.frames(5), iv, s.frames(5)});
  const auto view = s.group();
  s.tween(view, P::Translation, iv, constant({0, 0, 0}), constant({3, -1, 0}));
  s.tween(view, P::Scale, iv, constant({1, 1, 1}), constant({2.5, 2.5, 1}));
  s.tween(view, P::Angle, iv, constant({0}), constant({0.6}));
  const auto g = s.group(view);
  s.base(g, P::Translation, constant({1, 0.5, 0}));
  s.base(g, P::Angle, constant({0.25}));
  const auto sq = s.path(g, unit_square());
  s.base(sq, P::Translation, constant({0.5, 0, 0}));
  const auto pan = s.group();
  s.tween(pan, P::Translation, iv, constant({0, 0, 0}), constant({2, 1, 0}));
  const E t = s.b.param(0);
  const auto plot = s.curve(pan, t, sin(t * 3.0), 0, 2);
  const auto zoom = s.group();
  s.tween(zoom, P::Scale, iv, constant({1, 1, 1}), constant({3, 3, 1}));
  const auto plot2 = s.curve(zoom, t, sin(t * 3.0), 0, 2);
  std::vector<std::uint32_t> held;
  std::vector<E> held_leaves, leaves;
  auto hold = [&](std::uint32_t node, C channel, std::uint32_t component, std::uint32_t frame) {
    held.push_back(0);
    held_leaves.push_back(framed(s, node, channel, component, frame, &held.back()));
  };
  for (std::uint32_t c : {0u, 1u, 4u, 12u, 13u}) hold(sq, C::World, c, view);
  for (std::uint32_t c = 0; c < 6; ++c) {
    hold(g, C::AnchorBox, c, view);
    hold(g, C::PointsBox, c, g);
    hold(plot, C::PointsBox, c, pan);
  }
  std::uint32_t moving = 0, zoomed = 0;
  const E world = framed(s, sq, C::World, 12, kWorldFrame, &moving);
  const E plot2_box = framed(s, plot2, C::PointsBox, 3, zoom, &zoomed);
  leaves = held_leaves;
  leaves.push_back(world);
  leaves.push_back(plot2_box);
  take_all(s, leaves);
  // Binding times: what K1.e's static path reads (static_path.cpp, through scene.cpp's ValueSource).
  {
    const S::ScenePackage& pkg = s.pack();
    const Graph gr = from_schema(pkg.composition()->expr());
    std::string err;
    const auto plain = validate(gr, 0, err);
    ASSERT_FALSE(plain.empty()) << err;
    ir::Diagnostics d;
    const auto through = facts_through_reads(pkg, gr, plain, d);
    ASSERT_TRUE(through) << messages(d);
    for (const E& l : held_leaves) EXPECT_FALSE((*through)[l.id].has_time) << l.id;
    EXPECT_TRUE((*through)[world.id].has_time);
    EXPECT_TRUE((*through)[plot2_box.id].has_time);
  }
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene first = e->evaluate(0);
  for (std::int64_t at : {std::int64_t(0), 5 * s.frame, 9 * s.frame + s.frame / 3, 17 * s.frame, 25 * s.frame,
                          29 * s.frame}) {
    const EvaluatedScene sc = e->evaluate(at);
    for (std::uint32_t r : held) {
      ASSERT_TRUE(sc.has_read[r]);
      EXPECT_EQ(std::bit_cast<std::uint64_t>(sc.reads[r]), std::bit_cast<std::uint64_t>(first.reads[r]))
          << "read " << r << " at " << at;
    }
  }
  EXPECT_NE(e->evaluate(25 * s.frame).reads[moving], first.reads[moving]);
}

TEST(ReadFrame, ACapturedReadInAFrameIsTakenAtTheClipsStart) {
  // A view group pans over [0, 30) and a square under it rises; a clip over [10, 20)
  // places a path by a capture of the square's place in the view: its value at 10,
  // held over the clip, with nothing of the pan in it.
  Package s;
  const auto whole = s.frames(30), clip = s.frames(10);
  s.t().root = s.par({whole, s.seq({s.frames(10), clip})});
  const auto view = s.group();
  s.tween(view, P::Translation, whole, constant({0, 0, 0}), constant({6, 0, 0}));
  const auto sq = s.path(view, unit_square());
  s.tween(sq, P::Translation, whole, constant({0.5, 0, 0}), constant({0.5, 3, 0}));
  const auto follower = s.path(0, unit_square());
  progress(s, follower, P::Translation, clip,
           {framed(s, sq, C::World, 12, view, nullptr, true), framed(s, sq, C::World, 13, view, nullptr, true),
            s.b.param(3)});
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene start = e->evaluate(10 * s.frame);
  ASSERT_GT(start.nodes[sq][P::Translation][1], 0.5);
  ASSERT_GT(start.nodes[view].world[12], 1);
  for (std::int64_t f : {10, 13, 19}) {
    const EvaluatedScene sc = e->evaluate(f * s.frame);
    EXPECT_EQ(sc.nodes[follower].world[12], 0.5) << f;  // the square's x in the view, not the pan's
    EXPECT_EQ(sc.nodes[follower].world[13], start.nodes[sq][P::Translation][1]) << f;
  }
}

TEST(ReadFrame, AFrameOnAPropertyReadOrOffTheParentChainIsInvalid) {
  struct Case {
    C channel;
    int frame;  // -1: a sibling of the read node; -2: past the node count; else as is
    std::string says;
  };
  for (const Case& k : {Case{C::Property, 0, "only a World or box read"}, Case{C::World, -1, "or an ancestor of it"},
                        Case{C::AnchorBox, -2, "does not exist"}}) {
    Package s;
    const auto a = s.group();
    const auto n = s.group(a);
    const auto sibling = s.group(a);
    s.t().root = s.frames(10);
    (void)read(s, n, C::Property, 0, P::Opacity);
    const std::uint32_t frame = k.frame == -1 ? sibling : k.frame == -2 ? 99u : std::uint32_t(n);
    std::uint32_t index = 0;
    const E leaf = framed(s, n, k.channel, 0, frame, &index);
    s.pkg->composition->reads.back()->property = k.channel == C::Property ? P::Opacity : P::Translation;
    s.base(s.group(), P::Opacity, expr({leaf.id}));
    const ir::Diagnostics d = refused(s);
    ASSERT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
    const std::string m = messages(d);
    EXPECT_NE(m.find("Composition.reads[" + std::to_string(index) + "]"), std::string::npos) << m;
    EXPECT_NE(m.find("(node " + std::to_string(n) + ")"), std::string::npos) << m;
    EXPECT_NE(m.find(k.frame == -2 ? "node 99" : "(node " + std::to_string(frame) + ")"), std::string::npos) << m;
    EXPECT_NE(m.find(k.says), std::string::npos) << m;
    ir::Diagnostics r;
    EXPECT_FALSE(NodeReach::of(s.pack(), r));
    EXPECT_TRUE(r.contains("PACKAGE_INVALID")) << messages(r);
  }
}

TEST(ReadFrame, AFramesPlaceFromAReadInItIsNoCycle) {
  // A camera's content group following its content: its translation from a world or box
  // read of a child in its own coordinates reads nothing of its own transform. In the
  // world the same read is a cycle; and so it is for a curve's box, whose points follow
  // the group's scale.
  for (C channel : {C::World, C::PointsBox, C::AnchorBox}) {
    for (bool in_frame : {true, false}) {
      Package s;
      s.t().root = s.frames(10);
      // Before the view in node order, a world box read of the child: it still waits for
      // the child's transform, which a box read in the frame unhooks its geometry from.
      const auto watcher = s.group();
      const auto view = s.group();
      s.base(view, P::Scale, constant({2, 2, 1}));
      const auto child = s.path(view, unit_square());
      s.base(child, P::Translation, constant({0.5, 0.25, 0}));
      const std::uint32_t component = channel == C::World ? 12 : 3;
      const E x = framed(s, child, channel, component, in_frame ? view : kWorldFrame);
      s.base(view, P::Translation, expr({(-x).id, s.b.constant(0).id, s.b.constant(0).id}));
      if (in_frame) s.base(watcher, P::Opacity, expr({framed(s, child, C::PointsBox, 3, kWorldFrame).id}));
      if (!in_frame) {
        EXPECT_TRUE(refused(s).contains("EXPR_READ_CYCLE")) << int(channel);
        continue;
      }
      auto built = build(s);
      ASSERT_TRUE(built) << int(channel);
      auto e = evaluator(*built);
      ASSERT_TRUE(e);
      const EvaluatedScene sc = e->evaluate(0);
      EXPECT_EQ(sc.nodes[view].world[12], channel == C::World ? -0.5 : -1.5) << int(channel);
      EXPECT_EQ(sc.nodes[child].world[12], (channel == C::World ? -0.5 : -1.5) + 2 * 0.5) << int(channel);
      EXPECT_EQ(sc.nodes[watcher][P::Opacity][0], sc.nodes[child].world[12] + 2) << int(channel);
      if (channel != C::World) {  // the child's bounds are placed whichever step ran last
        EXPECT_EQ(sc.nodes[child].bounds.min[0], sc.nodes[view].world[12] + 2 * (0.5 - 1)) << int(channel);
        EXPECT_EQ(sc.nodes[child].bounds.max[0], sc.nodes[view].world[12] + 2 * (0.5 + 1)) << int(channel);
      }
    }
  }
  Package s;
  s.t().root = s.frames(10);
  const auto view = s.group();
  const E t = s.b.param(0);
  const auto plot = s.curve(view, t, sin(t * 3.0), 0, 2);
  s.base(view, P::Scale, expr({framed(s, plot, C::PointsBox, 3, view).id, s.b.constant(1).id, s.b.constant(1).id}));
  EXPECT_TRUE(refused(s).contains("EXPR_READ_CYCLE"));
}

/// A WarpClip on `node` over `interval`: (x, y) to (x + progress y, y).
void warp(Package& s, std::uint32_t node, std::uint32_t interval) {
  S::WarpClipT w;
  w.map = std::make_unique<S::ExprRefT>();
  w.map->outputs = {(s.b.param(1) + s.b.param(0) * s.b.param(2)).id, s.b.param(2).id};
  S::ClipContentUnion u;
  u.Set(std::move(w));
  s.clip(node, P::Geometry, interval, std::move(u));
}

TEST(ReadFrame, ReachStopsBelowTheFrame) {
  // root 0 > top > view > g > {sq, plot}; m reads in the view's coordinates. What it
  // reaches stops below the view, but a curve's box brings every ancestor of the curve,
  // and a warp on the screen's every ancestor of the warped node (it captured its world).
  // A read in its own node's frame brings none of the node's ancestors: a world one
  // nothing at all, a box its subtree, without what its node's own place reads.
  for (int which = 0; which < 8; ++which) {
    Package s;
    s.t().root = s.frames(10);
    const auto top = s.group();
    const auto view = s.group(top);
    const auto g = s.group(view);
    const auto sq = s.path(g, unit_square());
    const auto m = s.group();
    std::vector<std::uint32_t> want;
    const E t = s.b.param(0);
    switch (which) {
      case 0:
        s.base(m, P::Opacity, expr({framed(s, sq, C::World, 12, view).id}));
        want = {0, g, sq};
        break;
      case 1:
        s.base(m, P::Opacity, expr({framed(s, g, C::PointsBox, 3, view).id}));
        want = {0, g, sq};
        break;
      case 2: {
        const auto plot = s.curve(g, t, t, 0, 1);
        s.base(m, P::Opacity, expr({framed(s, g, C::PointsBox, 3, view).id}));
        want = {0, top, view, g, sq, plot};
        break;
      }
      case 3:
        s.base(m, P::Opacity, expr({framed(s, sq, C::World, 12, kWorldFrame).id}));
        want = {0, top, view, g, sq};
        break;
      case 4:
        s.base(m, P::Opacity, expr({framed(s, sq, C::World, 12, sq).id}));
        want = {0};
        break;
      case 5:
        s.base(m, P::Opacity, expr({framed(s, g, C::PointsBox, 3, g).id}));
        want = {0, g, sq};
        break;
      case 6: {
        const auto placer = s.group(), painter = s.group();
        s.base(g, P::Translation,
               expr({read(s, placer, C::Property, 0, P::Opacity).id, s.b.constant(0).id, s.b.constant(0).id}));
        s.base(g, P::Opacity, expr({read(s, painter, C::Property, 0, P::Opacity).id}));
        s.base(m, P::Opacity, expr({framed(s, g, C::PointsBox, 3, g).id}));
        want = {0, g, sq, painter};
        break;
      }
      default:
        warp(s, sq, s.t().root);
        s.base(m, P::Opacity, expr({framed(s, g, C::PointsBox, 3, view).id}));
        want = {0, top, view, g, sq};
    }
    std::sort(want.begin(), want.end());
    ir::Diagnostics d;
    const auto out = reached(s, m, d);
    ASSERT_TRUE(out) << messages(d);
    EXPECT_EQ(*out, want) << which;
  }
}

TEST(ReadFrame, ABoxInItsOwnFrameReadsNothingOfItsOwnTransform) {
  // A square placed by its own box in its own coordinates, and a group by its own: R of
  // the frame is the identity, so neither read waits for the transform it drives.
  {
    Package s;
    s.t().root = s.frames(4);
    const auto sq = s.path(0, unit_square());
    s.base(sq, P::Translation, expr({framed(s, sq, C::PointsBox, 3, sq).id, s.b.constant(0).id, s.b.constant(0).id}));
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    EXPECT_EQ(e->evaluate(0).nodes[sq].world[12], 1);
  }
  Package s;
  s.t().root = s.frames(4);
  const auto g = s.group();
  s.base(g, P::Scale, constant({2, 2, 1}));
  const auto sq = s.path(g, unit_square());
  s.base(sq, P::Translation, constant({0.5, 0, 0}));
  s.base(g, P::Translation, expr({framed(s, g, C::AnchorBox, 3, g).id, s.b.constant(0).id, s.b.constant(0).id}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(0);
  EXPECT_EQ(sc.nodes[g].world[12], 1.5);
  EXPECT_EQ(sc.nodes[sq].bounds.max[0], 1.5 + 2 * 1.5);
}

TEST(ReadFrame, AWarpsCapturedPlacementIsInAFramedBoxsBindingTime) {
  // A runtime input moves a group above the view; a square under the view warps on the
  // screen, through the world transform it captures at its start, which the input moves.
  // Its box in the view's coordinates carries the input; a plain square's does not. So
  // does a warped curve's, though a curve's sampling follows only the linear part above
  // the view, which the input does not touch (a plain curve's box does not carry it).
  Package s;
  const auto iv = s.frames(10);
  s.t().root = iv;
  const auto top = s.group();
  s.base(top, P::Translation, expr({s.b.constant(0).id, s.slider("k").id, s.b.constant(0).id}));
  const auto view = s.group(top);
  const auto warped = s.path(view, unit_square());
  warp(s, warped, iv);
  const auto plain = s.path(view, unit_square());
  const E t = s.b.param(0);
  const auto warped_curve = s.curve(view, t, sin(t * 3.0), 0, 2), plain_curve = s.curve(view, t, sin(t * 3.0), 0, 2);
  warp(s, warped_curve, iv);
  const E a = framed(s, warped, C::PointsBox, 3, view), b = framed(s, plain, C::PointsBox, 3, view);
  const E c = framed(s, warped_curve, C::PointsBox, 4, view), pc = framed(s, plain_curve, C::PointsBox, 4, view);
  take_all(s, {a, b, c, pc});
  const S::ScenePackage& pkg = s.pack();
  const Graph gr = from_schema(pkg.composition()->expr());
  std::string err;
  const auto plain_facts = validate(gr, 1, err);
  ASSERT_FALSE(plain_facts.empty()) << err;
  ir::Diagnostics d;
  const auto through = facts_through_reads(pkg, gr, plain_facts, d);
  ASSERT_TRUE(through) << messages(d);
  EXPECT_TRUE((*through)[a.id].has_runtime_input);
  EXPECT_FALSE((*through)[b.id].has_runtime_input);
  EXPECT_TRUE((*through)[c.id].has_runtime_input);
  EXPECT_FALSE((*through)[pc.id].has_runtime_input);
}

TEST(ReadFrame, AnInWorldCardFollowsAWarpedBoxInItsOwnCoordinates) {
  // A card's translation follows the box, in the card's coordinates, of a square on it
  // that warps: the warp captured its placement in the card, below the card's root, so
  // the card's own place is not in it. The warped points equal those of the same scene
  // with the card held still.
  auto make = [](bool follow, std::uint32_t& sq) {
    auto s = std::make_unique<Package>();
    const auto iv = s->frames(10);
    s->t().root = s->seq({s->frames(2), iv, s->frames(2)});
    s->camera();
    s->light();
    const auto card = s->group(0, S::Embedding::PlanarInWorld);
    sq = s->path(card, unit_square());
    s->base(sq, P::Translation, constant({0.5, 0.25, 0}));
    s->base(sq, P::Angle, constant({0.3}));
    warp(*s, sq, iv);
    if (follow)
      s->base(card, P::Translation,
              expr({framed(*s, sq, C::PointsBox, 3, card).id, s->b.constant(0).id, s->b.constant(0).id}));
    return s;
  };
  std::uint32_t sq = 0, still_sq = 0;
  auto s = make(true, sq);
  auto still = make(false, still_sq);
  auto built = build(*s), built_still = build(*still);
  ASSERT_TRUE(built && built_still);
  auto e = evaluator(*built), es = evaluator(*built_still);
  ASSERT_TRUE(e && es);
  for (std::int64_t f : {3, 7, 13}) {
    const EvaluatedScene sc = e->evaluate(f * s->frame), sc_still = es->evaluate(f * s->frame);
    ASSERT_TRUE(sc.nodes[sq].geometry.path && sc_still.nodes[still_sq].geometry.path) << f;
    EXPECT_EQ(sc.nodes[sq].geometry.path->points, sc_still.nodes[still_sq].geometry.path->points) << f;
    double right = -1e300;
    const auto& pts = sc.nodes[sq].geometry.path->points;
    const Mat4& l = sc.nodes[sq].local;
    for (std::size_t k = 0; k + 1 < pts.size(); k += 2) right = std::max(right, l[0] * pts[k] + l[4] * pts[k + 1] + l[12]);
    EXPECT_NEAR(sc.nodes[sq - 1].world[12], right, 1e-12) << f;
  }
}

TEST(ReadFrame, ACurvesBoxInAFrameDoesNotFollowATranslationAbove) {
  // A curve under a scaled view under a group whose translation runs out of range after
  // the first instant. The curve is sampled at the stretch of its linear part, which the
  // translation does not touch, so its points, and its box in the view's coordinates,
  // hold, as its binding time says.
  Package s;
  s.t().root = s.frames(10);
  const auto top = s.group();
  s.base(top, P::Translation, expr({(s.b.time() * 1e308 * 1e308).id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto view = s.group(top);
  s.base(view, P::Scale, constant({64, 64, 1}));
  const E t = s.b.param(0);
  const auto plot = s.curve(view, t, sin(t * 3.0), 0, 2);
  std::vector<std::uint32_t> reads(6);
  std::vector<E> leaves;
  for (std::uint32_t c = 0; c < 6; ++c) leaves.push_back(framed(s, plot, C::PointsBox, c, view, &reads[c]));
  take_all(s, leaves);
  {
    const S::ScenePackage& pkg = s.pack();
    const Graph gr = from_schema(pkg.composition()->expr());
    std::string err;
    const auto plain = validate(gr, 0, err);
    ir::Diagnostics d;
    const auto through = facts_through_reads(pkg, gr, plain, d);
    ASSERT_TRUE(through) << messages(d);
    for (const E& l : leaves) EXPECT_FALSE((*through)[l.id].has_time);
  }
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene first = e->evaluate(0), later = e->evaluate(3 * s.frame);
  ASSERT_FALSE(std::isfinite(later.nodes[plot].world[12]));
  ASSERT_TRUE(first.nodes[plot].geometry.path && later.nodes[plot].geometry.path);
  EXPECT_EQ(later.nodes[plot].geometry.path->points, first.nodes[plot].geometry.path->points);
  for (std::uint32_t r : reads)
    EXPECT_EQ(std::bit_cast<std::uint64_t>(later.reads[r]), std::bit_cast<std::uint64_t>(first.reads[r])) << r;
  expect_subset_as_full("curve-box-in-a-frame", *e);  // run_geometry's stretch of the linear parts (StepScene)
}

TEST(ReadFrame, ACurveUnderNoBoxInAFrameIsSampledAsBeforeUnderATranslationOutOfRange) {
  // The same curve and translation without a read in a frame: its world's linear columns
  // are not finite at the later instant, and its sampling is what it always was there,
  // the unstretched tolerance's (the same curve's points with no transform), not its
  // 64-fold stretch's (as it is at the first instant, where the world is finite).
  Package s;
  s.t().root = s.frames(10);
  const auto top = s.group();
  s.base(top, P::Translation, expr({(s.b.time() * 1e308 * 1e308).id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto view = s.group(top);
  s.base(view, P::Scale, constant({64, 64, 1}));
  const E t = s.b.param(0);
  const auto plot = s.curve(view, t, sin(t * 3.0), 0, 2);
  const auto bare = s.curve(0, t, sin(t * 3.0), 0, 2);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene first = e->evaluate(0), later = e->evaluate(3 * s.frame);
  ASSERT_FALSE(std::isfinite(later.nodes[plot].world[0]));
  ASSERT_TRUE(later.nodes[plot].geometry.path && later.nodes[bare].geometry.path && first.nodes[plot].geometry.path);
  EXPECT_EQ(later.nodes[plot].geometry.path->points, later.nodes[bare].geometry.path->points);
  EXPECT_NE(first.nodes[plot].geometry.path->points, later.nodes[bare].geometry.path->points);
}

TEST(ReadFrame, AReadUnderATravelInAFrameIsTheWorldReadInTheFrame) {
  // A view at (3, -1), scaled by 2, holds g, which travels (0, 0) -> (2, 0) over frames 2
  // to 10, linear, over its own translation (0.5, 0); sq rides on g at (0, 1.5). Read in
  // the view's coordinates, sq's place is g's origin in force plus its own placement, as
  // the world transform composes it: at frames 4, 6 and 8 the travel is a quarter, half
  // and three quarters along (exact in binary64), and the world read is the view's
  // transform of the framed one, bit for bit. Before the travel and after it, the origin
  // is the pose in force (none here: 0).
  Package s;
  const auto view = s.group();
  s.base(view, P::Translation, constant({3, -1, 0}));
  s.base(view, P::Scale, constant({2, 2, 1}));
  const auto g = s.group(view);
  s.base(g, P::Translation, constant({0.5, 0, 0}));
  const auto sq = s.path(g, unit_square());
  s.base(sq, P::Translation, constant({0, 1.5, 0}));
  std::uint32_t rx = 0, ry = 0;
  take_all(s, {framed(s, sq, C::World, 12, view, &rx), framed(s, sq, C::World, 13, view, &ry)});
  s.t().root = s.frames(14);
  auto built = build(s, [&](ir::PackageBuild& pb) {
    auto row = std::make_unique<S::LayoutTravelT>();
    row->node = g;
    row->start = 2;
    row->end = 10;
    row->until = 10;
    row->from = std::make_unique<S::Vec2>(0, 0);
    row->to = std::make_unique<S::Vec2>(2, 0);
    pb.object().baked->layout_travel.push_back(std::move(row));
  });
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (const auto& [f, along] : {std::pair<std::int64_t, double>{0, 0}, {4, 0.5}, {6, 1}, {8, 1.5}, {12, 0}}) {
    const EvaluatedScene sc = e->evaluate(f * s.frame);
    EXPECT_EQ(sc.reads[rx], 0.5 + along) << f;
    EXPECT_EQ(sc.reads[ry], 1.5) << f;
    EXPECT_EQ(sc.nodes[sq].world[12], 3 + 2 * sc.reads[rx]) << f;
    EXPECT_EQ(sc.nodes[sq].world[13], -1 + 2 * sc.reads[ry]) << f;
  }
}

TEST(ReadFrame, CapturesInAFrameAtManyInstantsEachTakeTheirOwn) {
  // Twelve clips, one after another, each capture a rising square's place in a panning
  // view at its start: more instants than the evaluator keeps states for, so scenes are
  // given back and taken again. Each capture is its own instant's.
  Package s;
  std::vector<std::uint32_t> clips;
  for (int k = 0; k < 12; ++k) clips.push_back(s.frames(3));
  const auto whole = s.frames(36);
  s.t().root = s.par({whole, s.seq(clips)});
  const auto view = s.group();
  s.tween(view, P::Translation, whole, constant({0, 0, 0}), constant({6, 0, 0}));
  const auto sq = s.path(view, unit_square());
  s.tween(sq, P::Translation, whole, constant({0.5, 0, 0}), constant({0.5, 3.6, 0}));
  const auto follower = s.path(0, unit_square());
  for (std::uint32_t iv : clips)
    progress(s, follower, P::Translation, iv,
             {s.b.param(1), framed(s, sq, C::World, 13, view, nullptr, true), s.b.param(3)});
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t f = 35; f >= 0; --f) {  // backwards: each clip's capture computed when first asked
    const EvaluatedScene sc = e->evaluate(f * s.frame);
    const double at_start = e->evaluate((f / 3 * 3) * s.frame).nodes[sq][P::Translation][1];
    EXPECT_EQ(sc.nodes[follower].world[13], at_start) << f;
  }
}

TEST(ReadFrame, TheFrameIsInThePackageHashAndItsDrawsKeys) {
  // The same scene with a world read, and with it in either of two frames: three packages,
  // and the follower's draw differs with each.
  std::vector<ir::Hash> packages, frames;
  for (std::uint32_t pick = 0; pick < 3; ++pick) {
    Package s;
    s.t().root = s.frames(10);
    const auto top = s.group();
    s.base(top, P::Translation, constant({1, 0, 0}));
    const auto view = s.group(top);
    s.base(view, P::Translation, constant({0, 2, 0}));
    const auto sq = s.path(view, unit_square());
    s.base(sq, P::Translation, constant({0.5, 0, 0}));
    const auto follower = s.path(0, unit_square());
    const std::uint32_t frame = pick == 0 ? kWorldFrame : pick == 1 ? top : view;
    s.base(follower, P::Translation,
           expr({framed(s, sq, C::World, 12, frame).id, framed(s, sq, C::World, 13, frame).id, s.b.constant(0).id}));
    auto built = build(s);
    ASSERT_TRUE(built);
    packages.push_back(built->container->package_hash);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    frames.push_back(key_of(*e, 0));
  }
  for (std::size_t a = 0; a < 3; ++a)
    for (std::size_t b = a + 1; b < 3; ++b) {
      EXPECT_NE(packages[a], packages[b]) << a << " " << b;
      EXPECT_NE(frames[a], frames[b]) << a << " " << b;
    }
}

/// A slot Glyph under the equation of three hand items whose placements differ in origin and
/// linear part: its alternates are items 1 and 2, and its Choice is `choice`.
std::uint32_t choice_slot(Package& s, HandEquation& h, E choice) {
  h.placements = {{0.5, 0, 0, 0.5, -2, 0}, {0.25, 0.125, -0.375, 0.75, 0, 0.5}, {0.75, 0, 0, 0.375, 2, -0.25}};
  S::GlyphT g;
  g.source_start = 0;
  g.source_end = 1;
  for (std::uint32_t k = 1; k < 3; ++k) g.alternates.emplace_back(k, k + 1, 0, 0xFFFFFFFFu);
  S::NodeKindUnion u;
  u.Set(std::move(g));
  const auto slot = s.add(std::move(u), h.node, "Glyph");
  s.pkg->composition->nodes[slot]->key = "slot";
  s.base(slot, P::FillColor, constant({0.9, 0.8, 0.2}));
  s.base(slot, P::FillOpacity, constant({1}));
  s.base(slot, P::Choice, expr({choice.id}));
  h.glyphs = {slot};
  return slot;
}

TEST(ReadFrame, AChoiceGlyphsPlaceInItsParentsFrameIsItsChosenItems) {
  // A slot Glyph under a turned, scaled equation under a moved group, its Choice stepping
  // through items 0, 1 and 2 (floor(t * 20): choice k over frames 3k to 3k + 2). Its World read
  // in the equation's frame is the world read carried back through the equation's world inverse,
  // and, bit for bit, its local transform (the chosen item's placement in it); in the root's
  // frame it is its world transform, bit for bit, as is a read with no frame. The reader of the
  // framed reads is the first node and reads nothing else, so only those reads' dependencies
  // (each local below the frame, a Glyph's Choice with it) order it after the Choice.
  Package s;
  s.t().root = s.frames(9);
  const auto reader = s.group();
  const auto top = s.group();
  s.base(top, P::Translation, constant({0.5, -0.25, 0}));
  s.base(top, P::Angle, constant({0.3}));
  HandEquation h = three_items(s, false, top);
  s.base(h.node, P::Translation, constant({1, 2, 0}));
  s.base(h.node, P::Angle, constant({0.7}));
  s.base(h.node, P::Scale, constant({2, 0.5, 1}));
  const auto slot = choice_slot(s, h, floor(s.b.time() * 20.0));
  s.base(slot, P::Translation, constant({0.25, -0.5, 0}));
  std::array<std::uint32_t, 16> in_parent{}, in_root{}, in_world{};
  std::vector<E> framed_leaves, world_leaves;
  for (std::uint32_t c = 0; c < 16; ++c) {
    framed_leaves.push_back(framed(s, slot, C::World, c, h.node, &in_parent[c]));
    framed_leaves.push_back(framed(s, slot, C::World, c, 0, &in_root[c]));
    world_leaves.push_back(read(s, slot, C::World, c));
    in_world[c] = std::uint32_t(s.pkg->composition->reads.size() - 1);
  }
  E sum = s.b.constant(1);
  for (const E& l : framed_leaves) sum = sum + l * 0.0;
  s.base(reader, P::Opacity, expr({sum.id}));
  take_all(s, world_leaves);  // a later node: the world reads wait for the transform anyway
  auto built = build_typeset(s, [&](ir::PackageBuild& pb) { h.typeset(pb); });
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  std::vector<Mat4> seen;
  for (std::int64_t f : {1, 4, 7}) {
    SCOPED_TRACE(f);
    const EvaluatedScene sc = e->evaluate(f * s.frame);
    ASSERT_EQ(sc.nodes[slot][P::Choice][0], double(f / 3));
    const Mat4 back = inverse(sc.nodes[h.node].world);
    const Mat4 near = multiply(back, sc.nodes[slot].world);
    Mat4 parent_read{};
    for (std::uint32_t c = 0; c < 16; ++c) {
      ASSERT_TRUE(sc.has_read[in_parent[c]] && sc.has_read[in_root[c]] && sc.has_read[in_world[c]]) << c;
      parent_read[c] = sc.reads[in_parent[c]];
      EXPECT_NEAR(parent_read[c], near[c], 1e-12) << "element " << c;
      EXPECT_EQ(std::bit_cast<std::uint64_t>(parent_read[c]), std::bit_cast<std::uint64_t>(sc.nodes[slot].local[c]))
          << "element " << c;
      EXPECT_EQ(std::bit_cast<std::uint64_t>(sc.reads[in_root[c]]), std::bit_cast<std::uint64_t>(sc.nodes[slot].world[c]))
          << "element " << c;
      EXPECT_EQ(std::bit_cast<std::uint64_t>(sc.reads[in_world[c]]), std::bit_cast<std::uint64_t>(sc.nodes[slot].world[c]))
          << "element " << c;
    }
    for (const Mat4& before : seen) EXPECT_NE(before, parent_read);  // each choice places it apart
    seen.push_back(parent_read);
  }
}

TEST(ReadFrame, AChoiceGlyphsBoxInItsOwnFrameCarriesItsChoicesBindingTime) {
  // A slot whose Choice is a runtime input, read through its points or anchor box in its own
  // coordinates: none of its placement is in the read, but its outline is the chosen item's, so
  // the read carries the runtime input, and a flex gap (a baked sink) reading it is refused.
  for (const C channel : {C::PointsBox, C::AnchorBox}) {
    SCOPED_TRACE(int(channel));
    Package s;
    s.t().root = s.frames(4);
    HandEquation h = three_items(s, false);
    const auto slot = choice_slot(s, h, s.slider("k") * 2.0);
    S::FlexContainerT flex;
    S::ExprRefT gap;
    const E box = framed(s, slot, channel, 3, slot);
    gap.outputs = {box.id};
    flex.gap.Set(std::move(gap));
    S::NodeKindUnion k;
    k.Set(std::move(flex));
    s.add(std::move(k), 0, "Row");
    {
      const S::ScenePackage& pkg = s.pack();
      const Graph gr = from_schema(pkg.composition()->expr());
      std::string err;
      const auto plain = validate(gr, 1, err);
      ASSERT_FALSE(plain.empty()) << err;
      ir::Diagnostics d;
      const auto through = facts_through_reads(pkg, gr, plain, d);
      ASSERT_TRUE(through) << messages(d);
      EXPECT_TRUE((*through)[box.id].has_runtime_input);
    }
    ir::Diagnostics d;
    const std::vector<std::uint8_t> wire = s.wire();
    auto pb = ir::PackageBuild::from_wire(wire, d);
    ASSERT_TRUE(pb) << messages(d);
    EXPECT_FALSE(ir::validate_stage(*pb, d));
    EXPECT_TRUE(d.contains("RUNTIME_INPUT_IN_BAKED_SINK")) << messages(d);
  }
}

// ------------------------------------------------------------------ expression paths

using V = S::PathVerb;

/// A Path2D whose points are expressions: x and y per point, interleaved.
std::uint32_t expr_path(Package& s, std::uint32_t parent, const std::vector<V>& verbs, const std::vector<E>& xy) {
  return s.expr_path(parent, path_verbs(verbs), xy);
}

std::vector<std::uint8_t> verbs_of(const std::vector<V>& verbs) {
  std::vector<std::uint8_t> out;
  for (V v : verbs) out.push_back(std::uint8_t(v));
  return out;
}

/// The tracker-driven path of the tests below: a tracker tweened linearly from 0 to 3
/// over frames [5, 35) of 40, and a path whose cubic and line read it.
struct TrackedPath {
  Package s;
  std::uint32_t t = 0, path = 0;
  std::int64_t start = 0, end = 0;
  static inline const std::vector<V> kVerbs = {V::MoveTo, V::CubicTo, V::LineTo, V::Close};

  TrackedPath() {
    t = tracker(s);
    const auto iv = s.frames(30);
    s.t().root = s.seq({s.frames(5), iv, s.frames(5)});
    s.base(t, P::Value, constant({0, 0}));
    s.tween(t, P::Value, iv, from_current(), constant({3, 0}));
    const E v = read(s, t, C::Property, 0, P::Value);
    const E c = s.b.constant(0), one = s.b.constant(1), two = s.b.constant(2);
    path = expr_path(s, 0, kVerbs, {c, c, v, one, two, v * v, 3.0 - v, v * 0.5, v, -1.0 + c});
    start = 5 * s.frame;
    end = 35 * s.frame;
  }
  /// The tracker's value at `t`, computed here as the tween defines it (tracks.h).
  double value(std::int64_t at) const {
    if (at < start) return 0;
    if (at >= end) return 3;
    return 0 + (3.0 - 0) * (double(at - start) / double(end - start));
  }
  std::vector<double> points(double v) const { return {0, 0, v, 1, 2, v * v, 3.0 - v, v * 0.5, v, -1.0}; }
};

TEST(ExprPaths, ATrackerDrivenPathIsTheSamePathComputedOutsideAtFramesAndBetween) {
  TrackedPath tp;
  auto built = build(tp.s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const std::int64_t frame = tp.s.frame;
  for (std::int64_t f = 0; f < 40; ++f)
    for (std::int64_t at : {f * frame, f * frame + frame / 3, f * frame + (2 * frame) / 3}) {
      const EvaluatedScene sc = e->evaluate(at);
      const NodeGeometry& g = sc.nodes[tp.path].geometry;
      ASSERT_EQ(g.kind, NodeGeometry::Kind::Path) << at;
      ASSERT_TRUE(g.path) << at;
      EXPECT_EQ(g.path->verbs, verbs_of(TrackedPath::kVerbs)) << at;
      const std::vector<double> want = tp.points(tp.value(at));
      ASSERT_EQ(g.path->points.size(), want.size()) << at;
      for (std::size_t k = 0; k < want.size(); ++k) EXPECT_DOUBLE_EQ(g.path->points[k], want[k]) << at << ", " << k;
    }
  // The cubic reaches the snapshot as a cubic, at each of four shutter steps.
  const auto bytes = snapshot_of(*e, 20, 4);
  const auto* steps = root(bytes).overlay()->steps();
  ASSERT_EQ(steps->size(), 4u);  // it moves within the frame
  for (std::uint32_t k = 0; k < 4; ++k) {
    const auto* draw = steps->Get(k)->draws()->Get(0);
    ASSERT_EQ(draw->geometry_type(), S::Geometry2D::InlinePath);
    const auto* in = draw->geometry_as_InlinePath();
    EXPECT_EQ(std::vector<std::uint8_t>(in->verbs()->begin(), in->verbs()->end()), verbs_of(TrackedPath::kVerbs));
    const double v = tp.value(e->step_times(20, 4)[k]);
    EXPECT_EQ(in->points()->Get(1)->x(), float(v));
    EXPECT_EQ(in->points()->Get(2)->y(), float(v * v));
  }
  EXPECT_NE(key_of(*e, 10), key_of(*e, 20));
  EXPECT_EQ(key_of(*e, 36), key_of(*e, 39));  // held after the tween
}

TEST(ExprPaths, APathWhoseLeavesAreConstantIsRealizedOnce) {
  // Constant points, a constant expression and a runtime input: one realization,
  // shared by every instant; a path reading time is realized at each.
  Package s;
  s.t().root = s.frames(20);
  const E k = s.slider("k");
  const E c = s.b.constant(0);
  const auto fixed = expr_path(s, 0, {V::MoveTo, V::LineTo, V::QuadTo},
                               {c, c, s.b.constant(1) * 2.0, c, k + 1.0, k, c + 3.0, c});
  const auto timed = expr_path(s, 0, {V::MoveTo, V::LineTo}, {c, c, s.b.time(), c});
  auto built = build(s);
  ASSERT_TRUE(built);
  const double inputs[1] = {0.5};
  auto e = evaluator(*built, inputs);
  ASSERT_TRUE(e);
  const EvaluatedScene a = e->evaluate(0), b = e->evaluate(7 * s.frame + 11);
  ASSERT_TRUE(a.nodes[fixed].geometry.path);
  EXPECT_EQ(a.nodes[fixed].geometry.path.get(), b.nodes[fixed].geometry.path.get());  // one realization
  EXPECT_EQ(a.nodes[fixed].geometry.path->points, (std::vector<double>{0, 0, 2, 0, 1.5, 0.5, 3, 0}));
  EXPECT_NE(a.nodes[timed].geometry.path.get(), b.nodes[timed].geometry.path.get());
  EXPECT_DOUBLE_EQ(b.nodes[timed].geometry.path->points[2], FrameGrid::seconds(7 * s.frame + 11));
  // Its box is the realization's, carried through its transform.
  EXPECT_EQ(a.nodes[fixed].bounds.min[0], 0);
  EXPECT_EQ(a.nodes[fixed].bounds.max[0], 3);
  EXPECT_EQ(a.nodes[fixed].bounds.max[1], 0.5);
}

TEST(ExprPaths, ARuntimeInputInPointsGivesEachInputSetItsPath) {
  // y = k for the whole path, and x = k + time: two evaluators, two input sets.
  Package s;
  s.t().root = s.frames(20);
  const E k = s.slider("k");
  const E c = s.b.constant(0);
  const auto held = expr_path(s, 0, {V::MoveTo, V::LineTo}, {c, k, c + 1.0, k});
  const auto moving = expr_path(s, 0, {V::MoveTo, V::LineTo}, {c, c, k + s.b.time(), c});
  auto built = build(s);
  ASSERT_TRUE(built);
  const std::int64_t at = 9 * s.frame;
  for (double input : {0.25, 0.75}) {
    const double inputs[1] = {input};
    auto e = evaluator(*built, inputs);
    ASSERT_TRUE(e);
    const EvaluatedScene sc = e->evaluate(at);
    EXPECT_EQ(sc.nodes[held].geometry.path->points, (std::vector<double>{0, input, 1, input}));
    EXPECT_DOUBLE_EQ(sc.nodes[moving].geometry.path->points[2], input + FrameGrid::seconds(at));
  }
  const double lo[1] = {0.25}, hi[1] = {0.75};
  auto a = evaluator(*built, lo), b = evaluator(*built, hi);
  ASSERT_TRUE(a && b);
  EXPECT_NE(key_of(*a, 3), key_of(*b, 3));
}

TEST(ExprPaths, PointsReadOtherNodesLiveIncludingABoxAndWhatACaptureDrives) {
  // A square moves right over frames [0, 20); a tracker u advances by the value a
  // second tracker had when its clip started (a capture) over [20, 40). The path's
  // first point is at the square's points-box right edge and u's value, its second at
  // the square's world y; a group follows the path's anchor box. Each is declared
  // before what it reads (follower, path, then the square and trackers), so an order
  // that follows declaration evaluates every read before its target.
  Package s;
  const auto a = s.frames(20), b = s.frames(20);
  s.t().root = s.seq({a, b});
  const std::uint32_t first = std::uint32_t(s.pkg->composition->nodes.size());
  const std::uint32_t path_at = first + 1, sq_at = first + 2, t1_at = first + 3, u_at = first + 4;
  const auto follower = s.group();
  s.base(follower, P::Translation, expr({read(s, path_at, C::AnchorBox, 0).id, read(s, path_at, C::AnchorBox, 4).id,
                                         s.b.constant(0).id}));
  const auto path = expr_path(s, 0, {V::MoveTo, V::LineTo},
                              {read(s, sq_at, C::PointsBox, 3), read(s, u_at, C::Property, 0, P::Value),
                               s.b.constant(-2), read(s, sq_at, C::World, 13)});
  const auto sq = s.path(0, unit_square());
  const auto t1 = tracker(s), u = tracker(s);
  ASSERT_EQ(follower, first);
  ASSERT_EQ(path, path_at);
  ASSERT_EQ(sq, sq_at);
  ASSERT_EQ(t1, t1_at);
  ASSERT_EQ(u, u_at);
  s.tween(sq, P::Translation, a, constant({0, 0.5, 0}), constant({4, 0.5, 0}));
  s.base(t1, P::Value, constant({0, 0}));
  s.tween(t1, P::Value, a, from_current(), constant({2, 0}));
  s.base(u, P::Value, constant({1, 0}));
  progress(s, u, P::Value, b,
           {s.b.param(1) + s.b.param(0) * captured(s, t1, C::Property, 0, P::Value), s.b.param(2)});
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t f : {0, 7, 19, 20, 29, 39}) {
    const std::int64_t at = f * s.frame;
    const EvaluatedScene sc = e->evaluate(at);
    const double x = f < 20 ? 0 + (4.0 - 0) * (double(at) / double(20 * s.frame)) : 4;
    const double uv = f < 20 ? 1 : 1 + (double(at - 20 * s.frame) / double(20 * s.frame)) * 2;
    const auto& pts = sc.nodes[path].geometry.path->points;
    EXPECT_DOUBLE_EQ(pts[0], x + 1) << f;  // unit_square spans -1 .. 1
    EXPECT_DOUBLE_EQ(pts[1], uv) << f;
    EXPECT_DOUBLE_EQ(pts[2], -2) << f;
    EXPECT_DOUBLE_EQ(pts[3], 0.5) << f;
    EXPECT_DOUBLE_EQ(sc.nodes[follower].world[12], -2) << f;                    // the anchor box's min x
    EXPECT_DOUBLE_EQ(sc.nodes[follower].world[13], std::max(uv, 0.5)) << f;    // and its max y
  }
  // A captured read in the points is refused: a path is no clip, it has no start.
  Package w;
  w.t().root = w.frames(10);
  const auto g = w.group();
  expr_path(w, 0, {V::MoveTo}, {captured(w, g, C::Property, 0, P::Opacity), w.b.constant(0)});
  const ir::Diagnostics d = refused(w);
  EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
  EXPECT_NE(messages(d).find("captured read"), std::string::npos) << messages(d);
}

TEST(ExprPaths, APathReadingItsOwnBoxIsACycleAndItsOwnWorldIsNot) {
  Package s;
  s.t().root = s.frames(10);
  const auto other = s.group();
  E right;
  {
    // The path's own index is the next node's: reads name it before it exists.
    const std::uint32_t self = std::uint32_t(s.pkg->composition->nodes.size());
    right = read(s, self, C::PointsBox, 3);
  }
  const auto p = expr_path(s, 0, {V::MoveTo, V::LineTo}, {s.b.constant(0), s.b.constant(0), right, s.b.constant(1)});
  const ir::Diagnostics d = refused(s);
  ASSERT_TRUE(d.contains("EXPR_READ_CYCLE")) << messages(d);
  const std::string m = messages(d);
  EXPECT_NE(m.find("(node " + std::to_string(p) + ")"), std::string::npos) << m;
  EXPECT_EQ(m.find("(node " + std::to_string(other) + ")"), std::string::npos) << m;

  Package w;
  w.t().root = w.frames(10);
  const std::uint32_t self = std::uint32_t(w.pkg->composition->nodes.size());
  const E x = read(w, self, C::World, 12);
  const auto q = expr_path(w, 0, {V::MoveTo, V::LineTo}, {w.b.constant(0), w.b.constant(0), x, w.b.constant(1)});
  w.base(q, P::Translation, constant({0.75, 0, 0}));
  auto built = build(w);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  EXPECT_DOUBLE_EQ(e->evaluate(0).nodes[q].geometry.path->points[2], 0.75);
}

TEST(ExprPaths, AMalformedPathIsRefusedByTheBuildAndByEvaluation) {
  // Verbs that consume two points over the outputs of three; a verb no path has; a
  // stream that does not start with MoveTo. The build refuses each (resources.h), and
  // an evaluator refuses the same package, built without that check, in the same words.
  const std::vector<std::pair<std::vector<std::uint8_t>, std::size_t>> cases = {
      {{std::uint8_t(V::MoveTo), std::uint8_t(V::LineTo)}, 3},
      {{std::uint8_t(V::MoveTo), 9}, 1},
      {{std::uint8_t(V::CubicTo)}, 3},
  };
  for (const auto& [verbs, points] : cases) {
    Package s;
    s.t().root = s.frames(10);
    const E c = s.b.constant(0);
    s.expr_path(0, path_verbs(verbs), std::vector<E>(2 * points, c));
    const std::vector<std::uint8_t> wire = s.wire();  // both builds borrow its resource bytes
    ir::Diagnostics by_build;
    EXPECT_FALSE(ir::build_package(wire, by_build)) << points;
    ASSERT_TRUE(by_build.contains("PACKAGE_INVALID")) << messages(by_build);
    // The same package past the validation stage's resource check: the evaluator's own.
    ir::Diagnostics d;
    auto pb = ir::PackageBuild::from_wire(wire, d);
    ASSERT_TRUE(pb && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d) && ir::bake_stage(*pb, d) &&
                ir::entity_stage(*pb, d))
        << messages(d);
    auto built = pb->finish(d);
    ASSERT_TRUE(built) << messages(d);
    auto container = ir::parse_container(built->file, ir::Verify::Full, d);
    ASSERT_TRUE(container) << messages(d);
    ir::Diagnostics by_evaluator;
    EXPECT_FALSE(SceneEvaluator::create(*container, by_evaluator));
    EXPECT_EQ(messages(by_evaluator), messages(by_build));
  }
}

TEST(ExprPaths, TrimCutsAnExpressionPathAsItCutsTheSamePointsStatic) {
  // The tracked path after its tween (the tracker at 3), trimmed to its first half,
  // against a static path of the same points trimmed the same way.
  TrackedPath tp;
  const std::vector<double> at_end = tp.points(3);
  const auto still = tp.s.path(0, path_data(TrackedPath::kVerbs, at_end));
  for (std::uint32_t n : {tp.path, still}) tp.s.base(n, P::TrimEnd, constant({0.5}));
  ir::Diagnostics d;
  auto wire = tp.s.wire();
  auto pkg = ir::build_package(wire, d);
  // Skipped only while trim is refused as not evaluated yet and nothing else is wrong.
  const bool only_trim_refused =
      !pkg && !d.items().empty() && std::all_of(d.items().begin(), d.items().end(), [](const ir::Diagnostic& x) {
        return std::string_view(x.code->code) == "SCHEMA_MEMBER_UNIMPLEMENTED" &&
               x.message.find("the property trim_end is not evaluated yet (C3 V2)") != std::string::npos;
      });
  if (only_trim_refused) GTEST_SKIP() << "trim is not evaluated on this base (C3 V2's path operations): " << messages(d);
  ASSERT_TRUE(pkg) << messages(d);
  auto container = ir::parse_container(pkg->file, ir::Verify::Full, d);
  ASSERT_TRUE(container) << messages(d);
  auto e = SceneEvaluator::create(*container, d);
  ASSERT_TRUE(e) << messages(d);
  const EvaluatedScene sc = e->evaluate(37 * tp.s.frame);
  const auto& cut = sc.nodes[tp.path].geometry.path;
  const auto& want = sc.nodes[still].geometry.path;
  ASSERT_TRUE(cut && want);
  EXPECT_EQ(cut->verbs, want->verbs);
  EXPECT_EQ(cut->points, want->points);
  EXPECT_NE(cut->points, at_end);  // it is cut
}

TEST(ExprPaths, FramesAreTheSameBytesInAnyOrderOnAnyThreadWithOrWithoutTheSelfCheck) {
  TrackedPath tp;
  // A group follows the path's points box: a read of what the path's reads produce.
  const auto follower = tp.s.path(0, unit_square());
  tp.s.base(follower, P::Translation, expr({read(tp.s, tp.path, C::PointsBox, 3).id, tp.s.b.constant(0).id,
                                            tp.s.b.constant(0).id}));
  auto built = build(tp.s);
  ASSERT_TRUE(built);
  const std::int64_t frames = 40;
  const bool was = ir::self_check();
  for (std::uint32_t steps : {1u, 3u}) {
    std::vector<std::vector<std::uint8_t>> want(frames), back(frames), unchecked(frames), threaded(frames);
    {
      ir::set_self_check(true);
      auto forward = evaluator(*built);
      ASSERT_TRUE(forward);
      for (std::int64_t f = 0; f < frames; ++f) want[std::size_t(f)] = snapshot_of(*forward, f, steps);
      ir::set_self_check(false);
      auto backward = evaluator(*built);
      ASSERT_TRUE(backward);
      for (std::int64_t f = frames; f-- > 0;) back[std::size_t(f)] = snapshot_of(*backward, f, steps);
      for (std::int64_t f = 0; f < frames; ++f) unchecked[std::size_t(f)] = snapshot_of(*backward, f, steps);
    }
    ir::set_self_check(was);
    auto shared = evaluator(*built);
    ASSERT_TRUE(shared);
    std::vector<std::thread> pool;
    for (int k = 0; k < 4; ++k)
      pool.emplace_back([&, k] {
        for (std::int64_t f = frames - 1 - k; f >= 0; f -= 4) {
          ir::Diagnostics d;
          if (auto bytes = shared->snapshot(f, steps, d)) threaded[std::size_t(f)] = std::move(*bytes);
        }
      });
    for (auto& th : pool) th.join();
    for (std::int64_t f = 0; f < frames; ++f) {
      ASSERT_FALSE(want[std::size_t(f)].empty()) << f;
      EXPECT_EQ(back[std::size_t(f)], want[std::size_t(f)]) << f << ", " << steps << " steps";
      EXPECT_EQ(unchecked[std::size_t(f)], want[std::size_t(f)]) << f << ", " << steps << " steps";
      EXPECT_EQ(threaded[std::size_t(f)], want[std::size_t(f)]) << f << ", " << steps << " steps";
    }
  }
  // The follower sits at the path's right edge: max(0, v, 2, 3 - v, v) at the end, 3.
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  EXPECT_DOUBLE_EQ(e->evaluate(39 * tp.s.frame).nodes[follower].world[12], 3);
}

TEST(ExprPaths, ACurveLostToANonFiniteHandleLosesOnlyItself) {
  // MoveTo A, CubicTo (NaN handle) to B, LineTo C, QuadTo (NaN handle) to D, LineTo E:
  // each curve is left out, and the line after it starts at its end, which holds.
  Package s;
  s.t().root = s.frames(4);
  const E z = s.b.constant(0);
  const E nan = z / z;
  auto k = [&](double v) { return s.b.constant(v); };
  const auto p = expr_path(s, 0, {V::MoveTo, V::CubicTo, V::LineTo, V::QuadTo, V::LineTo},
                           {z, z, nan, k(1), k(1), k(1), k(2), z, k(3), k(1), k(4), nan, k(5), z, k(6), k(1)});
  s.base(p, P::StrokeWidth, constant({0.04}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 0);
  const auto* draws = root(bytes).overlay()->steps()->Get(0)->draws();
  ASSERT_GT(draws->size(), 0u);
  for (std::uint32_t d = 0; d < draws->size(); ++d) {
    const auto* in = draws->Get(d)->geometry_as_InlinePath();
    ASSERT_TRUE(in);
    EXPECT_EQ(std::vector<std::uint8_t>(in->verbs()->begin(), in->verbs()->end()),
              verbs_of({V::MoveTo, V::MoveTo, V::LineTo, V::MoveTo, V::LineTo}));
    std::vector<std::pair<float, float>> pts;
    for (const S::Vec2f* q : *in->points()) pts.emplace_back(q->x(), q->y());
    EXPECT_EQ(pts, (std::vector<std::pair<float, float>>{{0, 0}, {2, 0}, {3, 1}, {5, 0}, {6, 1}}));
  }
}

TEST(ExprPaths, AClosedSubpathThatLostACurveClosesToWhereItStarted) {
  // MoveTo A, CubicTo (NaN handle) to B, then either LineTo C, Close, LineTo D, or
  // Close at once. The closing edge goes to A, drawn as a line from where the pen is
  // (the run starts at B, so a Close would draw C to B), and the subpath is one run
  // from B; after the Close the pen is at A.
  for (bool close_at_once : {false, true}) {
    Package s;
    s.t().root = s.frames(4);
    const E z = s.b.constant(0);
    const E nan = z / z;
    auto k = [&](double v) { return s.b.constant(v); };
    std::vector<V> verbs{V::MoveTo, V::CubicTo};
    std::vector<E> xy{z, z, nan, k(1), k(1), k(1), k(2), z};
    if (!close_at_once) {
      verbs.insert(verbs.end(), {V::LineTo, V::Close, V::LineTo});
      xy.insert(xy.end(), {k(3), k(1), k(4), k(2)});
    } else {
      verbs.push_back(V::Close);
    }
    const auto p = expr_path(s, 0, verbs, xy);
    s.base(p, P::StrokeWidth, constant({0.04}));
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const auto bytes = snapshot_of(*e, 0);
    const auto* draws = root(bytes).overlay()->steps()->Get(0)->draws();
    ASSERT_GT(draws->size(), 0u);
    const std::vector<std::uint8_t> want_verbs =
        close_at_once ? verbs_of({V::MoveTo, V::LineTo})
                      : verbs_of({V::MoveTo, V::LineTo, V::LineTo, V::MoveTo, V::LineTo});
    const std::vector<std::pair<float, float>> want_points =
        close_at_once ? std::vector<std::pair<float, float>>{{2, 0}, {0, 0}}
                      : std::vector<std::pair<float, float>>{{2, 0}, {3, 1}, {0, 0}, {0, 0}, {4, 2}};
    for (std::uint32_t d = 0; d < draws->size(); ++d) {
      const auto* in = draws->Get(d)->geometry_as_InlinePath();
      ASSERT_TRUE(in);
      EXPECT_EQ(std::vector<std::uint8_t>(in->verbs()->begin(), in->verbs()->end()), want_verbs) << close_at_once;
      std::vector<std::pair<float, float>> pts;
      for (const S::Vec2f* q : *in->points()) pts.emplace_back(q->x(), q->y());
      EXPECT_EQ(pts, want_points) << close_at_once;
    }
  }
}

TEST(ExprPaths, AClosedSubpathWithAGapIsOneRunFromTheGap) {
  // MoveTo A, LineTo P, CubicTo (NaN handle) to B, LineTo P, Close: the suffix B -> P,
  // the closing edge P -> A, then the prefix A -> P, as one run. Its implicit close
  // P -> B retraces B -> P, so a fill covers nothing, as the path bounds nothing.
  Package s;
  s.t().root = s.frames(4);
  const E z = s.b.constant(0);
  const E nan = z / z;
  auto k = [&](double v) { return s.b.constant(v); };
  expr_path(s, 0, {V::MoveTo, V::LineTo, V::CubicTo, V::LineTo, V::Close},
            {z, z, k(1), k(1), nan, k(2), k(2), k(2), k(2), z, k(1), k(1)});
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 0);
  const auto* in = root(bytes).overlay()->steps()->Get(0)->draws()->Get(0)->geometry_as_InlinePath();
  ASSERT_TRUE(in);
  EXPECT_EQ(std::vector<std::uint8_t>(in->verbs()->begin(), in->verbs()->end()),
            verbs_of({V::MoveTo, V::LineTo, V::LineTo, V::LineTo}));
  std::vector<std::pair<float, float>> pts;
  for (const S::Vec2f* q : *in->points()) pts.emplace_back(q->x(), q->y());
  EXPECT_EQ(pts, (std::vector<std::pair<float, float>>{{2, 0}, {1, 1}, {0, 0}, {1, 1}}));
}

/// The inline path's verbs and points of `verbs` over `xy`, a stroked ExprPath's first draw at frame 0.
std::pair<std::vector<std::uint8_t>, std::vector<std::pair<float, float>>> written(
    const std::vector<S::PathVerb>& verbs, const std::function<std::vector<E>(Package&)>& xy) {
  Package s;
  s.t().root = s.frames(4);
  const auto p = expr_path(s, 0, verbs, xy(s));
  s.base(p, P::StrokeWidth, constant({0.04}));
  auto built = build(s);
  EXPECT_TRUE(built);
  if (!built) return {};
  auto e = evaluator(*built);
  EXPECT_TRUE(e);
  if (!e) return {};
  const auto bytes = snapshot_of(*e, 0);
  const auto* in = root(bytes).overlay()->steps()->Get(0)->draws()->Get(0)->geometry_as_InlinePath();
  EXPECT_TRUE(in);
  if (!in) return {};
  std::vector<std::pair<float, float>> pts;
  for (const S::Vec2f* q : *in->points()) pts.emplace_back(q->x(), q->y());
  return {std::vector<std::uint8_t>(in->verbs()->begin(), in->verbs()->end()), pts};
}

TEST(ExprPaths, ASubpathWhoseFirstPointIsNotFiniteLeavesOutItsClose) {
  // package.fbs, ExprPath: its Close is a segment back to that point, left out, and
  // every run stays open; after it the pen is at that point, so a segment drawn next
  // without a MoveTo is left out too and the subpath it begins starts there.
  using Pts = std::vector<std::pair<float, float>>;
  auto nan = [](Package& s) { return s.b.constant(0) / s.b.constant(0); };
  auto k = [](Package& s, double v) { return s.b.constant(v); };
  {  // one gap: M A(nan), L B, L C, L D, Close -> M B, L C, L D
    const auto [v, p] = written({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close}, [&](Package& s) {
      return std::vector<E>{nan(s), k(s, 0), k(s, 1), k(s, 0), k(s, 1), k(s, 1), k(s, 0), k(s, 1)};
    });
    EXPECT_EQ(v, verbs_of({V::MoveTo, V::LineTo, V::LineTo}));
    EXPECT_EQ(p, (Pts{{1, 0}, {1, 1}, {0, 1}}));
  }
  {  // two gaps: M A(nan), L B, L C, L D(nan), L E, L F, Close -> M B, L C, M E, L F
    const auto [v, p] = written({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::LineTo, V::LineTo, V::Close},
                                [&](Package& s) {
                                  return std::vector<E>{nan(s),  k(s, 0), k(s, 1), k(s, 0), k(s, 1), k(s, 1),
                                                        nan(s),  k(s, 1), k(s, 2), k(s, 2), k(s, 3), k(s, 2)};
                                });
    EXPECT_EQ(v, verbs_of({V::MoveTo, V::LineTo, V::MoveTo, V::LineTo}));
    EXPECT_EQ(p, (Pts{{1, 0}, {1, 1}, {2, 2}, {3, 2}}));
  }
  {  // after that Close: M A(nan), L B, L C, Close, L D, L E, Close -> M B, L C, M D, L E
    const auto [v, p] =
        written({V::MoveTo, V::LineTo, V::LineTo, V::Close, V::LineTo, V::LineTo, V::Close}, [&](Package& s) {
          return std::vector<E>{nan(s), k(s, 0), k(s, 1), k(s, 0), k(s, 1), k(s, 1), k(s, 5), k(s, 5), k(s, 6), k(s, 5)};
        });
    EXPECT_EQ(v, verbs_of({V::MoveTo, V::LineTo, V::MoveTo, V::LineTo}));
    EXPECT_EQ(p, (Pts{{1, 0}, {1, 1}, {5, 5}, {6, 5}}));
  }
  {  // the only other way a subpath's start could be unknown is a path with no MoveTo
     // whose placing segment is not finite; an ExprPath cannot be one: refused at build.
    Package s;
    s.t().root = s.frames(4);
    const E n = nan(s);
    expr_path(s, 0, {V::LineTo, V::LineTo, V::LineTo, V::Close}, {n, k(s, 0), k(s, 1), k(s, 0), k(s, 1), k(s, 1)});
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d));
    EXPECT_NE(messages(d).find("does not start with MoveTo"), std::string::npos) << messages(d);
  }
}

TEST(ExprPaths, AClosedPathWithEveryPointFiniteKeepsItsClose) {
  // The writer's form for a path that loses nothing: verbs as authored, Close kept,
  // a segment after the Close starting at the subpath's start.
  Package s;
  s.t().root = s.frames(4);
  auto k = [&](double v) { return s.b.constant(v); };
  const auto p = expr_path(s, 0, {V::MoveTo, V::QuadTo, V::LineTo, V::Close, V::LineTo},
                           {k(0), k(0), k(1), k(1), k(2), k(0), k(1), k(-1), k(3), k(3)});
  s.base(p, P::StrokeWidth, constant({0.04}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 0);
  const auto* in = root(bytes).overlay()->steps()->Get(0)->draws()->Get(0)->geometry_as_InlinePath();
  ASSERT_TRUE(in);
  EXPECT_EQ(std::vector<std::uint8_t>(in->verbs()->begin(), in->verbs()->end()),
            verbs_of({V::MoveTo, V::QuadTo, V::LineTo, V::Close, V::MoveTo, V::LineTo}));
  std::vector<std::pair<float, float>> pts;
  for (const S::Vec2f* q : *in->points()) pts.emplace_back(q->x(), q->y());
  EXPECT_EQ(pts, (std::vector<std::pair<float, float>>{{0, 0}, {1, 1}, {2, 0}, {1, -1}, {0, 0}, {3, 3}}));
}

}  // namespace
}  // namespace palladion::eval::test
