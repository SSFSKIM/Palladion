// The layout stage's avoidance pass (src/layout_avoid.h): at frame 0 and at each re-choice pose, the
// first candidate proven clear of every obstacle over the time the choice determines.
//
// Shapes: a "square" of half-size h is the unit square scaled by h, so its control points are its
// box; its stroke (0.04 by default, so a reach of 0.02) inflates its footprint. Labels are squares of
// half-size 0.2; the clearance is 0.1 unless a test says otherwise.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

#include "layout_avoid.h"
#include "layout_fixtures.h"
#include "layout_poses.h"
#include "palladion/eval/range.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/scene.h"

namespace et = palladion::eval::test;
namespace ev = palladion::eval;
namespace ir = palladion::ir;
namespace jobs = palladion::daemon::jobs;
namespace jl = palladion::daemon::jobs::layout;
namespace jt = palladion::daemon::jobs::test;
namespace S = palladion::schema;
using P = S::PropertyId;

namespace {

constexpr std::uint32_t kLinear = 0xFFFFFFFFu;
using XY = std::array<double, 2>;

// ------------------------------------------------------------------ the driver

struct Staged {
  std::vector<std::uint8_t> wire;
  std::optional<ir::PackageBuild> build;
  const S::Baked& baked() { return *build->view().baked(); }
  std::vector<const S::LayoutBox*> boxes(std::uint32_t node) {
    std::vector<const S::LayoutBox*> out;
    if (const auto* v = baked().layout())
      for (const S::LayoutBox* b : *v)
        if (b->node() == node) out.push_back(b);
    return out;
  }
  std::vector<const S::LayoutTravel*> travels(std::uint32_t node) {
    std::vector<const S::LayoutTravel*> out;
    if (const auto* v = baked().layout_travel())
      for (const S::LayoutTravel* t : *v)
        if (t->node() == node) out.push_back(t);
    return out;
  }
};

// The build's stages through layout, as build_package runs them; then the validator again on the
// result.
std::unique_ptr<Staged> run(et::Package& p, ir::Diagnostics& d) {
  auto x = std::make_unique<Staged>();
  x->wire = p.wire();
  x->build = ir::PackageBuild::from_wire(x->wire, d);
  if (!x->build) return nullptr;
  if (!ir::validate_stage(*x->build, d)) return nullptr;
  if (!jobs::typeset_stage(*x->build, d) || !jobs::glyph_stage(*x->build, d) || !ir::solve_stage(*x->build, d) ||
      !ir::resolve_stage(*x->build, d) || !jobs::layout_stage(*x->build, d))
    return nullptr;
  ir::Diagnostics after;
  EXPECT_TRUE(ir::validate_stage(*x->build, after)) << et::messages(after);
  return x;
}

// The scene evaluator on what the stage wrote (the package closed as built so far), and each
// subtree's box at an instant (reads.h subtree_box: control points, no stroke).
struct Seen {
  std::optional<ir::BuiltPackage> file;
  std::optional<ir::Container> container;
  std::optional<ev::SceneEvaluator> e;
  std::vector<std::vector<std::uint32_t>> children;

  explicit Seen(Staged& x) {
    ir::Diagnostics d;
    file = x.build->closed_so_far(d);
    EXPECT_TRUE(file) << et::messages(d);
    if (!file) return;
    container = ir::parse_container(file->file, ir::Verify::Full, d);
    EXPECT_TRUE(container) << et::messages(d);
    if (!container) return;
    e = ev::SceneEvaluator::create(*container, d);
    EXPECT_TRUE(e) << et::messages(d);
    const auto* nodes = container->package()->composition()->nodes();
    children.resize(nodes->size());
    for (std::uint32_t i = 0; i < nodes->size(); ++i)
      if (nodes->Get(i)->parent() >= 0) children[std::size_t(nodes->Get(i)->parent())].push_back(i);
  }
  std::array<double, 4> box(const ev::EvaluatedScene& sc, std::uint32_t n) const {
    const auto b = ev::subtree_box(n, false, sc, children, [&](std::uint32_t m) -> std::optional<ev::LocalPath> {
      const ev::NodeGeometry& g = sc.nodes[m].geometry;
      if (g.kind == ev::NodeGeometry::Kind::Path && g.path) return ev::LocalPath{g.path->verbs, g.path->points};
      if (g.kind != ev::NodeGeometry::Kind::PathResource) return std::nullopt;
      const auto bytes = e->resource(g.resource);
      if (!bytes) return std::nullopt;
      const auto* data = flatbuffers::GetRoot<S::PathData>(bytes->data());
      ev::LocalPath out;
      if (data->verbs()) out.verbs = {data->verbs()->data(), data->verbs()->size()};
      if (data->points()) out.points = {data->points()->data(), data->points()->size()};
      return out;
    });
    return {b[0], b[1], b[3], b[4]};
  }
};

// The largest of the four gaps between two boxes (min x, min y, max x, max y): at least c where
// they keep c apart along some axis, negative where they overlap.
double gap(const std::array<double, 4>& a, const std::array<double, 4>& b) {
  return std::max({b[0] - a[2], a[0] - b[2], b[1] - a[3], a[1] - b[3]});
}

std::vector<std::string> messages_of(const ir::Diagnostics& d, std::string_view code) {
  std::vector<std::string> out;
  for (const ir::Diagnostic& x : d.items())
    if (x.code->code == code) out.push_back(x.message);
  return out;
}
bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// With PALLADION_PRINT_MESSAGES set, prints a refusal as an author sees it (for the report).
void print(const ir::Diagnostics& d) {
  if (!std::getenv("PALLADION_PRINT_MESSAGES")) return;
  for (const ir::Diagnostic& x : d.items())
    std::printf("MESSAGE %s %s:%u: %s\n", std::string(x.code->code).c_str(), x.file.c_str(), x.line, x.message.c_str());
}

// ------------------------------------------------------------------ fixtures

std::uint32_t square(et::Package& p, double half, XY at = {0, 0}, std::uint32_t parent = 0) {
  const std::uint32_t n = p.path(parent, et::unit_square());
  p.base(n, P::Scale, et::constant({half, half, 1}));
  if (at != XY{0, 0}) p.base(n, P::Translation, et::constant({at[0], at[1], 0}));
  return n;
}
void filled(et::Package& p, std::uint32_t n) { p.base(n, P::FillOpacity, et::constant({1})); }

void avoid(et::Package& p, std::uint32_t node, std::vector<XY> candidates, std::vector<std::uint32_t> obstacles,
           double clearance = 0.1) {
  auto a = std::make_unique<S::AvoidT>();
  for (const XY& c : candidates) a->candidates.emplace_back(c[0], c[1]);
  a->obstacles = std::move(obstacles);
  a->clearance = clearance;
  p.pkg->composition->nodes[node]->avoid = std::move(a);
}

// A re-choice pose of `node` at the end of `interval`, its provenance at line 40 + its index.
void rechoice(et::Package& p, std::uint32_t node, std::uint32_t interval, std::uint32_t rate = kLinear) {
  auto x = std::make_unique<S::LayoutPoseT>();
  x->node = node;
  x->interval = interval;
  x->rate = rate;
  x->provenance = et::at_line(40 + std::uint32_t(p.pkg->composition->layout_poses.size()));
  p.pkg->composition->layout_poses.push_back(std::move(x));
}

// `node`'s Visible steps to `v` at the start of `at` (a zero-length interval).
void show(et::Package& p, std::uint32_t node, std::uint32_t at, double v) {
  p.tween(node, P::Visible, at, et::constant({v}), et::constant({v}));
}

ev::E read(et::Package& s, std::uint32_t node, S::ReadChannel channel, std::uint32_t component,
           P property = P::Translation) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = channel;
  r->property = property;
  r->component = component;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}

// A read the clip takes once, at its start (captures.h).
ev::E captured(et::Package& s, std::uint32_t node, S::ReadChannel channel, std::uint32_t component) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = channel;
  r->property = P::Translation;
  r->component = component;
  r->captured = true;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}

// A ProgressClip of `node`'s `property` over `interval` holding `value`.
void progress(et::Package& s, std::uint32_t node, P property, std::uint32_t interval, const std::vector<ev::E>& value) {
  S::ProgressClipT pc;
  pc.value = std::make_unique<S::ExprRefT>();
  for (const ev::E& e : value) pc.value->outputs.push_back(e.id);
  S::ClipContentUnion u;
  u.Set(std::move(pc));
  s.clip(node, property, interval, std::move(u));
}

void expect_origins(Staged& x, std::uint32_t node, const std::vector<std::pair<std::int64_t, XY>>& want) {
  const auto rows = x.boxes(node);
  ASSERT_EQ(rows.size(), want.size()) << "node " << node;
  for (std::size_t k = 0; k < want.size(); ++k) {
    EXPECT_EQ(rows[k]->frame(), want[k].first) << "row " << k;
    EXPECT_EQ(rows[k]->origin()->x(), want[k].second[0]) << "row " << k;
    EXPECT_EQ(rows[k]->origin()->y(), want[k].second[1]) << "row " << k;
  }
}

struct Want {
  std::int64_t start, end, until;
  XY from, to;
};
void expect_travels(Staged& x, std::uint32_t node, const std::vector<Want>& want) {
  const auto got = x.travels(node);
  ASSERT_EQ(got.size(), want.size()) << "node " << node;
  for (std::size_t k = 0; k < want.size(); ++k) {
    EXPECT_EQ(got[k]->start(), want[k].start) << "travel " << k;
    EXPECT_EQ(got[k]->end(), want[k].end) << "travel " << k;
    EXPECT_EQ(got[k]->until(), want[k].until) << "travel " << k;
    EXPECT_EQ(got[k]->from()->x(), want[k].from[0]) << "travel " << k;
    EXPECT_EQ(got[k]->from()->y(), want[k].from[1]) << "travel " << k;
    EXPECT_EQ(got[k]->to()->x(), want[k].to[0]) << "travel " << k;
    EXPECT_EQ(got[k]->to()->y(), want[k].to[1]) << "travel " << k;
  }
}

constexpr XY kUR{0.5, 0.5}, kDR{0.5, -0.5};

// Scene 1 (the design's fixture): a filled probe of half-size 0.3 slides from x = 4 to x = -4 at
// y = 0.45 over frames [0, 180), through the label's UR place, clear of it at both ends; the
// label re-chooses over [180, 198); the scene holds 30 frames more. With `avoiding` false, the
// control: the label stands at UR by its translation, with no avoidance.
struct Scene1 {
  et::Package p;
  std::uint32_t probe = 0, label = 0;
  explicit Scene1(bool avoiding = true, XY ur = kUR, XY dr = kDR) {
    probe = square(p, 0.3);
    filled(p, probe);
    const std::uint32_t move = p.frames(180), slide = p.frames(18), hold = p.frames(30);
    p.t().root = p.seq({move, slide, hold});
    p.tween(probe, P::Translation, move, et::constant({4, 0.45, 0}), et::constant({-4, 0.45, 0}));
    if (avoiding) {
      label = square(p, 0.2);
      avoid(p, label, {ur, dr}, {probe});
      rechoice(p, label, slide);
    } else {
      label = square(p, 0.2, kUR);
    }
  }
};

// ------------------------------------------------------------------ 1. the fixture

