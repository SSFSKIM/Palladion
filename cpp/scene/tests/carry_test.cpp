// D19's fixtures (the plan's M3c, its Proves): K5.d's switch at its edges decided without the node's
// world, the readers under a moving view group, the ruling's conditions and the adversarial read's
// three cases. Every fixture equals production and the description's oracle in every mode of
// `--all-modes` with the self-check on (corpus.h expect_same), where every exact world made on demand
// is compared bit for bit with the full evaluation; the counters say which test decided.
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <numbers>
#include <set>
#include <thread>

#include "compare.h"
#include "corpus.h"
#include "palladion/ir/self_check.h"
#include "readers.h"
#include "scene_impl.h"
#include "view_group_scene.h"

namespace palladion::scene::test {
namespace {

using V = S::PathVerb;

/// The self-check off for a scope (counts are asserted with it off; the bytes with it on, by
/// expect_same).
struct Quiet {
  bool was = ir::self_check();
  Quiet() { ir::set_self_check(false); }
  ~Quiet() { ir::set_self_check(was); }
};
/// The self-check on for a scope, whatever the run's setting (a fixture whose point is a comparison
/// the self-check makes).
struct Checked {
  bool was = ir::self_check();
  Checked() { ir::set_self_check(true); }
  ~Checked() { ir::set_self_check(was); }
};

/// What one worker did, frame by frame in the order asked: the counters' deltas, and per overlay
/// step the places of its draws.
struct Frame {
  std::int64_t frame = 0;
  WorkerCounts d;
  std::vector<std::vector<Place>> places;
  std::vector<bool> headers;  // per overlay step, whether it carries its header
};
std::vector<Frame> run(const Built& b, std::uint32_t steps, const std::vector<std::int64_t>& frames,
                       const OpenOptions& options = {}, const WorkerOptions& worker = {}) {
  Quiet quiet;
  std::vector<Frame> out;
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b.file, d, options);
  EXPECT_TRUE(o) << messages(d);
  if (!o) return out;
  Worker w(o, worker);
  for (std::int64_t f : frames) {
    const WorkerCounts before = w.counts();
    ir::Diagnostics x;
    const auto desc = w.describe(f, {steps}, x);
    const WorkerCounts now = w.counts();
    Frame r;
    r.frame = f;
    r.d.exact_written = now.exact_written - before.exact_written;
    r.d.exact_tests = now.exact_tests - before.exact_tests;
    r.d.node_bound_tests = now.node_bound_tests - before.node_bound_tests;
    r.d.node_bound_certified = now.node_bound_certified - before.node_bound_certified;
    r.d.stretches_certified = now.stretches_certified - before.stretches_certified;
    r.d.stretches_tested = now.stretches_tested - before.stretches_tested;
    r.d.stretch_members_read = now.stretch_members_read - before.stretch_members_read;
    r.d.records_made = now.records_made - before.records_made;
    for (int c = 0; c < 3; ++c) r.d.steps_by_class[c] = now.steps_by_class[c] - before.steps_by_class[c];
    if (desc)
      for (const auto& step : desc->overlay) {
        r.places.emplace_back();
        for (const Draw2* x : step->draws) r.places.back().push_back(x->place);
        r.headers.push_back(step->header.has_value());
      }
    out.push_back(std::move(r));
  }
  return out;
}
std::vector<std::int64_t> frames(std::int64_t n) {
  std::vector<std::int64_t> v;
  for (std::int64_t f = 0; f < n; ++f) v.push_back(f);
  return v;
}
WorkerCounts sum(const std::vector<Frame>& v) {
  WorkerCounts s;
  for (const Frame& f : v) {
    s.exact_written += f.d.exact_written;
    s.exact_tests += f.d.exact_tests;
    s.node_bound_tests += f.d.node_bound_tests;
    s.node_bound_certified += f.d.node_bound_certified;
    s.stretches_certified += f.d.stretches_certified;
    s.stretches_tested += f.d.stretches_tested;
    s.records_made += f.d.records_made;
    for (int c = 0; c < 3; ++c) s.steps_by_class[c] += f.d.steps_by_class[c];
  }
  return s;
}
bool has(const std::vector<Place>& v, Place p) { return std::find(v.begin(), v.end(), p) != v.end(); }

/// Node `n`'s world and local bounds in production's full evaluation at frame f's first instant.
std::pair<eval::Mat4, eval::Bounds> evaluated(const Built& b, std::uint32_t n, std::int64_t f) {
  ir::Diagnostics d;
  auto e = eval::SceneEvaluator::create(*b.container, d);
  EXPECT_TRUE(e) << messages(d);
  const eval::EvaluatedScene sc = eval::impl_of(*e).evaluate(e->step_times(f, {1})[0]);
  return {sc.nodes[n].world, sc.nodes[n].local_bounds};
}

// -- the switch's edges --------------------------------------------------------------------------

/// A square under the moving view group `depth` nodes below it, the group scaled by `hs` by a holder
/// (so that the square, at the frame's centre, spans the view at a magnitude near 2^10 and its re-based
/// form is drawn, not culled). The group's own Translation moves along y by far less than the x terms,
/// so the magnitude is its x term on every frame. Depth 3 places the square under two groups whose
/// scales and offsets are not dyadic, so the world W_g L_1 L_2 L_3 differs in bits from the header
/// times the placement W_g (L_1 L_2 L_3).
struct Edge {
  std::unique_ptr<Built> built;
  std::uint32_t square = 0, view = 0;
};
Edge edge_package(int depth, double hs, double tx = 0.3) {
  Package s;
  Spans span{s, {}};
  const auto holder = s.group();
  s.base(holder, P::Scale, constant({hs, hs, 1}));
  s.base(holder, P::Translation, constant({tx, 0, 0}));
  const auto view = s.group(holder);
  s.pkg->composition->view_group = view;
  s.tween(view, P::Translation, span(0, 6), constant({0, 0, 0}), constant({0, 1e-7, 0}));
  std::uint32_t parent = view;
  if (depth == 3) {
    parent = s.group(parent);
    s.base(parent, P::Scale, constant({0.3, 0.3, 1}));
    s.base(parent, P::Translation, constant({0.007, 0.0013, 0}));
    parent = s.group(parent);
    s.base(parent, P::Scale, constant({3.3, 3.3, 1}));
    s.base(parent, P::Translation, constant({0.0011, -0.0007, 0}));
  }
  const auto square = s.path(parent, unit_square());
  styled(s, square, 0.02);
  s.base(square, P::Scale, constant({0.37, 0.37, 1}));
  span.finish(8);
  return {build(s), square, view};
}
double magnitude(const Edge& e) {
  const auto [w, b] = evaluated(*e.built, e.square, 0);
  return eval::overlay_magnitude(eval::affine2(w), b);
}
/// Whether the header times the square's placement below the group differs in bits from its world.
bool placement_differs(const Edge& e) {
  const auto [w, b] = evaluated(*e.built, e.square, 0);
  const auto [g, gb] = evaluated(*e.built, e.view, 0);
  ir::Diagnostics d;
  auto ev = eval::SceneEvaluator::create(*e.built->container, d);
  if (!ev) return false;
  eval::EvaluatedScene sc = eval::impl_of(*ev).evaluate(ev->step_times(0, {1})[0]);
  const eval::Mat4 placement = eval::impl_of(*ev).relative(sc, e.square, e.view, eval::Activation{});
  const eval::Mat4 composed = eval::multiply(g, placement);
  return std::memcmp(composed.data(), w.data(), sizeof w) != 0;
}
/// The holder's scale and translation whose package's square has production magnitude exactly
/// `target` at frame 0: a linear estimate of the scale, then steps of one unit in its last place. A
/// product can step over the target, so the translation moves by an eighth of a unit of 2^10's last
/// place until one scale lands on it (at depth 3, one whose placement composed with the header differs
/// in bits from the world).
struct EdgeAt {
  double hs, tx;
};
std::optional<EdgeAt> edge_offset(int depth, double target) {
  constexpr double inf = std::numeric_limits<double>::infinity();
  for (int j = 0; j < 64; ++j) {
    const double tx = 0.3 + j * 0x1p-46;
    double hs = 1000;
    hs = hs * (target - tx) / (magnitude(edge_package(depth, hs, tx)) - tx);
    double last = 0;
    for (int k = 0; k < 64; ++k) {
      const Edge e = edge_package(depth, hs, tx);
      const double m = magnitude(e);
      if (m == target && (depth != 3 || placement_differs(e))) return EdgeAt{hs, tx};
      if (k > 0 && (last < target) != (m < target)) break;  // stepped over it
      last = m;
      hs = std::nextafter(hs, m < target ? inf : -inf);
    }
  }
  return std::nullopt;
}

/// A draw whose production magnitude is exactly 2^10 keeps the plain form, and one a unit in the last
/// place above it is re-based; at depth 1 and at a depth where the header times the placement differs
/// in bits from the world. The bound cannot certify either (it is at least the magnitude, times its
/// slack), so the node's exact world decides (exact_tests), and only the second is written from it.
TEST(SceneCarry, TheSwitchsEdgeAtTwoToTheTenAndOneUnitAbove) {
  for (int depth : {1, 3}) {
    for (const bool above : {false, true}) {
      const double target = above ? std::nextafter(0x1p10, 0x1p11) : 0x1p10;
      const auto tx = edge_offset(depth, target);
      ASSERT_TRUE(tx) << "depth " << depth << ": no scale gives production magnitude " << target;
      const Edge e = edge_package(depth, tx->hs, tx->tx);
      ASSERT_EQ(magnitude(e), target);
      const std::string name = "edge-d" + std::to_string(depth) + (above ? "-above" : "-at");
      if (depth == 3) EXPECT_TRUE(placement_differs(e)) << name;
      expect_same(name, *e.built);
      for (std::uint32_t steps : {1u, 8u}) {
        const auto v = run(*e.built, steps, frames(6));
        const WorkerCounts c = sum(v);
        EXPECT_GT(c.exact_tests, 0u) << name;
        EXPECT_EQ(c.node_bound_certified, 0u) << name;
        if (above)
          EXPECT_GT(c.exact_written, 0u) << name;
        else
          EXPECT_EQ(c.exact_written, 0u) << name;
        ASSERT_FALSE(v.empty() || v[0].places.empty());
        EXPECT_EQ(has(v[0].places[0], Place::InView), !above) << name;
        EXPECT_EQ(has(v[0].places[0], Place::Own), above) << name;
      }
    }
  }
}

/// A square that crosses the switch as the camera zooms in and back out: between frames, and inside
/// a frame between two shutter steps, in both directions. Below the switch its kept stretch certifies
/// it; past it, its own world decides and writes it re-based.
TEST(SceneCarry, ADrawCrossesTheSwitchBetweenFramesAndBetweenShutterSteps) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.base(view, P::StrokeScale, expr({s.b.op(eval::ExprOp::Abs, read(s, view, C::Property, 0, P::Scale)).id}));
  s.tween(view, P::Scale, span(0, 10), constant({1, 1, 1}), constant({3000, 3000, 1}));
  s.tween(view, P::Scale, span(10, 10), constant({3000, 3000, 1}), constant({1, 1, 1}));
  const auto square = s.path(view, unit_square());
  styled(s, square, 0.01);
  s.base(square, P::Scale, constant({0.5, 0.5, 1}));
  s.base(square, P::Translation, constant({0.05, 0.02, 0}));
  span.finish(20);
  auto b = build(s);
  ASSERT_TRUE(b);
  expect_same("switch-crossing", *b);
  for (std::uint32_t steps : {1u, 8u}) {
    const auto v = run(*b, steps, frames(20));
    bool mixed = false;  // a frame whose steps take both forms
    for (const Frame& f : v)
      for (std::size_t k = 1; k < f.places.size(); ++k)
        mixed = mixed || has(f.places[k], Place::InView) != has(f.places[0], Place::InView);
    EXPECT_TRUE(has(v.front().places[0], Place::InView));
    EXPECT_TRUE(has(v.back().places[0], Place::InView));
    EXPECT_TRUE(has(v[10].places[0], Place::Own));
    if (steps == 8) EXPECT_TRUE(mixed);
    const WorkerCounts c = sum(v);
    EXPECT_GT(c.stretches_certified, 0u);
    EXPECT_GT(c.exact_written, 0u);
  }
}

