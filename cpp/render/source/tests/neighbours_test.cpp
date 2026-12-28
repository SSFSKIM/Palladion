// A frame whose light is shared with the frames beside it (graph/neighbours.h), drawn: by a record and a reader in little
// (neighbour_kinds.h). Its bytes are its scene's and the frame's alone, whatever else the job draws.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <numeric>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "neighbour_kinds.h"
#include "palladion/gpu/testkit.h"
#include "palladion/graph/key.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/loop/mix.h"
#include "palladion/render/source/film.h"
#include "palladion/render/source/setup.h"
#include "palladion/scene/description.h"
#include "scene_build.h"
#include "works.h"

namespace palladion::render::source::test {
namespace {

using namespace std::chrono_literals;
using eval::test::constant;
using P = schema::PropertyId;
using U = std::uint32_t;
using Scene = std::shared_ptr<const scene::OpenedScene>;
using Bytes = std::vector<std::uint8_t>;

constexpr U kWide = 96, kHigh = 54;

Scene opened(eval::test::Package& p) {
  auto package = eval::test::build(p);
  if (!package) return nullptr;
  ir::Diagnostics said;
  auto out = scene::OpenedScene::open(std::move(package->file), said);
  EXPECT_TRUE(out) << eval::test::messages(said);
  return out;
}

void under_a_lamp(eval::test::Package& p) {
  p.base(p.camera(), P::Translation, constant({0, 0, 5}));
  p.base(p.light(), P::Rotation, constant({std::sin(.3), .1, 0, std::cos(.3)}));
}
/// A triangle in 3D, at `x` of the frame, under a square that moves in every frame if `label`.
Scene placed(const std::vector<double>& x, bool label = false) {
  eval::test::Package p;
  std::vector<U> each;
  for (std::size_t f = 0; f < x.size(); ++f) each.push_back(p.frames(1));
  p.t().root = p.seq(each);
  under_a_lamp(p);
  const U mesh = p.mesh(0);
  for (std::size_t f = 0; f < x.size(); ++f) p.tween(mesh, P::Translation, each[f], constant({x[f], 0, 0}), constant({x[f], 0, 0}));
  if (label) {
    const U square = p.path(0, eval::test::unit_square());
    p.base(square, P::StrokeWidth, constant({.1}));
    p.tween(square, P::Translation, p.t().root, constant({-2, -1, 0}), constant({2, -1, 0}));
  }
  return opened(p);
}
/// The same, over `moves` frames, and at rest for `rests`.
Scene moved(int moves, int rests, double far = 1) {
  eval::test::Package p;
  const U span = p.frames(moves);
  p.t().root = p.seq({span, p.frames(rests)});
  under_a_lamp(p);
  p.tween(p.mesh(0), P::Translation, span, constant({0, 0, 0}), constant({far, 0, 0}));
  return opened(p);
}

class Neighbours : public ::testing::Test {
 protected:
  static void SetUpTestSuite() { device = gpu::testkit::open().release(); }
  static void TearDownTestSuite() { delete std::exchange(device, nullptr); }
  void SetUp() override {
    if (!device) GTEST_SKIP() << "no device";
    draw_by({});
  }
  void draw_by(const Parts& parts) {
    registry = add_shares(*make_registry(device->deviceClass(), parts));
    preset = make_preset("preview", *registry, *device, [](schema::PresetT& p) {
      p.settings->output_width = kWide, p.settings->output_height = kHigh, p.settings->shutter_steps = 1;
      shares(p);
    });
    begin();
    roots.over = shared;
  }

  // Only what the frames ask for: the whole registry's take minutes on a new device.
  void begin() {
    std::string why;
    pipelines = graph::Pipelines::begin(*registry, *device, nullptr, &why, 0, &*preset);
    ASSERT_TRUE(pipelines) << why;
  }

