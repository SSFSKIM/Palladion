// The scene's nodes on a GPU that has rays: whatever way a frame builds them, rays meet what the CPU finds in the
// frame's description.
#include "oracle.h"
#include "scenes.h"

namespace palladion::render::rays::test {
namespace {
namespace tk = gpu::testkit;

scene::Mat4 turned(float angle, float x, float y, float z, float size = 1, float mirror = 1) {
  const float c = std::cos(angle) * size, s = std::sin(angle) * size;
  return {mirror * c, mirror * s, 0, 0, -s * .8f, c * .8f, .6f * size, 0, s * .6f, -c * .6f, .8f * size, 0, x, y, z, 1};
}

/// Movers, stills, glass over glass, a mesh in both ways, a mirrored one, one that lies past another's edge, and surfaces
/// that stand still or bend.
std::shared_ptr<const scene::FrameDescription> crowd(U steps) {
  const auto moving = [&](float turn, float x, float y, float z, float size, float mirror = 1) {
    std::vector<scene::Mat4> out;
    for (U k = 0; k < steps; ++k) out.push_back(turned(turn + .07f * float(k), x + .11f * float(k), y, z - .05f * float(k), size, mirror));
    return out;
  };
  std::vector<scene::Draw3> draws{draw(meshes().cube, {turned(.4f, -1.8f, .4f, 0, 1.2f)}),
                                  draw(meshes().cube, moving(1.1f, 1.1f, -.6f, -.7f, 1.4f, -1)),
                                  draw(meshes().fan, moving(.2f, 0, 0, 1.2f, 3.1f)),
                                  draw(meshes().cube, moving(.3f, .1f, .2f, 2.6f, .8f), true),
                                  draw(meshes().cube, {turned(.9f, -.4f, -.3f, 3.4f, .7f)}, true),
                                  draw(meshes().hills, {turned(.15f, .2f, -.3f, -1, 4.4f)}),
                                  draw(meshes().hills, moving(.6f, -3, 1, 2, 1.1f), true), ring(steps), ring(1)};
  draws[1].casts_shadows = false;
  scene::seal(draws[1]);
  draws.back().model = moving(.5f, 2.5f, 1.5f, 1, .9f);
  scene::seal(draws.back());
  return frame(std::move(draws));
}

/// Asks the scene as `w` builds it, and holds it to the CPU's answer.
void expect_the_scene(World& w, const std::shared_ptr<const scene::FrameDescription>& d, const std::string& how) {
  SCOPED_TRACE(how);
  Rays rays(7);
  const auto first = rays.from_camera(*d->view, 2000);
  w.ask->rays = first;
  ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d), 0, true));
  const Oracle oracle(d, resources(), w.ask->streams, w.steps);
  const auto met = oracle.ask(first);
  Compared c = compare(first, w.ask->hits, met);
  EXPECT_EQ(c.wrong, 0u) << c.first;
  EXPECT_LT(c.at_edges, c.rays / 50);
  EXPECT_GT(c.met, c.rays / 8);
  EXPECT_GT(c.glass, c.rays / 100);
  w.ask->rays = rays.onward(first, met, {.3, .5, .8});
  ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d), 1, true));
  c = compare(w.ask->rays, w.ask->hits, oracle.ask(w.ask->rays));
  EXPECT_EQ(c.wrong, 0u) << c.first;
  EXPECT_LT(c.at_edges, c.rays / 50);
  EXPECT_GT(c.met, c.rays / 20);
  std::printf("[rays] %s: %u rays onward, %u met, %u through glass, %u at edges\n", how.c_str(), c.rays, c.met, c.glass, c.at_edges);
}

#define PLD_RAYS_OPEN(dev)                                                          \
  gpu::DeviceOptions dev##Options = tk::options();                                  \
  dev##Options.rays = true;                                                         \
  PLD_GPU_OPEN(dev, dev##Options);                                                  \
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());

TEST(SceneRaysGpu, RaysMeetWhatTheDescriptionHasHoweverItIsBuilt) {
  PLD_RAYS_OPEN(dev);
  std::printf("[rays] device %s\n", tk::validationTag(*dev).c_str());
  for (const U steps : {1u, 4u, 8u, 16u}) {
    World w(*dev, nullptr, steps);
    ASSERT_NO_FATAL_FAILURE(w.open());
    const auto d = crowd(steps);
    const std::string s = std::to_string(steps) + " steps";
    ASSERT_NO_FATAL_FAILURE(expect_the_scene(w, d, s + ", published"));
    EXPECT_EQ(w.attempts.size(), 1u) << "the second frame has nothing to find out";
    w.resolver.forget();
    w.chooser.name = kRebuilt;
    ASSERT_NO_FATAL_FAILURE(expect_the_scene(w, d, s + ", published again, surfaces rebuilt"));
    w.resolver.forget();
    w.resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
    ASSERT_NO_FATAL_FAILURE(expect_the_scene(w, d, s + ", kept, surfaces rebuilt"));
    w.chooser.name = kRefitted;
    ASSERT_NO_FATAL_FAILURE(expect_the_scene(w, d, s + ", kept, surfaces refitted"));
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The first time a mesh is published the frame is made twice; after that its size is known, and it is the same.
TEST(SceneRaysGpu, AMeshIsCompactedToTheSameSizeEveryTime) {
  PLD_RAYS_OPEN(dev);
  World w(*dev, nullptr, 1);
  ASSERT_NO_FATAL_FAILURE(w.open());
  w.ask->rays = Rays(1).from_camera(*crowd(1)->view, 64);
  const auto stored = [&] {
    std::uint64_t bytes = 0;
    for (const ProductAnswer& a : w.attempts.back().answers)
      if (a.product && a.product->component(0).kind == gpu::SlotKind::Structure) bytes = std::max(bytes, a.product->component(0).bytes);
    return bytes;
  };
  const auto d = frame({draw(meshes().hills, {at(0)}), draw(meshes().cube, {at(0)})});
  std::uint64_t whole = 0, compact = 0;
  for (U k = 0; k < 8; ++k) {
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    EXPECT_EQ(w.attempts.size(), k ? 1u : 2u);
    if (!k)
      for (const ProductAnswer& a : w.attempts.front().answers)
        if (a.product) whole = std::max(whole, a.product->component(0).bytes);
    if (!k) compact = stored();
    EXPECT_EQ(stored(), compact);
    w.resolver.forget();
  }
  EXPECT_LT(compact, whole * 6 / 10);
  std::printf("[rays] 28,800 triangles: %.2f MiB as built, %.2f MiB kept\n", double(whole) / 1048576, double(compact) / 1048576);
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::rays::test