/// With D19 off, the square is evaluated at every step and its transform step marks it moved, so a
/// step takes the step before's record only where still_holds says it still holds at its own instant
/// (M3d, Writer::adopt): on a first frame at 8 steps crossing the switch, the steps below it take the
/// step before's plain record and the step past it writes its own re-based one. Every frame is
/// described first by a fresh worker under the self-check (production's bytes and the oracle's).
TEST(SceneCarry, AStepTakesTheStepBeforesRecordOnlyWhereItHoldsAtItsInstant) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.base(view, P::StrokeScale, expr({s.b.op(eval::ExprOp::Abs, read(s, view, C::Property, 0, P::Scale)).id}));
  s.tween(view, P::Scale, span(0, 10), constant({1, 1, 1}), constant({3000, 3000, 1}));
  s.tween(view, P::Scale, span(10, 10), constant({3000, 3000, 1}), constant({1, 1, 1}));
  const auto square = s.path(view, unit_square());
  styled(s, square, 0.01);
  s.base(square, P::Scale, constant({0.5, 0.5, 1}));
  s.base(square, P::Translation, constant({0.05, 0.02, 0}));
  span.finish(20);
  auto b = build(s);
  ASSERT_TRUE(b);
  Checked checked;
  OpenOptions off;
  off.carry_off = true;
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d, off);
  ASSERT_TRUE(o) << messages(d);
  int below = 0, mixed = 0;
  for (std::int64_t f = 0; f < 20; ++f) {
    Worker w(o);
    const auto desc = w.describe(f, {8}, d);
    ASSERT_TRUE(desc) << messages(d);
    if (desc->overlay.size() < 8) continue;  // a held frame: one step
    std::vector<bool> own;
    std::vector<std::size_t> draws;
    for (const auto& step : desc->overlay) {
      std::vector<Place> places;
      for (const Draw2* x : step->draws) places.push_back(x->place);
      own.push_back(has(places, Place::Own));
      draws.push_back(step->draws.size());
    }
    std::string form;
    for (bool x : own) form += x ? 'O' : 'v';
    // A step can take the record of the step before only where both are below the switch: a re-based
    // record is never kept (still_holds), and a plain one past the switch fails keeps_plain there.
    std::uint64_t can = 0;
    for (std::size_t k = 1; k < own.size(); ++k)
      if (!own[k] && !own[k - 1]) can += draws[k];
    const std::uint64_t adopted = w.counts().records_adopted;
    EXPECT_LE(adopted, can) << "frame " << f << " " << form;
    if (std::find(own.begin(), own.end(), true) == own.end()) {
      ++below;
      EXPECT_EQ(adopted, can) << "frame " << f << " " << form << ": below the switch every step takes the one before";
    } else if (std::find(own.begin(), own.end(), false) != own.end()) {
      ++mixed;
    }
  }
  EXPECT_GT(below, 0);
  EXPECT_GT(mixed, 0);
}

/// Under a zooming view group with D19 on, the square's records are resident and no draw slot
/// varies, yet each shutter step keeps its list (its pieces, groups and leaves): the worker's state
/// counts them, one kept step per shutter step, on its one scene (M3d).
TEST(SceneCarry, AStepWithNoVaryingDrawSlotStillCountsTheListItKeeps) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.tween(view, P::Scale, span(0, 10), constant({1, 1, 1}), constant({3, 3, 1}));
  const auto square = s.path(view, unit_square());
  styled(s, square, 0.01);
  span.finish(10);
  auto b = build(s);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  for (std::int64_t f = 0; f < 4; ++f) ASSERT_TRUE(w.describe(f, {8}, d)) << messages(d);
  const Worker::StateParts p = w.state_parts();
  EXPECT_EQ(p.draw_slots, 0u);
  EXPECT_EQ(p.step_scenes, 1u);
  EXPECT_EQ(p.kept_steps, 8u);
  EXPECT_GT(p.lists, 0u);
}

