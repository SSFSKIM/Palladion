// What a large mesh whose points are data over time costs a frame: its posing, its structures and rays that ask them. Run by
// hand: pld-posed-rays ACROSS DOWN STEPS FRAMES [refitted|rebuilt]
#include <algorithm>
#include <cstdio>

#include "block_build.h"
#include "scenes.h"

namespace palladion::render::rays::test {
namespace {
namespace st = shapes::testing;

struct Asked {
  U across = 1499, down = 1269, steps = 2, frames = 12;
  bool refitted = true;
} asked;

/// Waves on a pool, `at` seconds on.
std::vector<std::uint8_t> water(const st::Mesh& m, double at) {
  st::Sample s;
  for (U i = 0; i < m.points; ++i) {
    const double x = 16. * (i % (asked.across + 1)) / asked.across - 8, y = 13.5 * (i / (asked.across + 1)) / asked.down - 6.75;
    const double a = 1.7 * x + 3 * at, b = 9 * y + 2.5 * x - 7 * at, c = 31 * x - 23 * y + 11 * at;
    s.places.push_back({x, y, .3 * std::sin(a) + .05 * std::sin(b) + .008 * std::sin(c)});
    s.speeds.push_back({0, 0, .9 * std::cos(a) - .35 * std::cos(b) + .088 * std::cos(c)});
  }
  return st::block(s);
}

TEST(Package, PosedRays) {
  gpu::DeviceOptions options = gpu::testkit::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  ASSERT_TRUE(dev->facts().rays.enabled) << gpu::rayRefusal(dev->facts());
  auto blobs = std::make_shared<st::Blobs>();
  const st::Mesh m = st::grid(asked.across, asked.down);
  const auto raw = m.bytes();
  scene::Shape s;
  s.mesh = ir::blake3(raw), s.step = 1 / 24.f, s.carried = true;
  s.points = s.vertices = m.points, s.triangles = U(m.indices.size() / 3);
  constexpr U kSamples = 5;  // the first far from the others, as a film's start is
  for (U k = 0; k < kSamples; ++k) s.samples.push_back(blobs->add(water(m, k ? 3 + k / 24. : 0)));
  if (asked.refitted) s.rest = s.samples[0];
  const regions::ResourceFn resources = [&](const ir::Hash&) { return std::span<const std::uint8_t>(raw); };
  World w(*dev, nullptr, asked.steps);
  w.blobs = blobs;
  ASSERT_NO_FATAL_FAILURE(w.open());
  w.change = [](InstanceContext& c) { c.time_each_dispatch = true; };
  w.resolver.policy = [](const ProductRequest&) { return Answer::Publish; };
  w.ask->width = 1920, w.ask->height = 1080;
  const float tall = .5f, wide = tall * 16 / 9;
  const float corner[3]{-wide, tall, -1}, light[3]{.43f, .3f, .85f};
  for (int k = 0; k < 3; ++k) w.ask->corner[k] = corner[k], w.ask->light[k] = light[k];
  w.ask->eye[2] = 9, w.ask->across[0] = 2 * wide / 1920, w.ask->down[1] = -2 * tall / 1080;
  std::map<std::string, std::vector<double>> took;
  for (U f = 0; f < asked.frames; ++f) {
    s.at.clear();
    const U from = 1 + f % (kSamples - 2);
    for (U k = 0; k < asked.steps; ++k) s.at.push_back({from, from + 1, (float(k) + .5f + .01f * float(f)) / float(asked.steps)});
    s.middle = s.at[0];
    scene::Draw3 d = draw(s.mesh, {at(0)});
    d.kind = scene::Draw3::Kind::Shape, d.shape = std::make_shared<const scene::Shape>(s);
    const auto shown = frame({d});
    ASSERT_NO_FATAL_FAILURE(w.frame(shown, resources, formulas(shown), f));
    std::map<std::string, double> frame;
    for (const auto& [name, ns] : w.spent()) frame[name] += double(ns) / 1e6;
    if (f == 0) {
      for (const auto& [name, v] : frame) std::printf("first  %-60s %8.3f ms\n", name.c_str(), v);
      continue;
    }
    if (f == 1) continue;  // memory is still cold
    for (const auto& [name, v] : frame) took[name].push_back(v);
  }
  std::printf("%u points, %u triangles, %u moments, %s\n", s.points, s.triangles, asked.steps, asked.refitted ? "refitted" : "rebuilt");
  for (auto& [name, v] : took) {
    std::ranges::sort(v);
    std::printf("median %-60s %8.3f ms\n", name.c_str(), v[v.size() / 2]);
  }
  EXPECT_EQ(dev->errorCount(), 0u);
}

}  // namespace
}  // namespace palladion::render::rays::test

int main(int argc, char** argv) {
  using palladion::render::rays::test::asked;
  ::testing::InitGoogleTest(&argc, argv);
  const auto number = [&](int k) { return std::uint32_t(std::stoul(argv[k])); };
  if (argc > 2) asked.across = number(1), asked.down = number(2);
  if (argc > 3) asked.steps = number(3);
  if (argc > 4) asked.frames = std::max(3u, number(4));
  if (argc > 5) asked.refitted = std::string(argv[5]) != "rebuilt";
  return RUN_ALL_TESTS();
}
