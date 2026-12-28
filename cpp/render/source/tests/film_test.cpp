// A film's source over the packages it is made of (film.h), with no GPU: each frame is what its package's own source makes
// of it, and a film of many shots holds a few of them.
#include <gtest/gtest.h>

#include <stdlib.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <functional>
#include <future>
#include <map>
#include <mutex>
#include <numeric>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/gpu/trace.h"
#include "palladion/graph/key.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/coverage2d/frame_data.h"
#include "palladion/render/exprnodes/package.h"
#include "palladion/render/loop/mix.h"
#include "palladion/render/overlay2d/node.h"
#include "palladion/render/package/node.h"
#include "palladion/render/source/film.h"
#include "palladion/render/source/setup.h"
#include "palladion/scene/description.h"
#include "scene_build.h"
#include "works.h"

namespace palladion::render::source::test {
namespace {

using Scene = std::shared_ptr<const scene::OpenedScene>;

// A triangle that goes `far` over `moves` frames, and rests for `rests`; beside another one of `beside`'s size.
Scene shot_scene(double far, int moves, int rests, float beside = 0) {
  using eval::test::constant;
  eval::test::Package p;
  const auto span = p.frames(moves);
  p.t().root = p.seq({span, p.frames(rests)});
  p.camera();
  p.tween(p.mesh(0), schema::PropertyId::Translation, span, constant({0, 0, 0}), constant({far, 0, 0}));
  if (beside) p.mesh(0), p.resources.back() = eval::test::mesh_data({0, 0, 0, beside, 0, 0, 0, beside, 0}, {0, 1, 2});
  auto package = eval::test::build(p);
  if (!package) return nullptr;
  ir::Diagnostics diag;
  auto opened = scene::OpenedScene::open(std::move(package->file), diag);
  EXPECT_TRUE(opened) << eval::test::messages(diag);
  return opened;
}

// A square that does the same, and nothing in 3D: a trace device draws no view that the loop would take for one. With
// `ink`, an author's shader brings the picture halfway to a grey of that value.
Scene flat_shot(int moves, int rests, std::optional<double> ink = {}) {
  using eval::test::constant;
  eval::test::Package p;
  const auto span = p.frames(moves);
  p.t().root = p.seq({span, p.frames(rests)});
  const auto square = p.path(0, eval::test::unit_square());
  p.base(square, schema::PropertyId::StrokeWidth, constant({.1}));
  p.tween(square, schema::PropertyId::Translation, span, constant({0, 0, 0}), constant({3, 0, 0}));
  ir::Diagnostics diag;
  if (ink) {
    const std::string text = "import palladion.shader;\n"
                             "struct Ink : IFrameEffect {\n"
                             "    struct Params { float to; };\n"
                             "    static float4 eval(Params p, FramePoint at, float4 c, uint seed) { return float4(lerp(c.rgb, float3(p.to), 0.5), c.a); }\n"
                             "};\n// " + std::to_string(*ink) + "\n";
    const auto shader = p.shader(schema::ShaderPoint::FrameEffect, "Ink", text);
    p.shader_value(shader, "to", {*ink});
    p.pkg->composition->effects = {shader};
  }
  std::shared_ptr<const scene::OpenedScene> opened;
  if (ink) {
    if (auto package = daemon::jobs::build_package(p.wire(), diag)) opened = scene::OpenedScene::open(std::move(package->file), diag);
  } else if (auto package = eval::test::build(p)) {
    opened = scene::OpenedScene::open(std::move(package->file), diag);
  }
  EXPECT_TRUE(opened) << eval::test::messages(diag);
  return opened;
}

class FilmTest : public ::testing::Test {
 protected:
  void SetUp() override {
    device = gpu::trace::TraceDevice::running(cls);
    engine = std::make_unique<loop::Engine>(*device, loop::EngineOptions{});
    with.registry = make_registry(cls);
    auto resolved = graph::resolve_preset(graph::builtin_preset("preview", *with.registry).value(), *with.registry, cls,
                                          gpu::trace::factsFor(cls));
    ASSERT_TRUE(resolved);
    with.preset = std::make_shared<const graph::ResolvedPreset>(std::move(*resolved));
    with.store = engine->residents();
  }

  // Frames `first` to `end` - 1 of a scene, under the keys a plan would give them.
  Shot shot(const std::string& name, const Scene& scene, std::int64_t first, std::int64_t end) {
    Shot s;
    s.name = "shot " + name;
    s.duration = scene->duration();
    SceneWorkers workers(scene);
    ir::Diagnostics said;
    for (std::int64_t f = first; f < end; ++f) {
      s.frames.push_back(f);
      s.keys.push_back(scene::sections_digest(*workers.describe(f, {eval::Shutter::of(*with.preset->table.settings)}, said)));
    }
    s.open = [scene] { return std::make_shared<SceneWorkers>(scene); };
    return s;
  }
  std::shared_ptr<PackageSource> alone(const Shot& s) const {
    return std::make_shared<PackageSource>(s.open(), s.frames, with.registry, with.preset, with.store, with.roots,
                                           ViewBounds::Whole, Positions::Runs, s.keys);
  }

  // The same, small.
  FilmSource::With mixing() const {
    FilmSource::With w = with;
    schema::PresetT p = graph::builtin_preset("preview", *w.registry).value();
    p.settings->output_width = 64, p.settings->output_height = 36;
    w.preset = std::make_shared<const graph::ResolvedPreset>(
        graph::resolve_preset(p, *w.registry, cls, gpu::trace::factsFor(cls)).value());
    return w;
  }

  // The works drawn of films in turn by one engine: `drawn` has them after each. All their frames come out.
  void draw(const std::vector<std::pair<std::vector<Shot>, std::vector<Passage>>>& films, loop::Class of,
            const std::function<void(const Works&)>& drawn) const {
    Works works;
    loop::EngineOptions options;
    works.hook(options);
    const auto gpu = gpu::trace::TraceDevice::running(cls);
    loop::Engine drawing(*gpu, options);
    FilmSource::With w = mixing();
    w.store = drawing.residents();
    std::string why;
    const std::shared_ptr<const graph::Pipelines> pipelines = graph::Pipelines::warm(*w.registry, *gpu, nullptr, &why);
    ASSERT_TRUE(pipelines) << why;
    loop::JobId id = 0;
    for (const auto& [shots, passages] : films) {
      const auto film = std::make_shared<FilmSource>(shots, w, passages);
      loop::EngineJob job;
      job.registry = w.registry, job.preset = w.preset, job.source = film, job.pipelines = pipelines;
      std::uint32_t frames = 0;
      media::LoopRawSinkOptions raw;
      raw.format.width = 64, raw.format.height = 36;
      raw.deliver = [&](std::uint32_t, auto) { return ++frames, true; };
      job.sinks.push_back(media::createLoopRawSink(raw, &why));
      ASSERT_TRUE(job.sinks.front()) << why;
      job.spec.id = ++id, job.spec.cls = of;
      job.spec.streams.push_back({film->positions(), 0});
      drawing.add(std::move(job));
      ASSERT_TRUE(drawing.settle(std::chrono::seconds(60)));
      EXPECT_EQ(drawing.failure(id), loop::Failure::None) << drawing.failureText(id);
      EXPECT_EQ(frames, film->positions());
      drawn(works);
    }
  }
  std::map<std::string, std::uint32_t> run(const std::vector<Shot>& shots, const Passage& p) const {
    std::map<std::string, std::uint32_t> out;
    draw({{shots, {p}}}, loop::Class::Master, [&](const Works& w) { out = w.drawn(); });
    return out;
  }

