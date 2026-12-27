// Time of its own for a node (package.fbs Node.shown_frame, Node.own_time; own_time.h) on packages built through the
// build's stages. What is held shows one picture and has one key; a node is evaluated at its domain's time, its reads
// and what its clips take once at the reader's and the clip's; what is baked frame by frame is baked as if nothing were
// held. Random scenes are compared with a second evaluator, written here from the schema's words, and scenes of every
// kind of node with the same scene without the two expressions, at the time they give.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <numbers>
#include <random>
#include <set>
#include <sstream>
#include <thread>
#include <utility>

#include "../src/own_time.h"
#include "../src/scene_impl.h"
#include "palladion/eval/reads.h"
#include "palladion/ir/snapshot.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using C = S::ReadChannel;

std::unique_ptr<S::ExprRefT> of(E e) {
  auto r = std::make_unique<S::ExprRefT>();
  r->outputs = {e.id};
  return r;
}
void own_time(Package& s, std::uint32_t node, E seconds) { s.pkg->composition->nodes[node]->own_time = of(seconds); }
void shown_frame(Package& s, std::uint32_t node, E frame) { s.pkg->composition->nodes[node]->shown_frame = of(frame); }
/// Held for `n` frames: n floor(k / n).
void hold(Package& s, std::uint32_t node, double n) { shown_frame(s, node, floor(s.b.param(0) / n) * n); }

E read(Package& s, std::uint32_t node, C channel, std::uint32_t component, P property = P::Translation, bool captured = false,
       std::uint32_t frame = 0xFFFFFFFFu) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node, r->channel = channel, r->property = property, r->component = component, r->captured = captured;
  r->frame = frame;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}
E value_of(Package& s, std::uint32_t tracker) { return read(s, tracker, C::Property, 0, P::Value); }

std::uint32_t tracker(Package& s, std::uint32_t parent = 0) {
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  return s.add(std::move(k), parent, "Tracker");
}
/// A tracker whose value is the time, in seconds, that its reader reads it at.
std::uint32_t clock(Package& s, std::uint32_t parent = 0) {
  const auto t = tracker(s, parent);
  s.base(t, P::Value, expr({s.b.time().id, s.b.constant(0).id}));
  return t;
}
/// From `from`, once it is taken, to `to` as it goes, evenly over `iv`; Param 1.. the current value.
void go(Package& s, std::uint32_t node, P property, std::uint32_t iv, const std::vector<std::pair<E, E>>& ways) {
  S::ProgressClipT pc;
  pc.value = std::make_unique<S::ExprRefT>();
  for (const auto& [from, to] : ways) pc.value->outputs.push_back((from + (to - from) * s.b.param(0)).id);
  S::ClipContentUnion u;
  u.Set(std::move(pc));
  s.clip(node, property, iv, std::move(u));
}
/// A square whose x is `x`.
std::uint32_t square(Package& s, std::uint32_t parent, E x) {
  const auto n = s.path(parent, unit_square());
  s.base(n, P::Translation, expr({x.id, s.b.constant(0).id, s.b.constant(0).id}));
  return n;
}

ir::Diagnostics refused(Package& s) {
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  return d;
}

bool same_bits(double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); }

/// What a node has of its own: everything but what comes to it from above.
void expect_same_own(const EvaluatedNode& a, const EvaluatedNode& b, const std::string& where) {
  for (const PropertyInfo& info : properties())
    for (std::uint32_t c = 0; c < info.components; ++c)
      ASSERT_TRUE(same_bits(a[info.id][c], b[info.id][c]))
          << where << ": " << info.name << "." << c << " " << a[info.id][c] << " and " << b[info.id][c];
  for (int k = 0; k < 16; ++k) ASSERT_TRUE(same_bits(a.local[k], b.local[k])) << where << ": local " << k;
  ASSERT_EQ(a.geometry.kind, b.geometry.kind) << where;
  ASSERT_EQ(a.geometry.resource, b.geometry.resource) << where;
  ASSERT_EQ(a.geometry.first, b.geometry.first) << where;
  ASSERT_EQ(a.geometry.last, b.geometry.last) << where;
  ASSERT_EQ(bool(a.geometry.path), bool(b.geometry.path)) << where;
  if (a.geometry.path) {
    ASSERT_EQ(a.geometry.path->verbs, b.geometry.path->verbs) << where;
    ASSERT_EQ(a.geometry.path->points, b.geometry.path->points) << where;
  }
}

/// A copy of the package without the times of `nodes`' own.
void strip(Package& s, std::span<const std::uint32_t> nodes) {
  for (const std::uint32_t n : nodes) {
    s.pkg->composition->nodes[n]->shown_frame.reset();
    s.pkg->composition->nodes[n]->own_time.reset();
  }
}

// ------------------------------------------------------------------ what is shown

TEST(OwnTime, AThingOnTwosShowsOnePictureOnBothFramesAndHasOneKey) {
  Package s(24);
  const auto held = s.group();
  hold(s, held, 2);
  const auto x = square(s, held, s.b.time() * 3.0);
  s.t().root = s.frames(12);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t f = 0; f < 12; ++f) {
    const EvaluatedScene sc = e->evaluate(f * s.frame);
    const std::int64_t shown = f / 2 * 2 * s.frame;
    EXPECT_EQ(e->time_of(x, sc), shown) << f;
    EXPECT_EQ(e->time_of(0, sc), f * s.frame) << f;
    EXPECT_DOUBLE_EQ(sc.nodes[x].world[12], 3 * FrameGrid::seconds(shown)) << f;
    // Every shutter step the same, wherever it opens: the frame needs one.
    for (const std::uint32_t steps : {1u, 4u}) {
      if (f % 2) EXPECT_EQ(key_of(*e, f, steps), key_of(*e, f - 1, steps)) << f;
      else if (f) EXPECT_NE(key_of(*e, f, steps), key_of(*e, f - 1, steps)) << f;
    }
    EXPECT_EQ(root(snapshot_of(*e, f, 4)).overlay()->steps()->size(), 1u);
  }
}

TEST(OwnTime, AShutterBlursWhatMovesTheHeldThingAndNotTheThing) {
  // Two squares on twos, one in a group that moves on every step. The held square's own x stands through a frame; what
  // carries it moves on.
  Package s(24);
  const auto body = s.group();
  s.base(body, P::Translation, expr({s.b.constant(0).id, s.b.time().id, s.b.constant(0).id}));
  const auto held = s.group(body);
  hold(s, held, 2);
  const auto x = square(s, held, s.b.time() * 3.0);
  s.t().root = s.frames(6);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t f = 0; f < 6; ++f)
    for (const std::int64_t t : e->step_times(f, {4, 360})) {
      const EvaluatedScene sc = e->evaluate(t);
      EXPECT_DOUBLE_EQ(sc.nodes[x].world[12], 3 * FrameGrid::seconds(f / 2 * 2 * s.frame));
      EXPECT_DOUBLE_EQ(sc.nodes[x].world[13], FrameGrid::seconds(t));
    }
  EXPECT_EQ(root(snapshot_of(*e, 3, 4)).overlay()->steps()->size(), 4u);
}

TEST(OwnTime, ADelayRunsBeforeTheStartAndPastTheEnd) {
  Package s(24);
  const auto iv = s.frames(6);
  s.t().root = s.seq({iv, s.frames(6)});
  std::vector<std::uint32_t> squares;
  const std::vector<std::function<double(double)>> maps = {
      [](double t) { return t - 0.2; }, [](double t) { return t * 3 + 1; }, [](double t) { return 0.25 - t; },
      [](double) { return 0.125; }, [](double) { return -5.0; }};
  const std::vector<std::function<E(E)>> exprs = {
      [](E t) { return t - 0.2; }, [](E t) { return t * 3.0 + 1.0; }, [](E t) { return 0.25 - t; },
      [&](E) { return s.b.constant(0.125); }, [&](E) { return s.b.constant(-5); }};
  for (const auto& m : exprs) {
    const auto n = square(s, 0, s.b.time() + 7.0);
    own_time(s, n, m(s.b.time()));
    s.base(n, P::StrokeWidth, constant({0}));
    s.tween(n, P::StrokeWidth, iv, constant({0}), constant({6}));
    squares.push_back(n);
  }
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t f = 0; f < 12; ++f) {
    const EvaluatedScene sc = e->evaluate(f * s.frame);
    for (std::size_t k = 0; k < maps.size(); ++k) {
      const double t = maps[k](FrameGrid::seconds(f * s.frame));
      EXPECT_NEAR(sc.nodes[squares[k]].world[12], t + 7, 1e-8) << f << " " << k;
      EXPECT_NEAR(sc.nodes[squares[k]][P::StrokeWidth][0], 6 * std::clamp(t * 4, 0.0, 1.0), 1e-7) << f << " " << k;
      // As its own node sees it.
      expect_same_own(e->evaluate_as(squares[k], e->time_of(squares[k], sc)).nodes[squares[k]], sc.nodes[squares[k]], "as");
    }
  }
  // Two that stand still in time have one picture in every frame.
  EXPECT_TRUE(root(snapshot_of(*e, 3)).overlay()->steps()->size() == 1);
}

TEST(OwnTime, OfDomainsInOneAnotherTheInnermostHoldCountsAndTheOwnTimesGoThroughOneAnother) {
  Package s(24);
  const auto body = s.group();
  hold(s, body, 4);
  own_time(s, body, s.b.time() - 0.5);
  const auto face = s.group(body);
  hold(s, face, 1);
  const auto late = s.group(body);
  own_time(s, late, s.b.time() * 2.0);
  const auto inside = s.group(late);
  hold(s, inside, 3);
  own_time(s, inside, s.b.time() + 1.0);
  std::vector<std::uint32_t> clocks;
  for (const auto g : {body, face, late, inside}) clocks.push_back(clock(s, g));
  s.t().root = s.frames(30);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const double F = FrameGrid::seconds(s.frame);
  for (std::int64_t f = 0; f < 30; ++f)
    for (const std::int64_t t : e->step_times(f, {2, 360})) {
      const EvaluatedScene sc = e->evaluate(t);
      const auto at = [&](int k) { return sc.nodes[clocks[std::size_t(k)]][P::Value][0]; };
      EXPECT_NEAR(at(0), double(f / 4 * 4) * F - 0.5, 1e-8);
      EXPECT_NEAR(at(1), double(f) * F - 0.5, 1e-8);  // on ones in a body on fours, as late as the body
      EXPECT_NEAR(at(2), (double(f / 4 * 4) * F - 0.5) * 2, 1e-8);
      EXPECT_NEAR(at(3), (double(f / 3 * 3) * F - 0.5) * 2 + 1, 1e-8);
    }
}

