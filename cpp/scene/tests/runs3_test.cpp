// The 3D objects of a frame in runs that frames share (description.h Run3, the plan's D21): what stands still is one
// run whatever the camera does and whoever describes it, what stops moving is shared from then on, and no hash depends
// on which frame, worker or order came before. The matrices themselves are held to production's by every case's verify.
#include <algorithm>
#include <mutex>
#include <random>
#include <set>
#include <thread>

#include "palladion/eval/resources.h"
#include "corpus.h"
#include "program.h"

namespace palladion::scene::test {
namespace {

using detail::Parts3;

std::shared_ptr<const OpenedScene> open(const Built& b, const OpenOptions& options = {}) {
  ir::Diagnostics d;
  auto o = OpenedScene::open(b.file, d, options);
  EXPECT_TRUE(o) << messages(d);
  return o;
}

std::shared_ptr<const FrameDescription> described(Worker& w, std::int64_t frame, std::uint32_t steps = 1) {
  ir::Diagnostics d;
  auto out = w.describe(frame, {steps}, d);
  EXPECT_TRUE(out) << "frame " << frame << ": " << messages(d);
  return out;
}

constexpr std::int64_t kFrames = 16;

/// A camera that travels in every frame, past objects in this node order:
///   20 that never move; one placed by the time itself; 5 still ones;
///   1 that a clip moves all through; 2 still ones, another such mover, 2 still ones;
///   40 that fly in one after the other over frames [0, 8) and then stand;
///   a group of 6 still ones, shown from frame 10 on;
///   one that fades out over frames [2, 5) and is gone from then on;
///   a group of 2 whose group's opacity falls over frames [6, 8);
///   a surface whose shape follows a tracker that runs over frames [3, 6).
struct Yard {
  static constexpr std::uint32_t kStill = 20, kFlying = 40, kLate = 6;
  std::unique_ptr<Built> built;
  std::shared_ptr<const OpenedScene> scene;
};
Yard yard() {
  Package s;
  Spans span{s, {}};
  const auto camera = s.camera();
  const auto total = span(0, kFrames);
  s.tween(camera, P::Translation, total, constant({0.1, -0.2, 9}), constant({1.3, 0.7, 7.9}));
  s.light();
  const auto lamp = s.light(0, S::LightKind::Rectangle);  // placed from where the camera stands, as the cards are
  auto& area = *s.pkg->composition->nodes[lamp]->kind.AsLight();
  area.width = 2, area.height = 1;
  s.base(lamp, P::Translation, constant({0, 0, 5}));
  const auto rock = [&](std::uint32_t parent, double x) {
    const auto m = s.mesh(parent);
    s.base(m, P::Translation, constant({x, x / 3, -x / 7}));
    s.base(m, P::BaseColor, constant({0.5, x / 100, 0.25}));
    return m;
  };
  double x = 0.1;
  const auto still = [&](int n, std::uint32_t parent = 0) {
    for (int k = 0; k < n; ++k) rock(parent, x += 1.0 / 3);
  };
  const auto mover = [&] {
    const auto m = rock(0, x += 1.0 / 3);
    s.tween(m, P::Translation, total, constant({0, 0, 0}), constant({3, 1, 0.5}));
  };
  still(Yard::kStill);
  const auto timed = s.mesh(0);
  s.base(timed, P::Translation, expr({s.b.time().id, s.b.constant(1.0).id, s.b.constant(-2.0).id}));
  still(5);
  mover();
  still(2);
  mover();
  still(2);
  for (std::uint32_t k = 0; k < Yard::kFlying; ++k) {
    const auto m = rock(0, x += 1.0 / 3);
    s.tween(m, P::Translation, span(k / 8, 3), constant({0, 0, -4}), constant({double(k), 1, 0}));
  }
  const auto late = s.group();
  s.base(late, P::Visible, constant({0}));
  s.tween(late, P::Visible, span(10, 0), constant({0}), constant({1}));
  still(int(Yard::kLate), late);
  const auto fading = rock(0, x += 1.0 / 3);
  s.tween(fading, P::Opacity, span(2, 3), constant({1}), constant({0}));
  const auto dim = s.group();
  s.tween(dim, P::Opacity, span(6, 2), constant({1}), constant({0.4}));
  still(2, dim);
  const auto t = tracker(s);
  s.tween(t, P::Value, span(3, 3), constant({0, 0}), constant({1, 0}));
  const E u = s.b.param(0), v = s.b.param(1);
  s.surface(0, u, v, u * v * read(s, t, C::Property, 0, P::Value));
  span.finish(kFrames);
  Yard out;
  out.built = build(s, {}, true);  // a Rectangle lamp is not drawn yet
  if (out.built) out.scene = open(*out.built);
  return out;
}

TEST(SceneRuns3, EveryModeGivesProductionsMatrices) {
  const Yard y = yard();
  ASSERT_TRUE(y.scene);
  expect_same("a yard of 3D objects", *y.built);
}

TEST(SceneRuns3, WhatNeverMovesIsOneRunWhateverTheCameraDoes) {
  const Yard y = yard();
  ASSERT_TRUE(y.scene);
  Worker a(y.scene), b(y.scene);
  const auto first = described(a, 0);
  const Run3& run = *first->scene3->runs.at(0).run;
  EXPECT_EQ(run.draws.size(), Yard::kStill);
  EXPECT_NE(run.serial, 0u);
  EXPECT_EQ(run.steps, 1u);
  std::set<Hash> sections;
  for (std::int64_t f = 0; f < kFrames; ++f)
    for (std::uint32_t steps : {1u, 8u}) {
      const auto d = described(f % 2 ? a : b, f, steps);
      EXPECT_EQ(d->scene3->runs.at(0).run.get(), &run) << "frame " << f;
      if (steps == 1) sections.insert(d->scene3->hash);
      std::uint32_t number = 0;
      for (const Scene3::Placed& p : d->scene3->runs) {
        EXPECT_EQ(p.first, number);
        for (const Draw3& x : p.run->draws) EXPECT_EQ(&d->scene3->draw(number++), &x);
      }
      EXPECT_EQ(d->scene3->draw_count, number);
    }
  EXPECT_EQ(sections.size(), std::size_t(kFrames)) << "the camera stands elsewhere in each";
}

TEST(SceneRuns3, WhatStopsMovingIsSharedFromThenOn) {
  const Yard y = yard();
  ASSERT_TRUE(y.scene);
  const Parts3& parts = y.scene->impl().parts3;
  // The still ones; the one the time places; still ones; the movers with the few still ones among them and the first that
  // fly in; the rest.
  ASSERT_EQ(parts.parts.size(), 5u);
  EXPECT_EQ(parts.parts[0].end, Yard::kStill);
  EXPECT_EQ(parts.parts[3].end - parts.parts[3].begin, Parts3::kMost);
  Worker w(y.scene);
  const auto shared = [&](std::int64_t f, std::uint32_t steps) {
    std::vector<std::uint64_t> out;
    for (const Scene3::Placed& p : described(w, f, steps)->scene3->runs) out.push_back(p.run->serial);
    return out;
  };
  for (std::uint32_t steps : {1u, 8u}) {
    const auto flying = shared(4, steps), standing = shared(12, steps);
    EXPECT_EQ(std::count(flying.begin(), flying.end(), 0u), 3) << "the timed one, the movers' part, the last that fly in";
    EXPECT_EQ(std::count(standing.begin(), standing.end(), 0u), 2) << "the timed one and the movers' part, all through";
    EXPECT_EQ(shared(13, steps), standing);
  }
  EXPECT_EQ(described(w, 9)->scene3->draw_count + Yard::kLate, described(w, 10)->scene3->draw_count);
  EXPECT_EQ(described(w, 4)->scene3->draw_count, described(w, 5)->scene3->draw_count + 1) << "it has faded";
}

/// The bytes of a frame are its own: over any order, any workers side by side, a scene whose shared runs are let go in
/// the middle, and one opened with every step taken as varying, in which no run is shared and the borders are others.
TEST(SceneRuns3, AFramesHashIsItsOwnWhoeverDescribesItAndInWhateverOrder) {
  const Yard y = yard();
  ASSERT_TRUE(y.scene);
  std::map<std::pair<std::int64_t, std::uint32_t>, Hash> want;
  OpenOptions every;
  every.every_step_varies = true;
  const auto alone = open(*y.built, every);
  ASSERT_TRUE(alone);
  {
    Worker w(alone);
    for (std::uint32_t steps : {1u, 8u})
      for (std::int64_t f = 0; f < kFrames; ++f) want[{f, steps}] = described(w, f, steps)->digest;
    EXPECT_EQ(w.counts().runs3.made + w.counts().runs3.kept + w.counts().runs3.found, 0u);
  }
  std::mutex mutex;
  WorkerCounts all;
  std::vector<std::shared_ptr<const FrameDescription>> held;
  std::vector<std::thread> threads;
  for (unsigned t = 0; t < 4; ++t)
    threads.emplace_back([&, t] {
      Worker w(y.scene);
      std::mt19937 random(t);
      std::vector<std::pair<std::int64_t, std::uint32_t>> frames;
      for (const auto& [at, hash] : want) frames.push_back(at);
      for (int round = 0; round < 2; ++round) {
        std::shuffle(frames.begin(), frames.end(), random);
        for (const auto& [f, steps] : frames) {
          ir::Diagnostics d;
          auto got = w.describe(f, {steps}, d);
          std::lock_guard lock(mutex);
          ASSERT_TRUE(got) << messages(d);
          EXPECT_EQ(got->digest, want.at({f, steps})) << "frame " << f << " at " << steps;
          if (random() % 4 == 0) held.push_back(std::move(got));
        }
        if (t == 0) y.scene->empty_slots();
      }
      std::lock_guard lock(mutex);
      all.runs3.kept += w.counts().runs3.kept, all.runs3.found += w.counts().runs3.found, all.runs3.made += w.counts().runs3.made;
    });
  for (std::thread& t : threads) t.join();
  EXPECT_GT(all.runs3.kept, 0u);
  EXPECT_GT(all.runs3.found, 0u);
  for (const auto& d : held)
    EXPECT_FALSE(validate_description(*d, 8).has_errors() && validate_description(*d, 1).has_errors());
}

TEST(SceneRuns3, AFrameKeepsItsRunsPastTheSceneAndTheWorker) {
  Yard y = yard();
  ASSERT_TRUE(y.scene);
  std::vector<std::shared_ptr<const FrameDescription>> held;
  std::vector<Hash> want;
  {
    Worker w(y.scene);
    for (std::int64_t f = 0; f < kFrames; ++f) {
      held.push_back(described(w, f));
      if (f == 7) y.scene->empty_slots();
    }
  }
  y.scene.reset();
  for (const auto& d : held)
    for (const Scene3::Placed& p : d->scene3->runs)
      for (std::size_t k = 0; k < p.run->draws.size(); ++k) EXPECT_EQ(draw3_hash(p.run->draws[k]), p.run->leaves.leaves[k]);
}

/// A cut that depends on what varies alone: a still stretch by itself where it is long enough, the others together.
TEST(SceneRuns3, TheBordersFollowFromWhatVaries) {
  const auto cut = [](std::string_view what) {  // 's' still, 'm' moving
    Parts3 p;
    std::vector<char> varies(what.size());
    for (std::uint32_t k = 0; k < what.size(); ++k) p.nodes.push_back(k), varies[k] = what[k] == 'm';
    p.part(varies);
    std::vector<std::uint32_t> ends;
    std::uint32_t begin = 0;
    for (const Parts3::Part& x : p.parts) {
      EXPECT_EQ(x.begin, begin);
      EXPECT_LT(x.begin, x.end);
      ends.push_back(begin = x.end);
    }
    EXPECT_EQ(begin, what.size());
    return ends;
  };
  using Ends = std::vector<std::uint32_t>;
  EXPECT_EQ(cut(""), (Ends{}));
  EXPECT_EQ(cut("s"), (Ends{1}));
  EXPECT_EQ(cut(std::string(1000, 's')), (Ends{1000}));
  EXPECT_EQ(cut("mmssss"), (Ends{2, 6}));
  EXPECT_EQ(cut("ssssmssmssssm"), (Ends{4, 8, 12, 13}));
  EXPECT_EQ(cut(std::string(70, 'm')), (Ends{32, 64, 70}));
  std::string alternating;
  for (int k = 0; k < 1000; ++k) alternating += k % 2 ? 'm' : 's';
  EXPECT_EQ(cut(alternating).size(), 32u) << "not a run an object";
}

/// A surface that stands, its image sliding, turned by a table or its holes sliding: the frame's own run meanwhile, one
/// that frames share before and after, and in each frame what it is with every step run.
TEST(SceneRuns3, AnImageThatMovesOnASurfaceThatStandsMovesInEachFrame) {
  Package s;
  Spans span{s, {}};
  const auto camera = s.camera();
  s.tween(camera, P::Translation, span(0, kFrames), constant({0.1, -0.2, 9}), constant({1.3, 0.7, 7.9}));
  s.light();
  std::array<std::uint32_t, 4> images;
  for (std::uint32_t& image : images) image = s.image_paint(eval::test::image_data(2, 1, std::vector<std::uint8_t>(8, 200)));
  const E u = s.b.param(0), v = s.b.param(1);
  for (std::uint32_t k = 0; k < 8; ++k) {
    const auto node = s.surface(0, u + 2.0 * k, v, u * v);
    auto& surface = *s.pkg->composition->nodes[node]->kind.AsSurface();
    auto map = std::make_unique<S::SurfaceMapT>();
    map->kind = k == 3 ? S::SurfaceMapKind::Cut : S::SurfaceMapKind::Color;
    if (k == 3) surface.cut = 0.5;
    map->paint = std::make_unique<S::PaintUseT>();
    map->paint->node = images[k < 4 ? k : 0];
    surface.maps.push_back(std::move(map));
  }
  s.tween(images[1], P::Translation, span(3, 2), constant({0, 0, 0}), constant({1, 0.5, 0}));
  std::vector<double> turn;
  for (int f = 0; f <= kFrames; ++f) turn.push_back(std::clamp(f - 7, 0, 2) / 3.0);
  auto bytes = eval::test::sampled_function(0, kFrames / 60.0, 1, turn);
  const auto table = std::make_shared<const eval::SampledTable>(*eval::sampled_table(bytes));
  s.base(images[2], P::Angle, expr({s.b.sampled(table, s.resource(std::move(bytes)), s.b.time()).id}));
  s.tween(images[3], P::Translation, span(11, 2), constant({0, 0, 0}), constant({0.5, 0, 0}));
  span.finish(kFrames);
  const auto built = build(s, {}, true);
  ASSERT_TRUE(built);
  OpenOptions every;
  every.every_step_varies = true;
  const auto scene = open(*built), alone = open(*built, every);
  ASSERT_TRUE(scene && alone);
  Worker a(scene), b(scene), whole(alone);
  std::set<Hash> looks;
  for (std::uint32_t steps : {1u, 8u})
    for (std::int64_t f = 0; f < kFrames; ++f) {
      const auto got = described(f % 3 ? a : b, f, steps);
      EXPECT_EQ(got->digest, described(whole, f, steps)->digest) << "frame " << f << " at " << steps;
      ASSERT_EQ(got->scene3->draw_count, 8u);
      if (steps > 1) continue;
      looks.insert(got->scene3->runs[0].run->hash);
      const bool moves = f == 3 || f == 4 || f == 8 || f == 11 || f == 12;  // a clip takes its first instant too, a table not
      EXPECT_EQ(got->scene3->runs[0].run->serial == 0, moves) << "frame " << f;
    }
  EXPECT_EQ(looks.size(), 7u) << "four that stand, and one of each on its way";
}

TEST(SceneRuns3, APlaceIsSeenFromTheCameraAsItWasStored) {
  const eval::Mat4 world{1, 2, 3, 0, 4, 5, 6, 0, 7, 8, 9, 0, 1e6 + 1.0 / 3, -7.1, 0.3, 1};
  Pose p;
  for (std::size_t k = 0; k < 16; ++k) p.turn[k] = k >= 12 && k < 15 ? 0 : float(world[k]);
  p.at = {world[12], world[13], world[14]};
  const Vec3d origin{1e6 + 0.1, 1.0 / 7, -2};
  const Mat4 seen = seen_from(p, origin);
  for (std::size_t k = 0; k < 16; ++k) EXPECT_EQ(seen[k], float(k >= 12 && k < 15 ? world[k] - origin[k - 12] : world[k]));
  EXPECT_EQ(Pose(seen).at[0], double(seen[12]));
  EXPECT_EQ(seen_from(Pose(seen), {}), seen);
}

}  // namespace
}  // namespace palladion::scene::test