/// A chain of two turns (60 degrees, then -15 below it): the bound multiplies entry-wise absolute
/// values and overstates the world's turn of 45 degrees by about a fifth. Where production's magnitude
/// is under 2^10 and the bound over it (every frame here), the exact world decides the plain form.
/// (Turns that cancel whole are not taken: the comparison with production after composing takes its
/// bound from the product below the group, which cancellation makes tighter than the truth.)
TEST(SceneCarry, ARotatedChainWhereTheBoundOverstatesAndTheExactTestDecides) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.tween(view, P::Scale, span(0, 12), constant({625, 625, 1}), constant({700, 700, 1}));
  const auto a = s.group(view);
  s.base(a, P::Angle, constant({std::numbers::pi / 3}));
  const auto b = s.group(a);
  s.base(b, P::Angle, constant({-std::numbers::pi / 12}));
  const auto square = s.path(b, unit_square());
  styled(s, square, 0);
  span.finish(12);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("rotated-chain", *built);
  const auto v = run(*built, 1, frames(12));
  const WorkerCounts c = sum(v);
  EXPECT_GT(c.exact_tests, 0u);    // the bound did not decide
  EXPECT_EQ(c.exact_written, 0u);  // production's magnitude stays under the switch: plain
  for (const Frame& f : v) EXPECT_FALSE(has(f.places[0], Place::Own)) << "frame " << f.frame;
}

/// A kept stretch of 600 squares near the group's origin and one far out: the stretch's bound fails,
/// each near square certifies on its own bound, and the far one alone is written from its world.
TEST(SceneCarry, AKeptStretchInWhichExactlyOneRecordIsPastTheSwitch) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.tween(view, P::Translation, span(0, 8), constant({0, 0, 0}), constant({-0.5, 0.25, 0}));
  for (int k = 0; k < 600; ++k) {
    const auto q = s.path(view, unit_square());
    styled(s, q, 0);
    s.base(q, P::Scale, constant({0.01, 0.01, 1}));
    s.base(q, P::Translation, constant({0.002 * k - 0.6, 0.001 * (k % 7), 0}));
  }
  const auto far = s.path(view, unit_square());
  styled(s, far, 0);
  s.base(far, P::Scale, constant({0.3, 0.3, 1}));
  s.base(far, P::Translation, constant({1500, 0, 0}));
  span.finish(8);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("one-past-in-a-stretch", *built);
  // One run of 601 nodes in paint order: a stretch of the first 512, certified, and one of the last
  // 89, tested: 88 certified by their own bounds, the far square by its exact world (culled there).
  const auto v = run(*built, 1, frames(8));
  for (const Frame& f : v) {
    EXPECT_EQ(f.d.stretches_certified, 1u) << "frame " << f.frame;
    EXPECT_EQ(f.d.stretches_tested, 1u) << "frame " << f.frame;
    EXPECT_EQ(f.d.node_bound_certified, 88u) << "frame " << f.frame;
    EXPECT_EQ(f.d.exact_tests, 1u) << "frame " << f.frame;
  }
}