// UR is clear at frame 0 and at the pose, and crossed between: the label takes DR at frame 0 and
// returns to UR over the pose's span. A label is a square of half-size 0.2: its box at an origin
// is that origin +- 0.2, its baseline its bottom edge.
TEST(LayoutAvoid, TheFixtureTakesTheSecondCandidateAndReturnsAtItsPose) {
  Scene1 s;
  ir::Diagnostics d;
  auto x = run(s.p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  expect_origins(*x, s.label, {{0, kDR}, {198, kUR}});
  const auto rows = x->boxes(s.label);
  ASSERT_EQ(rows.size(), 2u);
  EXPECT_DOUBLE_EQ(rows[0]->min()->x(), 0.3);
  EXPECT_DOUBLE_EQ(rows[0]->min()->y(), -0.7);
  EXPECT_DOUBLE_EQ(rows[0]->max()->x(), 0.7);
  EXPECT_DOUBLE_EQ(rows[0]->max()->y(), -0.3);
  EXPECT_DOUBLE_EQ(rows[0]->baseline(), -0.7);
  expect_travels(*x, s.label, {{180, 198, 198, kDR, kUR}});
  EXPECT_TRUE(jl::last_avoid_work().evaluator);
  EXPECT_EQ(jl::last_avoid_work().nodes, 1u);
  EXPECT_GT(jl::last_avoid_work().scanned, 0u);
}

// The property, independent of the enclosure: at every frame and each of 8 shutter steps, the
// label's and the probe's evaluated boxes keep the clearance.
TEST(LayoutAvoid, TheFixtureKeepsTheClearanceAtEveryShutterStep) {
  Scene1 s;
  ir::Diagnostics d;
  auto x = run(s.p, d);
  ASSERT_TRUE(x) << et::messages(d);
  Seen seen(*x);
  ASSERT_TRUE(seen.e);
  double least = std::numeric_limits<double>::infinity();
  for (std::int64_t f = 0; f <= 228; ++f)
    for (const std::int64_t t : seen.e->step_times(f, {8})) {
      const ev::EvaluatedScene sc = seen.e->evaluate(t);
      const double g = gap(seen.box(sc, s.label), seen.box(sc, s.probe));
      least = std::min(least, g);
      ASSERT_GE(g, 0.1) << "frame " << f << ", t " << t;
    }
  EXPECT_LT(least, 0.5) << "the probe passes near";
}

// Control: the same label at UR without avoidance meets the probe, first at frame 68 (the probe's
// left edge, 4 - 8 f / 180 - 0.3, passes the label's right edge, 0.7, after frame 67.5).
TEST(LayoutAvoid, TheControlWithoutAvoidanceMeetsTheProbe) {
  Scene1 s(false);
  ir::Diagnostics d;
  auto x = run(s.p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_FALSE(jl::last_avoid_work().evaluator) << "no avoid: no evaluator";
  EXPECT_EQ(jl::last_avoid_work().scanned, 0u) << "no avoid: the pass walks no node";
  Seen seen(*x);
  ASSERT_TRUE(seen.e);
  std::int64_t first = -1;
  for (std::int64_t f = 0; f <= 228 && first < 0; ++f) {
    const ev::EvaluatedScene sc = seen.e->evaluate(seen.e->step_times(f, {1})[0]);
    if (gap(seen.box(sc, s.label), seen.box(sc, s.probe)) < 0) first = f;
  }
  EXPECT_EQ(first, 68);
}

// ------------------------------------------------------------------ 2. between frames

// The obstacle's x is 0.5 + 120 |t - tc|, tc the middle of frame 30: it enters UR's place and
// leaves it inside frame 30, and at every frame start it is at least 1 from x = 0.5 (gap >= 0.48).
// Sampling frames would take UR; the enclosure rejects it.
TEST(LayoutAvoid, AnObstacleThatCrossesBetweenFramesIsSeen) {
  et::Package p;
  const std::uint32_t o = square(p, 0.3);
  filled(p, o);
  p.t().root = p.seq({p.frames(60)});
  const double tc = 30.5 / 60;
  p.base(o, P::Translation,
         et::expr({(0.5 + 120 * ev::abs(p.b.time() - tc)).id, p.b.constant(0.45).id, p.b.constant(0).id}));
  const std::uint32_t label = square(p, 0.2);
  avoid(p, label, {kUR, kDR}, {o});
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  expect_origins(*x, label, {{0, kDR}});
  // At every frame start UR keeps the clearance (what sampling would see).
  Seen seen(*x);
  ASSERT_TRUE(seen.e);
  for (std::int64_t f = 0; f <= 60; ++f) {
    const ev::EvaluatedScene sc = seen.e->evaluate(seen.e->step_times(f, {1})[0]);
    const auto ob = seen.box(sc, o);
    const std::array<double, 4> ur{0.3, 0.3, 0.7, 0.7};
    EXPECT_GE(gap(ur, ob), 0.48) << "frame " << f;
  }
}

// A shear peaks inside the first frame. A label to the right must move down for that
// frame and can return at the re-choice. For a smaller shear it can stay there throughout.
TEST(LayoutAvoid, TrackerDrivenExpressionVerticesBlockOnlyTheSweptCandidates) {
  using V = S::PathVerb;
  for (double amount : {0.25, 2.0}) {
    et::Package p;
    S::NodeKindUnion kind;
    kind.Set(S::TrackerT{});
    const auto tracker = p.add(std::move(kind), 0, "Tracker");
    const auto sweep = p.frames(1), move = p.frames(4);
    p.t().root = p.seq({sweep, p.frames(1), move, p.frames(2)});
    p.tween(tracker, P::Value, sweep, et::constant({0, 0}), et::constant({1, 0}));
    const ev::E zero = p.b.constant(0), one = p.b.constant(1);
    const ev::E dx = amount * ev::sin(std::numbers::pi * read(p, tracker, S::ReadChannel::Property, 0, P::Value));
    const auto panel = p.expr_path(0, et::path_verbs({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close}),
                                   {-one, -one, zero, -one, dx, one, dx - 1.0, one});
    filled(p, panel);
    const XY right{1, 0}, below{1, -2};
    const auto label = square(p, 0.2);
    avoid(p, label, {right, below}, {panel});
    rechoice(p, label, move);
    ir::Diagnostics d;
    auto x = run(p, d);
    ASSERT_TRUE(x) << et::messages(d);
    if (amount > 1)
      expect_origins(*x, label, {{0, below}, {6, right}});
    else
      expect_origins(*x, label, {{0, right}});  // a re-choice that stays put writes no new row
  }
}

// The outer lines hold the points box still. The middle line jumps over the origin; the
// sweep blocks that candidate, but only the candidate on the right line has a witnessed hit.
TEST(LayoutAvoid, AJumpAcrossACandidateIsNotAWitnessedCollision) {
  using V = S::PathVerb;
  et::Package p;
  p.t().root = p.seq({p.frames(120)});
  const ev::E one = p.b.constant(1), four = p.b.constant(4);
  const ev::E x = ev::select(ev::lt(p.b.time(), one), p.b.constant(-2), p.b.constant(2));
  const auto lines = p.expr_path(0, et::path_verbs({V::MoveTo, V::LineTo, V::MoveTo, V::LineTo, V::MoveTo, V::LineTo}),
                                 {-four, -one, -four, one, x, -one, x, one, four, -one, four, one});
  p.base(lines, P::FillOpacity, et::constant({0}));
  p.base(lines, P::StrokeWidth, et::constant({0.04}));
  const auto label = square(p, 0.2);
  avoid(p, label, {{0, 0}, {4, 0}}, {lines});
  ir::Diagnostics d;
  EXPECT_FALSE(run(p, d));
  const auto m = messages_of(d, "AVOID_NO_CLEAR_CANDIDATE");
  ASSERT_EQ(m.size(), 1u) << et::messages(d);
  EXPECT_TRUE(has(m[0], "candidate 0 (0, 0): the build could not separate it from ")) << m[0];
  EXPECT_TRUE(has(m[0], "candidate 1 (4, 0): ExprPath (node 1, scene.py:11) is in the way at frame 0")) << m[0];
}

// ------------------------------------------------------------------ 3. a filled obstacle

// UR lies inside a square of half-size 2 about (0.5, 0.5), meeting none of its edges: filled, it is
// rejected; stroke-only, it is taken (each edge's hull, inflated by 0.02, is at least 1.78 away).
TEST(LayoutAvoid, AFilledObstacleBlocksWhatItHoldsAndAnOutlineDoesNot) {
  for (const bool fill : {true, false}) {
    et::Package p;
    const std::uint32_t o = square(p, 2, kUR);
    if (fill) filled(p, o);
    p.t().root = p.seq({p.frames(10)});
    const std::uint32_t label = square(p, 0.2);
    avoid(p, label, {kUR, {4, 4}}, {o});
    ir::Diagnostics d;
    auto x = run(p, d);
    ASSERT_TRUE(x) << et::messages(d);
    expect_origins(*x, label, {{0, fill ? XY{4, 4} : kUR}});
  }
}

// ------------------------------------------------------------------ 4. a plotted curve

// y = sin x over [-4, 4], 33 samples, as a sampled curve and as path data (a move and 32 lines),
// stroke-only. Beside the point (0, 0): UR (0.5, 0.5) is where the curve passes, UL (-0.5, 0.5)
// is clear of it, so UR is rejected and UL taken. Filled (whole boxes, [-4, 4] by [-1, 1] covering
// both), neither is clear.
TEST(LayoutAvoid, APlottedCurveBlocksWhereItPassesNotItsWholeBox) {
  std::vector<double> ys;
  std::vector<double> xy;
  for (int k = 0; k <= 32; ++k) {
    const double xk = -4 + 0.25 * k;
    ys.push_back(std::sin(xk));
    xy.push_back(xk);
    xy.push_back(std::sin(xk));
  }
  std::vector<S::PathVerb> verbs(33, S::PathVerb::LineTo);
  verbs[0] = S::PathVerb::MoveTo;
  for (const bool sampled : {true, false})
    for (const bool fill : {false, true}) {
      et::Package p;
      const std::uint32_t curve = sampled ? p.sampled(0, -4, 4, 1, ys) : p.path(0, et::path_data(verbs, xy));
      if (fill) filled(p, curve);
      p.t().root = p.seq({p.frames(10)});
      const std::uint32_t label = square(p, 0.2);
      avoid(p, label, {kUR, {-0.5, 0.5}}, {curve});
      ir::Diagnostics d;
      auto x = run(p, d);
      const std::string which = sampled ? "sampled" : "path data";
      if (fill) {
        EXPECT_FALSE(x) << which;
        EXPECT_EQ(messages_of(d, "AVOID_NO_CLEAR_CANDIDATE").size(), 1u) << which << "\n" << et::messages(d);
        continue;
      }
      ASSERT_TRUE(x) << which << "\n" << et::messages(d);
      expect_origins(*x, label, {{0, {-0.5, 0.5}}});
    }
}

// ------------------------------------------------------------------ 5. clearance

// A filled square of half-size 0.3 at the origin with no stroke: a candidate (x, 0) leaves a gap of
// x - 0.5. At x = 0.59 it is 0.09 < 0.1, rejected; at 0.61, 0.11, taken. With a stroke 0.2 wide and
// no fill, the footprint is each edge's hull inflated by 0.1: at x = 0.65 the gap to it is 0.05,
// rejected (from the points it would be 0.15); at 0.75, 0.15, taken.
TEST(LayoutAvoid, TheClearanceIsKeptFromTheInflatedFootprint) {
  struct Case {
    bool stroked;
    double x;
    bool taken;
  };
  for (const Case c : {Case{false, 0.59, false}, Case{false, 0.61, true}, Case{true, 0.65, false},
                       Case{true, 0.75, true}}) {
    et::Package p;
    const std::uint32_t o = square(p, 0.3);
    if (c.stroked) {
      p.base(o, P::StrokeWidth, et::constant({0.2}));
    } else {
      filled(p, o);
      p.base(o, P::StrokeWidth, et::constant({0}));
    }
    p.t().root = p.seq({p.frames(10)});
    const std::uint32_t label = square(p, 0.2);
    avoid(p, label, {{c.x, 0}, {5, 5}}, {o});
    ir::Diagnostics d;
    auto x = run(p, d);
    ASSERT_TRUE(x) << et::messages(d);
    expect_origins(*x, label, {{0, c.taken ? XY{c.x, 0} : XY{5, 5}}});
  }
}

// The stroke is drawn at its width times the StrokeScale it inherits (scene.h stroke_width), and the
// footprint reaches it so. An outline square of half-size 0.3 with a stroke 0.2 wide under a group
// with StrokeScale 3: drawn 0.6 wide, so its right edge's stroke reaches x = 0.6. A label at (0.8, 0)
// has its left edge at 0.6, inside the clearance (0.1) of the drawn stroke: rejected, and (5, 5)
// taken. Read from the width alone (a reach of 0.1), the gap would be 0.2 and (0.8, 0) taken while the
// stroke touches the label. Without the scale, (0.8, 0) is clear and taken.
TEST(LayoutAvoid, AStrokeScaledByAnAncestorKeepsItsClearanceAsDrawn) {
  for (const double k : {3.0, 1.0}) {
    et::Package p;
    const std::uint32_t g = p.group();
    p.base(g, P::StrokeScale, et::constant({k}));
    const std::uint32_t o = square(p, 0.3, {0, 0}, g);
    p.base(o, P::StrokeWidth, et::constant({0.2}));
    p.t().root = p.seq({p.frames(10)});
    const std::uint32_t label = square(p, 0.2);
    avoid(p, label, {{0.8, 0}, {5, 5}}, {o});
    ir::Diagnostics d;
    auto x = run(p, d);
    ASSERT_TRUE(x) << et::messages(d);
    expect_origins(*x, label, {{0, k == 3 ? XY{5, 5} : XY{0.8, 0}}});
    // The width the snapshot draws there, for the record: 0.6 under the scale.
    Seen seen(*x);
    ASSERT_TRUE(seen.e);
    const ev::EvaluatedScene sc = seen.e->evaluate(0);
    EXPECT_NEAR(ev::stroke_width(sc.nodes[o]), 0.2 * k, 1e-12);
  }
}

// A stroke's scale is walked only where a stroke may draw on what the node itself holds. A filled
// square of half-size 0.3 under a group whose StrokeScale follows a Spring (not baked before layout,
// so the range evaluator refuses it): with StrokeOpacity 0, or with StrokeWidth 0, no stroke can draw,
// its footprint is its fill's box, and the label takes (4, 4) past it. With a stroke that may draw,
// its drawn width is not known before the bake: refused with the spring's chain.
TEST(LayoutAvoid, AFillWhoseStrokeCannotDrawNeedsNoInheritedScale) {
  enum Case { kNoOpacity, kNoWidth, kStroked };
  for (const Case c : {kNoOpacity, kNoWidth, kStroked}) {
    et::Package p;
    const std::uint32_t g = p.group();
    const std::uint32_t iv = p.frames(30);
    p.t().root = p.seq({iv, p.frames(5)});
    p.spring(g, P::StrokeScale, iv, et::constant({2}), 40, 6);
    const std::uint32_t o = square(p, 0.3, {0, 0}, g);
    filled(p, o);
    if (c == kNoOpacity) p.base(o, P::StrokeOpacity, et::constant({0}));
    if (c == kNoWidth) p.base(o, P::StrokeWidth, et::constant({0}));
    const std::uint32_t label = square(p, 0.2);
    avoid(p, label, {kUR, {4, 4}}, {o});
    ir::Diagnostics d;
    auto x = run(p, d);
    if (c != kStroked) {
      ASSERT_TRUE(x) << c << "\n" << et::messages(d);
      expect_origins(*x, label, {{0, XY{4, 4}}});
      continue;
    }
    EXPECT_FALSE(x);
    const auto m = messages_of(d, "BAKE_INPUT_UNAVAILABLE");
    ASSERT_FALSE(m.empty()) << et::messages(d);
    EXPECT_TRUE(has(m[0], "with Path (node 2") && has(m[0], "Spring")) << m[0];
  }
}

// An obstacle that blocks every candidate, whose footprint is answered and whose points box is not:
// a trim that varies (its footprint takes its untrimmed points; its points box, the trimmed ones, is
// not enclosed) and a function curve (realized at a tolerance its transform sets).
// The refusal's point check takes no motion from that box, so it witnesses nothing there and says it
// could not separate them; the build refuses as AVOID_NO_CLEAR_CANDIDATE, never with the box's
// refusal.
TEST(LayoutAvoid, AnObstacleWithNoPointsBoxIsRefusedAsBlocked) {
  for (const bool curve : {false, true}) {
    et::Package p;
    p.t().root = p.seq({p.frames(10)});
    std::uint32_t o = 0;
    if (curve) {
      const ev::E t = p.b.param(0);
      o = p.curve(0, 2.0 * ev::cos(t), 2.0 * ev::sin(t), 0, 2 * std::numbers::pi);
    } else {
      o = square(p, 2);
      p.base(o, P::TrimEnd, et::expr({(p.b.time() + 0.5).id}));
    }
    filled(p, o);
    const std::uint32_t label = square(p, 0.2);
    avoid(p, label, {kUR, kDR}, {o});
    ir::Diagnostics d;
    EXPECT_FALSE(run(p, d));
    const std::string which = curve ? "curve" : "trim";
    const auto m = messages_of(d, "AVOID_NO_CLEAR_CANDIDATE");
    ASSERT_EQ(m.size(), 1u) << which << "\n" << et::messages(d);
    print(d);
    for (const ir::Diagnostic& x : d.items())
      EXPECT_EQ(x.code->code, "AVOID_NO_CLEAR_CANDIDATE") << which << ": " << x.message;
    EXPECT_TRUE(has(m[0], "candidate 0 (0.5, 0.5): the build could not separate it from ")) << m[0];
    EXPECT_TRUE(has(m[0], "candidate 1 (0.5, -0.5): the build could not separate it from ")) << m[0];
  }
}

// The choice does not rest on the last place: the fixture's candidates moved by a few ulps choose
// alike (its gaps are far from the clearance, outside the comment's band).
TEST(LayoutAvoid, CandidatesAFewUlpsApartChooseAlike) {
  const auto nudge = [](XY v, int ulps) {
    for (int k = 0; k < std::abs(ulps); ++k)
      for (double& c : v) c = std::nextafter(c, ulps > 0 ? 10.0 : -10.0);
    return v;
  };
  for (const int ulps : {-3, 3}) {
    const XY ur = nudge(kUR, ulps), dr = nudge(kDR, ulps);
    Scene1 s(true, ur, dr);
    ir::Diagnostics d;
    auto x = run(s.p, d);
    ASSERT_TRUE(x) << et::messages(d);
    expect_origins(*x, s.label, {{0, dr}, {198, ur}});
  }
}

// ------------------------------------------------------------------ 6. springs

// An obstacle whose x reads a node on a Spring: the spring is baked after layout, so the choice is
// refused, naming the avoiding node, the obstacle and each link of the chain. A spring elsewhere,
// which nothing the choice reads reaches, does not stop it.
TEST(LayoutAvoid, AnObstacleThatFollowsASpringIsRefusedWithItsChain) {
  for (const bool related : {true, false}) {
    et::Package p;
    const std::uint32_t sprung = square(p, 0.1, {-3, -3});
    const std::uint32_t iv = p.frames(30);
    p.t().root = p.seq({iv, p.frames(5)});
    p.spring(sprung, P::Translation, iv, et::constant({-2, -3, 0}), 40, 6);
    const std::uint32_t o = square(p, 0.3);
    filled(p, o);
    if (related)
      p.base(o, P::Translation,
             et::expr({read(p, sprung, S::ReadChannel::Property, 0).id, p.b.constant(3).id, p.b.constant(0).id}));
    else
      p.base(o, P::Translation, et::constant({-2, 3, 0}));
    const std::uint32_t label = square(p, 0.2);
    avoid(p, label, {kUR, kDR}, {o});
    ir::Diagnostics d;
    auto x = run(p, d);
    if (!related) {
      ASSERT_TRUE(x) << et::messages(d);
      expect_origins(*x, label, {{0, kUR}});
      continue;
    }
    EXPECT_FALSE(x);
    const auto m = messages_of(d, "BAKE_INPUT_UNAVAILABLE");
    ASSERT_FALSE(m.empty()) << et::messages(d);
    print(d);
    EXPECT_TRUE(has(m[0], "avoidance of Path (node 3")) << m[0];
    EXPECT_TRUE(has(m[0], "with Path (node 2") && has(m[0], "as its obstacle")) << m[0];
    EXPECT_TRUE(has(m[0], "Spring")) << m[0];
    EXPECT_TRUE(has(m[0], "read 0 (the property of Path (node 1))")) << m[0];
  }
}

// A change of shape is captured by the bake stage, after layout: the pass has the evaluator make the outline, so an
// obstacle is avoided as what it draws. A square up and to the right of the label becomes one that stands at UR, over
// frames 5 to 35: the label takes DR, where without the change it takes UR.
TEST(LayoutAvoid, AnObstacleThatChangesItsShapeIsAvoidedAsItIsDrawn) {
  for (const bool changes : {false, true}) {
    SCOPED_TRACE(changes);
    et::Package p;
    const std::uint32_t g = p.group(), from = square(p, 0.3, {3, 3}, g), to = square(p, 0.5, kUR);
    p.base(to, P::Visible, et::constant({0}));
    const std::uint32_t go = p.frames(30);
    std::vector<std::uint32_t> all{p.frames(5), go, p.frames(5)};
    if (changes) all.insert(all.begin() + 1, p.become(from, {to}, go));
    p.t().root = p.seq(all);
    const std::uint32_t label = square(p, 0.2);
    avoid(p, label, {kUR, kDR}, {g});
    ir::Diagnostics d;
    auto x = run(p, d);
    ASSERT_TRUE(x) << et::messages(d);
    expect_origins(*x, label, {{0, changes ? kDR : kUR}});
  }
}

// The end of a change is where the pass put it: a square becomes the label before it, which avoids too and is placed
// at x = 3 first, so the later label, which avoids the square, finds x = 3 taken.
TEST(LayoutAvoid, AnOutlineIsTakenFromWhereAnAvoidingNodeWasPlaced) {
  et::Package p;
  const std::uint32_t first = square(p, 0.2), o = square(p, 0.2, {0, 50});
  const std::uint32_t go = p.frames(10), now = p.become(o, {first}, go);
  p.t().root = p.seq({p.frames(5), now, go, p.frames(5)});
  const std::uint32_t second = square(p, 0.2);
  avoid(p, first, {{3, 0}}, {});
  avoid(p, second, {{3, 0.3}, {0, 0}}, {o});
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  expect_origins(*x, first, {{0, {3, 0}}});
  expect_origins(*x, second, {{0, {0, 0}}});
  EXPECT_EQ(jl::last_avoid_work().scenes, 1u);
}

// A label that changes its shape itself: what it becomes is taken from where it stands, and that is what the pass is
// choosing. Refused by name.
TEST(LayoutAvoid, ALabelThatAvoidsAndChangesItsShapeIsRefusedByName) {
  et::Package p;
  const std::uint32_t label = square(p, 0.2), to = square(p, 0.4, {-3, -3}), o = square(p, 0.3, {3, 3});
  const std::uint32_t go = p.frames(10), now = p.become(label, {to}, go);
  p.t().root = p.seq({p.frames(5), now, go, p.frames(5)});
  avoid(p, label, {kUR, kDR}, {o});
  ir::Diagnostics d;
  EXPECT_FALSE(run(p, d));
  print(d);
  const auto m = messages_of(d, "LAYOUT_UNSUPPORTED");
  ASSERT_FALSE(m.empty()) << et::messages(d);
  EXPECT_TRUE(has(m[0], "avoidance of Path (node 1")) << m[0];
  EXPECT_TRUE(has(m[0], "it changes its shape, and what it becomes is taken from where it stands")) << m[0];
}

// ------------------------------------------------------------------ 7. no candidate

// Both blocked: the probe crosses UR (within 0.1 of its box from frame 64.8 to 92.7) and a floor
// lies under DR throughout. The refusal names the node, the pose, each candidate's obstacle and
// its frames; nothing is built.
TEST(LayoutAvoid, NoCandidateClearIsRefusedNamingEachObstacleAndItsFrames) {
  et::Package p;
  const std::uint32_t probe = square(p, 0.3);
  filled(p, probe);
  const std::uint32_t move = p.frames(180);
  p.t().root = p.seq({move});
  p.tween(probe, P::Translation, move, et::constant({4, 0.45, 0}), et::constant({-4, 0.45, 0}));
  const std::uint32_t floor = square(p, 0.3, {0.5, -0.8});
  filled(p, floor);
  const std::uint32_t label = square(p, 0.2);
  avoid(p, label, {kUR, kDR}, {probe, floor});
  ir::Diagnostics d;
  EXPECT_FALSE(run(p, d));
  const auto m = messages_of(d, "AVOID_NO_CLEAR_CANDIDATE");
  ASSERT_EQ(m.size(), 1u) << et::messages(d);
  print(d);
  EXPECT_TRUE(has(m[0], "Path (node 3, scene.py:13): at frame 0 no candidate is proven clear of its obstacles until "
                        "the scene's end (its last frame, 179), keeping 0.1 from each"))
      << m[0];
  EXPECT_TRUE(has(m[0], "candidate 0 (0.5, 0.5): Path (node 1, scene.py:11) is in the way at frame ")) << m[0];
  EXPECT_TRUE(has(m[0], " (not proven clear over frames 64-92)")) << m[0];
  EXPECT_TRUE(has(m[0], "candidate 1 (0.5, -0.5): Path (node 2, scene.py:12) is in the way at frame 0 (not proven clear "
                        "over frames 0-179)"))
      << m[0];
  for (const ir::Diagnostic& x : d.items())
    if (x.code->code == "AVOID_NO_CLEAR_CANDIDATE") {
      EXPECT_EQ(x.line, 13u);
      EXPECT_EQ(x.time_start, 0);
    }
}

// Two things riding one fast parent (100 units a second: a sixteenth of a frame moves it 0.104), a
// gap of 0.15 apart, never closer: their boxes over any range of the cutoff's length come within
// 0.046, so the build cannot prove the clearance, and says that it could not separate them, not that
// one is in the way.
TEST(LayoutAvoid, APairOnOneFastParentIsNotSeparatedAndSaysSo) {
  et::Package p;
  const std::uint32_t g = p.group();
  const std::uint32_t move = p.frames(180);
  p.t().root = p.seq({move});
  p.tween(g, P::Translation, move, et::constant({0, 0, 0}), et::constant({300, 0, 0}));
  const std::uint32_t o = square(p, 0.1, {0.45, 0}, g);
  filled(p, o);
  p.base(o, P::StrokeWidth, et::constant({0}));
  const std::uint32_t label = square(p, 0.2, {0, 0}, g);
  avoid(p, label, {{0, 0}}, {o});
  ir::Diagnostics d;
  EXPECT_FALSE(run(p, d));
  const auto m = messages_of(d, "AVOID_NO_CLEAR_CANDIDATE");
  ASSERT_EQ(m.size(), 1u) << et::messages(d);
  print(d);
  EXPECT_TRUE(has(m[0], "candidate 0 (0, 0): the build could not separate it from Path (node 2, scene.py:12) at its "
                        "resolution"))
      << m[0];
  EXPECT_FALSE(has(m[0], "in the way")) << m[0];
}

// ------------------------------------------------------------------ 8. travel

// Squares of half-size 0.3, filled. O1 sits at A (-2, 0) until frame 60 and O3 at C (0, -2) until
// frame 60, so at frame 0 the label takes B (2, 0). At the re-choice (span [60, 90)) A is clear at
// rest, but the way from B to A passes O2 at the origin: A is skipped, and C, whose way from B
// passes O2 0.48 away, is taken, with one travel B -> C.
TEST(LayoutAvoid, ACandidateWhoseWayIsBlockedIsSkipped) {
  et::Package p;
  const XY a{-2, 0}, b{2, 0}, c{0, -2};
  const std::uint32_t o1 = square(p, 0.3, a), o2 = square(p, 0.3), o3 = square(p, 0.3, c);
  for (const std::uint32_t o : {o1, o2, o3}) filled(p, o);
  const std::uint32_t wait = p.frames(60), at60 = p.fixed(0), span = p.frames(30), hold = p.frames(30);
  p.t().root = p.seq({wait, at60, span, hold});
  show(p, o1, at60, 0);
  show(p, o3, at60, 0);
  const std::uint32_t label = square(p, 0.2);
  avoid(p, label, {a, c, b}, {o1, o2, o3});
  rechoice(p, label, span);
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  expect_origins(*x, label, {{0, b}, {90, c}});
  expect_travels(*x, label, {{60, 90, 90, b, c}});
}

// As above with no C, and OB at B from frame 75: at the re-choice B is blocked where it stays, and
// A only on its way (from B, x = 2 - 4u over [60, 90), within 0.62 of O2's centre for u in
// (0.345, 0.655), frames 70 to 79; past OB's place before it shows): refused, saying so and naming
// run_time=0.
TEST(LayoutAvoid, ACandidateBlockedOnlyOnItsWaySaysSo) {
  et::Package p;
  const XY a{-2, 0}, b{2, 0};
  const std::uint32_t o1 = square(p, 0.3, a), o2 = square(p, 0.3), ob = square(p, 0.3, b);
  for (const std::uint32_t o : {o1, o2, ob}) filled(p, o);
  p.base(ob, P::Visible, et::constant({0}));
  const std::uint32_t wait = p.frames(60), at60 = p.fixed(0), span = p.frames(30), hold = p.frames(30);
  const std::uint32_t at75 = p.fixed(0);
  p.t().root = p.par({p.seq({wait, at60, span, hold}), p.seq({p.frames(75), at75})});
  show(p, o1, at60, 0);
  show(p, ob, at75, 1);
  const std::uint32_t label = square(p, 0.2);
  avoid(p, label, {a, b}, {o1, o2, ob});
  rechoice(p, label, span);
  ir::Diagnostics d;
  EXPECT_FALSE(run(p, d));
  const auto m = messages_of(d, "AVOID_NO_CLEAR_CANDIDATE");
  ASSERT_EQ(m.size(), 1u) << et::messages(d);
  print(d);
  EXPECT_TRUE(has(m[0], "at its pose Composition.layout_poses[0] (scene.py:40) at frame 90 no candidate is proven "
                        "clear of its obstacles until the scene's end (its last frame, 119)"))
      << m[0];
  EXPECT_TRUE(has(m[0], "candidate 0 (-2, 0): Path (node 2, scene.py:12) is in the way at frame ")) << m[0];
  EXPECT_TRUE(has(m[0], " (not proven clear over frames 70-79), on the way there over its span (frames 60 to 90), not "
                        "where it stays"))
      << m[0];
  EXPECT_TRUE(has(m[0], "candidate 1 (2, 0): Path (node 3, scene.py:13) is in the way at frame 75 (not proven clear over "
                        "frames 75-119)"))
      << m[0];
  EXPECT_TRUE(has(m[0], "run_time=0")) << m[0];
}

// Overlapping spans: pose 1 slides over [60, 120), pose 2 over [90, 150), so pose 2 takes over at
// frame 90 from where pose 1 has carried the label. Candidates A (-3, 0), B (3, 0), C (3, 3),
// D (-3, 3); obstacles of half-size 0.3, filled: OA at A from frame 70, OB at B from frame 140, O at
// (1.5, 1.5) throughout. At frame 0, A. At pose 1, A is blocked at rest from 70, B is taken (the
// way from A along y = 0 is clear). At pose 2: A and B are blocked at rest; C is clear of O on the
// legs A -> B (y = 0) and B -> C (x = 3), but the label leaves for it from the take-over point
// (0, 0), and that leg passes O: C is rejected; D is taken. Travels: A -> B until 90, then
// (0, 0) -> D.
TEST(LayoutAvoid, OverlappingSpansAreProvenFromTheTakeOverPoint) {
  et::Package p;
  const XY a{-3, 0}, b{3, 0}, c{3, 3}, dd{-3, 3};
  const std::uint32_t oa = square(p, 0.3, a), ob = square(p, 0.3, b), o = square(p, 0.3, {1.5, 1.5});
  for (const std::uint32_t n : {oa, ob, o}) filled(p, n);
  p.base(oa, P::Visible, et::constant({0}));
  p.base(ob, P::Visible, et::constant({0}));
  const std::uint32_t one = p.frames(60), two = p.frames(60), at70 = p.fixed(0), at140 = p.fixed(0);
  p.t().root = p.par({p.seq({p.frames(60), one}), p.seq({p.frames(90), two}), p.seq({p.frames(70), at70}),
                      p.seq({p.frames(140), at140}), p.frames(180)});
  show(p, oa, at70, 1);
  show(p, ob, at140, 1);
  const std::uint32_t label = square(p, 0.2);
  avoid(p, label, {a, b, c, dd}, {oa, ob, o});
  rechoice(p, label, one);
  rechoice(p, label, two);
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  expect_origins(*x, label, {{0, a}, {120, b}, {150, dd}});
  expect_travels(*x, label, {{60, 120, 90, a, b}, {90, 150, 150, {0, 0}, dd}});
}

// ------------------------------------------------------------------ 9. presence

// The fixture's probe hidden over its crossing (frames 50 to 140): UR is taken at frame 0. Hidden
// by its parent while its own Visible stays 1: the same. Hidden only from frame 70, after the
// crossing begins (64.8): UR is rejected.
TEST(LayoutAvoid, AnObstacleObstructsOnlyWhileItMayBeVisible) {
  enum class Hide { Own, Parent, Late };
  for (const Hide h : {Hide::Own, Hide::Parent, Hide::Late}) {
    et::Package p;
    const std::uint32_t g = p.group();
    const std::uint32_t probe = square(p, 0.3, {0, 0}, g);
    filled(p, probe);
    const std::uint32_t move = p.frames(180);
    const std::uint32_t off = p.fixed(0), on = p.fixed(0);
    const std::int64_t from = h == Hide::Late ? 70 : 50;
    p.t().root = p.par({move, p.seq({p.frames(from), off}), p.seq({p.frames(140), on})});
    p.tween(probe, P::Translation, move, et::constant({4, 0.45, 0}), et::constant({-4, 0.45, 0}));
    const std::uint32_t hidden = h == Hide::Parent ? g : probe;
    show(p, hidden, off, 0);
    show(p, hidden, on, 1);
    const std::uint32_t label = square(p, 0.2);
    avoid(p, label, {kUR, kDR}, {probe});
    ir::Diagnostics d;
    auto x = run(p, d);
    ASSERT_TRUE(x) << et::messages(d);
    expect_origins(*x, label, {{0, h == Hide::Late ? kDR : kUR}});
  }
}

// ------------------------------------------------------------------ 10. with M3

// A row 10 wide holds one 2 by 2 square at its left (x = -4); a pose sets its justify to End with
// a span [10, 40), so the square travels to x = 4 along y = 0, through the label's first candidate
// (0, 0), clear of it at both ends. The candidate is rejected; (0, 2) is taken.
TEST(LayoutAvoid, AnItemTravellingThroughACandidateRejectsIt) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0.5}));
  p.pkg->composition->nodes[row]->kind.AsFlexContainer()->width = et::constant({10});
  const std::uint32_t item = p.path(row, et::unit_square());
  const std::uint32_t before = p.frames(10), span = p.frames(30), after = p.frames(10);
  p.t().root = p.seq({before, span, after});
  {
    auto x = std::make_unique<S::LayoutPoseT>();
    x->node = row;
    x->interval = span;
    x->rate = kLinear;
    auto s = std::make_unique<S::LayoutSetT>();
    s->node = row;
    S::FlexContainerT end;
    end.justify = S::FlexJustify::End;
    s->state.Set(std::move(end));
    s->fields.push_back(std::uint16_t((S::FlexContainer::VT_JUSTIFY - 4) / 2));
    x->sets.push_back(std::move(s));
    x->provenance = et::at_line(40);
    p.pkg->composition->layout_poses.push_back(std::move(x));
  }
  const std::uint32_t label = square(p, 0.2);
  avoid(p, label, {{0, 0}, {0, 2}}, {item});
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  ASSERT_EQ(x->travels(item).size(), 1u) << "the item travels";
  expect_origins(*x, label, {{0, {0, 2}}});
}