TEST(OwnTime, ATimeByATrackerIsReadAroundTheNode) {
  // The number of frames held, and the delay, are trackers that go on their own way; the hold's is read at the frame's start.
  Package s(24);
  const auto n = tracker(s);
  s.base(n, P::Value, expr({select(lt(s.b.time(), s.b.constant(0.5)), s.b.constant(3), s.b.constant(2)).id, s.b.constant(0).id}));
  const auto a = s.group();
  shown_frame(s, a, floor(s.b.param(0) / value_of(s, n)) * value_of(s, n));
  own_time(s, a, s.b.time() - value_of(s, n) * 0.1);
  const auto x = square(s, a, s.b.time());
  s.t().root = s.frames(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const double F = FrameGrid::seconds(s.frame);
  for (std::int64_t f = 0; f < 24; ++f) {
    const std::int64_t by = f < 12 ? 3 : 2, shown = f / by * by;
    const double delay = shown < 12 ? 0.3 : 0.2;  // read at the frame shown, the time around `own_time`
    EXPECT_NEAR(e->evaluate(f * s.frame).nodes[x].world[12], double(shown) * F - delay, 1e-8) << f;
  }
}

TEST(OwnTime, ATimeByANodeWrittenLaterIsReadOnceThatHasRun) {
  // `on` stands on a square whose layer is as late as a tracker says, and adds what that says; a square on twos reads it.
  // The tracker is the last node, as the SDK writes one that nothing places. On the frames that are held `on` is worked
  // out in a view of the scene, in which the square's steps come before the tracker's.
  for (const bool shown : {false, true}) {
    Package s(24);
    const auto late = s.group();
    const auto x = square(s, late, s.b.time());
    const auto twos = s.group();
    hold(s, twos, 2);
    const auto held = s.path(twos, unit_square());
    const auto on = s.path(0, unit_square());
    const auto by = tracker(s);
    s.base(by, P::Value, expr({(s.b.time() * 0.25).id, s.b.constant(0).id}));
    const auto at = [&](std::uint32_t n, E v) { s.base(n, P::Translation, expr({v.id, s.b.constant(0).id, s.b.constant(0).id})); };
    at(on, read(s, x, C::World, 12) + value_of(s, by) * 8.0);
    at(held, read(s, on, C::Property, 0));
    if (shown) shown_frame(s, late, s.b.param(0) - value_of(s, by) * 23.0);
    else own_time(s, late, s.b.time() - value_of(s, by));
    s.t().root = s.frames(24);
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const double F = FrameGrid::seconds(s.frame);
    for (std::int64_t f = 0; f < 24; ++f) {
      const EvaluatedScene sc = e->evaluate(f * s.frame);
      const auto seen = [&](std::int64_t k) {  // where `on` is on frame k
        const double t = double(k) * F;
        return (shown ? std::nearbyint(double(k) - t * 0.25 * 23) * F : t * 0.75) + t * 2;
      };
      EXPECT_NEAR(sc.nodes[on].world[12], seen(f), 1e-8) << f;
      EXPECT_NEAR(sc.nodes[held].world[12], seen(f / 2 * 2), 1e-8) << f;
      EXPECT_EQ(key_of(*e, f, 4), key_of(*e, f, 4)) << f;
    }
  }
}

// ------------------------------------------------------------------ what is read

TEST(OwnTime, AReadGoesByTheReadersTime) {
  // One clock outside, read from outside, from a delayed node, and from outside by way of the delayed node; one clock
  // inside, read from inside and from outside.
  Package s(24);
  const auto out = clock(s);
  const auto a = s.group();
  own_time(s, a, s.b.time() - 1.0);
  const auto in = clock(s, a);
  const auto in_out = square(s, a, value_of(s, out));    // held: sees what is outside as it was then
  const auto in_in = square(s, a, value_of(s, in));      // one inside another at the same time
  const auto out_in = square(s, 0, value_of(s, in));     // from outside: what is drawn
  const auto out_out = square(s, 0, value_of(s, out));
  const auto b = s.group();
  own_time(s, b, s.b.time() * 2.0);
  const auto b_a = square(s, b, value_of(s, in));        // from another domain: its time is taken on by the first's
  const auto round = square(s, 0, value_of(s, in));
  const auto back = square(s, a, read(s, round, C::Property, 0));  // out and in again: each read by its own rule
  s.t().root = s.frames(48);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t f = 0; f < 48; f += 5) {
    const EvaluatedScene sc = e->evaluate(f * s.frame);
    const double t = FrameGrid::seconds(f * s.frame);
    const auto x = [&](std::uint32_t n) { return sc.nodes[n][P::Translation][0]; };
    EXPECT_NEAR(x(in_out), t - 1, 1e-8);
    EXPECT_NEAR(x(in_in), t - 1, 1e-8);
    EXPECT_NEAR(x(out_in), t - 1, 1e-8);
    EXPECT_NEAR(x(out_out), t, 1e-8);
    EXPECT_NEAR(x(b_a), 2 * t - 1, 1e-8);
    EXPECT_NEAR(x(back), t - 2, 1e-8);
  }
}