  static constexpr auto cls = gpu::DeviceClass::VulkanCore;
  std::unique_ptr<gpu::Device> device;
  std::unique_ptr<loop::Engine> engine;
  FilmSource::With with;
};

TEST_F(FilmTest, EachFrameIsItsPackagesOwn) {
  const Scene one = shot_scene(3, 5, 5), two = shot_scene(1, 8, 2);
  ASSERT_TRUE(one && two);
  // The first shot twice, cut in its rest; then its rest again, which shows what the shot before ends with.
  const std::vector<Shot> shots{shot("a", one, 0, 8), shot("b", two, 2, 10), shot("again", one, 0, 8), shot("rest", one, 6, 10)};
  FilmSource film(shots, with);
  std::uint32_t at = 0;
  for (const Shot& s : shots) {
    const auto own = alone(s);
    for (std::uint32_t p = 0; p < own->positions(); ++p, ++at) {
      SCOPED_TRACE(s.name + " " + std::to_string(p));
      const auto expected = own->describe(0, p), got = film.describe(0, at);
      ASSERT_EQ(got->refusal, "");
      EXPECT_EQ(film.frames(0, at), own->frames(0, p));
      EXPECT_EQ(got->frameKey, expected->frameKey);
      EXPECT_EQ(graph::frame_key(*got->graph), graph::frame_key(*expected->graph));
      EXPECT_EQ(got->contexts[0]->description->digest, expected->contexts[0]->description->digest);
      EXPECT_EQ(got->name, s.name + ", " + expected->name);
      EXPECT_EQ(shots[film.shot_at(at)].name, s.name);
    }
  }
  EXPECT_EQ(at, film.positions());
  EXPECT_EQ(film.frames(0, 5), 3u);  // the first shot's rest, up to its cut
  EXPECT_EQ(film.frames(0, at - 1), 4u) << "the last shot's rest is one position, and no part of the one before the cut";
  EXPECT_EQ(film.describe(0, 1)->frameKey, film.describe(0, 5 + 1 + 7 + 1)->frameKey) << "one shot at two places";
  EXPECT_NE(film.describe(0, at)->refusal, "");
}

// In the order and from as many threads as the loop may ask.
TEST_F(FilmTest, AFilmHoldsTheShotsAroundTheLoop) {
  constexpr int kShots = 40;
  const Scene scene = shot_scene(2, 6, 4);
  ASSERT_TRUE(scene);
  std::mutex m;
  std::map<int, int> opened;
  std::vector<std::weak_ptr<SceneWorkers>> alive;
  std::size_t most = 0;
  std::vector<Shot> shots;
  for (int i = 0; i < kShots; ++i) {
    Shot s = shot(std::to_string(i), scene, 0, 10);
    s.open = [&, i] {
      auto w = std::make_shared<SceneWorkers>(scene);
      std::lock_guard l(m);
      ++opened[i];
      alive.push_back(w);
      most = std::max(most, std::size_t(std::ranges::count_if(alive, [](const auto& a) { return !a.expired(); })));
      return w;
    };
    shots.push_back(std::move(s));
  }
  with.ahead = 7;  // a shot is seven positions: six that move, and its rest
  {
    FilmSource film(std::move(shots), with);
    ASSERT_EQ(film.positions(), 7u * kShots);
    constexpr std::uint32_t kWindow = 14;
    for (std::uint32_t from = 0; from < film.positions(); from += kWindow) {
      std::vector<std::thread> threads;
      for (std::uint32_t t = 0; t < 4; ++t)
        threads.emplace_back([&, t] {
          for (std::uint32_t p = 0; p < kWindow; ++p)
            if (const std::uint32_t at = from + kWindow - 1 - p; p % 4 == t && at < film.positions()) {
              EXPECT_EQ(film.describe(0, at)->refusal, "");
            }
        });
      for (auto& t : threads) t.join();
    }
    EXPECT_EQ(opened.size(), std::size_t(kShots));
    for (const auto& [i, n] : opened) EXPECT_EQ(n, 1) << "shot " << i;
    EXPECT_LE(most, 4u) << "two in the window, and two that the next positions need";
    // One that was let go is opened again for a frame asked for after all.
    EXPECT_EQ(film.describe(0, 0)->refusal, "");
    EXPECT_EQ(opened[0], 2);
  }
  EXPECT_TRUE(std::ranges::all_of(alive, [](const auto& a) { return a.expired(); }));
}

TEST_F(FilmTest, AShotThatCannotBeOpenedSaysSo) {
  const Scene scene = shot_scene(2, 6, 4);
  ASSERT_TRUE(scene);
  Shot gone = shot("gone", scene, 0, 10), other = shot("other", scene, 0, 10), none = shot("none", scene, 0, 10);
  gone.open = []() -> std::shared_ptr<SceneWorkers> { throw std::runtime_error("no such file"); };
  other.open = [] { return std::make_shared<SceneWorkers>(shot_scene(2, 6, 5)); };
  FilmSource film({shot("first", scene, 0, 10), gone, other}, with);
  EXPECT_EQ(film.describe(0, 0)->refusal, "");
  EXPECT_EQ(film.describe(0, 7)->refusal, "shot gone: no such file");
  EXPECT_TRUE(film.describe(0, 7)->fault) << "no other renderer can draw it";
  EXPECT_TRUE(film.describe(0, 14)->refusal.starts_with("shot other: its package is not the one"));
  none.open = {};
  EXPECT_THROW(FilmSource({none}, with), std::invalid_argument);
  none = shot("none", scene, 0, 10);
  none.keys.pop_back();
  EXPECT_THROW(FilmSource({none}, with), std::invalid_argument);
}

// Up from a colour, one shot, through another colour, the next, and a colour alone: each mix over the shot's own picture,
// in its place, and every other frame what it is in a film that has no passage.
TEST_F(FilmTest, AFadeIsTheShotsOwnPictureUnderAMix) {
  const Scene one = shot_scene(3, 5, 5), two = shot_scene(1, 8, 2);
  ASSERT_TRUE(one && two);
  with = mixing();
  const std::vector<Shot> shots{shot("a", one, 2, 8), shot("b", two, 2, 10)};
  const std::array<float, 3> black{}, blue{0, 0, 1};
  std::vector<Passage> passages(3);
  for (std::uint32_t k = 0; k < 2; ++k) passages[0].frames.push_back({std::nullopt, Mix::Frame{0, k}, black, k + 1, 3});
  passages[1].before = 1;
  for (std::uint32_t k = 0; k < 2; ++k) passages[1].frames.push_back({Mix::Frame{0, 8 + k}, std::nullopt, blue, k + 1, 3});
  passages[1].frames.push_back({Mix::Frame{0, 9}, std::nullopt, blue, 3, 3});  // the colour alone
  for (std::uint32_t k = 0; k < 2; ++k) passages[1].frames.push_back({std::nullopt, Mix::Frame{1, k}, blue, k + 1, 3});
  passages[2] = {2, {{std::nullopt, std::nullopt, black, 1, 2}}};
  FilmSource film(shots, with, passages), cut(shots, with);
  const auto own = [&](const Scene& scene, std::int64_t frame) {
    return PackageSource(std::make_shared<SceneWorkers>(scene), {frame}, with.registry, with.preset, with.store, with.roots).describe(0, 0);
  };
  std::uint32_t at = 0, plain = 0;
  std::set<std::uint64_t> keys;
  const auto mixes = [&](const Passage& p) {
    for (const Mix& m : p.frames) {
      SCOPED_TRACE("position " + std::to_string(at));
      const auto got = film.describe(0, at);
      ASSERT_EQ(got->refusal, "");
      EXPECT_EQ(film.frames(0, at), 1u);
      const graph::Node& mix = got->graph->picture();
      ASSERT_EQ(mix.kind->id, loop::kMix);
      EXPECT_TRUE(keys.insert(got->frameKey).second) << "another weight, frame, side or colour is another key";
      const std::optional<Mix::Frame> shown = m.weight == m.of ? std::nullopt : m.first ? m.first : m.second;
      if (!shown) {
        EXPECT_TRUE(got->contexts.empty());
        EXPECT_FALSE(got->residents);
        EXPECT_EQ(got->graph->nodes().size(), 2u);
      } else {
        const auto alone = own(shown->shot ? two : one, shown->frame);
        const graph::Input& read = mix.inputs[m.first ? 0 : 1][0];
        ASSERT_EQ(read.from, graph::Input::From::Node);
        EXPECT_EQ(mix.inputs[m.first ? 1 : 0][0].from, graph::Input::From::Absent);
        EXPECT_EQ(got->graph->nodes()[read.node.index].hash, alone->graph->picture().hash);
        EXPECT_EQ(got->graph->nodes().size(), alone->graph->nodes().size() + 1);
        EXPECT_EQ(got->contexts[0]->description->digest, alone->contexts[0]->description->digest);
        EXPECT_EQ(got->residents, alone->residents);
        EXPECT_EQ(film.shot_at(at), shown->shot);
        EXPECT_TRUE(got->name.starts_with(shown->shot ? "shot b, scene frame " : "shot a, scene frame ")) << got->name;
      }
      ++at;
    }
  };
  const auto frames = [&](std::uint32_t n) {
    for (; n--; ++at, ++plain) {
      const auto got = film.describe(0, at), expected = cut.describe(0, plain);
      ASSERT_EQ(got->refusal, "");
      EXPECT_EQ(got->frameKey, expected->frameKey);
      EXPECT_EQ(got->canonical->shape, expected->canonical->shape);
      EXPECT_EQ(got->plan->print(), expected->plan->print());
      EXPECT_EQ(film.frames(0, at), cut.frames(0, plain));
      EXPECT_EQ(film.shot_at(at), cut.shot_at(plain));
    }
  };
  mixes(passages[0]);
  frames(alone(shots[0])->positions());
  mixes(passages[1]);
  frames(alone(shots[1])->positions());
  EXPECT_EQ(film.shot_at(at), 1u);
  mixes(passages[2]);
  EXPECT_EQ(at, film.positions());
  EXPECT_EQ(plain, cut.positions());
}

// Each shot's own picture, in a context of its own, and what both read loaded as one: two triangles of three are the same.
TEST_F(FilmTest, ADissolveIsTwoShotsPicturesUnderAMix) {
  const Scene one = shot_scene(3, 5, 5, 2), two = shot_scene(1, 8, 2, 3);
  ASSERT_TRUE(one && two);
  with = mixing();
  const std::vector<Shot> shots{shot("a", one, 0, 6), shot("b", two, 4, 10)};
  const Passage p{1, {{Mix::Frame{0, 6}, Mix::Frame{1, 2}, {}, 1, 3}, {Mix::Frame{0, 7}, Mix::Frame{1, 3}, {}, 2, 3}}};
  FilmSource film(shots, with, {p});
  const std::uint32_t first = alone(shots[0])->positions();
  std::shared_ptr<const loop::ResidentSet> read;
  for (std::uint32_t k = 0; k < 2; ++k) {
    const auto got = film.describe(0, first + k);
    ASSERT_EQ(got->refusal, "");
    EXPECT_EQ(film.frames(0, first + k), 1u);
    EXPECT_EQ(got->name, "shot a, scene frame " + std::to_string(6 + k) + " and shot b, scene frame " + std::to_string(2 + k));
    const graph::Node& mix = got->graph->picture();
    ASSERT_EQ(mix.kind->id, loop::kMix);
    ASSERT_EQ(got->contexts.size(), 2u);
    for (const std::uint32_t side : {0u, 1u}) {
      const auto own = PackageSource(std::make_shared<SceneWorkers>(side ? two : one), {(side ? 2 : 6) + k}, with.registry, with.preset,
                                     with.store, with.roots).describe(0, 0);
      const graph::Node& shown = got->graph->nodes()[mix.inputs[side][0].node.index];
      EXPECT_EQ(shown.hash, own->graph->picture().hash);
      EXPECT_EQ(shown.context, side);
      EXPECT_EQ(got->contexts[side]->description->digest, own->contexts[0]->description->digest);
      EXPECT_EQ(own->residents->size(), 5u) << "beside the meshes their rings and a table, for a sharp view's edges";
    }
    ASSERT_TRUE(got->residents);
    EXPECT_EQ(got->residents->size(), 7u);
    if (read) EXPECT_EQ(got->residents, read) << "one set for every frame of the dissolve";
    read = got->residents;
  }
}

// On a device with little lasting memory the two shots of a passage leave each other room: what they can do without there goes with
// the frame, for a frame whose lasting contents come to more than the device has ends the film.
TEST_F(FilmTest, TheTwoShotsOfAPassageShareLittleMemory) {
  constexpr static std::uint64_t kLimit = 12 << 20;
  struct Little final : loop::ResidentStore {
    explicit Little(std::shared_ptr<loop::ResidentStore> of) : of(std::move(of)) {}
    std::shared_ptr<const loop::ResidentSet> request(std::span<const loop::ResidentRequest> all) override { return of->request(all); }
    std::shared_ptr<const loop::ResidentSet> join(std::span<const std::shared_ptr<const loop::ResidentSet>> parts) override { return of->join(parts); }
    std::uint64_t sampler(const gpu::SamplerDesc& s) const override { return of->sampler(s); }
    std::uint64_t limit() const override { return kLimit; }
    const std::shared_ptr<loop::ResidentStore> of;
  };
  constexpr std::uint32_t kSide = 512;  // a picture takes a megabyte
  // A solid of some megabytes, which it can't do without, and eight squares, each painted by a picture of its own.
  const auto rich = [&](std::uint8_t first) {
    using eval::test::constant;
    eval::test::Package p;
    p.t().root = p.frames(6);
    p.camera();
    p.mesh(0);
    std::vector<double> points;
    std::vector<std::uint32_t> corners;
    for (std::uint32_t k = 0; k < 40000; ++k)
      for (const double v : {k % 200 * .01 + first * 1e-6, k / 200 * .01 + (k % 3 == 2) * .01, (k % 3 == 1) * .01}) points.push_back(v);
    for (std::uint32_t k = 0; k + 2 < 40000; k += 3) corners.insert(corners.end(), {k, k + 1, k + 2});
    p.resources.back() = eval::test::mesh_data(points, corners);
    for (std::uint8_t k = 0; k < 8; ++k) {
      std::vector<std::uint8_t> pixels(4 * kSide * kSide, 255);
      for (std::size_t i = 0; i < pixels.size(); i += 4) pixels[i] = std::uint8_t(first + k), pixels[i + 1] = std::uint8_t(i >> 7);
      const auto square = p.path(0, eval::test::unit_square());
      p.base(square, schema::PropertyId::FillOpacity, constant({1})), p.base(square, schema::PropertyId::Scale, constant({3, 3, 1}));
      p.paint_with(square, true, p.image_paint(eval::test::image_data(kSide, kSide, pixels)));
    }
    ir::Diagnostics diag;
    auto package = eval::test::build(p);
    auto opened = package ? scene::OpenedScene::open(std::move(package->file), diag) : nullptr;
    EXPECT_TRUE(opened) << eval::test::messages(diag);
    return opened;
  };
  const Scene one = rich(10), two = rich(100);
  ASSERT_TRUE(one && two);
  Parts parts;
  parts.overlay = coverage2d::kGroup;
  with.registry = make_registry(cls, parts);
  with.preset = std::make_shared<const graph::ResolvedPreset>(
      graph::resolve_preset(graph::builtin_preset("preview", *with.registry).value(), *with.registry, cls, gpu::trace::factsFor(cls)).value());
  with.store = std::make_shared<Little>(engine->residents());
  // What a frame's set takes, with the staging of its largest beside it.
  const auto takes = [](const loop::Described& frame) {
    std::uint64_t all = 0, largest = 0;
    for (std::uint32_t i = 0; frame.residents && i < frame.residents->size(); ++i) all += frame.residents->layout(i).bytes, largest = std::max(largest, frame.residents->layout(i).bytes);
    return all + largest;
  };
  const std::vector<Shot> shots{shot("a", one, 0, 4), shot("b", two, 2, 6)};
  const Passage p{1, {{Mix::Frame{0, 4}, Mix::Frame{1, 0}, {}, 1, 3}, {Mix::Frame{0, 5}, Mix::Frame{1, 1}, {}, 2, 3}}};
  FilmSource film(shots, with, {p});
  const std::uint32_t first = alone(shots[0])->positions();
  std::uint64_t apart = 0;
  for (const Shot& s : shots) apart += takes(*alone(s)->describe(0, 0));
  EXPECT_GT(apart, kLimit) << "each by itself may take so much that the two don't fit";
  for (std::uint32_t k = 0; k < 2; ++k) {
    const auto got = film.describe(0, first + k);
    ASSERT_EQ(got->refusal, "");
    ASSERT_EQ(got->contexts.size(), 2u);
    EXPECT_LE(takes(*got), kLimit);
  }
}

// Where the shutter is for frames with something in 3D alone (Blur::only_3d): a passage of flat shots is drawn as they are,
// and a flat picture beside one in 3D stays sharp, as its neighbours outside the passage are: described at the frame's start
// alone, though the one preset that the two share has the shutter.
TEST_F(FilmTest, AFlatPictureStaysSharpBesideOneIn3D) {
  FilmSource::With w = mixing();
  const auto under = [&](std::uint32_t steps) {
    schema::PresetT p = graph::builtin_preset("preview", *w.registry).value();
    p.settings->output_width = 64, p.settings->output_height = 36, p.settings->shutter_steps = steps;
    return std::make_shared<const graph::ResolvedPreset>(graph::resolve_preset(p, *w.registry, cls, gpu::trace::factsFor(cls)).value());
  };
  w.preset = under(8), w.flat = under(1);
  const Shot flat = shot("flat", flat_shot(13, 14), 0, 0), solid = shot("solid", shot_scene(3, 13, 14), 0, 0);
  const auto mix = [](std::uint32_t a, std::optional<std::uint32_t> b) {
    return Mix{Mix::Frame{a, 5}, b ? std::optional(Mix::Frame{*b, 6}) : std::nullopt, {}, 1, 3};
  };
  FilmSource film({flat, solid}, w, {{2, {mix(0, {}), mix(0, 0), mix(0, 1), mix(1, 0), mix(1, {})}}});
  for (std::uint32_t pos = 0; pos < 5; ++pos) {
    SCOPED_TRACE(pos);
    const auto d = film.describe(0, pos);
    ASSERT_TRUE(d->refusal.empty()) << d->refusal;
    EXPECT_EQ(d->preset, pos < 2 ? w.flat : nullptr);
    const std::uint32_t steps = pos < 2 ? 1 : 8;
    EXPECT_EQ(d->plan->context.shutter_steps, steps);
    for (const auto& c : d->contexts) {
      EXPECT_EQ(c->settings.shutter_steps, steps);
      EXPECT_EQ(c->steps(), steps);
      if (!has_3d(*c->description)) EXPECT_EQ(c->description->overlay.size(), 1u);
      else EXPECT_EQ(scene::scene3_steps(*c->description), 8u);
    }
  }
}

// A shot that shows views brings their contexts with it, on either side, each in its own size.
TEST_F(FilmTest, AShotThatShowsAViewIsMixedAsAnyIs) {
  eval::test::Package p;
  using eval::test::constant;
  p.t().root = p.frames(4);
  const auto camera = p.group();
  p.pkg->composition->view_group = camera;
  p.path(camera, eval::test::unit_square());
  const auto inset = p.path(0, eval::test::unit_square());
  p.base(inset, schema::PropertyId::FillOpacity, constant({1}));
  p.paint_with(inset, true, p.video_paint(p.view(schema::ViewT{})), schema::PaintUnit::Box);
  auto package = eval::test::build(p);
  ASSERT_TRUE(package);
  ir::Diagnostics diag;
  const Scene scene = scene::OpenedScene::open(std::move(package->file), diag);
  ASSERT_TRUE(scene) << eval::test::messages(diag);
  const Shot views = shot("views", scene, 0, 0), flat = shot("flat", flat_shot(13, 14), 0, 0);
  FilmSource film({views, flat}, mixing(), {{2, {Mix{Mix::Frame{0, 1}, Mix::Frame{1, 6}, {}, 1, 3}, Mix{Mix::Frame{1, 6}, Mix::Frame{0, 1}, {}, 1, 3}}}});
  for (std::uint32_t pos = 0; pos < 2; ++pos) {
    const auto d = film.describe(0, pos);
    ASSERT_TRUE(d->refusal.empty()) << d->refusal;
    ASSERT_EQ(d->contexts.size(), 3u);
    const auto& of = d->contexts[pos ? 2 : 1]->settings;  // the view's, after its shot's own
    EXPECT_LT(of.output_height, 36u);
    for (const auto& n : d->graph->nodes()) EXPECT_LT(n.context, 3u);
  }
}

// A shot lit from all round has nodes that are made from other descriptions than the frame's, its key views' (Described::others):
// they stay theirs under a mix, whichever side the shot is on.
TEST_F(FilmTest, ADissolveKeepsWhatAShotsNodesAreMadeFrom) {
  const auto lit = [](double level) -> Scene {
    eval::test::Package p;
    p.t().root = p.frames(4);
    p.camera();
    p.pkg->composition->nodes[p.mesh(0)]->domain = schema::RadiometricDomain::SceneReferred;
    p.base(p.light(0, schema::LightKind::Sky), schema::PropertyId::Illuminance, eval::test::constant({level}));
    auto package = eval::test::build(p);
    if (!package) return nullptr;
    ir::Diagnostics diag;
    return scene::OpenedScene::open(std::move(package->file), diag);
  };
  const Scene flat = flat_shot(2, 2), sky = lit(1), dim = lit(.5);
  ASSERT_TRUE(flat && sky && dim);
  constexpr auto c = gpu::DeviceClass::VulkanCore;
  Parts parts;
  parts.rays = true;
  with.registry = make_registry(c, parts);
  auto facts = gpu::trace::factsFor(c);
  facts.rays.enabled = true;
  schema::PresetT preset = graph::builtin_preset("preview", *with.registry).value();
  preset.settings->output_width = 64, preset.settings->output_height = 36;
  with.preset = std::make_shared<const graph::ResolvedPreset>(graph::resolve_preset(preset, *with.registry, c, facts).value());
  const std::vector<Shot> shots{shot("flat", flat, 0, 1), shot("sky", sky, 0, 1), shot("dim", dim, 0, 1)};
  const auto own = [&](std::size_t k) { return alone(shots[k])->describe(0, 0)->others; };
  const auto first = own(1), second = own(2);
  ASSERT_FALSE(first.empty() || second.empty());
  FilmSource film(shots, with, {{1, {{Mix::Frame{0, 0}, Mix::Frame{1, 0}, {}, 1, 2}}}, {2, {{Mix::Frame{1, 0}, Mix::Frame{2, 0}, {}, 1, 2}}}});
  ASSERT_EQ(film.positions(), 5u);
  for (const std::uint32_t pos : {1u, 3u}) {
    SCOPED_TRACE(pos);
    const auto d = film.describe(0, pos);
    ASSERT_EQ(d->refusal, "");
    ASSERT_EQ(d->graph->picture().kind->id, loop::kMix);
    std::set<ir::Hash> nodes, named;
    for (const auto& n : d->graph->nodes()) nodes.insert(n.hash);
    for (const auto& [node, data] : d->others) {
      EXPECT_TRUE(nodes.contains(node)) << "of a node that isn't the graph's";
      EXPECT_TRUE(data);
      named.insert(node);
    }
    for (const auto* side : {&first, &second})
      if (pos == 3 || side == &first)
        for (const auto& [node, data] : *side) EXPECT_TRUE(named.contains(node));
  }
}

// Whose buffer sizes a frame takes (loop::Described): its scene's by the name it was opened with, whatever its bytes are, or
// by those where it has none; a mix's those of its two pictures as a pair, which are neither's alone.
TEST_F(FilmTest, AFrameIsSizedAsItsScene) {
  const Scene one = shot_scene(3, 5, 5), two = shot_scene(1, 8, 2), edited = shot_scene(2, 5, 5);
  ASSERT_TRUE(one && two && edited);
  with = mixing();
  const auto called = [&](const std::string& name, const Scene& scene) {
    Shot s = shot(name, scene, 0, 1);
    s.open = [scene, name] { return std::make_shared<SceneWorkers>(scene, Brought{}, name); };
    return s;
  };
  const Mix::Frame a{0, 1}, b{1, 2};
  const Passage p{1, {{a, b, {}, 1, 2}, {a, a, {}, 1, 2}, {{}, b, {}, 1, 2}, {a, {}, {}, 1, 2}, {a, b, {}, 2, 2}}};
  for (const Scene& first : {one, edited}) {
    FilmSource film({called("a", first), called("b", two)}, with, {p});
    std::vector<std::string> as;
    for (std::uint32_t pos = 0; pos < film.positions(); ++pos) {
      const auto d = film.describe(0, pos);
      ASSERT_EQ(d->refusal, "");
      as.push_back(d->sizedAs);
    }
    EXPECT_EQ(as, (std::vector<std::string>{"a", "a\nb", "a", "b", "a", "b", "b"}));
  }
  EXPECT_EQ(alone(shot("a", one, 0, 1))->describe(0, 0)->sizedAs, one->container().package_hash.hex());
}

// Of a mix that is all its second picture, nothing is mixed: the frame is the shot's own.
TEST_F(FilmTest, AMixOfOnePictureAloneIsThatPicture) {
  const Scene one = shot_scene(3, 5, 5), two = shot_scene(1, 8, 2);
  ASSERT_TRUE(one && two);
  with = mixing();
  const std::vector<Shot> shots{shot("a", one, 0, 2), shot("b", two, 4, 5)};
  FilmSource film(shots, with, {{1, {{Mix::Frame{0, 3}, Mix::Frame{1, 4}, {}, 2, 2}}}});
  const auto whole = film.describe(0, 2), own = film.describe(0, 3);
  ASSERT_EQ(whole->refusal, "");
  EXPECT_EQ(whole->frameKey, own->frameKey);
  EXPECT_EQ(whole->canonical->shape, own->canonical->shape);
  EXPECT_EQ(whole->contexts.size(), 1u);
}

// Given piece by piece, while the pieces before are described, it is the film that comes in one: the same positions of the
// same frames. What is refused leaves it as it was.
TEST_F(FilmTest, AFilmMayGrowWhileItIsDrawn) {
  const Scene one = shot_scene(3, 5, 5, 2), two = shot_scene(1, 8, 2, 3);
  ASSERT_TRUE(one && two);
  with = mixing();
  const Shot a = shot("a", one, 0, 3), b = shot("a", one, 3, 8), from = shot("a", one, 0, 0), to = shot("b", two, 0, 0), c = shot("b", two, 2, 10);
  const std::vector<Mix> mix{{Mix::Frame{2, 8}, Mix::Frame{3, 0}, {}, 1, 3}, {Mix::Frame{2, 9}, Mix::Frame{3, 1}, {}, 2, 3}};
  FilmSource whole({a, b, from, to, c}, with, {{4, mix}});
  FilmSource film(with);
  EXPECT_EQ(film.positions(), 0u);
  EXPECT_FALSE(film.describe(0, 0)->refusal.empty());
  std::atomic<bool> over{false};
  std::vector<std::thread> drawing;
  for (int t = 0; t < 3; ++t)
    drawing.emplace_back([&] {
      while (!over)
        for (std::uint32_t pos = 0; pos < film.positions(); ++pos) EXPECT_EQ(film.describe(0, pos)->refusal, "");
    });
  std::uint32_t had = film.append({a});
  EXPECT_EQ(had, alone(a)->positions());
  const auto refused = [&](std::vector<Shot> shots, std::vector<Passage> passages) {
    EXPECT_THROW(film.append(std::move(shots), std::move(passages)), std::invalid_argument);
    EXPECT_EQ(film.positions(), had);
  };
  refused({b}, {{1, {{Mix::Frame{0, 8}, std::nullopt, {}, 1, 2}}}});  // a picture of a shot that was there
  refused({b}, {{0, {{Mix::Frame{1, 8}, std::nullopt, {}, 1, 2}}}});  // a place before one
  refused({b, from}, {});                                             // a shot of no frames that nothing shows
  had = film.append({b});
  EXPECT_EQ(film.append({from, to}, {{4, mix}}), had + 2);
  had = film.append({c});
  over = true;
  for (std::thread& t : drawing) t.join();
  ASSERT_EQ(had, whole.positions());
  EXPECT_EQ(film.positions(), had);
  for (std::uint32_t pos = 0; pos < had; ++pos) {
    EXPECT_EQ(film.frames(0, pos), whole.frames(0, pos)) << pos;
    EXPECT_EQ(film.shot_at(pos), whole.shot_at(pos)) << pos;
    const auto grown = film.describe(0, pos), is = whole.describe(0, pos);
    EXPECT_EQ(grown->name, is->name);
    EXPECT_EQ(graph::frame_key(*grown->graph), graph::frame_key(*is->graph)) << pos;
  }
}

// Where a stream that shows the film meets something in 3D that it didn't show so before (StreamSpec::starts).
TEST_F(FilmTest, AShotIn3DStartsWhereItIsFirstShown) {
  const Scene solid = shot_scene(3, 5, 5), flat = flat_shot(13, 14);
  ASSERT_TRUE(solid && flat);
  const auto shows = [&](const std::vector<Shot>& shots, const std::vector<Passage>& passages) {
    return std::vector<std::uint32_t>(FilmSource(shots, mixing(), passages).starts());
  };
  // Four frames that move of each.
  Shot a = shot("a", solid, 0, 4), b = a, two = shot("2D", flat, 0, 4);
  EXPECT_FALSE(two.draws_3d);
  a.draws_3d = b.draws_3d = solid->draws_3d();
  using At = std::vector<std::uint32_t>;
  EXPECT_EQ(shows({a, b, two, a}, {}), (At{4, 12}));  // the stream's own first position is none
  EXPECT_EQ(shows({two, two}, {}), At{});
  // Pieces of one scene are one shot, whether they come together or one by one.
  a.scene = b.scene = 7;
  EXPECT_EQ(shows({a, b, two, a}, {}), (At{12}));
  FilmSource grown(mixing());
  for (const Shot& s : {a, b, two, a}) grown.append({s});
  EXPECT_EQ(grown.starts(), (At{12}));
  a.scene = b.scene = {};
  const auto frame = [](std::uint32_t shot, std::int64_t f) { return Mix::Frame{shot, f}; };
  const Passage dissolve{1, {{frame(0, 4), frame(1, 0), {}, 1, 3}, {frame(0, 4), frame(1, 1), {}, 2, 3}}};
  EXPECT_EQ(shows({two, a}, {dissolve}), (At{4, 6}));
  EXPECT_EQ(shows({two, two}, {dissolve}), At{});
  // Through a colour: down from the one shot, then up to the other, whose last mix is its own picture.
  const Passage fade{1, {{frame(0, 4), {}, {}, 1, 2}, {{}, {}, {}, 1, 2}, {{}, frame(1, 0), {}, 1, 2}, {{}, frame(1, 1), {}, 2, 2}}};
  EXPECT_EQ(shows({two, a}, {fade}), (At{6, 7}));
}

// Under the real nodes: what the frames after a shot's first have the engine do ahead of their attempts is the layout of
// all their 2D, both pictures' of a mix too, by either of the groups that draw it.
TEST_F(FilmTest, FramesThatWaitForAShotsFirstHaveTheir2DLaidOut) {
  ::unsetenv("PALLADION_LOAD_CEILING");
  constexpr std::uint32_t kFrames = 8;
  const Scene one = flat_shot(13, 0), two = flat_shot(9, 4);
  ASSERT_TRUE(one && two);
  // Keeps what the film described.
  struct Watched final : loop::JobSource {
    std::shared_ptr<FilmSource> of;
    std::mutex m;
    std::map<std::uint32_t, std::shared_ptr<const loop::Described>> frames;
    std::shared_ptr<const loop::Described> describe(std::uint32_t stream, std::uint32_t pos) override {
      auto d = of->describe(stream, pos);
      std::lock_guard l(m);
      return frames[pos] = std::move(d);
    }
    // Its overlay steps, and how many of them are laid out.
    std::pair<std::size_t, std::size_t> laid_out(std::uint32_t pos) {
      std::lock_guard l(m);
      std::pair<std::size_t, std::size_t> n;
      for (const auto& c : frames.at(pos)->contexts)
        for (const auto& step : c->description->overlay) {
          const auto* today = c->producers.overlay.get();
          const auto* next = c->producers.coverage.get();
          ++n.first;
          n.second += today ? today->find(step->hash) != nullptr : next->find(step->hash) || next->find_front(step->hash);
        }
      return n;
    }
  };
  for (const char* overlay : {overlay2d::kGroup, coverage2d::kGroup}) {
    SCOPED_TRACE(overlay);
    Parts parts;
    if (overlay != std::string_view(overlay2d::kGroup)) parts.overlay = overlay;
    with.registry = make_registry(cls, parts);
    const auto gpu = gpu::trace::TraceDevice::running(cls);
    const auto film = std::make_shared<Watched>();
    std::mutex m;
    std::map<std::uint32_t, std::array<std::pair<std::size_t, std::size_t>, 2>> ahead;  // before and after
    std::set<std::uint32_t> done;
    loop::EngineOptions options;
    options.poolThreads = 4;
    options.onLayout = [&](loop::JobId, std::uint32_t pos, bool begins) {
      const auto n = film->laid_out(pos);
      std::lock_guard l(m);
      ahead[pos][!begins] = n;
      if (!begins) done.insert(pos);
    };
    // The instance of the second frame, which the others wait for, is late.
    options.onInstance = [&](loop::JobId, std::uint32_t pos, bool, const graph::Instance&) {
      for (int k = 0; pos == 1 && k < 5000; ++k) {
        {
          std::lock_guard l(m);
          if (done.size() == kFrames - 2) return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
      }
    };
    loop::Engine drawing(*gpu, options);
    FilmSource::With w = mixing();
    w.store = drawing.residents();
    Passage p;
    for (std::uint32_t k = 0; k < kFrames; ++k) p.frames.push_back({Mix::Frame{0, k}, Mix::Frame{1, k}, {}, k + 1, kFrames + 1});
    film->of = std::make_shared<FilmSource>(std::vector{shot("a", one, 0, 0), shot("b", two, 0, 0)}, w, std::vector{p});
    std::string why;
    loop::EngineJob job;
    job.registry = w.registry, job.preset = w.preset, job.source = film;
    job.pipelines = graph::Pipelines::warm(*w.registry, *gpu, nullptr, &why);
    ASSERT_TRUE(job.pipelines) << why;
    std::uint32_t frames = 0;
    media::LoopRawSinkOptions raw;
    raw.format.width = 64, raw.format.height = 36;
    raw.deliver = [&](std::uint32_t, auto) { return ++frames, true; };
    job.sinks.push_back(media::createLoopRawSink(raw, &why));
    ASSERT_TRUE(job.sinks.front()) << why;
    job.spec.id = 1, job.spec.window = kFrames;
    job.spec.streams.push_back({.positions = kFrames, .starts = {1}});
    drawing.add(std::move(job));
    ASSERT_TRUE(drawing.settle(std::chrono::seconds(60)));
    EXPECT_EQ(drawing.failure(1), loop::Failure::None) << drawing.failureText(1);
    EXPECT_EQ(frames, kFrames);
    ASSERT_EQ(ahead.size(), kFrames - 2);
    for (const auto& [pos, n] : ahead) {
      EXPECT_EQ(n[0].second, 0u) << pos;
      EXPECT_EQ(n[1].first, 2u) << pos;
      EXPECT_EQ(n[1].second, n[1].first) << pos;
    }
    // Where the output is a sink's surface, there is none to bind so early: that is found once all is laid out.
    w.roots.outputs = {graph::OutputKind::Surface};
    film->of = std::make_shared<FilmSource>(std::vector{shot("a", one, 0, 0), shot("b", two, 0, 0)}, w, std::vector{p});
    const auto frame = film->describe(0, 1);
    ASSERT_EQ(frame->refusal, "");
    ASSERT_EQ(frame->contexts.size(), 2u);
    struct KeepsAll final : graph::Resolver {
      graph::Resolution resolve(const graph::ProductRequest&) override { return {}; }
    } resolver;
    graph::FirstChooser chooser;
    graph::InstanceContext c;
    c.graph = frame->graph.get(), c.canonical = frame->canonical.get(), c.plan = frame->plan.get();
    c.registry = w.registry, c.preset = frame->preset ? frame->preset.get() : w.preset.get();
    c.resolver = &resolver, c.chooser = &chooser;
    c.frame = frame->contexts[0]->context();
    const auto& other = *frame->contexts[1];
    c.contexts.push_back({other.context(), {}, other.settings.output_width, other.settings.output_height});
    EXPECT_EQ(film->laid_out(1).second, 0u);
    const auto made = graph::instantiate(c);
    EXPECT_FALSE(made.instance);
    EXPECT_TRUE(made.error.contains("has no surface to bind")) << made.error;
    EXPECT_EQ(film->laid_out(1).second, 2u);
    film->frames.clear();
  }
}

// A job of a passage alone: the shot has no frame of its own here, and is let go of after the last mix.
TEST_F(FilmTest, AShotMayBeThereForAPassageAlone) {
  const Scene scene = shot_scene(2, 6, 4);
  ASSERT_TRUE(scene);
  std::weak_ptr<SceneWorkers> alive;
  int opened = 0;
  Shot s = shot("a", scene, 0, 0);
  s.open = [&] {
    const auto w = std::make_shared<SceneWorkers>(scene);
    alive = w, ++opened;
    return w;
  };
  const Passage p{1, {{Mix::Frame{0, 4}, std::nullopt, {}, 1, 3}, {Mix::Frame{0, 5}, std::nullopt, {}, 2, 3}}};
  FilmSource film({s}, mixing(), {p});
  ASSERT_EQ(film.positions(), 2u);
  {
    const auto held = film.describe(0, 1);
    EXPECT_EQ(held->refusal, "");
    EXPECT_FALSE(alive.expired());
  }
  EXPECT_EQ(film.describe(0, 0)->refusal, "");
  EXPECT_TRUE(alive.expired());
  EXPECT_EQ(opened, 1);
}

TEST_F(FilmTest, RefusesAPassageItCannotShow) {
  const Scene scene = shot_scene(2, 6, 4);
  ASSERT_TRUE(scene);
  const std::vector<Shot> shots{shot("a", scene, 0, 9), shot("b", scene, 1, 10)};
  const auto refused = [&](const FilmSource::With& w, const std::vector<Passage>& p) -> std::string {
    try {
      FilmSource film(shots, w, p);
    } catch (const std::invalid_argument& e) {
      return e.what();
    }
    return "not refused";
  };
  const Mix::Frame last{0, 9};
  const Mix fade{last, std::nullopt, {}, 1, 2};
  const FilmSource::With w = mixing();
  EXPECT_EQ(refused(w, {{1, {fade}}}), "not refused");
  EXPECT_EQ(refused(w, {{1, {{last, Mix::Frame{1, 0}, {}, 1, 2}}}}), "not refused");
  EXPECT_TRUE(refused(w, {{1, {{last, Mix::Frame{2, 0}, {}, 1, 2}}}}).contains("shot 2"));
  EXPECT_TRUE(refused(w, {{1, {{Mix::Frame{2, 9}, std::nullopt, {}, 1, 2}}}}).contains("shot 2"));
  EXPECT_TRUE(refused(w, {{1, {{last, std::nullopt, {}, 0, 2}}}}).contains("weighs"));
  EXPECT_TRUE(refused(w, {{1, {{last, std::nullopt, {}, 3, 2}}}}).contains("weighs"));
  EXPECT_TRUE(refused(w, {{3, {fade}}}).contains("order"));
  EXPECT_TRUE(refused(w, {{1, {fade}}, {0, {fade}}}).contains("order"));
  // A frame past its scene's end is its package's to refuse, by the shot's name.
  FilmSource past(shots, w, {{2, {{Mix::Frame{0, 10}, std::nullopt, {}, 1, 2}}}});
  EXPECT_TRUE(past.describe(0, past.positions() - 1)->refusal.starts_with("shot a: scene frame 10: "));
}

// Through the loop: a fade's frames share the picture of a shot that stands still, and one that moves is drawn for each.
// The first frame may be made before the second is described, and then keeps its picture to itself (Engine::keeps).
TEST_F(FilmTest, AFadesFramesShareAStillShotsPicture) {
  ::unsetenv("PALLADION_LOAD_CEILING");  // as the loop's tests do (their no_load_guard.h)
  constexpr std::uint32_t kFrames = 12;
  const Scene scene = flat_shot(13, 14);
  ASSERT_TRUE(scene);
  for (const bool still : {true, false}) {
    SCOPED_TRACE(still ? "still" : "moving");
    Passage p;
    for (std::uint32_t k = 0; k < kFrames; ++k)
      p.frames.push_back({Mix::Frame{0, still ? 14 + k : k}, std::nullopt, {}, k + 1, kFrames + 1});
    auto drawn = run({shot("a", scene, 0, 0)}, p);
    EXPECT_EQ(drawn[loop::kMixImplementation], kFrames);
    std::erase_if(drawn, [](const auto& w) { return w.first == loop::kMixImplementation || w.first.starts_with("loop.out."); });
    EXPECT_GE(drawn.size(), 2u) << "the composite and what draws the overlay";
    for (const auto& [name, times] : drawn) EXPECT_TRUE(still ? times <= 2 : times == kFrames) << name << ' ' << times;
  }
}

// Through the loop: a still shot's picture is made for no frame of a dissolve but the first, beside one that moves.
TEST_F(FilmTest, ADissolveDrawsAStillShotOnce) {
  ::unsetenv("PALLADION_LOAD_CEILING");
  constexpr std::uint32_t kFrames = 12;
  const Scene scene = flat_shot(13, 14);
  ASSERT_TRUE(scene);
  Passage p;
  for (std::uint32_t k = 0; k < kFrames; ++k) p.frames.push_back({Mix::Frame{0, 14 + k}, Mix::Frame{1, k}, {}, k + 1, kFrames + 1});
  auto drawn = run({shot("a", scene, 0, 0), shot("b", scene, 0, 0)}, p);
  EXPECT_EQ(drawn[loop::kMixImplementation], kFrames);
  EXPECT_GE(drawn["motion.composite"], kFrames + 1);
  EXPECT_LE(drawn["motion.composite"], kFrames + 2);
}

// An edit's pictures: what a shot's own frame left in the store is what a passage over the same frame reads, and the other
// way round, since both are drawn with one registry under one preset.
TEST_F(FilmTest, APassageReadsWhatItsShotsPictureStored) {
  ::unsetenv("PALLADION_LOAD_CEILING");
  const Scene scene = flat_shot(13, 14);
  ASSERT_TRUE(scene);
  const std::vector<Shot> own{shot("a", scene, 5, 6)}, mixed{shot("a", scene, 0, 0)};
  const std::vector<Passage> passage{{0, {{Mix::Frame{0, 5}, std::nullopt, {}, 1, 3}}}};
  for (const bool first : {true, false}) {
    const std::pair a{own, std::vector<Passage>{}}, b{mixed, passage};
    std::vector<std::map<std::string, std::uint32_t>> drawn;
    draw(first ? std::vector{a, b} : std::vector{b, a}, loop::Class::Edit, [&](const Works& w) { drawn.push_back(w.drawn()); });
    ASSERT_EQ(drawn.size(), 2u);
    EXPECT_GT(drawn[0]["overlay2d.tier0"], 0u);
    EXPECT_EQ(drawn[1]["overlay2d.tier0"], drawn[0]["overlay2d.tier0"]) << (first ? "the passage" : "the shot") << " drew it again";
    EXPECT_EQ(drawn[1][loop::kMixImplementation], 1u);
  }
}

// The shaders that shots bring: each picture under a mix is drawn by its own package's, or by none, and the
// one preset of the frame has them all.
TEST_F(FilmTest, APassageShowsShotsWithShadersOfTheirOwn) {
  ::unsetenv("PALLADION_LOAD_CEILING");
  const std::array<Scene, 3> scenes{flat_shot(5, 5), flat_shot(5, 5, 0.25), flat_shot(5, 5, 0.75)};
  ASSERT_TRUE(scenes[0] && scenes[1] && scenes[2]);
  std::vector<Brought> all;
  for (const Scene& s : scenes) all.push_back(SceneWorkers(s).brought);
  EXPECT_FALSE(all[0].shaders);
  const Brought brought = join(all);
  ASSERT_EQ(brought.shaders->shaders().size(), 2u);
  with.registry = add_shaders(*with.registry, brought.shaders);
  const std::vector<Shot> shots{shot("plain", scenes[0], 0, 0), shot("dark", scenes[1], 0, 0), shot("light", scenes[2], 0, 0)};
  const auto mix = [](std::int64_t frame, std::uint32_t a, std::optional<std::uint32_t> b) {
    return Mix{Mix::Frame{a, frame}, b ? std::optional(Mix::Frame{*b, frame}) : std::nullopt, {}, 1, 3};
  };
  const Passage p{3, {mix(0, 0, 1), mix(1, 1, 0), mix(2, 1, 2), mix(3, 2, {}), mix(4, 0, {})}};  // no picture twice
  FilmSource film(shots, mixing(), {p});
  for (std::uint32_t pos = 0; pos < p.frames.size(); ++pos) {
    SCOPED_TRACE(pos);
    const auto got = film.describe(0, pos);
    ASSERT_EQ(got->refusal, "");
    ASSERT_EQ(got->contexts.size(), p.frames[pos].second ? 2u : 1u);
    for (std::size_t c = 0; c < got->contexts.size(); ++c) {
      const std::uint32_t shown = (c ? p.frames[pos].second : p.frames[pos].first)->shot;
      const auto& shaders = got->contexts[c]->producers.shaders;
      ASSERT_EQ(bool(shaders), shown != 0);
      if (shaders) {
        EXPECT_EQ(shaders->package().shaders().at(0).program, all[shown].shaders->shaders().at(0).program);
      }
    }
  }
  auto drawn = run(shots, p);
  EXPECT_EQ(drawn[loop::kMixImplementation], p.frames.size());
  EXPECT_EQ(drawn["package.effect"], 5u) << "one for each picture with a shader";
}

// One job has one registry, so it takes the kernels of all its shots' surfaces, each once.
TEST_F(FilmTest, TheFormulasOfSeveralShotsAreOnePackage) {
  const auto surfaces = [](bool second) {
    eval::test::Package p;
    p.t().root = p.frames(2);
    p.camera();
    const auto u = p.b.param(0), v = p.b.param(1);
    p.surface(0, u, v, u * v);
    if (second) p.surface(0, u, v, u + v * v);
    auto package = eval::test::build(p);
    ir::Diagnostics diag;
    return SceneWorkers(scene::OpenedScene::open(std::move(package->file), diag)).brought.formulas;
  };
  const auto one = surfaces(false), both = surfaces(true);
  ASSERT_EQ(one->surfaces().size(), 1u);
  ASSERT_EQ(both->surfaces().size(), 2u);
  for (const auto& in : {std::vector{one, both, one}, std::vector{both, one}, std::vector{one, one}}) {
    const auto joined = exprnodes::Package::join(in);
    EXPECT_EQ(joined->surfaces().size(), in[0] == in[1] ? 1u : 2u);
    EXPECT_EQ(joined->structures().size(), joined->surfaces().size());
    for (const auto& p : in)
      for (const auto& s : p->surfaces()) {
        const auto* found = joined->find(s.key.kernel, s.key.outputs);
        ASSERT_TRUE(found);
        EXPECT_EQ(found->structure, s.structure);
        EXPECT_EQ(found->constants, s.constants);
      }
  }
  const std::vector<std::shared_ptr<const exprnodes::Package>> none;
  EXPECT_EQ(add_kernels(*with.registry, exprnodes::Package::join(none))->content_hash(),
            add_kernels(*with.registry, std::make_shared<const exprnodes::Package>())->content_hash());
}

}  // namespace
}  // namespace palladion::render::source::test