/// A NaN or an infinity never certifies: the bound itself, and a header that is not finite on some
/// frames (production and N1 refuse them alike), and a record whose q overflows to infinity (its
/// points near binary64's largest, its scale above one): every frame decided by the exact world.
TEST(SceneCarry, ANaNOrAnInfinityNeverCertifies) {
  constexpr double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
  const eval::Mat4 id{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  EXPECT_TRUE(detail::certifies_plain(id, {1, 1, 0, 1}));
  EXPECT_FALSE(detail::certifies_plain(id, {nan, 1, 0, 1}));
  EXPECT_FALSE(detail::certifies_plain(id, {1, inf, 0, 1}));
  eval::Mat4 h = id;
  h[12] = nan;
  EXPECT_FALSE(detail::certifies_plain(h, {1, 1, 0, 1}));
  h[12] = inf;
  EXPECT_FALSE(detail::certifies_plain(h, {1, 1, 0, 1}));
  h = id;
  h[4] = inf;  // an infinite entry times a zero of q: NaN
  EXPECT_FALSE(detail::certifies_plain(h, {1, 0, 0, 1}));
  for (const double bad : {nan, inf}) {
    Package s;
    Spans span{s, {}};
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    // Its scale is `bad` over frames [4, 6), else 1 (Select on the frame's time).
    const E t = s.b.time();
    const E bad_scale = select(s.b.op(eval::ExprOp::And, s.b.op(eval::ExprOp::Le, s.b.constant(4.0 / 60), t),
                                      s.b.op(eval::ExprOp::Le, t, s.b.constant(5.5 / 60))),
                               s.b.constant(bad), s.b.constant(1.0));
    s.base(view, P::Scale, expr({bad_scale.id, bad_scale.id, s.b.constant(1).id}));
    const auto square = s.path(view, unit_square());
    styled(s, square, 0.02);
    span.finish(8);
    auto built = build(s);
    ASSERT_TRUE(built);
    expect_same(std::isnan(bad) ? "header-nan" : "header-inf", *built);
  }
  {
    Package s;
    Spans span{s, {}};
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    s.tween(view, P::Translation, span(0, 6), constant({0, 0, 0}), constant({0.25, 0, 0}));
    const auto huge = s.path(view, eval::test::path_data({V::MoveTo, V::LineTo, V::LineTo, V::Close},
                                                         {0, 0, 1e308, 0, 1e308, 1}));
    styled(s, huge, 0);
    s.base(huge, P::Scale, constant({4, 4, 1}));
    span.finish(6);
    auto built = build(s);
    ASSERT_TRUE(built);
    expect_same("q-infinite", *built);
    const WorkerCounts c = sum(run(*built, 1, frames(6)));
    EXPECT_EQ(c.node_bound_certified, 0u);
    EXPECT_EQ(c.exact_tests, 6u);
  }
}

/// Property-based: over chains of random locals under random headers, wherever the bound certifies,
/// production's magnitude (the evaluator's own product, left to right, and overlay_magnitude) is not
/// above 2^10.
TEST(SceneCarry, WhereTheBoundCertifiesProductionKeepsThePlainForm) {
  std::uint64_t state = 0x9e3779b97f4a7c15ull;
  auto uniform = [&](double lo, double hi) {
    state ^= state << 13, state ^= state >> 7, state ^= state << 17;
    return lo + (hi - lo) * double(state >> 11) * 0x1p-53;
  };
  auto random_affine = [&](double scale) {
    const double a = uniform(-std::numbers::pi, std::numbers::pi), sx = scale * uniform(0.1, 3), sy = scale * uniform(0.1, 3);
    eval::Mat4 m{std::cos(a) * sx, std::sin(a) * sx, 0, 0, -std::sin(a) * sy, std::cos(a) * sy, 0, 0, 0, 0, 1, 0,
                 uniform(-50, 50), uniform(-50, 50), 0, 1};
    return m;
  };
  std::uint64_t certified = 0;
  for (int trial = 0; trial < 20000; ++trial) {
    const eval::Mat4 h = random_affine(uniform(1, 40));
    const int n = 1 + int(uniform(0, 6));
    std::vector<eval::Mat4> chain;
    for (int k = 0; k < n; ++k) chain.push_back(random_affine(uniform(0.3, 2)));
    eval::Bounds b;
    b.min = {uniform(-3, 0), uniform(-3, 0), 0};
    b.max = {uniform(0, 3), uniform(0, 3), 0};
    eval::Mat4 w = h;
    for (const eval::Mat4& l : chain) w = eval::multiply(w, l);
    std::array<double, 4> q{std::max(std::fabs(b.min[0]), std::fabs(b.max[0])),
                            std::max(std::fabs(b.min[1]), std::fabs(b.max[1])), 0, 1};
    for (int k = n; k-- > 0;) q = detail::switch_reach(chain[std::size_t(k)], q);
    if (!detail::certifies_plain(h, q)) continue;
    ++certified;
    EXPECT_LE(eval::overlay_magnitude(eval::affine2(w), b), eval::kRebaseM0) << "trial " << trial;
  }
  EXPECT_GT(certified, 1000u);
}

// -- the readers under a moving view group (property 2, condition (a)) ---------------------------

/// The SDK's camera (its scale and translation tweened, its stroke scale read live from |Scale.x|) over
/// view_group_scene.h's content (a parametric curve, a curve cut to the view, a moving warp, a change of shape,
/// glyphs, a box read in the group's frame, a lattice), with beside it: a square whose colour tweens
/// while the camera moves (written again in view, no world read); a group whose own translation
/// tweens below the group, holding a square and a stroke-only square that cross the switch (an
/// ancestor below the group really varying above draws past the switch: W2 in a fold that mixes the
/// worker's own locals with resident ones); and, in a second package, the view group's Opacity
/// tweened (every node under it owned again, its paint really varying).
TEST(SceneCarry, TheReadersUnderTheSDKsCamera) {
  for (const bool opacity : {false, true}) {
    Package s;
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    ViewContent c = view_content(s, view, view);
    s.base(view, P::StrokeScale, expr({s.b.op(eval::ExprOp::Abs, read(s, view, C::Property, 0, P::Scale)).id}));
    s.tween(view, P::Scale, c.a, constant({1, 1, 1}), constant({1800, 1800, 1}));
    s.tween(view, P::Translation, c.b, constant({0, 0, 0}), constant({-1.5, 0.75, 0}));
    if (opacity) s.tween(view, P::Opacity, c.b, constant({1}), constant({0.4}));
    const auto coloured = s.path(view, unit_square());
    styled(s, coloured, 0.02);
    s.base(coloured, P::Scale, constant({0.2, 0.2, 1}));
    s.tween(coloured, P::FillColor, c.b, constant({0.2, 0.4, 0.8}), constant({0.9, 0.2, 0.1}));
    const auto mover = s.group(view);
    s.tween(mover, P::Translation, c.a, constant({0, 0, 0}), constant({0.3, -0.2, 0}));
    const auto inner = s.path(mover, unit_square());
    styled(s, inner, 0.02);
    s.base(inner, P::Scale, constant({0.1, 0.1, 1}));
    s.base(inner, P::Translation, constant({0.6, 0.3, 0}));
    const auto ring = s.path(mover, unit_square());
    styled(s, ring, 0.4, 0);  // stroke only, its reach far past its bounds
    s.base(ring, P::Scale, constant({0.05, 0.05, 1}));
    s.base(ring, P::Translation, constant({-0.004, 0.0022, 0}));
    auto built = build_typeset(s, [&](ir::PackageBuild& pb) { c.glyphs.typeset(pb); });
    ASSERT_TRUE(built);
    const std::string name = opacity ? "sdk-camera-opacity" : "sdk-camera";
    expect_same(name, *built);
    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    const OpenCounts& n = o->counts();
    EXPECT_EQ(n.carry, OpenCounts::Carry::On) << n.carry_why;
    EXPECT_GT(n.read_nodes, 0u);  // the curves, the lattice, their ancestors below the group
    EXPECT_EQ(n.group_opacity_varies, opacity);
    if (opacity)
      EXPECT_EQ(n.owned_under_group, n.under_group);
    else
      EXPECT_LT(n.owned_under_group, n.under_group);
    const WorkerCounts w = sum(run(*built, 8, frames(o->duration())));
    if (!opacity) EXPECT_GT(w.exact_written, 0u) << name;  // W2: the zoom takes the squares past the switch
  }
}

// -- the adversarial read -------------------------------------------------------------------------

/// The list's rows the other fixtures leave out, each under a view group that pans (sparse_test, the
/// readers fixture above, generators_test's lattice under a zoom and corpus_test's unresolved plot
/// under a pan cover the rest): a clipped plot whose cut follows the pan beside a lattice; a draw
/// own by range from its record (scales of 2^460 and 2^-460 below the group, past the record's
/// budget of 2^448, its world ordinary) under an in-range header; draws own by range under a header
/// out of range (the group's StrokeScale reaching 0); and a group's Opacity animated above the view
/// group, which owns every node under it.
TEST(SceneCarry, TheListsOtherRowsUnderAPanningViewGroup) {
  enum class Row { CutAndLattice, RecordRange, HeaderRange, OpacityAbove };
  for (Row row : {Row::CutAndLattice, Row::RecordRange, Row::HeaderRange, Row::OpacityAbove}) {
    const char* name = row == Row::CutAndLattice ? "carry-cut-lattice"
                       : row == Row::RecordRange ? "carry-record-range"
                       : row == Row::HeaderRange ? "carry-header-range"
                                                 : "carry-opacity-above";
    Package s;
    Spans span{s, {}};
    const auto above = s.group();
    const auto view = s.group(above);
    s.pkg->composition->view_group = view;
    s.tween(view, P::Translation, span(0, 12), constant({0, 0, 0}), constant({row == Row::CutAndLattice ? -300.0 : 1.5, 0.5, 0}));
    if (row == Row::OpacityAbove) s.tween(above, P::Opacity, span(4, 4), constant({1}), constant({0.3}));
    if (row == Row::HeaderRange) {
      s.tween(view, P::StrokeScale, span(3, 2), constant({1}), constant({0}));
      s.tween(view, P::StrokeScale, span(8, 2), constant({0}), constant({1}));
    }
    if (row == Row::CutAndLattice) {
      const E x = s.b.param(0);
      styled(s, s.curve(s.group(view), x * 5000.0, sin(x * 9.0), -1, 1), 0.04, 0);  // stroked only: cut to the view
      S::LatticeLinesT l;
      l.origin = std::make_unique<S::Vec2>(0, 0);
      l.step = std::make_unique<S::Vec2>(1, 1);
      l.x_first = -7;
      l.x_last = 7;
      l.y_first = -3;
      l.y_last = 3;
      l.domain_min = std::make_unique<S::Vec2>(-64.0 / 9, -4);
      l.domain_max = std::make_unique<S::Vec2>(64.0 / 9, 4);
      l.follows_view = true;
      l.ratios = {2, 5};
      S::Path2DT path;
      path.source.Set(std::move(l));
      S::NodeKindUnion k;
      k.Set(std::move(path));
      const auto lattice = s.add(std::move(k), view, "LatticeLines");
      s.base(lattice, P::StrokeWidth, constant({0.02}));
      s.base(lattice, P::StrokeOpacity, constant({0.8}));
    }
    const auto mid = s.group(view);
    if (row == Row::RecordRange) s.base(mid, P::Scale, constant({0x1p460, 0x1p460, 1}));
    const auto sq = s.path(mid, unit_square());
    styled(s, sq, 0.05);
    if (row == Row::RecordRange) s.base(sq, P::Scale, constant({0x1p-460, 0x1p-460, 1}));
    styled(s, s.path(view, unit_square()), 0.03);
    span.finish(12);
    auto built = build(s);
    ASSERT_TRUE(built) << name;
    expect_same(name, *built);
    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    const OpenCounts& n = o->counts();
    EXPECT_EQ(n.carry, OpenCounts::Carry::On) << name << ": " << n.carry_why;
    EXPECT_EQ(n.group_opacity_varies, row == Row::OpacityAbove) << name;
    if (row == Row::OpacityAbove)
      EXPECT_EQ(n.owned_under_group, n.under_group) << name;
    else
      EXPECT_GT(n.inexact_nodes, 0u) << name;
    if (row == Row::CutAndLattice) EXPECT_GE(n.read_nodes, 3u) << name;  // the plot, its group, the lattice
    Quiet quiet;
    for (std::uint32_t steps : {1u, 8u}) {
      Worker w(o);
      for (std::int64_t f = 0; f < 12; ++f) {
        ir::Diagnostics x;
        ASSERT_TRUE(w.describe(f, {steps}, x)) << name << ": " << messages(x);
      }
      const WorkerCounts& c = w.counts();
      // Which test decided: the pan's stretches certify the plot's neighbours; a draw own by range is
      // written from its exact world; under a varying Opacity the nodes are owned, their kept records
      // certified by the stretches of owned nodes and those written again by their own bounds.
      switch (row) {
        case Row::CutAndLattice:
          EXPECT_GT(c.stretches_certified, 0u) << name;
          EXPECT_EQ(c.exact_written, 0u) << name;
          break;
        case Row::RecordRange:
        case Row::HeaderRange:
          EXPECT_GT(c.own_by_range, 0u) << name;
          EXPECT_EQ(c.exact_written, c.own_by_range) << name;
          break;
        case Row::OpacityAbove:  // a node written again (while the opacity moves) on its own bound
          EXPECT_GT(c.stretches_certified, 0u) << name;
          EXPECT_EQ(c.node_bound_certified, c.node_bound_tests) << name;
          EXPECT_EQ(c.exact_written, 0u) << name;
          break;
      }
    }
  }
}

/// A filled path whose plain form narrows to no record (its local coordinates past float32, its scale
/// bringing them to frame units, so its magnitude is under the switch) and whose re-based form draws
/// once the camera takes it past the switch: no draw, then one, then none, as the zoom goes in and
/// out; in a package whose overlay is wholly resident, and in one with a varying node beside it.
TEST(SceneCarry, APathWithNoPlainRecordIsDrawnReBasedPastTheSwitch) {
  for (const bool beside : {false, true}) {
    Package s;
    Spans span{s, {}};
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    s.tween(view, P::Scale, span(0, 8), constant({1, 1, 1}), constant({1500, 1500, 1}));
    s.tween(view, P::Scale, span(8, 8), constant({1500, 1500, 1}), constant({1, 1, 1}));
    // An inline source (a constant ExprPath), so its plain form is narrowed and narrows to nothing:
    // a path resource would be written by its hash, unnarrowed.
    const auto far = s.expr_path(view, eval::test::path_verbs({V::MoveTo, V::LineTo, V::LineTo, V::Close}),
                                 {s.b.constant(1e39), s.b.constant(-1e38), s.b.constant(1.2e39), s.b.constant(-1e38),
                                  s.b.constant(1.1e39), s.b.constant(1e38)});
    styled(s, far, 0);
    s.base(far, P::Scale, constant({1e-39, 1e-39, 1}));
    s.base(far, P::Translation, constant({-1.1, 0, 0}));
    if (beside) {
      const auto other = s.path(view, unit_square());
      styled(s, other, 0);
      s.base(other, P::Scale, constant({0.1, 0.1, 1}));
      s.tween(other, P::FillColor, span(0, 16), constant({0.2, 0.4, 0.8}), constant({0.9, 0.2, 0.1}));
    }
    span.finish(16);
    auto built = build(s);
    ASSERT_TRUE(built);
    const std::string name = beside ? "no-plain-record-beside" : "no-plain-record";
    expect_same(name, *built);
    // The target's draws (the neighbour draws once in view at every step): 0, then 1 re-based, then
    // 0; the step's list and its header follow.
    const auto v = run(*built, 1, frames(16));
    const std::size_t other = beside ? 1 : 0;
    for (const std::size_t f : {std::size_t(0), std::size_t(8), std::size_t(15)}) {
      const std::size_t target = f == 8 ? 1 : 0;
      ASSERT_FALSE(v[f].places.empty()) << name << " frame " << f;
      EXPECT_EQ(v[f].places[0].size(), target + other) << name << " frame " << f;
      EXPECT_EQ(std::size_t(std::count(v[f].places[0].begin(), v[f].places[0].end(), Place::Own)), target)
          << name << " frame " << f;
      EXPECT_EQ(v[f].headers[0], beside) << name << " frame " << f;  // only a draw in view carries it
    }
  }
}

/// A stroke-only path that is not a curve, dashed past 2^20 dashes (its path not complete), under a
/// group whose StrokeScale steps from 0 to 1: no record on either frame; refused on the second, as
/// production refuses it, and drawn (nothing) on the first.
TEST(SceneCarry, ADashThatOverflowsIsRefusedWhereTheGroupsStrokeScaleShowsIt) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.base(view, P::StrokeScale, constant({0}));
  s.tween(view, P::StrokeScale, span(4, 1), constant({0}), constant({1}));
  S::PathResourceT res;
  res.data = std::make_unique<S::ResourceRef>(s.ref(unit_square()));
  S::Path2DT p;
  p.source.Set(std::move(res));
  p.dash = std::make_unique<S::DashT>();
  p.dash->pattern = {1e-6, 1e-6};  // 4 million dashes along its 8 units: past 2^20, so the path is not complete
  S::NodeKindUnion k;
  k.Set(std::move(p));
  const auto dashed = s.add(std::move(k), view, "DashedLine");
  styled(s, dashed, 0.03, 0);
  styled(s, s.path(view, unit_square()), 0.01);
  span.finish(8);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("dash-overflow", *built);
  Quiet quiet;
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  EXPECT_EQ(o->counts().carry, OpenCounts::Carry::On);
  Worker w(o);
  ir::Diagnostics x;
  EXPECT_TRUE(w.describe(1, {1}, x)) << messages(x);
  EXPECT_FALSE(w.describe(6, {1}, x));
  EXPECT_NE(messages(x).find("PLOT_UNRESOLVED"), std::string::npos) << messages(x);
}

