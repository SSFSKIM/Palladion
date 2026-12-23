// A film's source over the packages it is made of (film.h), with no GPU: each frame is what its package's own source makes
// of it, and a film of many shots holds a few of them.
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <future>
#include <map>
#include <mutex>
#include <numeric>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "palladion/gpu/trace.h"
#include "palladion/graph/key.h"
#include "palladion/render/exprnodes/package.h"
#include "palladion/render/source/film.h"
#include "palladion/render/source/setup.h"
#include "palladion/scene/description.h"
#include "scene_build.h"

namespace palladion::render::source::test {
namespace {

using Scene = std::shared_ptr<const scene::OpenedScene>;

// A triangle that goes `far` over `moves` frames, and rests for `rests`.
Scene shot_scene(double far, int moves, int rests) {
  using eval::test::constant;
  eval::test::Package p;
  const auto span = p.frames(moves);
  p.t().root = p.seq({span, p.frames(rests)});
  p.camera();
  p.tween(p.mesh(0), schema::PropertyId::Translation, span, constant({0, 0, 0}), constant({far, 0, 0}));
  auto package = eval::test::build(p);
  if (!package) return nullptr;
  ir::Diagnostics diag;
  auto opened = scene::OpenedScene::open(std::move(package->file), diag);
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
      EXPECT_EQ(got->context->description->digest, expected->context->description->digest);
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
        const auto* found = joined->find(s.key.kernel, s.outputs_hash);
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