TEST(OwnTime, PlacesAndBoxesAreReadAcrossADomainWithWhatIsAboveThem) {
  // A hand in a walking body, both moving; a label outside stands on the hand as drawn, a prop inside reads a post outside.
  Package s(24);
  const auto camera_like = s.group();
  s.base(camera_like, P::Translation, expr({(s.b.time() * 10.0).id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto body = s.group(camera_like);
  hold(s, body, 2);
  s.base(body, P::Translation, expr({(s.b.time() * 100.0).id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto hand = square(s, body, s.b.time() * 1000.0);
  const auto inside = square(s, body, read(s, hand, C::World, 12));
  const auto within = square(s, body, read(s, hand, C::World, 12, P::Translation, false, body));  // in the body's space
  const auto label = square(s, 0, read(s, hand, C::World, 12));
  const auto box = square(s, 0, read(s, body, C::PointsBox, 3));  // its highest x
  s.t().root = s.frames(12);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t f = 0; f < 12; ++f) {
    const EvaluatedScene sc = e->evaluate(f * s.frame);
    const double t = FrameGrid::seconds(f * s.frame), h = FrameGrid::seconds(f / 2 * 2 * s.frame);
    EXPECT_NEAR(sc.nodes[hand].world[12], 10 * t + 1100 * h, 1e-9) << f;  // carried by what moves on every frame
    EXPECT_NEAR(sc.nodes[label][P::Translation][0], 10 * t + 1100 * h, 1e-9) << f;
    EXPECT_NEAR(sc.nodes[inside][P::Translation][0], 1110 * h, 1e-9) << f;  // as it all was at the time shown
    EXPECT_NEAR(sc.nodes[within][P::Translation][0], 1000 * h, 1e-9) << f;
    double right = -1e9;
    for (const auto n : {hand, inside, within}) right = std::max(right, sc.nodes[n].world[12] + 1);
    EXPECT_NEAR(sc.nodes[box][P::Translation][0], right, 1e-9) << f;
  }
}

TEST(OwnTime, OneDefinitionPaintsAThingOnOnesAndAThingOnTwos) {
  Package s(24);
  const auto stops = s.stop_list({{0, {1, 0, 0}}, {1, {0, 0, 1}}});
  const auto g = s.gradient<S::LinearGradientT>(stops, {-1, 0, 0}, {1, 0, 0});
  auto& props = s.pkg->composition->nodes[g]->properties;
  for (auto& p : props)
    if (p->id == P::GradientFrom) p->value = expr({s.b.time().id, s.b.constant(0).id, s.b.constant(0).id});
  auto& red = s.pkg->composition->nodes[stops + 1]->properties;
  for (auto& p : red)
    if (p->id == P::StopOffset) p->value = expr({(s.b.time() * 0.5).id});
  const auto on_ones = s.path(0, unit_square()), on_twos = s.path(0, unit_square());
  hold(s, on_twos, 2);
  for (const auto n : {on_ones, on_twos}) s.paint_with(n, true, g), s.base(n, P::FillOpacity, constant({1}));
  s.t().root = s.frames(12);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t f = 0; f < 12; ++f) {
    const EvaluatedScene sc = e->evaluate(f * s.frame);
    const double t = FrameGrid::seconds(f * s.frame), h = FrameGrid::seconds(f / 2 * 2 * s.frame);
    ASSERT_TRUE(sc.nodes[on_ones].paints && sc.nodes[on_twos].paints);
    EXPECT_DOUBLE_EQ(sc.nodes[on_ones].paints->fill->from[0], t);
    EXPECT_DOUBLE_EQ(sc.nodes[on_twos].paints->fill->from[0], h);
    EXPECT_DOUBLE_EQ(sc.nodes[on_ones].paints->fill->stops[0].place, t / 2);
    EXPECT_DOUBLE_EQ(sc.nodes[on_twos].paints->fill->stops[0].place, h / 2);
  }
}

TEST(OwnTime, PresenceOrderClipsAndFadesGoByTheThingsOwnTime) {
  // Six frames late: a square that is there from frame 4 on, that a clip cuts whose edge moves, and which goes in front
  // of its neighbour at frame 8.
  Package s(24);
  const auto late = s.group();
  own_time(s, late, s.b.time() - 0.25);
  const auto group = s.group(late);
  const auto x = s.path(group, unit_square());
  s.path(group, unit_square());
  const auto cut = square(s, group, s.b.time());
  s.pkg->composition->nodes[cut]->part = S::Part::Clip;
  s.base(group, P::Opacity, expr({(s.b.time() * 0.5).id}));
  const auto rest = s.frames(26), front = s.frames(22);
  s.t().root = s.par({s.seq({s.frames(4), rest}), s.seq({s.frames(8), front})});
  s.base(x, P::Visible, constant({0}));
  s.expr_clip(x, P::Visible, rest, {s.b.constant(1).id});
  s.expr_clip(x, P::ZIndex, front, {s.b.constant(3).id});
  s.base(x, P::FillColor, constant({1, 0, 0}));
  auto built = build(s);
  ASSERT_TRUE(built);
  const std::uint32_t one[1] = {late};
  strip(s, one);
  auto plain = build(s);
  ASSERT_TRUE(plain);
  auto e = evaluator(*built), on_time = evaluator(*plain);
  ASSERT_TRUE(e && on_time);
  for (std::int64_t f = 6; f < 30; ++f) EXPECT_EQ(key_of(*e, f), key_of(*on_time, f - 6)) << f;  // the same picture
  EXPECT_NE(key_of(*e, 9), key_of(*e, 10));
  EXPECT_NE(key_of(*e, 13), key_of(*e, 14));
}

TEST(OwnTime, AThingGoesInFrontOfAnotherAsThatOneIsDrawn) {
  // `moving`, on fours, is painted in front of a named square that comes and goes on every frame.
  Package s(24);
  const auto named = square(s, 0, s.b.constant(0));
  const auto far = square(s, 0, s.b.constant(0));
  const auto held = s.group();
  hold(s, held, 4);
  const auto moving = square(s, held, s.b.time());
  s.pkg->composition->nodes[held]->order_by.emplace_back(named, S::OrderSide::InFront);
  s.base(held, P::Order, constant({1}));
  s.base(named, P::ZIndex, expr({select(lt(s.b.time(), s.b.constant(0.2)), s.b.constant(0), s.b.constant(5)).id}));
  s.base(far, P::ZIndex, constant({2}));
  s.t().root = s.frames(12);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t f = 0; f < 12; ++f) {
    const auto bytes = snapshot_of(*e, f);
    const auto* draws = root(bytes).overlay()->steps()->Get(0)->draws();
    ASSERT_EQ(draws->size(), 3u);
    // The named square's place is as drawn, on ones, and the held one stands right after it.
    std::vector<std::uint32_t> order;
    for (const auto* d : *draws) order.push_back(d->entity());
    const auto place = [&](std::uint32_t n) { return std::ranges::find(order, e->entity(n)) - order.begin(); };
    EXPECT_EQ(place(moving), place(named) + 1) << f;
    EXPECT_EQ(place(named), f >= 5 ? 1 : 0) << f;
  }
}

// ------------------------------------------------------------------ what a clip takes once

TEST(OwnTime, WhatAClipTakesOnceIsTakenAtTheClipsOwnInstant) {
  // A captured read both ways across a domain that is a second late, at a clip that spans frames 12 to 24 of its node's time.
  Package s(24);
  const auto out = clock(s);
  const auto late = s.group();
  own_time(s, late, s.b.time() - 1.0);
  const auto in = clock(s, late);
  const auto iv = s.frames(12);
  s.t().root = s.seq({s.frames(12), iv, s.frames(48)});
  const auto takes = [&](std::uint32_t parent, std::uint32_t source) {
    const auto n = s.path(parent, unit_square());
    s.base(n, P::StrokeWidth, constant({0}));
    go(s, n, P::StrokeWidth, iv, {{read(s, source, C::Property, 0, P::Value, true), value_of(s, source)}});
    return n;
  };
  const auto in_out = takes(late, out), in_in = takes(late, in), out_in = takes(0, in);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto width = [&](std::uint32_t n, std::int64_t f) { return e->evaluate(f * s.frame).nodes[n][P::StrokeWidth][0]; };
  // Inside: taken where its own clock and the one outside show 0.5 and 1, whenever that is drawn.
  EXPECT_NEAR(width(in_out, 36), 0.5, 1e-8);
  EXPECT_NEAR(width(in_in, 36), 0.5, 1e-8);
  EXPECT_NEAR(width(in_out, 48), 1, 1e-8);
  EXPECT_NEAR(width(in_out, 60), 1, 1e-8);  // its end value, held
  EXPECT_NEAR(width(in_in, 60), 1, 1e-8);
  EXPECT_NEAR(width(in_out, 24), 0, 1e-8);  // before its clip
  // Outside: what is drawn of the clock inside at 0.5 and 1 of the scene.
  EXPECT_NEAR(width(out_in, 12), -0.5, 1e-8);
  EXPECT_NEAR(width(out_in, 24), 0, 1e-8);
  EXPECT_NEAR(width(out_in, 60), 0, 1e-8);
  // Asked by themselves, and from threads at once, they are the same.
  auto again = evaluator(*built);
  ASSERT_TRUE(again);
  std::vector<std::thread> threads;
  std::vector<std::vector<std::uint8_t>> frames(72);
  for (int k = 0; k < 8; ++k)
    threads.emplace_back([&, k] {
      for (std::int64_t f = 71 - k; f >= 0; f -= 8) frames[std::size_t(f)] = snapshot_of(*again, f);
    });
  for (std::thread& t : threads) t.join();
  for (std::int64_t f = 0; f < 72; ++f) EXPECT_EQ(frames[std::size_t(f)], snapshot_of(*e, f)) << f;
}

// ------------------------------------------------------------------ what is baked

/// The samples of the clips on `node`'s Value, each clip's one after another.
std::vector<double> baked(const Built& b, std::uint32_t node) {
  const S::ScenePackage& pkg = *b.container->package();
  std::vector<double> out;
  for (const S::BakedTrack* row : *pkg.baked()->tracks()) {
    if (pkg.composition()->tracks()->Get(row->track())->node() != node) continue;
    const auto* data = flatbuffers::GetRoot<S::BakedTrackData>(b.container->resource(row->data()->index()).data());
    out.insert(out.end(), data->values()->begin(), data->values()->end());
  }
  return out;
}

TEST(OwnTime, ASpringAndAStepUnderAHeldNodeDoNotFeelTheHold) {
  // The same scene held, late, and free has the same samples of both; only what a frame shows of them differs. The step
  // reads a clock and a spring beside it, and a clock outside.
  const auto make = [&](std::function<void(Package&, std::uint32_t)> time, std::array<std::uint32_t, 3>& nodes) {
    Package s(24);
    const auto out = clock(s);
    const auto g = s.group();
    const auto spring = tracker(s, g), step = tracker(s, g);
    nodes = {g, spring, step};
    time(s, g);
    const auto iv = s.frames(24);
    s.t().root = s.seq({iv, s.frames(24)});
    s.base(spring, P::Value, constant({0, 0}));
    s.spring(spring, P::Value, iv, constant({1, 0}), 80, 6);
    s.base(step, P::Value, constant({0, 0}));
    const E dt = s.b.param(4);
    s.step(step, P::Value, iv, {(s.b.param(1) + dt * (value_of(s, spring) - s.b.param(1)) * 9.0 + value_of(s, out) * 0.01).id,
                                s.b.param(2).id});
    return s.wire();
  };
  std::array<std::uint32_t, 3> n{};
  const auto built_of = [&](const std::vector<std::uint8_t>& wire) {
    ir::Diagnostics d;
    auto b = ir::build_package(wire, d);
    EXPECT_TRUE(b) << messages(d);
    auto out = std::make_unique<Built>();
    out->file = std::move(b->file);
    out->container = ir::parse_container(out->file, ir::Verify::Full, d);
    return out;
  };
  const auto free = built_of(make([](Package&, std::uint32_t) {}, n));
  const auto held = built_of(make([](Package& s, std::uint32_t g) { hold(s, g, 3); }, n));
  const auto late = built_of(make([](Package& s, std::uint32_t g) { own_time(s, g, s.b.time() * 0.5 - 0.1); }, n));
  auto e = evaluator(*free), h = evaluator(*held), l = evaluator(*late);
  ASSERT_TRUE(e && h && l);
  for (const auto k : {n[1], n[2]}) {
    ASSERT_FALSE(baked(*free, k).empty());
    EXPECT_EQ(baked(*held, k), baked(*free, k));
    EXPECT_EQ(baked(*late, k), baked(*free, k));
  }
  for (std::int64_t f = 0; f < 48; ++f) {
    const EvaluatedScene as = h->evaluate(f * h->grid().frame_start(1));
    const EvaluatedScene was = e->evaluate(f / 3 * 3 * h->grid().frame_start(1));
    const EvaluatedScene slow = l->evaluate(f * h->grid().frame_start(1));
    const EvaluatedScene there = e->evaluate(l->time_of(n[2], slow));
    for (const auto k : {n[1], n[2]}) {
      EXPECT_EQ(as.nodes[k][P::Value][0], was.nodes[k][P::Value][0]) << f;
      EXPECT_EQ(slow.nodes[k][P::Value][0], there.nodes[k][P::Value][0]) << f;
    }
  }
}

TEST(OwnTime, StepsInsideAndOutsideAHeldNodeReadOneAnother) {
  // A follower outside steps after a leader that is on fours: it sees the leader as drawn. A thing inside steps after a
  // stepped value outside: it sees every frame of it. And two that read each other, one of them held.
  Package s(24);
  const auto held = s.group();
  hold(s, held, 4);
  const auto lead = tracker(s, held), after = tracker(s), inside = tracker(s, held), a = tracker(s), b = tracker(s, held);
  for (const auto t : {lead, after, inside, a, b}) s.base(t, P::Value, constant({0, 0}));
  const auto iv = s.frames(20);
  s.t().root = s.seq({iv, s.frames(4)});
  const auto step = [&](std::uint32_t t, E v, std::uint32_t order) { s.step(t, P::Value, iv, {v.id, s.b.param(2).id}, order); };
  step(lead, s.b.param(1) + 1.0, 0);
  step(after, value_of(s, lead) * 10.0, 1);
  step(inside, value_of(s, after) + 0.5, 2);
  step(a, value_of(s, b) + 1.0, 3);
  step(b, value_of(s, a) * 2.0, 4);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto at = [&](std::uint32_t t) { return baked(*built, t); };
  const auto L = at(lead), O = at(after), I = at(inside), A = at(a), B = at(b);
  ASSERT_EQ(L.size(), 42u);
  for (std::size_t j = 1; j <= 20; ++j) {
    EXPECT_EQ(L[2 * j], double(j));
    // As drawn at that frame: the frame its hold shows; at the clip's end, just before it, the frame before.
    const std::size_t k = j == 20 ? 19 : j;
    EXPECT_EQ(O[2 * j], 10 * L[2 * (k / 4 * 4)]) << j;
    EXPECT_EQ(I[2 * j], O[2 * j] + 0.5) << j;
    // Each other's: a's is worked out first, so it takes b as drawn then, where that is known already.
    EXPECT_EQ(B[2 * j], A[2 * j] * 2) << j;
  }
}

TEST(OwnTime, AStepReadsAThingWhoseTimeIsSteppedAsTheFrameBeforeShowsItUntilThatStepIsMade) {
  // A follower steps after a square whose layer is as late as a stepped tracker says: with the tracker stepped first it is
  // taken at the same frame, and with the follower first at the one before, as anything else that is stepped after it.
  for (const bool first : {false, true}) {
    Package s(24);
    const auto late = s.group();
    const auto x = square(s, late, s.b.time() * 24.0);
    const auto by = tracker(s), after = tracker(s);
    own_time(s, late, s.b.time() - value_of(s, by) / 24.0);
    for (const auto t : {by, after}) s.base(t, P::Value, constant({0, 0}));
    const auto iv = s.frames(12);
    s.t().root = s.seq({iv, s.frames(4)});
    s.step(by, P::Value, iv, {(s.b.param(1) + 0.25).id, s.b.param(2).id}, first ? 0 : 1);  // in frames
    s.step(after, P::Value, iv, {read(s, x, C::World, 12).id, s.b.param(2).id}, first ? 1 : 0);
    auto built = build(s);
    ASSERT_TRUE(built) << first;
    const auto got = baked(*built, after);
    ASSERT_EQ(got.size(), 26u);
    for (std::size_t j = 1; j <= 12; ++j) EXPECT_NEAR(got[2 * j], double(first ? j : j - 1) * 0.75, 1e-6) << first << " " << j;
  }
}

// ------------------------------------------------------------------ at the opening of the film's frame

/// Numbers that go by the film's frame (package.fbs Node.at_opening), one in the scene and one in each of a set of layers
/// with times of every kind, one in another, and who reads them: beside them, in the scene, in a layer further in and in one
/// that has nothing to do with theirs. `moves`: what goes on within a frame.
struct Openings {
  std::vector<std::uint32_t> numbers, readers, moves;
  explicit Openings(Package& s) {
    const E t = s.b.time();
    const std::vector<std::function<void(std::uint32_t)>> times = {
        [](std::uint32_t) {},
        [&](std::uint32_t n) { own_time(s, n, t - 0.31); },
        [&](std::uint32_t n) { own_time(s, n, t * 0.8); },
        [&](std::uint32_t n) { own_time(s, n, t * 0.5); },
        [&](std::uint32_t n) { own_time(s, n, t * 2.0); },
        [&](std::uint32_t n) { own_time(s, n, t - floor(t / 0.35) * 0.35); },
        [&](std::uint32_t n) { own_time(s, n, 0.7 - t); },
        [&](std::uint32_t n) { own_time(s, n, select(lt(t, s.b.constant(0.43)), t, s.b.constant(0.43))); },  // stops within a frame
        [&](std::uint32_t n) { hold(s, n, 2); },
        [&](std::uint32_t n) { hold(s, n, 2), own_time(s, n, t - 0.31); }};
    const auto number = [&](std::uint32_t up) {
      const auto n = tracker(s, up);
      s.base(n, P::Value, expr({floor(s.b.time() * 200.0).id, s.b.time().id}));
      s.pkg->composition->nodes[n]->at_opening = true;
      numbers.push_back(n);
      return n;
    };
    const auto all = number(0);
    std::vector<std::uint32_t> last{all};
    for (std::size_t k = 0; k < times.size(); ++k)
      for (std::size_t j = 0; j < 3; ++j) {  // by itself, and in a layer that is late and in one that is slow
        const auto around = s.group();
        if (j > 0) times[j](around);
        const auto g = s.group(around);
        times[k](g);
        const auto n = number(g);
        readers.push_back(square(s, g, value_of(s, n)));
        readers.push_back(square(s, 0, value_of(s, n) * 2.0));
        readers.push_back(square(s, g, value_of(s, all) + value_of(s, last.back())));  // of another layer
        const auto in = s.group(g);
        own_time(s, in, t * 0.9);
        readers.push_back(square(s, in, value_of(s, n)));
        moves.push_back(square(s, g, s.b.time()));
        last.push_back(n);
      }
    s.t().root = s.frames(26);
  }
};

TEST(OwnTime, WhatIsWorkedOutAtTheOpeningIsAsTheFramesStillHasItWhateverTimeIsAroundIt) {
  Package s(24), plain(24);
  const Openings a(s), b(plain);
  for (const std::uint32_t n : b.numbers) plain.pkg->composition->nodes[n]->at_opening = false;
  const auto built = build(s), without = build(plain);
  ASSERT_TRUE(built && without);
  const auto e = evaluator(*built), was = evaluator(*without);
  ASSERT_TRUE(e && was);
  std::size_t went = 0, counted = 0;
  for (std::int64_t f = 0; f < 26; ++f) {
    const EvaluatedScene still = was->evaluate(f * s.frame), same = e->evaluate(f * s.frame);
    for (std::uint32_t n = 0; n < still.nodes.size(); ++n) expect_same_own(same.nodes[n], still.nodes[n], "still " + std::to_string(f) + ", node " + std::to_string(n));
    if (::testing::Test::HasFailure()) return;
    for (const std::uint32_t angle : {180u, 330u}) {
      const std::vector<std::int64_t> times = e->step_times(f, {8, angle});
      std::vector<EvaluatedScene> steps;
      impl_of(*e).evaluate_steps(times, steps);
      for (std::size_t k = 0; k < times.size(); ++k) {
        const EvaluatedScene sc = e->evaluate(times[k]);
        const std::string where = "frame " + std::to_string(f) + ", step " + std::to_string(k) + ", node ";
        for (const auto* nodes : {&a.numbers, &a.readers})
          for (const std::uint32_t n : *nodes) {
            expect_same_own(sc.nodes[n], still.nodes[n], where + std::to_string(n));
            expect_same_own(steps[k].nodes[n], still.nodes[n], where + std::to_string(n) + ", of the frame's steps");
            if (::testing::Test::HasFailure()) return;
          }
        for (const std::uint32_t n : a.moves) went += sc.nodes[n].world[12] != still.nodes[n].world[12];
        const EvaluatedScene before = was->evaluate(times[k]);
        for (const std::uint32_t n : a.numbers) counted += before.nodes[n][P::Value][0] != still.nodes[n][P::Value][0];
      }
    }
  }
  EXPECT_GT(went, 5000u);
  EXPECT_GT(counted, 5000u);  // without it
}

// ------------------------------------------------------------------ every kind of node, against the same without a hold

/// Two paints to the bit.
void expect_same_paint(const std::optional<EvaluatedPaint>& x, const std::optional<EvaluatedPaint>& y, const std::string& where) {
  ASSERT_EQ(bool(x), bool(y)) << where;
  if (!x) return;
  const EvaluatedPaint &a = *x, &b = *y;
  ASSERT_EQ(a.kind, b.kind) << where;
  EXPECT_TRUE(a.color == b.color && a.stops == b.stops && a.place == b.place && a.from == b.from && a.to == b.to) << where;
  EXPECT_TRUE(a.source == b.source && a.sigma == b.sigma && a.alpha == b.alpha && a.image == b.image) << where;
  EXPECT_TRUE(a.field.offset == b.field.offset && a.field.softness == b.field.softness && a.field.sets == b.field.sets) << where;
  ASSERT_EQ(bool(a.form), bool(b.form)) << where;
  if (a.form) {
    EXPECT_EQ(a.form->marks->points, b.form->marks->points) << where;
    EXPECT_EQ(a.form->melt, b.form->melt) << where;
    EXPECT_EQ(a.form->shade, b.form->shade) << where;
    ASSERT_EQ(bool(a.form->base), bool(b.form->base)) << where;
    if (a.form->base) expect_same_paint(*a.form->base, *b.form->base, where + ", under the light");
    ASSERT_EQ(a.form->casters.size(), b.form->casters.size()) << where;
    for (std::size_t k = 0; k < a.form->casters.size(); ++k) {
      const auto &c = a.form->casters[k], &d = b.form->casters[k];
      EXPECT_TRUE(c.marks->points == d.marks->points && c.place == d.place && c.rise == d.rise && c.alpha == d.alpha) << where << ", caster " << k;
    }
    ASSERT_EQ(a.form->lights.size(), b.form->lights.size()) << where;
    for (std::size_t k = 0; k < a.form->lights.size(); ++k) {
      const auto &l = a.form->lights[k], &m = b.form->lights[k];
      EXPECT_TRUE(l.on_base == m.on_base && l.factor == m.factor && l.shadowed == m.shadowed) << where << ", light " << k;
      EXPECT_TRUE(l.lamp == m.lamp && l.at == m.at && l.softness == m.softness && l.gain == m.gain && l.reach == m.reach && l.stops == m.stops)
          << where << ", light " << k;
    }
  }
  EXPECT_EQ(bool(a.net), bool(b.net)) << where;  // of its own package
  ASSERT_EQ(bool(a.corners), bool(b.corners)) << where;
  if (a.corners) EXPECT_EQ(a.corners->points, b.corners->points) << where;
}

/// And two edges.
void expect_same_edge(const EvaluatedEdge* a, const EvaluatedEdge* b, const std::string& where) {
  ASSERT_EQ(a != nullptr, b != nullptr) << where;
  if (!a) return;
  EXPECT_TRUE(a->softness == b->softness && a->places == b->places && a->stops == b->stops) << where;
  EXPECT_TRUE(a->grain.strength == b->grain.strength && a->grain.image == b->grain.image && a->grain.place == b->grain.place) << where;
  EXPECT_EQ(a->net != nullptr, b->net != nullptr) << where;
  ASSERT_EQ(bool(a->corners), bool(b->corners)) << where;
  if (a->corners) EXPECT_EQ(a->corners->points, b->corners->points) << where;
}

/// `s` with times of every kind for `g`, in turn: at every instant each of `kinds`, which stand in it, is as in the scene
/// without the times of `opened` (`g`, and what stands around it and has one) at the time that `g` is at.
void expect_as_without(Package& s, std::uint32_t g, const std::vector<std::uint32_t>& kinds, const std::vector<std::uint32_t>& opened) {
  std::vector<std::pair<std::unique_ptr<S::ExprRefT>, std::unique_ptr<S::ExprRefT>>> around;
  for (const std::uint32_t n : opened) {
    S::NodeT& node = *s.pkg->composition->nodes[n];
    around.emplace_back(std::move(node.shown_frame), std::move(node.own_time));
  }
  auto plain = build(s);
  ASSERT_TRUE(plain);
  auto want = evaluator(*plain);
  ASSERT_TRUE(want);
  for (std::size_t k = 0; k < opened.size(); ++k) {
    S::NodeT& node = *s.pkg->composition->nodes[opened[k]];
    node.shown_frame = std::move(around[k].first), node.own_time = std::move(around[k].second);
  }
  const E t = s.b.time();
  const std::vector<std::pair<std::string, std::function<void()>>> times = {
      {"on threes", [&] { hold(s, g, 3); }},
      {"late", [&] { own_time(s, g, t - 0.2); }},
      {"slow", [&] { own_time(s, g, t * 0.37); }},
      {"slow, late and on twos", [&] { hold(s, g, 2), own_time(s, g, (t - 0.2) * 0.6); }},
      {"backwards", [&] { own_time(s, g, 1.0 - t); }},
      {"round and round, on twos", [&] { hold(s, g, 2), own_time(s, g, t - floor(t / 0.4) * 0.4); }}};
  for (const auto& [name, set] : times) {
    const std::uint32_t only[1] = {g};
    strip(s, only);
    set();
    auto built = build(s);
    ASSERT_TRUE(built) << name;
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    for (std::int64_t f = 0; f < 30; ++f)
      for (const std::int64_t at : e->step_times(f, {2, 360})) {
        const EvaluatedScene sc = e->evaluate(at), was = want->evaluate(e->time_of(g, sc));
        for (const std::uint32_t n : kinds) {
          const std::string where = name + ", frame " + std::to_string(f) + ", node " + std::to_string(n);
          expect_same_own(sc.nodes[n], was.nodes[n], where);
          ASSERT_EQ(bool(sc.nodes[n].paints), bool(was.nodes[n].paints)) << where;
          if (!sc.nodes[n].paints) continue;
          expect_same_paint(sc.nodes[n].paints->fill, was.nodes[n].paints->fill, where + ", fill");
          expect_same_paint(sc.nodes[n].paints->stroke, was.nodes[n].paints->stroke, where + ", stroke");
          expect_same_edge(sc.nodes[n].paints->edge.get(), was.nodes[n].paints->edge.get(), where + ", edge");
        }
        if (::testing::Test::HasFailure()) return;
      }
  }
}

TEST(OwnTime, EveryKindOfNodeIsAsInTheSceneWithoutItsOwnTime) {
  Package s(24);
  const auto out = clock(s);
  const auto g = s.group();
  const auto in = clock(s, g);
  const auto first = s.frames(10), second = s.frames(10), whole = s.frames(30);
  s.t().root = s.par({whole, s.seq({s.frames(5), first, second})});
  std::vector<std::uint32_t> kinds;
  const auto keep = [&](std::uint32_t n) {
    s.base(n, P::StrokeOpacity, constant({1}));
    s.base(n, P::StrokeWidth, constant({0.05}));
    kinds.push_back(n);
    return n;
  };
  const E v = s.b.param(0);
  keep(s.curve(g, v, sin(v * 3.0 + s.b.time()), 0, 2));                                 // of the time
  const auto trimmed = keep(s.curve(g, v, sin(v * 3.0 + value_of(s, out)), 0, 2));      // of a read
  s.tween(trimmed, P::TrimEnd, first, constant({0}), constant({1}));
  using V = S::PathVerb;
  keep(s.expr_path(g, path_verbs(std::vector<V>{V::MoveTo, V::LineTo}),
                   {value_of(s, in), s.b.constant(0), s.b.time() * 2.0, s.b.constant(1)}));
  const auto from = s.path(g, unit_square()), to = s.path(g, path_data({V::MoveTo, V::LineTo, V::LineTo, V::Close}, {0, 0, 2, 0, 1, 3}));
  s.base(to, P::Translation, expr({s.b.time().id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto turned = keep(s.mixture(g, from, to, second));
  s.tween(turned, P::Value, second, constant({0, 0}), constant({1, 0}));
  const auto holder = tracker(s, g);
  s.base(holder, P::Value, constant({0.25, -0.5}));
  s.step(holder, P::Value, whole, {(s.b.param(1) + s.b.param(4)).id, (s.b.param(2) * 0.5 + value_of(s, out)).id});
  S::StepTrailT st;
  for (std::uint32_t t = 0; t < s.pkg->composition->tracks.size(); ++t)
    if (s.pkg->composition->tracks[t]->node == holder) st.track = t;
  S::PathSourceUnion trail;
  trail.Set(std::move(st));
  keep(s.path2d(g, std::move(trail), "TracedPath"));
  const auto spun = keep(s.path(g, unit_square()));
  s.spring(spun, P::Angle, first, constant({2}), 60, 5);
  s.tween(spun, P::StrokeColor, second, from_current(), constant({1, 0, 0}));
  const auto stops = s.stop_list({{0, {1, 0, 0}}, {1, {0, 0, 1}}});
  const auto painted = s.gradient<S::LinearGradientT>(stops, {-1, 0, 0}, {1, 0, 0});
  s.tween(painted, P::GradientTo, second, constant({1, 0, 0}), constant({4, 0, 0}));
  s.paint_with(spun, true, painted);
  s.base(spun, P::FillOpacity, constant({1}));
  s.base(g, P::Translation, expr({s.b.time().id, value_of(s, out).id, s.b.constant(0).id}));
  kinds.push_back(g);

  expect_as_without(s, g, kinds, std::vector<std::uint32_t>{g});
}

// What paints in a layer and is worked out from other nodes: light from a form and lamps, one in the layer, one outside in a
// group that moves and one in a layer around, on a gradient; a field's sets; a net at rest that bends, in the layer and out of it; a switch
// whose drawings have paints and nets of their own; an image and a blurred picture that move by themselves; soft edges with
// places that move, colours and a grain, one of which lies on a net. In a group that moves, so that where a lamp is to a shape is not said by the layer alone.
TEST(OwnTime, EveryPaintIsAsInTheSceneWithoutItsLayersOwnTime) {
  for (const bool nested : {false, true}) {
    Package s(24);
    const auto out = clock(s), carrier = s.group(), around = s.group(carrier), g = s.group(around), side = s.group();
    const auto in = clock(s, g);
    const auto first = s.frames(10), second = s.frames(10), whole = s.frames(30);
    std::vector<std::uint32_t> spans{whole, s.seq({s.frames(5), first, second})};
    const E t = s.b.time(), zero = s.b.constant(0), one = s.b.constant(1);
    const auto moves = [&](std::uint32_t n, E x, E y) { s.base(n, P::Translation, expr({x.id, y.id, zero.id})); };
    const auto over = [&](std::uint32_t n, P property, std::uint32_t iv, std::vector<double> to) { s.tween(n, property, iv, from_current(), constant(std::move(to))); };
    moves(carrier, t * 2.0, zero), moves(side, zero, t * -1.5), moves(around, one, t);
    s.base(g, P::Angle, expr({(t * 0.7).id}));
    std::vector<std::uint32_t> kinds{g};
    const auto shape = [&] {
      const auto n = s.path(g, unit_square());
      s.base(n, P::FillOpacity, constant({1})), s.base(n, P::StrokeOpacity, constant({1})), s.base(n, P::StrokeWidth, constant({0.05}));
      kinds.push_back(n);
      return n;
    };
    const auto stops = s.stop_list({{0, {1, 1, 0.8}}, {1, {0.1, 0.1, 0.3}, 0}}), within = s.stop_list({{0, {1, 0, 0}}, {1, {0, 0, 1}}}, g);
    over(stops + 1, P::StopOffset, second, {0.4}), over(within + 1, P::FillColor, first, {0, 1, 0});

    // Light: the lamps, two forms, one of which stands outside with its marks, and their lights.
    const std::vector<std::uint32_t> lamps{s.form_lamp({1, 1, 2}, side), s.form_lamp({-1, 0, 1}, g), s.form_lamp({0, 2, 1}, around),
                                           s.form_lamp({0.5, 0.5, 0.7}, side, S::FormLampKind::Far)};
    for (const auto lamp : lamps) {
      s.base(lamp, P::LampReach, constant({3})), s.base(lamp, P::LightGain, constant({1}));
      over(lamp, P::Translation, first, {-1, 1, 1.5}), over(lamp, P::LightGain, second, {0.5}), over(lamp, P::LampReach, whole, {5});
      over(lamp, P::FillColor, second, {1, 0.5, 0.2});
    }
    for (const bool inside : {true, false}) {
      S::FormPieceT limb, cheek;
      limb.from = 0, limb.to = 1;
      cheek.shape = S::FormShape::Swell, cheek.from = 2;
      const std::uint32_t up = inside ? g : side;
      const auto form = s.form({zero.id, zero.id, zero.id, one.id, sin(t * 3.0).id, value_of(s, inside ? in : out).id, zero.id, s.b.constant(0.4).id, zero.id,
                                zero.id, s.b.constant(-0.2).id, one.id}, {limb, cheek}, up);
      over(form, P::FormMelt, first, {0.4});
      const auto skin = s.form_paint(form, {0.6, 0.4, 0.3}, up);
      over(skin, P::FillColor, second, {0.2, 0.2, 0.9});
      for (const auto lamp : lamps) {
        const auto light = s.form_light(skin, lamp, lamp == lamps[1] ? within : stops, 0.2, 0.1);
        over(light, P::LightAt, second, {0.6}), over(light, P::LightShadowed, whole, {0.8});
        s.pkg->composition->nodes[light]->kind.AsFormLight()->on_base = lamp == lamps[2];
      }
      // A gradient under them, that moves: in the shape's coordinates, and in its box as it is drawn.
      over(skin, P::Shade, first, {0.5, 0.4, 0.6});
      const auto dyed = s.gradient<S::LinearGradientT>(stops, {0, 0, 0}, {1, 0, 0});
      over(dyed, P::GradientTo, first, {2, 1, 0});
      S::FormPaintT& paint = *s.pkg->composition->nodes[skin]->kind.AsFormPaint();
      paint.base = std::make_unique<S::PaintUseT>();
      paint.base->node = dyed, paint.base->unit = inside ? S::PaintUnit::User : S::PaintUnit::Box;
      // Two limbs before it, one in the layer and one outside, with marks that move, each fading in a group; one lies on the form.
      paint.shadow_reach = 3, paint.shadow_softness = 0.2;
      for (const std::uint32_t from : {g, side}) {
        const auto held = s.group(from), arm = s.group(held);
        S::FormPieceT bone;
        bone.from = 0, bone.to = 1;
        const auto bones = s.form({zero.id, one.id, one.id, s.b.constant(0.3).id, sin(t * 2.0).id, one.id, value_of(s, from == g ? in : out).id, s.b.constant(0.2).id}, {bone}, arm);
        over(arm, P::Translation, second, {0.5, 1, 0.25}), over(held, P::Opacity, first, {0.5}), over(arm, P::LayerOpacity, whole, {0.3});
        S::FormCasterT& by = s.cast(skin, arm, bones);
        by.raise = 0.1, by.lies = from == g;
      }
      s.paint_with(shape(), true, skin, S::PaintUnit::User, std::array<double, 6>{0.5, 0, 0, 0.5, 0.1, 0});
    }
    // A field in the layer, and one outside.
    std::vector<std::uint32_t> fields;
    for (const std::uint32_t up : {g, side}) {
      const auto field = fields.emplace_back(s.field_paint(stops, {4, 4}, up));
      const auto a = s.field_set(field, line_data(8, 4, 1), {-100, 100}, 1), b = s.field_set(field, line_data(8, 4, 3), {-100, 100}, 0);
      over(a, P::FieldWeight, whole, {0}), over(b, P::FieldWeight, whole, {1});
      over(field, P::FieldOffset, first, {0.5}), over(field, P::FieldSoftness, second, {1});
    }
    const auto lit = shape();
    s.paint_with(lit, true, fields[0]), s.paint_with(lit, false, fields[1], S::PaintUnit::Box);
    // Nets that bend by the time and by what they read.
    const auto net = [&](std::uint32_t up, E bent) {
      return s.rest_mesh({-1, -1, 1, -1, 1, 1, -1, 1}, {0, 1, 2, 0, 2, 3},
                         {{linear_data(4, {-1, 1, 1, -1, -1, -1, 1, 1}), {one, zero, zero, one}}, {linear_data(4, {0, 0, 1, 1}), {bent, zero}}}, up);
    };
    const auto bends = net(g, value_of(s, out)), apart = net(side, t * 0.5);
    const auto shade = s.gradient<S::LinearGradientT>(stops, {0, 0, 0}, {1, 0, 0});
    over(shade, P::GradientTo, first, {3, 1, 0});
    const auto photo = s.image_paint(image_data(2, 1, {255, 0, 0, 255, 0, 0, 255, 255}));
    over(photo, P::Translation, first, {1, 0, 0}), over(photo, P::Angle, second, {2});
    const auto cloth = shape(), flag = shape();
    s.lies_on(cloth, bends), s.lies_on(flag, apart);
    s.paint_with(cloth, true, shade, S::PaintUnit::Rest), s.paint_with(cloth, false, photo, S::PaintUnit::Rest);
    s.paint_with(flag, true, fields[1], S::PaintUnit::Rest);
    for (const auto& [node, up] : {std::pair{lit, g}, std::pair{cloth, side}, std::pair{flag, side}}) {
      const auto e = s.edge(0.2, {{-1, 0, 0.5}, {1, 0, 2}}, up);
      over(e, P::EdgeSoftness, first, {0.6}), over(e + 1, P::Translation, second, {-1, 1, 0}), over(e + 2, P::EdgeSoftness, whole, {0.1});
      s.base(e, P::Grain, expr({(t * 0.5).id}));
      S::EdgeT& edge = s.edge_with(node, e);
      edge.stops = within;
      edge.grain = std::make_unique<S::PaintUseT>();
      edge.grain->node = photo;
    }
    // A head of three drawings: the path's own paint, a paint and a net of its own.
    std::vector<S::PathSourceUnion> k(3);
    for (auto& u : k) {
      S::PathResourceT r;
      r.data = std::make_unique<S::ResourceRef>(s.ref(unit_square()));
      u.Set(std::move(r));
    }
    const auto head = s.path_switch(g, std::move(k));
    kinds.push_back(head);
    s.lies_on(head, bends);
    s.paint_with(head, true, shade, S::PaintUnit::Rest);
    auto& alternates = s.pkg->composition->nodes[head]->kind.AsPath2D()->source.AsPathSwitch()->alternates;
    alternates[1]->fill_paint = std::make_unique<S::PaintUseT>();
    alternates[1]->fill_paint->node = fields[1];
    alternates[2]->rest = apart;
    s.base(head, P::Choice, constant({1}));
    for (const auto& [from, choice] : {std::pair{4, 2}, std::pair{9, 3}, std::pair{15, 1}, std::pair{20, 2}}) {
      const auto iv = s.frames(0);
      spans.push_back(s.seq({s.frames(from), iv}));
      s.tween(head, P::Choice, iv, constant({double(choice)}), constant({double(choice)}));
    }
    // A shape's own shadow, blurred and turned from outside.
    const auto shadow = s.soft_picture(lit, {0.1, 0.1}, false, false, side);
    over(shadow, P::BlurSigma, first, {0.4, 0.2}), over(shadow, P::Angle, second, {1});
    kinds.push_back(s.whole_picture(g, shadow));
    s.t().root = s.par(spans);

    if (nested) hold(s, around, 4), own_time(s, around, t * 0.8 + 0.1);
    expect_as_without(s, g, kinds, {around, g});
    if (HasFailure()) return;
  }
}

// What stands off a card has its place in the scene (reads.h sheets_of), and so what is above both of them counts, at the time of
// the form that it lights or shades.
TEST(OwnTime, OnACardAFormIsLitByWhatStandsOffItAsInTheSceneWithoutItsTime) {
  Package s(24);
  s.camera();
  const auto stage = s.group(), card = s.group(stage, S::Embedding::PlanarInWorld), g = s.group(card), arm = s.group(stage);
  const E t = s.b.time(), zero = s.b.constant(0), one = s.b.constant(1);
  s.base(stage, P::Translation, expr({(t * 2.0).id, t.id, zero.id}));
  const auto lamp = s.form_lamp({1, 1, 2}, stage);
  s.base(arm, P::Translation, constant({1, 0, 0.5}));
  const auto bones = s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}});
  const auto paint = s.form_paint(s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}}), {0, 0, 1});
  s.base(s.form_light(paint, lamp, s.stop_list({{0, {1, 1, 0}}, {1, {1, 0, 0}, 0}})), P::LightShadowed, constant({1}));
  s.cast(paint, arm, bones);
  const auto n = s.path(g, unit_square());
  s.base(n, P::FillOpacity, constant({1})), s.paint_with(n, true, paint);
  s.t().root = s.frames(30);
  expect_as_without(s, g, {n}, {g});
}

