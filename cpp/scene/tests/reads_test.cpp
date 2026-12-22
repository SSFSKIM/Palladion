// Reads on N1's frame program (the plan's M2, Reads): the cases (a) to (f) of
// cpp/eval/tests/read_varies_test.cpp on c3/v1-read-varies at 5e7f45f00, ported to assert on N1's
// analysis of what varies (varies.cpp) instead of the evaluator's static path, and two cases that
// branch lacks: (g) a box read of a subtree in which a node moves, and whose parent moves; (h) a
// world read and a box read in a frame, over an item laid out by key poses and over a travel.
//
// Each asserts, in two directions apart, that the reader's step is in the list to run again
// wherever its source's is (running again where the source moves keeps the frames right) and
// nowhere else (holding where it holds is the saving): within every frame at 2 and 8 shutter
// steps, and between consecutive frames (a worker's move from one frame to the next). Each
// package's descriptions are compared with the evaluator's snapshots in every mode (corpus.h).
#include <cmath>
#include <numbers>

#include "corpus.h"
#include "program.h"

namespace palladion::scene::test {
namespace {

using Kind = eval::EvalStep::Kind;

struct StepRef {
  std::uint32_t node;
  Kind kind;
  P property = P::Translation;
};

std::shared_ptr<const OpenedScene> open(const Built& b) {
  ir::Diagnostics d;
  auto o = OpenedScene::open(b.file, d);
  EXPECT_TRUE(o) << messages(d);
  return o;
}

/// Whether `ref` is among the steps that can vary between instants t0 and t1.
bool reruns(const OpenedScene& o, std::int64_t t0, std::int64_t t1, StepRef ref) {
  const auto& impl = o.impl();
  auto scratch = impl.varies->scratch();
  std::vector<std::uint32_t> list;
  impl.varies->steps(detail::Span::between(t0, t1), scratch, list);
  for (std::uint32_t s : list) {
    const eval::EvalStep& step = impl.e->order[s];
    if (step.node == ref.node && step.kind == ref.kind && (ref.kind != Kind::Property || step.property == ref.property))
      return true;
  }
  return false;
}

/// Within frame f at `steps` (its first to last shutter step).
bool in_frame(const OpenedScene& o, std::int64_t f, std::uint32_t steps, StepRef ref) {
  const auto t = o.evaluator().step_times(f, {steps});
  return reruns(o, t.front(), t.back(), ref);
}

std::string text(const std::vector<std::int64_t>& v) {
  std::string out;
  for (std::int64_t f : v) out += (out.empty() ? "" : ",") + std::to_string(f);
  return out.empty() ? "none" : out;
}

void expect_reruns_with(const OpenedScene& o, const std::string& what, StepRef reader, StepRef source) {
  auto check = [&](const std::string& where, auto&& asks) {
    std::vector<std::int64_t> missing, extra;
    for (std::int64_t f = 0; f < o.duration(); ++f) {
      const bool src = asks(f, source), got = asks(f, reader);
      if (src && !got) missing.push_back(f);
      if (!src && got) extra.push_back(f);
    }
    EXPECT_TRUE(missing.empty()) << what << " " << where << " holds where its source moves: " << text(missing);
    EXPECT_TRUE(extra.empty()) << what << " " << where << " runs again in " << extra.size()
                               << " frames where its source holds: " << text(extra);
  };
  for (std::uint32_t steps : {2u, 8u})
    check("within frames at " + std::to_string(steps) + " steps",
          [&](std::int64_t f, StepRef r) { return in_frame(o, f, steps, r); });
  check("from the previous frame", [&](std::int64_t f, StepRef r) {
    return f > 0 && reruns(o, o.evaluator().step_times(f - 1, {1})[0], o.evaluator().step_times(f, {1})[0], r);
  });
}

/// The tracker every case reads: 1 until a tween takes it to 1.2 over frames [40, 50).
constexpr std::int64_t kFrom = 40, kLength = 10, kTotal = 60;
std::uint32_t late_tracker(Package& s, Spans& span) {
  const auto t = tracker(s);
  s.base(t, P::Value, constant({1, 0}));
  s.tween(t, P::Value, span(kFrom, kLength), from_current(), constant({1.2, 0}));
  return t;
}
E bend(Package& s, std::uint32_t t) { return read(s, t, C::Property, 0, P::Value); }

void expect_tracker_moves_over_tween(const OpenedScene& o, std::uint32_t t) {
  for (std::int64_t f = 0; f < o.duration(); ++f)
    EXPECT_EQ(in_frame(o, f, 8, {t, Kind::Property, P::Value}), f >= kFrom && f < kFrom + kLength) << "frame " << f;
}

// (a) A property whose base value reads a tracker tweened only over [40, 50).
TEST(SceneReads, APropertyReadingATrackerRerunsOnlyWhereItMoves) {
  Package s;
  Spans span{s, {}};
  const auto t = late_tracker(s, span);
  const auto dot = s.path(0, unit_square());
  styled(s, dot);
  s.base(dot, P::Translation, expr({(bend(s, t) + 11.0).id, s.b.constant(0).id, s.b.constant(0).id}));
  span.finish(kTotal);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("property", *built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  expect_tracker_moves_over_tween(*o, t);
  const StepRef src{t, Kind::Property, P::Value};
  expect_reruns_with(*o, "the reader's Translation", {dot, Kind::Property, P::Translation}, src);
  expect_reruns_with(*o, "the reader's transform", {dot, Kind::Transform}, src);
}

// (b) The geometry of a ParametricCurve, a ParametricSurface and an ExprPath that read it.
TEST(SceneReads, GeometryReadingATrackerRerunsOnlyWhereItMoves) {
  using PV = S::PathVerb;
  Package s;
  Spans span{s, {}};
  const auto t = late_tracker(s, span);
  const auto cam = s.camera();
  s.base(cam, P::Translation, constant({0, -5, 0}));
  s.light();
  const E x = s.b.param(0);
  const auto plot = s.curve(0, x, bend(s, t) * x * x, 0, 2);
  styled(s, plot);
  const E u = s.b.param(0), v = s.b.param(1);
  const auto bowl = s.surface(0, u, v, (u * u + v * v) * bend(s, t));
  const E zero = s.b.constant(0), one = s.b.constant(1);
  const auto path = s.expr_path(0, path_verbs({PV::MoveTo, PV::LineTo, PV::LineTo, PV::Close}),
                                {zero, zero, bend(s, t), zero, one, one});
  styled(s, path);
  span.finish(kTotal);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("geometry", *built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  expect_tracker_moves_over_tween(*o, t);
  const StepRef src{t, Kind::Property, P::Value};
  expect_reruns_with(*o, "the ParametricCurve's geometry", {plot, Kind::Geometry}, src);
  expect_reruns_with(*o, "the ParametricSurface's geometry", {bowl, Kind::Geometry}, src);
  expect_reruns_with(*o, "the ExprPath's geometry", {path, Kind::Geometry}, src);
}

// (c) A chain: A's Translation reads B's, B's reads the tracker.
TEST(SceneReads, AChainOfReadsRerunsOnlyWhereTheTrackerMoves) {
  Package s;
  Spans span{s, {}};
  const auto t = late_tracker(s, span);
  const auto b = s.path(0, unit_square());
  styled(s, b);
  s.base(b, P::Translation, expr({(bend(s, t) * 2.0).id, s.b.constant(1).id, s.b.constant(0).id}));
  const auto a = s.path(0, unit_square());
  styled(s, a);
  s.base(a, P::Translation, expr({(read(s, b, C::Property, 0) + 1.0).id, s.b.constant(-1).id, s.b.constant(0).id}));
  span.finish(kTotal);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("chain", *built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  expect_tracker_moves_over_tween(*o, t);
  const StepRef src{t, Kind::Property, P::Value};
  expect_reruns_with(*o, "B's Translation", {b, Kind::Property, P::Translation}, src);
  expect_reruns_with(*o, "A's Translation", {a, Kind::Property, P::Translation}, src);
}

// (d) A source that starts moving inside a frame: a one-frame tween, and an ExprClip over frames
// [20, 22) whose value steps at 20 + 7/16 frames, between shutter steps 3 and 4 of 8.
TEST(SceneReads, ASourceMovingWithinAFrameReruns) {
  Package s;
  Spans span{s, {}};
  const auto quick = tracker(s);
  s.base(quick, P::Value, constant({1, 0}));
  s.tween(quick, P::Value, span(40, 1), from_current(), constant({2, 0}));
  const auto jump = tracker(s);
  s.base(jump, P::Value, constant({0, 0}));
  const double at = (20.0 + 7.0 / 16.0) / 60.0;  // seconds
  s.expr_clip(jump, P::Value, span(20, 2),
              {select(lt(s.b.time(), s.b.constant(at)), s.b.constant(0), s.b.constant(1)).id, s.b.constant(0).id});
  const auto r1 = s.path(0, unit_square());
  styled(s, r1);
  s.base(r1, P::Translation, expr({bend(s, quick).id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto r2 = s.path(0, unit_square());
  styled(s, r2);
  s.base(r2, P::Translation, expr({s.b.constant(0).id, bend(s, jump).id, s.b.constant(0).id}));
  span.finish(kTotal);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("within-a-frame", *built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  for (std::uint32_t steps : {2u, 8u}) {
    EXPECT_TRUE(in_frame(*o, 40, steps, {r1, Kind::Property, P::Translation})) << steps;
    EXPECT_TRUE(in_frame(*o, 20, steps, {r2, Kind::Property, P::Translation})) << steps;
  }
  expect_reruns_with(*o, "r1", {r1, Kind::Property, P::Translation}, {quick, Kind::Property, P::Value});
  expect_reruns_with(*o, "r2", {r2, Kind::Property, P::Translation}, {jump, Kind::Property, P::Value});
}

// (e) A value with a Time leaf of its own reruns over every frame, its read notwithstanding; a
// captured read in a ProgressClip is fixed over its clip while the tracker it captures moves.
TEST(SceneReads, OwnTimeRerunsEverywhereAndACaptureHoldsOverItsClip) {
  Package s;
  Spans span{s, {}};
  const auto t = tracker(s);
  s.base(t, P::Value, constant({0, 0}));
  s.tween(t, P::Value, span(5, 40), from_current(), constant({4, 0}));
  const auto own = s.path(0, unit_square());
  styled(s, own);
  s.base(own, P::Translation, expr({(bend(s, t) + sin(s.b.time() * 3.0)).id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto caught = s.path(0, unit_square());
  styled(s, caught);
  s.base(caught, P::Translation, constant({0, 2, 0}));
  {
    S::ProgressClipT pc;
    pc.value = std::make_unique<S::ExprRefT>();
    for (const E& e : {read(s, t, C::Property, 0, P::Value, true), s.b.param(2), s.b.param(3)})
      pc.value->outputs.push_back(e.id);
    S::ClipContentUnion u;
    u.Set(std::move(pc));
    s.clip(caught, P::Translation, span(10, 20), std::move(u));
  }
  span.finish(kTotal);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("own-time-and-capture", *built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  for (std::uint32_t steps : {2u, 8u})
    for (std::int64_t f = 0; f < o->duration(); ++f) {
      EXPECT_TRUE(in_frame(*o, f, steps, {own, Kind::Property, P::Translation})) << "frame " << f << " at " << steps;
      if (f >= 10 && f < 30)
        EXPECT_FALSE(in_frame(*o, f, steps, {caught, Kind::Property, P::Translation})) << "frame " << f << " at " << steps;
    }
}

// (f) A World read of a node under a moving parent, and a box read of a subtree holding a curve
// whose coordinates read the tracker.
TEST(SceneReads, WorldAndBoxReadsRerunOnlyWhereTheirSourceMoves) {
  Package s;
  Spans span{s, {}};
  const auto t = late_tracker(s, span);
  const auto parent = s.group();
  s.tween(parent, P::Translation, span(20, 5), constant({0, 0, 0}), constant({0, 2, 0}));
  const auto child = s.path(parent, unit_square());
  styled(s, child);
  const auto watcher = s.path(0, unit_square());
  styled(s, watcher);
  s.base(watcher, P::Translation, expr({read(s, child, C::World, 13).id, s.b.constant(2).id, s.b.constant(0).id}));
  const auto boxed = s.group();
  const E x = s.b.param(0);
  const auto plot = s.curve(boxed, x, bend(s, t) * x * x, 0, 2);
  styled(s, plot);
  styled(s, s.path(boxed, unit_square()));
  const auto sizer = s.path(0, unit_square());
  styled(s, sizer);
  s.base(sizer, P::Scale, expr({read(s, boxed, C::PointsBox, 4).id, s.b.constant(1).id, s.b.constant(1).id}));
  span.finish(kTotal);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("world-and-box", *built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  expect_tracker_moves_over_tween(*o, t);
  for (std::int64_t f = 0; f < o->duration(); ++f)  // the parent moves over [20, 25) alone
    EXPECT_EQ(in_frame(*o, f, 8, {child, Kind::Transform}), f >= 20 && f < 25) << "frame " << f;
  expect_reruns_with(*o, "the World reader's Translation", {watcher, Kind::Property, P::Translation},
                     {child, Kind::Transform});
  expect_reruns_with(*o, "the box reader's Scale", {sizer, Kind::Property, P::Scale}, {t, Kind::Property, P::Value});
}

// (g) A box read of a subtree in which a node moves (over [10, 15)), and of one whose parent moves
// (over [30, 35)): the reader runs again where the moving transform does, though no geometry step
// of the subtree varies (a box carries every point through its node's world transform).
TEST(SceneReads, ABoxReadFollowsAMoveInsideItsSubtreeAndOfItsParent) {
  Package s;
  Spans span{s, {}};
  const auto boxed = s.group();
  const auto mover = s.path(boxed, unit_square());
  styled(s, mover);
  s.tween(mover, P::Translation, span(10, 5), constant({0, 0, 0}), constant({1, 0, 0}));
  styled(s, s.path(boxed, unit_square()));
  const auto top = s.group();
  s.tween(top, P::Translation, span(30, 5), constant({0, 0, 0}), constant({0, 1, 0}));
  const auto inner = s.group(top);
  styled(s, s.path(inner, unit_square()));
  const auto r1 = s.path(0, unit_square());
  styled(s, r1);
  s.base(r1, P::Scale, expr({read(s, boxed, C::PointsBox, 3).id, s.b.constant(1).id, s.b.constant(1).id}));
  const auto r2 = s.path(0, unit_square());
  styled(s, r2);
  s.base(r2, P::Translation, expr({read(s, inner, C::AnchorBox, 4).id, s.b.constant(0).id, s.b.constant(0).id}));
  span.finish(kTotal);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("box-of-a-move", *built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  expect_reruns_with(*o, "the reader of a box whose node moves", {r1, Kind::Property, P::Scale},
                     {mover, Kind::Transform});
  expect_reruns_with(*o, "the reader of a box whose parent moves", {r2, Kind::Property, P::Translation},
                     {inner, Kind::Transform});
}

// (h) A world read and a box read in a frame (Read.frame = the row) over an item laid out by key
// poses (frames 0, 15 and 30), and over an item that travels over frames [40, 48): the readers run
// again where the item's transform does (its layout origin, which no property step holds).
TEST(SceneReads, ReadsInAFrameFollowKeyPosesAndTravels) {
  Package s;
  const auto row = s.group();
  s.base(row, P::Translation, constant({0.5, 0, 0}));
  const auto item = s.path(row, unit_square());
  styled(s, item);
  const auto traveller = s.path(row, unit_square());
  styled(s, traveller);
  const auto w = s.path(0, unit_square());
  styled(s, w);
  s.base(w, P::Translation, expr({read(s, item, C::World, 12, P::Translation, false, row).id, s.b.constant(1).id,
                                  s.b.constant(0).id}));
  const auto bx = s.path(0, unit_square());
  styled(s, bx);
  s.base(bx, P::Translation, expr({read(s, item, C::PointsBox, 3, P::Translation, false, row).id,
                                   s.b.constant(-1).id, s.b.constant(0).id}));
  const auto tw = s.path(0, unit_square());
  styled(s, tw);
  s.base(tw, P::Translation, expr({read(s, traveller, C::World, 12, P::Translation, false, row).id,
                                   s.b.constant(2).id, s.b.constant(0).id}));
  const auto tb = s.path(0, unit_square());
  styled(s, tb);
  s.base(tb, P::Scale, expr({read(s, traveller, C::AnchorBox, 3, P::Translation, false, row).id,
                             s.b.constant(1).id, s.b.constant(1).id}));
  s.t().root = s.frames(kTotal);
  auto built = build(s, [&](ir::PackageBuild& pb) {
    for (auto [frame, x] : {std::pair{0, 1.0}, std::pair{15, 2.5}, std::pair{30, -1.0}}) {
      auto box = std::make_unique<S::LayoutBoxT>();
      box->node = item;
      box->frame = frame;
      box->origin = std::make_unique<S::Vec2>(x, 0);
      box->min = std::make_unique<S::Vec2>(x - 0.5, -0.5);
      box->max = std::make_unique<S::Vec2>(x + 0.5, 0.5);
      pb.object().baked->layout.push_back(std::move(box));
    }
    auto travel = std::make_unique<S::LayoutTravelT>();
    travel->node = traveller;
    travel->start = 40;
    travel->end = 48;
    travel->until = 48;
    travel->from = std::make_unique<S::Vec2>(0, 0);
    travel->to = std::make_unique<S::Vec2>(2, 1);
    pb.object().baked->layout_travel.push_back(std::move(travel));
  });
  ASSERT_TRUE(built);
  expect_same("in-a-frame", *built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  expect_reruns_with(*o, "the world reader in a frame over key poses", {w, Kind::Property, P::Translation},
                     {item, Kind::Transform});
  expect_reruns_with(*o, "the box reader in a frame over key poses", {bx, Kind::Property, P::Translation},
                     {item, Kind::Transform});
  expect_reruns_with(*o, "the world reader in a frame over a travel", {tw, Kind::Property, P::Translation},
                     {traveller, Kind::Transform});
  expect_reruns_with(*o, "the box reader in a frame over a travel", {tb, Kind::Property, P::Scale},
                     {traveller, Kind::Transform});
}

// A worker holds one scene whatever its shutter steps (M3d): it copies the resident scene's owned
// nodes once, moves that scene through each frame's shutter steps, and keeps per step only the
// records it wrote there. (Before M3d it copied the scene once per shutter step it needed.)
TEST(SceneReads, AWorkerCopiesTheSceneOnceWhateverItsShutterSteps) {
  Package s;
  Spans span{s, {}};
  const auto t = late_tracker(s, span);
  const auto dot = s.path(0, unit_square());
  styled(s, dot);
  s.base(dot, P::Translation, expr({bend(s, t).id, s.b.constant(0).id, s.b.constant(0).id}));
  span.finish(kTotal);
  auto built = build(s);
  ASSERT_TRUE(built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  for (std::uint32_t steps : {1u, 2u, 8u}) {
    Worker w(o);
    for (std::int64_t f = 0; f < o->duration(); ++f) {
      ir::Diagnostics d;
      ASSERT_TRUE(w.describe(f, {steps}, d)) << messages(d);
    }
    EXPECT_EQ(w.counts().scene_copies, 1u) << steps << " steps";
    EXPECT_EQ(w.counts().frames, std::uint64_t(o->duration()));
    const Worker::StateParts p = w.state_parts();
    EXPECT_EQ(p.step_scenes, 1u) << steps << " steps";
    EXPECT_EQ(p.kept_steps, steps) << steps << " steps: the tween's frames vary within the frame";
  }
}

// A shutter step takes the step before's record of a node that did not move between their instants
// (M3d, Writer::adopt): on a first frame at 8 steps, a node held through the frame is written once and
// taken by the seven steps after, and a node that moves is written at every step; the descriptions
// equal production's and the oracle's under the self-check (this binary's tests run with it on).
TEST(SceneReads, AStepTakesTheRecordsOfTheStepBeforeWhereItsNodeHeld) {
  Package s;
  Spans span{s, {}};
  const auto t = late_tracker(s, span);
  const auto moving = s.path(0, unit_square());
  styled(s, moving);
  s.base(moving, P::Translation, expr({bend(s, t).id, s.b.constant(0).id, s.b.constant(0).id}));
  std::vector<std::uint32_t> held;
  for (int x = 0; x < 3; ++x) {  // each varies early, and holds through the tracker's frames
    const auto h = s.path(0, unit_square());
    styled(s, h);
    s.tween(h, P::Translation, span(2 + x, 10), constant({0, 0, 0}), constant({double(x) + 2, 1, 0}));
    held.push_back(h);
  }
  span.finish(kTotal);
  auto built = build(s);
  ASSERT_TRUE(built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  const std::int64_t f = kFrom + 3;
  ir::Diagnostics d;
  Worker one(o);
  ASSERT_TRUE(one.describe(f, {1}, d)) << messages(d);
  const std::uint64_t made1 = one.counts().records_made;
  Worker eight(o);
  ASSERT_TRUE(eight.describe(f, {8}, d)) << messages(d);
  const std::uint64_t made8 = eight.counts().records_made, adopted8 = eight.counts().records_adopted;
  EXPECT_EQ(made8 + adopted8, 8 * made1) << "every step's list holds every node's records";
  EXPECT_GT(adopted8, 0u);
  // The moving node's records at all eight steps, the held nodes' once.
  ASSERT_EQ((made8 - made1) % 7, 0u) << made8 << " " << made1;
  const std::uint64_t moving_draws = (made8 - made1) / 7;
  EXPECT_GT(moving_draws, 0u);
  EXPECT_EQ(adopted8, 7 * (made1 - moving_draws));
  EXPECT_EQ(eight.counts().scene_copies, 1u);
  // The next frame keeps the held nodes' records at every step and takes nothing from a step before.
  const WorkerCounts before = eight.counts();
  ASSERT_TRUE(eight.describe(f + 1, {8}, d)) << messages(d);
  EXPECT_EQ(eight.counts().records_adopted, before.records_adopted);
  EXPECT_EQ(eight.counts().records_made - before.records_made, 8 * moving_draws);
}

}  // namespace
}  // namespace palladion::scene::test