  /// The pictures of a source's positions in their order. With `works`, every product is stored, and that says how many were drawn.
  template <class Make>
  std::vector<Bytes> drawn(const Make& make, std::map<std::string, U>* works = nullptr) {
    const std::uint64_t errors = device->errorCount();
    Works counted;
    loop::EngineOptions options;
    counted.hook(options);
    options.makeAhead = ahead;
    options.publishAll = works;  // each product once in the job, also one that no other frame is known to want when it is made
    loop::Engine engine(*device, options);
    const auto source = make(engine.residents());
    loop::EngineJob job;
    job.registry = registry, job.preset = preset, job.pipelines = pipelines, job.source = source;
    job.renderEpoch = render_epoch({}, *registry, *device);
    job.spec.id = 1;
    job.spec.streams.push_back({source->positions(), 0});
    media::LoopRawSinkOptions raw;
    raw.format = {kWide, kHigh, {30, 1}};
    std::vector<Bytes> out;
    raw.deliver = [&](U, std::span<const std::uint8_t> bytes) { return out.emplace_back(bytes.begin(), bytes.end()), true; };
    std::string why;
    job.sinks.push_back(media::createLoopRawSink(raw, &why));
    EXPECT_TRUE(job.sinks.back()) << why;
    engine.add(std::move(job));
    EXPECT_TRUE(engine.wait(1, 1200s) && engine.settle(60s)) << "the job did not end";
    EXPECT_EQ(engine.failure(1), loop::Failure::None) << engine.failureText(1);
    for (const gpu::Incident& i : device->errors(errors).incidents) ADD_FAILURE() << i.codeName << ": " << i.text;
    if (works) *works = counted.drawn();
    return out;
  }
  std::vector<Bytes> drawn(const Scene& scene, std::vector<std::int64_t> frames, Positions positions = Positions::Frames,
                           std::map<std::string, U>* works = nullptr) {
    return drawn([&](const auto& store) {
      return std::make_shared<PackageSource>(std::make_shared<SceneWorkers>(scene), frames, registry, preset, store, roots,
                                             ViewBounds::Whole, positions);
    }, works);
  }
  static std::vector<std::int64_t> frames(std::int64_t first, std::int64_t end) {
    std::vector<std::int64_t> out(std::size_t(end - first));
    std::iota(out.begin(), out.end(), first);
    return out;
  }

