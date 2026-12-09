// Reads (C3 AD6, reads.h) on packages built through the build's stages: a tracker
// driving another node through a read; both binding times carried through reads; the
// cycle check; world and box reads, an ancestor's layout origin included; keys under
// a whole-frame shift; the nodes a node's state can depend on (NodeReach).
#include <gtest/gtest.h>

#include <numbers>
#include <thread>

#include "palladion/eval/reads.h"
#include "palladion/eval/validate.h"
#include "palladion/ir/snapshot.h"
#include "scene_build.h"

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

}  // namespace
}  // namespace palladion::eval::test