// Two avoiding nodes in node order: the first takes (3, 0), its one candidate; the second's first
// candidate (3, 0.3) meets it there and is rejected, and its second, (0, 0), where the first would
// stand were it not placed (at its authored origin), is taken.
TEST(LayoutAvoid, ALaterNodeAvoidsAnEarlierOneWhereItWasPlaced) {
  et::Package p;
  p.t().root = p.seq({p.frames(10)});
  const std::uint32_t first = square(p, 0.2), second = square(p, 0.2);
  avoid(p, first, {{3, 0}}, {});
  avoid(p, second, {{3, 0.3}, {0, 0}}, {first});
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  expect_origins(*x, first, {{0, {3, 0}}});
  expect_origins(*x, second, {{0, {0, 0}}});
  EXPECT_EQ(jl::last_avoid_work().places, 1u);
}

// A chain: each label's obstacle takes, once, where the label before it was placed, so each choice
// needs a value of the scene at an instant that the placement before it changed. Label k's obstacle
// stands beside it at its predecessor's x, over the label's first candidate (x = 0) or its second
// (x = 3), so the choices alternate; from a scene without the last placement every predecessor would
// stand at its authored x = 0, and every label would take 3. One scene evaluator serves them all:
// making one prepares the whole package, so one per avoiding node costs the square of a video's length.
TEST(LayoutAvoid, AChainOfPlacementsIsReadFromOneScene) {
  for (const int count : {4, 16}) {
    SCOPED_TRACE(count);
    et::Package p;
    const std::uint32_t lead = p.frames(5), span = p.frames(10);
    p.t().root = p.seq({lead, span});
    std::vector<std::uint32_t> labels;
    std::vector<double> want;
    const std::uint32_t still = square(p, 0.2);
    filled(p, still);
    for (int k = 0; k < count; ++k) {
      std::uint32_t o = still;
      if (k > 0) {
        // Between the two candidates and far above until its clip starts, then at (its predecessor's x, k).
        o = square(p, 0.2, {1.5, 50});
        filled(p, o);
        progress(p, o, P::Translation, span,
                 {captured(p, labels.back(), S::ReadChannel::World, 12), p.b.constant(double(k)), p.b.constant(0)});
      }
      const std::uint32_t label = square(p, 0.2);
      avoid(p, label, {{0, double(k)}, {3, double(k)}}, {o});
      labels.push_back(label);
      want.push_back(k % 2 == 0 ? 3.0 : 0.0);
    }
    ir::Diagnostics d;
    auto x = run(p, d);
    ASSERT_TRUE(x) << et::messages(d);
    for (int k = 0; k < count; ++k) expect_origins(*x, labels[std::size_t(k)], {{0, {want[std::size_t(k)], double(k)}}});
    EXPECT_EQ(jl::last_avoid_work().places, std::uint32_t(count - 1));
    EXPECT_EQ(jl::last_avoid_work().scenes, 1u);
  }
}

// What the pass refuses before it chooses: a container that avoids, an item in a flow, an obstacle
// that is the node's own parent, an obstacle that reads a later avoiding node, and a re-choice pose
// on a node that does not avoid.
TEST(LayoutAvoid, WhatThePassRefusesBeforeItChooses) {
  {
    et::Package p;
    p.t().root = p.seq({p.frames(10)});
    const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
    p.path(row, et::unit_square());
    avoid(p, row, {{0, 0}}, {});
    ir::Diagnostics d;
    EXPECT_FALSE(run(p, d));
    const auto m = messages_of(d, "LAYOUT_UNSUPPORTED");
    ASSERT_EQ(m.size(), 1u) << et::messages(d);
    EXPECT_TRUE(has(m[0], "place the container by its own transform, or let a node that holds no container avoid"))
        << m[0];
    EXPECT_FALSE(has(m[0], "inside a group")) << m[0];
  }
  {  // why not a group that avoids: a group holding a container has no extent before the solve
    et::Package p;
    p.t().root = p.seq({p.frames(10)});
    const std::uint32_t g = p.group();
    const std::uint32_t row = jt::flex(p, g, et::constant({0}));
    p.path(row, et::unit_square());
    avoid(p, g, {{0, 0}}, {});
    ir::Diagnostics d;
    EXPECT_FALSE(run(p, d));
    EXPECT_TRUE(d.has_errors()) << et::messages(d);
  }
  {
    et::Package p;
    p.t().root = p.seq({p.frames(10)});
    const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
    const std::uint32_t item = p.path(row, et::unit_square());
    avoid(p, item, {{0, 0}}, {});
    ir::Diagnostics d;
    EXPECT_FALSE(run(p, d));
    const auto m = messages_of(d, "LAYOUT_UNSUPPORTED");
    ASSERT_EQ(m.size(), 1u) << et::messages(d);
    EXPECT_TRUE(has(m[0], "take it out of the flow")) << m[0];
  }
  {
    et::Package p;
    p.t().root = p.seq({p.frames(10)});
    const std::uint32_t g = p.group();
    const std::uint32_t label = square(p, 0.2, {0, 0}, g);
    avoid(p, label, {{0, 0}}, {g});
    ir::Diagnostics d;
    EXPECT_FALSE(run(p, d));
    const auto m = messages_of(d, "PACKAGE_INVALID");
    ASSERT_EQ(m.size(), 1u) << et::messages(d);
    EXPECT_TRUE(has(m[0], "its ancestor or its descendant")) << m[0];
  }
  {
    et::Package p;
    p.t().root = p.seq({p.frames(10)});
    const std::uint32_t follower = square(p, 0.1);
    const std::uint32_t first = square(p, 0.2), later = square(p, 0.2);
    p.base(follower, P::Translation,
           et::expr({read(p, later, S::ReadChannel::Property, 0).id, p.b.constant(1).id, p.b.constant(0).id}));
    avoid(p, first, {{0, 0}}, {follower});
    avoid(p, later, {{3, 3}}, {});
    ir::Diagnostics d;
    EXPECT_FALSE(run(p, d));
    const auto m = messages_of(d, "BAKE_INPUT_UNAVAILABLE");
    ASSERT_EQ(m.size(), 1u) << et::messages(d);
    EXPECT_TRUE(has(m[0], "which avoidance places later")) << m[0];
    EXPECT_TRUE(has(m[0], "Declare that one first")) << m[0];
  }
  {
    et::Package p;
    const std::uint32_t iv = p.frames(10);
    p.t().root = p.seq({iv});
    const std::uint32_t plain = square(p, 0.2);
    rechoice(p, plain, iv);
    ir::Diagnostics d;
    EXPECT_FALSE(run(p, d));
    const auto m = messages_of(d, "PACKAGE_INVALID");
    ASSERT_EQ(m.size(), 1u) << et::messages(d);
    EXPECT_TRUE(has(m[0], "is neither a flex or grid container nor a node that states avoid")) << m[0];
  }
}

// A container's pose with no sets (what `row.animate.add()` with no items declares) keeps the
// behaviour it had before avoidance: with a span it moves nothing and warns of it
// (LAYOUT_SPAN_MOVES_NOTHING); with none it is silent; the boxes are those of the package without
// it, and no travel is written. A label that avoids beside it is placed as usual.
TEST(LayoutAvoid, AContainersPoseWithNoSetsKeepsTodaysBehaviour) {
  const auto rows_of = [](bool posed, bool spanned, bool label, ir::Diagnostics& d) {
    et::Package p;
    const std::uint32_t row = jt::flex(p, 0, et::constant({0.5}));
    const std::uint32_t a = p.path(row, et::unit_square()), b = p.path(row, et::unit_square());
    const std::uint32_t before = p.frames(10), span = spanned ? p.frames(20) : p.fixed(0), after = p.frames(10);
    p.t().root = p.seq({before, span, after});
    if (posed) {
      auto x = std::make_unique<S::LayoutPoseT>();
      x->node = row;
      x->interval = span;
      x->rate = kLinear;
      x->provenance = et::at_line(40);
      p.pkg->composition->layout_poses.push_back(std::move(x));
    }
    std::uint32_t l = 0;
    if (label) {
      l = square(p, 0.2);
      avoid(p, l, {{0, 3}}, {row});
    }
    auto x = run(p, d);
    if (!label) EXPECT_EQ(jl::last_avoid_work().scanned, 0u) << "no avoid: the pass walks no node";
    std::vector<std::vector<double>> out;
    if (!x) return out;
    EXPECT_EQ(x->travels(a).size() + x->travels(b).size(), 0u);
    for (const std::uint32_t n : {a, b, l})
      for (const S::LayoutBox* box : x->boxes(n))
        out.push_back({double(n), double(box->frame()), box->origin()->x(), box->origin()->y()});
    return out;
  };
  for (const bool spanned : {true, false})
    for (const bool label : {false, true}) {
      ir::Diagnostics plain, posed;
      const auto want = rows_of(false, spanned, label, plain);
      const auto got = rows_of(true, spanned, label, posed);
      ASSERT_FALSE(want.empty()) << et::messages(plain);
      EXPECT_EQ(got, want) << "spanned " << spanned << ", label " << label << "\n" << et::messages(posed);
      EXPECT_TRUE(plain.items().empty()) << et::messages(plain);
      const auto warned = messages_of(posed, "LAYOUT_SPAN_MOVES_NOTHING");
      EXPECT_EQ(warned.size(), spanned ? 1u : 0u) << et::messages(posed);
      EXPECT_EQ(posed.items().size(), warned.size()) << et::messages(posed);
      if (spanned && !warned.empty())
        EXPECT_TRUE(has(warned[0], "the layout pose Composition.layout_poses[0] (scene.py:40): it declares a span, "
                                   "frames 10 to 30, and moves no node"))
            << warned[0];
    }
}

// ------------------------------------------------------------------ 12. review fixes

// A label shown only where its own world x exceeds 1, authored at x = 0 (hidden there): its
// presence is read at the candidate, as its box is. At (5, 0) it would show over a filled obstacle,
// so that candidate is rejected and (5, 3) is taken. With the visibility taken once, at its clip's
// start (a captured read, which no trial can answer), the label is counted as possibly visible
// throughout: the same choice, and the refused reads counted.
TEST(LayoutAvoid, AVisibilityThatReadsTheNodesOwnPlaceIsReadAtTheCandidate) {
  for (const bool once : {false, true}) {
    et::Package p;
    const std::uint32_t all = p.frames(30);
    p.t().root = p.seq({all});
    const std::uint32_t o = square(p, 0.3, {5, 0});
    filled(p, o);
    const std::uint32_t label = square(p, 0.2);
    if (once)
      progress(p, label, P::Visible, all, {ev::lt(p.b.constant(1), captured(p, label, S::ReadChannel::World, 12))});
    else
      p.base(label, P::Visible, et::expr({ev::lt(p.b.constant(1), read(p, label, S::ReadChannel::World, 12)).id}));
    avoid(p, label, {{5, 0}, {5, 3}}, {o});
    ir::Diagnostics d;
    auto x = run(p, d);
    ASSERT_TRUE(x) << "once " << once << "\n" << et::messages(d);
    EXPECT_TRUE(d.items().empty()) << et::messages(d);
    expect_origins(*x, label, {{0, {5, 3}}});
    EXPECT_EQ(jl::last_avoid_work().unknown_presence > 0, once);
  }
}

// A 60-frame scene renders frames 0-59: an obstacle that shows over UR only at frame 60 does not
// block it. A re-choice whose span ends at the scene's end is proven over all of its travel: the way
// from B to A meets OA, which shows at A from frame 59, in the travel's last frame; A is rejected
// and C taken.
TEST(LayoutAvoid, TheLastChoiceIsProvenToTheScenesLastFrame) {
  {
    et::Package p;
    const std::uint32_t at60 = p.fixed(0);
    p.t().root = p.par({p.frames(60), p.seq({p.frames(60), at60})});
    const std::uint32_t o = square(p, 0.3, kUR);
    filled(p, o);
    p.base(o, P::Visible, et::constant({0}));
    show(p, o, at60, 1);
    const std::uint32_t label = square(p, 0.2);
    avoid(p, label, {kUR, kDR}, {o});
    ir::Diagnostics d;
    auto x = run(p, d);
    ASSERT_TRUE(x) << et::messages(d);
    expect_origins(*x, label, {{0, kUR}});
  }
  {
    et::Package p;
    const XY a{-2, 0}, b{2, 0}, c{0, -2};
    const std::uint32_t oa1 = square(p, 0.3, a), oc = square(p, 0.3, c), oa2 = square(p, 0.3, a);
    for (const std::uint32_t o : {oa1, oc, oa2}) filled(p, o);
    p.base(oa2, P::Visible, et::constant({0}));
    const std::uint32_t at30 = p.fixed(0), span = p.frames(30), at59 = p.fixed(0);
    p.t().root = p.par({p.seq({p.frames(30), at30, span}), p.seq({p.frames(59), at59})});
    show(p, oa1, at30, 0);
    show(p, oc, at30, 0);
    show(p, oa2, at59, 1);
    const std::uint32_t label = square(p, 0.2);
    avoid(p, label, {a, c, b}, {oa1, oc, oa2});
    rechoice(p, label, span);
    ir::Diagnostics d;
    auto x = run(p, d);
    ASSERT_TRUE(x) << et::messages(d);
    expect_origins(*x, label, {{0, b}, {60, c}});
    expect_travels(*x, label, {{30, 60, 60, b, c}});
  }
}

// A group obstacle obstructs by what beneath it may show: its child over UR is hidden throughout,
// its other child far away, so UR is taken.
TEST(LayoutAvoid, AGroupObstacleObstructsOnlyByWhatMayShow) {
  et::Package p;
  p.t().root = p.seq({p.frames(30)});
  const std::uint32_t g = p.group();
  const std::uint32_t hidden = square(p, 0.3, kUR, g), shown = square(p, 0.3, {-3, -3}, g);
  filled(p, hidden);
  filled(p, shown);
  p.base(hidden, P::Visible, et::constant({0}));
  const std::uint32_t label = square(p, 0.2);
  avoid(p, label, {kUR, kDR}, {g});
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  expect_origins(*x, label, {{0, kUR}});
}

