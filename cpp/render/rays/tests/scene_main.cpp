// pld-scene-rays: a package's frames as rays see them.
//
//   pld-scene-rays check PACKAGE STEPS FRAMES
//       Some frames spread over the package: rays from the camera and from what those meet, each held to the CPU's answer.
//   pld-scene-rays time PACKAGE STEPS FRAMES [MOMENTS] [WIDTH HEIGHT] [refitted|rebuilt]
//       Consecutive frames from the middle: what each pass of the scene's nodes takes, meshes read and all else built for
//       every frame, and the CPU's part: which draws cast and where, their key, and the stream's bytes. A picture of a ray to
//       the scene and one on to a light follows each, timed too.
//   pld-scene-rays fresh PACKAGE STEPS FRAMES ...
//       As `time`, with every structure built in every frame, as in one where what stands together changes.
//
// STEPS is the shutter's. One JSON object on standard output, times in milliseconds (medians).
#include <chrono>
#include <filesystem>
#include <iostream>

#include "oracle.h"
#include "palladion/eval/scene.h"
#include "palladion/render/source/package.h"

namespace palladion::render::rays::test {
namespace {

using Clock = std::chrono::steady_clock;
double ms(Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }
double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::ranges::sort(v);
  return v[v.size() / 2];
}

struct Asked {
  std::string mode, package, surfaces = kRefitted;
  U steps = 1, frames = 1, moments = kMoments, width = 1920, height = 1080;
};
Asked asked;

struct Opened {
  std::shared_ptr<source::SceneWorkers> workers;
  source::Blur blur;
  regions::ResourceFn resources;
  std::shared_ptr<const scene::FrameDescription> describe(std::int64_t frame) const {
    ir::Diagnostics diagnostics;
    auto d = workers->describe(frame, blur, diagnostics);
    EXPECT_FALSE(diagnostics.has_errors());
    return d;
  }
};

void opened(const World& w, Opened& o) {
  ir::Diagnostics diagnostics;
  const auto scene = scene::OpenedScene::open_file(asked.package, diagnostics);
  for (const auto& item : diagnostics.items()) std::cerr << item.to_json() << '\n';
  ASSERT_TRUE(scene);
  o.workers = std::make_shared<source::SceneWorkers>(scene);
  auto settings = *w.settings;
  settings.shutter_angle = asked.steps > 1 ? 180 : settings.shutter_angle;
  o.blur.shutter = eval::Shutter::of(settings);
  o.resources = [scene](const ir::Hash& id) { return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{}); };
}

// Towards the first sun, or up.
D3 light_of(const scene::Scene3& s) {
  for (const auto& lamp : s.lamps)
    if (lamp.kind == schema::LightKind::Directional)
      if (const auto& v = lamp.value; true) {
        const auto d = v.at(0).direction;
        return {-double(d[0]), -double(d[1]), -double(d[2])};
      }
  return {.2, .3, .9};
}