/// A mover whose rank varies, placed inside a resident run ahead of a node past the switch: the
/// walk goes into the mover's segment (its own resident run, tiny squares its stretch certifies) in
/// the middle of the outer run, and the outer run's later node keeps its own exception: written
/// re-based from its exact world on the frames past 2^10, as production writes it.
TEST(SceneCarry, AMoverInsideARunLeavesTheRunsExceptionsAsTheyWere) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.tween(view, P::Scale, span(0, 12), constant({1, 1, 1}), constant({1.3, 1.3, 1}));
  const auto square = [&](std::uint32_t parent, double z, double scale, double x) {
    const auto q = s.path(parent, unit_square());
    styled(s, q, 0.02);
    s.base(q, P::Scale, constant({scale, scale, 1}));
    s.base(q, P::Translation, constant({x, 0.1, 0}));
    s.base(q, P::ZIndex, constant({z}));
    return q;
  };
  square(view, -2, 0.1, -1);
  square(view, -1, 0.1, -0.5);
  const auto mover = s.group(view);
  s.tween(mover, P::ZIndex, span(0, 12), constant({-0.5}), constant({0.5}));  // between the second and the last
  square(mover, 0, 0.05, 0.3);
  square(mover, 0, 0.05, 0.4);
  const auto big = square(view, 2, 900, 0.2);  // magnitude 900 to 1,170: past 2^10 from about frame 6
  span.finish(12);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("mover-inside-a-run", *built);
  bool own = false;
  for (const Frame& f : run(*built, 1, frames(12)))
    own = own || (!f.places.empty() && has(f.places[0], Place::Own));
  EXPECT_TRUE(own) << "the large square is never written re-based (node " << big << ")";
}

/// A stroke past the switch whose reach alone decides its cull (W2's stroke_reach): a stroke-only
/// square 1,100 units out (magnitude 1,101), its bounds outside the view, while the group's
/// StrokeScale grows from 1 to 3,000 (a camera frame: the group's paint step), so its stroke reaches
/// the view only late in the run. Culled, then drawn own from its exact world, as production does.
TEST(SceneCarry, AStrokePastTheSwitchIsDrawnWhereOnlyItsReachMeetsTheView) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.tween(view, P::StrokeScale, span(0, 12), constant({1}), constant({3000}));
  const auto ring = s.path(view, unit_square());
  styled(s, ring, 1, 0);  // stroke only
  s.base(ring, P::Translation, constant({1100, 0, 0}));
  span.finish(12);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("reach-past-switch", *built);
  for (std::uint32_t steps : {1u, 8u}) {
    const auto v = run(*built, steps, frames(12));
    ASSERT_EQ(v.size(), 12u);
    ASSERT_FALSE(v.front().places.empty() || v.back().places.empty());
    EXPECT_TRUE(v.front().places[0].empty()) << steps;  // culled: its reach is short of the view
    EXPECT_EQ(v.back().places[0], std::vector<Place>{Place::Own}) << steps;
    EXPECT_GT(sum(v).exact_written, 0u) << steps;
  }
}