// A gap exactly the clearance (0.25: every edge a binary fraction, nothing moving) is not proven
// (the proof rounds the gap down), and no instant finds the boxes closer than the clearance: the
// refusal says the build could not separate them, not that the obstacle is in the way.
TEST(LayoutAvoid, AGapAtTheClearanceIsNotSaidToBeInTheWay) {
  et::Package p;
  p.t().root = p.seq({p.frames(10)});
  const std::uint32_t o = square(p, 0.25);
  filled(p, o);
  p.base(o, P::StrokeWidth, et::constant({0}));
  const std::uint32_t label = square(p, 0.25);
  avoid(p, label, {{0.75, 0}}, {o}, 0.25);
  ir::Diagnostics d;
  EXPECT_FALSE(run(p, d));
  const auto m = messages_of(d, "AVOID_NO_CLEAR_CANDIDATE");
  ASSERT_EQ(m.size(), 1u) << et::messages(d);
  print(d);
  EXPECT_TRUE(has(m[0], "candidate 0 (0.75, 0): the build could not separate it from Path (node 1, scene.py:11)")) << m[0];
  EXPECT_FALSE(has(m[0], "in the way")) << m[0];
}

// A refusal's work is bounded by what its message needs. B is blocked where it stays (OB from frame
// 10) over 900 frames; A's way from B leaves OB at frame 10 and passes O2 (half-size 1) for some 530
// frames of the 800-frame span, and A is blocked where it stays (OA). The searches stop at the first and last unproven
// range: a few hundred range tests, not one per sixteenth of a frame; and A's message does not say
// it is blocked only on its way.
TEST(LayoutAvoid, ARefusalsWorkIsBoundedByItsMessage) {
  et::Package p;
  const XY a{-2, 0}, b{2, 0};
  const std::uint32_t ob = square(p, 0.3, b), o2 = square(p, 1.0), oa = square(p, 0.3, a);
  for (const std::uint32_t o : {ob, o2, oa}) filled(p, o);
  p.base(ob, P::Visible, et::constant({0}));
  const std::uint32_t at10 = p.fixed(0), span = p.frames(800);
  p.t().root = p.par({p.seq({p.frames(10), span, p.frames(100)}), p.seq({p.frames(10), at10})});
  show(p, ob, at10, 1);
  const std::uint32_t label = square(p, 0.2);
  avoid(p, label, {b, a}, {ob, o2, oa});
  rechoice(p, label, span);
  ir::Diagnostics d;
  EXPECT_FALSE(run(p, d));
  const auto m = messages_of(d, "AVOID_NO_CLEAR_CANDIDATE");
  ASSERT_EQ(m.size(), 1u) << et::messages(d);
  print(d);
  EXPECT_TRUE(has(m[0], "candidate 0 (2, 0): Path (node 1, scene.py:11) is in the way at frame 10 (not proven clear over "
                        "frames 10-909)"))
      << m[0];
  EXPECT_TRUE(has(m[0], "candidate 1 (-2, 0): Path (node 1, scene.py:11) is in the way at frame 10 (not proven clear "
                        "over frames 10-"))
      << m[0];
  EXPECT_FALSE(has(m[0], "not where it stays")) << m[0];
  EXPECT_FALSE(has(m[0], "run_time=0")) << m[0];
  EXPECT_LT(jl::last_avoid_work().ranges, 2000u);
}

// The bounded check's findings.

// An outline square of half-size 0.25 with a stroke 0.5 wide: its edge segments reach x = 0.5, the
// footprint's edge rounded outward to 0.5000000000000001. A label of half-size 0.25 at x = 1 is
// exactly the clearance (0.25) from it: not proven, and no hit witnessed beyond rounding, so the
// build says it could not separate them.
TEST(LayoutAvoid, AnOutwardRoundedFootprintIsNoWitness) {
  et::Package p;
  p.t().root = p.seq({p.frames(10)});
  const std::uint32_t o = square(p, 0.25);
  p.base(o, P::StrokeWidth, et::constant({0.5}));
  const std::uint32_t label = square(p, 0.25);
  avoid(p, label, {{1, 0}}, {o}, 0.25);
  ir::Diagnostics d;
  EXPECT_FALSE(run(p, d));
  const auto m = messages_of(d, "AVOID_NO_CLEAR_CANDIDATE");
  ASSERT_EQ(m.size(), 1u) << et::messages(d);
  print(d);
  EXPECT_TRUE(has(m[0], "candidate 0 (1, 0): the build could not separate it from Path (node 1, scene.py:11)")) << m[0];
  EXPECT_FALSE(has(m[0], "in the way")) << m[0];
}

// An obstacle over the label's one candidate shows only at frames 0 and 99: the frame witnessed
// and the span not proven clear are said apart.
TEST(LayoutAvoid, TheWitnessedFrameIsSaidApartFromTheUnprovenSpan) {
  et::Package p;
  const std::uint32_t at0 = p.fixed(0), at1 = p.fixed(0), at99 = p.fixed(0);
  p.t().root = p.par({p.frames(100), p.seq({at0, p.frames(1), at1}), p.seq({p.frames(99), at99})});
  const std::uint32_t o = square(p, 0.3, kUR);
  filled(p, o);
  p.base(o, P::Visible, et::constant({0}));
  show(p, o, at0, 1);
  show(p, o, at1, 0);
  show(p, o, at99, 1);
  const std::uint32_t label = square(p, 0.2);
  avoid(p, label, {kUR}, {o});
  ir::Diagnostics d;
  EXPECT_FALSE(run(p, d));
  const auto m = messages_of(d, "AVOID_NO_CLEAR_CANDIDATE");
  ASSERT_EQ(m.size(), 1u) << et::messages(d);
  print(d);
  EXPECT_TRUE(has(m[0], "candidate 0 (0.5, 0.5): Path (node 1, scene.py:11) is in the way at frame 0 (not proven clear "
                        "over frames 0-99)"))
      << m[0];
}

// The label's presence is taken once (the trial refused, the fallback answered); its obstacle
// follows a Spring, which the range evaluator refuses: the refusal names the Spring and not the
// trial, which the fallback answered.
TEST(LayoutAvoid, AnAnsweredTrialRefusalIsNoCause) {
  et::Package p;
  const std::uint32_t sprung = square(p, 0.1, {-3, -3});
  const std::uint32_t all = p.frames(30);
  p.t().root = p.seq({all});
  p.spring(sprung, P::Translation, all, et::constant({-2, -3, 0}), 40, 6);
  const std::uint32_t o = square(p, 0.3);
  filled(p, o);
  p.base(o, P::Translation,
         et::expr({read(p, sprung, S::ReadChannel::Property, 0).id, p.b.constant(3).id, p.b.constant(0).id}));
  const std::uint32_t label = square(p, 0.2);
  progress(p, label, P::Visible, all, {ev::lt(p.b.constant(1), captured(p, label, S::ReadChannel::World, 12))});
  avoid(p, label, {{5, 0}}, {o});
  ir::Diagnostics d;
  EXPECT_FALSE(run(p, d));
  print(d);
  ASSERT_TRUE(d.has_errors());
  bool spring = false;
  for (const ir::Diagnostic& x : d.items()) {
    EXPECT_FALSE(has(x.message, "on trial")) << x.message;
    spring = spring || has(x.message, "Spring");
  }
  EXPECT_TRUE(spring) << et::messages(d);
}

// ------------------------------------------------------------------ 11. cost

// The figures for the slot report and for C1 (run with --gtest_also_run_disabled_tests): the
// fixture's build through layout with and without avoidance, median of five; and per place() and
// per candidate on the fixture and on a composed scene of 50 avoiding labels and 200 moving
// obstacles.
TEST(LayoutAvoid, DISABLED_Figures) {
  using Clock = std::chrono::steady_clock;
  const auto median = [](std::vector<double> v) {
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
  };
  const auto ms = [](Clock::time_point t0) { return std::chrono::duration<double, std::milli>(Clock::now() - t0).count(); };
  for (const bool avoiding : {false, true}) {
    std::vector<double> times;
    for (int k = 0; k < 5; ++k) {
      Scene1 s(avoiding);
      ir::Diagnostics d;
      const auto t0 = Clock::now();
      auto x = run(s.p, d);
      times.push_back(ms(t0));
      ASSERT_TRUE(x) << et::messages(d);
    }
    std::printf("FIGURE fixture build through layout, %s avoidance: median of 5 %.3f ms (", avoiding ? "with" : "without",
                median(times));
    for (const double t : times) std::printf(" %.3f", t);
    std::printf(" )\n");
    if (avoiding) {
      const jl::AvoidWork& w = jl::last_avoid_work();
      std::printf("FIGURE fixture pass: close+create %.3f ms, %llu candidates in %.3f ms (%.3f ms each), %llu ranges\n",
                  w.close_ns / 1e6, (unsigned long long)w.candidates, w.choose_ns / 1e6,
                  w.choose_ns / 1e6 / double(w.candidates), (unsigned long long)w.ranges);
    }
  }
  // 200 obstacles of half-size 0.05 on a 20 by 10 grid (0.7 by 0.8 apart), each sliding 0.2 right
  // and 0.3 up over the scene's 120 frames, so it crosses the places above it; 50 labels of
  // half-size 0.08, each beside one obstacle with four candidates (UR, UL, DR, DL at 0.25), avoiding
  // every obstacle and every label before it. UR and UL are crossed, so each label takes DR.
  std::vector<double> times;
  jl::AvoidWork w;
  std::unique_ptr<Staged> last;
  std::vector<std::uint32_t> obstacles, labels;
  for (int k = 0; k < 5; ++k) {
    et::Package p;
    const std::uint32_t move = p.frames(120);
    p.t().root = p.seq({move});
    obstacles.clear();
    labels.clear();
    std::vector<XY> at;
    for (int i = 0; i < 20; ++i)
      for (int j = 0; j < 10; ++j) {
        const XY c{-6.65 + 0.7 * i, -3.6 + 0.8 * j};
        const std::uint32_t o = square(p, 0.05, c);
        p.tween(o, P::Translation, move, et::constant({c[0], c[1], 0}), et::constant({c[0] + 0.2, c[1] + 0.3, 0}));
        obstacles.push_back(o);
        at.push_back(c);
      }
    for (int l = 0; l < 50; ++l) {
      const XY c = at[std::size_t(l * 4)];
      const std::uint32_t label = square(p, 0.08);
      std::vector<std::uint32_t> avoid_these = obstacles;
      avoid_these.insert(avoid_these.end(), labels.begin(), labels.end());
      avoid(p, label, {{c[0] + 0.25, c[1] + 0.25}, {c[0] - 0.25, c[1] + 0.25}, {c[0] + 0.25, c[1] - 0.25},
                       {c[0] - 0.25, c[1] - 0.25}},
            avoid_these, 0.05);
      labels.push_back(label);
    }
    ir::Diagnostics d;
    const auto t0 = Clock::now();
    auto x = run(p, d);
    times.push_back(ms(t0));
    ASSERT_TRUE(x) << et::messages(d);
    w = jl::last_avoid_work();
    last = std::move(x);
  }
  std::printf("FIGURE 50 labels x 200 obstacles, build through layout: median of 5 %.1f ms\n", median(times));
  std::printf("FIGURE 50x200 pass (last run): close+create %.3f ms; %u place() in %.3f ms (%.3f ms each); "
              "%llu candidates in %.3f ms (%.3f ms each); %llu ranges\n",
              w.close_ns / 1e6, w.places, w.place_ns / 1e6, w.place_ns / 1e6 / std::max(1u, w.places),
              (unsigned long long)w.candidates, w.choose_ns / 1e6, w.choose_ns / 1e6 / double(w.candidates),
              (unsigned long long)w.ranges);
  // What place() costs beyond its own repack: it clears every answer, so the next node's queries
  // of obstacles that do not depend on the node placed start cold. On the built package: the 200
  // obstacles' presence and footprints over the scene cold, warm, and cold again after one place().
  ir::Diagnostics d;
  auto file = last->build->closed_so_far(d);
  ASSERT_TRUE(file) << et::messages(d);
  auto container = ir::parse_container(file->file, ir::Verify::Full, d);
  ASSERT_TRUE(container) << et::messages(d);
  auto r = ev::RangeEvaluator::create(*container, d);
  ASSERT_TRUE(r) << et::messages(d);
  const std::int64_t end = ev::FrameGrid(60, 1).frame_start(121);
  const auto all = [&]() {
    const auto t0 = Clock::now();
    for (const std::uint32_t o : obstacles) {
      EXPECT_TRUE(r->visible(o, 0, end, d));
      EXPECT_TRUE(r->footprint(o, 0, end, d));
    }
    return ms(t0);
  };
  const double cold = all(), warm = all();
  const ev::PlacedPose moved[1] = {{1, {0, 0}}};
  const auto t0 = Clock::now();
  ASSERT_TRUE(r->place(labels[0], moved, d)) << et::messages(d);
  const double place = ms(t0), after = all();
  std::printf("FIGURE 200 obstacles' presence and footprint over the scene: cold %.3f ms, warm %.3f ms; one place() "
              "%.3f ms, then cold again %.3f ms\n",
              cold, warm, place, after);
}

// ------------------------------------------------------------------ under the camera's view group

// The 2D camera's content hangs from its view group (package.fbs Composition.view_group), whose
// transform is the camera's. Avoidance measures below it (layout_avoid.h, The frame): the choice
// and every baked row are the same bytes under any value of the camera, constant, animated or
// following time, as with no view group at all.

// The group's StrokeScale as the SDK's camera writes it: abs() of a live read of its own Scale's x.
void sdk_stroke(et::Package& p, std::uint32_t g) {
  p.base(g, P::StrokeScale, et::expr({ev::abs(read(p, g, S::ReadChannel::Property, 0, P::Scale)).id}));
}

struct ViewCamera {
  const char* name;
  bool view = true;  // the group is the composition's view group
  std::function<void(et::Package&, std::uint32_t g, std::uint32_t move, std::uint32_t slide)> set;
};

std::vector<ViewCamera> view_cameras() {
  using F = std::function<void(et::Package&, std::uint32_t, std::uint32_t, std::uint32_t)>;
  const F none = [](et::Package&, std::uint32_t, std::uint32_t, std::uint32_t) {};
  return {
      {"no view group (a plain group)", false, none},
      {"the identity", true, none},
      {"a constant zoom of 2.5, its stroke scale the constant 2.5", true,
       [](et::Package& p, std::uint32_t g, std::uint32_t, std::uint32_t) {
         p.base(g, P::Scale, et::constant({2.5, 2.5, 1}));
         p.base(g, P::StrokeScale, et::constant({2.5}));
       }},
      {"a constant pan, a zoom of 1e-3 and a turn", true,
       [](et::Package& p, std::uint32_t g, std::uint32_t, std::uint32_t) {
         p.base(g, P::Scale, et::constant({1e-3, 1e-3, 1}));
         p.base(g, P::Angle, et::constant({0.7}));
         p.base(g, P::Translation, et::constant({3, -2, 0}));
         sdk_stroke(p, g);
       }},
      {"a mirrored zoom of 1e3 and a turn about z", true,
       [](et::Package& p, std::uint32_t g, std::uint32_t, std::uint32_t) {
         p.base(g, P::Scale, et::constant({-1e3, -1e3, 1}));
         p.base(g, P::Angle, et::constant({2 * std::atan2(0.6, 0.8)}));  // the camera turns by Angle
         p.base(g, P::Translation, et::constant({-0.25, 17, 0}));
         sdk_stroke(p, g);
       }},
      {"an animated zoom, turn and pan", true,
       [](et::Package& p, std::uint32_t g, std::uint32_t move, std::uint32_t slide) {
         p.tween(g, P::Scale, move, et::constant({1, 1, 1}), et::constant({40, 40, 1}));
         p.tween(g, P::Angle, move, et::constant({0}), et::constant({2.2}));
         p.tween(g, P::Translation, slide, et::constant({0, 0, 0}), et::constant({-5, 3, 0}));
         sdk_stroke(p, g);
       }},
      {"a zoom and pan that follow time", true,
       [](et::Package& p, std::uint32_t g, std::uint32_t, std::uint32_t) {
         const ev::E pan = p.b.time(), k = pan * 3.0 + 0.25, zero = p.b.constant(0.0), one = p.b.constant(1.0);
         p.base(g, P::Scale, et::expr({k.id, k.id, one.id}));
         p.base(g, P::Translation, et::expr({pan.id, zero.id, zero.id}));
         sdk_stroke(p, g);
       }},
  };
}

// The scene, in the group's units: a filled square `block` of half-size 0.5 slides from the origin
// to (2, 0) over `move` (frames [0, 30)); a stroked function curve y = t^2 / 2 - 1.5 over t in
// [-1, 1] lies below it; the label (half-size 0.2, clearance 0.1) tries (0, 0), which the block
// holds, then (0, -1.2), which the curve's stroke comes within 0.1 of, then (0, 1.2), and chooses
// again at the end of `slide` (frames [30, 40)), travelling to (0, 0) once the block has gone.
// At a zoom of 1e-3 every gap is under the clearance in frame units, at 1e3 every one far over it.
struct ViewLayout {
  et::Package p;
  std::uint32_t group = 0, block = 0, curve = 0, label = 0;
  explicit ViewLayout(const ViewCamera& camera) {
    group = p.group();
    p.pkg->composition->nodes[group]->key = "view";
    if (camera.view) p.pkg->composition->view_group = group;
    const std::uint32_t move = p.frames(30), slide = p.frames(10), hold = p.frames(10);
    p.t().root = p.seq({move, slide, hold});
    camera.set(p, group, move, slide);
    block = square(p, 0.5, {0, 0}, group);
    filled(p, block);
    p.tween(block, P::Translation, move, et::constant({0, 0, 0}), et::constant({2, 0, 0}));
    const ev::E t = p.b.param(0);
    curve = p.curve(group, t, 0.5 * (t * t) + -1.5, -1, 1);
    label = square(p, 0.2, {0, 0}, group);
    avoid(p, label, {{0, 0}, {0, -1.2}, {0, 1.2}}, {block, curve});
    rechoice(p, label, slide);
  }
};

// Every baked layout row and travel row, field by field, as bytes.
std::string rows_of(Staged& x) {
  std::string out;
  const auto put = [&](const auto& v) { out.append(reinterpret_cast<const char*>(&v), sizeof v); };
  if (const auto* boxes = x.baked().layout())
    for (const S::LayoutBox* b : *boxes) {
      put(b->node()), put(b->frame()), put(b->baseline());
      for (const S::Vec2* v : {b->min(), b->max(), b->origin()}) put(v->x()), put(v->y());
    }
  out += '|';
  if (const auto* travels = x.baked().layout_travel())
    for (const S::LayoutTravel* t : *travels) {
      put(t->node()), put(t->start()), put(t->end()), put(t->until()), put(t->rate());
      for (const S::Vec2* v : {t->from(), t->to()}) put(v->x()), put(v->y());
    }
  return out;
}

TEST(ViewGroupLayout, AvoidanceBakesTheSameRowsUnderEveryCamera) {
  std::optional<std::string> want;
  for (const ViewCamera& c : view_cameras()) {
    SCOPED_TRACE(c.name);
    ViewLayout s(c);
    ir::Diagnostics d;
    auto x = run(s.p, d);
    ASSERT_TRUE(x) << et::messages(d);
    EXPECT_TRUE(d.items().empty()) << et::messages(d);
    // The third candidate at frame 0 (the block holds the first, the curve's stroke comes within
    // the clearance of the second), the first from the end of the slide, travelling over it.
    expect_origins(*x, s.label, {{0, {0, 1.2}}, {40, {0, 0}}});
    expect_travels(*x, s.label, {{30, 40, 40, {0, 1.2}, {0, 0}}});
    const std::string got = rows_of(*x);
    if (!want) want = got;
    EXPECT_EQ(got, *want) << "the baked rows differ from the first camera's";
  }
}

// The curve decides the second candidate: without it the label takes (0, -1.2) at frame 0 under
// every camera, so its footprint, measured below the group, is what refused that candidate.
TEST(ViewGroupLayout, TheCurveObstacleDecidesUnderEveryCamera) {
  for (const ViewCamera& c : view_cameras()) {
    SCOPED_TRACE(c.name);
    ViewLayout s(c);
    s.p.pkg->composition->nodes[s.label]->avoid->obstacles = {s.block};
    ir::Diagnostics d;
    auto x = run(s.p, d);
    ASSERT_TRUE(x) << et::messages(d);
    const auto rows = x->boxes(s.label);
    ASSERT_FALSE(rows.empty());
    EXPECT_EQ(rows[0]->origin()->y(), -1.2);
  }
}

