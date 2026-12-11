// C3 V1's read-driven variation (the static path, static_path.cpp): a value that reads another
// node through a live read varies within a frame exactly where what it reads moves, not over
// every frame because what it reads has a track at all. Each case holds a tracker (or a parent)
// that moves only over a few frames, a reader of it, and asserts, at 2 and 8 shutter steps of
// every frame, that the reader's step runs again where the source's step does and nowhere else
// (two directions, asserted apart: running again where the source moves keeps the frames right;
// holding where it holds is the saving), and that every frame's snapshot and each shutter step's
// scene are the full evaluation's (the reference path), byte for byte, at 1, 2 and 8 steps.
//
// The DISABLED_ cases measure a package named by $PLD_READVAR_PACKAGE (registration of V1's
// read-varies figure): rerun counts at 8 steps over every frame, the part a read's binding time
// alone causes, and the evaluation time of every frame's shutter steps.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <string>

#include "../src/scene_impl.h"
#include "palladion/eval/morph_bake.h"
#include "palladion/ir/hash.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using C = S::ReadChannel;
using Kind = EvalStep::Kind;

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

/// A ProgressClip: Param 0 is progress, then the current value, then elapsed seconds.
void progress(Package& s, std::uint32_t node, P property, std::uint32_t interval, const std::vector<E>& value) {
  S::ProgressClipT pc;
  pc.value = std::make_unique<S::ExprRefT>();
  for (const E& e : value) pc.value->outputs.push_back(e.id);
  S::ClipContentUnion u;
  u.Set(std::move(pc));
  s.clip(node, property, interval, std::move(u));
}

/// An interval of `length` frames from frame `from`, under a root that runs `total` frames.
struct Spans {
  Package& s;
  std::vector<std::uint32_t> roots;
  std::uint32_t operator()(std::int64_t from, std::int64_t length) {
    const std::uint32_t iv = length == 0 ? s.elastic(0) : s.frames(length);
    roots.push_back(from == 0 ? iv : s.seq({s.frames(from), iv}));
    return iv;
  }
  void finish(std::int64_t total) {
    roots.push_back(s.frames(total));
    s.t().root = s.par(roots);
  }
};