/// A large subtree under the view group that moved early (its group's Translation over frames 0 to 2)
/// and then settles under a pan that goes on: its nodes are owned for the whole run, and once their
/// records are kept the switch is decided per kept stretch of them, not node by node (property 4);
/// with the stretch bound off, each node is tested on its own bound.
TEST(SceneCarry, ASettledOwnedSubtreeIsDecidedByItsStretchUnderAPan) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.tween(view, P::Translation, span(0, 12), constant({0, 0, 0}), constant({0.8, -0.4, 0}));
  const auto moved = s.group(view);
  s.tween(moved, P::Translation, span(0, 2), constant({0, 0, 0}), constant({0.3, 0.2, 0}));
  constexpr std::uint32_t kSquares = 200;
  for (std::uint32_t k = 0; k < kSquares; ++k) {
    const auto q = s.path(moved, unit_square());
    styled(s, q, 0.01);
    s.base(q, P::Scale, constant({0.02, 0.02, 1}));
    s.base(q, P::Translation, constant({0.05 * (k % 20) - 0.5, 0.05 * (k / 20) - 0.25, 0}));
  }
  span.finish(12);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("settled-subtree", *built);
  for (const bool bound : {true, false}) {
    WorkerOptions wo;
    wo.stretch_bound = bound;
    for (std::uint32_t steps : {1u, 8u}) {
      const auto v = run(*built, steps, frames(12), {}, wo);
      for (std::size_t f = 0; f < 3; ++f) {  // the group moving: every record written again
        // Linear work: a rewritten node is decided on its own bound, and the stretch's maximum is
        // made again at most once a step; at most one stretch test a step.
        const WorkerCounts& d = v[f].d;
        EXPECT_LE(d.stretch_members_read, std::uint64_t(kSquares) * steps) << bound << " " << steps << " frame " << f;
        EXPECT_LE(d.stretches_certified + d.stretches_tested, std::uint64_t(steps)) << bound << " " << steps << " frame " << f;
      }
      for (std::size_t f = 4; f < v.size(); ++f) {  // settled: the records kept, the camera moving
        const WorkerCounts& d = v[f].d;
        EXPECT_EQ(d.records_made, 0u) << bound << " " << steps << " frame " << f;
        EXPECT_EQ(d.exact_tests, 0u) << bound << " " << steps << " frame " << f;
        if (bound) {
          EXPECT_EQ(d.node_bound_tests, 0u) << steps << " frame " << f;
          EXPECT_EQ(d.stretches_certified, steps) << steps << " frame " << f;  // one stretch a step
        } else {
          EXPECT_EQ(d.node_bound_tests, std::uint64_t(kSquares) * steps) << steps << " frame " << f;
          EXPECT_EQ(d.stretches_certified, 0u) << steps << " frame " << f;
        }
      }
    }
  }
}

/// A group A between the view group and a static path B: A moves (frames 0 to 3), then the camera
/// alone moves B past the switch (frames 4 to 8), then B's colour alone changes (frames 9 to 12). Read
/// in order and in reverse on one worker with the self-check on, each frame against the oracle.
TEST(SceneCarry, AnAncestorMovesThenTheCameraThenThePathAloneInOrderAndInReverse) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  const auto a = s.group(view);
  s.tween(a, P::Translation, span(0, 3), constant({0, 0, 0}), constant({0.4, 0.1, 0}));
  s.tween(view, P::Scale, span(4, 4), constant({1, 1, 1}), constant({2500, 2500, 1}));
  const auto b = s.path(a, unit_square());
  styled(s, b, 0.02);
  s.base(b, P::Scale, constant({0.2, 0.2, 1}));
  s.tween(b, P::FillColor, span(9, 3), constant({0.2, 0.4, 0.8}), constant({0.9, 0.2, 0.1}));
  span.finish(13);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("ancestor-camera-path", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  for (std::uint32_t steps : {1u, 8u}) {
    Worker forward(o), backward(o);  // describe() compares each frame with the oracle (self-check)
    for (std::int64_t f = 0; f < 13; ++f) {
      ir::Diagnostics x;
      const auto one = forward.describe(f, {steps}, x), two = backward.describe(12 - f, {steps}, x);
      ASSERT_TRUE(one && two) << messages(x);
    }
  }
}

// -- the traps ------------------------------------------------------------------------------------

TEST(SceneCarryDeathTest, AReadOfAnInexactWorldAbortsNamingTheNodeAndTheReader) {
  const eval::EvaluatedNode n{};
  const detail::NodeRef r{n, 7, false};
  EXPECT_DEATH((void)detail::world(r, detail::Reader::W1), "world transform of node 7.*W1");
  EXPECT_DEATH((void)detail::stroke_width(r, detail::Reader::W6), "stroke scale of node 7.*W6");
  EXPECT_DEATH((void)detail::world_bounds(r, detail::Reader::E4), "world bounds of node 7.*E4");
}

/// The fall-back: a read classed as one whose channel N1 has no rule for (OpenOptions::unknown_read,
/// on the analysis's own input) turns D19 off for the package, its reason named in the opening's
/// counts, and the package then runs as at M3b: every node under the moving group owned, every frame
/// equal to the oracle and to production under the self-check.
TEST(SceneCarry, AnUnknownReadTurnsTheDecisionOffAndThePackageRunsAsBefore) {
  Package s;
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  ViewContent c = view_content(s, view, view);
  s.tween(view, P::Scale, c.a, constant({1, 1, 1}), constant({2.5, 2.5, 1}));
  s.t().root = s.seq({s.t().root, s.frames(6)});  // a hold after it all
  auto built = build_typeset(s, [&](ir::PackageBuild& pb) { c.glyphs.typeset(pb); });
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  const auto on = OpenedScene::open(built->file, d);
  ASSERT_TRUE(on) << messages(d);
  ASSERT_EQ(on->counts().carry, OpenCounts::Carry::On) << on->counts().carry_why;
  const std::int64_t live = [&] {  // a live read of the package (the box read in the group's frame)
    const auto& e = eval::impl_of(on->evaluator());
    for (const eval::EvalStep& step : e.order)
      if (!step.reads.empty()) return std::int64_t(step.reads[0]);
    return std::int64_t(-1);
  }();
  ASSERT_GE(live, 0);
  OpenOptions options;
  options.unknown_read = live;
  const auto off = OpenedScene::open(built->file, d, options);
  ASSERT_TRUE(off) << messages(d);
  EXPECT_EQ(off->counts().carry, OpenCounts::Carry::UnknownChannel);
  EXPECT_NE(off->counts().carry_why.find("read " + std::to_string(live)), std::string::npos) << off->counts().carry_why;
  EXPECT_EQ(off->counts().owned_under_group, off->counts().under_group);
  EXPECT_EQ(off->counts().inexact_nodes, 0u);
  // Its reader varies at every instant, so no frame holds and each is a run of one, the last six of the package too.
  EXPECT_LT(on->runs(0, on->duration(), {1}).size(), std::size_t(on->duration()));
  EXPECT_FALSE(off->holds_between(0, 1, {1}));
  EXPECT_EQ(off->runs(0, off->duration(), {1}).size(), std::size_t(off->duration()));
  Worker w(off);
  for (std::int64_t f = 0; f < off->duration(); ++f)
    for (std::uint32_t steps : {1u, 8u}) {
      ir::Diagnostics x;
      EXPECT_TRUE(w.describe(f, {steps}, x)) << messages(x);
    }
}

// -- the walk without D19 ----------------------------------------------------------------------------

/// With no node whose world can be inexact, the writer walks the overlay without D19
/// (Writer::overlay_step_exact, chosen once a frame on whether a bit of the opened scene's mask is set):
/// a package with no view group, and one whose view group pans with only a read node under it (a
/// lattice), whose mask is made and holds no bit. Each equals production and the oracle in every mode
/// with the self-check on (expect_same), as the walk with D19 does on the other fixtures.
TEST(SceneCarry, WithNoInexactNodeTheOverlayIsWalkedWithoutDNineteen) {
  for (const bool group : {false, true}) {
    Package s;
    Spans span{s, {}};
    if (group) {
      const auto view = s.group();
      s.pkg->composition->view_group = view;
      s.tween(view, P::Translation, span(0, 12), constant({0, 0, 0}), constant({-1.5, 0.75, 0}));
      S::LatticeLinesT l;
      l.origin = std::make_unique<S::Vec2>(0, 0);
      l.step = std::make_unique<S::Vec2>(1, 1);
      l.x_first = -7;
      l.x_last = 7;
      l.y_first = -3;
      l.y_last = 3;
      l.domain_min = std::make_unique<S::Vec2>(-64.0 / 9, -4);
      l.domain_max = std::make_unique<S::Vec2>(64.0 / 9, 4);
      l.follows_view = true;
      l.ratios = {2, 5};
      S::Path2DT p;
      p.source.Set(std::move(l));
      S::NodeKindUnion k;
      k.Set(std::move(p));
      const auto lattice = s.add(std::move(k), view, "LatticeLines");
      s.base(lattice, P::StrokeWidth, constant({0.02}));
      s.base(lattice, P::StrokeOpacity, constant({0.8}));
    }
    const auto a = s.path(0, unit_square());
    styled(s, a);
    s.tween(a, P::Translation, span(3, 6), constant({0, 0, 0}), constant({1, 0.5, 0}));
    s.tween(a, P::FillColor, span(0, 8), constant({0.2, 0.4, 0.8}), constant({0.9, 0.1, 0.1}));
    const auto b = s.path(0, unit_square());
    styled(s, b, 0.08, 0);  // stroke only
    s.base(b, P::Scale, constant({0.5, 0.5, 1}));
    s.tween(b, P::Opacity, span(12, 4), constant({1}), constant({0.25}));
    span.finish(24);
    auto built = build(s);
    ASSERT_TRUE(built);
    const std::string name = group ? "exact-walk-lattice-pan" : "exact-walk-no-group";
    expect_same(name, *built);
    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    const OpenCounts& n = o->counts();
    EXPECT_EQ(n.inexact_nodes, 0u) << name;
    EXPECT_FALSE(n.overlay_resident) << name;  // the overlay is walked
    if (group) {
      EXPECT_EQ(n.carry, OpenCounts::Carry::On) << n.carry_why;
      EXPECT_TRUE(n.camera_moves);
      EXPECT_GT(n.under_group, 0u);
      EXPECT_EQ(n.read_nodes, n.under_group);
    }
  }
}