// A node and an obstacle on two sides of the view group are refused by validation (check_view_group,
// PACKAGE_INVALID) before the stage measures them: an obstacle outside the group for a node under
// it, one that is the group, one under it for a node outside it. The remedy as worded (both under
// the group) builds. TheStageRefusesAcrossTheGroupWithoutValidation holds the stage's own copy.
TEST(ViewGroupLayout, AnObstacleOnTheOtherSideOfTheGroupIsRefused) {
  const auto refused = [](et::Package& p, const std::string& part) {
    ir::Diagnostics d;
    EXPECT_FALSE(run(p, d));
    const auto said = messages_of(d, "PACKAGE_INVALID");
    ASSERT_EQ(said.size(), 1u) << et::messages(d);
    EXPECT_TRUE(has(said[0], part)) << said[0];
    EXPECT_TRUE(has(said[0], "an avoider and its obstacles are on one side of the view group, all under it or none "
                             "under it nor holding it"))
        << said[0];
  };
  ViewLayout s(view_cameras()[1]);  // its re-choice pose kept: validation reaches check_view_group
  const std::uint32_t outside = square(s.p, 0.3, {3, 3}, 0);
  s.p.pkg->composition->nodes[s.label]->avoid->obstacles.push_back(outside);
  refused(s.p, "which lies outside the view group Group[view] (node 1), while it lies under it");

  et::Package p;
  const std::uint32_t g = p.group();
  p.pkg->composition->nodes[g]->key = "view";
  p.pkg->composition->view_group = g;
  p.t().root = p.frames(10);
  const std::uint32_t inside = square(p, 0.3, {0, 0}, g);
  const std::uint32_t label = square(p, 0.2, {0, 0}, 0);
  avoid(p, label, {{3, 0}}, {g});
  refused(p, "which is the view group Group[view] (node 1), while it lies outside it");
  p.pkg->composition->nodes[label]->avoid->obstacles = {inside};
  refused(p, "which lies under the view group Group[view] (node 1), while it lies outside it");
  // The remedy as worded: both under the group builds.
  p.pkg->composition->nodes[label]->parent = std::int32_t(g);
  ir::Diagnostics ok;
  auto x = run(p, ok);
  ASSERT_TRUE(x) << et::messages(ok);
  expect_origins(*x, label, {{0, {3, 0}}});
}

// In a package with a view group, a node and its obstacles that all lie outside the group measure in
// frame units, as without one (range.h's coordinates): the camera's zoom (0.25, under which the
// first candidate's gap would be four times as wide in the group's units) reaches neither, and the
// rows are those of a package with no view group.
TEST(ViewGroupLayout, OutsideTheGroupAvoidanceMeasuresInFrameUnits) {
  std::optional<std::string> want;
  for (const bool grouped : {false, true}) {
    SCOPED_TRACE(grouped);
    et::Package p;
    p.t().root = p.frames(10);
    const std::uint32_t g = p.group();
    const std::uint32_t block = square(p, 0.5, {0, 0}, 0);
    filled(p, block);
    const std::uint32_t label = square(p, 0.2, {0, 0}, 0);
    filled(p, square(p, 0.5, {0, 0}, g));  // the group's content: camera content where it is the view group
    if (grouped) {
      p.pkg->composition->view_group = g;
      p.base(g, P::Scale, et::constant({0.25, 0.25, 1}));
      sdk_stroke(p, g);
    }
    // (0.85, 0) keeps 0.13 from the block's stroke in frame units: clear of 0.1.
    avoid(p, label, {{0.85, 0}, {3, 0}}, {block});
    ir::Diagnostics d;
    auto x = run(p, d);
    ASSERT_TRUE(x) << et::messages(d);
    expect_origins(*x, label, {{0, {0.85, 0}}});
    const std::string got = rows_of(*x);
    if (!want) want = got;
    EXPECT_EQ(got, *want);
  }
}

// A flex row under the camera's view group: three squares (half-size 1) in a row 10 wide with a
// gap of 0.5, the gap growing to 1 over a span (frames [10, 30)), so the second and third travel;
// a label avoids the third, which travels, taking (1, 1.4) above it (it would meet it at (1, 0)).
// The stage works in the container's coordinates (layout.cpp, layout_items.cpp: an item's subtree
// down from it, never its ancestors), and avoidance below the group: every row is the camera's
// identity's.
struct ViewRow {
  et::Package p;
  std::uint32_t group = 0, row = 0, label = 0;
  std::vector<std::uint32_t> items;
  explicit ViewRow(const ViewCamera& camera) {
    group = p.group();
    p.pkg->composition->nodes[group]->key = "view";
    if (camera.view) p.pkg->composition->view_group = group;
    const std::uint32_t before = p.frames(10), span = p.frames(20), after = p.frames(10);
    p.t().root = p.seq({before, span, after});
    camera.set(p, group, before, span);
    row = jt::flex(p, group, et::constant({0.5}));
    p.pkg->composition->nodes[row]->kind.AsFlexContainer()->width = et::constant({10});
    for (int k = 0; k < 3; ++k) items.push_back(p.path(row, et::unit_square()));
    auto x = std::make_unique<S::LayoutPoseT>();
    x->node = row;
    x->interval = span;
    x->rate = kLinear;
    x->provenance = et::at_line(60);
    auto set = std::make_unique<S::LayoutSetT>();
    set->node = row;
    S::FlexContainerT g;
    g.gap = et::constant({1});
    set->state.Set(std::move(g));
    set->fields.push_back(palladion::daemon::jobs::layout_poses::field(S::FlexContainer::VT_GAP));
    x->sets.push_back(std::move(set));
    p.pkg->composition->layout_poses.push_back(std::move(x));
    label = square(p, 0.2, {0, 0}, group);
    avoid(p, label, {{1, 0}, {1, 1.4}}, {items[2]});
  }
};

TEST(ViewGroupLayout, AContainerAndAvoidanceBakeTheSameRowsUnderEveryCamera) {
  std::optional<std::string> want;
  for (const ViewCamera& c : view_cameras()) {
    SCOPED_TRACE(c.name);
    ViewRow s(c);
    ir::Diagnostics d;
    auto x = run(s.p, d);
    ASSERT_TRUE(x) << et::messages(d);
    EXPECT_TRUE(d.items().empty()) << et::messages(d);
    expect_origins(*x, s.label, {{0, {1, 1.4}}});
    ASSERT_EQ(x->travels(s.items[1]).size(), 1u);
    ASSERT_EQ(x->travels(s.items[2]).size(), 1u);
    EXPECT_EQ(x->travels(s.items[2])[0]->to()->x(), 2);
    const std::string got = rows_of(*x);
    if (!want) want = got;
    EXPECT_EQ(got, *want) << "the baked rows differ from the first camera's";
  }
}

// The avoidance pass alone, on a build no validation stage has read (solved and resolved).
bool stage_only(et::Package& p, ir::Diagnostics& d) {
  const std::vector<std::uint8_t> wire = p.wire();
  auto build = ir::PackageBuild::from_wire(wire, d);
  if (!build || !ir::solve_stage(*build, d) || !ir::resolve_stage(*build, d)) {
    ADD_FAILURE() << et::messages(d);
    return false;
  }
  return jl::layout_avoid(*build, d, true);
}

// The stage's own copy of the cross-group refusals (validation's check_view_group refuses the same
// first), each on a build no validation stage has read, and each remedy as worded building:
// an obstacle on the other side of the group, an obstacle that holds it, an avoider that holds it.
TEST(ViewGroupLayout, TheStageRefusesAcrossTheGroupWithoutValidation) {
  struct Scene {
    et::Package p;
    std::uint32_t g = 0, inside = 0, outside = 0, label = 0;
    Scene() {
      g = p.group();
      p.pkg->composition->view_group = g;
      p.t().root = p.frames(10);
      inside = square(p, 0.3, {0, 0}, g);
      outside = square(p, 0.3, {-3, 0}, 0);
      label = square(p, 0.2, {0, 0}, 0);
    }
  };
  const auto refused = [](et::Package& p, const char* part) {
    ir::Diagnostics d;
    EXPECT_FALSE(stage_only(p, d));
    const auto said = messages_of(d, "LAYOUT_UNSUPPORTED");
    ASSERT_EQ(said.size(), 1u) << et::messages(d);
    EXPECT_TRUE(has(said[0], part)) << said[0];
  };
  const auto builds = [](et::Package& p) {
    ir::Diagnostics d;
    EXPECT_TRUE(stage_only(p, d)) << et::messages(d);
  };
  {  // an obstacle under the group for a node outside it; remedy: both under the group
    Scene s;
    avoid(s.p, s.label, {{3, 0}}, {s.inside});
    refused(s.p, "lies under the camera's view group");
    refused(s.p, "put both under the group, or both outside it");
    s.p.pkg->composition->nodes[s.label]->parent = std::int32_t(s.g);
    builds(s.p);
  }
  {  // an obstacle that holds the group; remedy: an obstacle on the node's side (both outside)
    Scene s;
    avoid(s.p, s.label, {{3, 0}}, {s.g});
    refused(s.p, "holds the camera's view group");
    s.p.pkg->composition->nodes[s.label]->avoid->obstacles = {s.outside};
    builds(s.p);
  }
  {  // an avoider that holds the group; remedy: a node that does not hold the group states avoid
    Scene s;
    avoid(s.p, 0, {{0, 0}}, {});
    s.p.pkg->composition->nodes[0]->avoid->obstacles = {};
    ir::Diagnostics d;
    EXPECT_FALSE(stage_only(s.p, d));
    EXPECT_TRUE(has(et::messages(d), "states avoid and holds the camera's view group")) << et::messages(d);
    EXPECT_TRUE(has(et::messages(d), "let a node that does not hold the group state avoid")) << et::messages(d);
    s.p.pkg->composition->nodes[0]->avoid.reset();
    avoid(s.p, s.label, {{3, 0}}, {s.outside});
    builds(s.p);
  }
}

// The layout stage alone, on a build no validation stage has read (solved and resolved).
bool layout_only(et::Package& p, ir::Diagnostics& d) {
  const std::vector<std::uint8_t> wire = p.wire();
  auto build = ir::PackageBuild::from_wire(wire, d);
  if (!build || !ir::solve_stage(*build, d) || !ir::resolve_stage(*build, d)) {
    ADD_FAILURE() << et::messages(d);
    return false;
  }
  return jobs::layout_stage(*build, d);
}

// An in-flow item of a container that holds the camera's view group would be measured through the
// camera (layout_items.cpp Items::measure), so its baked box would follow it: the stage refuses it
// by name (validation refuses it first once V1's rule lands), whether the item is in the flow from
// the start or a pose sets it there, and with the group directly under the item or two levels below
// it; each remedy as worded builds. "In the flow" is main's reading: a child of a flex or grid
// container whose LayoutItem is absent or in_flow; an out-of-flow holder is never measured, and a
// LayoutItem on a node under no container is not read.
TEST(ViewGroupLayout, AnItemThatHoldsTheViewGroupIsRefusedWithoutValidation) {
  enum class Remedy { None, GroupOut, OutOfFlow };
  const auto scene = [](et::Package& p, Remedy remedy, bool by_pose, bool deep = false) {
    const std::uint32_t before = p.frames(10), span = p.frames(10);
    p.t().root = p.seq({before, span});
    const std::uint32_t row = jt::flex(p, 0, et::constant({0.5}));
    p.pkg->composition->nodes[row]->key = "row";
    p.path(row, et::unit_square());
    const std::uint32_t holder = p.group(row);
    p.pkg->composition->nodes[holder]->key = "holder";
    square(p, 0.5, {0, 0}, holder);
    const std::uint32_t g = p.group(deep ? p.group(holder) : holder);
    p.pkg->composition->nodes[g]->key = "view";
    p.pkg->composition->view_group = g;
    p.base(g, P::Scale, et::constant({3, 3, 1}));
    sdk_stroke(p, g);
    square(p, 0.5, {0, 0}, g);
    if (remedy == Remedy::GroupOut) p.pkg->composition->nodes[g]->parent = 0;
    if (remedy == Remedy::OutOfFlow || by_pose) {
      auto item = std::make_unique<S::LayoutItemT>();
      item->in_flow = false;
      p.pkg->composition->nodes[holder]->layout_item = std::move(item);
    }
    if (by_pose) {
      auto x = std::make_unique<S::LayoutPoseT>();
      x->node = row;
      x->interval = span;
      x->rate = kLinear;
      auto set = std::make_unique<S::LayoutSetT>();
      set->node = holder;
      S::LayoutItemT flow;
      flow.in_flow = true;
      set->state.Set(std::move(flow));
      set->fields.push_back(palladion::daemon::jobs::layout_poses::field(S::LayoutItem::VT_IN_FLOW));
      x->sets.push_back(std::move(set));
      p.pkg->composition->layout_poses.push_back(std::move(x));
    }
    return g;
  };
  // "A pose sets it in the flow" is a stage-only shape: V1's validator refuses that package at V1's
  // final head (a layout pose on a container that holds the view group), so it is not a supported
  // package, only the stage's copy of the refusal on a build that skips validation.
  for (const auto& [by_pose, deep] : {std::pair{false, false}, std::pair{true, false}, std::pair{false, true}}) {
    SCOPED_TRACE(std::string(by_pose ? "a pose sets it in the flow" : "in the flow from the start") +
                 (deep ? ", the group two levels below the item" : ""));
    et::Package p;
    const std::uint32_t g = scene(p, Remedy::None, by_pose, deep);
    ir::Diagnostics d;
    EXPECT_FALSE(layout_only(p, d));
    const auto said = messages_of(d, "LAYOUT_UNSUPPORTED");
    ASSERT_EQ(said.size(), 1u) << et::messages(d);
    // V1's validator's sentence, without its "Composition.view_group: " prefix.
    EXPECT_EQ(said[0], "Group[holder] (node 3), which holds the view group Group[view] (node " + std::to_string(g) +
                           "), is an in-flow item of Flex[row] (node 1): the item's box would be measured through the "
                           "camera. Take the view group out of the item, or take the item out of the flow "
                           "(LayoutItem.in_flow false, set by no layout pose)");
  }
  for (const bool deep : {false, true})
    for (const Remedy remedy : {Remedy::GroupOut, Remedy::OutOfFlow}) {
      SCOPED_TRACE(std::string(remedy == Remedy::GroupOut ? "the view group out of the item"
                                                          : "the item out of the flow (an out-of-flow holder)") +
                   (deep ? ", two levels below" : ""));
      et::Package p;
      scene(p, remedy, false, deep);
      ir::Diagnostics d;
      EXPECT_TRUE(layout_only(p, d)) << et::messages(d);
    }
  for (const bool out_of_flow : {false, true}) {  // the view group itself as an item of the row
    SCOPED_TRACE(out_of_flow ? "the view group out of the flow" : "the view group in the flow");
    et::Package p;
    p.t().root = p.frames(10);
    const std::uint32_t row = jt::flex(p, 0, et::constant({0.5}));
    p.pkg->composition->nodes[row]->key = "row";
    p.path(row, et::unit_square());
    const std::uint32_t g = p.group(row);
    p.pkg->composition->nodes[g]->key = "view";
    p.pkg->composition->view_group = g;
    p.base(g, P::Scale, et::constant({3, 3, 1}));
    square(p, 0.5, {0, 0}, g);
    if (out_of_flow) {
      auto item = std::make_unique<S::LayoutItemT>();
      item->in_flow = false;
      p.pkg->composition->nodes[g]->layout_item = std::move(item);
    }
    ir::Diagnostics d;
    const bool built = layout_only(p, d);
    if (out_of_flow) {
      EXPECT_TRUE(built) << et::messages(d);
      continue;
    }
    EXPECT_FALSE(built);
    const auto said = messages_of(d, "LAYOUT_UNSUPPORTED");
    ASSERT_EQ(said.size(), 1u) << et::messages(d);
    EXPECT_EQ(said[0], "Group[view] (node 3), the view group, is an in-flow item of Flex[row] (node 1): the item's "
                       "box would be measured through the camera. Take the item out of the flow (LayoutItem.in_flow "
                       "false, set by no layout pose)");
  }
  {  // a LayoutItem in the flow on a holder under no container is not read: no item, nothing measured
    et::Package p;
    p.t().root = p.frames(10);
    const std::uint32_t row = jt::flex(p, 0, et::constant({0.5}));
    p.path(row, et::unit_square());
    const std::uint32_t holder = p.group(0);
    auto item = std::make_unique<S::LayoutItemT>();
    item->in_flow = true;
    p.pkg->composition->nodes[holder]->layout_item = std::move(item);
    const std::uint32_t g = p.group(holder);
    p.pkg->composition->view_group = g;
    p.base(g, P::Scale, et::constant({3, 3, 1}));
    square(p, 0.5, {0, 0}, g);
    ir::Diagnostics d;
    EXPECT_TRUE(layout_only(p, d)) << et::messages(d);
  }
}

// ------------------------------------------------------------------ the camera's reads (C3 AD4)

// A read framed on `frame` (Read.frame): a World read's transform below the frame, a box read's
// box in the frame's coordinates.
ev::E framed(et::Package& s, std::uint32_t node, S::ReadChannel channel, std::uint32_t component, std::uint32_t frame,
             bool captured = false) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = channel;
  r->property = P::Translation;
  r->component = component;
  r->frame = frame;
  r->captured = captured;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}

// A camera that follows the label: the group's Translation reads the label's place framed on the
// group, negated, a pan that keeps the label centred. What avoidance measures lies below the group,
// whose own transform places none of it, so the follow changes nothing avoidance reads: the rows are
// the same scene's without it. (What an obstacle reads stops at the group; it does not follow the
// group's Translation back to the label on trial.)
TEST(ViewGroupLayout, ACameraThatFollowsTheLabelBakesTheSameRows) {
  const ViewCamera still{"a zoom of 2", true, [](et::Package& p, std::uint32_t g, std::uint32_t, std::uint32_t) {
                           p.base(g, P::Scale, et::constant({2, 2, 1}));
                           sdk_stroke(p, g);
                         }};
  ViewLayout plain(still);
  ir::Diagnostics d0;
  auto x0 = run(plain.p, d0);
  ASSERT_TRUE(x0) << et::messages(d0);
  ViewLayout follow(still);
  const ev::E x = framed(follow.p, follow.label, S::ReadChannel::World, 12, follow.group);
  const ev::E y = framed(follow.p, follow.label, S::ReadChannel::World, 13, follow.group);
  follow.p.base(follow.group, P::Translation, et::expr({(x * -2.0).id, (y * -2.0).id, follow.p.b.constant(0.0).id}));
  ir::Diagnostics d;
  auto x1 = run(follow.p, d);
  ASSERT_TRUE(x1) << et::messages(d);
  EXPECT_EQ(rows_of(*x1), rows_of(*x0));
}

// A layout sink whose closure leaves the view group (under it) or reads the group or a node that
// holds it (outside it), inherited Visible and Opacity apart, is refused by name
// (LAYOUT_UNSUPPORTED; layout_avoid.h SinkReach): a measured item, an avoider, a named obstacle, on
// either side of the group. Each remedy, as worded, builds.
struct Camera {
  et::Package p;
  std::uint32_t g = 0;
  Camera() {
    p.t().root = p.frames(10);
    g = p.group();
    p.pkg->composition->nodes[g]->key = "view";
    p.pkg->composition->view_group = g;
    p.base(g, P::Scale, et::constant({2, 2, 1}));
    sdk_stroke(p, g);
  }
  std::uint32_t keyed(std::uint32_t n, const char* key) {
    p.pkg->composition->nodes[n]->key = key;
    return n;
  }
  // A stroked square whose StrokeWidth follows the group's StrokeScale.
  std::uint32_t stroke_follows(std::uint32_t parent, const char* key, XY at = {0, 0}) {
    const std::uint32_t n = keyed(square(p, 0.3, at, parent), key);
    p.base(n, P::StrokeWidth, et::expr({(read(p, g, S::ReadChannel::Property, 0, P::StrokeScale) * 0.02).id}));
    return n;
  }
  // A square whose Scale follows the group's Scale.
  std::uint32_t scale_follows(std::uint32_t parent, const char* key, XY at = {0, 0}) {
    const std::uint32_t n = keyed(p.path(parent, et::unit_square()), key);
    const ev::E k = read(p, g, S::ReadChannel::Property, 0, P::Scale) * 0.15;
    p.base(n, P::Scale, et::expr({k.id, k.id, p.b.constant(1.0).id}));
    if (at != XY{0, 0}) p.base(n, P::Translation, et::constant({at[0], at[1], 0}));
    return n;
  }
};