// What shades it as far as its fill is there does so by its fill then, whether that alone moves outside the card or its place too.
TEST(OwnTime, OnACardAFormIsShadedByWhatFadesOffItAsInTheSceneWithoutItsTime) {
  for (const bool moves : {false, true}) {
    SCOPED_TRACE(moves);
    Package s(24);
    s.camera();
    const auto stage = s.group(), card = s.group(stage, S::Embedding::PlanarInWorld), g = s.group(card), arm = s.path(stage, unit_square());
    const E t = s.b.time(), zero = s.b.constant(0), one = s.b.constant(1);
    if (moves) s.base(arm, P::Translation, expr({(t * 2.0).id, t.id, zero.id}));
    s.base(arm, P::FillOpacity, expr({(1.0 - t * 0.5).id}));
    const auto bones = s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}});
    const auto paint = s.form_paint(s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}}), {0, 0, 1});
    s.base(s.form_light(paint, s.form_lamp({1, 1, 2}, stage), s.stop_list({{0, {1, 1, 0}}, {1, {1, 0, 0}, 0}})), P::LightShadowed, constant({1}));
    s.cast(paint, arm, bones).filled = true;
    const auto n = s.path(g, unit_square());
    s.base(n, P::FillOpacity, constant({1})), s.paint_with(n, true, paint);
    s.t().root = s.frames(30);
    expect_as_without(s, g, {n}, {g});
  }
}