void check(World& w, const Opened& o) {
  const std::int64_t duration = o.workers->scene->duration();
  Compared all;
  std::size_t triangles = 0, placed = 0, frames = 0;
  std::string wrong;
  for (U k = 0; k < asked.frames; ++k) {
    const std::int64_t frame = duration * (2 * k + 1) / (2 * asked.frames);
    const auto d = o.describe(frame);
    const auto casters = Casters::of(d, asked.steps);
    if (!casters) continue;
    ++frames;
    Rays rays(U(frame) + 1);
    const auto first = rays.from_camera(*d->view, 1500);
    w.ask->rays = first;
    ASSERT_NO_FATAL_FAILURE(w.frame(d, o.resources, o.workers->brought.formulas, 0, true));
    const Oracle oracle(d, o.resources, w.ask->streams, asked.steps);
    const auto met = oracle.ask(first);
    const auto take = [&](const std::vector<Ray>& r, const std::vector<Answer3>& a) {
      const Compared c = compare(r, w.ask->hits, a, slack_of(w.d));
      all.rays += c.rays, all.met += c.met, all.glass += c.glass, all.at_edges += c.at_edges, all.wrong += c.wrong;
      if (wrong.empty() && c.wrong) wrong = "frame " + std::to_string(frame) + ": " + c.first;
    };
    take(first, met);
    w.ask->rays = rays.onward(first, met, light_of(*d->scene3));
    if (!w.ask->rays.empty()) {
      ASSERT_NO_FATAL_FAILURE(w.frame(d, o.resources, o.workers->brought.formulas, 1, true));
      take(w.ask->rays, oracle.ask(w.ask->rays));
    }
    triangles = std::max(triangles, oracle.triangles()), placed = std::max(placed, casters->placed.size());
  }
  std::printf("{\"mode\":\"check\",\"steps\":%u,\"frames\":%zu,\"instances\":%zu,\"triangles\":%zu,\"rays\":%u,\"met\":%u,\"glass\":%u,"
              "\"at_edges\":%u,\"wrong\":%u}\n",
              asked.steps, frames, placed, triangles, all.rays, all.met, all.glass, all.at_edges, all.wrong);
  EXPECT_EQ(all.wrong, 0u) << wrong;
  EXPECT_LE(all.at_edges, all.rays / 50);
  EXPECT_GT(all.met, 0u);
}

void time(World& w, const Opened& o) {
  const std::int64_t duration = o.workers->scene->duration(), from = duration / 2;
  w.change = [](InstanceContext& c) { c.time_each_dispatch = true; };
  // Meshes stay from frame to frame. What a frame moves is another in every one, which nobody would keep.
  w.resolver.policy = [](const ProductRequest& r) { return r.label.starts_with(kPartForm) && asked.mode != "fresh" ? Answer::Publish : Answer::Keep; };
  w.ask->width = asked.width, w.ask->height = asked.height;
  std::map<std::string, std::vector<double>> took;
  std::vector<double> cast, key, prepared, recorded;
  std::size_t placed = 0, structures = 0, draws = 0;
  std::uint64_t mesh_bytes = 0;
  for (U k = 0; k < asked.frames + 2; ++k) {
    const auto d = o.describe(std::min(from + std::int64_t(k), duration - 1));
    const auto t0 = Clock::now();
    const auto casters = Casters::of(d, asked.steps, asked.moments);
    const auto t1 = Clock::now();
    ASSERT_TRUE(casters);
    GraphBuilder b(*w.registry);
    (void)add_scene(b, *casters);
    const auto t2 = Clock::now();
    const auto eye = Rays(1).from_camera(*d->view, 1).front();
    // The picture's corner rays, from the camera's own axes.
    {
      const auto& c = d->view->steps[d->view->steps.size() / 2];
      const auto& m = c.view_from_world;
      const double tall = std::tan(c.vertical_fov / 2), wide = tall * d->view->frame_size[0] / d->view->frame_size[1];
      const D3 light = light_of(*d->scene3);
      const double n = std::sqrt(dotted(light, light));
      for (int i = 0; i < 3; ++i) {
        const double x = m[4 * i], y = m[4 * i + 1], z = m[4 * i + 2];
        w.ask->eye[i] = eye.from[i];
        w.ask->corner[i] = float(eye.from[i] - z - wide * x + tall * y);
        w.ask->across[i] = float(2 * wide / asked.width * x), w.ask->down[i] = float(-2 * tall / asked.height * y);
        w.ask->light[i] = float(light[i] / n);
      }
    }
    ASSERT_NO_FATAL_FAILURE(w.frame(d, o.resources, o.workers->brought.formulas, k, false, asked.moments));
    if (k < 2) continue;  // the first builds the meshes, the second meets memory still cold
    cast.push_back(ms(t1 - t0)), key.push_back(ms(t2 - t1)), prepared.push_back(w.prepared), recorded.push_back(w.recorded);
std::map<std::string, double> frame;
    for (const auto& [name, ns] : w.spent()) frame[name.substr(name.find('.', name.find('#')) + 1)] += double(ns) / 1e6;
    for (const auto& [name, v] : frame) took[name].push_back(v);
    placed = casters->placed.size(), structures = casters->structures.size(), draws = d->scene3->draws.size();
    mesh_bytes = 0;
    for (const ProductAnswer& a : w.attempts.back().answers)
      if (a.product)
        for (std::size_t c = 0; c < a.product->components(); ++c)
          if (a.product->component(c).kind == gpu::SlotKind::Structure) mesh_bytes += a.product->component(c).bytes;
  }
  std::printf("{\"mode\":\"time\",\"steps\":%u,\"moments\":%u,\"frames\":%u,\"draws\":%zu,\"instances\":%zu,\"structures\":%zu,"
              "\"kept_mib\":%.2f,\"cpu_casters_ms\":%.3f,\"cpu_key_ms\":%.3f,\"cpu_prepare_ms\":%.3f,\"cpu_record_ms\":%.3f",
              asked.steps, asked.moments, asked.frames, draws, placed, structures, double(mesh_bytes) / 1048576, median(cast), median(key), median(prepared), median(recorded));
  for (const auto& [name, v] : took) std::printf(",\"%s_ms\":%.4f", name.c_str(), median(v));
  std::printf("}\n");
}