std::string refusal(et::Package& p) {
  ir::Diagnostics d;
  EXPECT_FALSE(run(p, d));
  print(d);
  const auto said = messages_of(d, "LAYOUT_UNSUPPORTED");
  EXPECT_EQ(said.size(), 1u) << et::messages(d);
  return said.empty() ? et::messages(d) : said[0];
}
void builds(et::Package& p) {
  ir::Diagnostics d;
  EXPECT_TRUE(run(p, d)) << et::messages(d);
}

TEST(ViewGroupLayout, AnObstacleWhoseStrokeReadsTheCameraIsRefused) {
  Camera c;
  const std::uint32_t o = c.stroke_follows(c.g, "o");
  const std::uint32_t other = c.keyed(square(c.p, 0.3, {0, -3}, c.g), "other");
  const std::uint32_t label = c.keyed(square(c.p, 0.2, {0, 0}, c.g), "label");
  avoid(c.p, label, {{0, 0}, {0, 2}}, {o, other});
  const std::string m = refusal(c.p);
  EXPECT_EQ(m, "Path[label] (node 4, scene.py:14): its obstacle Path[o] (node 2, scene.py:12)'s footprint reads the "
               "stroke_scale of Group[view] (node 1, scene.py:11), the camera's view group, through "
               "Path[o] (node 2, scene.py:12) -> Group[view] (node 1, scene.py:11), so the choice could follow the "
               "camera. The camera's zoom already reaches every stroke below the group through the inherited "
               "stroke_scale. Drop Path[o] (node 2, scene.py:12) from its obstacles");
  c.p.pkg->composition->nodes[label]->avoid->obstacles = {other};  // the remedy as worded
  builds(c.p);
}

TEST(ViewGroupLayout, AnItemWhoseStrokeReadsTheCameraIsRefused) {
  Camera c;
  const std::uint32_t row = c.keyed(jt::flex(c.p, c.g, et::constant({0.5})), "row");
  const std::uint32_t item = c.stroke_follows(row, "item");
  c.keyed(square(c.p, 0.3, {0, 0}, row), "plain");
  const std::string m = refusal(c.p);
  EXPECT_EQ(m, "Path[item] (node 3, scene.py:13), an in-flow item of Flex[row] (node 2, scene.py:12): its measured "
               "box reads the stroke_scale of Group[view] (node 1, scene.py:11), the camera's view "
               "group, through Path[item] (node 3, scene.py:13) -> Group[view] (node 1, scene.py:11), so its baked box "
               "could follow the camera. The camera's zoom already reaches every stroke below the group through the "
               "inherited stroke_scale. Take the item out of the flow (LayoutItem.in_flow false, set by no layout "
               "pose)");
  auto out = std::make_unique<S::LayoutItemT>();
  out->in_flow = false;
  c.p.pkg->composition->nodes[item]->layout_item = std::move(out);
  builds(c.p);
}

TEST(ViewGroupLayout, AnAvoiderWhoseBoxReadsTheCamerasScaleIsRefused) {
  Camera c;
  const std::uint32_t o = c.keyed(square(c.p, 0.3, {0, 0}, c.g), "o");
  const std::uint32_t label = c.scale_follows(c.g, "label");
  avoid(c.p, label, {{0, 0}, {0, 2}}, {o});
  const std::string m = refusal(c.p);
  EXPECT_EQ(m, "Path[label] (node 3, scene.py:13): its box reads the scale of Group[view] (node 1, scene.py:11), the "
               "camera's view group, through Path[label] (node 3, scene.py:13) -> Group[view] (node 1, "
               "scene.py:11), so its choice could follow the camera. Drop its avoid and the re-choice poses on it");
  c.p.pkg->composition->nodes[label]->avoid.reset();
  builds(c.p);
}

// The rule holds on the other side of the group too: a node outside it whose measured geometry
// reads the camera's Scale, as an item, as an avoider and as an obstacle.
TEST(ViewGroupLayout, ASinkOutsideTheGroupThatReadsTheCameraIsRefused) {
  {  // an item
    Camera c;
    const std::uint32_t row = c.keyed(jt::flex(c.p, 0, et::constant({0.5})), "row");
    const std::uint32_t item = c.scale_follows(row, "item");
    c.keyed(square(c.p, 0.3, {0, 0}, row), "plain");
    const std::string m = refusal(c.p);
    EXPECT_TRUE(has(m, "Path[item] (node 3, scene.py:13), an in-flow item of Flex[row] (node 2, scene.py:12): its "
                       "measured box reads the scale of Group[view] (node 1, scene.py:11), the camera's "
                       "view group"))
        << m;
    EXPECT_TRUE(has(m, ". Take the item out of the flow")) << m;
    EXPECT_FALSE(has(m, "stroke_scale")) << m;  // the stroke fact is for what lies below the group
    auto out = std::make_unique<S::LayoutItemT>();
    out->in_flow = false;
    c.p.pkg->composition->nodes[item]->layout_item = std::move(out);
    builds(c.p);
  }
  {  // an avoider
    Camera c;
    const std::uint32_t o = c.keyed(square(c.p, 0.3, {0, 0}, 0), "o");
    const std::uint32_t label = c.scale_follows(0, "label");
    avoid(c.p, label, {{0, 0}, {0, 2}}, {o});
    const std::string m = refusal(c.p);
    EXPECT_TRUE(has(m, "Path[label] (node 3, scene.py:13): its box reads the scale of Group[view] (node 1")) << m;
    EXPECT_TRUE(has(m, "Drop its avoid and the re-choice poses on it")) << m;
    c.p.pkg->composition->nodes[label]->avoid.reset();
    builds(c.p);
  }
  {  // an obstacle
    Camera c;
    const std::uint32_t o = c.scale_follows(0, "o");
    const std::uint32_t other = c.keyed(square(c.p, 0.3, {0, -3}, 0), "other");
    const std::uint32_t label = c.keyed(square(c.p, 0.2, {0, 0}, 0), "label");
    avoid(c.p, label, {{0, 0}, {0, 2}}, {o, other});
    const std::string m = refusal(c.p);
    EXPECT_TRUE(has(m, "its obstacle Path[o] (node 2, scene.py:12)'s footprint reads the scale of Group[view] (node 1"))
        << m;
    EXPECT_TRUE(has(m, "Drop Path[o] (node 2, scene.py:12) from its obstacles")) << m;
    c.p.pkg->composition->nodes[label]->avoid->obstacles = {other};
    builds(c.p);
  }
}

// A node that holds the group counts when a read reaches it, never by being an ancestor: a read of
// the holder's Scale under the group is refused; a node outside the group under that holder, which
// the holder places, avoids.
TEST(ViewGroupLayout, AHolderCountsOnlyWhenAReadReachesIt) {
  const auto scene = [](et::Package& p, bool reads_holder) {
    p.t().root = p.frames(10);
    const std::uint32_t h = p.group();
    p.pkg->composition->nodes[h]->key = "holder";
    p.base(h, P::Scale, et::constant({1, 1, 1}));
    const std::uint32_t g = p.group(h);
    p.pkg->composition->nodes[g]->key = "view";
    p.pkg->composition->view_group = g;
    sdk_stroke(p, g);
    const std::uint32_t o = square(p, 0.3, {0, 0}, g);
    p.pkg->composition->nodes[o]->key = "o";
    const std::uint32_t label = p.path(g, et::unit_square());
    p.pkg->composition->nodes[label]->key = "label";
    const ev::E k = reads_holder ? read(p, h, S::ReadChannel::Property, 0, P::Scale) * 0.2 : p.b.constant(0.2);
    p.base(label, P::Scale, et::expr({k.id, k.id, p.b.constant(1.0).id}));
    avoid(p, label, {{0, 0}, {0, 2}}, {o});
    // Outside the group, under the holder: placed by it, reading nothing of it.
    const std::uint32_t a = square(p, 0.3, {5, 0}, h), b = square(p, 0.2, {5, 0}, h);
    avoid(p, b, {{5, 0}, {5, 2}}, {a});
  };
  {
    et::Package p;
    scene(p, true);
    const std::string m = refusal(p);
    EXPECT_EQ(m, "Path[label] (node 4, scene.py:14): its box reads the scale of Group[holder] (node 1, scene.py:11), "
                 "which holds the camera's view group Group[view] (node 2, scene.py:12), through "
                 "Path[label] (node 4, scene.py:14) -> Group[holder] (node 1, scene.py:11), so its choice could follow "
                 "the camera. Drop its avoid and the re-choice poses on it");
  }
  et::Package p;
  scene(p, false);
  builds(p);
}

// What a sink may read: a sibling's box framed on the group, and the group's own Visible and
// Opacity, which its content inherits (the rows the same as with neither).
TEST(ViewGroupLayout, ASinkMayReadAFramedBoxAndInheritTheGroupsVisibility) {
  {
    Camera c;
    const std::uint32_t sibling = c.keyed(square(c.p, 0.3, {-2, 0}, c.g), "sibling");
    const std::uint32_t o = c.keyed(square(c.p, 0.3, {0, 0}, c.g), "o");
    const ev::E right = framed(c.p, sibling, S::ReadChannel::AnchorBox, 3, c.g);
    c.p.base(o, P::Translation, et::expr({(right + 1.0).id, c.p.b.constant(0.0).id, c.p.b.constant(0.0).id}));
    const std::uint32_t label = c.keyed(square(c.p, 0.2, {0, 0}, c.g), "label");
    avoid(c.p, label, {{-1, 0}, {0, 2}}, {o});
    ir::Diagnostics d;
    auto x = run(c.p, d);
    ASSERT_TRUE(x) << et::messages(d);
    EXPECT_TRUE(messages_of(d, "LAYOUT_UNSUPPORTED").empty()) << et::messages(d);
  }
  const ViewCamera faded{"a fading, shown group", true, [](et::Package& p, std::uint32_t g, std::uint32_t move, std::uint32_t) {
                           p.base(g, P::Visible, et::constant({1}));
                           p.tween(g, P::Opacity, move, et::constant({1}), et::constant({0.5}));
                           sdk_stroke(p, g);
                         }};
  const ViewCamera plain{"the identity", true, [](et::Package& p, std::uint32_t g, std::uint32_t, std::uint32_t) {
                           sdk_stroke(p, g);
                         }};
  ViewLayout a(faded), b(plain);
  ir::Diagnostics da, db;
  auto xa = run(a.p, da), xb = run(b.p, db);
  ASSERT_TRUE(xa) << et::messages(da);
  ASSERT_TRUE(xb) << et::messages(db);
  EXPECT_EQ(rows_of(*xa), rows_of(*xb));
}

// A named gap (C3's ruling): an unbaked Spring on the camera's transform still refuses avoidance
// where an obstacle's clip captures a framed read, or where a constant trim is masked. The scene
// evaluator's mask (scene.cpp, per node) covers every node below a node that reaches an unbaked
// Spring, so the obstacle's capture and its trimmed points, though they take nothing above the
// group, are refused while the Spring is unbaked. Pinned here as the refusal it gives today, beside
// the same scenes with a still camera, which build.
TEST(ViewGroupLayout, AnUnbakedSpringOnTheCameraStillRefusesACaptureOrATrimBelowIt) {
  enum class Kind { Capture, Trim };
  const auto scene = [](et::Package& p, Kind kind, bool spring) {
    const std::uint32_t span = p.frames(20);
    p.t().root = span;
    const std::uint32_t g = p.group();
    p.pkg->composition->nodes[g]->key = "view";
    p.pkg->composition->view_group = g;
    sdk_stroke(p, g);
    if (spring) p.spring(g, P::Translation, span, et::constant({3, 0, 0}), 100, 10);
    const std::uint32_t sibling = square(p, 0.3, {-2, 0}, g);
    const std::uint32_t o = p.path(g, et::unit_square());
    p.pkg->composition->nodes[o]->key = "o";
    p.base(o, P::Scale, et::constant({0.3, 0.3, 1}));
    if (kind == Kind::Capture) {
      const ev::E x = framed(p, sibling, S::ReadChannel::World, 12, g, true);
      progress(p, o, P::Translation, span, {x + 2.0, p.b.constant(0.0), p.b.constant(0.0)});
    } else {  // the obstacle sits right of its trimmed sibling's box, framed on the group
      p.base(sibling, P::TrimEnd, et::constant({0.5}));
      const ev::E right = framed(p, sibling, S::ReadChannel::AnchorBox, 3, g);
      p.base(o, P::Translation, et::expr({(right + 1.0).id, p.b.constant(0.0).id, p.b.constant(0.0).id}));
    }
    const std::uint32_t label = square(p, 0.2, {0, 0}, g);
    avoid(p, label, {{0, 0}, {0, 2}}, {o});
  };
  for (const Kind kind : {Kind::Capture, Kind::Trim}) {
    SCOPED_TRACE(kind == Kind::Capture ? "an obstacle's clip captures a read framed on the group"
                                       : "an obstacle's constant trim");
    {
      et::Package p;
      scene(p, kind, false);
      builds(p);
    }
    et::Package p;
    scene(p, kind, true);
    ir::Diagnostics d;
    EXPECT_FALSE(run(p, d));
    const auto said = messages_of(d, "BAKE_INPUT_UNAVAILABLE");
    ASSERT_FALSE(said.empty()) << et::messages(d);
    EXPECT_TRUE(has(said[0], "Group[view] (node 1).translation follows a Spring")) << said[0];
  }
}

// ------------------------------------------------------------------ the sink's closure (C3's cut)

// A package whose expressions read nothing (Composition.reads empty, as the SDK emits a layout
// width of 1 + time) has nothing a sink could follow to the camera: a flex row under the group
// whose item's width is such an expression builds.
TEST(ViewGroupLayout, AnItemWhoseWidthReadsNothingBuildsUnderTheGroup) {
  et::Package p;
  p.t().root = p.frames(10);
  const std::uint32_t g = p.group();
  p.pkg->composition->nodes[g]->key = "view";
  p.pkg->composition->view_group = g;
  const std::uint32_t row = jt::flex(p, g, et::constant({0.5}));
  const std::uint32_t leaf = square(p, 0.3, {0, 0}, row);
  square(p, 0.3, {0, 0}, row);
  auto item = std::make_unique<S::LayoutItemT>();
  item->width = et::expr({(p.b.time() + 1.0).id});
  p.pkg->composition->nodes[leaf]->layout_item = std::move(item);
  ASSERT_TRUE(p.pkg->composition->reads.empty());
  builds(p);
}

// An obstacle under the group may read a sibling under it: a Tracker's Value.
TEST(ViewGroupLayout, AnObstacleThatReadsATrackerUnderTheGroupBuilds) {
  Camera c;
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  const std::uint32_t t = c.keyed(c.p.add(std::move(k), c.g, "Tracker"), "t");
  c.p.base(t, P::Value, et::constant({2, 0}));
  const std::uint32_t o = c.keyed(square(c.p, 0.3, {0, 0}, c.g), "o");
  const ev::E v = read(c.p, t, S::ReadChannel::Property, 0, P::Value);
  c.p.base(o, P::Translation, et::expr({v.id, c.p.b.constant(0.0).id, c.p.b.constant(0.0).id}));
  const std::uint32_t label = c.keyed(square(c.p, 0.2, {0, 0}, c.g), "label");
  avoid(c.p, label, {{0, 0}, {0, 2}}, {o});
  builds(c.p);
}

// A holder H of the group and of a node X beside it: an obstacle under the group that reads X's
// world translation reads what lies outside the group (whose place H, holding the camera, gives),
// so it leaves the group and is refused by construction; the remedy as worded builds.
TEST(ViewGroupLayout, AnObstacleThatReadsANodeBesideTheGroupIsRefused) {
  et::Package p;
  p.t().root = p.frames(10);
  const std::uint32_t h = p.group();
  p.pkg->composition->nodes[h]->key = "holder";
  const std::uint32_t g = p.group(h);
  p.pkg->composition->nodes[g]->key = "view";
  p.pkg->composition->view_group = g;
  const std::uint32_t x = square(p, 0.3, {4, 0}, h);
  p.pkg->composition->nodes[x]->key = "x";
  const std::uint32_t o = square(p, 0.3, {0, 0}, g);
  p.pkg->composition->nodes[o]->key = "o";
  const ev::E wx = read(p, x, S::ReadChannel::World, 12);
  p.base(o, P::Translation, et::expr({(wx + -4.0).id, p.b.constant(0.0).id, p.b.constant(0.0).id}));
  const std::uint32_t other = square(p, 0.3, {0, -3}, g);
  const std::uint32_t label = square(p, 0.2, {0, 0}, g);
  p.pkg->composition->nodes[label]->key = "label";
  avoid(p, label, {{0, 0}, {0, 2}}, {o, other});
  ir::Diagnostics d;
  EXPECT_FALSE(layout_only(p, d));
  print(d);
  const auto said = messages_of(d, "LAYOUT_UNSUPPORTED");
  ASSERT_EQ(said.size(), 1u) << et::messages(d);
  EXPECT_EQ(said[0], "Path[label] (node 6, scene.py:16): its obstacle Path[o] (node 4, scene.py:14)'s footprint reads "
                     "the transform of Path[x] (node 3, scene.py:13), which lies outside the camera's view group "
                     "Group[view] (node 2, scene.py:12), through Path[o] (node 4, scene.py:14) -> Path[x] (node 3, "
                     "scene.py:13), so the choice could follow the camera. Drop Path[o] (node 4, scene.py:14) from its "
                     "obstacles");
  p.pkg->composition->nodes[label]->avoid->obstacles = {other};
  ir::Diagnostics ok;
  EXPECT_TRUE(layout_only(p, ok)) << et::messages(ok);
}

// A nested container in its outer row's flow is measured by its own inputs; its children keep their
// own flow states. A camera-reading path in the inner row is refused as the inner row's item, once,
// and taking it out of the flow (the remedy as worded) builds.
TEST(ViewGroupLayout, ACameraReadingItemOfANestedRowIsRefusedAsItsItem) {
  Camera c;
  const std::uint32_t outer = c.keyed(jt::flex(c.p, c.g, et::constant({0.5})), "outer");
  c.keyed(square(c.p, 0.3, {0, 0}, outer), "a");
  const std::uint32_t inner = c.keyed(jt::flex(c.p, outer, et::constant({0.5})), "inner");
  c.keyed(square(c.p, 0.3, {0, 0}, inner), "b");
  const std::uint32_t path = c.stroke_follows(inner, "path");
  const std::string m = refusal(c.p);
  EXPECT_TRUE(has(m, "Path[path] (node " + std::to_string(path) + ", scene.py:" )) << m;
  EXPECT_TRUE(has(m, ", an in-flow item of Flex[inner] (node " + std::to_string(inner))) << m;
  EXPECT_TRUE(has(m, "Take the item out of the flow (LayoutItem.in_flow false, set by no layout pose)")) << m;
  auto out = std::make_unique<S::LayoutItemT>();
  out->in_flow = false;
  c.p.pkg->composition->nodes[path]->layout_item = std::move(out);
  builds(c.p);
}

// A read whose target is the group is refused whatever its frame: here its world transform framed
// on the group itself (the identity).
TEST(ViewGroupLayout, AReadOfTheGroupFramedOnItselfIsRefused) {
  Camera c;
  const std::uint32_t o = c.keyed(square(c.p, 0.3, {0, 0}, c.g), "o");
  const ev::E tx = framed(c.p, c.g, S::ReadChannel::World, 12, c.g);
  c.p.base(o, P::Translation, et::expr({tx.id, c.p.b.constant(0.0).id, c.p.b.constant(0.0).id}));
  const std::uint32_t other = c.keyed(square(c.p, 0.3, {0, -3}, c.g), "other");
  const std::uint32_t label = c.keyed(square(c.p, 0.2, {0, 0}, c.g), "label");
  avoid(c.p, label, {{0, 0}, {0, 2}}, {o, other});
  const std::string m = refusal(c.p);
  EXPECT_TRUE(has(m, "its obstacle Path[o] (node 2, scene.py:12)'s footprint reads the transform of Group[view] (node 1, "
                     "scene.py:11), the camera's view group"))
      << m;
  EXPECT_TRUE(has(m, "Drop Path[o] (node 2, scene.py:12) from its obstacles")) << m;
  c.p.pkg->composition->nodes[label]->avoid->obstacles = {other};
  builds(c.p);
}