// And by a far lamp that is a card itself: its direction is that of the layer's own time too.
TEST(OwnTime, AFarLampThatIsACardLightsALayerByItsDirectionThen) {
  Package s(24);
  s.camera();
  const auto g = s.group(0, S::Embedding::PlanarInWorld);
  const E t = s.b.time(), zero = s.b.constant(0), one = s.b.constant(1);
  const auto lamp = s.form_lamp({0, 0, 1}, 0, S::FormLampKind::Far);
  s.pkg->composition->nodes[lamp]->embedding = S::Embedding::PlanarInWorld;
  s.pkg->composition->nodes[lamp]->properties.clear();
  s.base(lamp, P::Translation, expr({(t * 2.0).id, t.id, one.id}));
  const auto paint = s.form_paint(s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}}), {0, 0, 1});
  s.form_light(paint, lamp, s.stop_list({{0, {1, 1, 0}}, {1, {1, 0, 0}, 0}}));
  const auto n = s.path(g, unit_square());
  s.base(n, P::FillOpacity, constant({1})), s.paint_with(n, true, paint);
  s.t().root = s.frames(30);
  expect_as_without(s, g, {n}, {g});
}

TEST(OwnTime, WhatStandsOutsideIsLitByALampInALayerWhereThatIsDrawn) {
  // The lamp goes round on threes, half as fast; a shape outside and one in another layer, which is late, have it where it
  // is at the time each of them is at.
  Package s(24);
  const E t = s.b.time(), zero = s.b.constant(0), one = s.b.constant(1);
  const auto torch = s.group(), late = s.group();
  hold(s, torch, 3), own_time(s, torch, t * 0.5);
  own_time(s, late, t - 0.25);
  s.base(torch, P::Translation, expr({(t * 4.0).id, zero.id, zero.id}));
  const auto lamp = s.form_lamp({0, 1, 2}, torch);
  s.base(lamp, P::LightGain, expr({t.id}));
  const auto paint = s.form_paint(s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}}), {0, 0, 1});
  s.form_light(paint, lamp, s.stop_list({{0, {1, 1, 0}}, {1, {1, 0, 0}, 0}}));
  const auto here = s.path(0, unit_square()), there = s.path(late, unit_square());
  for (const auto n : {here, there}) s.paint_with(n, true, paint), s.base(n, P::FillOpacity, constant({1}));
  s.t().root = s.frames(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const double F = FrameGrid::seconds(s.frame);
  for (std::int64_t f = 0; f < 24; ++f) {
    const EvaluatedScene sc = e->evaluate(f * s.frame);
    const auto lit = [&](std::uint32_t n, std::int64_t frame) {
      const double at = std::floor(double(frame) / 3) * 3 * F / 2;
      const auto& l = sc.nodes[n].paints->fill->form->lights[0];
      EXPECT_NEAR(l.lamp[0], 4 * at, 1e-9) << f << " " << n;
      EXPECT_NEAR(l.gain, at, 1e-9) << f << " " << n;
    };
    lit(here, f), lit(there, f - 6);
  }
}

/// What keeps a time of its own of a layer that stands before the camera (package.fbs Node.world): the layer, a group that
/// holds it, or one inside it.
enum class Keeps { Layer, Around, Inside };
/// Of `where`, the one that does.
struct Standing {
  std::uint32_t around = 0, layer = 0, inside = 0;
  std::uint32_t at(Keeps where) const { return where == Keeps::Layer ? layer : where == Keeps::Around ? around : inside; }
};
/// A camera 20 ahead of the origin's plane, where its frame is 8 high, and a view group.
struct Before {
  Package& s;
  std::uint32_t camera, view;
  std::vector<std::uint32_t> spans;
  explicit Before(Package& s) : s(s), camera(s.camera()), view(s.group()) {
    s.base(camera, P::VerticalFov, constant({2 * std::atan(4.0 / 20)}));
    s.base(camera, P::Translation, constant({0, 0, 20}));
    s.pkg->composition->view_group = view;
  }
  std::uint32_t span(std::int64_t from, std::int64_t length) {
    const auto iv = s.frames(length);
    spans.push_back(from ? s.seq({s.frames(from), iv}) : iv);
    return iv;
  }
  void entry(std::uint32_t layer, S::Stands stands, std::int64_t moment, bool as_seen = false) {
    auto e = std::make_unique<S::WorldLayerT>();
    e->stands = stands, e->as_seen = as_seen;
    e->laid_out_at = std::make_unique<S::TimeAnchor>(start(span(moment, 1)));
    s.pkg->composition->nodes[layer]->world.push_back(std::move(e));
  }
  /// One that is laid out at frame `moment` of its time, and stands in the world where its WorldChoice is 1.
  Standing standing(std::int64_t moment) {
    Standing out;
    out.around = s.group(view), out.layer = s.group(out.around), out.inside = s.group(out.layer);
    entry(out.layer, S::Stands::World, moment);
    return out;
  }
};