  static inline gpu::Device* device = nullptr;
  std::shared_ptr<const graph::RegistrySnapshot> registry;
  std::shared_ptr<const graph::ResolvedPreset> preset;
  std::shared_ptr<const graph::Pipelines> pipelines;
  graph::TodayRoots roots{{graph::OutputKind::Rgba8}, false, false};
  bool ahead = true;  // loop::EngineOptions::makeAhead
};

TEST_F(Neighbours, AFramesBytesAreTheSameHoweverItIsAskedFor) {
  const std::vector<double> x{-1, -.8, -.6, -.4, -.4, -.4, -.4, -.4, .2, .5, .5, .9};
  const Scene scene = placed(x, true);
  ASSERT_TRUE(scene);
  const auto n = std::int64_t(x.size());
  std::map<std::string, U> works;
  const std::vector<Bytes> all = drawn(scene, frames(0, n), Positions::Frames, &works);
  ASSERT_EQ(all.size(), x.size());
  // A record by what a frame shows and the set of its place, once for all who read it; and for a frame outside the scene one of
  // the frame's own under a set that is free.
  std::set<std::pair<double, std::int64_t>> records;
  for (std::int64_t f = 0; f < n; ++f) {
    std::set<std::int64_t> own{f % graph::kRecordSets};
    std::size_t none = 0;
    for (const std::int64_t at : frames_beside(*scene, f)) {
      none += at == graph::kNoFrame;
      if (at == graph::kNoFrame) continue;
      if (x[std::size_t(at)] == x[std::size_t(f)]) own.insert(at % graph::kRecordSets);
      records.insert({x[std::size_t(at)], at % graph::kRecordSets});
    }
    for (std::int64_t k = 0; none; ++k) none -= own.insert(k).second;
    for (const std::int64_t k : own) records.insert({x[std::size_t(f)], k});
  }
  EXPECT_EQ(works[graph::kRecord], records.size()) << "each record is drawn once for all the frames that read it";
  EXPECT_EQ(works[kReader], U(n));

  EXPECT_EQ(drawn(scene, frames(0, n)), all) << "as the engine shares them by itself";
  EXPECT_NE(all[0], all[3]);
  ahead = false;
  works.clear();
  EXPECT_EQ(drawn(scene, frames(0, n), Positions::Frames, &works), all) << "each frame makes the records that are not there yet";
  EXPECT_EQ(works[graph::kRecord], records.size());
  ahead = true;
  for (std::int64_t f = 0; f < n; ++f) {
    const auto alone = drawn(scene, {f});
    ASSERT_EQ(alone.size(), 1u);
    EXPECT_EQ(alone[0], all[std::size_t(f)]) << "frame " << f << " by itself";
  }
  for (std::int64_t cut = 1; cut < n; ++cut) {
    std::vector<Bytes> two = drawn(scene, frames(0, cut));
    for (Bytes& b : drawn(scene, frames(cut, n))) two.push_back(std::move(b));
    EXPECT_EQ(two, all) << "in two parts, cut at " << cut;
  }
  const std::vector<std::int64_t> mixed{7, 2, 11, 0, 5, 9, 1, 10, 4, 3, 8, 6};
  const auto shuffled = drawn(scene, mixed);
  ASSERT_EQ(shuffled.size(), mixed.size());
  for (std::size_t k = 0; k < mixed.size(); ++k) EXPECT_EQ(shuffled[k], all[std::size_t(mixed[k])]) << "frame " << mixed[k] << ", out of order";
}

TEST_F(Neighbours, AnEditOfOneFrameReachesThoseThatReadIt) {
  std::vector<double> x;
  for (int f = 0; f < 12; ++f) x.push_back(-1 + .15 * f);
  const auto before = drawn(placed(x), frames(0, 12));
  x[5] += .1;  // no jump
  const auto after = drawn(placed(x), frames(0, 12));
  std::set<int> changed;
  for (int f = 0; f < 12; ++f)
    if (before.at(std::size_t(f)) != after.at(std::size_t(f))) changed.insert(f);
  EXPECT_EQ(changed, (std::set<int>{2, 4, 5, 6, 8}));
}

// What jumps shows nothing of where it was, nor before that of where it will be: each still is one picture up to the jump.
TEST_F(Neighbours, NoFrameHasLightFromAcrossAJump) {
  eval::test::Package p;
  const U before = p.frames(8), step = p.frames(1);
  p.t().root = p.seq({before, step, p.frames(7)});
  under_a_lamp(p);
  const U mesh = p.mesh(0);
  p.base(mesh, P::Translation, constant({-.5, 0, 0}));
  p.tween(mesh, P::Translation, step, constant({.5, 0, 0}), constant({.5, 0, 0}));
  const Scene scene = opened(p);
  ASSERT_TRUE(scene);
  std::map<std::string, U> works;
  const auto all = drawn(scene, frames(0, 16), Positions::Frames, &works);
  ASSERT_EQ(all.size(), 16u);
  EXPECT_EQ(works[graph::kRecord], 10u) << "each still's five sets";
  for (std::size_t f = 0; f < 16; ++f) EXPECT_EQ(all[f], all[f < 8 ? 0 : 15]) << f;
  EXPECT_NE(all[0], all[15]);
  EXPECT_EQ(drawn(scene, {7}).at(0), all[0]) << "by itself";
  U first = 0;
  const auto runs = drawn([&](const auto& store) {
    auto s = std::make_shared<PackageSource>(std::make_shared<SceneWorkers>(scene), frames(0, 16), registry, preset, store, roots);
    first = s->frames(0, 0);
    return s;
  });
  EXPECT_EQ(first, 8u) << "up to the jump they are one position";
  EXPECT_TRUE(runs == all) << runs.size();
}

TEST_F(Neighbours, AStillViewUnderAMovingLabelHasItsRecordsOnce) {
  const Scene scene = placed(std::vector<double>(9, .3), true);
  ASSERT_TRUE(scene);
  std::map<std::string, U> works;
  const auto all = drawn(scene, frames(0, 9), Positions::Frames, &works);
  EXPECT_EQ(works[graph::kRecord], 5u);
  EXPECT_EQ(works[kReader], 9u);
  EXPECT_NE(all.front(), all.back()) << "the label moves";
}

// A view is drawn from its own rays alone, in a frame that shares its light and in one that has none to share.
TEST_F(Neighbours, AViewInAFrameIsDrawnByItself) {
  eval::test::Package p;
  p.t().root = p.frames(9);
  const auto first = U(p.pkg->composition->nodes.size());
  under_a_lamp(p);
  p.pkg->composition->camera = first;
  p.tween(p.mesh(0), P::Translation, p.t().root, constant({-1, 0, 0}), constant({1, 0, 0}));
  schema::ViewT v;
  v.camera = p.camera();
  p.base(v.camera, P::Translation, constant({1, 0, 6}));
  const U inset = p.path(0, eval::test::unit_square());
  p.base(inset, P::Translation, constant({2, 1, 0}));
  p.base(inset, P::FillOpacity, constant({1}));
  p.paint_with(inset, true, p.video_paint(p.view(std::move(v))), schema::PaintUnit::Box);
  const Scene shown = opened(p);
  ASSERT_TRUE(shown);
  Parts parts;
  parts.overlay = "coverage2d.front", parts.layers = true;  // which shows pictures
  draw_by(parts);
  std::map<std::string, U> works;
  const auto all = drawn(shown, frames(0, 9), Positions::Frames, &works);
  ASSERT_EQ(all.size(), 9u);
  EXPECT_EQ(works[kReader], 18u) << "the frame's and the view's";
  for (const std::int64_t f : {0, 4, 8}) EXPECT_EQ(drawn(shown, {f}).at(0), all[std::size_t(f)]) << f;
}

/// A wall in 3D that shows another scene in motion as its colour, from frame `from` to `to` of 9: what a frame's record sees is made
/// from a picture of that frame's own. It turns, or a frame that doesn't show it would be the one before.
Scene with_wall(int from, int to) {
  eval::test::Package seen;
  seen.t().root = seen.frames(9);
  under_a_lamp(seen);
  seen.tween(seen.mesh(0), P::Translation, seen.t().root, constant({-1, 0, 0}), constant({1, 0, 0}));
  const Scene other = opened(seen);
  if (!other) return nullptr;
  eval::test::Package p;
  std::vector<U> each;
  for (int f = 0; f < 9; ++f) each.push_back(p.frames(1));
  p.t().root = p.seq(each);
  under_a_lamp(p);
  p.tween(p.mesh(0), P::Translation, p.t().root, constant({-1.5, 0, 0}), constant({-.5, 0, 0}));
  const auto& bytes = other->container().file;
  schema::ViewT v;
  v.shot = std::make_unique<schema::ResourceRef>(p.ref({bytes.begin(), bytes.end()}));
  v.size = std::make_unique<schema::Vec2>(8. * 16 / 9, 8);
  flatbuffers::FlatBufferBuilder fb;
  const std::vector<double> places{0, -.6, 0, 2, -.6, 0, 2, .6, 0, 0, .6, 0}, normals{0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1}, uvs{0, 0, 1, 0, 1, 1, 0, 1};
  const std::vector<U> at{0, 1, 2, 0, 2, 3};
  fb.Finish(schema::CreateMeshDataDirect(fb, &places, &normals, &uvs, &at));
  schema::MeshResourceT m;
  m.data = std::make_unique<schema::ResourceRef>(p.ref({fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize()}));
  const U wall = p.mesh(0);
  schema::SurfaceT& surface = *p.pkg->composition->nodes[wall]->kind.AsSurface();
  surface.source.Set(std::move(m));
  p.base(wall, P::BaseColor, constant({1, 1, 1}));
  for (int f = 0; f < 9; ++f) {
    const auto shown = constant({f >= from && f < to ? 1. : 0.});
    p.tween(wall, P::Visible, each[std::size_t(f)], shown, shown);
  }
  auto map = std::make_unique<schema::SurfaceMapT>();
  map->kind = schema::SurfaceMapKind::Color;
  map->paint = std::make_unique<schema::PaintUseT>();
  const U view = p.view(std::move(v));
  p.base(view, P::SampleTime, constant({0}));
  p.tween(view, P::SampleTime, p.t().root, constant({0}), constant({.15}));
  map->paint->node = p.video_paint(view);
  surface.maps.push_back(std::move(map));
  return opened(p);
}

TEST_F(Neighbours, AViewOnASurfaceIsSeenInTheFramesBesideItToo) {
  for (const auto& [from, to] : {std::pair{0, 9}, {3, 5}}) {
    SCOPED_TRACE(from);
    const Scene scene = with_wall(from, to);
    ASSERT_TRUE(scene);
    std::map<std::string, U> works;
    const auto all = drawn(scene, frames(0, 9), Positions::Frames, &works);
    ASSERT_EQ(all.size(), 9u);
    EXPECT_EQ(works["pictures.map"], U(to - from)) << "one of each frame's, for all that read it";
    // Frames 2 and 5 show no wall and are told what their neighbours see of it.
    for (const std::int64_t f : {0, 2, 3, 5, 8}) EXPECT_EQ(drawn(scene, {f}).at(0), all[std::size_t(f)]) << f;
  }
  // Such a frame under the one of another shot, whose own pictures come after those beside it.
  const Scene one = with_wall(3, 5), two = with_wall(0, 9);
  ASSERT_TRUE(one && two);
  const auto shot = [&](const char* name, const Scene& scene) {
    return Shot{.name = name, .duration = 9, .frames = {}, .keys = {}, .open = [scene] { return std::make_shared<SceneWorkers>(scene); }, .scene = {}};
  };
  {
    graph::Registry r(*registry);
    if (!registry->kind(loop::kMix)) loop::register_mix(r);
    registry = r.freeze();
    begin();
  }
  const auto a = drawn(one, {2}), b = drawn(two, {4});
  const auto mixed = drawn([&](const auto& store) {
    return std::make_shared<FilmSource>(std::vector{shot("one", one), shot("two", two)}, FilmSource::With{.registry = registry, .preset = preset, .store = store, .roots = roots},
                                        std::vector{Passage{0, {{Mix::Frame{0, 2}, Mix::Frame{1, 4}, {}, 1, 2}}}});
  });
  ASSERT_EQ(mixed.size(), 1u);
  int most = 0;  // the mean of both, as they are encoded
  for (std::size_t k = 0; k < mixed[0].size(); ++k) most = std::max(most, std::abs(2 * int(mixed[0][k]) - int(a.at(0)[k]) - int(b.at(0)[k])));
  EXPECT_LE(most, 2);
}

// Its cache name would say nothing of the frames beside it.
TEST_F(Neighbours, AFrameThatIsNamedAsOneThatSharesNothingMayHaveNoRecord) {
  eval::test::Package flat;
  flat.t().root = flat.frames(2);
  flat.base(flat.path(0, eval::test::unit_square()), P::StrokeWidth, constant({.1}));
  const Scene in_2d = opened(flat), in_3d = placed({0, .5});
  ASSERT_TRUE(in_2d && in_3d);
  loop::Engine engine(*device, {});
  const auto refusal = [&](const Scene& scene) {
    return PackageSource(std::make_shared<SceneWorkers>(scene), {0}, registry, preset, engine.residents(), roots).describe(0, 0)->refusal;
  };
  EXPECT_EQ(refusal(in_2d), "");
  EXPECT_EQ(refusal(in_3d), "");
  roots.over = [](graph::GraphBuilder& b, const scene::FrameDescription&, std::span<const graph::Input>, graph::NodeRef picture) {
    return share_of(b, picture, picture);
  };
  EXPECT_NE(refusal(in_2d).find("named as one that has none"), std::string::npos) << refusal(in_2d);
  // A preset that names no group for the record draws none.
  roots.over = shared;
  preset = make_preset("preview", *registry, *device, [](schema::PresetT& p) { p.settings->output_width = kWide, p.settings->output_height = kHigh; });
  EXPECT_NE(refusal(in_3d), "");
  roots.over = {};
  EXPECT_EQ(refusal(in_3d), "");
}

TEST_F(Neighbours, AStillStretchIsOnePositionButForItsStart) {
  const Scene scene = moved(4, 12);
  ASSERT_TRUE(scene);
  std::map<std::string, U> works;
  std::vector<U> lengths;
  const auto runs = drawn([&](const auto& store) {
    auto s = std::make_shared<PackageSource>(std::make_shared<SceneWorkers>(scene), frames(0, 16), registry, preset, store, roots);
    for (U p = 0; p < s->positions(); ++p) lengths.push_back(s->frames(0, p));
    return s;
  }, &works);
  // It rests from frame 4 on; 4, 5 and 6 read frames of the move, and the last frames read themselves for those after them.
  EXPECT_EQ(lengths, (std::vector<U>{1, 1, 1, 1, 1, 1, 1, 9}));
  const auto each = drawn(scene, frames(0, 16));
  for (std::size_t f = 0; f < 16; ++f) EXPECT_EQ(each[f], runs.at(std::min<std::size_t>(f, 7))) << f;
}

TEST_F(Neighbours, APassageShowsEachShotsFramesAsTheyAre) {
  const Scene one = moved(8, 2, 1), two = moved(9, 1, -1.5);
  ASSERT_TRUE(one && two);
  const auto shot = [&](const char* name, const Scene& scene, std::int64_t first, std::int64_t end) {
    Shot s{.name = name, .duration = scene->duration(), .frames = frames(first, end), .keys = {}, .open = [scene] { return std::make_shared<SceneWorkers>(scene); }, .scene = {}};
    for (const std::int64_t f : s.frames) s.keys.push_back(ir::blake3(std::vector<std::uint8_t>{std::uint8_t(f)}));  // each its own
    return s;
  };
  // Two shots, the last frames of the first under the first of the second.
  Passage both{1, {}};
  for (U k = 0; k < 3; ++k) both.frames.push_back({Mix::Frame{0, 7 + k}, Mix::Frame{1, k}, {}, k + 1, 4});
  const std::vector<Shot> shots{shot("one", one, 0, 7), shot("two", two, 3, 10)};
  const auto film = [&](std::vector<Shot> of, std::vector<Passage> passages) {
    return drawn([&](const auto& store) {
      return std::make_shared<FilmSource>(of, FilmSource::With{.registry = registry, .preset = preset, .store = store, .roots = roots}, passages);
    });
  };
  {  // the registry of a film with passages has the mix
    graph::Registry r(*registry);
    if (!registry->kind(loop::kMix)) loop::register_mix(r);
    registry = r.freeze();
    begin();
  }
  const auto all = film(shots, {both});
  ASSERT_EQ(all.size(), 17u);
  const auto first = drawn(one, frames(0, 7)), second = drawn(two, frames(3, 10));
  for (std::size_t k = 0; k < 7; ++k) {
    EXPECT_EQ(all[k], first[k]) << k;
    EXPECT_EQ(all[10 + k], second[k]) << k;
  }
  for (std::size_t k = 0; k < 3; ++k) {
    auto none = shots;
    for (Shot& s : none) s.frames.clear(), s.keys.clear();
    const auto alone = film(none, {Passage{1, {both.frames[k]}}});
    ASSERT_EQ(alone.size(), 1u);
    EXPECT_EQ(alone[0], all[7 + k]) << "frame " << k << " of the passage by itself";
  }
}

}  // namespace
}  // namespace palladion::render::source::test
