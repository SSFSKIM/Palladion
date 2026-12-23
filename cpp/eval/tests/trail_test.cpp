// StepTrail (C3 V7, trail.h) on packages built through K1's stages: the binding test (the
// polyline is the track's samples joined by the member's rule, byte for byte), the range rule
// by integer Flicks at the non-exact k/n cases, keep across clips and gaps, the head point as the
// holder's playback value, a whole trail by its hash and a partial one inline, both boxes, the
// static path, K5.d's switch, and every refusal by its code.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "../src/scene_impl.h"
#include "palladion/eval/trail.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using V = S::PathVerb;

/// A scene of a hidden holder (a Tracker) whose Value is stepped over clips placed by their first
/// frame, and StepTrail nodes drawing that track.
struct Trails {
  Package s;
  std::vector<std::uint32_t> roots;
  std::uint32_t holder = 0;

  explicit Trails(std::int64_t num = 60, std::int64_t den = 1) : s(num, den) {
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    holder = s.add(std::move(k), 0, "Tracker");
    s.base(holder, P::Value, constant({0.25, -0.5}));
  }
  E p(std::uint32_t i) { return s.b.param(i); }
  E c(double v) { return s.b.constant(v); }
  /// An interval of `length` frames from frame `from`.
  std::uint32_t span(std::int64_t from, std::int64_t length) {
    const std::uint32_t iv = s.frames(length);
    roots.push_back(from == 0 ? iv : s.seq({s.frames(from), iv}));
    return iv;
  }
  void finish(std::int64_t total) {
    roots.push_back(s.frames(total));
    s.t().root = s.par(roots);
  }
  /// The holder stepped over `iv`: x moves on by the frame period plus 1/8 of its progress, y halves
  /// toward progress, so every sample differs (no libm: the same bits on every host).
  std::uint32_t step(std::uint32_t iv, E x = {}, E y = {}) {
    if (x.id == kNone) x = p(1) + p(4) + 0.125 * p(0);
    if (y.id == kNone) y = 0.5 * p(2) + p(0);
    return s.step(holder, P::Value, iv, {x.id, y.id});
  }
  std::uint32_t track() const {
    for (std::uint32_t t = 0; t < s.pkg->composition->tracks.size(); ++t)
      if (s.pkg->composition->tracks[t]->node == holder) return t;
    return kNone;
  }
  std::uint32_t trail(std::uint32_t keep = 0, std::uint32_t parent = 0, std::optional<std::uint32_t> track = {}) {
    S::StepTrailT st;
    st.track = track ? *track : this->track();
    st.keep = keep;
    S::Path2DT path;
    path.source.Set(std::move(st));
    S::NodeKindUnion k;
    k.Set(std::move(path));
    const std::uint32_t n = s.add(std::move(k), parent, "TracedPath");
    s.base(n, P::StrokeColor, constant({1, 1, 0}));
    s.base(n, P::StrokeOpacity, constant({1}));
    s.base(n, P::StrokeWidth, constant({0.04}));
    return n;
  }
  std::uint32_t read(std::uint32_t node, S::ReadChannel channel, std::uint32_t component = 0) {
    auto r = std::make_unique<S::ReadT>();
    r->node = node;
    r->channel = channel;
    r->property = P::Translation;
    r->component = component;
    s.pkg->composition->reads.push_back(std::move(r));
    return std::uint32_t(s.pkg->composition->reads.size() - 1);
  }
};

ir::Diagnostics build_fails(Trails& f) {
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(f.s.wire(), d));
  return d;
}

const S::ScenePackage& pkg_of(const Built& b) { return *b.container->package(); }

const NodeGeometry& geometry_at(const SceneEvaluator& e, std::uint32_t node, std::int64_t t,
                                std::vector<EvaluatedScene>& keep) {
  keep.push_back(e.evaluate(t));
  return keep.back().nodes[node].geometry;
}

bool same_bits(double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); }

// -- the binding test ---------------------------------------------------------------------------

TEST(StepTrail, PolylineIsTheTracksSamplesJoinedByTheMembersRule) {
  Trails f;
  const std::uint32_t a = f.span(2, 5), b = f.span(10, 4), c = f.span(14, 3);  // a gap, then back to back
  f.step(a);
  f.step(b);
  f.step(c);
  const std::uint32_t trail = f.trail();
  f.finish(20);
  auto built = build(f.s);
  ASSERT_TRUE(built);
  // The samples of each clip in time order, from the package's own step rows: samples 1.., x and y,
  // the first point doubled, a PathData of one MoveTo then LineTos as the build writes resources.
  const S::ScenePackage& pkg = pkg_of(*built);
  std::vector<double> points;
  for (std::uint32_t clip = 0; clip < 3; ++clip) {
    const S::BakedTrackData* data = nullptr;
    for (const S::BakedTrack* r : *pkg.baked()->tracks())
      if (r->track() == f.track() && r->clip() == clip)
        data = flatbuffers::GetRoot<S::BakedTrackData>(built->container->resource(r->data()->index()).data());
    ASSERT_TRUE(data);
    for (std::uint32_t j = 1; j < data->values()->size() / data->dims(); ++j)
      for (std::uint32_t k = 0; k < 2; ++k) points.push_back(data->values()->Get(j * data->dims() + k));
  }
  ASSERT_EQ(points.size(), 2u * (5 + 4 + 3));
  points.insert(points.begin(), {points[0], points[1]});
  std::vector<V> verbs(points.size() / 2, V::LineTo);
  verbs[0] = V::MoveTo;
  const std::vector<std::uint8_t> expected = path_data(verbs, points);
  const auto* rows = pkg.baked()->trails();
  ASSERT_TRUE(rows);
  ASSERT_EQ(rows->size(), 1u);
  EXPECT_EQ(rows->Get(0)->node(), trail);
  const auto bytes = built->container->resource(rows->Get(0)->path()->index());
  EXPECT_EQ(std::vector<std::uint8_t>(bytes.begin(), bytes.end()), expected);
}

TEST(StepTrail, TrailsAreSortedByNodeAndShareAPolylineByHash) {
  Trails f;
  const std::uint32_t a = f.span(0, 6);
  f.step(a);
  const std::uint32_t first = f.trail(0), second = f.trail(2);
  f.finish(8);
  auto built = build(f.s);
  ASSERT_TRUE(built);
  const auto* rows = pkg_of(*built).baked()->trails();
  ASSERT_EQ(rows->size(), 2u);
  EXPECT_EQ(rows->Get(0)->node(), first);
  EXPECT_EQ(rows->Get(1)->node(), second);
  // The same points: one resource, by hash.
  const auto& res = built->container->resources;
  EXPECT_EQ(res[rows->Get(0)->path()->index()].hash, res[rows->Get(1)->path()->index()].hash);
}

// -- the range ----------------------------------------------------------------------------------