void styled(Package& s, std::uint32_t n) {
  s.base(n, P::FillColor, constant({0.2, 0.4, 0.8}));
  s.base(n, P::FillOpacity, constant({1}));
  s.base(n, P::StrokeWidth, constant({0.05}));
  s.base(n, P::StrokeOpacity, constant({1}));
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

// -- the reference comparison (static_path_test.cpp's, for this file's packages) --

/// Every frame of the scene and two past its end, at 1, 2 and 8 steps: the snapshot and the
/// reference path's are equal, byte for byte, and so are their diagnostics.
void same_as_reference(const std::string& name, const Built& built) {
  auto e = evaluator(built);
  ASSERT_TRUE(e);
  int moving = 0;
  for (std::uint32_t steps : {1u, 2u, 8u})
    for (std::int64_t f = 0; f < e->duration() + 2; ++f) {
      ir::Diagnostics d, r;
      const auto got = e->snapshot(f, steps, d);
      set_static_path(false);
      const auto want = e->snapshot(f, steps, r);
      set_static_path(true);
      ASSERT_EQ(got.has_value(), want.has_value()) << name << " frame " << f << " steps " << steps << "\n"
                                                   << messages(d) << messages(r);
      EXPECT_EQ(messages(d), messages(r)) << name << " frame " << f << " steps " << steps;
      if (!got) continue;
      ASSERT_EQ(*got, *want) << name << " frame " << f << " steps " << steps;
      if (root(*got).overlay()->steps()->size() > 1) ++moving;
    }
  EXPECT_GT(moving, 0) << name;
}

/// The first difference between a scene the static path gives (`a`) and one evaluated in full
/// (`b`), every value compared by its bits; empty when there is none.
std::string scene_difference(const EvaluatedScene& a, const EvaluatedScene& b) {
  auto bits = [](const auto& x, const auto& y) {
    return x.size() == y.size() && std::memcmp(x.data(), y.data(), sizeof(x[0]) * x.size()) == 0;
  };
  auto same_double = [](double x, double y) { return std::bit_cast<std::uint64_t>(x) == std::bit_cast<std::uint64_t>(y); };
  auto same_bounds = [&](const Bounds& x, const Bounds& y) { return bits(x.min, y.min) && bits(x.max, y.max); };
  if (a.nodes.size() != b.nodes.size()) return "node count";
  for (std::size_t i = 0; i < a.nodes.size(); ++i) {
    const EvaluatedNode &x = a.nodes[i], &y = b.nodes[i];
    const std::string at = "node " + std::to_string(i) + ": ";
    for (std::size_t k = 0; k < kPropertyCount; ++k)
      if (!bits(x.properties[k], y.properties[k])) return at + "property " + std::to_string(k);
    if (!bits(x.world, y.world) || !bits(x.local, y.local)) return at + "transform";
    if (x.visible != y.visible || !same_double(x.opacity, y.opacity) || !same_double(x.stroke_scale, y.stroke_scale))
      return at + "paint";
    if (!same_bounds(x.bounds, y.bounds) || !same_bounds(x.local_bounds, y.local_bounds)) return at + "bounds";
    if (x.geometry.kind != y.geometry.kind || x.geometry.resource != y.geometry.resource ||
        !x.geometry.path != !y.geometry.path)
      return at + "geometry";
    if (x.geometry.path && (x.geometry.path->verbs != y.geometry.path->verbs ||
                            !bits(x.geometry.path->points, y.geometry.path->points)))
      return at + "points";
  }
  for (std::size_t r = 0; r < a.reads.size() && r < b.reads.size(); ++r)
    if (a.has_read[r] && (!b.has_read[r] || !same_double(a.reads[r], b.reads[r]))) return "read " + std::to_string(r);
  return {};
}

/// Every frame at 1, 2 and 8 steps: each shutter step's scene as the static path gives it is,
/// bit for bit, the scene evaluated in full at its time; and the snapshots are the reference's.
void expect_bytes(const std::string& name, const Built& built) {
  same_as_reference(name, built);
  auto e = evaluator(built);
  ASSERT_TRUE(e);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  for (std::uint32_t steps : {1u, 2u, 8u})
    for (std::int64_t f = 0; f < e->duration(); ++f) {
      const auto times = e->step_times(f, steps);
      std::vector<EvaluatedScene> fast;
      impl.evaluate_steps(times, fast);
      ASSERT_TRUE(fast.size() == 1 || fast.size() == times.size()) << fast.size();
      for (std::size_t k = 0; k < times.size(); ++k)
        ASSERT_EQ(scene_difference(fast[fast.size() == 1 ? 0 : k], impl.evaluate(times[k])), "")
            << name << " frame " << f << " step " << k << " of " << steps;
    }
}

// -- the rerun list --

/// Whether node `node`'s step (`kind`, and `property` for a Property step) runs again over frame
/// `frame`'s `steps` shutter steps.
bool reruns(const SceneEvaluator& e, std::int64_t frame, std::uint32_t steps, std::uint32_t node, Kind kind,
            P property = P::Translation) {
  const SceneEvaluator::Impl& impl = impl_of(e);
  const auto times = e.step_times(frame, steps);
  for (std::uint32_t k : impl.varying_steps(times.front(), times.back())) {
    const EvalStep& s = impl.order[k];
    if (s.node == node && s.kind == kind && (kind != Kind::Property || s.property == property)) return true;
  }
  return false;
}

struct StepRef {
  std::uint32_t node;
  Kind kind;
  P property = P::Translation;
};

std::string frames_text(const std::vector<std::int64_t>& v) {
  std::string out;
  for (std::int64_t f : v) out += (out.empty() ? "" : ",") + std::to_string(f);
  return out.empty() ? "none" : out;
}

/// At 2 and 8 steps of every frame: `reader` runs again in every frame where `source` does
/// (holds: the static path stays right), and in no other (the saving).
void expect_reruns_with(const SceneEvaluator& e, const std::string& what, StepRef reader, StepRef source) {
  for (std::uint32_t steps : {2u, 8u}) {
    std::vector<std::int64_t> missing, extra;
    for (std::int64_t f = 0; f < e.duration(); ++f) {
      const bool src = reruns(e, f, steps, source.node, source.kind, source.property);
      const bool got = reruns(e, f, steps, reader.node, reader.kind, reader.property);
      if (src && !got) missing.push_back(f);
      if (!src && got) extra.push_back(f);
    }
    EXPECT_TRUE(missing.empty()) << what << " at " << steps
                                 << " steps holds in frames where its source moves: " << frames_text(missing);
    EXPECT_TRUE(extra.empty()) << what << " at " << steps << " steps runs again in " << extra.size()
                               << " frames where its source holds: " << frames_text(extra);
  }
}

/// The tracker's own value moves exactly over the tween's frames (the source of every case).
void expect_tracker_moves_over_tween(const SceneEvaluator& e, std::uint32_t t) {
  for (std::int64_t f = 0; f < e.duration(); ++f)
    EXPECT_EQ(reruns(e, f, 8, t, Kind::Property, P::Value), f >= kFrom && f < kFrom + kLength) << "frame " << f;
}

// (a) A property whose base value reads a tracker tweened only over [40, 50).
TEST(ReadVaries, APropertyReadingATrackerRerunsOnlyWhereItMoves) {
  Package s;
  Spans span{s, {}};
  const auto t = late_tracker(s, span);
  const auto dot = s.path(0, unit_square());
  styled(s, dot);
  s.base(dot, P::Translation, expr({(bend(s, t) + 11.0).id, s.b.constant(0).id, s.b.constant(0).id}));
  span.finish(kTotal);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_bytes("property", *built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  expect_tracker_moves_over_tween(*e, t);
  const StepRef src{t, Kind::Property, P::Value};
  expect_reruns_with(*e, "the reader's Translation", {dot, Kind::Property, P::Translation}, src);
  expect_reruns_with(*e, "the reader's transform", {dot, Kind::Transform}, src);
}

// (b) The geometry of a ParametricCurve, a ParametricSurface and an ExprPath that read it.
TEST(ReadVaries, GeometryReadingATrackerRerunsOnlyWhereItMoves) {
  using PV = S::PathVerb;
  Package s;
  Spans span{s, {}};
  const auto t = late_tracker(s, span);
  const auto cam = s.camera();
  s.base(cam, P::Translation, constant({0, -5, 0}));
  s.light();
  const E x = s.b.param(0);
  const auto plot = s.curve(0, x, bend(s, t) * x * x, 0, 2);  // e4's plot: y = b x^2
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
  expect_bytes("geometry", *built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  expect_tracker_moves_over_tween(*e, t);
  const StepRef src{t, Kind::Property, P::Value};
  expect_reruns_with(*e, "the ParametricCurve's geometry", {plot, Kind::Geometry}, src);
  expect_reruns_with(*e, "the ParametricSurface's geometry", {bowl, Kind::Geometry}, src);
  expect_reruns_with(*e, "the ExprPath's geometry", {path, Kind::Geometry}, src);
}

// (c) A chain: A's Translation reads B's, B's reads the tracker.
TEST(ReadVaries, AChainOfReadsRerunsOnlyWhereTheTrackerMoves) {
  Package s;
  Spans span{s, {}};
  const auto t = late_tracker(s, span);
  const auto b = s.path(0, unit_square());
  styled(s, b);
  s.base(b, P::Translation, expr({(bend(s, t) * 2.0).id, s.b.constant(1).id, s.b.constant(0).id}));
  const auto a = s.path(0, unit_square());
  styled(s, a);
  s.base(a, P::Translation,
         expr({(read(s, b, C::Property, 0) + 1.0).id, s.b.constant(-1).id, s.b.constant(0).id}));
  span.finish(kTotal);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_bytes("chain", *built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  expect_tracker_moves_over_tween(*e, t);
  const StepRef src{t, Kind::Property, P::Value};
  expect_reruns_with(*e, "B's Translation", {b, Kind::Property, P::Translation}, src);
  expect_reruns_with(*e, "A's Translation", {a, Kind::Property, P::Translation}, src);
}

// (d) A source that starts moving inside a frame. The timing solve puts every interval bound on
// the frame grid, so no tween starts between two frames' starts; two sources stand in for one:
// a one-frame tween (it moves only within frame 40's shutter interval), and an ExprClip over
// frames [20, 22) whose value steps at 20 + 7/16 frames, between shutter steps 3 and 4 of 8
// (and inside the second step at 2). The reader runs again wherever its source does: it is
// never held over a frame in which what it reads moves.
TEST(ReadVaries, ASourceMovingWithinAFrameReruns) {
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
  expect_bytes("within-a-frame", *built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  // The sources move inside those frames: their first and last steps' values differ.
  for (auto [node, frame] : {std::pair{quick, std::int64_t(40)}, std::pair{jump, std::int64_t(20)}})
    for (std::uint32_t steps : {2u, 8u}) {
      const auto times = e->step_times(frame, steps);
      EXPECT_NE(impl.evaluate(times.front()).nodes[node][P::Value][0],
                impl.evaluate(times.back()).nodes[node][P::Value][0])
          << "node " << node << " frame " << frame << " at " << steps;
    }
  for (std::uint32_t steps : {2u, 8u}) {
    EXPECT_TRUE(reruns(*e, 40, steps, r1, Kind::Property, P::Translation)) << steps;
    EXPECT_TRUE(reruns(*e, 20, steps, r2, Kind::Property, P::Translation)) << steps;
    for (auto [reader, source] : {std::pair{r1, quick}, std::pair{r2, jump}})
      for (std::int64_t f = 0; f < e->duration(); ++f)
        if (reruns(*e, f, steps, source, Kind::Property, P::Value))
          EXPECT_TRUE(reruns(*e, f, steps, reader, Kind::Property, P::Translation))
              << "reader " << reader << " frame " << f << " at " << steps;
  }
}

// (e) A value with a Time leaf of its own reruns over every frame, its read notwithstanding; a
// captured read in a ProgressClip is fixed over its clip while the tracker it captures moves.
TEST(ReadVaries, OwnTimeRerunsEverywhereAndACaptureHoldsOverItsClip) {
  Package s;
  Spans span{s, {}};
  const auto t = tracker(s);
  s.base(t, P::Value, constant({0, 0}));
  s.tween(t, P::Value, span(5, 40), from_current(), constant({4, 0}));
  const auto own = s.path(0, unit_square());
  styled(s, own);
  s.base(own, P::Translation,
         expr({(bend(s, t) + sin(s.b.time() * 3.0)).id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto caught = s.path(0, unit_square());
  styled(s, caught);
  s.base(caught, P::Translation, constant({0, 2, 0}));
  progress(s, caught, P::Translation, span(10, 20),
           {read(s, t, C::Property, 0, P::Value, true), s.b.param(2), s.b.param(3)});
  span.finish(kTotal);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_bytes("own-time-and-capture", *built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::uint32_t steps : {2u, 8u})
    for (std::int64_t f = 0; f < e->duration(); ++f) {
      EXPECT_TRUE(reruns(*e, f, steps, own, Kind::Property, P::Translation)) << "frame " << f << " at " << steps;
      if (f >= 10 && f < 30)
        EXPECT_FALSE(reruns(*e, f, steps, caught, Kind::Property, P::Translation))
            << "frame " << f << " at " << steps;
    }
}

// (f) A World read of a node under a moving parent, and a box read of a subtree holding a curve
// whose coordinates read the tracker.
TEST(ReadVaries, WorldAndBoxReadsRerunOnlyWhereTheirSourceMoves) {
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
  const auto sq = s.path(boxed, unit_square());
  styled(s, sq);
  const auto sizer = s.path(0, unit_square());
  styled(s, sizer);
  s.base(sizer, P::Scale, expr({read(s, boxed, C::PointsBox, 4).id, s.b.constant(1).id, s.b.constant(1).id}));
  span.finish(kTotal);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_bytes("world-and-box", *built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  expect_tracker_moves_over_tween(*e, t);
  for (std::int64_t f = 0; f < e->duration(); ++f)  // the parent moves over [20, 25) alone
    EXPECT_EQ(reruns(*e, f, 8, child, Kind::Transform), f >= 20 && f < 25) << "frame " << f;
  expect_reruns_with(*e, "the World reader's Translation", {watcher, Kind::Property, P::Translation},
                     {child, Kind::Transform});
  expect_reruns_with(*e, "the box reader's Scale", {sizer, Kind::Property, P::Scale}, {t, Kind::Property, P::Value});
}

// -- the measurement ($PLD_READVAR_PACKAGE; registration of V1's read-varies figure) --

using Span = std::pair<std::int64_t, std::int64_t>;

/// static_path.cpp's clips_vary, for the replica below.
bool clips_vary(const SceneEvaluator::Impl::StaticPlan::Track& tr, Span span) {
  const auto bound = std::upper_bound(tr.bounds.begin(), tr.bounds.end(), span.first);
  if (bound != tr.bounds.end() && *bound <= span.second) return true;
  auto moving = std::upper_bound(tr.moving.begin(), tr.moving.end(), span.first,
                                 [](std::int64_t t, const auto& run) { return t < run.first; });
  return moving != tr.moving.begin() && span.first < std::prev(moving)->second;
}

/// A replica of static_path.cpp's varies over a frame's span, whose time flags (a property's
/// base value, a curve's, a surface's or an ExprPath's) are taken as they are (`own_only`
/// false: the replica must give varying_steps' list, which the measurement checks) or only
/// where the expression has a Time leaf of its own, time through a read dropped (`own_only`:
/// what would vary if no read carried time). Clips are taken as they are in both.
struct Replica {
  const SceneEvaluator::Impl& e;
  std::vector<NodeFacts> facts;  // binding times of the graph, reads as leaves
  explicit Replica(const SceneEvaluator::Impl& impl) : e(impl) {
    std::string error;
    facts = validate(e.graph, std::uint32_t(e.inputs.size()), error);
    EXPECT_EQ(error, "");
  }
  bool own_time(const flatbuffers::Vector<std::uint32_t>* outputs) const {
    if (!outputs) return true;  // unknown: taken as its own
    for (std::uint32_t o : *outputs)
      if (o >= facts.size() || facts[o].has_time) return true;
    return false;
  }
  bool own_time(std::initializer_list<std::uint32_t> outputs) const {
    for (std::uint32_t o : outputs)
      if (o >= facts.size() || facts[o].has_time) return true;
    return false;
  }
  /// Whether a property's base value has a Time leaf of its own (true where it is not an
  /// expression of the package's: whatever set it, it is not a read's time).
  bool base_own_time(std::uint32_t node, P property) const {
    const auto* props = e.pkg->composition()->nodes()->Get(node)->properties();
    if (props)
      for (const auto* p : *props)
        if (p->id() == property) {
          const auto* ref = p->value_as_ExprRef();
          return ref ? own_time(ref->outputs()) : true;
        }
    return true;
  }
  bool geometry_own_time(std::uint32_t node) const {
    const S::Node* n = e.pkg->composition()->nodes()->Get(node);
    if (const auto* path = n->kind_as_Path2D()) {
      if (const auto* c = path->source_as_ParametricCurve()) return own_time({c->x(), c->y()});
      if (const auto* x = path->source_as_ExprPath()) return own_time(x->points() ? x->points()->outputs() : nullptr);
    }
    if (const auto* sf = n->kind_as_Surface())
      if (const auto* ps = sf->source_as_ParametricSurface()) return own_time({ps->x(), ps->y(), ps->z()});
    return true;
  }
  /// Whether step `step`'s own inputs vary over the span; `read_time` is set where its time
  /// flag holds by a read's time alone.
  bool own_varies(const EvalStep& step, Span span, bool own_only, bool* read_time) const {
    const NodePrep& p = e.nodes[step.node];
    switch (step.kind) {
      case Kind::Property: {
        if (step.property == P::Geometry) return false;
        const std::int32_t t = p.track[std::size_t(step.property)];
        bool time = p.base[std::size_t(step.property)].time;
        if (time && !base_own_time(step.node, step.property)) {
          if (read_time) *read_time = true;
          if (own_only) time = false;
        }
        return time || (t >= 0 && clips_vary(e.static_plan.tracks[std::size_t(t)], span));
      }
      case Kind::Transform: {
        if (p.layout.size() > 1) {
          auto pose = [&](std::int64_t t) {
            return std::upper_bound(p.layout.begin(), p.layout.end(), e.grid.frame_at(t),
                                    [](std::int64_t f, const auto& box) { return f < box.first; });
          };
          if (pose(span.first) != pose(span.second)) return true;
        }
        if (!p.travels.empty()) {
          const std::int64_t f0 = e.grid.frame_at(span.first), f1 = e.grid.frame_at(span.second);
          auto tr = std::upper_bound(p.travels.begin(), p.travels.end(), f0,
                                     [](std::int64_t f, const NodePrep::Travel& x) { return f < x.until; });
          if (tr != p.travels.end() && tr->start <= f1) return true;
        }
        return false;
      }
      case Kind::Paint:
        return false;
      case Kind::Geometry: {
        bool time = (p.curve && p.curve_time) || (p.surface && p.surface_time) || p.expr_path_time;
        if (time && !geometry_own_time(step.node)) {
          if (read_time) *read_time = true;
          if (own_only) time = false;
        }
        if (time) return true;
        const std::int32_t w = p.track[std::size_t(P::Geometry)];
        return w >= 0 && clips_vary(e.static_plan.tracks[std::size_t(w)], span);
      }
    }
    return true;
  }
  struct Flags {
    std::uint32_t properties = 0;
    bool transform = false, paint = false;
    bool has(P p) const { return properties & (1u << std::uint32_t(p)); }
    bool any(std::initializer_list<P> ids) const {
      for (P p : ids)
        if (has(p)) return true;
      return false;
    }
  };
  std::vector<std::uint32_t> steps(Span span, bool own_only) const {
    std::vector<Flags> flags(e.nodes.size());
    std::vector<std::uint32_t> out;
    for (std::uint32_t s = 0; s < e.order.size(); ++s) {
      const EvalStep& step = e.order[s];
      const NodePrep& p = e.nodes[step.node];
      Flags& v = flags[step.node];
      const Flags* parent = p.parent >= 0 ? &flags[std::size_t(p.parent)] : nullptr;
      bool vary = own_varies(step, span, own_only, nullptr);
      switch (step.kind) {
        case Kind::Property:
          if (p.morph && is_morph_style(step.property)) vary = vary || v.has(P::MorphProgress);
          if (vary) v.properties |= 1u << std::uint32_t(step.property);
          break;
        case Kind::Transform:
          vary = vary || v.any({P::Translation, P::Rotation, P::Angle, P::Scale, P::Choice}) ||
                 (parent && parent->transform);
          v.transform = vary;
          break;
        case Kind::Paint:
          vary = vary || v.any({P::Visible, P::Opacity, P::StrokeScale}) || (parent && parent->paint);
          v.paint = vary;
          break;
        case Kind::Geometry:
          vary = vary || (v.transform && p.curve) ||
                 v.any({P::TrimStart, P::TrimEnd, P::DashOffset, P::MorphProgress, P::Geometry, P::Choice});
          break;
      }
      if (vary) out.push_back(s);
    }
    return out;
  }
};

const char* package_path() { return std::getenv("PLD_READVAR_PACKAGE"); }

struct Loaded {
  std::vector<std::uint8_t> bytes;
  std::optional<ir::Container> container;
  std::optional<SceneEvaluator> e;
};
std::unique_ptr<Loaded> load() {
  const char* path = package_path();
  if (!path) {
    ADD_FAILURE() << "PLD_READVAR_PACKAGE names no package";
    return nullptr;
  }
  auto out = std::make_unique<Loaded>();
  std::string error;
  auto bytes = ir::read_file(path, error);
  if (!bytes) {
    ADD_FAILURE() << error;
    return nullptr;
  }
  out->bytes = std::move(*bytes);
  ir::Diagnostics d;
  out->container = ir::parse_container(out->bytes, ir::Verify::Full, d);
  if (!out->container) {
    ADD_FAILURE() << messages(d);
    return nullptr;
  }
  out->e = SceneEvaluator::create(*out->container, d);
  if (!out->e) {
    ADD_FAILURE() << messages(d);
    return nullptr;
  }
  return out;
}

/// Per frame at 8 steps: F (frames whose rerun list is non-empty), R (steps rerun), and the
/// read-driven part of R (steps in the list that the replica without a read's time leaves
/// out). With the frames' values: the read-driven steps' live reads taken in full at each of
/// the 8 times, and whether any changes within the frame ("moves"); F_ideal and R_ideal count
/// a frame's read-driven steps only where one does (what a fix could reach at best, by value).
/// And the share: the nodes holding a value whose time comes through a read alone, and the
/// frames in which one of them is visible. The replica follows the head the figure was first
/// taken at (faf7a5ff); `replica_differs` counts the frames whose rerun list it does not give
/// (0 there). After a change to the static path, F and R stay the evaluator's own; the
/// read-driven columns are the replica's and are read against the before-figure only.
TEST(ReadVariesMeasure, DISABLED_Counts) {
  auto l = load();
  ASSERT_TRUE(l);
  const SceneEvaluator& e = *l->e;
  const SceneEvaluator::Impl& impl = impl_of(e);
  const Replica rep(impl);
  // The nodes whose value reads time through a read alone, and those steps.
  std::set<std::uint32_t> read_nodes;
  std::map<std::pair<Kind, P>, int> read_step_kinds;
  for (const EvalStep& step : impl.order) {
    bool rt = false;
    rep.own_varies(step, {0, 0}, false, &rt);
    if (rt) {
      read_nodes.insert(step.node);
      ++read_step_kinds[{step.kind, step.kind == Kind::Property ? step.property : P::Translation}];
    }
  }
  std::int64_t F = 0, R = 0, R_read = 0, F_read = 0, F_ideal = 0, R_ideal = 0, F_moves = 0;
  std::int64_t node_frames_visible = 0, frames_with_visible = 0, replica_differs = 0;
  std::map<std::uint32_t, std::int64_t> read_driven_by_node;
  const std::int64_t frames = e.duration();
  for (std::int64_t f = 0; f < frames; ++f) {
    const auto times = e.step_times(f, 8);
    const Span span{times.front(), times.back()};
    const auto real = impl.varying_steps(span.first, span.second);
    replica_differs += rep.steps(span, false) != real;
    const auto own = rep.steps(span, true);
    std::vector<std::uint32_t> driven;
    std::set_difference(real.begin(), real.end(), own.begin(), own.end(), std::back_inserter(driven));
    F += !real.empty();
    R += std::int64_t(real.size());
    R_read += std::int64_t(driven.size());
    F_read += !driven.empty();
    for (std::uint32_t s : driven) ++read_driven_by_node[impl.order[s].node];
    bool moves = false;
    const EvaluatedScene first = impl.evaluate(times.front());
    if (!driven.empty()) {
      std::set<std::uint32_t> reads;
      for (std::uint32_t s : driven) reads.insert(impl.order[s].reads.begin(), impl.order[s].reads.end());
      for (std::size_t k = 1; k < times.size() && !moves; ++k) {
        const EvaluatedScene at = impl.evaluate(times[k]);
        for (std::uint32_t r : reads)
          if (std::bit_cast<std::uint64_t>(at.reads[r]) != std::bit_cast<std::uint64_t>(first.reads[r])) moves = true;
      }
    }
    F_moves += moves;
    const std::int64_t r_ideal = std::int64_t(own.size()) + (moves ? std::int64_t(driven.size()) : 0);
    R_ideal += r_ideal;
    F_ideal += r_ideal > 0;
    int visible = 0;
    for (std::uint32_t n : read_nodes)
      if (first.nodes[n].visible && first.nodes[n].opacity > 0) ++visible;
    node_frames_visible += visible;
    frames_with_visible += visible > 0;
  }
  std::printf("readvar-counts %s frames=%lld F=%lld R=%lld R_read=%lld F_read=%lld F_moves=%lld F_ideal=%lld "
              "R_ideal=%lld read_nodes=%zu node_frames_visible=%lld frames_with_visible=%lld replica_differs=%lld\n",
              package_path(), (long long)frames, (long long)F, (long long)R, (long long)R_read, (long long)F_read,
              (long long)F_moves, (long long)F_ideal, (long long)R_ideal, read_nodes.size(),
              (long long)node_frames_visible, (long long)frames_with_visible, (long long)replica_differs);
  for (const auto& [k, n] : read_step_kinds)
    std::printf("readvar-step kind=%d property=%d steps=%d\n", int(k.first), int(k.second), n);
  for (const auto& [node, n] : read_driven_by_node) {
    const S::Node* nd = impl.pkg->composition()->nodes()->Get(node);
    std::printf("readvar-node %u %s key=%s read_driven_reruns=%lld\n", node,
                nd->type_name() ? nd->type_name()->c_str() : "", nd->key() ? nd->key()->c_str() : "",
                (long long)n);
  }
}

/// Evaluation time of every frame's shutter steps (Impl::evaluate_steps, the static path's
/// evaluation that SceneEvaluator::snapshot runs) and, for context, of every frame's snapshot
/// (evaluation, overlay comparison and serialization): one pass dropped, then 7; per pass the
/// mean per frame. Prints the 7 and their median and range. $PLD_READVAR_STEPS sets the shutter
/// steps (8 when unset); $PLD_READVAR_HELD=1 times only the frames whose rerun list at 8 steps
/// is empty (the same frames at any step count), so a held frame at 8 steps can be read
/// against the same frame at 1.
TEST(ReadVariesMeasure, DISABLED_Time) {
  auto l = load();
  ASSERT_TRUE(l);
  const SceneEvaluator& e = *l->e;
  const SceneEvaluator::Impl& impl = impl_of(e);
  const char* steps_env = std::getenv("PLD_READVAR_STEPS");
  const std::uint32_t steps = steps_env ? std::uint32_t(std::strtoul(steps_env, nullptr, 10)) : 8u;
  ASSERT_GE(steps, 1u);
  const char* held_env = std::getenv("PLD_READVAR_HELD");
  const bool held_only = held_env && std::string(held_env) == "1";
  std::vector<std::int64_t> frames;
  for (std::int64_t f = 0; f < e.duration(); ++f) {
    if (held_only) {
      const auto times = e.step_times(f, 8);
      if (!impl.varying_steps(times.front(), times.back()).empty()) continue;
    }
    frames.push_back(f);
  }
  ASSERT_FALSE(frames.empty());
  using Clock = std::chrono::steady_clock;
  auto passes = [&](const char* what, const std::function<void(std::int64_t)>& frame) {
    std::vector<double> us;
    for (int pass = 0; pass < 8; ++pass) {
      const auto t0 = Clock::now();
      for (std::int64_t f : frames) frame(f);
      const double per = std::chrono::duration<double, std::micro>(Clock::now() - t0).count() / double(frames.size());
      if (pass > 0) us.push_back(per);
    }
    std::string list;
    for (double x : us) list += (list.empty() ? "" : ",") + std::to_string(x);
    std::vector<double> sorted = us;
    std::sort(sorted.begin(), sorted.end());
    std::printf("readvar-time %s %s steps=%u %s frames=%zu median_us=%.1f min_us=%.1f max_us=%.1f passes=%s\n",
                package_path(), what, steps, held_only ? "held" : "all", frames.size(), sorted[sorted.size() / 2],
                sorted.front(), sorted.back(), list.c_str());
  };
  std::vector<EvaluatedScene> out;
  passes("evaluate_steps", [&](std::int64_t f) {
    const auto times = e.step_times(f, steps);
    impl.evaluate_steps(times, out);
  });
  passes("snapshot", [&](std::int64_t f) {
    ir::Diagnostics d;
    const auto s = e.snapshot(f, steps, d);
    ASSERT_TRUE(s) << messages(d);
  });
}

}  // namespace
}  // namespace palladion::eval::test