TEST(OwnTime, AFormInALayerOfTheWorldIsLitByALampInAnotherAsThatStandsAtTheFormsTime) {
  // The lamp's layer comes nearer and is flat from half a second on, half as fast and late; the forms' layers go away, one in
  // the film's time, one late, one on threes. Beside it a scene without own times, where each form has a lamp for itself and
  // the times are written into what moves them.
  struct Time {
    std::function<void(Package&, std::uint32_t)> keep;
    std::function<E(E)> written;
    std::int64_t first;  // the frame at which it is 0
  };
  const Time times[] = {{[](Package&, std::uint32_t) {}, [](E t) { return t; }, 0},
                        {[](Package& s, std::uint32_t n) { own_time(s, n, s.b.time() - 0.5); }, [](E t) { return t - 0.5; }, 12},
                        {[](Package& s, std::uint32_t n) { hold(s, n, 3); }, [](E t) { return floor(t * 8.0) / 8.0; }, 0}};
  const auto of_lamp = [](E t) { return (t - 0.25) * 0.5; };
  constexpr std::int64_t kFrames = 48, kLater = 6;  // the lamp's time is 0 a quarter of a second after its reader's
  for (const Keeps lamps : {Keeps::Layer, Keeps::Around, Keeps::Inside})
    for (const Keeps forms : {Keeps::Layer, Keeps::Around, Keeps::Inside}) {
      const auto make = [&](bool written, std::vector<std::uint32_t>& lit) {
        Package s(24);
        Before w(s);
        w.span(0, kFrames);
        // It is only where they are laid out that the camera counts.
        s.tween(w.camera, P::Translation, w.span(24, 20), constant({0, 0, 20}), constant({3, 1, 17}));
        const E zero = s.b.constant(0), one = s.b.constant(1);
        const auto put = [&](std::uint32_t n, E x, double y, double z) { s.base(n, P::Translation, expr({x.id, s.b.constant(y).id, s.b.constant(z).id})); };
        const auto stops = s.stop_list({{0, {1, 1, 0}}, {1, {1, 0, 0}}});
        // `of_layer`, `t`: the time of the layer and of what is in it.
        const auto lamp_layer = [&](E of_layer, E t, std::int64_t moment) {
          const auto l = w.standing(moment);
          w.entry(l.layer, S::Stands::Flat, moment);
          s.base(l.layer, P::WorldChoice, expr({(floor(min(max(of_layer * 2.0, zero), one)) + 1.0).id}));
          s.base(l.layer, P::Distance, expr({(of_layer * -2.0 + 10.0).id}));
          put(l.inside, t * 4.0, 1, 0.5), s.base(l.inside, P::Scale, constant({3, 3, 1}));
          const auto lamp = s.form_lamp({1, 0.5, 2}, l.inside), sun = s.form_lamp({3, 0, 4}, l.inside, S::FormLampKind::Far);
          s.base(lamp, P::LampReach, expr({(t + 2.0).id})), s.base(lamp, P::LightGain, expr({(t + 1.0).id}));
          return std::pair{l, std::array{lamp, sun}};
        };
        const auto form = [&](E of_layer, E t, std::int64_t moment, const std::array<std::uint32_t, 2>& by) {
          const auto l = w.standing(moment);
          s.base(l.layer, P::WorldChoice, constant({1})), s.base(l.layer, P::Distance, expr({(of_layer * 3.0 + 25.0).id}));
          put(l.inside, t, 0, 0);
          const auto paint = s.form_paint(s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}}), {0, 0, 1});
          for (const auto lamp : by) s.form_light(paint, lamp, stops);
          lit.push_back(s.path(l.inside, unit_square()));
          s.base(lit.back(), P::FillOpacity, constant({1})), s.paint_with(lit.back(), true, paint);
          return l;
        };
        const E t = s.b.time();
        std::optional<std::array<std::uint32_t, 2>> shared;
        if (!written) {
          const auto [l, by] = lamp_layer(t, t, 0);
          own_time(s, l.at(lamps), of_lamp(t)), shared = by;
        }
        for (const Time& time : times) {
          if (!written) {
            time.keep(s, form(t, t, 0, *shared).at(forms));
            continue;
          }
          const E at = time.written(t), of = of_lamp(at);
          const bool inside = lamps == Keeps::Inside;  // and its layer keeps the film's
          form(at, at, time.first, lamp_layer(inside ? at : of, of, time.first + (inside ? 0 : kLater)).second);
        }
        s.t().root = s.par(w.spans);
        return build(s);
      };
      std::vector<std::uint32_t> n, m;
      const auto built = make(false, n), plain = make(true, m);
      ASSERT_TRUE(built && plain);
      const auto e = evaluator(*built), want = evaluator(*plain);
      ASSERT_TRUE(e && want);
      for (std::int64_t f = 0; f < kFrames; ++f) {
        std::set<double> places;
        const EvaluatedScene got = e->evaluate(e->grid().frame_start(f)), was = want->evaluate(want->grid().frame_start(f));
        for (std::size_t k = 0; k < n.size(); ++k) {
          const std::string where = "frame " + std::to_string(f) + ", form " + std::to_string(k) + ", kept by " + std::to_string(int(lamps)) + " and " + std::to_string(int(forms));
          const auto &a = got.nodes[n[k]].paints->fill->form->lights, &b = was.nodes[m[k]].paints->fill->form->lights;
          ASSERT_TRUE(a.size() == 2 && b.size() == 2) << where;
          for (std::size_t l = 0; l < 2; ++l) {
            for (std::size_t c = 0; c < 3; ++c) ASSERT_NEAR(a[l].lamp[c], b[l].lamp[c], 1e-9) << where << ", light " << l;
            ASSERT_NEAR(a[l].reach, b[l].reach, 1e-9) << where;
            ASSERT_NEAR(a[l].gain, b[l].gain, 1e-9) << where;
          }
          places.insert(a[0].lamp[0]);
        }
        EXPECT_EQ(places.size(), f % 3 ? 3u : 2u) << f;  // each has it where it is at a time of its own
      }
    }
}

TEST(OwnTime, AFormInALayerOfTheWorldIsLitAsInTheSceneWithoutItsLayersTime) {
  // The camera moves and turns, before it a second entry begins as the first is seen, and the lamps move by clips: one lies in
  // the form's layer, one in another that comes nearer and one flat. And the same of layers on planes that turn meanwhile.
  for (const auto& [where, planes] : {std::pair{Keeps::Layer, false}, {Keeps::Around, false}, {Keeps::Inside, false}, {Keeps::Layer, true}, {Keeps::Around, true}, {Keeps::Inside, true}}) {
    Package s(24);
    Before w(s);
    const auto whole = w.span(0, 30), first = w.span(3, 10), second = w.span(12, 12);
    s.tween(w.camera, P::Translation, whole, constant({0, 0, 20}), constant({4, 1, 16}));
    s.tween(w.camera, P::Angle, second, constant({0}), constant({0.2}));
    s.tween(w.view, P::Translation, first, constant({0, 0, 0}), constant({1, 0.5, 0}));
    const auto over = [&](std::uint32_t n, P property, std::uint32_t iv, std::vector<double> to) { s.tween(n, property, iv, from_current(), constant(std::move(to))); };
    std::vector<Standing> layers;
    for (const double distance : {12.0, 7.0}) {
      const auto l = layers.emplace_back(w.standing(2));
      s.base(l.layer, P::WorldChoice, constant({1})), s.base(l.layer, P::Distance, constant({distance}));
      over(l.layer, P::Distance, first, {distance + 4});
      if (planes) {
        const auto turn = [](double by) { return constant({std::sin(by), 0, 0, std::cos(by)}); };
        s.pkg->composition->nodes[l.layer]->world[0]->plane = S::LayerPlane::InPlan;
        s.base(l.layer, P::PlaneTurn, turn(-0.7)), s.tween(l.layer, P::PlaneTurn, first, turn(-0.7), turn(-0.4 - distance / 100));
      } else {
        w.entry(l.layer, S::Stands::World, 14, true);
        s.tween(l.layer, P::WorldChoice, w.span(14, 0), constant({1}), constant({2}));
      }
      over(l.around, P::Translation, second, {0.5, 1, 0}), over(l.inside, P::Angle, whole, {1});
    }
    const std::vector<std::uint32_t> lamps{s.form_lamp({1, 1, 2}, layers[0].inside), s.form_lamp({-1, 0, 1}, layers[1].inside),
                                           s.form_lamp({3, 0, 4}, layers[1].inside, S::FormLampKind::Far), s.form_lamp({0, 2, 1}, w.view)};
    for (const auto lamp : lamps) s.base(lamp, P::LampReach, constant({3})), over(lamp, P::Translation, first, {-1, 1, 1.5}), over(lamp, P::LampReach, second, {5});
    const E zero = s.b.constant(0), one = s.b.constant(1);
    const auto paint = s.form_paint(s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}}), {0, 0, 1});
    const auto stops = s.stop_list({{0, {1, 1, 0}}, {1, {1, 0, 0}, 0}});
    for (const auto lamp : lamps) s.form_light(paint, lamp, stops);
    const auto n = s.path(layers[0].inside, unit_square());
    s.base(n, P::FillOpacity, constant({1})), s.paint_with(n, true, paint);
    s.t().root = s.par(w.spans);
    const auto g = layers[0].at(where);
    expect_as_without(s, g, {n}, {g});
    if (HasFailure()) return;
  }
}

/// The change of one shape into the other over `iv`.
std::uint32_t change(Package& s, std::uint32_t from, std::uint32_t to, std::uint32_t iv) {
  const auto n = s.mixture(0, from, to, iv);
  s.tween(n, P::Value, iv, constant({0, 0}), constant({1, 0}));
  return n;
}
auto wide_square() {  // of half width 3
  return path_data(std::vector<S::PathVerb>{S::PathVerb::MoveTo, S::PathVerb::LineTo, S::PathVerb::LineTo, S::PathVerb::LineTo,
                                            S::PathVerb::Close}, {-3, -1, 3, -1, 3, 1, -3, 1});
}
double right_of(const EvaluatedScene& sc, std::uint32_t n) {
  double right = -1e9;
  if (const auto& path = sc.nodes[n].geometry.path)
    for (std::size_t k = 0; k < path->points.size(); k += 2) right = std::max(right, path->points[k]);
  return right;
}

TEST(OwnTime, AChangeOfShapeFromAThingWhoseTimeIsSaidByAnotherIsMadeAfterThatOne) {
  // The first change turns a square of half width 1 into one of 3, and the layer's time is how wide it is. The second takes
  // its source from that layer: where its own begins, the source is drawn as at 3 s.
  Package s(24);
  s.camera();
  const auto one = s.frames(12), two = s.frames(12);
  s.t().root = s.seq({one, two});
  const auto small = s.path(0, unit_square()), large = s.path(0, wide_square()), late = s.group();
  const auto from = square(s, late, s.b.time() * 10.0), to = s.path(0, unit_square());
  const auto second = change(s, from, to, two), first = change(s, small, large, one);
  own_time(s, late, read(s, first, C::PointsBox, 3));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(12 * s.frame);
  EXPECT_NEAR(e->time_of(from, sc), 3 * kFlicksPerSecond, 2);
  EXPECT_NEAR(right_of(sc, second), 31, 1e-6);

  // A step that reads what is in the layer finds it as that change has the layer's time, and one in it doesn't ask for its time.
  for (const bool inside : {true, false}) {
    const auto step = tracker(s, inside ? late : 0);
    s.base(step, P::Value, constant({0, 0}));
    s.step(step, P::Value, two, {read(s, from, C::World, 12, P::Translation, false, inside ? late : 0xFFFFFFFFu).id, s.b.param(2).id});
    const auto shows = square(s, 0, value_of(s, step));
    const auto stepped = build(s);
    ASSERT_TRUE(stepped);
    if (!inside) EXPECT_NEAR(evaluator(*stepped)->evaluate(20 * s.frame).nodes[shows].world[12], 30, 1e-6);
  }
}

TEST(OwnTime, AChangeOfShapeFromAThingThatFollowsAnotherAtATimeOfItsOwnIsMadeAfterThatOne) {
  // The source of the second is in a layer that shows what is a second and a half ahead. There a clip has been, by which it
  // follows the first; at the scene's own time that hasn't begun.
  Package s(24);
  s.camera();
  const auto one = s.frames(12), two = s.frames(12), three = s.frames(12);
  s.t().root = s.seq({one, two, three});
  const auto small = s.path(0, unit_square()), large = s.path(0, wide_square()), early = s.group();
  const auto from = s.path(early, unit_square()), to = s.path(0, unit_square());
  const auto second = change(s, from, to, two), first = change(s, small, large, one);
  own_time(s, early, s.b.time() + 1.5);
  const auto still = s.b.constant(0);
  go(s, from, P::Translation, three, {{still, read(s, first, C::PointsBox, 3) * 10.0}, {still, still}, {still, still}});
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(12 * s.frame);
  EXPECT_NEAR(sc.nodes[from][P::Translation][0], 30, 1e-9);
  EXPECT_NEAR(right_of(sc, second), 31, 1e-6);
}

// ------------------------------------------------------------------ random scenes, against a second evaluator

