// The shares on a GPU that has rays, against their closed forms and against themselves drawn in other ways.
#include <map>
#include <random>
#include <span>

#include "palladion/render/cuts/in_frame.h"
#include "scenes.h"
#include "surfaces_here.h"

namespace palladion::render::shadows::test {
namespace {
namespace tk = gpu::testkit;

#define PLD_SHADOWS_OPEN(dev)                       \
  gpu::DeviceOptions dev##Options = tk::options();  \
  dev##Options.rays = true;                         \
  PLD_GPU_OPEN(dev, dev##Options);                  \
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts()); \
  if (const auto why = view3d::test::surfaces_refusal(*dev); !why.empty()) GTEST_SKIP() << why;
// What serves the shaders that a package's surfaces wear, which a Mac draws none of, and the second view of a shutter.
#define PLD_VULKAN_ALONE(dev) \
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";

// 1,024 rays a surface to compare with are some billions in a submission: seconds on a Mac without hardware for rays and
// on a processor, whose watchdogs end them. The shares beside them are the same kernels', which the other tests ask there.
#define PLD_MANY_RAYS() \
  if (tk::executor() != "vulkan") GTEST_SKIP() << "1,024 rays a surface outlast the watchdog of " << tk::executor()

const Box kFloor{{0, 0, -.5f}, {8, 8, .5f}};

struct Off {
  double mean = 0, worst = 0;
  U pixels = 0, half = 0;  // half: those in part shadow
};
/// Every seventh pixel of the floor against `expected`.
template <class F>
Off off(const World& w, F&& expected, U lamp = 0, float tall = 2) {
  Off o;
  for (U y = 3; y < w.ask->height; y += 7)
    for (U x = 3; x < w.ask->width; x += 7) {
      const Seen& s = w.seen[std::size_t(y) * w.ask->width + x];
      if (std::abs(s.arrives[3] - 20) > .001f) continue;  // the plate
      const double e = expected(place(*w.ask, x, y, tall)), a = std::abs(s.arrives[lamp] - e);
      o.mean += a, o.worst = std::max(o.worst, a), ++o.pixels;
      o.half += e > .02 && e < .98;
    }
  o.mean /= o.pixels;
  return o;
}

// The edge of a plate at a height: as wide as the sun is seen from there, and in between the share of a disc that a line
// leaves.
TEST(ShadowsGpu, ASunsEdgeIsAsWideAsTheSunIsSeen) {
  PLD_SHADOWS_OPEN(dev);
  std::printf("[shadows] device %s\n", tk::validationTag(*dev).c_str());
  World w(*dev);
  w.ask->width = 960, w.ask->height = 540;
  ASSERT_NO_FATAL_FAILURE(w.open());
  // The last two are of millimetres: a ray starts no farther off its surface than the picture can tell.
  for (const auto& [angle, height] : {std::pair{.0093f, .5f}, {.0093f, 3.f}, {.05f, 1.f}, {.1f, 2.f}, {.05f, .003f}, {.0093f, .01f}}) {
    const Box plate{{-8, 0, height}, {8, 8, 1e-4f * std::min(height, 1.f)}};
    const double r = height * std::tan(angle / 2);
    const float tall = 24 * float(r);  // the camera sees the floor from where the plate ends, on half the picture
    const auto d = above({box(kFloor), box(plate)}, {sun({0, 0, 1}, angle)}, tall);
    w.capacities = {};
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    const Off o = off(w, [&](std::array<double, 2> at) {
      const double x = std::clamp(at[0] / r, -1., 1.);
      return .5 + (x * std::sqrt(1 - x * x) + std::asin(x)) / M_PI;
    }, 0, tall);
    std::printf("[shadows] a sun of %.4f, a plate %.1f m up, an edge of %.1f mm: %.4f off in the middle, %.3f at most, of %u, %u in part shadow\n", angle,
                height, 2000 * r, o.mean, o.worst, o.pixels, o.half);
    EXPECT_LT(o.mean, .002);
    EXPECT_LT(o.worst, .1);
    EXPECT_GT(o.half, 150u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A window far away hides behind a plate's edge evenly from one of its sides to the other, by its width across the edge and by
// its height along it.
TEST(ShadowsGpu, AWindowsEdgeIsAsWideAsTheWindowIsSeen) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 960, w.ask->height = 540;
  ASSERT_NO_FATAL_FAILURE(w.open());
  for (const auto& [wide, high] : {std::pair{.1f, .3f}, {.3f, .1f}}) {
    const Box plate{{-8, 0, 1}, {8, 8, 1e-4f}};
    const double r = std::tan(wide / 2);
    const float tall = 24 * float(r);
    const auto d = above({box(kFloor), box(plate)}, {window({0, 0, 1}, wide, high)}, tall);
    w.capacities = {};
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    const Off o = off(w, [&](std::array<double, 2> at) { return .5 + std::clamp(at[0] / r, -1., 1.) / 2; }, 0, tall);
    std::printf("[shadows] a window of %.1f by %.1f: %.4f off in the middle, %.3f at most, of %u, %u in part shadow\n", wide, high, o.mean, o.worst, o.pixels, o.half);
    EXPECT_LT(o.mean, .003);
    EXPECT_LT(o.worst, .1);
    EXPECT_GT(o.half, 150u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Plates of a known shape, one behind another, whole and translucent, before a slanting sun and before panels.
TEST(ShadowsGpu, BlockersOfKnownShapeTakeWhatTheyCover) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 640, w.ask->height = 360;
  ASSERT_NO_FATAL_FAILURE(w.open());
  const Box small{{.1f, .05f, .9f}, {.12f, .2f, 1e-4f}}, glass{{-.3f, .1f, .5f}, {.3f, .25f, 1e-4f}, .4f}, over{{-.2f, 0, .7f}, {.2f, .1f, 1e-4f}, .5f};
  const std::vector<scene::Lamp> lamps{sun({.3f, -.2f, 1}, .3f), panel(3, 1.2f, .6f), panel(2, .3f, .3f, .8f)};
  for (const std::vector<Box>& plates : {std::vector{small}, {small, glass, over}}) {
    std::vector<scene::Draw3> draws{box(kFloor)};
    for (const Box& p : plates) draws.push_back(box(p));
    const auto d = above(draws, lamps);
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    for (U j = 0; j < lamps.size(); ++j) {
      const CastLamp l = cast_lamp(lamps[j], 0);
      const Off o = off(w, [&](std::array<double, 2> at) { return summed(l, at, [&](const double (&v)[3]) { return left(plates, at, v); }, 64); }, j);
      std::printf("[shadows] %zu plates, lamp %u: %.4f off in the middle, %.3f at most, of %u, %u in part shadow\n", plates.size(), j, o.mean, o.worst, o.pixels, o.half);
      EXPECT_LT(o.mean, .01);
      EXPECT_LT(o.worst, .25);
      EXPECT_GT(o.half, 100u);
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A label painted on a pane of glass takes the light that falls on it, and the glass beside it what it did.
TEST(ShadowsGpu, WhatIsPaintedOnGlassIsInItsShadow) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 640, w.ask->height = 360;
  ASSERT_NO_FATAL_FAILURE(w.open());
  // So much of the glass, and what fades that and the label: glass that nobody sees has the label's shadow too.
  // Once the label is 25 of its pieces, which lie over one another at their edges: so many are found by their places.
  struct Case {
    float own, fade;
    bool pieces;
  };
  for (const auto& [own, fade, pieces] : {Case{.4f, 1, false}, {.01f, 1, false}, {.4f, .5f, false}, {.4f, 1, true}}) {
  // The label is on the upper of the pane's two faces alone, and a Box here stands for both.
  const Box pane{{-.1f, .1f, .5f}, {.4f, .3f, 1e-4f}, own * fade}, label{pane.at, {.2f, .15f, 1e-4f}, 1 - std::sqrt((1 - fade) / (1 - own * fade))};
  scene::Mark m;
  m.size = {1, 1}, m.near = -3, m.far = 3, m.full = .5f, m.none = .17f;
  scene::Draw3 glass = box(pane);
  glass.glass = true, glass.shared_fade = fade;
  glass.marks = {{std::make_shared<const scene::Mark>(m), {{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0}}, false}};
  if (pieces) {
    glass.marks.clear();
    const auto side = [](int k) { return std::pair{std::max(-.5 + .2 * k - .03, -.5), std::min(-.3 + .2 * k + .03, .5)}; };
    for (int k = 0; k < 25; ++k) {
      const auto [left, right] = side(k % 5);
      const auto [low, high] = side(k / 5);
      m.size = {float(right - left), float(high - low)};
      glass.marks.push_back({std::make_shared<const scene::Mark>(m), {{1, 0, 0, 0, 1, 0, 0, 0, 1, -(left + right) / 2, -(low + high) / 2, 0}}, false});
    }
  }
  const std::vector<scene::Lamp> lamps{sun({.3f, -.2f, 1}, .1f), panel(2, .3f, .3f, .8f)};
  const auto d = above({box(kFloor), glass}, lamps);
  ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
  for (U j = 0; j < lamps.size(); ++j) {
    const CastLamp l = cast_lamp(lamps[j], 0);
    const Off o = off(w, [&](std::array<double, 2> at) { return summed(l, at, [&](const double (&v)[3]) { return left({pane, label}, at, v); }, 64); }, j);
    std::printf("[shadows] a label on glass, %.2f and %.1f, lamp %u: %.4f off in the middle, %.3f at most, of %u, %u in part shadow\n", own, fade, j, o.mean, o.worst, o.pixels, o.half);
    EXPECT_LT(o.mean, .004);
    EXPECT_LT(o.worst, .1);  // the pane is flat: what of its paint fades by how far rays are apart is asked along it
    EXPECT_GT(o.half, 30u);
  }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// So does one that keeps its form on a pane that is sheared far: how far rays that share an answer are apart is asked of the mark as
// the scene has it.
TEST(ShadowsGpu, WhatIsPaintedOnShearedGlassIsInItsShadow) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 640, w.ask->height = 360;
  ASSERT_NO_FATAL_FAILURE(w.open());
  constexpr float kShear = 4;
  const Box pane{{-.1f, .1f, .5f}, {.4f, .3f, 1e-4f}, .4f};
  scene::Mark m;
  m.size = {1, 1}, m.near = -3, m.far = 3, m.full = .5f, m.none = .17f;
  scene::Draw3 glass = box(pane);
  glass.glass = true;
  glass.model[0].turn[4] = kShear * pane.half[1];
  glass.marks = {{std::make_shared<const scene::Mark>(m), {{1, 0, 0, kShear * pane.half[1] / pane.half[0], 1, 0, 0, 0, 1, 0, 0, 0}}, false}};
  const std::vector<scene::Lamp> lamps{sun({.3f, -.2f, 1}, .1f), panel(2, .3f, .3f, .8f)};
  const auto d = above({box(kFloor), glass}, lamps);
  ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
  for (U j = 0; j < lamps.size(); ++j) {
    const CastLamp l = cast_lamp(lamps[j], 0);
    const auto passes = [&](std::array<double, 2> at, const double (&v)[3]) {
      const double t = pane.at[2] / v[2], x = at[0] + v[0] * t - pane.at[0], y = at[1] + v[1] * t - pane.at[1];
      const auto one = [](bool in, double alpha) { return in ? (1 - alpha) * (1 - alpha) : 1.; };
      return one(std::abs(x - kShear * y) < pane.half[0] && std::abs(y) < pane.half[1], pane.alpha) *
             one(std::abs(x) < .5 * pane.half[0] && std::abs(y) < .5 * pane.half[1] && std::abs(x - kShear * y) < pane.half[0], 1);
    };
    const Off o = off(w, [&](std::array<double, 2> at) { return summed(l, at, [&](const double (&v)[3]) { return passes(at, v); }, 64); }, j);
    std::printf("[shadows] a label on sheared glass, lamp %u: %.4f off in the middle, %.3f at most, of %u, %u in part shadow\n", j, o.mean, o.worst, o.pixels, o.half);
    EXPECT_LT(o.mean, .004);
    EXPECT_LT(o.worst, .1);
    EXPECT_GT(o.half, 30u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Balls: one far enough to be a disc, one so near and large that it fills a quarter of the floor's sky, one of no size, one
// under a cone; behind a plate, and behind glass.
TEST(ShadowsGpu, ABallsShadowIsWhatHidesIt) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 640, w.ask->height = 360;
  ASSERT_NO_FATAL_FAILURE(w.open());
  const Box small{{.1f, .05f, .3f}, {.12f, .2f, 1e-4f}}, glass{{-.3f, .1f, .2f}, {.3f, .25f, 1e-4f}, .4f};
  const std::vector<scene::Lamp> lamps{ball({.3f, -.2f, 2}, .1f), ball({-.2f, 0, .9f}, .5f), ball({.5f, .3f, .8f}, 0)};
  for (const std::vector<Box>& plates : {std::vector{small}, {small, glass}}) {
    std::vector<scene::Draw3> draws{box(kFloor)};
    for (const Box& p : plates) draws.push_back(box(p));
    const auto d = above(draws, lamps);
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    for (U j = 0; j < lamps.size(); ++j) {
      const CastLamp l = cast_lamp(lamps[j], 0);
      const Off o = off(w, [&](std::array<double, 2> at) { return summed(l, at, [&](const double (&v)[3]) { return left(plates, at, v); }, 64); }, j);
      std::printf("[shadows] %zu plates, a ball of %.2f m: %.4f off in the middle, %.3f at most, of %u, %u in part shadow\n", plates.size(), lamps[j].value.values[0].radius, o.mean, o.worst, o.pixels, o.half);
      EXPECT_LT(o.mean, .01);
      EXPECT_LT(o.worst, j == 2 ? 1.01 : .25);  // a point's edge falls inside a pixel
      if (j != 2 || plates.size() > 1) EXPECT_GT(o.half, j == 0 && plates.size() == 1 ? 10u : 100u);
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A lamp nearly all of which is under a surface's horizon still says of every pixel whether what shows of it is hidden: behind a
// wall none of the floor is lit, and behind half a wall half of it.
TEST(ShadowsGpu, OfALampUnderTheHorizonWhatIsAboveItIsAsked) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 640, w.ask->height = 360;
  ASSERT_NO_FATAL_FAILURE(w.open());
  const Box floor{{0, 0, -.5f}, {1.2f, .9f, .5f}}, whole{{1.4f, 0, 0}, {.01f, 4, 2}}, half{{1.4f, 2, 0}, {.01f, 2, 2}};
  const std::vector<scene::Lamp> lamps{ball({3, 0, -.11f}, .12f), ball({2.4f, .2f, -.35f}, .5f), sun({1, 0, -.045f}, .1f)};
  for (const Box& wall : {whole, half}) {
    const auto d = above({box(floor), box(wall)}, lamps);
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    for (U j = 0; j < lamps.size(); ++j) {
      const CastLamp l = cast_lamp(lamps[j], 0);
      const Off o = off(w, [&](std::array<double, 2> at) { return summed(l, at, [&](const double (&v)[3]) { return std::abs(at[1] + v[1] * (wall.at[0] - at[0]) / v[0] - wall.at[1]) < wall.half[1] ? 0. : 1.; }); }, j);
      std::printf("[shadows] %s wall, lamp %u: %.4f off in the middle, %.3f at most, of %u, %u in part shadow\n", wall.at[1] == 0 ? "a whole" : "half a", j, o.mean, o.worst, o.pixels, o.half);
      EXPECT_LT(o.mean, .01);
      EXPECT_LT(o.worst, view3d::many_lamps(*d->scene3) ? .4 : .25);  // a lamp of many that gives little has few rays
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A lamp in a box of its own, solid or glass: the box is in no way of this lamp's light and in that of another, and a plate
// beyond it is in both.
TEST(ShadowsGpu, WhatALampStandsInTakesNoneOfItsLight) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 320, w.ask->height = 180;
  ASSERT_NO_FATAL_FAILURE(w.open());
  const Box plate{{.4f, .1f, .3f}, {.2f, .2f, 1e-3f}};
  for (const float alpha : {1.f, .5f}) {
    Box shade{{0, 0, 1}, {.2f, .2f, .2f}, alpha}, second{{0, .1f, .7f}, {.1f, .05f, .02f}, alpha};
    std::vector<scene::Lamp> bare{ball({0, 0, 1}, .05f), sun({.2f, .1f, 1}, .02f)};
    ASSERT_NO_FATAL_FAILURE(w.frame(above({box(kFloor), box(plate)}, bare), resources(), formulas(above({}, {}))));
    const auto want = w.seen;
    bare[0].stands_in = {1, 2};
    ASSERT_NO_FATAL_FAILURE(w.frame(above({box(kFloor), box(shade), box(second), box(plate)}, bare), resources(), formulas(above({}, {}))));
    U floor = 0, dark = 0;
    double most = 0;
    for (std::size_t k = 0; k < want.size(); ++k) {
      if (std::abs(want[k].arrives[3] - 20) > .001f || std::abs(w.seen[k].arrives[3] - 20) > .001f) continue;
      ++floor, most = std::max(most, double(std::abs(want[k].arrives[0] - w.seen[k].arrives[0])));
      dark += w.seen[k].arrives[1] < want[k].arrives[1] - .2f;
    }
    std::printf("[shadows] a ball in a box of alpha %.1f: %.3f off at most what it gives without, of %u; %u pixels of the sun's light it takes\n", alpha, most, floor, dark);
    EXPECT_LT(most, .04);
    EXPECT_GT(dark, 500u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A plate that is in one lamp's way and not in the other's, whichever of the two is drawn first: each lamp's share is what it
// would be in a frame of what it meets alone. The two lie in different nodes, and one that meets nothing in a node without a scene.
TEST(ShadowsGpu, AThingIsInTheWayOfTheLampsThatItIsToldToBe) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 320, w.ask->height = 180;
  ASSERT_NO_FATAL_FAILURE(w.open());
  const Box plate{{.4f, .1f, .3f}, {.2f, .2f, 1e-3f}}, pane{{-.3f, -.2f, .4f}, {.3f, .2f, 1e-3f}, .5f};
  const std::vector<scene::Lamp> lamps{ball({0, 0, 1}, .05f), sun({.2f, .1f, 1}, .02f), sun({-.4f, .1f, 1}, .05f)};
  const auto alone = [&](std::vector<Box> plates, const scene::Lamp& lamp) {
    std::vector<scene::Draw3> draws{box(kFloor)};
    for (const Box& p : plates) draws.push_back(box(p));
    w.ask->node = 0;
    EXPECT_NO_FATAL_FAILURE(w.frame(above(draws, {lamp}), resources(), formulas(above({}, {}))));
    return w.seen;
  };
  // The floor casts too, on nothing. The first lamp meets both, the second the pane, the third nothing.
  const std::vector<std::vector<Seen>> want{alone({plate, pane}, lamps[0]), alone({pane}, lamps[1])};
  const auto d = above({box(kFloor), box(plate), box(pane)}, lamps, 2, {{7, 3}, {7, 1}}, {1, 2, 1});
  ASSERT_EQ(view3d::share_nodes(*d->scene3).size(), 3u);
  EXPECT_EQ(view3d::shares_where(*d->scene3), (std::array<U, 2>{1 | 4 << 8 | 7 << 16, 0}));
  for (U n = 0; n < 3; ++n) {
    w.ask->node = n;
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(above({}, {}))));
    U floor = 0, dark = 0;
    double most = 0;
    for (std::size_t k = 0; k < w.seen.size(); ++k) {
      if (std::abs(w.seen[k].arrives[3] - 20) > .001f) continue;
      const float here = w.seen[k].arrives[0], there = n < 2 ? want[n][k].arrives[0] : 1;
      if (n == 1 && std::abs(want[n][k].arrives[3] - 20) > .001f) continue;
      ++floor, dark += here < .9f, most = std::max(most, double(std::abs(here - there)));
    }
    std::printf("[shadows] lamp %u of three with a set each: %.4f off at most what it gives alone, of %u, %u of them in shadow\n", n, most, floor, dark);
    EXPECT_LT(most, view3d::many_lamps(*d->scene3) ? .1 : .02);  // of many, how many rays each has hangs on the others' light
    if (n < 2) EXPECT_GT(dark, 500u);
    else EXPECT_EQ(dark, 0u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A leaf before the sun: its near side is asked how much light reaches it from behind, where its colour answers to that. The
// near side of a slab finds the slab in the way. No other surface asks what it can't be lit by: all of it arrives, as far as
// such a surface is told.
TEST(ShadowsGpu, WhatAnswersLightIsAskedFromTheLampsSide) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 640, w.ask->height = 360;
  ASSERT_NO_FATAL_FAILURE(w.open());
  // The sheet has to be thinner than how far past a surface a ray to its other side begins, a fiftieth of a pixel (startOf).
  const Box sheet{{0, 0, -1e-5f}, {8, 8, 1e-5f}}, under{{.1f, .05f, -.8f}, {.3f, .2f, 1e-4f}}, over{{.1f, .05f, .8f}, {.3f, .2f, 1e-4f}};
  const scene::Vec3 below{.3f, -.2f, -1}, above_{.3f, -.2f, 1};
  const auto answers = std::make_shared<scene::ShaderCall>();
  answers->point = schema::ShaderPoint::PaintedSurface;
  for (const bool asks : {true, false})
    for (const Box& seen : {sheet, kFloor}) {
      std::vector<scene::Draw3> draws{box(seen), box(under)};
      if (asks) draws[0].shader = answers;
      const auto d = above(draws, {sun(below, .2f)});
      ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
      const CastLamp mirrored = cast_lamp(sun(above_, .2f), 0);
      const Off o = off(w, [&](std::array<double, 2> at) {
        if (!asks) return 1.;
        return seen.half[2] > .1f ? 0. : summed(mirrored, at, [&](const double (&v)[3]) { return left({over}, at, v); }, 64);
      });
      std::printf("[shadows] a %s that %s: %.4f off in the middle, %.3f at most, of %u, %u in part shadow\n", seen.half[2] > .1f ? "slab" : "sheet", asks ? "answers" : "does not", o.mean,
                  o.worst, o.pixels, o.half);
      EXPECT_LT(o.mean, .01);
      EXPECT_LT(o.worst, .25);
      if (asks && seen.half[2] < .1f) EXPECT_GT(o.half, 100u);
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

/// How often two pictures' first lamps differ by more than a rounding.
double differs(const std::vector<Seen>& a, const std::vector<Seen>& b) {
  std::size_t n = 0;
  for (std::size_t k = 0; k < a.size(); ++k) n += std::abs(a[k].arrives[0] - b[k].arrives[0]) > .02f;
  return double(n) / double(a.size());
}

// A sheet of glass that is scaled to nothing is in no scene for rays; what is opaque casts as before.
TEST(ShadowsGpu, GlassOfNoSizeTakesNoShadowAway) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 320, w.ask->height = 180;
  ASSERT_NO_FATAL_FAILURE(w.open());
  const Box plate{{0, 0, .5f}, {.4f, .4f, .01f}}, gone{{0, 0, 1}, {0, 0, 0}, .5f};
  const std::vector<scene::Lamp> lamps{sun({.3f, 0, 1}, .02f)};
  ASSERT_NO_FATAL_FAILURE(w.frame(above({box(kFloor), box(plate)}, lamps), resources(), formulas(above({}, {}))));
  const auto want = w.seen;
  ASSERT_NO_FATAL_FAILURE(w.frame(above({box(kFloor), box(plate), box(gone)}, lamps), resources(), formulas(above({}, {}))));
  EXPECT_EQ(differs(w.seen, want), 0);
  EXPECT_GT(std::ranges::count_if(want, [](const Seen& s) { return s.arrives[0] < .01f; }), 800);
}

/// A square sheet with stripes across x, three parts in eight of each solid, by an image that lies over it `times` times:
/// a mesh, or a formula over u from 0 to 1 or back.
struct Stripes {
  std::map<ir::Hash, std::vector<std::uint8_t>> bytes;
  ir::Hash mesh, plane, image;
  std::vector<U> outputs, rising;  // the second: as high as its leaf says
  ir::Hash lift;
  Stripes() {
    const auto keep = [&](std::span<const std::uint8_t> b) {
      const auto h = ir::blake3(b);
      bytes[h].assign(b.begin(), b.end());
      return h;
    };
    {
      const std::vector<double> p{-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0}, uv{0, 0, 1, 0, 1, 1, 0, 1};
      const std::vector<U> at{0, 1, 2, 0, 2, 3};
      flatbuffers::FlatBufferBuilder fb;
      fb.Finish(schema::CreateMeshDataDirect(fb, &p, nullptr, &uv, &at));
      mesh = keep({fb.GetBufferPointer(), fb.GetSize()});
    }
    {
      std::vector<std::uint8_t> px;
      for (U i = 0; i < 16 * 4; ++i) px.insert(px.end(), {90, 90, 90, std::uint8_t(i % 8 < 3 ? 255 : 0)});
      flatbuffers::FlatBufferBuilder fb;
      fb.Finish(schema::CreateImageDataDirect(fb, 16, 4, &px));
      image = keep({fb.GetBufferPointer(), fb.GetSize()});
    }
    eval::Builder b;
    const auto x = b.param(0) * 2.0 - 1.0, y = b.param(1) * 2.0 - 1.0;
    outputs = {x.id, y.id, (b.time() * 0.0).id};
    plane = keep(eval::serialize(b.graph));
    eval::Builder c;
    rising = {(c.param(0) * 2.0 - 1.0).id, (c.param(1) * 2.0 - 1.0).id, (c.time() * 1.0).id};
    lift = keep(eval::serialize(c.graph));
  }
  enum As { Mesh, Plane, Turned };
  scene::Draw3 sheet(As as, const Box& at, float times, float alpha = 1) const {
    scene::Draw3 d = box(at);
    if (as == Mesh) d.mesh = mesh;
    else d.mesh = {}, d.kind = scene::Draw3::Kind::Kernel, d.kernel = {plane, outputs, 1, {0}, 5, 3, as == Plane ? scene::Vec4{0, 1, 0, 1} : scene::Vec4{1, 0, 0, 1}};
    d.double_sided = true;
    scene::SurfaceMap m;
    m.image = image, m.to_image = {times, 0, 0, -1, 0, 1}, m.wrap_u = schema::Spread::Repeat;
    if (alpha < 1) m.kind = schema::SurfaceMapKind::Color, m.alpha = true, d.translucent = true, d.material.base_color[3] = alpha;
    else m.kind = schema::SurfaceMapKind::Cut, d.cut = .5f;
    d.maps = {m};
    return d;
  }
};

// Light goes through the holes that an image cuts into a sheet, and by its alpha through one that it thins; where the
// holes are smaller than what a pixel tells apart, by as much of the sheet as is none.
TEST(ShadowsGpu, LightGoesThroughHoles) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 640, w.ask->height = 360;
  ASSERT_NO_FATAL_FAILURE(w.open());
  const Stripes s;
  const auto from = [&](const ir::Hash& h) { const auto it = s.bytes.find(h); return it != s.bytes.end() ? std::span<const std::uint8_t>(it->second) : meshes()(h); };
  const Box at{{0, 0, .9f}, {.6f, .4f, 1}};
  const std::vector<scene::Lamp> lamps{sun({.5f, -.3f, 1}, .06f), panel(3, .4f, .4f, .9f)};
  for (const auto& [as, times, alpha] : {std::tuple{Stripes::Mesh, 1.f, 1.f}, {Stripes::Plane, 1.f, 1.f}, {Stripes::Turned, 1.f, 1.f}, {Stripes::Mesh, 1.f, .5f}, {Stripes::Mesh, 128.f, 1.f}}) {
    const auto d = above({box(kFloor), s.sheet(as, at, times, alpha)}, lamps);
    const auto packages = exprnodes::Package::open(from, exprnodes::surfaces_of({&d, 1}));
    ASSERT_NO_FATAL_FAILURE(w.frame(d, from, packages));
    for (U j = 0; j < lamps.size(); ++j) {
      const Off o = off(w, [&, as = as, times = times, alpha = alpha](std::array<double, 2> on) {
        return summed(cast_lamp(lamps[j], 0), on, [&](const double (&v)[3]) {
          const double t = at.at[2] / v[2], x = (on[0] + v[0] * t) / at.half[0], y = (on[1] + v[1] * t) / at.half[1];
          if (std::abs(x) >= 1 || std::abs(y) >= 1) return 1.;
          if (times > 1) return 1 - 3. / 8;
          const double u = as == Stripes::Turned ? (1 - x) / 2 : (1 + x) / 2;
          return std::fmod(u * 2, 1.) < 3. / 8 ? 1. - alpha : 1.;
        }, 96);
      }, j);
      std::printf("[shadows] stripes %d, %.0f times, alpha %.1f, lamp %u: %.4f off in the middle, %.3f at most, of %u, %u in part shadow\n", int(as), times, alpha, j, o.mean, o.worst, o.pixels, o.half);
      EXPECT_LT(o.mean, .012);
      EXPECT_LT(o.worst, .3);
      EXPECT_GT(o.half, 100u);
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

/// The frame with the cut faces that a frame's maker puts in.
cuts::Faced::Frame faced(const std::vector<scene::Draw3>& draws, std::vector<scene::Cutter> cutters, const std::vector<scene::Lamp>& lamps, U height) {
  static cuts::Faced all;
  scene::DescriptionBuilder b;
  const auto plain = above({}, {});
  b.view(*plain->view);
  for (const auto& l : lamps) b.lamp(l);
  for (auto d : draws) b.draw3(std::move(d));
  b.cutters(std::move(cutters));
  return all.of(b.finish(), resources(), height);
}
scene::Draw3 opened(const Box& at, std::vector<std::uint32_t> by, U steps = 1) {
  scene::Draw3 d = box(at, steps);
  d.body = true, d.cut_by = std::move(by);
  return d;
}
/// Upright, `size` wide and high, at `at`.
scene::Pose standing(std::array<double, 3> at, std::array<float, 3> size) {
  scene::Pose p;
  p.turn = {size[0], 0, 0, 0, 0, size[1], 0, 0, 0, 0, size[2], 0, 0, 0, 0, 1}, p.at = {at[0], at[1], at[2]};
  return p;
}
/// Takes what lies past `x` away.
scene::Pose past(double x) {
  scene::Pose p;
  p.turn = {0, 1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 1}, p.at = {x, 0, 0};
  return p;
}

// What a cutter took away casts no shadow, and its face does: a box cut by a half space is the smaller box, opaque or of
// glass, beside a body that is cut nowhere.
TEST(ShadowsGpu, ACutBodyCastsAsWhatIsLeftOfIt) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 640, w.ask->height = 360;
  ASSERT_NO_FATAL_FAILURE(w.open());
  const std::vector<scene::Lamp> lamps{sun({.5f, -.3f, 1}, .06f), panel(3, .4f, .4f, .9f)};
  for (const float alpha : {1.f, .5f}) {
    const Box whole{{0, 0, .5f}, {.6f, .3f, .3f}, alpha}, rest{{-.2f, 0, .5f}, {.4f, .3f, .3f}, alpha}, other{{-.9f, .6f, .4f}, {.2f, .2f, .2f}, alpha};
    auto f = faced({box(kFloor), opened(whole, {0}), box(other)}, {{schema::CutterShape::HalfSpace, {past(.2)}}}, lamps, w.ask->height);
    ASSERT_NO_FATAL_FAILURE(w.frame(f.description, f.resources, formulas(f.description)));
    const auto cut = w.seen;
    f = faced({box(kFloor), box(rest), box(other)}, {}, lamps, w.ask->height);
    ASSERT_NO_FATAL_FAILURE(w.frame(f.description, f.resources, formulas(f.description)));
    const double off = differs(cut, w.seen);
    std::printf("[shadows] a cut box, alpha %.1f: %.5f of the pixels apart\n", alpha, off);
    EXPECT_LT(off, .001);
    f = faced({box(kFloor), box(whole), box(other)}, {}, lamps, w.ask->height);
    ASSERT_NO_FATAL_FAILURE(w.frame(f.description, f.resources, formulas(f.description)));
    EXPECT_GT(differs(cut, w.seen), .01) << "the whole box casts no more than the cut one";
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Where the cutter's sides lie in the box's own, nothing is left of them that would cast.
TEST(ShadowsGpu, ASideInTheBodysOwnSurfaceCastsNothing) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 640, w.ask->height = 360;
  ASSERT_NO_FATAL_FAILURE(w.open());
  const std::vector<scene::Lamp> lamps{sun({.5f, -.3f, 1}, .06f), panel(3, .4f, .4f, .9f)};
  const Box whole{{0, 0, .5f}, {.6f, .3f, .3f}}, rest{{-.2f, 0, .5f}, {.4f, .3f, .3f}};
  auto f = faced({box(kFloor), opened(whole, {0})}, {{schema::CutterShape::Box, {standing({.4, 0, .5}, {.4f, .6f, .6f})}}}, lamps, w.ask->height);
  ASSERT_NO_FATAL_FAILURE(w.frame(f.description, f.resources, formulas(f.description)));
  const auto cut = w.seen;
  f = faced({box(kFloor), box(rest)}, {}, lamps, w.ask->height);
  ASSERT_NO_FATAL_FAILURE(w.frame(f.description, f.resources, formulas(f.description)));
  const double off = differs(cut, w.seen);
  std::printf("[shadows] a box cut to its own sides: %.5f of the pixels apart\n", off);
  EXPECT_LT(off, .001);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Light falls through a hole that a cylinder drills into a thin plate; two cutters each take their part.
TEST(ShadowsGpu, LightFallsThroughADrilledPlate) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 640, w.ask->height = 360;
  ASSERT_NO_FATAL_FAILURE(w.open());
  const std::vector<scene::Lamp> lamps{sun({.3f, -.2f, 1}, .06f), panel(3, .4f, .4f, .3f)};
  const Box plate{{0, 0, .7f}, {.7f, .5f, 1e-3f}};
  const auto f = faced({box(kFloor), opened(plate, {0, 1})},
                       {{schema::CutterShape::Cylinder, {standing({-.2, 0, .7}, {.6f, .6f, 1})}}, {schema::CutterShape::Box, {standing({.4, .1, .7}, {.3f, .4f, 1})}}}, lamps, w.ask->height);
  ASSERT_NO_FATAL_FAILURE(w.frame(f.description, f.resources, formulas(f.description)));
  for (U j = 0; j < lamps.size(); ++j) {
    const Off o = off(w, [&](std::array<double, 2> on) {
      return summed(cast_lamp(lamps[j], 0), on, [&](const double (&v)[3]) {
        const double t = .7 / v[2], x = on[0] + v[0] * t, y = on[1] + v[1] * t;
        return std::abs(x) >= .7 || std::abs(y) >= .5 || std::hypot(x + .2, y) < .3 || (std::abs(x - .4) < .15 && std::abs(y - .1) < .2) ? 1. : 0.;
      }, 96);
    }, j);
    std::printf("[shadows] a drilled plate, lamp %u: %.4f off in the middle, %.3f at most, of %u, %u in part shadow\n", j, o.mean, o.worst, o.pixels, o.half);
    EXPECT_LT(o.mean, .012);
    EXPECT_LT(o.worst, .3);
    EXPECT_GT(o.half, 100u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A cutter in the shutter. Where it goes along a still plate, a frame is told at every step and each step asks for itself:
// it finds what is left at its own. Where it goes along with a plate that moves, the frame is told at two moments and each
// ray is of one of eight: what arrives is the mean of theirs.
TEST(ShadowsGpu, ACutterThatMovesTakesItsPartOfEachMoment) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 960, w.ask->height = 540;
  ASSERT_NO_FATAL_FAILURE(w.open(8));
  constexpr double kSpeed = .5;
  const std::vector<scene::Lamp> lamps{sun({0, 0, 1}, .03f)};
  const double r = 2 * std::tan(.015);
  const auto left_of = [&](double x) { return x = std::clamp(-x / r, -1., 1.), .5 + (x * std::sqrt(1 - x * x) + std::asin(x)) / M_PI; };
  const auto look = [&](const char* how, U step, auto&& expected) {
    const Off o = off(w, [&](std::array<double, 2> at) { return expected(at[0]); });
    std::printf("[shadows] a cutter that moves %s, step %u: %.4f off in the middle, %.3f at most, of %u, %u in part shadow\n", how, step, o.mean, o.worst, o.pixels, o.half);
    EXPECT_LT(o.mean, .012);
    EXPECT_LT(o.worst, .3);
  };
  for (const U step : {1u, 6u}) {
    scene::Cutter c{schema::CutterShape::HalfSpace, {}};
    const auto end = [&](U k) { return kSpeed * ((k + .5) / 8 - .5); };
    for (U k = 0; k < 8; ++k) c.place.push_back(past(end(k)));
    w.ask->step = step, w.ask->whole = false;
    const auto f = faced({box(kFloor), opened({{0, 0, 2}, {.5f, 8, 1e-3f}}, {0})}, {c}, lamps, w.ask->height);
    ASSERT_NO_FATAL_FAILURE(w.frame(f.description, f.resources, formulas(f.description)));
    look("alone", step, [&](double x) { return left_of(x + .5) + 1 - left_of(x - end(step)); });
    // A wide view asks over the whole shutter. No receiver, instance or cap moves: only the
    // skin's cutter does. Every ray must still see the part that is left at its own moment.
    auto sheet = opened({{0, 0, 2}, {.5f, 8, 1e-3f}}, {0});
    sheet.body = false;
    const auto part = faced({box(kFloor), sheet}, {c}, lamps, w.ask->height);
    w.ask->whole = true;
    ASSERT_NO_FATAL_FAILURE(w.frame(part.description, part.resources, formulas(part.description)));
    look("through", step, [&](double x) {
      double sum = 0;
      for (U m = 0; m < 8; ++m) sum += left_of(x + .5) + 1 - left_of(x - end(m));
      return sum / 8;
    });
  }
  for (const U step : {0u, 1u}) {
    Box plate{{float(-kSpeed / 2), 0, 2}, {.5f, 8, 1e-3f}};
    plate.speed = float(kSpeed);
    const auto end = [&](double t) { return kSpeed * (t - .5) + .1; };
    w.ask->step = step, w.ask->whole = true;
    const auto f = faced({box(kFloor), opened(plate, {0}, 2)}, {{schema::CutterShape::HalfSpace, {past(end(.25)), past(end(.75))}}}, lamps, w.ask->height);
    ASSERT_NO_FATAL_FAILURE(w.frame(f.description, f.resources, formulas(f.description)));
    look("along", step, [&](double x) {
      double sum = 0;
      for (U m = 0; m < 8; ++m) sum += left_of(x - end((m + .5) / 8) + .6) + 1 - left_of(x - end((m + .5) / 8));
      return sum / 8;
    });
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A plate that crosses a floor in the shutter: at each moment its shadow is the still one's, and what arrives is their mean.
// So it is where the frame tells of two moments alone.
TEST(ShadowsGpu, AMovingPlatesShadowIsDrawnOut) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 960, w.ask->height = 540, w.ask->whole = true;
  ASSERT_NO_FATAL_FAILURE(w.open(8));
  for (const auto& [speed, steps] : std::initializer_list<std::pair<float, U>>{{.05f, 8}, {.4f, 8}, {1.6f, 8}, {.4f, 2}, {1.6f, 2}}) {
    w.ask->step = steps / 4;
    Box plate{{-speed / 2, 0, 2}, {.15f, 8, 1e-4f}};
    plate.speed = speed;
    const auto d = above({box(kFloor), box(plate, steps)}, {sun({0, 0, 1}, .03f)});
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    const double r = 2 * std::tan(.015);
    const Off o = off(w, [&](std::array<double, 2> at) {
      const auto side = [&](double x) { return x = std::clamp(x / r, -1., 1.), .5 + (x * std::sqrt(1 - x * x) + std::asin(x)) / M_PI; };
      double sum = 0;
      for (U m = 0; m < 8; ++m) {
        const double middle = speed * ((m + .5) / 8 - .5);
        sum += 1 - side(at[0] - middle + .15) + side(at[0] - middle - .15);
      }
      return sum / 8;
    });
    std::printf("[shadows] a plate that goes %.2f m, told at %u steps: %.4f off in the middle, %.3f at most, of %u, %u in part shadow\n", speed, steps, o.mean, o.worst, o.pixels, o.half);
    EXPECT_LT(o.mean, .012);
    EXPECT_LT(o.worst, .3);
  }
}

// A box that rises towards a still plate is lit as one that stays while all else sinks: only what moves against what counts.
// Were its surface left where the view has it, the box would shade itself.
TEST(ShadowsGpu, ASurfaceMovesWithItsMoment) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 640, w.ask->height = 360, w.ask->whole = true;
  ASSERT_NO_FATAL_FAILURE(w.open(8));
  for (const U steps : {8u, 2u}) {
    w.ask->step = steps / 4;
    constexpr float kRise = .4f;
    const float shown = kRise * (float(w.ask->step) + .5f) / float(steps);  // how far at the view's step
    Box riser{{0, 0, .3f}, {.4f, .3f, .1f}}, floor = kFloor, plate{{.5f, .2f, 1.2f}, {.3f, .5f, .01f}};
    const std::vector<scene::Lamp> lamps{sun({.6f, .1f, 1}, .03f)};
    riser.rise = kRise;
    auto d = above({box(floor), box(riser, steps), box(plate)}, lamps);
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    const auto rises = w.seen;
    riser.rise = 0, riser.at[2] += shown;
    for (Box* b : {&floor, &plate}) b->rise = -kRise, b->at[2] += shown;
    d = above({box(floor, steps), box(riser), box(plate, steps)}, lamps);
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    EXPECT_LT(differs(rises, w.seen), .001);
    // Its lit end, which nothing is over at any moment.
    const Seen& lit = rises[180 * 640 + 320 - 60];
    EXPECT_LT(lit.arrives[3], 19.9f);
    EXPECT_GT(lit.arrives[0], .99f);
    EXPECT_GT(std::ranges::count_if(rises, [](const Seen& s) { return s.arrives[0] > .1f && s.arrives[0] < .9f; }), 3000);
  }
}

// Where two walls of a closed room meet, a pixel goes past the joint, and the room's walls are thinner than a pixel: a ray from
// there would be outside, in the sun.
TEST(ShadowsGpu, AClosedRoomIsDark) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 480, w.ask->height = 270;
  ASSERT_NO_FATAL_FAILURE(w.open());
  constexpr float kThin = .0005f;
  for (int k = 0; k < 12; ++k) {
    scene::DescriptionBuilder b;
    scene::View v;
    v.frame_size = {16, 9};
    scene::CameraStep c;
    // From the middle, about a leaning axis: its three axes are the view's rows.
    const float a = float(k) * .55f + .1f, s = std::sin(a), o = std::cos(a), t = .35f * std::sin(1.7f * a), u = std::cos(t), q = std::sin(t);
    const float right[3] = {o, s, 0}, up[3] = {-s * q, o * q, u}, back[3] = {s * u, -o * u, q};
    for (int i = 0; i < 3; ++i) c.view_from_world[4 * i] = right[i], c.view_from_world[4 * i + 1] = up[i], c.view_from_world[4 * i + 2] = back[i], c.view_from_world[12 + i] = 0;
    c.view_from_world[3] = c.view_from_world[7] = c.view_from_world[11] = 0, c.view_from_world[15] = 1;
    c.projection = schema::Projection::Perspective;
    c.vertical_fov = 1, c.near = .01f, c.far = 100;
    v.steps = {c};
    b.view(v);
    b.lamp(sun({.5f, .6f, .4f}, .02f));
    for (int axis = 0; axis < 3; ++axis)
      for (const float side : {-1.f, 1.f}) {
        Box wall{{0, 0, 0}, {1.3f, 1.7f, .9f}};
        wall.at[axis] = side * (wall.half[axis] + kThin), wall.half[axis] = kThin;
        for (int i = 0; i < 3; ++i)
          if (i != axis) wall.half[i] += 2 * kThin;
        b.draw3(box(wall));
      }
    const auto d = b.finish();
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    U lit = 0, seen = 0;
    float most = 0;
    for (const Seen& at : w.seen)
      if (const float light = at.picture[0] + at.picture[1] + at.picture[2]; at.picture[3] > 0) ++seen, lit += light > 0, most = std::max(most, light);
    EXPECT_EQ(seen, 480u * 270u);
    EXPECT_EQ(lit, 0u) << "seen from " << k << ": " << most << " at most";
  }
}

// Nothing is in the way of a sun over a bare floor, up to the horizon, where a pixel is many metres long.
TEST(ShadowsGpu, ABareFloorIsLitAsFarAsItIsSeen) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 320, w.ask->height = 180;
  ASSERT_NO_FATAL_FAILURE(w.open());
  for (const float side : {20.f, 200.f, 2000.f})
    for (const float high : {.3f, 4.6f})
      for (const float up : {.06f, .8f}) {  // a sun low ahead of the camera, one at its side
        scene::DescriptionBuilder b;
        scene::View v;
        v.frame_size = {16, 9};
        scene::CameraStep c;
        const float s = std::sin(.035f), o = std::cos(.035f);  // a little down along the floor
        c.view_from_world = {1, 0, 0, 0, 0, s, -o, 0, 0, o, s, 0, 0, -o * high, -s * high, 1};
        c.projection = schema::Projection::Perspective;
        c.vertical_fov = .6f, c.near = .05f, c.far = 1e5f;
        v.steps = {c};
        b.view(v);
        b.lamp(sun({up > .5f ? .6f : 0.f, up > .5f ? 0.f : 1.f, up}, .0093f));
        b.draw3(box({{0, 0, -.5f}, {side, side, .5f}}));
        const auto d = b.finish();
        w.capacities = {};
        ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
        U seen = 0, dark = 0;
        for (const Seen& at : w.seen)
          if (at.arrives[3] > 0) ++seen, dark += at.arrives[0] < 1;
        std::printf("[shadows] a floor of %.0f m from %.1f m up, a sun at %.2f: %u pixels see it, %u of them have less\n", 2 * side, high, up, seen, dark);
        EXPECT_GT(seen, w.ask->width * w.ask->height / 6);
        EXPECT_EQ(dark, 0u);
      }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Land to the horizon, whose corners stand by floats that are worth millimetres: what stands on it throws the shadow that it
// throws on a yard, a sheet of a centimetre too, and the land none on itself.
TEST(ShadowsGpu, AThinThingOnWideLandKeepsItsShadow) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 480, w.ask->height = 270;
  ASSERT_NO_FATAL_FAILURE(w.open());
  for (const float up : {.35f, 1.2f}) {
    std::vector<Seen> yard;
    for (const float half : {30.f, 6e4f}) {
      scene::DescriptionBuilder b;
      scene::View v;
      v.frame_size = {16, 9};
      scene::CameraStep c;
      const float s = std::sin(.5f), o = std::cos(.5f);
      c.view_from_world = {1, 0, 0, 0, 0, s, -o, 0, 0, o, s, 0, 0, 0, 0, 1};
      c.projection = schema::Projection::Perspective;
      c.vertical_fov = .6f, c.near = .1f, c.far = 1e6f;
      v.steps = {c};
      b.view(v);
      b.lamp(sun({.6f, .3f, up}, .0093f));
      b.draw3(box({{0, half * .8f, -1.7f}, {half, half, .5f}}));
      for (int k = 0; k < 3; ++k) {
        const float high = std::array{.1f, .03f, .01f}[k];
        b.draw3(box({{.4f * float(k - 1), 2.2f, -1.2f + high / 2}, {.12f, .12f, high / 2}}));
      }
      const auto d = b.finish();
      w.capacities = {};
      ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
      if (half == 30.f) {
        yard = w.seen;
        continue;
      }
      ASSERT_EQ(yard.size(), w.seen.size());
      U seen = 0, shade = 0, other = 0;
      for (std::size_t i = 0; i < yard.size(); ++i) {
        if (!(yard[i].arrives[3] > 0) || !(w.seen[i].arrives[3] > 0)) continue;
        ++seen, shade += yard[i].arrives[0] < .5f, other += std::abs(yard[i].arrives[0] - w.seen[i].arrives[0]) > .25f;
      }
      std::printf("[shadows] slabs of 10, 3 and 1 cm on 120 km of land, a sun at %.2f: of %u pixels %u lie in shade on a yard, %u are lit otherwise here\n", double(up), seen, shade, other);
      EXPECT_GT(shade, 100u);
      EXPECT_LE(other, shade / 50);
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A camera a hair's breadth off a table sees pixels finer than the floats that the table's corners stand by.
TEST(ShadowsGpu, ATableDoesNotShadeItselfHoweverNearItIs) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 480, w.ask->height = 270;
  ASSERT_NO_FATAL_FAILURE(w.open());
  for (const float high : {1.6e-2f, 1.6e-4f, 1.6e-5f, 1.1e-5f, 4.2e-6f})
    for (const float up : {.25f, .9f}) {
      scene::DescriptionBuilder b;
      scene::View v;
      v.frame_size = {16, 9};
      scene::CameraStep c;
      const float s = std::sin(.6f), o = std::cos(.6f);
      c.view_from_world = {1, 0, 0, 0, 0, s, -o, 0, 0, o, s, 0, 0, 0, 0, 1};
      c.projection = schema::Projection::Perspective;
      c.vertical_fov = .6f, c.near = 1e-9f, c.far = 1e3f;
      v.steps = {c};
      b.view(v);
      b.lamp(sun({.6f, .3f, up}, .0093f));
      b.draw3(box({{.0123f, -.0341f, -.02f - high}, {.8f, .45f, .02f}}));
      const auto d = b.finish();
      w.capacities = {};
      ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
      U seen = 0, dark = 0;
      for (const Seen& at : w.seen)
        if (at.arrives[3] > 0) ++seen, dark += at.arrives[0] < 1;
      std::printf("[shadows] a table from %.1e m, a sun at %.2f: %u pixels see it, %u of them have less\n", double(high), double(up), seen, dark);
      EXPECT_GT(seen, w.ask->width * w.ask->height / 2);
      EXPECT_EQ(dark, 0u);
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// An edge narrower than a pixel is the share of the pixel that it leaves in the light, whichever way it goes: rays that start
// from a part of the pixel alone draw it as steps.
TEST(ShadowsGpu, ASharpEdgeIsEvenAcrossItsPixels) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 480, w.ask->height = 270, w.ask->exact = 256;
  ASSERT_NO_FATAL_FAILURE(w.open());
  for (const float turn : {.1f, .5f, 1.2f}) {
    scene::DescriptionBuilder b;
    scene::View v;
    v.frame_size = {16, 9};
    scene::CameraStep c;
    const float s = std::sin(turn), o = std::cos(turn);
    c.view_from_world = {o, s, 0, 0, -s, o, 0, 0, 0, 0, 1, 0, 0, 0, -20, 1};
    c.projection = schema::Projection::Orthographic;
    c.ortho_height = 2, c.near = .1f, c.far = 100;
    v.steps = {c};
    b.view(v);
    b.lamp(sun({.3f, .1f, 1}, .004f));
    b.draw3(box(kFloor)), b.draw3(box({{0, 0, .1f}, {.5f, .4f, .01f}}));
    const auto d = b.finish();
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    double off = 0;
    U some = 0;
    for (const Seen& at : w.seen)
      if (at.arrived[0] > .1f && at.arrived[0] < .9f && at.picture[3] == 1) off += std::abs(at.arrives[0] - at.arrived[0]), ++some;
    std::printf("[shadows] an edge turned by %.1f: %.4f off, %u pixels\n", double(turn), off / some, some);
    EXPECT_GT(some, 100u);
    EXPECT_LT(off / some, .09);  // .07 by the 16 rays; .15 from between the four samples alone
  }
}

// A surface that changes its shape has another at each moment, none of which is to shade the one that the view shows.
TEST(ShadowsGpu, AShapeThatChangesDoesNotShadeItself) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  const Stripes s;
  const auto from = [&](const ir::Hash& h) { const auto it = s.bytes.find(h); return it != s.bytes.end() ? std::span<const std::uint8_t>(it->second) : meshes()(h); };
  w.ask->width = 320, w.ask->height = 180, w.ask->whole = true, w.ask->step = 2;
  ASSERT_NO_FATAL_FAILURE(w.open(8));
  scene::Draw3 sheet = box({{0, 0, 0}, {.4f, .4f, 1}});
  sheet.mesh = {}, sheet.kind = scene::Draw3::Kind::Kernel, sheet.kernel = {s.lift, s.rising, 1, {}, 5, 3, {0, 1, 0, 1}};
  for (U k = 0; k < 8; ++k) sheet.kernel.params.push_back(.5f + .05f * float(k));
  sheet.double_sided = true;
  const auto d = above({box(kFloor), sheet}, {sun({.1f, 0, 1}, .02f)});
  const auto packages = exprnodes::Package::open(from, exprnodes::surfaces_of({&d, 1}));
  for (const auto first : {std::optional<U>{}, std::optional<U>{6}}) {
    if (first && dev->deviceClass() != gpu::DeviceClass::VulkanCore) continue;  // a shutter of two views is Vulkan's alone
    w.ask->from = first;
    ASSERT_NO_FATAL_FAILURE(w.frame(d, from, packages));
    U on = 0, shaded = 0;
    for (const Seen& v : w.seen)
      if (v.arrives[3] < 19.7f) ++on, shaded += v.arrives[0] < 1;
    EXPECT_GT(on, 5000u);
    EXPECT_EQ(shaded, 0u) << (first ? "the second view" : "one view");
  }
}

// Clear glass that moves is asked about in both halves of the shutter, also where a surface has two rays.
TEST(ShadowsGpu, TwoRaysSeeClearGlassThroughTheWholeShutter) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 320, w.ask->height = 180, w.ask->whole = true, w.ask->step = 2, w.ask->rays = {2, 16};
  ASSERT_EQ(w.ask->rays.shared, 2u);
  ASSERT_NO_FATAL_FAILURE(w.open(8));
  // A pane as wide as the picture that covers the middle for half of the shutter; and one that never moves is far off it.
  Box pane{{-3.9f, 0, 1}, {4, 8, 1e-4f}, .15f};
  pane.speed = -8;  // its right edge passes the middle at the shutter's quarter
  const auto d = above({box(kFloor), box(pane, 8)}, {sun({0, 0, 1}, .02f)});
  ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
  double most = 0;
  for (U y = 4; y < 176; ++y)
    for (U x = 0; x < 320; ++x) {
      const double at = place(*w.ask, x, y)[0];
      double want = 0, near = 1;
      for (U m = 0; m < 8; ++m) {
        const double edge = .1 - 8 * (m + .5) / 8;
        want += at < edge ? .85 * .85 / 8 : 1. / 8, near = std::min(near, std::abs(at - edge));
      }
      if (near > .1) most = std::max(most, std::abs(w.seen[std::size_t(y) * 320 + x].arrives[0] - want));
    }
  EXPECT_LT(most, .045);  // the part of one moment, whose edge the camera's place decides, is .035 of it
}

// A sun that is under the floor for the shutter's first half is asked about in its second.
TEST(ShadowsGpu, ALampThatTurnsIsAskedWhenItShines) {
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 320, w.ask->height = 180, w.ask->whole = true;
  ASSERT_NO_FATAL_FAILURE(w.open(8));
  auto lamp = sun({.5f, 0, 1}, .02f);
  std::vector<scene::LampValue> at(8, lamp.value.values[0]);
  for (U k = 0; k < 4; ++k) at[k].direction = {0, 1, -.2f};
  lamp.value = decltype(lamp.value)::of(at);
  const auto d = above({box(kFloor), box({{0, 0, .5f}, {.2f, .2f, .01f}})}, {lamp});
  ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
  EXPECT_GT(std::ranges::count_if(w.seen, [](const Seen& s) { return s.arrives[0] < .01f; }), 600);
  EXPECT_GT(std::ranges::count_if(w.seen, [](const Seen& s) { return s.arrives[0] > .99f; }), 50000);
}

/// Boxes in a heap, some thin, some of glass, one going fast. `under`: so many more lamps, strong ones, below the floor, and all
/// of it answers light by colours of its own.
std::shared_ptr<const scene::FrameDescription> heap(U seed, U steps, U lamps = 3, U under = 0) {
  std::mt19937 random(seed);
  const auto u = [&](float a, float b) { return a + (b - a) * float(random() >> 8) / float(1 << 24); };
  std::vector<scene::Draw3> draws{box(kFloor)};
  for (U k = 0; k < 60; ++k)
    draws.push_back(box({{u(-1.6f, 1.6f), u(-.9f, .9f), u(0, 1)}, {u(.004f, .2f), u(.004f, .2f), u(.004f, .3f)}, k % 9 == 4 ? .4f : 1, k % 11 != 3, k % 8 == 1 ? .2f : 0}, steps));
  std::vector<scene::Lamp> all{sun({.5f, -.3f, 1}, .04f), panel(3, 1, 1), panel(2, 1.5f, .2f, 1), sun({-1, .4f, .8f}, .01f), panel(4, .1f, .1f, -1)};
  all.resize(std::min<std::size_t>(lamps, all.size()));
  while (all.size() < lamps) {  // balls among the things and over them, some under a cone
    all.push_back(all.size() % 5 == 2 ? ball({u(-1.6f, 1.6f), u(-.9f, .9f), u(1.2f, 2)}, u(.01f, .1f), 1.2f) : ball({u(-1.7f, 1.7f), u(-1, 1), u(.3f, 2)}, u(.005f, .12f)));
    all.back().value.values[0].strength = u(.2f, 12);
  }
  const auto answers = std::make_shared<scene::ShaderCall>();
  answers->point = schema::ShaderPoint::PaintedSurface;
  if (under) std::ranges::for_each(draws, [&](scene::Draw3& d) { d.shader = answers; });
  for (U k = 0; k < under; ++k) all.push_back(ball({u(-1.7f, 1.7f), u(-1, 1), u(-1.5f, -.3f)}, .05f)), all.back().value.values[0].strength = 40;
  return above(draws, all);
}
std::vector<std::array<float, 8>> told(const World& w) {
  std::vector<std::array<float, 8>> out;
  out.reserve(w.seen.size());
  for (const Seen& s : w.seen) {
    out.emplace_back();
    std::memcpy(out.back().data(), s.picture, 16), std::memcpy(out.back().data() + 4, s.arrives, 16);
  }
  return out;
}

/// How many places are told otherwise; the first few of them are printed.
U differ(const std::vector<std::array<float, 8>>& a, const std::vector<std::array<float, 8>>& b, U width) {
  U other = a.size() != b.size();
  for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i) {
    if (std::memcmp(a[i].data(), b[i].data(), 32) == 0 || ++other > 6) continue;
    std::printf("[shadows] differ at %zu, %zu:", i % width, i / width);
    for (int k = 0; k < 8; ++k) std::printf(" %.5f/%.5f", double(a[i][k]), double(b[i][k]));
    std::printf("\n");
  }
  return other;
}

// The same bytes from a renderer of its own, after other frames, after a retry, with the lamps five to three nodes, and with
// more of them than those hold.
TEST(ShadowsGpu, TheSameBytesWhateverCameBefore) {
  PLD_SHADOWS_OPEN(dev);
  for (const U steps : {1u, 4u}) {
    std::vector<std::vector<std::array<float, 8>>> alone;
    std::vector<std::shared_ptr<const scene::FrameDescription>> frames;
    for (U k = 0; k < 4; ++k) frames.push_back(heap(k, steps, k == 2 && view3d::kManyDrawn ? 30 : k % 2 ? 5 : 3));
    U retried = 0;
    for (const auto& d : frames) {
      World w(*dev);
      w.ask->width = 960, w.ask->height = 540, w.ask->step = steps / 2;
      ASSERT_NO_FATAL_FAILURE(w.open(steps));
      for (const char* room : {"own", "rest"}) w.capacities.learn({kLampSharesKind, group_of(w.ask->rays), room, w.preset->key}, 64);
      for (const char* room : {"own", "rest", "alone"}) w.capacities.learn({kManyLampsKind, group_of(kRays[0]), room, w.preset->key}, 64);
      w.capacities.learn({view3d::kSurfaces, view3d::surfaces_implementation(dev->deviceClass()), "rest", w.preset->key}, 64);  // the surfaces come in another order then
      ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
      retried += w.attempts > 2;
      alone.push_back(told(w));
    }
    World w(*dev);
    w.ask->width = 960, w.ask->height = 540, w.ask->step = steps / 2;
    ASSERT_NO_FATAL_FAILURE(w.open(steps));
    for (const U k : {3, 1, 0, 2, 2, 0, 3, 1}) {
      ASSERT_NO_FATAL_FAILURE(w.frame(frames[k], resources(), formulas(frames[k])));
      EXPECT_EQ(differ(told(w), alone[k], w.ask->width), 0u) << "frame " << k << " of " << steps << " steps";
    }
    EXPECT_EQ(retried, frames.size()) << "none had more to say than fits in the room it was given";
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A heap of small things, beside the same with 1,024 rays a surface: no bias that an 8-bit code could show, and next to no
// pixel far off, though the sun's narrow edges lie across the panels' wide ones: one in some 3,000, at the crossings of thin
// shadows, where a surface that asked for itself wherever its window was closed at all had one in 5,600 for four times the rays.
TEST(ShadowsGpu, AHeapIsNearWhatManyRaysFind) {
  PLD_SHADOWS_OPEN(dev);
  PLD_MANY_RAYS();
  World w(*dev);
  w.ask->width = 960, w.ask->height = 540;
  w.ask->exact = dev->deviceClass() == gpu::DeviceClass::AppleTile ? 256 : 1024;  // a Mac ends a frame that takes seconds
  ASSERT_NO_FATAL_FAILURE(w.open(4));
  for (const U step : {0u, 3u}) {
    w.ask->step = step;
    const auto d = heap(11, 4);
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    for (U j = 0; j < 3; ++j) {
      double mean = 0, bias = 0;
      U far = 0;
      for (const Seen& s : w.seen) {
        const double a = s.arrives[j] - s.arrived[j];
        mean += std::abs(a), bias += a, far += std::abs(a) > .25;
      }
      const double n = double(w.seen.size());
      std::printf("[shadows] step %u, lamp %u: %.4f off, %+.5f on the whole, %u of %.0f by a quarter\n", step, j, mean / n, bias / n, far, n);
      EXPECT_LT(mean / n, .01);
      EXPECT_LT(std::abs(bias / n), .002);
      EXPECT_LT(far, n / 2500);
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The same heap, whose five lamps are for some of it each, at their own nodes and over the shutter: as near what many rays find
// as if they were for all.
TEST(ShadowsGpu, LampsForSomeThingsAreNearWhatManyRaysFind) {
  PLD_SHADOWS_OPEN(dev);
  if (dev->deviceClass() == gpu::DeviceClass::AppleTile && std::getenv("MTL_SHADER_VALIDATION")) GTEST_SKIP() << "with checked shaders 256 rays a surface outlast the watchdog";
  const auto all = heap(11, 4, 5);
  const std::vector<ir::DrawLamps> rows{{0b10111, 0b10101}, {0b01101, 0b01111}, {0b11010, 0b11010}};
  std::vector<std::uint16_t> of(all->scene3->draw_count);
  std::vector<ir::DrawLamps> used;
  all->scene3->each_draw([&](U k, const scene::Draw3& w) {
    if (k % 4 == 0) return;
    ir::DrawLamps r = rows[k % 4 - 1];
    if (!w.casts_shadows) r.casts = 31;
    const auto at = std::ranges::find(used, r);
    if (at == used.end()) used.push_back(r), of[k] = std::uint16_t(used.size());
    else of[k] = std::uint16_t(at - used.begin() + 1);
  });
  scene::DescriptionBuilder b;
  b.view(*all->view);
  for (const auto& l : all->scene3->lamps) b.lamp(l);
  all->scene3->each_draw([&](U, const scene::Draw3& w) { b.draw3(w); });
  b.draw_lamps(used, of);
  const auto d = b.finish();
  const auto nodes = view3d::share_nodes(*d->scene3);
  EXPECT_GT(nodes.size(), 2u);
  World w(*dev);
  w.ask->width = 960, w.ask->height = 540, w.ask->exact = 512, w.ask->whole = true;
  if (dev->deviceClass() == gpu::DeviceClass::AppleTile) w.ask->width = 640, w.ask->height = 360, w.ask->exact = 256;  // a Mac ends a frame that takes a second
  ASSERT_NO_FATAL_FAILURE(w.open(4));
  for (U n = 0; n < nodes.size(); ++n) {
    w.ask->node = n;
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    for (U j = 0; j < nodes[n].size(); ++j) {
      double mean = 0, bias = 0;
      U far = 0;
      for (const Seen& s : w.seen) {
        const double a = s.arrives[j] - s.arrived[j];
        mean += std::abs(a), bias += a, far += std::abs(a) > .25;
      }
      const double size = double(w.seen.size());
      std::printf("[shadows] node %u, lamp %u: %.4f off, %+.5f on the whole, %u of %.0f by a quarter\n", n, nodes[n][j], mean / size, bias / size, far, size);
      EXPECT_LT(mean / size, .01);
      EXPECT_LT(std::abs(bias / size), .002);
      EXPECT_LT(far, size / 1000);
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Thirty lamps of all kinds over the heap: each surface's light of all of them, beside the same with many rays a lamp. What one
// lamp's share is off by counts as it shows beside the others' light.
TEST(ShadowsGpu, ManyLampsGiveWhatManyRaysFind) {
  if (!view3d::kManyDrawn) GTEST_SKIP() << "a Mac draws eight";
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 640, w.ask->height = 360, w.ask->exact = 256;
  ASSERT_NO_FATAL_FAILURE(w.open(4));
  for (const bool whole : {false, true}) {
    w.ask->whole = whole;
    const auto d = heap(11, 4, 30);
    ASSERT_TRUE(view3d::many_lamps(*d->scene3));
    const std::size_t pixels = std::size_t(w.ask->width) * w.ask->height;
    std::vector<double> off(pixels), light(pixels);
    for (U n = 0; n < view3d::share_nodes(*d->scene3).size(); ++n) {
      w.ask->node = n;
      ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
      ASSERT_EQ(w.seen.size(), pixels);
      for (std::size_t k = 0; k < pixels; ++k) off[k] += w.seen[k].picture[1] - w.seen[k].exact[1], light[k] += w.seen[k].exact[1];
    }
    double mean = 0, bias = 0, all = 0;
    U far = 0;
    for (std::size_t k = 0; k < pixels; ++k) mean += std::abs(off[k]), bias += off[k], all += light[k], far += std::abs(off[k]) > .1 * light[k] + 1e-6;
    std::printf("[shadows] thirty lamps%s: %.4f off, %+.5f on the whole, %u of %zu by a tenth\n", whole ? " over the shutter" : "", mean / all, bias / all, far, pixels);
    EXPECT_LT(mean / all, .016);
    EXPECT_LT(std::abs(bias / all), .004);
    EXPECT_LT(far, pixels / 50);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The second view of a shutter takes it from the first, of a camera and things that move between the two: it is as near what many rays
// find as the first is, and few of its surfaces ask for themselves. And it is the same whatever room its lists were given.
TEST(ShadowsGpu, ASecondViewTakesManyLampsFromTheFirst) {
  if (!view3d::kManyDrawn) GTEST_SKIP() << "a Mac draws eight";
  PLD_SHADOWS_OPEN(dev);
  auto d = std::make_shared<scene::FrameDescription>(*heap(11, 4, 30));
  auto view = std::make_shared<scene::View>(*d->view);
  view->steps.resize(4, view->steps.at(0));
  for (U k = 0; k < 4; ++k) view->steps[k].view_from_world[12] += .013f * float(k), view->steps[k].view_from_world[13] -= .007f * float(k);
  view->hash.bytes[0] ^= 1;
  d->view = view;
  std::array<double, 2> mean{}, bias{}, asked{};
  std::vector<std::array<float, 8>> taken;
  for (const U turn : {0u, 1u, 2u}) {  // the first view; the second; and that again by lists that hold too little
    const bool second = turn > 0;
    World w(*dev);
    w.ask->width = 640, w.ask->height = 360, w.ask->exact = 256, w.ask->whole = true, w.ask->step = 3;
    if (second) w.ask->from = 0;
    ASSERT_NO_FATAL_FAILURE(w.open(4));
    if (turn == 2)
      for (const char* kind : {kManyLampsKind, kManyLampsFromFirst})
        for (const char* room : {"own", "rest", "alone"}) w.capacities.learn({kind, group_of(kRays[0]), room, w.preset->key}, 64);
    const std::size_t pixels = std::size_t(w.ask->width) * w.ask->height;
    std::vector<double> off(pixels), light(pixels);
    std::vector<std::array<float, 8>> said;
    for (U n = 0; n < view3d::share_nodes(*d->scene3).size(); ++n) {
      w.ask->node = n;
      ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
      ASSERT_EQ(w.seen.size(), pixels);
      for (std::size_t k = 0; k < pixels; ++k) off[k] += w.seen[k].picture[1] - w.seen[k].exact[1], light[k] += w.seen[k].exact[1];
      const auto more = told(w);
      said.insert(said.end(), more.begin(), more.end());
    }
    if (turn == 2) {
      EXPECT_EQ(differ(said, taken, w.ask->width), 0u);
      break;
    }
    double all = 0;
    U far = 0;
    for (std::size_t k = 0; k < pixels; ++k) mean[second] += std::abs(off[k]), bias[second] += off[k], all += light[k], far += std::abs(off[k]) > .1 * light[k] + 1e-6;
    mean[second] /= all, bias[second] /= all;
    for (const auto& [name, words] : w.reports)
      if (name.starts_with("shared_rays") && words.size() > 7) asked[second] = second && asked[1] > 0 ? std::min(asked[1], double(words[7])) : words[7];
    std::printf("[shadows] thirty lamps, %s view: %.4f off, %+.5f on the whole, %u of %zu by a tenth, %.0f surfaces ask for themselves\n", second ? "second" : "first", mean[second], bias[second], far, pixels, asked[second]);
    EXPECT_LT(far, pixels / (second ? 25 : 50));
    taken = std::move(said);
  }
  EXPECT_LT(mean[1], 1.5 * mean[0]);
  EXPECT_LT(std::abs(bias[1]), .006);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The same where twenty more stand below the floor, and every surface is a painted one that names none of them: they give it
// nothing, and take no rays of those that do.
TEST(ShadowsGpu, LampsBehindAPaintedSurfaceTakeNoRaysOfOthers) {
  if (!view3d::kManyDrawn) GTEST_SKIP() << "a Mac draws eight";
  PLD_SHADOWS_OPEN(dev);
  World w(*dev);
  w.ask->width = 640, w.ask->height = 360, w.ask->exact = 64;
  ASSERT_NO_FATAL_FAILURE(w.open());
  const auto d = heap(11, 1, 30, 20);
  const std::size_t pixels = std::size_t(w.ask->width) * w.ask->height;
  std::vector<double> off(pixels), light(pixels);
  for (U n = 0; n < view3d::share_nodes(*d->scene3).size(); ++n) {
    w.ask->node = n;
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    ASSERT_EQ(w.seen.size(), pixels);
    for (std::size_t k = 0; k < pixels; ++k) off[k] += w.seen[k].picture[1] - w.seen[k].exact[1], light[k] += w.seen[k].exact[1];
  }
  double mean = 0, all = 0;
  U far = 0;
  for (std::size_t k = 0; k < pixels; ++k) mean += std::abs(off[k]), all += light[k], far += std::abs(off[k]) > .1 * light[k] + 1e-6;
  std::printf("[shadows] twenty lamps below the floor: %.4f off, %u of %zu by a tenth\n", mean / all, far, pixels);
  EXPECT_LT(mean / all, .02);
  EXPECT_LT(far, pixels / 40);
  EXPECT_TRUE(tk::noErrors(*dev));
}

/// A panel whose middle is `at`, turned about y by `lean` and then about z by `turn`; without a lean it shines down.
scene::LampValue stands(std::array<float, 3> at, float lean, float turn) {
  const float a = std::cos(lean), b = std::sin(lean), c = std::cos(turn), s = std::sin(turn);
  return {{}, {a * c, a * s, -b, 0, -s, c, 0, 0, b * c, b * s, a, 0, at[0], at[1], at[2], 1}, {1, 1, 1}, 100};
}

// Panels as a scene may have them, in a heap whose glass is seen through, beside many rays a surface: one stands upright in
// the middle, cuts the floor and what is about it and shines both ways; one goes by and turns within the shutter; one is
// wide and low. At two moments of the shutter, and over the whole of it.
TEST(ShadowsGpu, PanelsThatStandMoveAndCutAreNearWhatManyRaysFind) {
  PLD_SHADOWS_OPEN(dev);
  PLD_MANY_RAYS();
  auto upright = panel(0, 1.6f, 1), passing = panel(1.5f, .8f, .5f), low = panel(1.4f, 2, 1.2f, -.6f);
  upright.two_sided = true;
  upright.value.values = {stands({.2f, .1f, .3f}, float(M_PI / 2), .4f)};
  std::vector<scene::LampValue> way;
  for (U k = 0; k < 4; ++k) way.push_back(stands({-1.f + .15f * float(k), -.5f + .05f * float(k), 1.5f}, -.4f - .1f * float(k), .2f * float(k)));
  passing.value = decltype(passing.value)::of(way);
  const auto heaped = heap(23, 4, 0);
  scene::DescriptionBuilder b;
  b.view(*heaped->view);
  for (const auto& l : {upright, passing, low}) b.lamp(l);
  heaped->scene3->each_draw([&](U, const scene::Draw3& w) { b.draw3(w); });
  const auto d = b.finish();
  for (const bool whole : {false, true}) {
    World w(*dev);
    w.ask->width = 960, w.ask->height = 540, w.ask->exact = 1024, w.ask->whole = whole;
    ASSERT_NO_FATAL_FAILURE(w.open(4));
    for (const U step : {0u, 3u}) {
      w.ask->step = step;
      ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
      for (U j = 0; j < 3; ++j) {
        double mean = 0, bias = 0;
        U far = 0;
        for (const Seen& s : w.seen) {
          const double a = s.arrives[j] - s.arrived[j];
          mean += std::abs(a), bias += a, far += std::abs(a) > .25;
        }
        const double n = double(w.seen.size());
        std::printf("[shadows] %s step %u, panel %u: %.4f off, %+.5f on the whole, %u of %.0f by a quarter\n", whole ? "whole," : "at", step, j, mean / n, bias / n, far, n);
        EXPECT_LT(mean / n, .02);
        EXPECT_LT(std::abs(bias / n), .003);
        EXPECT_LT(far, n / 1000);
      }
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The second view of a shutter, of a camera and things that move between the two: it is as near as the first, and few of its
// surfaces ask for themselves.
TEST(ShadowsGpu, ASecondViewTakesTheFirstOnesLight) {
  PLD_SHADOWS_OPEN(dev);
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "a frame has one view here";
  World w(*dev);
  w.ask->width = 960, w.ask->height = 540, w.ask->exact = 256, w.ask->whole = true, w.ask->step = 3;
  ASSERT_NO_FATAL_FAILURE(w.open(4));
  auto d = std::make_shared<scene::FrameDescription>(*heap(11, 4));
  auto view = std::make_shared<scene::View>(*d->view);
  view->steps.resize(4, view->steps.at(0));
  for (U k = 0; k < 4; ++k) view->steps[k].view_from_world[12] += .013f * float(k), view->steps[k].view_from_world[13] -= .007f * float(k);
  view->hash.bytes[0] ^= 1;
  d->view = view;
  std::array<double, 2> mean{}, asked{};
  for (const bool second : {false, true}) {
    w.ask->from = second ? std::optional<U>(0) : std::nullopt;
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    U far = 0;
    for (const Seen& s : w.seen)
      for (U j = 0; j < 3; ++j) mean[second] += std::abs(s.arrives[j] - s.arrived[j]) / 3 / double(w.seen.size()), far += std::abs(s.arrives[j] - s.arrived[j]) > .25;
    for (const auto& [name, words] : w.reports)
      if (const double own = words.size() > 19 ? words[3] + words[19] : 0; name.starts_with("shared_rays")) asked[second] = second && asked[1] > 0 ? std::min(asked[1], own) : own;
    std::printf("[shadows] %s view: %.4f off, %u of %zu by a quarter, %.0f surfaces ask for themselves\n", second ? "second" : "first", mean[second], far, 3 * w.seen.size(), asked[second]);
    EXPECT_LT(far, 3 * w.seen.size() / (second ? 300 : 1000));  // things that rush by change what is over them between the views
  }
  EXPECT_LT(mean[1], 1.5 * mean[0]);
  EXPECT_LT(asked[1], asked[0]);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// ---- The light of places ---------------------------------------------------------------------------------------------

U octahedral(std::array<float, 3> n) {
  const float sum = std::abs(n[0]) + std::abs(n[1]) + std::abs(n[2]);
  float x = n[0] / sum, y = n[1] / sum;
  if (n[2] < 0) {
    const float a = (1 - std::abs(y)) * (x >= 0 ? 1.f : -1.f), b = (1 - std::abs(x)) * (y >= 0 ? 1.f : -1.f);
    x = a, y = b;
  }
  const auto part = [](float v) { return U(std::clamp(v * .5f + .5f, 0.f, 1.f) * 65535 + .5f); };
  return part(x) | part(y) << 16;
}
LightPlace at(float x, float y, float z = 0, std::array<float, 3> normal = {0, 0, 1}, float clear = 0, U whose = 0) {
  return {{x, y, z}, octahedral(normal), clear, whose, {}};
}

// A plate over a floor, before a wide sun and two panels, along a line across the edge: near the closed form, and one place's light
// goes over evenly to the next one's.
TEST(PlacedLight, IsTheShareOfTheLampThatIsSeenFromThere) {
  PLD_SHADOWS_OPEN(dev);
  PLD_VULKAN_ALONE(dev);
  World w(*dev);
  w.ask->width = 64, w.ask->height = 36;
  for (U k = 0; k < 4000; ++k) w.ask->places.push_back(at(-.9f + .00045f * float(k), .02f));
  w.ask->expected = 100;  // drawn again with the room it needs
  ASSERT_NO_FATAL_FAILURE(w.open());
  const Box small{{.1f, .05f, .9f}, {.12f, .2f, 1e-4f}}, glass{{-.3f, .1f, .5f}, {.3f, .25f, 1e-4f}, .4f}, over{{-.2f, 0, .7f}, {.2f, .1f, 1e-4f}, .5f};
  const std::vector<scene::Lamp> lamps{sun({.3f, -.2f, 1}, .3f), panel(3, 1.2f, .6f), panel(2, .3f, .3f, .8f), sun({0, 0, 1}, .01f)};
  for (const std::vector<Box>& plates : {std::vector{small}, {small, glass, over}}) {
    std::vector<scene::Draw3> draws{box(kFloor)};
    for (const Box& p : plates) draws.push_back(box(p));
    const auto d = above(draws, lamps);
    w.capacities = {};
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    EXPECT_EQ(w.attempts, 2u);
    for (U j = 0; j < lamps.size(); ++j) {
      const CastLamp l = cast_lamp(lamps[j], 0);
      double most = 0, mean = 0, step = 0, true_step = 0;
      U part = 0;
      std::array<double, 2> before{-1, -1};
      for (std::size_t k = 0; k < w.ask->places.size(); k += 5) {
        const double e = summed(l, {w.ask->places[k].at[0], w.ask->places[k].at[1]}, [&](const double (&v)[3]) { return left(plates, {w.ask->places[k].at[0], w.ask->places[k].at[1]}, v); }, 256);
        const double a = w.placed[k][j];
        most = std::max(most, std::abs(a - e)), mean += std::abs(a - e), part += e > .02 && e < .98;
        if (before[0] >= 0) step = std::max(step, std::abs(a - before[0])), true_step = std::max(true_step, std::abs(e - before[1]));
        before = {a, e};
      }
      std::printf("[shadows] %zu plates, lamp %u: places are %.4f off in the middle, %.3f at most, %u in part shadow; from one to the next %.3f at most, %.3f by the sum\n", plates.size(), j,
                  mean / 800, most, part, step, true_step);
      EXPECT_LT(most, .015);
      EXPECT_LT(mean / 800, .002);
      EXPECT_LT(step, true_step + .015);
      EXPECT_GT(part, j == 3 ? 5u : 50u);
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A place under the skin of what it is on is lit where `clear` reaches past that; one that looks away from the lamp is asked
// from the lamp's side, and a slab then stands in its way; by a panel's back nothing comes.
TEST(PlacedLight, StartsClearOfItsSurfaceOnTheLampsSide) {
  PLD_SHADOWS_OPEN(dev);
  PLD_VULKAN_ALONE(dev);
  World w(*dev);
  w.ask->width = 64, w.ask->height = 36;
  w.ask->places = {at(.5f, .5f), at(.5f, .5f, -.004f), at(.5f, .5f, -.004f, {0, 0, 1}, .01f), at(.5f, .5f, -.004f, {0, 0, -1}, .01f),
                   at(.5f, .5f, -.99f, {0, 0, -1}, .02f), at(.5f, .5f, 3, {0, 0, 1}), at(0, 0, .4f, {0, 0, 1}, .05f), at(0, 0, .4f, {0, 0, 1}, .2f)};
  w.ask->expected = 8;
  ASSERT_NO_FATAL_FAILURE(w.open());
  const auto d = above({box(kFloor), box({{0, 0, .5f}, {.1f, .1f, .01f}})}, {sun({.05f, 0, 1}, .01f), panel(2, .1f, .1f, .5f)});
  ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
  EXPECT_EQ(w.attempts, 1u);
  const std::vector<std::array<float, 2>> want{{1, 1}, {0, 0}, {1, 1}, {1, 1}, {0, 0}, {1, 0}, {0, 0}, {1, 1}};
  for (std::size_t k = 0; k < want.size(); ++k)
    for (U j = 0; j < 2; ++j) EXPECT_EQ(w.placed[k][j], want[k][j]) << "place " << k << ", lamp " << j;
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Over a shutter: a thing that goes past shades what stands still for a part of it, and what it carries with it as if both stood.
TEST(PlacedLight, GoesWithWhatItIsOn) {
  PLD_SHADOWS_OPEN(dev);
  PLD_VULKAN_ALONE(dev);
  World w(*dev);
  w.ask->width = 64, w.ask->height = 36, w.ask->whole = true, w.ask->step = 4;
  Box slab{{-.8f, 0, .3f}, {.3f, .3f, .05f}}, roof{{-.8f, 0, .5f}, {.1f, .3f, .01f}};
  slab.speed = roof.speed = 1.6f;
  const float now = -.8f + 1.6f * 4.5f / 8;
  for (int k = 0; k < 60; ++k) w.ask->places.push_back(at(now - .29f + .0098f * float(k), .01f, .35f, {0, 0, 1}, .001f, 1 + 1));
  for (int k = 0; k < 60; ++k) w.ask->places.push_back(at(-1.7f + .055f * float(k), .01f));
  w.ask->expected = 120;
  ASSERT_NO_FATAL_FAILURE(w.open(8));
  const auto d = above({box(kFloor), box(slab, 8), box(roof, 8)}, {sun({0, 0, 1}, .02f)});
  ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
  for (int k = 0; k < 60; ++k) {
    const double off = std::abs(-.29 + .0098 * k);
    if (std::abs(off - .1) > .004) EXPECT_EQ(w.placed[std::size_t(k)][0], off < .1 ? 0 : 1) << k;
  }
  double most = 0;
  for (int k = 0; k < 60; ++k) {
    const double x = -1.7 + .055 * k;
    double want = 0;
    for (int m = 0; m < 8; ++m) want += std::abs(x - (-.8 + 1.6 * (m + .5) / 8)) > .3 ? .125 : 0;
    most = std::max(most, std::abs(want - w.placed[60 + std::size_t(k)][0]));
  }
  std::printf("[shadows] a slab that goes past: %.4f off at most\n", most);
  EXPECT_LT(most, .13);  // a place where the edge stands at one of the moments; between them it is a count of points
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A place's light hangs on nothing but itself: not on how many there are, their order, or what came before.
TEST(PlacedLight, IsTheSameWhateverItsNumber) {
  PLD_SHADOWS_OPEN(dev);
  PLD_VULKAN_ALONE(dev);
  std::mt19937 random(5);
  const auto u = [&](float a, float b) { return a + (b - a) * float(random() >> 8) / float(1 << 24); };
  std::vector<LightPlace> places;
  for (U k = 0; k < 3000; ++k) places.push_back(at(u(-1.6f, 1.6f), u(-.9f, .9f), 0));
  // And pieces of a sheet at a moment, a twentieth wide, each with a number of its own (light_place.slang).
  for (U k = 0; k < 3000; ++k) places.push_back({{u(-1.6f, 1.6f), u(-.9f, .9f), .01f}, octahedral({0, 0, 1}), std::bit_cast<float>(k), 0xff000000u | k % 8, {0x2a66, 0x2a660000}});
  std::map<U, std::vector<float>> first;
  std::vector<U> order(places.size());
  for (U k = 0; k < order.size(); ++k) order[k] = k;
  const auto d = heap(11, 4, 5);
  for (int round = 0; round < 3; ++round) {
    World w(*dev);
    w.ask->width = 64, w.ask->height = 36, w.ask->whole = true, w.ask->step = 2, w.ask->expected = 100;
    for (const U k : order) w.ask->places.push_back(places[k]);
    ASSERT_NO_FATAL_FAILURE(w.open(4));
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    for (std::size_t n = 0; n < order.size(); ++n) {
      const auto [it, fresh] = first.try_emplace(order[n], w.placed[n]);
      if (!fresh) ASSERT_EQ(it->second, w.placed[n]) << "place " << order[n];
    }
    std::ranges::shuffle(order, random);
    if (round) order.resize(1000);
  }
  U part = 0;
  for (const auto& [k, v] : first) part += v[0] > 0 && v[0] < 1;
  EXPECT_GT(part, 100u);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// ---- What a share goes through within the shutter -------------------------------------------------------------------

// A plate that goes past throws an edge that is there and gone: under it a share is all or nothing at every moment, whatever its
// mean. Under one that stands nothing changes, however soft its edge; and where no surface answers light nothing is asked.
TEST(LampChanges, AreTheLeastAndTheGreatestShare) {
  PLD_SHADOWS_OPEN(dev);
  PLD_VULKAN_ALONE(dev);
  const auto answers = std::make_shared<scene::ShaderCall>();
  answers->point = schema::ShaderPoint::PaintedSurface;
  for (const float wide : {.001f, .4f}) {
    World w(*dev);
    w.ask->width = 640, w.ask->height = 360, w.ask->whole = true, w.ask->step = 4, w.ask->changes = true;
    ASSERT_NO_FATAL_FAILURE(w.open(8));
    Box goes{{-.6f, -.4f, .6f}, {.3f, .3f, 1e-4f}};
    const Box stands{{.6f, .5f, .6f}, {.2f, .2f, 1e-4f}};
    goes.speed = .6f;
    std::vector<scene::Draw3> draws{box(kFloor), box(goes, 8), box(stands)};
    draws[0].shader = answers;
    const std::vector<scene::Lamp> lamps{sun({0, 0, 1}, wide)};
    const auto d = above(draws, lamps);
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    ASSERT_EQ(w.changed.size(), 2 * 640u * 360u);
    const CastLamp l = cast_lamp(lamps[0], 0);
    double most = 0, mean = 0, over = 0;
    U changing = 0, wrong = 0, still = 0, unseen = 0;
    for (U y = 7; y < 355; y += 5)
      for (U x = 7; x < 635; x += 5) {
        const std::size_t k = std::size_t(y) * 640 + x;
        const auto at = place(*w.ask, x, y);
        if (std::abs(w.seen[k].arrives[3] - 20) > .001f) continue;  // a plate
        double low = 1, high = 0, sum = 0, squares = 0;
        for (U m = 0; m < 8; ++m) {
          Box now = goes;
          now.at[0] += .6f * (float(m) + .5f) / 8;
          const double e = summed(l, at, [&](const double (&v)[3]) { return left({now, stands}, at, v); }, 24);
          low = std::min(low, e), high = std::max(high, e), sum += e / 8, squares += e * e / 8;
        }
        if (high - low < .02) still += w.changed[2 * k] != 0;  // by a corner of what goes past, at the most
        if (high - low < .3 || sum < .03 || sum > .97) continue;
        // A shadow that is here for one moment of the eight, which none of the shares' few rays met: they say all of it arrives, and
        // changes of nothing are not asked for.
        const bool missed = w.seen[k].arrives[0] > .995 || w.seen[k].arrives[0] < .005;
        unseen += missed;
        if (missed) continue;
        ++changing;
        // What much goes past is told by the pixel itself; of the rest its neighbours' mean, as who reads it has it (painted_points.slang, Goes).
        double down = 0, up = 0, turning = 0;
        bool none = false, all = false;
        for (int n = 0; n < 9; ++n) {
          const U word = w.changed[2 * (k + std::size_t(n % 3 - 1) * 3 + std::size_t(n / 3 - 1) * 3 * 640)];
          const double d = (word & 127) / 127., u = (word >> 7 & 127) / 127.;
          if (n == 4 && d + u >= .5) {
            down = d, up = u, turning = (word >> 14 & 31) / 31., none = word >> 19 & 1, all = word >> 20 & 1;
            break;
          }
          down += d / 9, up += u / 9, turning += (word >> 14 & 31) / 31. * (d + u) / 9;
          if (n == 8) turning /= std::max(down + up, 1e-6);
        }
        const double off = std::max(std::abs(low - (none ? 0 : sum - down)), std::abs(high - (all ? 1 : sum + up)));
        mean += off, most = std::max(most, off), wrong += off > .15;
        over += std::abs(std::clamp(6 * ((low + high) * sum - squares - low * high) / ((high - low) * (high - low)), 0., 1.) - turning);
      }
    std::printf("[shadows] a sun of %.3f: %u places under what goes past, %.3f off in the middle, %.3f at most, %u by .15; %u where nothing changes; %u that the shares say nothing of; for how long, %.3f off\n", double(wide), changing,
                mean / changing, most, wrong, still, unseen, over / changing);
    EXPECT_GT(changing, 300u);
    EXPECT_LT(mean / changing, .05);
    EXPECT_LT(wrong, changing / 20);
    EXPECT_LT(still, 40u);
    EXPECT_LT(unseen, changing / 5);
    EXPECT_LT(over / changing, .15);  // it says how wide a step is, no more
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A lamp that turns within the shutter throws a shadow that is there and gone though no thing moves.
TEST(LampChanges, GoByTheLampToo) {
  PLD_SHADOWS_OPEN(dev);
  PLD_VULKAN_ALONE(dev);
  World w(*dev);
  w.ask->width = 320, w.ask->height = 180, w.ask->whole = true, w.ask->changes = true;
  ASSERT_NO_FATAL_FAILURE(w.open(8));
  auto lamp = sun({.5f, 0, 1}, .02f);
  std::vector<scene::LampValue> at(8, lamp.value.values[0]);
  for (U k = 0; k < 4; ++k) at[k].direction = {-.5f, 0, 1};
  lamp.value = decltype(lamp.value)::of(at);
  const auto answers = std::make_shared<scene::ShaderCall>();
  answers->point = schema::ShaderPoint::PaintedSurface;
  std::vector<scene::Draw3> draws{box(kFloor), box({{0, 0, .5f}, {.2f, .2f, .01f}})};
  draws[0].shader = answers;
  const auto d = above(draws, {lamp});
  ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
  ASSERT_EQ(w.changed.size(), 2 * w.seen.size());
  U comes = 0, half = 0;
  for (std::size_t k = 0; k < w.seen.size(); ++k) {
    if (std::abs(w.seen[k].arrives[0] - .5f) > .02f) continue;
    const U word = w.changed[2 * k];  // half of the time all of the lamp, and half none
    ++half, comes += (word >> 19 & 3) == 3 && std::abs(int(word & 127) - 63) < 4 && std::abs(int(word >> 7 & 127) - 63) < 4;
  }
  std::printf("[shadows] a lamp that turns: %u places in its shadow for half the time, %u are told so\n", half, comes);
  EXPECT_GT(half, 300u);
  EXPECT_GT(comes, half * 9 / 10);
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::shadows::test