// An avoider whose box reads the camera, with a re-choice pose on it: the remedy is one instruction
// naming both parts (dropping the avoid alone would leave a pose on a node that does not avoid), and
// applied as worded the scene builds.
TEST(ViewGroupLayout, AnAvoiderRefusedForTheCameraDropsItsAvoidAndItsReChoices) {
  Camera c;
  const std::uint32_t span = c.p.frames(10);
  c.p.t().root = c.p.seq({c.p.t().root, span});
  const std::uint32_t o = c.keyed(square(c.p, 0.3, {0, 0}, c.g), "o");
  const std::uint32_t label = c.scale_follows(c.g, "label");
  avoid(c.p, label, {{0, 0}, {0, 2}}, {o});
  rechoice(c.p, label, span);
  const std::string m = refusal(c.p);
  EXPECT_TRUE(has(m, ", so its choice could follow the camera. Drop its avoid and the re-choice poses on it")) << m;
  c.p.pkg->composition->nodes[label]->avoid.reset();
  auto& poses = c.p.pkg->composition->layout_poses;
  std::erase_if(poses, [&](const auto& x) { return x->node == label; });
  builds(c.p);
}

// An avoider that is a function curve under the group is refused (LAYOUT_UNSUPPORTED). Pinned as it
// is today: the pass measures an avoider's extent as an item's (Items::measure) before the range
// evaluator is asked for its box, so the refusal is the item measure's, whose remedy speaks of a
// container, not range.cpp's kCurveBox ("a function curve (ParametricCurve) is realized at a
// tolerance ..."), which no curve avoider reaches. Reported to C3 rather than changed.
TEST(ViewGroupLayout, ACurveAvoiderUnderTheGroupIsRefused) {
  Camera c;
  const std::uint32_t o = c.keyed(square(c.p, 0.3, {0, 0}, c.g), "o");
  const ev::E t = c.p.b.param(0);
  const std::uint32_t curve = c.keyed(c.p.curve(c.g, t, t * t, -1, 1), "curve");
  avoid(c.p, curve, {{0, 0}, {0, 3}}, {o});
  ir::Diagnostics d;
  EXPECT_FALSE(run(c.p, d));
  print(d);
  const auto said = messages_of(d, "LAYOUT_UNSUPPORTED");
  ASSERT_EQ(said.size(), 1u) << et::messages(d);
  EXPECT_EQ(said[0], "ParametricCurve[curve] (node 3): a layout item is a Text, an Equation, a Path with path data, a Group of "
                     "those, or a flex or grid container, and this kind is not laid out yet: place it by its transform "
                     "outside the container");
}

// A container's own layout values are a sink whether or not it is an item: a root flex row under the
// group whose gap reads the group's scale would lay its items out by the camera, so it is refused by
// name, with the container's remedy; applied as worded (its gap a value that reads no camera), the
// scene builds. On a build no validation has read: validation refuses any read in a layout length
// today (SCHEMA_MEMBER_UNIMPLEMENTED, "a bake does not evaluate yet"), so this is the stage's rule
// for when it does.
TEST(ViewGroupLayout, AContainerWhoseGapReadsTheCameraIsRefused) {
  Camera c;
  const std::uint32_t row = c.keyed(jt::flex(c.p, c.g, et::constant({0.5})), "row");
  c.p.pkg->composition->nodes[row]->kind.AsFlexContainer()->gap =
      et::expr({(read(c.p, c.g, S::ReadChannel::Property, 0, P::Scale) * 0.1).id});
  c.keyed(square(c.p, 0.3, {0, 0}, row), "a");
  c.keyed(square(c.p, 0.3, {0, 0}, row), "b");
  ir::Diagnostics d;
  EXPECT_FALSE(layout_only(c.p, d));
  const auto said = messages_of(d, "LAYOUT_UNSUPPORTED");
  ASSERT_EQ(said.size(), 1u) << et::messages(d);
  const std::string& m = said[0];
  EXPECT_EQ(m, "Flex[row] (node 2, scene.py:12): its layout lengths read the scale of Group[view] (node 1, "
               "scene.py:11), the camera's view group, so the boxes it lays out could follow the camera: write the "
               "container's gaps, padding, width and height, its item's basis, width and height, and its layout "
               "poses' rate and sets without reading another node");
  c.p.pkg->composition->nodes[row]->kind.AsFlexContainer()->gap = et::constant({0.5});
  ir::Diagnostics ok;
  EXPECT_TRUE(layout_only(c.p, ok)) << et::messages(ok);
}

// Beside the stage's camera rule, what validation already says of the same container with no view
// group (validate.cpp's baked sink): a gap that reads another node is refused before layout
// (SCHEMA_MEMBER_UNIMPLEMENTED, until a bake evaluates reads, C3 V1 M4); one that
// reads only time is laid out (LayoutStage.TimeVaryingGapGivesAPosePerChange).
TEST(ViewGroupLayout, WithoutAViewGroupAGapThatReadsANodeIsRefusedByValidation) {
  et::Package p;
  p.t().root = p.frames(10);
  const std::uint32_t other = square(p, 0.3, {3, 0}, 0);
  const std::uint32_t row = jt::flex(p, 0, et::constant({0.5}));
  p.pkg->composition->nodes[row]->kind.AsFlexContainer()->gap =
      et::expr({(read(p, other, S::ReadChannel::Property, 0, P::Scale) * 0.1).id});
  square(p, 0.3, {0, 0}, row);
  square(p, 0.3, {0, 0}, row);
  ir::Diagnostics d;
  EXPECT_FALSE(run(p, d));
  const auto said = messages_of(d, "SCHEMA_MEMBER_UNIMPLEMENTED");
  ASSERT_EQ(said.size(), 1u) << et::messages(d);
  EXPECT_EQ(said[0], "FlexContainer.gap is baked at build, and its value (composition.nodes[2].kind<FlexContainer>.gap"
                     "<ExprRef>) reads another node, which a bake does not evaluate yet (C3 V1, M4)");
  EXPECT_TRUE(messages_of(d, "LAYOUT_UNSUPPORTED").empty()) << et::messages(d);
}

// A plain item's own layout lengths are in its closure: a path in a row under the group whose
// LayoutItem width reads the group's scale is refused as the item, with the item's remedy, which
// applied as worded builds. Stage-only, as validation refuses any read in a layout length today.
TEST(ViewGroupLayout, AnItemWhoseOwnWidthReadsTheCameraIsRefused) {
  Camera c;
  const std::uint32_t row = c.keyed(jt::flex(c.p, c.g, et::constant({0.5})), "row");
  const std::uint32_t item = c.keyed(square(c.p, 0.3, {0, 0}, row), "item");
  c.keyed(square(c.p, 0.3, {0, 0}, row), "plain");
  auto li = std::make_unique<S::LayoutItemT>();
  li->width = et::expr({(read(c.p, c.g, S::ReadChannel::Property, 0, P::Scale) * 0.5).id});
  c.p.pkg->composition->nodes[item]->layout_item = std::move(li);
  ir::Diagnostics d;
  EXPECT_FALSE(layout_only(c.p, d));
  const auto said = messages_of(d, "LAYOUT_UNSUPPORTED");
  ASSERT_EQ(said.size(), 1u) << et::messages(d);
  EXPECT_EQ(said[0], "Path[item] (node 3, scene.py:13), an in-flow item of Flex[row] (node 2, scene.py:12): its measured "
                     "box reads the scale of Group[view] (node 1, scene.py:11), the camera's view group, through "
                     "Path[item] (node 3, scene.py:13) -> Group[view] (node 1, scene.py:11), so its baked box could "
                     "follow the camera. Take the item out of the flow (LayoutItem.in_flow false, set by no layout "
                     "pose)");
  c.p.pkg->composition->nodes[item]->layout_item->in_flow = false;  // the remedy as worded
  ir::Diagnostics ok;
  EXPECT_TRUE(layout_only(c.p, ok)) << et::messages(ok);
}

// The Visible and Opacity a sink under the group inherits from the group and its ancestors are held
// to the closure's rule: a group whose Visible reads its own Translation (the camera's pan shows or
// hides every obstacle under it) is refused by name, and the remedy as worded builds; a constant
// Visible, or one reading a tracker under the group, builds.
TEST(ViewGroupLayout, AnInheritedVisibleThatReadsTheCameraIsRefused) {
  enum class Shown { Pan, Constant, Tracker };
  const auto scene = [](Camera& c, Shown shown) {
    c.p.base(c.g, P::Translation, et::constant({0, 0, 0}));
    if (shown == Shown::Pan) {
      c.p.base(c.g, P::Visible, et::expr({read(c.p, c.g, S::ReadChannel::Property, 0, P::Translation).id}));
    } else if (shown == Shown::Constant) {
      c.p.base(c.g, P::Visible, et::constant({1}));
    } else {
      S::NodeKindUnion k;
      k.Set(S::TrackerT{});
      const std::uint32_t t = c.keyed(c.p.add(std::move(k), c.g, "Tracker"), "t");
      c.p.base(t, P::Value, et::constant({1, 0}));
      c.p.base(c.g, P::Visible, et::expr({read(c.p, t, S::ReadChannel::Property, 0, P::Value).id}));
    }
    const std::uint32_t o = c.keyed(square(c.p, 0.3, {0, 0}, c.g), "o");
    filled(c.p, o);
    const std::uint32_t label = c.keyed(square(c.p, 0.2, {0, 0}, c.g), "label");
    avoid(c.p, label, {{0, 0}, {0, 2}}, {o});
    return label;
  };
  {
    Camera c;
    const std::uint32_t label = scene(c, Shown::Pan);
    const std::string m = refusal(c.p);
    EXPECT_TRUE(has(m, "Path[label] (node 3, scene.py:13): its box reads the visible or opacity it inherits from Group[view] "
                       "(node 1, scene.py:11), which reads the translation of Group[view] (node 1, scene.py:11), the "
                       "camera's view group"))
        << m;
    EXPECT_TRUE(has(m, ", so its choice could follow the camera. Drop its avoid and the re-choice poses on it")) << m;
    c.p.pkg->composition->nodes[label]->avoid.reset();
    builds(c.p);
  }
  for (const Shown shown : {Shown::Constant, Shown::Tracker}) {
    SCOPED_TRACE(shown == Shown::Constant ? "a constant Visible" : "a Visible reading a tracker under the group");
    Camera c;
    scene(c, shown);
    builds(c.p);
  }
}

// Outside the group, a read of a node that holds it counts even where the walk reached that node
// first as an ancestor: an obstacle beside the group under its holder, with no stroke, whose fill
// opacity reads the holder's Translation, is refused; dropping it from the obstacles builds.
TEST(ViewGroupLayout, AReadOfAHolderAlreadyReachedAsAnAncestorIsRefused) {
  et::Package p;
  p.t().root = p.frames(10);
  const std::uint32_t h = p.group();
  p.pkg->composition->nodes[h]->key = "holder";
  const std::uint32_t g = p.group(h);
  p.pkg->composition->nodes[g]->key = "view";
  p.pkg->composition->view_group = g;
  sdk_stroke(p, g);
  const std::uint32_t o = square(p, 0.3, {0, 0}, h);
  p.pkg->composition->nodes[o]->key = "o";
  p.base(o, P::StrokeWidth, et::constant({0}));
  p.base(o, P::FillOpacity, et::expr({read(p, h, S::ReadChannel::Property, 0, P::Translation).id}));
  const std::uint32_t other = square(p, 0.3, {0, -3}, h);
  p.pkg->composition->nodes[other]->key = "other";
  const std::uint32_t label = square(p, 0.2, {0, 0}, h);
  p.pkg->composition->nodes[label]->key = "label";
  avoid(p, label, {{0, 0}, {0, 2}}, {o, other});
  const std::string m = refusal(p);
  EXPECT_EQ(m, "Path[label] (node 5, scene.py:15): its obstacle Path[o] (node 3, scene.py:13)'s footprint reads the "
               "translation of Group[holder] (node 1, scene.py:11), which holds the camera's view group Group[view] "
               "(node 2, scene.py:12), through Path[o] (node 3, scene.py:13) -> Group[holder] (node 1, scene.py:11), so "
               "the choice could follow the camera. Drop Path[o] (node 3, scene.py:13) from its obstacles");
  p.pkg->composition->nodes[label]->avoid->obstacles = {other};
  builds(p);
}

// The container's remedy is one on either side of the group, the one that builds today: under the
// group a gap that reads a constant tracker beside the group is refused, and outside it a gap that
// reads the group's scale is refused, each saying "without reading another node"; a gap that reads
// nothing, the remedy as worded, builds. Stage-only, as validation refuses any read in a layout
// length today. When the layout evaluates reads (C3 V1, M4), that head widens the remedy.
TEST(ViewGroupLayout, TheContainersRemedyIsOneOnEitherSide) {
  {
    Camera c;
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    const std::uint32_t t = c.keyed(c.p.add(std::move(k), 0, "Tracker"), "t");
    c.p.base(t, P::Value, et::constant({0.5, 0}));
    const std::uint32_t row = c.keyed(jt::flex(c.p, c.g, et::constant({0.5})), "row");
    c.p.pkg->composition->nodes[row]->kind.AsFlexContainer()->gap =
        et::expr({read(c.p, t, S::ReadChannel::Property, 0, P::Value).id});
    c.keyed(square(c.p, 0.3, {0, 0}, row), "a");
    c.keyed(square(c.p, 0.3, {0, 0}, row), "b");
    ir::Diagnostics d;
    EXPECT_FALSE(layout_only(c.p, d));
    const auto said = messages_of(d, "LAYOUT_UNSUPPORTED");
    ASSERT_EQ(said.size(), 1u) << et::messages(d);
    EXPECT_EQ(said[0], "Flex[row] (node 3, scene.py:13): its layout lengths read the value of Tracker[t] (node 2, "
                       "scene.py:12), which lies outside the camera's view group Group[view] (node 1, scene.py:11), so "
                       "the boxes it lays out could follow the camera: write the container's gaps, padding, width and "
                       "height, its item's basis, width and height, and its layout poses' rate and sets without "
                       "reading another node");
    c.p.pkg->composition->nodes[row]->kind.AsFlexContainer()->gap = et::constant({0.5});  // reads nothing
    ir::Diagnostics ok;
    EXPECT_TRUE(layout_only(c.p, ok)) << et::messages(ok);
  }
  Camera c;
  const std::uint32_t row = c.keyed(jt::flex(c.p, 0, et::constant({0.5})), "row");
  c.p.pkg->composition->nodes[row]->kind.AsFlexContainer()->gap =
      et::expr({(read(c.p, c.g, S::ReadChannel::Property, 0, P::Scale) * 0.1).id});
  c.keyed(square(c.p, 0.3, {0, 0}, row), "a");
  c.keyed(square(c.p, 0.3, {0, 0}, row), "b");
  ir::Diagnostics d;
  EXPECT_FALSE(layout_only(c.p, d));
  const auto said = messages_of(d, "LAYOUT_UNSUPPORTED");
  ASSERT_EQ(said.size(), 1u) << et::messages(d);
  EXPECT_EQ(said[0], "Flex[row] (node 2, scene.py:12): its layout lengths read the scale of Group[view] (node 1, "
                     "scene.py:11), the camera's view group, so the boxes it lays out could follow the camera: write the "
                     "container's gaps, padding, width and height, its item's basis, width and height, and its layout "
                     "poses' rate and sets without reading another node");
  c.p.pkg->composition->nodes[row]->kind.AsFlexContainer()->gap = et::constant({0.5});
  ir::Diagnostics ok;
  EXPECT_TRUE(layout_only(c.p, ok)) << et::messages(ok);
}

// Under the group a gap that reads the group's own scale is refused by the camera's rule. A gap that
// reads a tracker strictly below the group passes that rule (the stage then refuses the read itself,
// LayoutReads, as it evaluates no read yet), and a gap that reads nothing, the remedy as worded,
// builds. Stage-only, as validation refuses any
// read in a layout length today.
TEST(ViewGroupLayout, AGapThatReadsTheGroupItselfIsRefused) {
  Camera c;
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  const std::uint32_t t = c.keyed(c.p.add(std::move(k), c.g, "Tracker"), "t");
  c.p.base(t, P::Value, et::constant({0.5, 0}));
  const std::uint32_t row = c.keyed(jt::flex(c.p, c.g, et::constant({0.5})), "row");
  c.p.pkg->composition->nodes[row]->kind.AsFlexContainer()->gap =
      et::expr({(read(c.p, c.g, S::ReadChannel::Property, 0, P::Scale) * 0.25).id});
  c.keyed(square(c.p, 0.3, {0, 0}, row), "a");
  c.keyed(square(c.p, 0.3, {0, 0}, row), "b");
  ir::Diagnostics d;
  EXPECT_FALSE(layout_only(c.p, d));
  const auto said = messages_of(d, "LAYOUT_UNSUPPORTED");
  ASSERT_EQ(said.size(), 1u) << et::messages(d);
  EXPECT_EQ(said[0], "Flex[row] (node 3, scene.py:13): its layout lengths read the scale of Group[view] (node 1, "
                     "scene.py:11), the camera's view group, so the boxes it lays out could follow the camera: write the "
                     "container's gaps, padding, width and height, its item's basis, width and height, and its layout "
                     "poses' rate and sets without reading another node");
  // A node strictly below the group: not the camera's refusal.
  c.p.pkg->composition->nodes[row]->kind.AsFlexContainer()->gap =
      et::expr({read(c.p, t, S::ReadChannel::Property, 0, P::Value).id});
  ir::Diagnostics below;
  EXPECT_FALSE(layout_only(c.p, below));
  const auto reads = messages_of(below, "LAYOUT_UNSUPPORTED");
  ASSERT_EQ(reads.size(), 1u) << et::messages(below);
  EXPECT_FALSE(has(reads[0], "could follow the camera")) << reads[0];
  EXPECT_TRUE(has(reads[0], "the layout does not evaluate a read of another node yet")) << reads[0];
  // Nothing read: it builds.
  c.p.pkg->composition->nodes[row]->kind.AsFlexContainer()->gap = et::constant({0.5});
  ir::Diagnostics ok;
  EXPECT_TRUE(layout_only(c.p, ok)) << et::messages(ok);
}

// The chain a refusal prints stops at a repeat: a row whose gap reads a tracker that reads the row
// back and the group's scale prints row -> tracker -> group, once.
TEST(ViewGroupLayout, ARefusalsChainPrintsACycleOnce) {
  Camera c;
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  const std::uint32_t t = c.keyed(c.p.add(std::move(k), c.g, "Tracker"), "t");
  const std::uint32_t row = c.keyed(jt::flex(c.p, c.g, et::constant({0.5})), "row");
  const ev::E v = read(c.p, row, S::ReadChannel::Property, 0, P::Translation) +
                  read(c.p, c.g, S::ReadChannel::Property, 0, P::Scale);
  c.p.base(t, P::Value, et::expr({v.id, c.p.b.constant(0.0).id}));
  c.p.pkg->composition->nodes[row]->kind.AsFlexContainer()->gap =
      et::expr({read(c.p, t, S::ReadChannel::Property, 0, P::Value).id});
  c.keyed(square(c.p, 0.3, {0, 0}, row), "a");
  c.keyed(square(c.p, 0.3, {0, 0}, row), "b");
  ir::Diagnostics d;
  EXPECT_FALSE(layout_only(c.p, d));
  const auto said = messages_of(d, "LAYOUT_UNSUPPORTED");
  ASSERT_EQ(said.size(), 1u) << et::messages(d);
  EXPECT_TRUE(has(said[0], ", through Flex[row] (node 3, scene.py:13) -> Tracker[t] (node 2, scene.py:12) -> "
                           "Group[view] (node 1, scene.py:11), so the boxes it lays out"))
      << said[0];
}