/// A scene of points along a line, evaluated twice: by the engine, and here from the schema's words alone, recursively and
/// with nothing kept but the steps' samples.
struct Toy {
  enum class State { Shown, Limit, Steps };  // S3, S1, S2 (scene.h)
  struct At {
    std::int64_t t = 0;
    State state = State::Shown;
  };
  struct Read {
    std::uint32_t node = 0;
    bool world = false;
  };
  struct Node {
    std::int32_t parent = -1;
    // x = a + b * time + c * read, or a clip of it over [from, to) frames
    double a = 0, b = 0, c = 0;
    std::optional<Read> read;
    enum class Clip { None, Tween, Step } clip = Clip::None;
    std::int64_t from = 0, to = 0;
    std::optional<Read> start, end;  // a Tween's: captured, live; a Step's `end`
    double gain = 0;
    // time of its own
    std::optional<double> hold;
    std::optional<std::array<double, 3>> own;  // p * time + q + r * read
    std::uint32_t own_read = 0;
  };
  std::vector<Node> nodes;
  std::int64_t frame = 0;
  std::vector<std::vector<double>> samples;
  bool ahead = false;  // a step needed a sample past the frame that is being made
  bool lacks = false;  // a time was asked for that is said by such a one

  bool opens(std::uint32_t n) const { return nodes[n].hold || nodes[n].own; }
  std::int32_t domain(std::int32_t n) const {
    while (n >= 0 && !opens(std::uint32_t(n))) n = nodes[std::size_t(n)].parent;
    return n;
  }
  static double seconds(std::int64_t t) { return double(t) / double(kFlicksPerSecond); }

  double value_own(std::uint32_t d, At at) {
    const Node& n = nodes[d];
    double r = 0;
    if ((*n.own)[2] != 0) {
      const At there = carried(n.parent, std::int32_t(n.own_read), at);
      if (!made(n.own_read, there)) return lacks = true, 0;
      r = value(n.own_read, there);
    }
    return (*n.own)[0] * seconds(at.t) + (*n.own)[1] + (*n.own)[2] * r;
  }
  std::int64_t own(std::uint32_t d, At at) { return std::int64_t(std::nearbyint(value_own(d, at) * double(kFlicksPerSecond))); }
  At through(std::uint32_t d, At in) {
    if (!nodes[d].own) return in;
    const std::int64_t t = own(d, in);
    if (in.state == State::Shown) return {t};
    if (in.state == State::Steps) return {t, t == in.t ? State::Steps : State::Shown};
    const std::int64_t w = own(d, {in.t - 1});
    if (std::abs(t - w) > kFlicksPerSecond / 1000) return {w + 1, State::Limit};
    return {t, t <= w ? State::Shown : State::Limit};
  }
  /// The instant at which a reader in `from`'s domain, at `at`, sees node `to`.
  At carried(std::int32_t from, std::int32_t to, At at) {
    std::vector<std::uint32_t> chain;
    std::vector<std::int32_t> around{-1};
    for (std::int32_t d = domain(from); d >= 0; d = domain(nodes[std::size_t(d)].parent)) around.push_back(d);
    for (std::int32_t d = domain(to); std::ranges::find(around, d) == around.end(); d = domain(nodes[std::size_t(d)].parent))
      chain.insert(chain.begin(), std::uint32_t(d));
    std::ptrdiff_t held = -1;
    for (std::size_t k = 0; k < chain.size(); ++k)
      if (nodes[chain[k]].hold) held = std::ptrdiff_t(k);
    if (held >= 0) {
      std::int64_t f = std::int64_t(std::floor(double(at.t) / double(frame)));
      if (at.state == State::Limit && f * frame == at.t) --f;
      const double by = *nodes[chain[std::size_t(held)]].hold;
      const std::int64_t t = std::int64_t(std::floor(double(f) / by) * by) * frame;
      at = {t, at.state == State::Steps && t == at.t ? State::Steps : State::Shown};
    }
    for (const std::uint32_t d : chain) at = through(d, at);
    return at;
  }

  double read_at(const Read& r, std::uint32_t reader, At at) {
    if (!r.world) return value(r.node, carried(std::int32_t(reader), std::int32_t(r.node), at));
    double x = 0;
    for (std::int32_t n = std::int32_t(r.node); n >= 0; n = nodes[std::size_t(n)].parent)
      x += value(std::uint32_t(n), carried(std::int32_t(reader), n, at));
    return x;
  }
  double base(std::uint32_t i, At at) {
    const Node& n = nodes[i];
    return n.a + n.b * seconds(at.t) + (n.read ? n.c * read_at(*n.read, i, at) : 0);
  }
  double value(std::uint32_t i, At at) {
    const Node& n = nodes[i];
    const std::int64_t t0 = n.from * frame, t1 = n.to * frame;
    if (n.clip == Node::Clip::None || at.t < t0 || (at.t == t0 && at.state != State::Shown)) return base(i, at);
    const bool over = at.t >= t1;
    if (n.clip == Node::Clip::Tween) {
      const double from = n.start ? read_at(*n.start, i, {t0, State::Steps}) : base(i, {t0, State::Steps});
      const double to = n.a + n.gain * read_at(*n.end, i, over ? At{t1, State::Limit} : at);
      return from + (to - from) * (over ? 1.0 : double(at.t - t0) / double(t1 - t0));
    }
    // Between two samples a step's are mixed, as its track plays them.
    const auto& v = samples[i];
    const std::int64_t into = over ? t1 - t0 : at.t - t0, k = into / frame;
    const double part = double(into - k * frame) / double(frame);
    const std::size_t last = std::size_t(k) + (part > 0 ? 1 : 0);
    if (last == 0 && v.empty()) return base(i, {t0, State::Steps});
    if (last >= v.size()) return ahead = true, 0;
    return part > 0 ? v[std::size_t(k)] + (v[std::size_t(k) + 1] - v[std::size_t(k)]) * part : v[std::size_t(k)];
  }
  /// Its nodes, for a message.
  std::string text() const {
    std::ostringstream out;
    const auto of = [](const Read& r) { return (r.world ? "world of " : "x of ") + std::to_string(r.node); };
    for (std::size_t i = 1; i < nodes.size(); ++i) {
      const Node& n = nodes[i];
      out << "\n  " << i << " in " << n.parent << ": " << n.a << " + " << n.b << " t";
      if (n.read) out << " + " << n.c << " " << of(*n.read);
      if (n.clip != Node::Clip::None) {
        out << (n.clip == Node::Clip::Step ? "; steps " : "; goes ") << n.from << " to " << n.to << " by " << n.gain << " "
            << of(*n.end);
        if (n.start) out << " from " << of(*n.start);
      }
      if (n.hold) out << "; held " << *n.hold;
      if (n.own) out << "; at " << (*n.own)[0] << " t + " << (*n.own)[1] << " + " << (*n.own)[2] << " x of " << n.own_read;
    }
    return out.str();
  }
  /// Whether the samples are made that node `i` can take at `at`, whether it is a clip that holds there or not.
  bool made(std::uint32_t i, At at) {
    const Node& n = nodes[i];
    if (n.clip == Node::Clip::Step) {
      const std::int64_t into = std::min(at.t, n.to * frame) - n.from * frame;
      if (into > 0 && std::size_t((into + frame - 1) / frame) >= samples[i].size()) return false;
    }
    return (!n.read || made(*n.read, i, at)) && (n.clip != Node::Clip::Tween || made(*n.end, i, at));
  }
  /// The same of what `reader` reads there, and of what says at which times it finds it.
  bool made(const Read& r, std::uint32_t reader, At at) {
    for (std::int32_t n = std::int32_t(r.node); n >= 0; n = r.world ? nodes[std::size_t(n)].parent : -1) {
      const bool before = std::exchange(lacks, false);
      const At there = carried(std::int32_t(reader), n, at);
      if (std::exchange(lacks, before) || !made(std::uint32_t(n), there)) return false;
    }
    return true;
  }

  /// The nodes that `i`'s value can be made of at one instant, and what says at which times they are; `once`: what a clip
  /// takes once too; `steps`: and what its steps are made of.
  std::set<std::uint32_t> reached(std::uint32_t i, bool once, bool steps) const {
    std::set<std::uint32_t> out;
    std::vector<std::uint32_t> stack{i};
    const auto take = [&](const std::optional<Read>& r) {
      for (std::int32_t n = r ? std::int32_t(r->node) : -1; n >= 0; n = r->world ? nodes[std::size_t(n)].parent : -1)
        if (out.insert(std::uint32_t(n)).second) stack.push_back(std::uint32_t(n));
    };
    while (!stack.empty()) {
      const std::uint32_t k = stack.back();
      stack.pop_back();
      take(nodes[k].read);
      if (steps || nodes[k].clip != Node::Clip::Step) take(nodes[k].end);
      if (once) take(nodes[k].start);
      for (std::int32_t d = domain(std::int32_t(k)); d >= 0; d = domain(nodes[std::size_t(d)].parent))
        if (nodes[std::size_t(d)].own && (*nodes[std::size_t(d)].own)[2] != 0) take(Read{nodes[std::size_t(d)].own_read});
    }
    return out;
  }
  bool circle(bool once) const {
    for (std::uint32_t i = 0; i < nodes.size(); ++i)
      if (reached(i, once, false).contains(i)) return true;
    return false;
  }

  /// The samples: the steps of a domain whole before those of a domain that can reach them, and of domains that can reach
  /// one another frame by frame, in a frame in node order. What isn't made then is taken as the frame before shows it.
  void bake() {
    samples.assign(nodes.size(), {});
    std::map<std::int32_t, std::set<std::int32_t>> reach;  // by domain
    std::vector<std::uint32_t> steps;
    for (std::uint32_t i = 0; i < nodes.size(); ++i)
      if (nodes[i].clip == Node::Clip::Step) steps.push_back(i);
    for (const std::uint32_t i : steps) {
      const auto all = reached(i, true, true);
      for (const std::uint32_t k : steps)
        if (k == i || all.contains(k)) reach[domain(std::int32_t(i))].insert(domain(std::int32_t(k)));
    }
    for (const auto& [by, _] : reach)
      for (auto& [d, to] : reach)
        if (to.contains(by)) to.insert(reach[by].begin(), reach[by].end());
    std::set<std::int32_t> done;
    while (done.size() < reach.size())
      for (const auto& [d, to] : reach) {
        const auto together = [&](std::int32_t x) { return x == d || (to.contains(x) && reach[x].contains(d)); };
        if (done.contains(d) || !std::ranges::all_of(to, [&](std::int32_t x) { return done.contains(x) || together(x); })) continue;
        for (std::int64_t k = 1; k <= 32; ++k)
          for (const std::uint32_t i : steps)
            if (together(domain(std::int32_t(i))) && nodes[i].from < k && k <= nodes[i].to) step(i, k);
        for (const auto& [x, _] : reach)
          if (together(x)) done.insert(x);
      }
  }
  void step(std::uint32_t i, std::int64_t k) {
    const Node& n = nodes[i];
    if (samples[i].empty()) {
      samples[i].push_back(base(i, {n.from * frame, State::Steps}));
      ahead = ahead || lacks;
    }
    At at{k * frame, k == n.to ? State::Limit : State::Shown};
    if (!made(*n.end, i, at)) {
      at = {(k - 1) * frame};
      ahead = ahead || !made(*n.end, i, at);
    }
    samples[i].push_back(samples[i].back() * 0.5 + n.gain * read_at(*n.end, i, at));
  }
};