// -- condition (c): records shared across workers ----------------------------------------------------

/// Several workers take their first frame at once on a camera zoom (each realizing or reading the
/// resident records: made once, published by compare-and-swap, read without a lock; the
/// ThreadSanitizer set runs this case), and a shared record is not written after it is published:
/// every realized record's encoding is the same after many more frames of every worker.
TEST(SceneCarry, WorkersTakeTheirFirstFrameAtOnceAndASharedRecordIsNeverWritten) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.base(view, P::StrokeScale, expr({s.b.op(eval::ExprOp::Abs, read(s, view, C::Property, 0, P::Scale)).id}));
  s.tween(view, P::Scale, span(0, 12), constant({1, 1, 1}), constant({1.5, 1.5, 1}));
  for (int k = 0; k < 300; ++k) {
    const auto q = s.path(view, unit_square());
    styled(s, q, 0.01);
    s.base(q, P::Scale, constant({0.02, 0.02, 1}));
    s.base(q, P::Translation, constant({0.01 * (k % 30) - 0.15, 0.01 * (k / 30) - 0.05, 0}));
  }
  span.finish(12);
  auto built = build(s);
  ASSERT_TRUE(built);
  Quiet quiet;
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  constexpr int kWorkers = 6;
  std::vector<std::shared_ptr<const FrameDescription>> first(kWorkers);
  std::vector<Worker> workers;
  for (int k = 0; k < kWorkers; ++k) workers.emplace_back(o);
  {
    std::vector<std::thread> threads;
    for (int k = 0; k < kWorkers; ++k)
      threads.emplace_back([&, k] {
        ir::Diagnostics x;
        first[std::size_t(k)] = workers[std::size_t(k)].describe(k, {8}, x);
      });
    for (std::thread& t : threads) t.join();
  }
  for (const auto& f : first) ASSERT_TRUE(f);
  const RealizedSlots before = o->realized();
  ASSERT_GT(before.draws.size(), 290u);
  std::vector<Bytes> encodings;
  for (const Draw2* r : before.draws) encodings.push_back(draw2_encoding(*r));
  {
    std::vector<std::thread> threads;
    for (int k = 0; k < kWorkers; ++k)
      threads.emplace_back([&, k] {
        for (std::int64_t f = 0; f < 12; ++f) {
          ir::Diagnostics x;
          EXPECT_TRUE(workers[std::size_t(k)].describe((f + k) % 12, {8}, x));
        }
      });
    for (std::thread& t : threads) t.join();
  }
  const RealizedSlots after = o->realized();
  ASSERT_EQ(after.draws, before.draws);  // the same records, at the same addresses
  for (std::size_t r = 0; r < before.draws.size(); ++r) EXPECT_EQ(draw2_encoding(*before.draws[r]), encodings[r]);
}

// -- the deep zoom: records realized when first drawn plain ------------------------------------

/// 300 squares under a view group zoomed out from 20,000 to 1 over 12 frames: at the first frames
/// most of them are past K5.d's switch (their exact draws culled or re-based) and the few near the
/// centre are drawn plain; as the zoom comes back every one goes from its exact draw to its plain
/// records, between frames and between shutter steps.
std::unique_ptr<Built> deep_zoom() {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.base(view, P::StrokeScale, expr({s.b.op(eval::ExprOp::Abs, read(s, view, C::Property, 0, P::Scale)).id}));
  s.tween(view, P::Scale, span(0, 12), constant({20000, 20000, 1}), constant({1, 1, 1}));
  for (int k = 0; k < 300; ++k) {
    const auto q = s.path(view, unit_square());
    styled(s, q, 0.01);
    s.base(q, P::Scale, constant({0.02, 0.02, 1}));
    s.base(q, P::Translation, constant({0.01 * (k % 30) - 0.15, 0.01 * (k / 30) - 0.05, 0}));
  }
  span.finish(12);
  return build(s);
}

/// The deep zoom's every mode, its nodes going from their exact draws to their plain records (a node's
/// exact draws are a piece of their own, so the list's groups over them are hashed again when its plain
/// records take their place); and the narrowing skipped for every record a step never draws plain: at
/// the deepest frame only the nodes drawn plain have their records realized, every node's form made.
TEST(SceneCarry, ADeepZoomRealizesOnlyTheRecordsItDrawsPlain) {
  const auto b = deep_zoom();
  ASSERT_TRUE(b);
  expect_same("carry-deep-zoom", *b);
  Quiet quiet;
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  ASSERT_EQ(o->counts().carry, OpenCounts::Carry::On) << o->counts().carry_why;
  ASSERT_EQ(o->counts().inexact_nodes, 300u);
  Worker w(o);
  ir::Diagnostics x;
  ASSERT_TRUE(w.describe(0, {1}, x)) << messages(x);
  const WorkerCounts& c = w.counts();
  ASSERT_GT(c.exact_written, 150u);  // most of them past the switch
  ASSERT_LT(c.exact_written, 300u);  // and some drawn plain
  EXPECT_EQ(c.plain_forms_made, 300u);
  // Its nodes' forms are made into its run's form, contiguous: one form published, none per node.
  EXPECT_EQ(o->realized().forms, 1u);
  // Two records (fill and stroke) for each node drawn plain, and none for the others.
  EXPECT_EQ(o->realized().draws.size(), 2 * (300 - c.exact_written));
  EXPECT_GT(c.run_nodes_appended, 0u);
  // At the last frame every node is drawn plain, its records realized then.
  ASSERT_TRUE(w.describe(11, {1}, x)) << messages(x);
  EXPECT_EQ(o->realized().draws.size(), 600u);
}

/// A node of a run goes from its exact draw (past the switch, re-based) to its plain record between
/// frames while its neighbours are drawn plain one by one at both instants (a square past the switch
/// at every frame keeps the run among its exceptions), the two records the same size: the list's
/// pieces before and after it are the same, so only its own piece, the exact draw's and not the node's,
/// says that its group must be hashed again (the self-check's list hash, every mode).
TEST(SceneCarry, ARunNodeGoesFromItsExactDrawToItsPlainRecordAmongExceptions) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.tween(view, P::Scale, span(0, 12), constant({3000, 3000, 1}), constant({500, 500, 1}));
  auto square = [&](double scale, double x) {
    const auto q = s.path(view, unit_square());
    styled(s, q, 0);  // filled, no stroke: one record, plain or re-based
    s.base(q, P::Scale, constant({scale, scale, 1}));
    s.base(q, P::Translation, constant({x, 0, 0}));
  };
  for (int k = 0; k < 10; ++k) square(0.0005, 0.001 * k);
  square(0.5, 0);  // magnitude 1,500 to 250: past the switch, then plain
  for (int k = 0; k < 10; ++k) square(0.0005, -0.001 * k);
  square(3, 0);  // magnitude 9,000 to 1,500: past the switch at every frame
  span.finish(12);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("carry-exact-to-plain", *built);
  const std::vector<Frame> v = run(*built, 1, frames(12));
  ASSERT_EQ(v.size(), 12u);
  EXPECT_EQ(v.front().d.exact_written, 2u);  // both past the switch
  EXPECT_EQ(v.back().d.exact_written, 1u);   // the persistent one alone
}