// The CPU's part alone, on a description just made and again on the same one.
TEST(Package, Rays) {
  if (asked.mode == "cpu") {
    ir::Diagnostics diagnostics;
    const auto scene = scene::OpenedScene::open_file(asked.package, diagnostics);
    ASSERT_TRUE(scene);
    source::SceneWorkers workers(scene);
    schema::PresetSettingsT settings;
    settings.shutter_steps = asked.steps, settings.shutter_angle = 180;
    const source::Blur blur{eval::Shutter::of(settings)};
    std::vector<double> first, again;
    for (U k = 0; k < asked.frames; ++k) {
      const auto d = workers.describe(scene->duration() / 2 + k, blur, diagnostics);
      for (auto* to : {&first, &again}) {
        const auto t0 = Clock::now();
        const auto c = Casters::of(d, asked.steps, asked.moments);
        to->push_back(ms(Clock::now() - t0));
      }
    }
    std::printf("{\"mode\":\"cpu\",\"first_ms\":%.3f,\"again_ms\":%.3f}\n", median(first), median(again));
    return;
  }
  gpu::DeviceOptions options = gpu::testkit::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  ASSERT_TRUE(dev->facts().rays.enabled) << gpu::rayRefusal(dev->facts());
  World w(*dev, nullptr, asked.steps);
  ASSERT_NO_FATAL_FAILURE(w.open());
  Opened o;
  ASSERT_NO_FATAL_FAILURE(opened(w, o));
  w.chooser.name = asked.surfaces;
  if (asked.mode == "check") check(w, o);
  else time(w, o);
  EXPECT_EQ(dev->errorCount(), 0u);
}

}  // namespace
}  // namespace palladion::render::rays::test

int main(int argc, char** argv) {
  using palladion::render::rays::test::asked;
  ::testing::InitGoogleTest(&argc, argv);
  const auto number = [&](int k) { return std::uint32_t(std::stoul(argv[k])); };
  if (argc < 5) return std::fprintf(stderr, "usage: pld-scene-rays check|time PACKAGE STEPS FRAMES [MOMENTS] [WIDTH HEIGHT] [refitted|rebuilt]\n"), 2;
  asked.mode = argv[1], asked.package = argv[2], asked.steps = number(3), asked.frames = number(4);
  if (argc > 5) asked.moments = number(5);
  if (argc > 7) asked.width = number(6), asked.height = number(7);
  if (argc > 8) asked.surfaces = std::string("surface_rays.") + argv[8];
  return RUN_ALL_TESTS();
}