/// Every k of an n-frame clip, by integer Flicks: k samples at frame start + k, k - 1 one Flick
/// before it, k with a head point half a frame after it; and the whole trail from its end on.
void range_rule(std::int64_t num, std::int64_t den, std::int64_t n) {
  Trails f(num, den);
  const std::int64_t from = 3;
  const std::uint32_t a = f.span(from, n);
  f.step(a);
  const std::uint32_t trail = f.trail();
  f.finish(n + from + 2);
  auto built = build(f.s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const FrameGrid& g = e->grid();
  const TrailPrep& prep = *impl_of(*e).nodes[trail].trail;
  ASSERT_EQ(prep.total, std::uint64_t(n));
  for (std::int64_t k = 0; k <= n + 1; ++k) {
    const std::int64_t t = g.frame_start(from + k);
    const auto at = trail_range(prep, t);
    const std::uint64_t want = std::uint64_t(std::min(k, n));
    if (want == 0) {
      EXPECT_FALSE(at) << k;
    } else {
      ASSERT_TRUE(at) << k;
      EXPECT_EQ(at->first, 1u);
      EXPECT_EQ(at->last, want) << "n " << n << ", k " << k;
      EXPECT_FALSE(at->head);
      EXPECT_EQ(at->whole(), k >= n);
    }
    if (k >= 1 && k <= n) {
      const auto before = trail_range(prep, t - 1);
      EXPECT_EQ(before ? before->last : 0, std::uint64_t(k - 1)) << "n " << n << ", k " << k;
    }
    if (k >= 1 && k < n) {
      const auto mid = trail_range(prep, t + (g.frame_start(from + k + 1) - t) / 2);
      ASSERT_TRUE(mid);
      EXPECT_EQ(mid->last, std::uint64_t(k));
      EXPECT_TRUE(mid->head);
    }
  }
  // What the evaluated node carries is that range.
  std::vector<EvaluatedScene> keep;
  const NodeGeometry& g7 = geometry_at(*e, trail, g.frame_start(from + 7), keep);
  EXPECT_EQ(g7.kind, NodeGeometry::Kind::Trail);
  EXPECT_EQ(g7.last, 7u);
  EXPECT_EQ(g7.resource, prep.resource);
}

TEST(StepTrail, RangeIsExactByIntegerFlicksAt599Frames) { range_rule(60, 1, 599); }
TEST(StepTrail, RangeIsExactByIntegerFlicksAt3599Frames) { range_rule(60, 1, 3599); }
TEST(StepTrail, RangeIsExactByIntegerFlicksAtNtscRate) { range_rule(30000, 1001, 599); }

TEST(StepTrail, KeepCountsSamplesAcrossClipsAndGaps) {
  Trails f;
  const std::uint32_t a = f.span(2, 5), b = f.span(10, 4);  // frames [2, 7) and [10, 14)
  f.step(a);
  f.step(b);
  const std::uint32_t trail = f.trail(3);
  f.finish(18);
  auto built = build(f.s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const TrailPrep& prep = *impl_of(*e).nodes[trail].trail;
  auto at = [&](std::int64_t frame, std::int64_t plus = 0) { return trail_range(prep, e->grid().frame_start(frame) + plus); };
  struct Want {
    std::int64_t frame;
    std::uint64_t first, last;
  };
  EXPECT_FALSE(at(0));
  EXPECT_FALSE(at(2));                 // the clip's start: sample 0 is not the trail's
  EXPECT_FALSE(at(2, 1));              // nothing reached: not even a head
  for (const Want& w : {Want{3, 1, 1}, Want{4, 1, 2}, Want{5, 1, 3}, Want{6, 2, 4}, Want{7, 3, 5}, Want{8, 3, 5},
                        Want{9, 3, 5}, Want{10, 3, 5}, Want{11, 4, 6}, Want{12, 5, 7}, Want{14, 7, 9}, Want{17, 7, 9}}) {
    const auto r = at(w.frame);
    ASSERT_TRUE(r) << w.frame;
    EXPECT_EQ(r->first, w.first) << w.frame;
    EXPECT_EQ(r->last, w.last) << w.frame;
    EXPECT_FALSE(r->head) << w.frame;  // frame starts, and the gap holds
  }
  // In the gap, between frame starts: held, no head.
  EXPECT_FALSE(at(8, 100)->head);
  // At a shutter step inside the second clip's first frame: the head, from the first clip's end.
  const auto inside = at(10, e->grid().frame_start(1) / 2);
  ASSERT_TRUE(inside);
  EXPECT_EQ(inside->last, 5u);
  EXPECT_TRUE(inside->head);
  // Segment 6 joins the first clip's last sample to the second's first: the gap is one segment.
  const auto path = materialise_trail(*at(11));
  ASSERT_EQ(path->verbs.size(), 4u);  // points 3..6
  EXPECT_EQ(path->points[2 * 2], prep.points[2 * 5]);
  EXPECT_EQ(path->points[2 * 3], prep.points[2 * 6]);
}

TEST(StepTrail, HeadPointIsTheHoldersPlaybackValue) {
  Trails f;
  const std::uint32_t a = f.span(1, 9);
  f.step(a);
  const std::uint32_t trail = f.trail();
  f.finish(12);
  auto built = build(f.s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const FrameGrid& g = e->grid();
  const std::int64_t F = g.frame_start(1);
  for (std::int64_t frame = 2; frame < 10; ++frame)
    for (std::int64_t part : {F / 7, F / 2, F - 1}) {
      const std::int64_t t = g.frame_start(frame) + part;
      const EvaluatedScene sc = e->evaluate(t);
      const NodeGeometry& gt = sc.nodes[trail].geometry;
      ASSERT_TRUE(gt.head) << frame;
      EXPECT_TRUE(same_bits(gt.head_point[0], sc.nodes[f.holder][P::Value][0])) << frame << " " << part;
      EXPECT_TRUE(same_bits(gt.head_point[1], sc.nodes[f.holder][P::Value][1])) << frame << " " << part;
      // And the function N1 calls gives the same range.
      const auto r = trail_range(impl_of(*e), sc.nodes[trail], trail, t);
      ASSERT_TRUE(r);
      EXPECT_EQ(r->last, gt.last);
      EXPECT_TRUE(same_bits((*r->head)[0], gt.head_point[0]));
    }
}

// -- drawing ------------------------------------------------------------------------------------

TEST(StepTrail, WholeTrailIsDrawnByItsHashAndAPartialOneInline) {
  Trails f;
  const std::uint32_t a = f.span(1, 6);
  f.step(a);
  const std::uint32_t trail = f.trail();
  f.finish(10);
  auto built = build(f.s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const TrailPrep& prep = *impl_of(*e).nodes[trail].trail;
  // The snapshot's bytes, and its draws per step, which point into them (so the bytes are held).
  auto draws = [&](std::int64_t frame, std::uint32_t steps) {
    auto bytes = std::make_shared<const std::vector<std::uint8_t>>(snapshot_of(*e, frame, steps));
    std::vector<std::vector<const S::Draw2D*>> out;
    for (const S::OverlayStep* st : *root(*bytes).overlay()->steps()) {
      out.emplace_back();
      if (st->draws())
        for (const S::Draw2D* d : *st->draws()) out.back().push_back(d);
    }
    return std::pair(std::move(bytes), std::move(out));
  };
  {  // before the first sample: nothing
    const auto [bytes, steps] = draws(1, 1);
    EXPECT_TRUE(steps[0].empty());
  }
  {  // finished: by its resource's hash
    const auto [bytes, steps] = draws(8, 4);
    ASSERT_EQ(steps.size(), 1u);  // held over the frame
    ASSERT_EQ(steps[0].size(), 1u);
    const S::PathGeometry* g = steps[0][0]->geometry_as_PathGeometry();
    ASSERT_TRUE(g);
    EXPECT_EQ(std::memcmp(g->path()->bytes()->data(), prep.resource.bytes.data(), 32), 0);
  }
  {  // inside: inline at every step, each the materialised range narrowed, the later ones with a head
    const auto [bytes, steps] = draws(4, 4);
    ASSERT_EQ(steps.size(), 4u);
    const auto times = e->step_times(4, {4});
    for (std::size_t k = 0; k < 4; ++k) {
      ASSERT_EQ(steps[k].size(), 1u);
      const S::InlinePath* g = steps[k][0]->geometry_as_InlinePath();
      ASSERT_TRUE(g) << k;
      const S::InlinePathT want = narrowed_path(*materialise_trail(*trail_range(prep, times[k])));
      ASSERT_EQ(g->verbs()->size(), want.verbs.size()) << k;
      EXPECT_EQ(g->verbs()->size(), k == 0 ? 4u : 5u);  // points 0..3, then the head
      for (std::size_t j = 0; j < want.points.size(); ++j) {
        EXPECT_EQ(g->points()->Get(j)->x(), want.points[j].x());
        EXPECT_EQ(g->points()->Get(j)->y(), want.points[j].y());
      }
      // The head point narrowed alone is the path's last point.
      if (k > 0) {
        const auto r = trail_range(prep, times[k]);
        const S::Vec2f head = narrowed_point((*r->head)[0], (*r->head)[1]);
        EXPECT_EQ(head.x(), want.points.back().x());
        EXPECT_EQ(head.y(), want.points.back().y());
      }
    }
  }
}

TEST(StepTrail, StaticPathRerunsTheTrailOnlyWhileAClipRuns) {
  Trails f;
  const std::uint32_t a = f.span(2, 4), b = f.span(9, 3);
  f.step(a);
  f.step(b);
  const std::uint32_t trail = f.trail(2);
  f.finish(15);
  auto built = build(f.s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  std::size_t geometry_step = impl.order.size();
  for (std::size_t s = 0; s < impl.order.size(); ++s)
    if (impl.order[s].node == trail && impl.order[s].kind == EvalStep::Kind::Geometry) geometry_step = s;
  ASSERT_LT(geometry_step, impl.order.size());
  for (std::int64_t frame = 0; frame < 15; ++frame) {
    const auto times = e->step_times(frame, {8});
    const auto steps = impl.varying_steps(times.front(), times.back());
    const bool varies = std::find(steps.begin(), steps.end(), geometry_step) != steps.end();
    const bool inside = (frame >= 2 && frame < 6) || (frame >= 9 && frame < 12);
    EXPECT_EQ(varies, inside) << frame;
  }
  // The static path writes what the reference path writes, every frame at 1 and at 8 steps.
  for (std::uint32_t steps : {1u, 8u})
    for (std::int64_t frame = 0; frame < 15; ++frame) {
      const auto fast = snapshot_of(*e, frame, steps);
      set_static_path(false);
      const auto reference = snapshot_of(*e, frame, steps);
      set_static_path(true);
      EXPECT_EQ(fast, reference) << frame << " at " << steps;
    }
}

TEST(StepTrail, StaticPathMatchesAFullEvaluationForAStationaryHead) {
  // A constant step: the holder stands still, so the trail only adds repeated points, and the
  // static path must rerun it all the same (K1.e: the same bytes as a full evaluation). Two clips
  // with a gap between them, and frames past the end.
  Trails f;
  const std::uint32_t a = f.span(1, 5), b = f.span(9, 4);
  f.step(a, f.c(0.5), f.c(-0.25));
  f.step(b, f.c(0.5), f.c(-0.25));
  const std::uint32_t trail = f.trail();
  f.finish(18);
  auto built = build(f.s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  // What static_path.cpp's line rests on: no clip of a trail's track holds its value.
  const SceneEvaluator::Impl& impl = impl_of(*e);
  const TrailPrep& prep = *impl.nodes[trail].trail;
  ASSERT_EQ(impl.tracks[prep.track].clips.size(), 2u);
  for (const ClipEval& c : impl.tracks[prep.track].clips) EXPECT_FALSE(c.holds);
  for (std::uint32_t steps : {1u, 3u, 8u})
    for (std::int64_t frame = 0; frame < 18; ++frame) {
      const auto fast = snapshot_of(*e, frame, steps);
      set_static_path(false);
      const auto reference = snapshot_of(*e, frame, steps);
      set_static_path(true);
      EXPECT_EQ(fast, reference) << frame << " at " << steps;
    }
  // And it grows while the clips run: frame 13 draws more segments than frame 3.
  std::vector<EvaluatedScene> keep;
  EXPECT_LT(geometry_at(*e, trail, e->grid().frame_start(3), keep).last,
            geometry_at(*e, trail, e->grid().frame_start(13), keep).last);
}

// -- bounds -------------------------------------------------------------------------------------

TEST(StepTrail, LocalBoundsAreTheWholePolylineAndABoxReadTakesTheWindow) {
  Trails f;
  const std::uint32_t a = f.span(1, 8), b = f.span(12, 6);
  f.step(a);
  f.step(b);
  const std::uint32_t all = f.trail(0), last = f.trail(3), unread = f.trail(2);
  // A tracker that reads both trails' boxes: min x, min y, max x, max y of each.
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  std::vector<std::uint32_t> reads;
  for (std::uint32_t t : {all, last})
    for (std::uint32_t comp : {0u, 1u, 3u, 4u}) reads.push_back(f.read(t, S::ReadChannel::AnchorBox, comp));
  std::vector<std::uint32_t> readers;
  for (std::uint32_t r : reads) {
    S::NodeKindUnion kk;
    kk.Set(S::TrackerT{});
    const std::uint32_t n = f.s.add(std::move(kk), 0, "Tracker");
    f.s.base(n, P::Value, expr({f.s.b.read(r).id, f.c(0).id}));
    readers.push_back(n);
  }
  f.finish(20);
  auto built = build(f.s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto& nodes = impl_of(*e).nodes;
  EXPECT_TRUE(nodes[all].trail->window);
  EXPECT_FALSE(nodes[all].trail->prefix.empty());  // keep 0: a prefix table
  EXPECT_TRUE(nodes[last].trail->window);
  EXPECT_TRUE(nodes[last].trail->prefix.empty());  // keep > 0: a scan of the window
  EXPECT_FALSE(nodes[unread].trail->window);
  const FrameGrid& g = e->grid();
  for (std::int64_t frame = 0; frame < 20; ++frame)
    for (std::int64_t part : {std::int64_t(0), g.frame_start(1) / 3}) {
      const std::int64_t t = g.frame_start(frame) + part;
      const EvaluatedScene sc = e->evaluate(t);
      std::size_t at = 0;
      for (std::uint32_t node : {all, last}) {
        const EvaluatedNode& n = sc.nodes[node];
        EXPECT_TRUE(same_bits(n.local_bounds.min[0], nodes[node].trail->whole.min[0]));
        EXPECT_TRUE(same_bits(n.local_bounds.max[1], nodes[node].trail->whole.max[1]));
        const auto range = trail_range(*nodes[node].trail, t);
        Bounds want;  // the drawn window's points, by hand
        if (range) {
          const auto path = materialise_trail(*range);
          for (std::size_t j = 0; j + 1 < path->points.size(); j += 2) {
            want.min = {std::min(want.min[0], path->points[j]), std::min(want.min[1], path->points[j + 1]), 0};
            want.max = {std::max(want.max[0], path->points[j]), std::max(want.max[1], path->points[j + 1]), 0};
          }
        }
        const double box[4] = {want.empty() ? 0 : want.min[0], want.empty() ? 0 : want.min[1],
                               want.empty() ? 0 : want.max[0], want.empty() ? 0 : want.max[1]};
        for (int c = 0; c < 4; ++c) {
          const double read = sc.nodes[readers[at++]][P::Value][0];
          EXPECT_TRUE(same_bits(read, box[c])) << "frame " << frame << " part " << part << " node " << node << " c "
                                               << c << ": " << read << " vs " << box[c];
        }
      }
      EXPECT_TRUE(sc.nodes[unread].geometry.window_bounds.empty());  // no read names it: not kept
    }
}

TEST(StepTrail, ABoxReadOfATurnedTrailTakesItsPointsCarriedThrough) {
  // Under a turn the window's box carried through is not the box of its points carried through:
  // the read takes the points (the range's, then the head), as a path's box read does.
  Trails f;
  const std::uint32_t a = f.span(1, 8);
  f.step(a);
  const std::uint32_t t = f.trail(2);
  f.s.base(t, P::Angle, constant({0.7}));
  std::vector<std::uint32_t> readers;
  for (std::uint32_t comp : {0u, 1u, 3u, 4u}) {
    const std::uint32_t r = f.read(t, S::ReadChannel::AnchorBox, comp);
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    const std::uint32_t n = f.s.add(std::move(k), 0, "Tracker");
    f.s.base(n, P::Value, expr({f.s.b.read(r).id, f.c(0).id}));
    readers.push_back(n);
  }
  f.finish(12);
  auto built = build(f.s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const TrailPrep& prep = *impl_of(*e).nodes[t].trail;
  const FrameGrid& g = e->grid();
  std::size_t drawn = 0;
  for (std::int64_t frame = 0; frame < 12; ++frame)
    for (std::int64_t part : {std::int64_t(0), g.frame_start(1) / 3}) {
      const std::int64_t at = g.frame_start(frame) + part;
      const EvaluatedScene sc = e->evaluate(at);
      const Mat4& w = sc.nodes[t].world;
      ASSERT_NE(w[1], 0.0);  // turned: x and y mix
      double lo[2] = {std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity()};
      double hi[2] = {-lo[0], -lo[1]};
      if (const auto range = trail_range(prep, at)) {
        const auto path = materialise_trail(*range);
        for (std::size_t j = 0; j + 1 < path->points.size(); j += 2) {
          const double x = path->points[j], y = path->points[j + 1];
          const double wx = w[0] * x + w[4] * y + w[12], wy = w[1] * x + w[5] * y + w[13];
          lo[0] = std::min(lo[0], wx), lo[1] = std::min(lo[1], wy), hi[0] = std::max(hi[0], wx), hi[1] = std::max(hi[1], wy);
        }
        ++drawn;
      }
      const bool none = !(lo[0] <= hi[0]);
      const double want[4] = {none ? 0 : lo[0], none ? 0 : lo[1], none ? 0 : hi[0], none ? 0 : hi[1]};
      for (int c = 0; c < 4; ++c)
        EXPECT_TRUE(same_bits(sc.nodes[readers[std::size_t(c)]][P::Value][0], want[c]))
            << "frame " << frame << " part " << part << " c " << c << ": " << sc.nodes[readers[std::size_t(c)]][P::Value][0]
            << " vs " << want[c];
    }
  EXPECT_GT(drawn, 10u);
}

// -- K5.d ---------------------------------------------------------------------------------------

TEST(StepTrail, PastTheSwitchATrailIsCutAndRebased) {
  Trails f;
  // The holder's points near x = 5000: under a view group that brings them on screen, every draw
  // of the trail is past the switch (magnitude ~10^4 frame units).
  const std::uint32_t view = f.s.group(0);
  f.s.base(view, P::Translation, constant({-5000, 0, 0}));
  f.s.pkg->composition->view_group = view;
  f.s.pkg->composition->nodes[f.holder]->properties.clear();
  f.s.base(f.holder, P::Value, constant({4999.5, 0.0}));
  const std::uint32_t a = f.span(1, 10);
  f.step(a, f.p(1) + 0.1, f.p(2) + 0.05 * f.p(0));
  const std::uint32_t trail = f.trail(0, view);
  f.finish(14);
  auto built = build(f.s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t frame : {5, 12}) {  // partly shown (materialised), then whole (its resource's points)
    const std::uint64_t switched = switched_draws(*e), rebased = rebased_draws(*e);
    const auto bytes = snapshot_of(*e, frame, frame == 5 ? 4 : 1);
    EXPECT_GT(switched_draws(*e), switched) << frame;
    EXPECT_GT(rebased_draws(*e), rebased) << frame;
    for (const S::OverlayStep* st : *root(bytes).overlay()->steps()) {
      ASSERT_TRUE(st->draws() && st->draws()->size() == 1);
      const S::Draw2D* d = st->draws()->Get(0);
      ASSERT_TRUE(d->geometry_as_InlinePath()) << frame;  // re-based: points less q0, inline
      ASSERT_TRUE(d->scene_map());
    }
  }
  (void)trail;
}

// -- refusals -----------------------------------------------------------------------------------

TEST(StepTrail, StructuralRefusalsArePackageInvalid) {
  {  // a track out of range
    Trails f;
    f.step(f.span(0, 4));
    f.trail(0, 0, 9);
    f.finish(5);
    EXPECT_TRUE(build_fails(f).contains("PACKAGE_INVALID"));
  }
  {  // a track of its own node
    Trails f;
    f.step(f.span(0, 4));
    const std::uint32_t t = f.trail();
    f.s.pkg->composition->nodes[t]->kind.AsPath2D()->source.AsStepTrail()->track =
        std::uint32_t(f.s.pkg->composition->tracks.size());
    f.s.tween(t, P::Translation, f.span(0, 2), constant({0, 0, 0}), constant({1, 0, 0}));
    f.finish(5);
    const auto d = build_fails(f);
    EXPECT_NE(messages(d).find("is one of its own"), std::string::npos) << messages(d);
  }
  {  // a clip that is not a StepClip
    Trails f;
    f.step(f.span(0, 4));
    f.s.tween(f.holder, P::Value, f.span(6, 2), constant({0, 0}), constant({1, 1}));
    f.trail();
    f.finish(9);
    const auto d = build_fails(f);
    EXPECT_NE(messages(d).find("holds only StepClips"), std::string::npos) << messages(d);
  }
  {  // a property of one component
    Trails f;
    f.s.step(f.holder, P::Opacity, f.span(0, 4), {(f.p(1) * 0.5).id});
    f.trail(0, 0, 0);
    f.finish(5);
    const auto d = build_fails(f);
    EXPECT_NE(messages(d).find("fewer than 2 components"), std::string::npos) << messages(d);
  }
  {  // a rotation: its playback between samples is an arc, so a head would leave the polyline
    Trails f;
    f.s.base(f.holder, P::Rotation, constant({0, 0, 0, 1}));
    f.s.step(f.holder, P::Rotation, f.span(0, 4), {f.p(1).id, f.p(2).id, f.p(3).id, f.p(4).id});
    f.trail(0, 0, 0);
    f.finish(5);
    const auto d = build_fails(f);
    EXPECT_TRUE(d.contains("PACKAGE_INVALID"));
    EXPECT_NE(messages(d).find("steps rotation"), std::string::npos) << messages(d);
  }
  {  // an empty track: nothing to double, refused at load (the SDK never writes one)
    Trails f;
    f.s.track(f.holder, P::Value);  // no clip
    f.trail(0, 0, 0);
    f.finish(5);
    const auto d = build_fails(f);
    EXPECT_TRUE(d.contains("PACKAGE_INVALID"));
    EXPECT_NE(messages(d).find("holds no clip"), std::string::npos) << messages(d);
  }
  {  // clips that overlap: absolute clips of one property, refused by the track stage already
    Trails f;
    f.step(f.span(0, 6));
    f.step(f.span(3, 6));
    f.trail();
    f.finish(10);
    const auto d = build_fails(f);
    EXPECT_TRUE(d.contains("PROPERTY_CONFLICT")) << messages(d);
  }
  {  // the wire carries baked trails
    Trails f;
    f.step(f.span(0, 4));
    f.trail();
    f.finish(5);
    f.s.pkg->baked = std::make_unique<S::BakedT>();
    auto row = std::make_unique<S::BakedTrailT>();
    row->node = 2;
    row->path = std::make_unique<S::ResourceRef>(f.s.resource(path_data({V::MoveTo}, {0, 0})));
    f.s.pkg->baked->trails.push_back(std::move(row));
    const auto d = build_fails(f);
    EXPECT_NE(messages(d).find("baked results"), std::string::npos) << messages(d);
  }
}

TEST(StepTrail, TrimDashAndWarpAreNotBuiltYet) {
  for (int which = 0; which < 4; ++which) {
    Trails f;
    f.step(f.span(0, 4));
    const std::uint32_t t = f.trail();
    if (which == 0) f.s.base(t, P::TrimEnd, constant({0.5}));
    if (which == 1) f.s.tween(t, P::TrimStart, f.span(0, 2), constant({0}), constant({0.5}));
    if (which == 2) f.s.pkg->composition->nodes[t]->kind.AsPath2D()->dash = std::make_unique<S::DashT>();
    if (which == 3) {
      S::WarpClipT w;
      w.map = std::make_unique<S::ExprRefT>();
      w.map->outputs = {f.p(1).id, f.p(2).id};
      S::ClipContentUnion u;
      u.Set(std::move(w));
      f.s.clip(t, P::Geometry, f.span(0, 2), std::move(u));
    }
    f.finish(5);
    const auto d = build_fails(f);
    EXPECT_TRUE(d.contains("SCHEMA_MEMBER_UNIMPLEMENTED")) << which << messages(d);
  }
  {  // a TrimEnd at its default is no trim
    Trails f;
    f.step(f.span(0, 4));
    const std::uint32_t t = f.trail();
    f.s.base(t, P::TrimEnd, constant({1}));
    f.finish(5);
    EXPECT_TRUE(build(f.s));
  }
}

TEST(StepTrail, AMorphOfATrailIsAMorphEndpointRefusal) {
  Trails f;
  const std::uint32_t a = f.span(0, 4), m = f.span(5, 3);
  f.step(a);
  const std::uint32_t t = f.trail();
  const std::uint32_t target = f.s.path(0, unit_square());
  S::MorphT morph;
  morph.source = t;
  morph.target = target;
  morph.interval = m;
  S::Path2DT path;
  path.source.Set(std::move(morph));
  S::NodeKindUnion k;
  k.Set(std::move(path));
  const std::uint32_t n = f.s.add(std::move(k), 0, "Morph");
  f.s.tween(n, P::MorphProgress, m, constant({0}), constant({1}));
  f.finish(9);
  const auto d = build_fails(f);
  EXPECT_TRUE(d.contains("MORPH_ENDPOINT")) << messages(d);
}

TEST(StepTrail, AStepOrSpringThatReadsATrailsGeometryIsRefused) {
  {  // a step reading the trail's box (through a tracker that reads it)
    Trails f;
    const std::uint32_t a = f.span(0, 6);
    f.step(a);
    const std::uint32_t t = f.trail();
    const std::uint32_t r = f.read(t, S::ReadChannel::PointsBox, 3);
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    const std::uint32_t mid = f.s.add(std::move(k), 0, "Tracker");
    f.s.base(mid, P::Value, expr({f.s.b.read(r).id, f.c(0).id}));
    const std::uint32_t r2 = f.read(mid, S::ReadChannel::Property);
    f.s.pkg->composition->reads.back()->property = P::Value;
    S::NodeKindUnion k2;
    k2.Set(S::TrackerT{});
    const std::uint32_t reader = f.s.add(std::move(k2), 0, "Tracker");
    f.s.base(reader, P::Value, constant({0, 0}));
    f.s.step(reader, P::Value, a, {(f.p(1) + f.s.b.read(r2)).id, f.p(2).id});
    f.finish(8);
    const auto d = build_fails(f);
    EXPECT_TRUE(d.contains("BAKE_INPUT_UNAVAILABLE")) << messages(d);
    EXPECT_NE(messages(d).find("geometry of the StepTrail"), std::string::npos) << messages(d);
  }
  {  // a step reading the trail's own property is no refusal
    Trails f;
    const std::uint32_t a = f.span(0, 6);
    f.step(a);
    const std::uint32_t t = f.trail();
    const std::uint32_t r = f.read(t, S::ReadChannel::Property);
    f.s.pkg->composition->reads.back()->property = P::StrokeWidth;
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    const std::uint32_t reader = f.s.add(std::move(k), 0, "Tracker");
    f.s.base(reader, P::Value, constant({0, 0}));
    f.s.step(reader, P::Value, a, {(f.p(1) + f.s.b.read(r)).id, f.p(2).id});
    f.finish(8);
    EXPECT_TRUE(build(f.s));
  }
  {  // a spring whose target reads the trail's box
    Trails f;
    const std::uint32_t a = f.span(0, 6);
    f.step(a);
    const std::uint32_t t = f.trail();
    const std::uint32_t r = f.read(t, S::ReadChannel::AnchorBox, 0);
    const std::uint32_t dot = f.s.group(0);
    f.s.spring(dot, P::Translation, f.span(0, 6), expr({f.s.b.read(r).id, f.c(0).id, f.c(0).id}), 100, 10);
    f.finish(8);
    const auto d = build_fails(f);
    EXPECT_TRUE(d.contains("BAKE_INPUT_UNAVAILABLE")) << messages(d);
  }
  for (const bool through_tween : {false, true}) {
    // A step that reads only its previous value, starting from a value that reads the trail's box:
    // its base's, or a tween's end before it (sample 0 is taken before the trail stage).
    Trails f;
    const std::uint32_t a = f.span(0, 6);
    f.step(a);
    const std::uint32_t t = f.trail();
    const std::uint32_t r = f.read(t, S::ReadChannel::AnchorBox, 3);
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    const std::uint32_t reader = f.s.add(std::move(k), 0, "Tracker");
    if (through_tween) {
      f.s.base(reader, P::Value, constant({0, 0}));
      f.s.tween(reader, P::Value, f.span(0, 2), constant({0, 0}), expr({f.s.b.read(r).id, f.c(0).id}));
    } else {
      f.s.base(reader, P::Value, expr({f.s.b.read(r).id, f.c(0).id}));
    }
    f.s.step(reader, P::Value, f.span(3, 3), {f.p(1).id, f.p(2).id});
    f.finish(8);
    const auto d = build_fails(f);
    EXPECT_TRUE(d.contains("BAKE_INPUT_UNAVAILABLE")) << through_tween << messages(d);
    EXPECT_NE(messages(d).find("starts from a value that reads"), std::string::npos) << messages(d);
  }
}

TEST(StepTrail, ASampleFloat32CannotHoldIsRefusedByTheTrailStage) {
  Trails f;
  const std::uint32_t a = f.span(2, 6);
  // Finite in binary64, beyond float32 from the fourth sample on.
  f.step(a, select(lt(f.p(0), f.c(0.5)), f.p(1), f.c(1e39)), f.p(2));
  f.trail();
  f.finish(9);
  const auto d = build_fails(f);
  EXPECT_TRUE(d.contains("TRAIL_SAMPLE_UNREPRESENTABLE")) << messages(d);
  EXPECT_NE(messages(d).find("sample 3 of 6"), std::string::npos) << messages(d);
}

TEST(StepTrail, ALaterClipsStartFloat32CannotHoldIsRefusedAsAHeadMixesFromIt) {
  // The holder's base beyond float32; the first clip, released, writes 0; the second starts again
  // from the base, so a head in its first frame mixes from 1e39 toward 0.
  Trails f;
  f.s.pkg->composition->nodes[f.holder]->properties.clear();
  f.s.base(f.holder, P::Value, constant({1e39, 0}));
  f.step(f.span(1, 3), f.c(0), f.c(0));
  f.s.track(f.holder, P::Value).clips[0]->release = true;
  f.step(f.span(6, 3), f.c(0), f.c(0));
  f.trail();
  f.finish(10);
  const auto d = build_fails(f);
  EXPECT_TRUE(d.contains("TRAIL_SAMPLE_UNREPRESENTABLE")) << messages(d);
  EXPECT_NE(messages(d).find("clip 1 of its track (Composition.tracks[0]), its start (sample 0"), std::string::npos)
      << messages(d);
}

TEST(StepTrail, ItsBoundsHoldALaterClipsStartAfterARelease) {
  // A head in the second clip's first frame mixes from the base (10, 0), off the polyline: the
  // whole polyline's bounds (K5.d's switch, the cull) take that start too.
  Trails f;
  f.s.pkg->composition->nodes[f.holder]->properties.clear();
  f.s.base(f.holder, P::Value, constant({10, 0}));
  f.step(f.span(1, 3), f.c(0), f.c(0));
  f.s.track(f.holder, P::Value).clips[0]->release = true;
  f.step(f.span(6, 3), f.c(0), f.c(1));
  const std::uint32_t t = f.trail();
  f.finish(10);
  auto built = build(f.s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const TrailPrep& prep = *impl_of(*e).nodes[t].trail;
  EXPECT_EQ(prep.whole.max[0], 10.0);
  const std::int64_t half = e->grid().frame_start(6) + e->grid().frame_start(1) / 2;
  const auto range = trail_range(prep, half);
  ASSERT_TRUE(range && range->head);
  EXPECT_EQ((*range->head)[0], 5.0);  // halfway from the base's 10 to the clip's 0
  EXPECT_LE((*range->head)[0], prep.whole.max[0]);
}

/// A built package's Baked.trails rewritten by `edit` before it is closed, then loaded.
ir::Diagnostics load_edited(const std::function<void(Trails&, ir::PackageBuild&)>& edit, std::uint32_t trails = 1) {
  Trails f;
  f.step(f.span(0, 4));
  for (std::uint32_t k = 0; k < trails; ++k) f.trail();
  f.finish(5);
  auto built = build(f.s, [&](ir::PackageBuild& pb) { edit(f, pb); });
  ir::Diagnostics d;
  if (built) EXPECT_FALSE(SceneEvaluator::create(*built->container, d));
  return d;
}

TEST(StepTrail, ALoadedPackagesTrailsAreChecked) {
  {  // no polyline: the trail stage skipped
    const auto d = load_edited([](Trails&, ir::PackageBuild& pb) { pb.object().baked->trails.clear(); });
    EXPECT_NE(messages(d).find("skipped the trail stage"), std::string::npos) << messages(d);
  }
  {  // out of order
    const auto d = load_edited([](Trails&, ir::PackageBuild& pb) {
      auto& rows = pb.object().baked->trails;
      std::swap(rows[0], rows[1]);
    }, 2);
    EXPECT_NE(messages(d).find("out of order or repeated"), std::string::npos) << messages(d);
  }
  {  // a node that is not a StepTrail
    const auto d = load_edited([](Trails&, ir::PackageBuild& pb) { pb.object().baked->trails[0]->node = 1; });
    EXPECT_NE(messages(d).find("is not a StepTrail"), std::string::npos) << messages(d);
  }
  {  // a polyline of the wrong count
    const auto d = load_edited([](Trails&, ir::PackageBuild& pb) {
      pb.object().baked->trails[0]->path = std::make_unique<S::ResourceRef>(
          pb.add_resource(path_data({V::MoveTo, V::LineTo}, {0, 0, 1, 1})));
    });
    EXPECT_NE(messages(d).find("holds 2 points"), std::string::npos) << messages(d);
  }
  {  // a point float32 cannot hold
    const auto d = load_edited([](Trails&, ir::PackageBuild& pb) {
      pb.object().baked->trails[0]->path = std::make_unique<S::ResourceRef>(pb.add_resource(
          path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::LineTo}, {0, 0, 0, 0, 1, 1, 0x1.ffffffp127, 0, 2, 2})));
    });
    EXPECT_TRUE(d.contains("TRAIL_SAMPLE_UNREPRESENTABLE")) << messages(d);
  }
}

// -- the step stage's own evaluator -------------------------------------------------------------

TEST(StepTrail, BeforeTheTrailStageABoxOverATrailIsNaN) {
  // A package through the step stage but not the trail stage (EvaluatorOptions::defer_missing_bakes):
  // the trail draws nothing, and a box read over it holds NaN, never a box without it.
  Trails f;
  const std::uint32_t a = f.span(0, 4);
  f.step(a);
  const std::uint32_t group = f.s.group(0);
  const std::uint32_t t = f.trail(0, group);
  const std::uint32_t r = f.read(group, S::ReadChannel::AnchorBox, 0);
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  const std::uint32_t reader = f.s.add(std::move(k), 0, "Tracker");
  f.s.base(reader, P::Value, expr({f.s.b.read(r).id, f.c(0).id}));
  f.finish(5);
  auto built = build(f.s, [](ir::PackageBuild& pb) { pb.object().baked->trails.clear(); });
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  EvaluatorOptions options;
  options.defer_missing_bakes = true;
  auto e = SceneEvaluator::create(*built->container, d, options);
  ASSERT_TRUE(e) << messages(d);
  const EvaluatedScene sc = e->evaluate(e->grid().frame_start(3));
  EXPECT_EQ(sc.nodes[t].geometry.last, 0u);
  EXPECT_TRUE(std::isnan(sc.nodes[reader][P::Value][0]));
}

// -- a package without a trail ------------------------------------------------------------------

TEST(StepTrail, ATrailLessPackageWritesNoTrailsField) {
  // The structural half of the trail-less identity across the version step: Baked's vtable does not
  // grow (an empty vector is absent), so its IR is the earlier version's but schema_version.
  Trails f;
  f.step(f.span(0, 4));
  f.finish(5);
  auto built = build(f.s);
  ASSERT_TRUE(built);
  const S::Baked* baked = pkg_of(*built).baked();
  ASSERT_TRUE(baked);
  EXPECT_FALSE(baked->trails());
  EXPECT_EQ(reinterpret_cast<const flatbuffers::Table*>(baked)->GetOptionalFieldOffset(S::Baked::VT_TRAILS), 0);
}

}  // namespace
}  // namespace palladion::eval::test

// -- lift 1: a constant resource's spline made once (path_ops.cpp) -------------------------------

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using V = S::PathVerb;

/// A wavy line of `n` cubics, as verbs and points.
std::pair<std::vector<V>, std::vector<double>> wavy(std::uint32_t n) {
  std::vector<V> verbs{V::MoveTo};
  std::vector<double> points{0, 0};
  for (std::uint32_t k = 0; k < n; ++k) {
    const double x = 0.01 * k, w = (k % 2 ? 0.02 : -0.02);
    verbs.push_back(V::CubicTo);
    points.insert(points.end(), {x + 0.003, w, x + 0.007, -w, x + 0.01, 0.001 * (k % 7)});
  }
  return {verbs, points};
}

std::shared_ptr<const EvaluatedPath> wavy_path(std::uint32_t n) {
  const auto [verbs, points] = wavy(n);
  auto out = std::make_shared<EvaluatedPath>();
  for (V v : verbs) out->verbs.push_back(std::uint8_t(v));
  out->points = points;
  return out;
}

/// The path operations under test, without the last-path cache (so each call computes).
PathOpsPrep ops_of(curve::TrimMode mode, int dash) {
  PathOpsPrep ops;
  ops.any = true;
  ops.mode = mode;
  ops.dash = dash != 0;
  if (dash == 1) ops.manim_dash = {40, 0.5, 0, true};                 // Manim's, of equal lengths
  if (dash == 2) ops.manim_dash = {40, 0.5, 0, false};                // Manim's, by proportion
  if (dash == 3) ops.manim = false, ops.pattern = {0.03, 0.02, 0.01, 0.02};  // a pattern
  if (dash == 4) ops.manim_dash = {0, 0.5, 0, true}, ops.dash_length = 0.05;  // DashedLine's recount
  return ops;
}

EvaluatedNode trimmed(double a, double b, double offset) {
  EvaluatedNode node;
  node.properties[std::size_t(P::TrimStart)][0] = a;
  node.properties[std::size_t(P::TrimEnd)][0] = b;
  node.properties[std::size_t(P::DashOffset)][0] = offset;
  return node;
}

void expect_same_path(const EvaluatedPath& x, const EvaluatedPath& y, const std::string& what) {
  EXPECT_EQ(x.verbs, y.verbs) << what;
  EXPECT_EQ(x.complete, y.complete) << what;
  ASSERT_EQ(x.points.size(), y.points.size()) << what;
  for (std::size_t j = 0; j < x.points.size(); ++j) ASSERT_TRUE(same_bits(x.points[j], y.points[j])) << what << " " << j;
}

TEST(PathOpsLift, APreparedSourceCutsToTheBytesOfOneMadeAtTheCall) {
  // The two forms called directly: the source prepared (its spline made once, prepare_ops_source)
  // and the same object unprepared (its spline made at the call, as before lift 1).
  const auto source = wavy_path(300);
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const std::vector<std::array<double, 3>> cuts{{0, 0.37, 0},   {0.2, 0.9, 0.3}, {0.5, 0.5, 0}, {0, 1, 0.75},
                                                {-1, 2, 0.1},   {0.8, 0.3, 0},   {nan, 1, 0},   {0, nan, 0},
                                                {0.999, 1, 0},  {0, 1e-9, 0},    {0.25, 0.75, -0.4}};
  for (const auto mode : {curve::TrimMode::Proportion, curve::TrimMode::ArcLength})
    for (int dash = 0; dash <= 4; ++dash) {
      const PathOpsPrep fresh = ops_of(mode, dash);
      PathOpsPrep prepared = fresh;
      prepare_ops_source(prepared, source);
      ASSERT_EQ(prepared.sources.size(), 1u);
      for (const auto& [a, b, offset] : cuts) {
        const EvaluatedNode node = trimmed(a, b, offset);
        const auto want = apply_path_ops(fresh, source, node), got = apply_path_ops(prepared, source, node);
        expect_same_path(*got, *want, std::to_string(int(mode)) + " dash " + std::to_string(dash) + " [" +
                                          std::to_string(a) + ", " + std::to_string(b) + "]");
      }
      // Another object of the same points is not the prepared one: made at the call, the same bytes.
      const auto copy = std::make_shared<EvaluatedPath>(*source);
      expect_same_path(*apply_path_ops(prepared, copy, trimmed(0.1, 0.6, 0.2)),
                       *apply_path_ops(fresh, source, trimmed(0.1, 0.6, 0.2)), "a copy");
    }
}

TEST(PathOpsLift, TheEvaluatorCutsAResourceOnItsPreparedSpline) {
  // A path resource revealed by a moving TrimEnd (Create on an outline), dashed or not, in both
  // modes: each frame's path is what the unprepared form makes of the resource's points.
  for (const auto mode : {S::TrimMode::Proportion, S::TrimMode::ArcLength})
    for (const bool dash : {false, true}) {
      Package s;
      const auto [verbs, points] = wavy(300);
      S::PathResourceT r;
      r.data = std::make_unique<S::ResourceRef>(s.ref(path_data(verbs, points)));
      S::Path2DT p;
      p.source.Set(std::move(r));
      p.trim_mode = mode;
      if (dash) {
        p.dash = std::make_unique<S::DashT>();
        p.dash->count = 40;
        p.dash->ratio = 0.5;
      }
      S::NodeKindUnion k;
      k.Set(std::move(p));
      const std::uint32_t node = s.add(std::move(k), 0, "VMobject");
      s.base(node, P::StrokeOpacity, constant({1}));
      const std::uint32_t iv = s.frames(12);
      s.t().root = s.seq({iv, s.frames(2)});
      s.tween(node, P::TrimEnd, iv, constant({0}), constant({1}));
      auto built = build(s);
      ASSERT_TRUE(built);
      auto e = evaluator(*built);
      ASSERT_TRUE(e);
      const NodePrep& prep = impl_of(*e).nodes[node];
      ASSERT_EQ(prep.ops.sources.size(), 1u);  // made at prepare
      EXPECT_EQ(prep.ops.sources[0].source, prep.ops_source);
      PathOpsPrep fresh = prep.ops;
      fresh.sources.clear();
      fresh.cache.reset();
      for (std::int64_t frame = 1; frame < 12; ++frame) {  // TrimEnd inside (0, 1): cut at every one
        const EvaluatedScene sc = e->evaluate(e->grid().frame_start(frame));
        ASSERT_TRUE(sc.nodes[node].geometry.path) << frame;
        expect_same_path(*sc.nodes[node].geometry.path, *apply_path_ops(fresh, prep.ops_source, sc.nodes[node]),
                         "frame " + std::to_string(frame));
      }
    }
}

/// The cost row (lift 1's before and after, a hand measurement): a resource of 3,600 cubics cut at
/// 600 trims, by the prepared form and by the one that makes the spline at each call. Printed, not
/// asserted: a timing.
TEST(PathOpsLift, CostOfATrimmedResourcePerFrame) {
  const auto source = wavy_path(3600);
  for (const auto mode : {curve::TrimMode::Proportion, curve::TrimMode::ArcLength}) {
    const PathOpsPrep fresh = ops_of(mode, 0);
    PathOpsPrep prepared = fresh;
    prepare_ops_source(prepared, source);
    double ns[2] = {};
    for (int form = 0; form < 2; ++form) {
      const PathOpsPrep& ops = form ? prepared : fresh;
      const auto t0 = std::chrono::steady_clock::now();
      std::size_t sink = 0;
      for (int k = 1; k < 600; ++k) sink += apply_path_ops(ops, source, trimmed(0, k / 600.0, 0))->verbs.size();
      ns[form] = double(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count()) / 599;
      EXPECT_GT(sink, 0u);
    }
    std::printf("lift 1, %s trim of 3600 cubics: %.0f ns a cut prepared, %.0f ns made at each cut (%.2fx)\n",
                mode == curve::TrimMode::Proportion ? "proportion" : "arc-length", ns[1], ns[0], ns[0] / ns[1]);
  }
}

// ---------------------------------------------------------------- lift 1 on a constant evaluated source

/// A plot given `samples=`, as the SDK writes its SampledCurve: `n` samples of a wave, x and y
/// interleaved, with one undefined sample (a break: two polylines).
std::vector<double> plot_samples(std::uint32_t n) {
  std::vector<double> v;
  for (std::uint32_t k = 0; k < n; ++k) {
    const double x = -4 + 8.0 * k / (n - 1);
    v.push_back(x);
    v.push_back(k == n / 3 ? std::numeric_limits<double>::quiet_NaN() : std::sin(3 * x) + 0.1 * x);
  }
  return v;
}

/// Node `node`, a Path2D, revealed: its trim mode, `dash` as ops_of's kinds, and its TrimEnd tweened
/// from 0 to 1 over frames [0, 12), then held for 2.
void reveal(Package& s, std::uint32_t node, S::TrimMode mode, int dash) {
  S::Path2DT& p = *s.pkg->composition->nodes[node]->kind.AsPath2D();
  p.trim_mode = mode;
  if (dash) {
    p.dash = std::make_unique<S::DashT>();
    p.dash->count = 40;
    p.dash->ratio = 0.5;
    p.dash->equal_lengths = dash != 2;
    if (dash == 3) p.dash->count = 0, p.dash->pattern = {0.03, 0.02, 0.01, 0.02};
    if (dash == 4) p.dash->count = 0, p.dash->dash_length = 0.05;
  }
  s.base(node, P::StrokeOpacity, constant({1}));
  const std::uint32_t iv = s.frames(12);
  s.t().root = s.seq({iv, s.frames(2)});
  s.tween(node, P::TrimEnd, iv, constant({0}), constant({1}));
}

/// An ExprPath of wavy(n)'s verbs and points, each coordinate a constant expression, or, with
/// `timed`, its last y the time.
std::uint32_t constant_expr_path(Package& s, std::uint32_t n, bool timed = false) {
  const auto [verbs, points] = wavy(n);
  std::vector<E> xy;
  for (double v : points) xy.push_back(s.b.constant(v));
  if (timed) xy.back() = s.b.time();
  return s.expr_path(0, path_verbs(verbs), xy);
}

/// The tree without lift 1's call for `node`: its prepared splines dropped before any frame, so
/// apply_path_ops makes each at the call, as before the call existed.
void unprepare(const SceneEvaluator& e, std::uint32_t node) {
  const_cast<NodePrep&>(impl_of(e).nodes[node]).ops.sources.clear();
}

TEST(PathOpsLift, AConstantEvaluatedSourceIsPreparedAndCutsToTheSameBytes) {
  // The SampledCurve and the constant ExprPath the evaluator holds as Kind::Path: prepared once,
  // the object each instant starts from; each cut on it, by the two forms called directly, the same.
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const std::vector<std::array<double, 3>> cuts{{0, 0.37, 0},   {0.2, 0.9, 0.3}, {0.5, 0.5, 0}, {0, 1, 0.75},
                                                {-1, 2, 0.1},   {0.8, 0.3, 0},   {nan, 1, 0},   {0, nan, 0},
                                                {0.999, 1, 0},  {0, 1e-9, 0},    {0.25, 0.75, -0.4}};
  for (const bool sampled : {true, false})
    for (const auto mode : {S::TrimMode::Proportion, S::TrimMode::ArcLength})
      for (int dash = 0; dash <= 4; ++dash) {
        const std::string what = std::string(sampled ? "SampledCurve" : "ExprPath") + " mode " +
                                 std::to_string(int(mode)) + " dash " + std::to_string(dash);
        Package s;
        const std::uint32_t node = sampled ? s.sampled(0, 0, 1, 2, plot_samples(801)) : constant_expr_path(s, 200);
        reveal(s, node, mode, dash);
        auto built = build(s);
        ASSERT_TRUE(built) << what;
        auto e = evaluator(*built);
        ASSERT_TRUE(e) << what;
        const NodePrep& prep = impl_of(*e).nodes[node];
        ASSERT_EQ(prep.geometry.kind, NodeGeometry::Kind::Path) << what;
        ASSERT_EQ(prep.ops.sources.size(), 1u) << what;  // made at prepare
        EXPECT_EQ(prep.ops.sources[0].source, prep.geometry.path) << what;
        const auto& source = prep.geometry.path;
        PathOpsPrep fresh = prep.ops;
        fresh.sources.clear();
        fresh.cache.reset();
        PathOpsPrep prepared = prep.ops;
        prepared.cache.reset();  // each call computes
        for (const auto& [a, b, offset] : cuts) {
          const EvaluatedNode cut = trimmed(a, b, offset);
          expect_same_path(*apply_path_ops(prepared, source, cut), *apply_path_ops(fresh, source, cut),
                           what + " [" + std::to_string(a) + ", " + std::to_string(b) + "]");
        }
      }
}

TEST(PathOpsLift, AnotherSourceObjectIsCutOnItsOwnPoints) {
  // A path that replaces the prepared source before the cut (a warp's, say): another object, its
  // points moved, its verbs the same. The prepared ops cut it on its own spline, not the prepared
  // one: the bytes of the unprepared form.
  for (const auto mode : {S::TrimMode::Proportion, S::TrimMode::ArcLength})
    for (int dash = 0; dash <= 4; ++dash) {
      const std::string what = "mode " + std::to_string(int(mode)) + " dash " + std::to_string(dash);
      Package s;
      const std::uint32_t node = s.sampled(0, 0, 1, 2, plot_samples(801));
      reveal(s, node, mode, dash);
      auto built = build(s);
      ASSERT_TRUE(built) << what;
      auto e = evaluator(*built);
      ASSERT_TRUE(e) << what;
      const NodePrep& prep = impl_of(*e).nodes[node];
      ASSERT_EQ(prep.ops.sources.size(), 1u) << what;
      auto moved = std::make_shared<EvaluatedPath>(*prep.geometry.path);
      for (std::size_t j = 0; j < moved->points.size(); ++j)
        moved->points[j] = j % 2 ? 0.5 + 1.5 * moved->points[j] : moved->points[j] * 0.75 - 0.25;
      PathOpsPrep fresh = prep.ops;
      fresh.sources.clear();
      fresh.cache.reset();
      PathOpsPrep prepared = prep.ops;
      prepared.cache.reset();
      for (const auto& [a, b] : {std::pair{0.0, 0.4}, std::pair{0.3, 0.8}}) {
        const EvaluatedNode cut = trimmed(a, b, 0.1);
        const auto got = apply_path_ops(prepared, moved, cut), want = apply_path_ops(fresh, moved, cut);
        expect_same_path(*got, *want, what + " [" + std::to_string(a) + ", " + std::to_string(b) + "]");
        // Not the prepared source's cut: the test would see a lookup that ignored identity.
        EXPECT_NE(got->points, apply_path_ops(fresh, prep.geometry.path, cut)->points) << what;
      }
    }
}

TEST(PathOpsLift, ASourceWhosePointsVaryPerInstantIsNotPrepared) {
  Package s;
  const std::uint32_t node = constant_expr_path(s, 50, true);
  reveal(s, node, S::TrimMode::Proportion, 0);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const NodePrep& prep = impl_of(*e).nodes[node];
  EXPECT_TRUE(prep.ops.any);
  EXPECT_FALSE(prep.geometry.path);  // realized at each instant
  EXPECT_TRUE(prep.ops.sources.empty());
}

TEST(PathOpsLift, ARevealedSampledCurveSnapshotsAsItsUnpreparedForm) {
  // Every frame of the reveal, at 1 and 8 shutter steps, in both modes, undashed and dashed: the
  // snapshot's bytes with the spline made at prepare and with it made at each cut.
  for (const auto mode : {S::TrimMode::Proportion, S::TrimMode::ArcLength})
    for (const int dash : {0, 1}) {
      Package s;
      const std::uint32_t node = s.sampled(0, 0, 1, 2, plot_samples(801));
      reveal(s, node, mode, dash);
      auto built = build(s);
      ASSERT_TRUE(built);
      auto prepared = evaluator(*built), before = evaluator(*built);
      ASSERT_TRUE(prepared && before);
      ASSERT_EQ(impl_of(*prepared).nodes[node].ops.sources.size(), 1u);
      unprepare(*before, node);
      for (const std::uint32_t steps : {1u, 8u})
        for (std::int64_t f = 0; f < prepared->duration(); ++f)
          EXPECT_EQ(snapshot_of(*prepared, f, steps), snapshot_of(*before, f, steps))
              << "mode " << int(mode) << " dash " << dash << " steps " << steps << " frame " << f;
    }
}

TEST(PathOpsLift, ARevealedSampledCurveFromManyThreadsAtOnce) {
  // The prepared spline read unlocked: eight threads on one evaluator, each walking every frame at
  // 8 steps from its own start, each snapshot the unprepared form's serial bytes. Checked as each
  // call returns and asserted after the join: no EXPECT off the main thread.
  Package s;
  const std::uint32_t node = s.sampled(0, 0, 1, 2, plot_samples(801));
  reveal(s, node, S::TrimMode::ArcLength, 0);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto serial = evaluator(*built);
  ASSERT_TRUE(serial);
  unprepare(*serial, node);
  const std::int64_t frames = serial->duration();
  std::vector<std::vector<std::uint8_t>> want;
  for (std::int64_t f = 0; f < frames; ++f) want.push_back(snapshot_of(*serial, f, 8));
  auto shared = evaluator(*built);
  ASSERT_TRUE(shared);
  ASSERT_EQ(impl_of(*shared).nodes[node].ops.sources.size(), 1u);
  constexpr int kThreads = 8, kRounds = 3;
  std::vector<std::int64_t> calls(kThreads, 0);
  std::vector<std::vector<std::int64_t>> wrong(kThreads);
  std::vector<std::thread> pool;
  for (int k = 0; k < kThreads; ++k)
    pool.emplace_back([&, k] {
      for (std::int64_t i = 0; i < kRounds * frames; ++i) {
        const std::int64_t f = (i + k * frames / kThreads) % frames;
        ir::Diagnostics d;
        const auto b = shared->snapshot(f, {8}, d);
        ++calls[std::size_t(k)];
        if (!b || *b != want[std::size_t(f)]) wrong[std::size_t(k)].push_back(f);
      }
    });
  for (std::thread& t : pool) t.join();
  for (int k = 0; k < kThreads; ++k) {
    EXPECT_EQ(calls[std::size_t(k)], kRounds * frames) << "thread " << k;
    EXPECT_TRUE(wrong[std::size_t(k)].empty())
        << "thread " << k << ": " << wrong[std::size_t(k)].size() << " calls wrong, the first at frame "
        << wrong[std::size_t(k)].front();
  }
}

}  // namespace
}  // namespace palladion::eval::test