/// Condition (c) after a deep stretch: workers take the deep frames first (each realizing the forms,
/// and the records of the few nodes drawn plain), then all at once a frame where every node is drawn
/// plain, realizing the rest of the run's records late. Every record a description holds is one the
/// generation published (a worker never draws from a copy it made and lost, nor from one it has not
/// published), and a published record is never written after: the same records at the same addresses,
/// with the same encodings, after many more frames of every worker. The ThreadSanitizer set runs this.
TEST(SceneCarry, WorkersRealizeADeepRunsRecordsLateAtOnceFromWhatIsPublished) {
  const auto b = deep_zoom();
  ASSERT_TRUE(b);
  Quiet quiet;
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  constexpr int kWorkers = 6;
  std::vector<Worker> workers;
  for (int k = 0; k < kWorkers; ++k) workers.emplace_back(o);
  auto at_once = [&](auto&& each) {
    std::vector<std::thread> threads;
    for (int k = 0; k < kWorkers; ++k) threads.emplace_back([&, k] { each(k); });
    for (std::thread& t : threads) t.join();
  };
  at_once([&](int k) {
    for (std::int64_t f = 0; f < 3; ++f) {
      ir::Diagnostics x;
      EXPECT_TRUE(workers[std::size_t(k)].describe(f, {8}, x)) << messages(x);
    }
  });
  const std::size_t deep = o->realized().draws.size();
  EXPECT_LT(deep, 600u);
  std::vector<std::shared_ptr<const FrameDescription>> late(kWorkers);
  at_once([&](int k) {
    ir::Diagnostics x;
    late[std::size_t(k)] = workers[std::size_t(k)].describe(11, {8}, x);
  });
  const RealizedSlots before = o->realized();
  ASSERT_EQ(before.draws.size(), 600u);
  const std::set<const Draw2*> published(before.draws.begin(), before.draws.end());
  for (const auto& f : late) {
    ASSERT_TRUE(f);
    EXPECT_EQ(f->digest, late[0]->digest);
    for (const auto& step : f->overlay)
      for (const Draw2* r : step->draws) EXPECT_TRUE(published.contains(r)) << "a record the generation did not publish";
  }
  std::vector<Bytes> encodings;
  for (const Draw2* r : before.draws) encodings.push_back(draw2_encoding(*r));
  at_once([&](int k) {
    for (std::int64_t f = 0; f < 12; ++f) {
      ir::Diagnostics x;
      EXPECT_TRUE(workers[std::size_t(k)].describe((f + k) % 12, {8}, x));
    }
  });
  const RealizedSlots after = o->realized();
  ASSERT_EQ(after.draws, before.draws);  // the same records, at the same addresses
  for (std::size_t r = 0; r < before.draws.size(); ++r) EXPECT_EQ(draw2_encoding(*before.draws[r]), encodings[r]);
}

/// The deep zoom with every stroke property set away from its default on its 300 squares: StrokeWidth
/// and StrokeScale (the node's own, under the group's), StrokeOpacity, StrokeColor; every join (a Miter
/// with limits of 1.5 and 20 against the default 4) and every cap; and a dash with an offset on every
/// fifth. Its exact draws' widths and reaches (the join's and cap's factors) decide whether each square
/// is culled, re-based or drawn plain at each step, and the self-check compares every exact stroke read
/// with one from the whole node.
std::unique_ptr<Built> stroked_deep_zoom() {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.base(view, P::StrokeScale, expr({s.b.op(eval::ExprOp::Abs, read(s, view, C::Property, 0, P::Scale)).id}));
  s.tween(view, P::Scale, span(0, 12), constant({20000, 20000, 1}), constant({1, 1, 1}));
  constexpr S::LineJoin joins[] = {S::LineJoin::Miter, S::LineJoin::Round, S::LineJoin::Bevel};
  constexpr S::LineCap caps[] = {S::LineCap::Butt, S::LineCap::Round, S::LineCap::Square};
  for (int k = 0; k < 300; ++k) {
    S::PathResourceT res;
    res.data = std::make_unique<S::ResourceRef>(s.ref(unit_square()));
    S::Path2DT p;
    p.source.Set(std::move(res));
    p.join = joins[k % 3];
    p.cap = caps[(k / 3) % 3];
    p.miter_limit = k % 2 ? 1.5 : 20;
    if (k % 5 == 0) {
      p.dash = std::make_unique<S::DashT>();
      p.dash->pattern = {0.3, 0.2};
    }
    S::NodeKindUnion kind;
    kind.Set(std::move(p));
    const auto q = s.add(std::move(kind), view, "StrokedSquare");
    s.base(q, P::FillColor, constant({0.2, 0.4, 0.8}));
    s.base(q, P::FillOpacity, constant({k % 4 ? 0.7 : 0.0}));  // a quarter of them stroke only
    s.base(q, P::StrokeColor, constant({0.9, 0.3, 0.1}));
    s.base(q, P::StrokeOpacity, constant({0.6}));
    s.base(q, P::StrokeWidth, constant({0.005 + 0.0001 * (k % 7)}));
    s.base(q, P::StrokeScale, constant({1.25 + 0.25 * (k % 3)}));
    if (k % 5 == 0) s.base(q, P::DashOffset, constant({0.1}));
    s.base(q, P::Scale, constant({0.02, 0.02, 1}));
    s.base(q, P::Translation, constant({0.01 * (k % 30) - 0.15, 0.01 * (k / 30) - 0.05, 0}));
  }
  span.finish(12);
  return build(s);
}

/// Every mode against the oracle with the self-check on, each exact stroke read compared with the whole
/// node's; the squares past the switch, drawn from their exact values, on the deepest frames.
TEST(SceneCarry, AStrokedDeepZoomDrawsEveryStrokeKindFromItsExactValues) {
  const auto b = stroked_deep_zoom();
  ASSERT_TRUE(b);
  {
    Checked checked;
    expect_same("carry-stroked-deep-zoom", *b);
  }
  Quiet quiet;
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  ASSERT_EQ(o->counts().carry, OpenCounts::Carry::On) << o->counts().carry_why;
  Worker w(o);
  ir::Diagnostics x;
  ASSERT_TRUE(w.describe(0, {8}, x)) << messages(x);
  EXPECT_GT(w.counts().exact_written, 0u);
}

/// D19's exact stroke readers (readers.h) call cpp/eval's stroke_width, stroke_reach and
/// drawn_half_extents on stroke values built by hand (eval::StrokeValues, which is all those functions
/// read of a node). On values made on demand they give, bit for bit, what the functions give on a whole
/// copy of the node holding them, on every node of a scene.
TEST(SceneCarry, TheExactStrokeReadersGiveWhatTheStrokeFunctionsGiveOnAWholeCopy) {
  const auto b = deep_zoom();
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  auto e = eval::SceneEvaluator::create(*b->container, d);
  ASSERT_TRUE(e) << messages(d);
  const eval::SceneEvaluator::Impl& impl = eval::impl_of(*e);
  const eval::EvaluatedScene sc = impl.evaluate(e->step_times(3, {1})[0]);
  auto bits = [](double v) { return std::bit_cast<std::uint64_t>(v); };
  std::size_t strokes = 0;
  for (std::uint32_t i = 0; i < sc.nodes.size(); ++i) {
    const eval::EvaluatedNode& n = sc.nodes[i];
    // The readers on values made on demand, a stroke scale other than the node's own.
    detail::ExactValues x;
    x.world = n.world;
    x.stroke_scale = n.stroke_scale * 3 + 0.5;
    x.bounds = n.bounds;
    x.check = true;  // the self-check's own comparison with the whole copy, too
    const detail::NodeRef r{n, i, true, &x};
    const eval::EvaluatedNode whole = detail::with_exact(r);
    EXPECT_EQ(bits(detail::stroke_width(r, detail::Reader::W7)), bits(eval::stroke_width(whole))) << "node " << i;
    const eval::SourcePrep& drawn = impl.nodes[i].drawn(n);
    EXPECT_EQ(bits(detail::stroke_reach(drawn, r, detail::Reader::W2)), bits(eval::stroke_reach(whole, drawn)));
    const auto hr = detail::drawn_half_extents(impl, r, detail::Reader::W2), hw = eval::drawn_half_extents(impl, whole, drawn);
    EXPECT_EQ(bits(hr[0]), bits(hw[0])) << "node " << i;
    EXPECT_EQ(bits(hr[1]), bits(hw[1])) << "node " << i;
    strokes += n[P::StrokeWidth][0] != 0;
  }
  EXPECT_GE(strokes, 300u);
}

}  // namespace
}  // namespace palladion::scene::test