TEST(OwnTime, RandomScenesAreAsASecondEvaluatorFindsThem) {
  int compared = 0, domains = 0, circles = 0, behind = 0;
  for (std::uint32_t seed = 0; seed < 600; ++seed) {
    std::mt19937_64 rng(seed);
    const auto below = [&](std::uint64_t n) { return std::uint32_t(rng() % n); };
    const auto pick = [&](std::initializer_list<double> v) { return v.begin()[below(v.size())]; };
    Toy toy;
    constexpr std::int64_t kFrames = 24;
    Package s(24);
    toy.frame = s.frame;
    toy.nodes.emplace_back();  // the root
    std::vector<std::uint32_t> spans{s.frames(kFrames)};
    const std::uint32_t count = 4 + below(9);
    for (std::uint32_t i = 1; i < count; ++i) {
      Toy::Node n;
      n.parent = std::int32_t(below(i));
      n.a = pick({0, 1, -2, 0.5}), n.b = pick({0, 1, -3});
      const auto a_read = [&] { return Toy::Read{below(i), below(2) == 0}; };
      if (below(2)) n.read = a_read(), n.c = pick({1, -0.5});
      switch (below(4)) {
        case 0: n.clip = Toy::Node::Clip::Tween; break;
        case 1: n.clip = Toy::Node::Clip::Step; break;
        default: break;
      }
      if (n.clip != Toy::Node::Clip::None) {
        n.from = below(16), n.to = n.from + 1 + below(8);
        n.end = a_read(), n.gain = pick({1, 0.25});
        if (n.clip == Toy::Node::Clip::Tween && below(2)) n.start = a_read();
      }
      if (below(3) == 0) n.hold = double(1 + below(4));
      if (below(3) == 0) {
        n.own = {pick({1, 0.5, 2, -1}), pick({0, 0.25, -0.125}), 0};
        if (below(3) == 0) (*n.own)[2] = 0.125, n.own_read = below(3) ? below(i) : below(count);  // a later one too
      }
      domains += n.hold || n.own;
      toy.nodes.push_back(n);
    }
    // The same as a package.
    for (std::uint32_t i = 1; i < count; ++i) s.path(std::uint32_t(toy.nodes[i].parent), unit_square());
    const auto leaf = [&](const Toy::Read& r, bool captured = false) {
      return read(s, r.node, r.world ? C::World : C::Property, r.world ? 12 : 0, P::Translation, captured);
    };
    const auto x = [&](E e) { return expr({e.id, s.b.constant(0).id, s.b.constant(0).id}); };
    for (std::uint32_t i = 1; i < count; ++i) {
      const Toy::Node& n = toy.nodes[i];
      E v = s.b.constant(n.a) + s.b.time() * n.b;
      if (n.read) v = v + leaf(*n.read) * n.c;
      s.base(i, P::Translation, x(v));
      if (n.clip != Toy::Node::Clip::None) {
        const auto iv = s.frames(n.to - n.from);
        spans.push_back(n.from ? s.seq({s.frames(n.from), iv}) : iv);
        const E gain = leaf(*n.end) * n.gain;
        if (n.clip == Toy::Node::Clip::Tween)
          go(s, i, P::Translation, iv, {{n.start ? leaf(*n.start, true) : s.b.param(1), s.b.constant(n.a) + gain},
                                        {s.b.param(2), s.b.param(2)}, {s.b.param(3), s.b.param(3)}});
        else
          s.step(i, P::Translation, iv, {(s.b.param(1) * 0.5 + gain).id, s.b.param(2).id, s.b.param(3).id}, i);
      }
      if (n.hold) hold(s, i, *n.hold);
      if (n.own) {
        E t = s.b.time() * (*n.own)[0] + (*n.own)[1];
        if ((*n.own)[2] != 0) t = t + read(s, n.own_read, C::Property, 0) * (*n.own)[2];
        own_time(s, i, t);
      }
    }
    s.t().root = s.par(spans);
    ir::Diagnostics d;
    const auto wire = s.wire();
    auto made = ir::build_package(wire, d);
    // A time that depends on itself, or a clip whose start does by way of one.
    if (toy.circle(false) || d.contains("EXPR_READ_CYCLE")) {
      EXPECT_TRUE(!made && d.contains("EXPR_READ_CYCLE") && toy.circle(true)) << seed << ": " << messages(d) << toy.text();
      ++circles;
      continue;
    }
    toy.bake();
    if (!made) {
      // A step that asks for a frame of another that is not worked out yet.
      EXPECT_TRUE(d.contains("BAKE_INPUT_UNAVAILABLE") && toy.ahead) << seed << ": " << messages(d) << toy.text();
      ++behind;
      continue;
    }
    if (toy.ahead) continue;
    Built built;
    built.file = std::move(made->file);
    built.container = ir::parse_container(built.file, ir::Verify::Full, d);
    ASSERT_TRUE(built.container) << messages(d);
    auto e = evaluator(built);
    ASSERT_TRUE(e);
    ++compared;
    // The samples first: what a frame shows is made of them.
    const auto* rows = built.container->package()->baked()->tracks();
    for (std::uint32_t k = 0; rows && k < rows->size(); ++k) {
      const S::BakedTrack* row = rows->Get(k);
      const std::uint32_t n = built.container->package()->composition()->tracks()->Get(row->track())->node();
      const auto& v = *flatbuffers::GetRoot<S::BakedTrackData>(built.container->resource(row->data()->index()).data())->values();
      ASSERT_EQ(v.size(), toy.samples[n].size() * 3);
      for (std::size_t j = 0; j < toy.samples[n].size(); ++j)
        ASSERT_NEAR(v[std::uint32_t(j * 3)], toy.samples[n][j], 1e-7 * (1 + std::fabs(toy.samples[n][j])))
            << "seed " << seed << " node " << n << " sample " << j << toy.text();
    }
    for (std::int64_t f = 0; f < kFrames; ++f)
      for (const std::int64_t t : e->step_times(f, {2, 360})) {
        const EvaluatedScene sc = e->evaluate(t);
        for (std::uint32_t i = 1; i < count; ++i) {
          const Toy::At at = toy.carried(0, std::int32_t(i), {t});
          // To the nearest Flick, by sums in another order where a read says it.
          ASSERT_LE(std::abs(e->time_of(i, sc) - at.t), 1) << "seed " << seed << " frame " << f << " node " << i << toy.text();
          const double want = toy.value(i, at), got = sc.nodes[i][P::Translation][0];
          ASSERT_NEAR(got, want, 1e-7 * (1 + std::fabs(want))) << "seed " << seed << " frame " << f << " node " << i << toy.text();
        }
      }
  }
  std::printf("own time: %d random scenes compared, %d domains; %d with a circle, %d with a step ahead of another\n", compared,
              domains, circles, behind);
  EXPECT_GT(compared, 500);
}

TEST(OwnTime, WhatADomainShowsOverAStretchIsKnownToTheFlick) {
  Package s(24);
  const auto held = s.group(), slow = s.group(held), late = s.group(), by = clock(s), read_ = s.group();
  hold(s, held, 4);
  own_time(s, late, s.b.time() - 0.5);
  own_time(s, slow, s.b.time() * 0.5);
  own_time(s, read_, value_of(s, by));
  for (const auto g : {held, late, slow, read_}) square(s, g, s.b.time());
  s.t().root = s.frames(40);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto spans = [&](std::int64_t t0, std::int64_t t1) { return impl_of(*e).domain_spans(t0, t1); };
  const std::int64_t F = s.frame, half = kFlicksPerSecond / 2;
  const auto one = spans(5 * F, 6 * F - 1);  // a frame's shutter
  ASSERT_EQ(one.size(), 5u);
  EXPECT_EQ(one[1].first, 4 * F);
  EXPECT_EQ(one[1].last, 4 * F);
  EXPECT_EQ(one[2].first, 2 * F);
  EXPECT_EQ(one[2].last, 2 * F);  // slow, inside the held one: half of what that shows
  EXPECT_EQ(one[3].first, 5 * F - half);
  EXPECT_EQ(one[3].last, 6 * F - 1 - half);
  EXPECT_TRUE(one[4].all());  // by a value that goes on: not known but at an instant
  const auto at = spans(7 * F, 7 * F);
  EXPECT_EQ(at[4].first, 7 * F);
  EXPECT_EQ(at[4].last, 7 * F);
  const auto film = spans(0, 40 * F);
  EXPECT_EQ(film[1].first, 0);
  EXPECT_EQ(film[1].last, 40 * F);
  EXPECT_EQ(film[3].first, -half);
  EXPECT_EQ(film[3].last, 40 * F - half);
}

// ------------------------------------------------------------------ what is refused

TEST(OwnTime, ATimeThatDependsOnItselfIsRefusedAtItsNode) {
  Package s(24);
  s.t().root = s.frames(12);
  const auto a = s.group();
  const auto in = clock(s, a);
  own_time(s, a, value_of(s, in) * 0.5);
  const auto d = refused(s);
  ASSERT_TRUE(d.contains("EXPR_READ_CYCLE")) << messages(d);
  EXPECT_NE(messages(d).find("keeps time of its own by a value of Tracker (node 2)"), std::string::npos) << messages(d);

  // By way of a node outside, and through the time around it.
  Package t(24);
  t.t().root = t.frames(12);
  const auto g = t.group(), inner = t.group(g);
  const auto c = clock(t, inner);
  const auto by = tracker(t);
  t.base(by, P::Value, expr({value_of(t, c).id, t.b.constant(0).id}));
  own_time(t, g, value_of(t, by));
  EXPECT_TRUE(refused(t).contains("EXPR_READ_CYCLE"));

  // A value of its parent's, or of a sibling's that keeps the same time as the parent, is none.
  Package u(24);
  u.t().root = u.frames(12);
  const auto p = u.group();
  const auto beside = clock(u, p);
  const auto q = u.group(p);
  own_time(u, p, u.b.time() - 0.5);
  own_time(u, q, value_of(u, beside) * 2.0);
  EXPECT_TRUE(build(u));
}

TEST(OwnTime, WhatAClipTakesOnceThatNeedsItselfThroughAnotherTimeIsRefused) {
  // b goes to a over the first six frames, and a goes to b from the twelfth on: that is well, but where a is shown a second
  // ahead, b takes at once where a comes to in the end.
  for (const bool ahead : {false, true}) {
    Package s(24);
    const auto g = s.group();
    const auto a = square(s, g, s.b.constant(1)), b = square(s, 0, s.b.constant(5));
    const auto early = s.frames(6), later = s.frames(12);
    s.t().root = s.par({early, s.seq({s.frames(12), later}), s.frames(48)});
    const auto to = [&](std::uint32_t n, std::uint32_t at, std::uint32_t iv) {
      const E y = s.b.param(2), z = s.b.param(3);
      go(s, n, P::Translation, iv, {{s.b.param(1), read(s, at, C::Property, 0, P::Translation, true)}, {y, y}, {z, z}});
    };
    to(b, a, early);
    to(a, b, later);
    if (ahead) own_time(s, g, s.b.time() + 1.0);
    if (!ahead) {
      EXPECT_TRUE(build(s));
      continue;
    }
    const auto d = refused(s);
    ASSERT_TRUE(d.contains("EXPR_READ_CYCLE")) << messages(d);
    EXPECT_NE(messages(d).find("depends on that same clip"), std::string::npos) << messages(d);
  }
  // And where a time is said by the clip, which starts from a thing that is shown at that time.
  Package s(24);
  const auto g = s.group(), h = s.group(g);
  const auto in = square(s, h, s.b.time()), by = square(s, 0, s.b.constant(0));
  const auto iv = s.frames(6);
  s.t().root = s.par({iv, s.frames(48)});
  const E y = s.b.param(2), z = s.b.param(3);
  go(s, by, P::Translation, iv, {{read(s, in, C::World, 12, P::Translation, true), s.b.constant(5)}, {y, y}, {z, z}});
  own_time(s, g, s.b.time() + 1.0);
  own_time(s, h, s.b.time() + read(s, by, C::Property, 0) * 0.125);
  const auto d = refused(s);
  EXPECT_TRUE(d.contains("EXPR_READ_CYCLE") && !d.contains("OWN_TIME_INVALID")) << messages(d);
}

TEST(OwnTime, ATimeThatIsNoneIsRefusedWithItsFrame) {
  Package s(24);
  s.t().root = s.frames(12);
  const auto a = s.group();
  own_time(s, a, 1.0 / (s.b.time() - 0.25));  // frame 6
  square(s, a, s.b.time());
  const auto d = refused(s);
  ASSERT_TRUE(d.contains("OWN_TIME_INVALID")) << messages(d);
  EXPECT_NE(messages(d).find("frame 6"), std::string::npos) << messages(d);
  Package far(24);
  far.t().root = far.frames(12);
  const auto b = far.group();
  shown_frame(far, b, far.b.param(0) * 1e12);
  EXPECT_TRUE(refused(far).contains("OWN_TIME_INVALID"));
}

TEST(OwnTime, OnlyTrackersAndGroupsOfThemGoByTheFilmsFrame) {
  for (const int what : {0, 1, 2, 3, 4}) {
    Package s(24);
    s.t().root = s.frames(12);
    const auto g = s.group(), in = s.group(g);
    tracker(s, g), tracker(s, in);
    std::uint32_t marked = what == 0 ? tracker(s) : g, named = marked;
    if (what == 2) marked = named = square(s, 0, s.b.time());
    if (what == 3) named = square(s, in, s.b.time());
    if (what == 4) marked = in, square(s, g, s.b.time());  // beside it
    s.pkg->composition->nodes[marked]->at_opening = true;
    ir::Diagnostics d;
    const bool refused = what == 2 || what == 3;
    EXPECT_EQ(bool(ir::build_package(s.wire(), d)), !refused) << what << ": " << messages(d);
    EXPECT_EQ(d.contains("PACKAGE_INVALID"), refused) << what << ": " << messages(d);
    if (refused) EXPECT_NE(messages(d).find("(node " + std::to_string(named) + ")"), std::string::npos) << messages(d);
  }
}

TEST(OwnTime, APictureOfAThingOutsideThatChangesIsRefusedAndOneThatStandsIsNot) {
  for (const bool moves : {false, true}) {
    Package s(24);
    s.t().root = s.frames(12);
    const auto source = s.path(0, unit_square());
    s.base(source, P::FillOpacity, constant({1}));
    if (moves) s.base(source, P::Translation, expr({s.b.time().id, s.b.constant(0).id, s.b.constant(0).id}));
    const auto soft = s.soft_picture(source, {0.2, 0.2});
    const auto a = s.group();
    hold(s, a, 2);
    s.whole_picture(a, soft);
    ir::Diagnostics d;
    EXPECT_EQ(bool(ir::build_package(s.wire(), d)), !moves) << messages(d);
    EXPECT_EQ(d.contains("OWN_TIME_UNSUPPORTED"), moves) << messages(d);
  }
}

}  // namespace
}  // namespace palladion::eval::test