// The repeat rule holds on the whole chain a refusal prints, the node the read reached included:
// outside the group, an avoider beside the group under their holder, whose Opacity reads its own
// Translation, reaches the holder as an ancestor and then by that read; the chain prints the holder
// once. Its remedy as worded (no avoid on it) builds.
TEST(ViewGroupLayout, ARefusalsChainPrintsTheReadNodeOnce) {
  et::Package p;
  p.t().root = p.frames(10);
  const std::uint32_t h = p.group();
  p.pkg->composition->nodes[h]->key = "holder";
  const std::uint32_t g = p.group(h);
  p.pkg->composition->nodes[g]->key = "view";
  p.pkg->composition->view_group = g;
  sdk_stroke(p, g);
  const std::uint32_t a = square(p, 0.2, {0, 0}, h);
  p.pkg->composition->nodes[a]->key = "a";
  const std::uint32_t o = square(p, 0.3, {0, -3}, 0);
  p.pkg->composition->nodes[o]->key = "o";
  p.base(h, P::Opacity, et::expr({read(p, h, S::ReadChannel::Property, 0, P::Translation).id}));
  avoid(p, a, {{0, 0}, {0, 2}}, {o});
  const std::string m = refusal(p);
  EXPECT_EQ(m, "Path[a] (node 3, scene.py:13): its box reads the translation of Group[holder] (node 1, scene.py:11), "
               "which holds the camera's view group Group[view] (node 2, scene.py:12), through Path[a] (node 3, "
               "scene.py:13) -> Group[holder] (node 1, scene.py:11), so its choice could follow the camera. Drop its "
               "avoid and the re-choice poses on it");
  p.pkg->composition->nodes[a]->avoid.reset();
  builds(p);
}

// With no view group, avoidance's order and trial checks are trunk's, word for word. Trunk's two
// checks treat a framed read differently: the trial's (NodeReach::chains) follows a read's target to
// all its ancestors, the order's (NodeReach::reached) only to below the read's frame.
//
// The trial: an avoiding group A holding X, and an obstacle whose translation is a World read of X
// framed on A, is refused as trunk refuses it.
TEST(ViewGroupLayout, WithoutAViewGroupTheTrialIsTrunks) {
  et::Package p;
  p.t().root = p.frames(10);
  const std::uint32_t a = p.group();
  p.pkg->composition->nodes[a]->key = "a";
  const std::uint32_t x = square(p, 0.2, {0.5, 0}, a);
  p.pkg->composition->nodes[x]->key = "x";
  const std::uint32_t o = square(p, 0.3, {0, 0}, 0);
  p.pkg->composition->nodes[o]->key = "o";
  filled(p, o);
  const ev::E tx = framed(p, x, S::ReadChannel::World, 12, a);
  p.base(o, P::Translation, et::expr({(tx + 3.0).id, p.b.constant(0.0).id, p.b.constant(0.0).id}));
  avoid(p, a, {{0, 0}, {0, 2}}, {o});
  ir::Diagnostics d;
  EXPECT_FALSE(run(p, d));
  const auto said = messages_of(d, "BAKE_INPUT_UNAVAILABLE");
  ASSERT_EQ(said.size(), 1u) << et::messages(d);
  EXPECT_EQ(said[0], "Group[a] (node 1, scene.py:11): its obstacle Path[o] (node 3, scene.py:13) reaches the node "
                     "itself, whose place is what is being chosen: Path[o] (node 3, scene.py:13) -> Path[x] (node 2, "
                     "scene.py:12) -> Group[a] (node 1, scene.py:11). Take it out of avoid=, or make it independent of "
                     "this node");
}

// The order: an obstacle of the first avoider reads X framed on X's parent F, whose parent P avoids
// later; the read does not reach P (trunk's reached), so the order is trunk's. The outcome is this
// head's: trunk refuses a framed World read in an avoidance input as not enclosed yet (range.cpp
// framed()), and the head encloses it, so the answer is checked as well as the build. X slides
// from 0.5 to 1 in F, F sits at x = 2 in P, and P takes (-5, -5): the obstacle's x is X's x in F
// minus 0.75, so it sweeps the label's first candidate and the label must take its second. Read as
// a world value (X's x plus F's and P's) the obstacle would sit near x = -3 and the first candidate
// would be clear.
//
// At every frame and each of 8 shutter steps: the obstacle's x as playback evaluates it (the
// scene evaluator's framed read, scene.cpp relative()) is X's own x in F less 0.75, and lies in
// what the range evaluator encloses for that instant and for the whole scene (the span the
// label's choice determines). The baked choice is the first candidate those exact boxes keep
// clear by the clearance.
TEST(ViewGroupLayout, WithoutAViewGroupAFramedReadIsOrderedAsTrunkAndEnclosed) {
  et::Package p;
  const std::uint32_t move = p.frames(10);
  p.t().root = move;
  const std::uint32_t label = square(p, 0.2, {0, 0}, 0);
  const std::uint32_t o = square(p, 0.3, {0, 0}, 0);
  filled(p, o);
  const std::uint32_t later = p.group();
  const std::uint32_t f = p.group(later);
  p.base(f, P::Translation, et::constant({2, 0, 0}));
  const std::uint32_t x = square(p, 0.2, {0.5, 0}, f);
  p.tween(x, P::Translation, move, et::constant({0.5, 0, 0}), et::constant({1, 0, 0}));
  const std::uint32_t q = square(p, 0.3, {5, 5}, 0);
  filled(p, q);
  const ev::E tx = framed(p, x, S::ReadChannel::World, 12, f);
  p.base(o, P::Translation, et::expr({(tx + -0.75).id, p.b.constant(0.0).id, p.b.constant(0.0).id}));
  const std::vector<XY> candidates = {{0, 0}, {0, 2}};
  avoid(p, label, candidates, {o});
  avoid(p, later, {{-5, -5}, {-5, -7}}, {q});
  ir::Diagnostics d;
  auto built = run(p, d);
  ASSERT_TRUE(built) << et::messages(d);
  Seen seen(*built);
  ASSERT_TRUE(seen.e);
  auto r = ev::RangeEvaluator::create(*seen.container, d);
  ASSERT_TRUE(r) << et::messages(d);

  std::vector<std::int64_t> instants;
  for (std::int64_t fr = 0; fr <= 10; ++fr)
    for (const std::int64_t t : seen.e->step_times(fr, {8})) instants.push_back(t);
  const auto whole = r->property(o, P::Translation, 0, 0, instants.back() + 1, d);
  ASSERT_TRUE(whole) << et::messages(d);
  // Whether candidate c keeps the clearance from the obstacle's box at every instant, the
  // obstacle's x taken as playback has it or as its world read would be.
  const double clearance = 0.1, reach = 0.02;  // the obstacle's stroke, 0.04 wide
  std::array<bool, 2> clear = {true, true}, clear_as_world = {true, true};
  for (const std::int64_t t : instants) {
    SCOPED_TRACE(t);
    const ev::EvaluatedScene sc = seen.e->evaluate(t);
    const double exact = sc.nodes[o][P::Translation][0];
    EXPECT_EQ(exact, sc.nodes[x][P::Translation][0] - 0.75) << "X's x in F, not its world x";
    EXPECT_GE(exact, -0.25);
    EXPECT_LE(exact, 0.25);
    const auto at = r->property(o, P::Translation, 0, t, t + 1, d);
    ASSERT_TRUE(at) << et::messages(d);
    EXPECT_TRUE(at->contains(exact)) << exact << " not in [" << at->lo << ", " << at->hi << "]";
    EXPECT_TRUE(whole->contains(exact)) << exact << " not in [" << whole->lo << ", " << whole->hi << "]";
    std::array<double, 4> ob = seen.box(sc, o);
    ob = {ob[0] - reach, ob[1] - reach, ob[2] + reach, ob[3] + reach};
    const double world = sc.nodes[x].world[12] - 0.75;
    const std::array<double, 4> ob_world = {ob[0] - exact + world, ob[1], ob[2] - exact + world, ob[3]};
    for (std::size_t k = 0; k < candidates.size(); ++k) {
      const XY& c = candidates[k];
      const std::array<double, 4> lb = {c[0] - 0.2, c[1] - 0.2, c[0] + 0.2, c[1] + 0.2};
      if (gap(lb, ob) < clearance) clear[k] = false;
      if (gap(lb, ob_world) < clearance) clear_as_world[k] = false;
    }
  }
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  ASSERT_FALSE(clear[0]) << "the obstacle sweeps the first candidate";
  ASSERT_TRUE(clear[1]);
  EXPECT_TRUE(clear_as_world[0]) << "a world read would have left the first candidate clear";
  const auto boxes = built->boxes(label);
  ASSERT_EQ(boxes.size(), 1u);
  EXPECT_EQ(boxes[0]->origin()->x(), candidates[1][0]);
  EXPECT_EQ(boxes[0]->origin()->y(), candidates[1][1]);
}


// ------------------------------------------------------------------ a layout value that reads a node

// The stage evaluates the layout's lengths and its poses' rates with no scene to read (a bake does
// not evaluate reads yet, C3 V1 M4). Validation refuses every such read first
// (SCHEMA_MEMBER_UNIMPLEMENTED), so these are stage-only shapes: on a build that skips validation the
// stage refuses each by name, the node and the member, with or without a view group (the read is of
// a tracker strictly below the group, which the camera's rule lets through), where it used to
// evaluate the read past an empty span and crash. Each remedy, applied as worded (the value written
// as a number), builds: the stage alone, and the whole build through validation.
enum class Held {
  FlexGap,
  FlexPadding,
  FlexWidth,
  FlexHeight,
  GridColumnGap,
  GridRowGap,
  GridWidth,
  GridHeight,
  GridPadding,
  ItemBasis,
  ItemWidth,
  ItemHeight,
  PoseSet,
  PoseRate,
};

struct ReadsScene {
  et::Package p;
  std::uint32_t g = 0;  // the view group, 0 for none
  std::uint32_t t = 0;  // the tracker read, its Value 1
  std::uint32_t box = 0;  // the container
  std::uint32_t a = 0;  // its first item
  std::uint32_t span = 0, later = 0;  // the poses' intervals: frames 10 to 30, and 20 to 40
  ReadsScene(bool group, bool pose) {
    if (pose) {
      span = p.frames(20);
      later = p.frames(20);
      p.t().root = p.par({p.seq({p.frames(10), span}), p.seq({p.frames(20), later})});
    } else {
      p.t().root = p.frames(10);
    }
    if (group) {
      g = p.group();
      p.pkg->composition->nodes[g]->key = "view";
      p.pkg->composition->view_group = g;
      p.base(g, P::Scale, et::constant({2, 2, 1}));
      sdk_stroke(p, g);
    }
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    t = p.add(std::move(k), g, "Tracker");
    p.pkg->composition->nodes[t]->key = "t";
    p.base(t, P::Value, et::constant({1, 0}));
  }
  ev::E value() { return read(p, t, S::ReadChannel::Property, 0, P::Value); }
  // A length of 2: the tracker's value doubled, or the number itself.
  S::ValueUnion length(bool reads) { return reads ? et::expr({(value() * 2.0).id}) : et::constant({2}); }
};

const char* held_name(Held h) {
  switch (h) {
    case Held::FlexGap: return "FlexContainer.gap";
    case Held::FlexPadding: return "FlexContainer.padding";
    case Held::FlexWidth: return "FlexContainer.width";
    case Held::FlexHeight: return "FlexContainer.height";
    case Held::GridColumnGap: return "GridContainer.column_gap";
    case Held::GridRowGap: return "GridContainer.row_gap";
    case Held::GridWidth: return "GridContainer.width";
    case Held::GridHeight: return "GridContainer.height";
    case Held::GridPadding: return "GridContainer.padding";
    case Held::ItemBasis: return "LayoutItem.basis";
    case Held::ItemWidth: return "LayoutItem.width";
    case Held::ItemHeight: return "LayoutItem.height";
    case Held::PoseSet: return "FlexContainer.gap";
    case Held::PoseRate: return "LayoutPose.rate";
  }
  return "?";
}

// The scene with `h` reading the tracker, or (`reads` false) with the remedy applied.
void hold(ReadsScene& s, Held h, bool reads) {
  et::Package& p = s.p;
  const bool grid = h == Held::GridColumnGap || h == Held::GridRowGap || h == Held::GridWidth ||
                    h == Held::GridHeight || h == Held::GridPadding;
  s.box = grid ? jt::grid(p, s.g, 2, 1, et::constant({0.5}), et::constant({0.5}))
               : jt::flex(p, s.g, et::constant({0.5}));
  p.pkg->composition->nodes[s.box]->key = "box";
  s.a = square(p, 0.3, {0, 0}, s.box);
  p.pkg->composition->nodes[s.a]->key = "a";
  p.pkg->composition->nodes[square(p, 0.3, {0, 0}, s.box)]->key = "b";
  S::NodeT& box = *p.pkg->composition->nodes[s.box];
  const auto item = [&]() -> S::LayoutItemT& {
    auto& li = p.pkg->composition->nodes[s.a]->layout_item;
    if (!li) li = std::make_unique<S::LayoutItemT>();
    return *li;
  };
  switch (h) {
    case Held::FlexGap: box.kind.AsFlexContainer()->gap = s.length(reads); break;
    case Held::FlexPadding: box.kind.AsFlexContainer()->padding = s.length(reads); break;
    case Held::FlexWidth: box.kind.AsFlexContainer()->width = s.length(reads); break;
    case Held::FlexHeight: box.kind.AsFlexContainer()->height = s.length(reads); break;
    case Held::GridColumnGap: box.kind.AsGridContainer()->column_gap = s.length(reads); break;
    case Held::GridRowGap: box.kind.AsGridContainer()->row_gap = s.length(reads); break;
    case Held::GridWidth: box.kind.AsGridContainer()->width = s.length(reads); break;
    case Held::GridHeight: box.kind.AsGridContainer()->height = s.length(reads); break;
    case Held::GridPadding: box.kind.AsGridContainer()->padding = s.length(reads); break;
    case Held::ItemBasis: item().basis = s.length(reads); break;
    case Held::ItemWidth: item().width = s.length(reads); break;
    case Held::ItemHeight: item().height = s.length(reads); break;
    case Held::PoseSet:
    case Held::PoseRate: {
      // Two poses of the container that set its gap, the second taking over the first's span at
      // frame 20 from the point its rate has carried the items to: the first's set reads the
      // tracker, or its rate (progress times the tracker's value) does. The stage evaluates a pose's
      // rate only at such a take-over; a travel's rate is otherwise the scene evaluator's.
      for (std::uint32_t k = 0; k < 2; ++k) {
        auto x = std::make_unique<S::LayoutPoseT>();
        x->node = s.box;
        x->interval = k == 0 ? s.span : s.later;
        x->rate = k == 0 && h == Held::PoseRate ? (reads ? p.b.param(0) * s.value() : p.b.param(0)).id : kLinear;
        x->provenance = et::at_line(40 + k);
        auto set = std::make_unique<S::LayoutSetT>();
        set->node = s.box;
        S::FlexContainerT f;
        f.gap = k == 0 && h == Held::PoseSet ? s.length(reads) : et::constant({k == 0 ? 2.0 : 3.0});
        set->state.Set(std::move(f));
        set->fields.push_back(palladion::daemon::jobs::layout_poses::field(S::FlexContainer::VT_GAP));
        x->sets.push_back(std::move(set));
        p.pkg->composition->layout_poses.push_back(std::move(x));
      }
      break;
    }
  }
}

TEST(LayoutReads, AValueThatReadsANodeIsRefusedByName) {
  for (const Held h : {Held::FlexGap, Held::FlexPadding, Held::FlexWidth, Held::FlexHeight, Held::GridColumnGap,
                       Held::GridRowGap, Held::GridWidth, Held::GridHeight, Held::GridPadding, Held::ItemBasis,
                       Held::ItemWidth, Held::ItemHeight, Held::PoseSet, Held::PoseRate})
    for (const bool group : {false, true}) {
      const bool pose = h == Held::PoseSet || h == Held::PoseRate;
      const bool on_item = h == Held::ItemBasis || h == Held::ItemWidth || h == Held::ItemHeight;
      SCOPED_TRACE(std::string(held_name(h)) + (h == Held::PoseSet ? " set by a pose" : "") +
                   (group ? ", under a view group" : ", no view group"));
      ReadsScene s(group, pose);
      hold(s, h, true);
      ir::Diagnostics d;
      EXPECT_FALSE(layout_only(s.p, d));
      print(d);
      const auto said = messages_of(d, "LAYOUT_UNSUPPORTED");
      ASSERT_EQ(said.size(), 1u) << et::messages(d);
      // Node indices: the root, the group (when there is one), the tracker, the container, its items.
      const auto at = [&](const char* name, std::uint32_t n) {
        return std::string(name) + " (node " + std::to_string(n) + ", scene.py:" + std::to_string(10 + n) + ")";
      };
      const std::string tracker = at("Tracker[t]", s.t);
      const std::string box = at(h >= Held::GridColumnGap && h <= Held::GridPadding ? "Grid[box]" : "Flex[box]", s.box);
      const std::string fact = " reads the value of " + tracker +
                               ", and the layout does not evaluate a read of another node yet: ";
      std::string want;
      if (h == Held::PoseRate)
        want = "the layout pose Composition.layout_poses[0] (scene.py:40): its rate" + fact +
               "write its rate without reading another node";
      else if (h == Held::PoseSet)
        want = box + ": its FlexContainer.gap, as the layout pose Composition.layout_poses[0] (scene.py:40) sets it," +
               fact + "write that pose's FlexContainer.gap without reading another node";
      else
        want = (on_item ? at("Path[a]", s.a) : box) + ": its " + held_name(h) + fact + "write its " + held_name(h) +
               " without reading another node";
      EXPECT_EQ(said[0], want);
      // The remedy as worded: the value written as a number, reading no node.
      ReadsScene r(group, pose);
      hold(r, h, false);
      ir::Diagnostics ok;
      EXPECT_TRUE(layout_only(r.p, ok)) << et::messages(ok);
      builds(r.p);
    }
}

// A re-choice pose's rate is evaluated by avoidance alone, as a travel's progress: one that reads
// the tracker is refused by name before any choice, with or without a view group; written as
// progress itself, the remedy as worded, it builds. The scene is LayoutAvoid's blocked way: the
// label stands at B, and at the re-choice travels to C.
TEST(LayoutReads, ARechoiceRateThatReadsANodeIsRefusedByName) {
  for (const bool group : {false, true}) {
    SCOPED_TRACE(group ? "under a view group" : "no view group");
    const auto scene = [&](et::Package& p, bool reads, std::uint32_t& t, std::uint32_t& label) {
      std::uint32_t g = 0;
      if (group) {
        g = p.group();
        p.pkg->composition->nodes[g]->key = "view";
        p.pkg->composition->view_group = g;
        sdk_stroke(p, g);
      }
      S::NodeKindUnion k;
      k.Set(S::TrackerT{});
      t = p.add(std::move(k), g, "Tracker");
      p.pkg->composition->nodes[t]->key = "t";
      p.base(t, P::Value, et::constant({1, 0}));
      const XY a{-2, 0}, b{2, 0}, c{0, -2};
      const std::uint32_t o1 = square(p, 0.3, a, g), o2 = square(p, 0.3, {0, 0}, g), o3 = square(p, 0.3, c, g);
      for (const std::uint32_t o : {o1, o2, o3}) filled(p, o);
      const std::uint32_t wait = p.frames(60), at60 = p.fixed(0), span = p.frames(30), rest = p.frames(30);
      p.t().root = p.seq({wait, at60, span, rest});
      show(p, o1, at60, 0);
      show(p, o3, at60, 0);
      label = square(p, 0.2, {0, 0}, g);
      p.pkg->composition->nodes[label]->key = "label";
      avoid(p, label, {a, c, b}, {o1, o2, o3});
      const ev::E progress = p.b.param(0);
      rechoice(p, label, span, (reads ? progress * read(p, t, S::ReadChannel::Property, 0, P::Value) : progress).id);
    };
    et::Package p;
    std::uint32_t t = 0, label = 0;
    scene(p, true, t, label);
    ir::Diagnostics d;
    EXPECT_FALSE(layout_only(p, d));
    print(d);
    const auto said = messages_of(d, "LAYOUT_UNSUPPORTED");
    ASSERT_EQ(said.size(), 1u) << et::messages(d);
    const auto at = [&](const char* name, std::uint32_t n) {
      return std::string(name) + " (node " + std::to_string(n) + ", scene.py:" + std::to_string(10 + n) + ")";
    };
    EXPECT_EQ(said[0], at("Path[label]", label) +
                           ": the rate of its re-choice pose Composition.layout_poses[0] (scene.py:40) reads the value "
                           "of " + at("Tracker[t]", t) +
                           ", and the layout does not evaluate a read of another node yet: write that "
                           "pose's rate without reading another node");
    et::Package r;
    scene(r, false, t, label);
    ir::Diagnostics ok;
    EXPECT_TRUE(layout_only(r, ok)) << et::messages(ok);
    builds(r);
  }
}

}  // namespace
