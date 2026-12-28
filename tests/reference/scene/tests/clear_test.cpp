// Clear things that bend light, by the light definition's known answers.
#include "clear.h"

#include <gtest/gtest.h>

#include <tuple>

#include "world.h"

namespace {
using namespace palladion::reference::scene;

TEST(ExactClear, FacesAndSheets) {
  EXPECT_NEAR(fresnel(1, 1.5), 0.04, 1e-15);
  EXPECT_NEAR(fresnel(std::cos(std::atan(1.5)), 1.5), 0.5 * std::pow((1 - 2.25) / (1 + 2.25), 2), 1e-12);  // Brewster's angle: one of the two halves is none
  EXPECT_EQ(fresnel(0.5, 1 / 1.5), 1);
  // The mean over the cosine, from outside and from inside, as the page has it.
  for (const auto& [eta, outside, inside] : {std::array{1.333, .06641, .47459}, {1.5, .09178, .59635}, {2.42, .21254, .86554}}) {
    double out = 0, in = 0;
    constexpr int kMany = 200000;
    for (int k = 0; k < kMany; ++k) {
      const double c = std::sqrt((k + 0.5) / kMany);
      out += fresnel(c, eta) / kMany, in += fresnel(c, 1 / eta) / kMany;
    }
    EXPECT_NEAR(out, outside, 6e-6);
    EXPECT_NEAR(in, inside, 6e-6);
    EXPECT_NEAR(in, 1 - (1 - outside) / (eta * eta), 6e-6);
  }
  const Sheeted clear = sheeted(1, 1.5, {1, 1, 1}), half = sheeted(1, 1.5, {0.5, 0.5, 0.5});
  EXPECT_NEAR(clear.through.x, 0.92308, 5e-6);
    EXPECT_NEAR(clear.through.x + clear.back.x, 1, 1e-14);
  EXPECT_NEAR(half.through.y, 0.46098, 5e-6);
    EXPECT_NEAR(half.back.y, 0.04922, 5e-6);
  // Snell's law, there and back.
  const Vec v = unit({0.6, 0.2, 0.5}), n{0, 0, 1}, l = bent_through(v, n, 1.5);
  EXPECT_NEAR(std::hypot(l.x, l.y) * 1.5, std::hypot(v.x, v.y), 1e-14);
  EXPECT_LT(l.z, 0);
  EXPECT_NEAR(length(bent_through(l, -n, 1 / 1.5) - v), 0, 1e-14);
}

TEST(ExactClear, ADullFaceLosesNothing) {
  for (const double alpha : {0.002, 0.04, 0.25, 1.0})
    for (const double eta : {1.5, 1 / 1.5, 2.42}) {
      const Facets f(alpha, eta);
      for (const double c : {1.0, 0.6, 0.2}) {
        const Vec v{std::sqrt(1 - c * c), 0, c};
        const Point point(7, 0);
        constexpr std::uint32_t kMany = 1 << 17;
        // Over all directions its values are one, and its own ways lie as these say: by what is mirrored, how far down they go and aside.
        std::array<double, 4> ways{}, values{};
        const auto add = [](std::array<double, 4>& to, const Vec& l, double much) { to[0] += much, to[1] += l.z > 0 ? much : 0, to[2] += l.z * much, to[3] += l.x * much; };
        std::uint32_t pair = 0;
        for (std::uint32_t k = 0; k < kMany; ++k) {
          pair = 3;
          add(ways, f.way(v, [&] { return point.pair(pair++, k, kMany); }), 1.0 / kMany);
        }
        if (alpha < 0.2) continue;
        for (std::uint32_t k = 0; k < kMany; ++k) {
          const Pair p = point.pair(2, k, kMany);
          const double z = 2 * p.a - 1, s = std::sqrt(1 - z * z), turn = 2 * kPi * p.b;
          const Vec to{s * std::cos(turn), s * std::sin(turn), z};
          add(values, to, f.value(v, to) * 4 * kPi / kMany);
        }
        for (std::size_t k = 0; k < 4; ++k) EXPECT_NEAR(ways[k], values[k], 0.02) << alpha << " " << eta << " " << c << ", " << k;
      }
    }
}

TEST(ExactClear, WhatIsClosed) {
  Shape box;
  for (int k = 0; k < 8; ++k) box.points.push_back({k & 1 ? 1.0 : 0.0, k & 2 ? 2.0 : 0.0, k & 4 ? 3.0 : 0.0});
  for (const auto& f : {std::array<std::uint32_t, 4>{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}}) box.triangles.push_back({f[0], f[1], f[2]}), box.triangles.push_back({f[0], f[2], f[3]});
  EXPECT_TRUE(closed(box));
  EXPECT_NEAR(held_by(box), 6, 1e-12);
  EXPECT_NEAR(mean_thickness(box), 24.0 / 22, 1e-12);
  Shape parted = box;  // each triangle with corners of its own, off by a hair
  parted.points.clear();
  for (auto& t : parted.triangles)
    for (std::uint32_t& k : t) parted.points.push_back(box.points[k] + Vec{1e-8, -1e-8, 0} * double(parted.points.size() % 3)), k = std::uint32_t(parted.points.size() - 1);
  EXPECT_TRUE(closed(parted));
  parted.triangles.pop_back();
  EXPECT_FALSE(closed(parted));
  EXPECT_NEAR(taken_by({0.5, 1, 0}, 2).x, std::log(2) / 2, 1e-15);
}

TEST(ExactClear, WhereLightLanded) {
  std::vector<Landed::One> ones;
  const Point point(3, 0);
  for (std::uint32_t k = 0; k < 20000; ++k) {
    const Pair a = point.pair(0, k, 1 << 15), b = point.pair(1, k, 1 << 15);
    ones.push_back({{float(a.a), float(a.b), float(b.a * b.a)}, {0, 0, 1}, {1, 1, 1}, k});
  }
  for (const int threads : {1, 7}) {
    const Landed landed(ones, threads);
    for (std::uint32_t k = 0; k < 200; ++k) {
      const Pair a = point.pair(2, k, 256), b = point.pair(3, k, 256);
      const Vec at{a.a, a.b, b.a};
      const double radius = 0.2 * b.b;
      std::vector<std::uint32_t> found, all;
      landed.near(at, radius, [&](const Landed::One& o, double) { found.push_back(o.on); });
      for (const Landed::One& o : ones)
        if (length(Vec{double(o.at[0]), double(o.at[1]), double(o.at[2])} - at) <= radius) all.push_back(o.on);
      std::sort(found.begin(), found.end());
      ASSERT_EQ(found, all) << k;
    }
  }
}

// Worlds by hand.
Body box_of(const std::string& name, const Vec& low, const Vec& high) {
  auto s = std::make_shared<Shape>();
  for (int k = 0; k < 8; ++k) s->points.push_back({k & 1 ? high.x : low.x, k & 2 ? high.y : low.y, k & 4 ? high.z : low.z});
  for (const auto& f : {std::array<std::uint32_t, 4>{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}}) s->triangles.push_back({f[0], f[1], f[2]}), s->triangles.push_back({f[0], f[2], f[3]});
  return {.name = name, .shape = s};
}
Body ball_of(const std::string& name, const Vec& middle, double radius, int around = 256) {
  auto s = std::make_shared<Shape>();
  const int rings = around / 2;
  for (int i = 0; i <= rings; ++i)
    for (int j = 0; j < around; ++j) {
      const double q = kPi * i / rings, p = 2 * kPi * j / around;
      const Vec n{std::sin(q) * std::cos(p), std::sin(q) * std::sin(p), i == rings ? -1.0 : i ? std::cos(q) : 1.0};
      const Vec at = i == 0 || i == rings ? Vec{0, 0, n.z} : n;
      s->points.push_back(middle + at * radius), s->normals.push_back(at);
    }
  for (int i = 0; i < rings; ++i)
    for (int j = 0; j < around; ++j) {
      const auto at = [&](int a, int b) { return std::uint32_t(a * around + b % around); };
      if (i) s->triangles.push_back({at(i, j), at(i + 1, j), at(i, j + 1)});
      if (i + 1 < rings) s->triangles.push_back({at(i, j + 1), at(i + 1, j), at(i + 1, j + 1)});
    }
  return {.name = name, .shape = s};
}
Body sheet_of(const std::string& name, const Vec& middle, double half) {
  auto s = std::make_shared<Shape>();
  const Vec x{half, 0, 0}, y{0, half, 0};
  s->points = {middle - x - y, middle + x - y, middle + x + y, middle - x + y}, s->triangles = {{0, 1, 2}, {0, 2, 3}};
  return {.name = name, .shape = s, .double_sided = true};
}
Body matte(Body b, const Vec& color) {
  b.color = color, b.roughness = 1, b.specular = 0;
  return b;
}
Body clear_of(Body b, double index, double roughness = 0, const Vec& color = {1, 1, 1}, double depth = 0, bool thin = false) {
  b.color = color, b.roughness = roughness, b.clear = Body::Clear{index, depth, thin};
  return b;
}
/// Looks along -v at `at` from `off`, orthographic, and sees `size` metres.
Camera looking(const Vec& v, double size, double off = 5, const Vec& at = {}) {
  Camera c;
  const Frame f(v);
  c.place = {f.x, f.y, f.z, at + v * off};
  c.perspective = false, c.height = size, c.pixel = 1, c.ev100 = std::log2(1 / 1.2);  // exposure 1
  return c;
}
World even(const Vec& light) {
  World w;
  w.sky = {light, light, light}, w.background = light, w.look = "none", w.thrown.many = 0;
  return w;
}
struct Mean {
  Vec radiance, display, error;  // the error of both together
};
/// Of the whole picture, by so many points, each with the next of the light that lamps threw.
Mean seen(const Stage& stage, std::uint32_t many = 1 << 14, std::uint32_t ways = 1) {
  Vec all, squares, display;
  if (sparing) many = std::min(many, 16 * sparing);
  for (std::uint32_t k = 0; k < many; ++k) {
    const Point point(11 + k % 16, k / 16);
    const Pair p = point.pair(0);
    const Stage::Seen s = stage.see(p.a, p.b, 1, point, {.ways = ways, .store = k % Stage::kStores});
    const Vec both = s.radiance + s.display;
    all += s.radiance / many, squares += both * both / many, display += s.display / many;
  }
  const auto off = [&](double q, double m) { return std::sqrt(std::max(0.0, q - m * m) / many); };
  const Vec both = all + display;
  return {all, display, {off(squares.x, both.x), off(squares.y, both.y), off(squares.z, both.z)}};
}
/// `known`: how well it must be known at the least, as a share.
void expect(const Mean& m, const Vec& want, const std::string& what, double slack = 1e-6, double known = 0.01) {
  for (int k = 0; k < 3; ++k) EXPECT_LE(m.error[k], known * want[k]) << what << ", channel " << k;
  for (int k = 0; k < 3; ++k) EXPECT_NEAR(m.radiance[k] + m.display[k], want[k], slack + 4 * m.error[k]) << what << ", channel " << k << ", known to " << m.error[k];
}
const Vec kOne{1, 1, 1};

TEST(ExactClear, InEvenLightItIsNotSeen) {
  for (const bool all_light : {false, true})
    for (const double roughness : {0.0, 0.15, 0.6}) {
      const std::string what = (all_light ? "all light, roughness " : "roughness ") + std::to_string(roughness);
      World w = even(kOne);
      w.all_light = all_light, w.camera = looking(unit({0.3, 0.2, 1}), 2.6);
      w.bodies = {clear_of(ball_of("ball", {}, 1), 1.5, roughness)};
      expect(seen(Stage(w)), kOne, "a ball, " + what, 2e-3);
      // A cube in which light that comes in by one face may never leave by the next, a drop in it and a hollow in that.
      w.bodies = {clear_of(box_of("cube", {-1, -1, -1}, {1, 1, 1}), 2.42, roughness), clear_of(ball_of("drop", {0.2, 0.1, 0}, 0.7), 1.333, roughness), clear_of(ball_of("hollow", {0.1, 0, 0.1}, 0.4), 1, roughness)};
      expect(seen(Stage(w)), kOne, "one in another, " + what, 2e-3);
      w.bodies = {clear_of(box_of("shell", {-1, -1, -1}, {1, 1, 1}), 1.5, roughness, kOne, 0, true)};
      expect(seen(Stage(w)), kOne, "a shell, " + what, 2e-3);
      if (!all_light) continue;
      // And a mirror beside a ball mirrors nothing of it. (By the page's own rules what stands in a mirror that is seen through it is black.)
      w.bodies = {clear_of(ball_of("ball", {}, 1), 1.5, roughness), sheet_of("mirror", {0, 0, -1.2}, 5)};
      w.bodies[1].color = kOne, w.bodies[1].metalness = 1, w.bodies[1].roughness = 0.05;
      expect(seen(Stage(w)), kOne, "a ball on a mirror, " + what, 4e-3);
    }
}

TEST(ExactClear, APane) {
  World w = even({});
  w.sky.ground = kOne, w.background = kOne, w.camera = looking({0, 0, 1}, 0.5);
  w.bodies = {clear_of(box_of("pane", {-9, -9, -0.1}, {9, 9, 0.1}), 1.5)};
  expect(seen(Stage(w), 1 << 16), kOne * 0.92308, "straight on");
  w.bodies[0].color = {0.5, 1, 0.25}, w.bodies[0].clear->depth = 0.1;  // so 1/4, 1 and 1/16 of it is left across the pane
  const auto lets = [](double a) { return 0.96 * 0.96 * a / (1 - 0.04 * 0.04 * a * a); };
  expect(seen(Stage(w), 1 << 16), {lets(0.25), lets(1), lets(1.0 / 16)}, "that takes light");
  w.bodies[0].place.x = {2, 0, 0}, w.bodies[0].place.y = {0, 2, 0}, w.bodies[0].place.z = {0, 0, 2};  // as it was made, larger
  expect(seen(Stage(w), 1 << 16), {lets(0.25), lets(1), lets(1.0 / 16)}, "made larger");
  // Two that overlap are one where they are of one stuff, and a face within them is none.
  w.bodies = {clear_of(box_of("one", {-9, -9, -0.1}, {9, 9, 0.1}), 1.5), clear_of(box_of("other", {-5, -5, -0.3}, {5, 5, 0.05}), 1.5)};
  expect(seen(Stage(w), 1 << 16), kOne * 0.92308, "of two");
  // The smaller of two rules where they overlap, whichever is written first: a quarter of the way is through it.
  for (const bool first : {false, true}) {
    w.bodies = {clear_of(box_of("large", {-9, -9, -0.1}, {9, 9, 0.1}), 1.5, 0, {0.5, 1, 0.5}, 0.2), clear_of(box_of("small", {-5, -5, 0}, {5, 5, 0.05}), 1.5, 0, {0.5, 0.25, 1}, 0.05)};
    if (first) std::swap(w.bodies[0], w.bodies[1]);
    const double rest = std::pow(0.5, 0.75);
    expect(seen(Stage(w), 1 << 16), {lets(rest * 0.5), lets(0.25), lets(rest)}, "with another in it");
  }
  // One that flows gives way to one that doesn't, however small it is, and is seen where it is alone. Of two that flow the smaller rules.
  for (const bool both : {false, true}) {
    w.bodies = {clear_of(box_of("large", {-9, -9, -0.1}, {9, 9, 0.1}), 1.5, 0, {0.5, 1, 0.5}, 0.2), clear_of(box_of("small", {-5, -5, 0}, {5, 5, 0.15}), 1.5, 0, {0.5, 0.25, 1}, 0.05)};
    w.bodies[1].clear->flows = true, w.bodies[0].clear->flows = both;
    if (both) expect(seen(Stage(w), 1 << 16), {lets(std::pow(0.5, 0.5) * 0.125), lets(1.0 / 64), lets(std::pow(0.5, 0.5))}, "both flow");
    else expect(seen(Stage(w), 1 << 16), {lets(0.25), lets(0.25), lets(0.5)}, "one that flows");
  }
  // One that fades in.
  w.bodies = {clear_of(box_of("pane", {-9, -9, -0.1}, {9, 9, 0.1}), 1.5)}, w.bodies[0].opacity = 0.25;
  expect(seen(Stage(w), 1 << 16), kOne * (0.75 + 0.25 * 0.92308), "that fades in");
  // A sheet, before what is shown and not lit, and under a sky that it mirrors.
  w = even({});
  w.sky.overhead = {1, 1, 1}, w.background = {0.2, 0.4, 0.8}, w.camera = looking({0, 0, 1}, 0.5);
  w.bodies = {clear_of(sheet_of("sheet", {}, 9), 1.5, 0, {0.5, 1, 0.5}, 0, true)};
  Mean m = seen(Stage(w), 1 << 10);
  EXPECT_NEAR(m.display.x, 0.2 * 0.46098, 2e-6);
  EXPECT_NEAR(m.display.y, 0.4 * 0.92308, 2e-6);
  EXPECT_NEAR(m.radiance.z, 0.04922, 1e-5);
  EXPECT_NEAR(m.radiance.y, 0.07692, 1e-5);
}

TEST(ExactClear, ABallGathersRays) {
  // At 1.5 radii from its middle, those that ran near it.
  World w = even({});
  w.camera = looking({0, 0, 1}, 0.04);
  Body light = sheet_of("light", {0, 0, -1.5}, 2e-5);
  light.emission = kOne;
  w.bodies = {clear_of(ball_of("ball", {}, 1, 512), 1.5), light};
  const Mean m = seen(Stage(w), 1 << 12);
  EXPECT_NEAR(m.radiance.x, 0.9216, 0.02);
  w.bodies[1] = sheet_of("light", {0, 0, -1.4}, 2e-5), w.bodies[1].emission = kOne;
  EXPECT_LT(seen(Stage(w), 1 << 12).radiance.x, 0.02);
}

TEST(ExactClear, WhatIsWrittenKeepsItsLook) {
  World w = even({});
  w.camera = looking({0, 0, 1}, 0.5);
  Body light = matte(sheet_of("light", {0, 0, -0.5}, 3), {});
  light.emission = {0.5, 1, 2};
  w.bodies = {clear_of(box_of("water", {-9, -9, -1}, {9, 9, 0}), 1.333), light};
  const double f = fresnel(1, 1.333);
  expect(seen(Stage(w), 1 << 14), light.emission * (1 - f), "in water");
}

TEST(ExactClear, AFloorUnderWater) {
  // Of a layer without end a wide one will do; the floor lies in it, as what it wets does.
  for (const auto& [index, f_out, f_in, want] : {std::tuple{1.333, .06641, .47459, std::array{.13411, .35779, .68416, .38357}}, {1.5, .09178, .59635, std::array{.12800, .31607, .63283, .35111}}, {2.42, .21254, .86554, std::array{.19931, .27049, .46184, .30504}}})
    for (const int k : {0, 1, 2, 3}) {
      const double d = std::array{0.2, 0.5, 0.8, 0.5}[std::size_t(k)];
      const Vec v = k < 3 ? Vec{0, 0, 1} : Vec{std::sin(kPi / 3), 0, 0.5};
      World w = even(kOne);
      w.all_light = true, w.camera = looking(v, 1);
      w.bodies = {clear_of(box_of("water", {-5001, -5001, -1.5}, {5001, 5001, 0}), index), matte(sheet_of("floor", {0, 0, -1}, 5000), kOne * d)};
      expect(seen(Stage(w), 1 << 17), kOne * want[std::size_t(k)], "index " + std::to_string(index) + ", case " + std::to_string(k), 5e-4);
      if (k) continue;
      // By the floor's own light alone: the sky that gets down to it, sent up once.
      const double f = fresnel(1, index);
      w.all_light = false;
      expect(seen(Stage(w), 1 << 17), kOne * (f + (1 - f) * d * (1 - f_in)), "its own light, index " + std::to_string(index), 5e-4);
      (void)f_out;
    }
}

TEST(ExactClear, WhatItStandsOn) {
  // A cube on a floor has air under it, whichever of the two rounding puts before the other: from above it is seen as over a gap that is
  // told, and through its side the floor under it isn't seen at all, where all light turns round.
  const Vec blue{0.1, 0.2, 0.7};
  for (const double turn : {35.0, 65.0}) {
    const Vec v{std::sin(turn * kPi / 180), 0, std::cos(turn * kPi / 180)};
    std::vector<Mean> found;
    for (const double gap : {1e-3, 0.0, 1e-9, -1e-9, -0.01}) {
      World w = even(kOne);
      w.all_light = true, w.camera = looking(v, 0.02, 5, turn < 50 ? Vec{0, 0, 1} : Vec{0.5, 0, 0.1}), w.camera.pixel = 1.0 / 1080;
      w.bodies = {clear_of(box_of("cube", {-0.5, -0.5, gap}, {0.5, 0.5, 1}), 1.5), matte(sheet_of("floor", {}, 50), blue)};
      found.push_back(seen(Stage(w), 1 << 16));
    }
    for (std::size_t k : {1u, 2u, 3u})
      for (int c = 0; c < 3; ++c) EXPECT_NEAR(found[k].radiance[c], found[0].radiance[c], 4 * (found[k].error[c] + found[0].error[c]) + 1e-3) << turn << " degrees, case " << k << ", channel " << c;
    EXPECT_GT(length(found[4].radiance - found[0].radiance), 0.05) << turn;  // wet
  }
  // A film no thicker than what counts as touching stays a film.
  std::vector<Mean> found;
  for (const double gap : {1e-3, 0.0}) {
    World w = even(kOne);
    w.all_light = true, w.camera = looking(unit({0.5, 0, 1}), 0.02), w.camera.pixel = 1.0 / 1080;
    w.bodies = {clear_of(box_of("film", {-20, -20, gap}, {20, 20, gap + 2e-5}), 1.5, 0, {0.5, 0.8, 1}, 2e-5), matte(sheet_of("floor", {}, 50), blue)};
    found.push_back(seen(Stage(w), 1 << 16));
  }
  for (int c = 0; c < 3; ++c) EXPECT_NEAR(found[1].radiance[c], found[0].radiance[c], 0.15 * found[0].radiance[c]) << "a film, channel " << c;
}

TEST(ExactClear, LightThrownThroughIt) {
  // The sun straight down through water: what gets in lands, what lands is sent up, and light is denser below.
  const double index = 1.333, f = fresnel(1, index), d = 0.5;
  World w = even({});
  Lamp sun;
  sun.name = "sun", sun.lux = kPi, sun.across = 0.009;
  w.lamps = {sun}, w.thrown.many = 1 << 21, w.thrown.radius = 0.05;
  const Vec v = unit({0.6, 0, 0.8});
  w.camera = looking(v, 0.8);
  const Body water = clear_of(box_of("water", {-3, -3, -1.5}, {3, 3, 0}), index), ground = matte(sheet_of("floor", {0, 0, -1}, 3), kOne * d);
  w.bodies = {water, ground};
  const double out = 1 - fresnel(v.z, index);
  expect(seen(Stage(w, 8), 1 << 14), kOne * ((1 - f) * d / (index * index) * out), "the floor of a pool", 2e-3);
  // It is lit by no ray that runs straight; without shadows of the water it is lit as if that were not there.
  w.bodies[0].casts_shadows = false;
  expect(seen(Stage(w, 8), 1 << 14), kOne * (d / (index * index) * out), "whose water stands in no light's way", 1e-6);
  // A smooth sheet bends nothing, and light goes straight through it.
  w.bodies = {clear_of(sheet_of("sheet", {0, 0, 0}, 3), 1.5, 0, {0.5, 1, 0.5}, 0, true), ground};
  w.bodies[1] = matte(sheet_of("floor", {0, 0, -1}, 30), kOne * d), w.camera = looking(unit({0.9, 0, 0.1}), 0.01, 5, {0, 0, -1});  // from under it
  expect(seen(Stage(w, 8), 1 << 14), Vec{0.46098, 0.92308, 0.46098} * d, "under a sheet", 1e-4);
  // A lamp in the middle of a ball lights what is around as if that were not there, whatever goes to and fro in it.
  w = even({});
  Lamp lamp;
  lamp.kind = Lamp::Kind::Ball, lamp.name = "lamp", lamp.lumens = 4 * kPi * 4;
  w.lamps = {lamp}, w.thrown.many = 1 << 21, w.thrown.radius = 0.05, w.camera = looking(unit({0.6, 0, 0.8}), 0.5, 1, {1.2, 0.3, -1.5});
  Body around = matte(sheet_of("floor", {0, 0, -1.5}, 4), kOne * d);
  w.bodies = {around};
  const Mean bare = seen(Stage(w), 1 << 14);
  for (const double roughness : {0.0, 0.3}) {
    w.bodies = {clear_of(ball_of("ball", {}, 0.5, 512), 1.5, roughness), around};
    if (roughness > 0) w.bodies[0].shape = ball_of("ball", {}, 0.5, 512).shape;
    expect(seen(Stage(w, 8), 1 << 14), bare.radiance, "about a lamp in glass", 0.02 * bare.radiance.x);
  }
}

TEST(ExactClear, ThrownLightIsWhatWaysFromTheFloorFind) {
  // The same light by ways that go the other way round: a lamp whose light is followed through a ball, and in its place a ball that
  // glows, which ways from the floor meet through it.
  const double lumens = 100, radius = 0.4;
  for (const auto& [roughness, thin] : {std::pair{0.0, false}, {0.3, false}, {0.0, true}, {0.35, true}}) {
    World w = even({});
    w.all_light = true, w.thrown.many = 1 << 21, w.thrown.radius = 0.03;
    w.camera = looking(unit({0.95, 0.1, 0.31}), 0.25, 5, {0.15, 0, -0.9});
    const Body ground = matte(sheet_of("floor", {0, 0, -0.9}, 6), {0.5, 0.25, 0.1});
    Lamp lamp;
    lamp.kind = Lamp::Kind::Ball, lamp.name = "lamp", lamp.middle = {0, 0.3, 1.6}, lamp.radius = radius, lamp.lumens = lumens;
    Body glows = matte(ball_of("glows", lamp.middle, radius, 128), {});
    glows.emission = kOne * (lumens / (4 * kPi * kPi * radius * radius));
    const Body lens = clear_of(ball_of("lens", {}, 0.5), 1.5, roughness, {0.9, 0.6, 1}, thin ? 0 : 0.5, thin);
    w.bodies = {lens, ground}, w.lamps = {lamp};
    const Mean thrown = seen(Stage(w, 8), 1 << 15);
    w.bodies = {lens, ground, glows}, w.lamps = {};
    const Mean met = seen(Stage(w), 1 << 17);
    const std::string what = std::string(thin ? "a shell" : "a ball") + " of roughness " + std::to_string(roughness);
    for (int k = 0; k < 3; ++k) {
      EXPECT_LT(met.error[k], 0.02 * met.radiance[k]) << what;
      EXPECT_NEAR(thrown.radiance[k], met.radiance[k], 4 * std::hypot(met.error[k], thrown.error[k]) + 0.01 * met.radiance[k]) << what << ", channel " << k << ", known to " << met.error[k] << " and " << thrown.error[k];
    }
  }
}

TEST(ExactClear, LampsInItsFaces) {
  // A round sun mirrored in the flat face of a block, and through it from below.
  const double index = 1.5;
  World w = even({});
  Lamp sun;
  sun.name = "sun", sun.lux = 2, sun.across = 0.2, sun.to = unit({-0.6, 0, 0.8});
  w.lamps = {sun}, w.thrown.many = 0;
  const double radiance = 2 / (kPi * std::pow(std::sin(0.1), 2));
  w.bodies = {clear_of(box_of("block", {-3, -3, -1}, {3, 3, 0}), index)};
  w.camera = looking(unit({0.6, 0, 0.8}), 0.2);
  const double f = fresnel(0.8, index), t = 1 - f;
  // From the back face as well, and after every turn within: t² f / (1 - f²) in all.
  expect(seen(Stage(w), 1 << 18), kOne * (radiance * (f + t * t * f / (1 - f * f))), "mirrored", radiance * 2e-3);
  w.camera = looking(unit({0.6, 0, -0.8}), 0.2, 5, {0, 0, -1});
  expect(seen(Stage(w), 1 << 15), kOne * (radiance * t * t / (1 - f * f)), "seen through it", radiance * 5e-3);
}

TEST(ExactClear, TheFillLosesWhatItKeeps) {
  // Below a wide pane that keeps some of even light, far within the fill's reach it is less by just that; and one that keeps none is nothing to it.
  World w = even({});
  w.fill.radiance = kOne, w.fill.reach = 1e5, w.camera = looking(unit({1, 0, 0.05}), 0.001, 5, {0, 0, -1});
  const Body ground = matte(sheet_of("floor", {0, 0, -1}, 300), kOne * 0.5);
  w.bodies = {clear_of(box_of("pane", {-900, -900, 0}, {900, 900, 1}), 1.5), ground};
  w.bodies[0].color = {1, 0.5, 0}, w.bodies[0].clear->depth = 1;
  const Mean m = seen(Stage(w), 1 << 14);
  EXPECT_NEAR(m.radiance.x, 0.5, 1e-3);
  // What is mirrored at its faces is not kept: F_e of what is black within, and of one that leaves some a little more.
  // The floor answers what arrives as it does under anything that stands near.
  const auto answers = [](double open) { return 0.5 * open / (1 - 0.9 * 0.5 * (1 - open)); };
  EXPECT_NEAR(m.radiance.z, answers(0.0918), 0.004);
  EXPECT_GT(m.radiance.y, answers(0.35));
  EXPECT_LT(m.radiance.y, answers(0.55));
}

TEST(ExactClear, AMirrorBelowIt) {
  // A mirror under a thick pane shows the lamp that the pane lets through, whether or not it is asked what else stands about it.
  World w = even({});
  Lamp sun;
  sun.name = "sun", sun.lux = 2, sun.across = 0.2, sun.to = unit({-0.6, 0, 0.8});
  w.lamps = {sun};
  w.camera = looking(unit({0.6, 0, 0.8}), 0.02, 0.05, {0, 0, -1});
  Body mirror = sheet_of("mirror", {0, 0, -1}, 40);
  mirror.color = kOne, mirror.metalness = 1, mirror.roughness = 0.1;
  w.bodies = {mirror};
  const double bare = seen(Stage(w), 1 << 14).radiance.x, f = fresnel(0.8, 1.5);
  w.bodies = {clear_of(box_of("pane", {-40, -40, 0}, {40, 40, 0.1}), 1.5), mirror};
  for (const int steps : {0, 1}) {
    w.steps = steps;
    const Mean m = seen(Stage(w), 1 << 15);
    const double lets = (1 - f) / (1 + f), back = 2 * f / (1 + f);  // asked once, the mirror sees itself in the pane as well
    EXPECT_NEAR(m.radiance.x, bare * lets * (steps ? 1 + back : 1), 0.01 * bare + 4 * m.error.x) << steps << " steps, known to " << m.error.x;
  }
}

TEST(ExactClear, WhatALampIsFor) {
  World w = even({});
  Lamp sun;
  sun.name = "sun", sun.lux = 2, sun.across = 0.2, sun.to = unit({-0.6, 0, 0.8});
  w.lamps = {sun}, w.camera = looking(unit({0.6, 0, 0.8}), 0.02, 0.05, {0, 0, -1});
  Body mirror = sheet_of("mirror", {0, 0, -1}, 40);
  mirror.color = kOne, mirror.metalness = 1, mirror.roughness = 0.1;
  w.bodies = {mirror};
  const double bare = seen(Stage(w), 1 << 14).radiance.x, f = fresnel(0.8, 1.5), lets = (1 - f) / (1 + f), back = 2 * f / (1 + f);
  w.bodies = {clear_of(box_of("pane", {-40, -40, 0}, {40, 40, 0.1}), 1.5), mirror};
  const auto is = [&](double want, const std::string& what) {
    const Mean m = seen(Stage(w), 1 << 15);
    EXPECT_NEAR(m.radiance.x, want, 0.01 * bare + 4 * m.error.x) << what << ", " << w.steps << " steps, known to " << m.error.x;
  };
  const Things but_pane{.all = false, .bodies = {1}}, but_mirror{.all = false, .bodies = {0}};
  for (const int steps : {0, 1}) {
    w.steps = steps;
    w.lamps[0].lights = but_mirror;
    is(0, "a mirror that the lamp isn't for");
    w.lamps[0].lights = but_pane;
    is(bare * lets * (steps ? 1 + back : 1), "a pane that it isn't for");  // which mirrors what the mirror sends on
    w.lamps[0].lights = {}, w.lamps[0].casts = but_pane;
    is(bare * (steps ? 1 + back : 1), "a pane that isn't in its way");
    w.lamps[0].casts = {}, w.bodies[0].casts_shadows = false;
    is(bare * (steps ? 1 + back : 1), "a pane in no light's way");
    w.bodies[0].casts_shadows = true;
    // A black one that casts none, below that which does, takes nothing of the light that comes bent through the other.
    w.bodies.push_back(clear_of(box_of("black", {-40, -40, -0.5}, {40, 40, -0.4}), 1.5, 0, {}, 0.001)), w.bodies[2].casts_shadows = false;
    is(bare * lets * (steps ? 1 + f : 1), "a black pane in no light's way, under another");
    w.bodies.pop_back();
  }
  // An upright pane that the lamp isn't for throws none of its light back on the floor before it.
  const Body ground = matte(sheet_of("floor", {0, 0, -1}, 40), kOne * 0.5);
  w.steps = 0, w.lamps[0].to = unit({0.6, 0, 0.8}), w.thrown.many = 1 << 23, w.thrown.radius = 1;
  w.camera = looking(unit({0.1, 0, 1}), 0.1, 0.3, {1.3, 0, -1}), w.bodies = {ground};
  const Vec alone = seen(Stage(w), 1 << 12).radiance;
  w.bodies = {clear_of(box_of("pane", {1, -4, -1.5}, {1.1, 4, 5}), 1.5), ground};
  EXPECT_GT(seen(Stage(w, 8), 1 << 12).radiance.x, 1.02 * alone.x);
  w.lamps[0].lights = but_pane;
  expect(seen(Stage(w, 8), 1 << 12), alone, "a floor before a pane that the lamp isn't for", 1e-6);
}

TEST(ExactClear, ALampsHousingIsSeenThroughIt) {
  // What a lamp stands in is seen as it is through glass, and the lamp adds nothing to it; a mirror in its place has the lamp once.
  World w = even({});
  w.camera = looking({0, 0, 1}, 0.1);
  Body globe = matte(ball_of("globe", {0, 0, -1}, 0.4, 96), {});
  globe.emission = kOne * 3;
  Lamp lamp;
  lamp.kind = Lamp::Kind::Ball, lamp.name = "lamp", lamp.middle = {0, 0, -1}, lamp.radius = 0.4, lamp.lumens = 50, lamp.stands_in = {1};
  const double f = fresnel(1, 1.5), lets = (1 - f) / (1 + f);
  w.bodies = {clear_of(box_of("pane", {-9, -9, 0}, {9, 9, 0.1}), 1.5), globe}, w.lamps = {lamp}, w.thrown.many = 1 << 12;
  expect(seen(Stage(w), 1 << 15), globe.emission * lets, "through a pane", 1e-3);
  w.lamps[0].specular = 0;
  expect(seen(Stage(w), 1 << 15), globe.emission * lets, "of a lamp that nothing mirrors", 1e-3);
}

TEST(ExactClear, WhatIsSaidOfItsShadow) {
  // One that casts none is nothing to a matte floor below it, by the page's own rules and with all the light, and the floor's gloss still
  // sees it: under one that is black and without an end a mirror shows nothing.
  for (const bool all_light : {false, true}) {
    World w = even(kOne);
    w.all_light = all_light, w.camera = looking(unit({0.3, 0, 1}), 0.02, 0.05, {0, 0, -1});
    Body black = clear_of(box_of("black", {-900, -900, 0}, {900, 900, 1}), 1.5, 0, {}, 0.001);
    black.casts_shadows = false;
    w.bodies = {black, matte(sheet_of("floor", {0, 0, -1}, 900), kOne * 0.5)};
    const std::string what = all_light ? "all light" : "the page's rules";
    expect(seen(Stage(w), 1 << 14), kOne * 0.5, "a floor, " + what, 2e-3);
    if (all_light) {  // nor is one that isn't clear, past glass that bends the sky's light
      Body sheet = matte(sheet_of("lid", {0, 0, 9}, 90000), {});
      sheet.casts_shadows = false, sheet.double_sided = true;
      World with = even(kOne);
      with.all_light = true, with.camera = w.camera;
      with.bodies = {clear_of(box_of("glass", {-900, -900, 0}, {900, 900, 1}), 1.5), w.bodies[1]};
      const Vec bare = seen(Stage(with), 1 << 15).radiance;
      with.bodies.push_back(sheet);
      EXPECT_GT(bare.x, 0.2);
      expect(seen(Stage(with), 1 << 15), bare, "a sheet that casts nothing above glass", 6e-3);
    }
    w.bodies[1].metalness = 1, w.bodies[1].color = kOne, w.bodies[1].roughness = 0.1;
    EXPECT_LT(seen(Stage(w), 1 << 14).radiance.x, 1e-3) << what;
    // And a lamp's bulb is nothing to its light.
    w = even({});
    w.all_light = all_light, w.thrown.many = 1 << 16, w.camera = looking(unit({0.6, 0, 0.8}), 0.5, 1, {1.2, 0.3, -1.5});
    Lamp lamp;
    lamp.kind = Lamp::Kind::Ball, lamp.name = "lamp", lamp.lumens = 50;
    w.lamps = {lamp}, w.bodies = {matte(sheet_of("floor", {0, 0, -1.5}, 4), kOne * 0.5)};
    const Vec bare = seen(Stage(w), 1 << 12).radiance;
    w.bodies.push_back(clear_of(ball_of("bulb", {}, 0.5, 64), 1.5, 0.2, {0.5, 0.5, 0.5})), w.lamps[0].stands_in = {1};
    expect(seen(Stage(w), 1 << 12), bare, "about a lamp in its bulb, " + what, all_light ? 0.05 * bare.x : 1e-9, 0.02);  // which mirrors some of the floor's own light back
  }
}

TEST(ExactClear, WhatBendsNothingIsNotThere) {
  // One of the index about it, solid or dull, leaves a floor and a mirror as they are.
  World w = even(kOne);
  w.sky.overhead = {3, 2, 1}, w.camera = looking(unit({0.6, 0, 0.8}), 0.02, 0.05, {0, 0, -1});
  Lamp sun;
  sun.name = "sun", sun.lux = 2, sun.across = 0.2, sun.to = unit({-0.6, 0, 0.8});
  w.lamps = {sun};
  for (const bool polished : {false, true}) {
    Body ground = matte(sheet_of("floor", {0, 0, -1}, 40), kOne * 0.5);
    if (polished) ground.metalness = 1, ground.roughness = 0.2, ground.specular = 1;
    w.bodies = {ground};
    const Mean bare = seen(Stage(w), 1 << 15);
    for (const bool thin : {false, true}) {
      w.bodies = {thin ? clear_of(sheet_of("sheet", {0, 0, 0}, 40), 1, 0.5, kOne, 0, true) : clear_of(box_of("solid", {-40, -40, 0}, {40, 40, 0.1}), 1, 0.5), ground};
      const Mean m = seen(Stage(w), 1 << 15);
      EXPECT_NEAR(m.radiance.x, bare.radiance.x, 4 * std::hypot(m.error.x, bare.error.x) + 1e-6) << (thin ? "a sheet over " : "a solid over ") << (polished ? "a mirror" : "a floor");
      EXPECT_GT(bare.radiance.x, 0.1);
    }
  }
  // And one that is dyed dyes what is mirrored through it, however that is asked for.
  w = even(kOne);
  w.camera = looking(unit({0.6, 0, 0.8}), 0.02, 0.05, {0, 0, -1});
  Body mirror = sheet_of("mirror", {0, 0, -1}, 40);
  mirror.color = kOne, mirror.metalness = 1, mirror.roughness = 0.05;
  w.bodies = {clear_of(box_of("solid", {-40, -40, 0}, {40, 40, 0.1}), 1, 0, kOne * 0.5, 0.1), mirror};
  for (const int steps : {0, 1}) {
    w.steps = steps;
    expect(seen(Stage(w), 1 << 14), kOne * std::pow(0.5, 1 / 0.8), "a mirror under what is dyed, " + std::to_string(steps) + " steps", 5e-3);
  }
}

TEST(ExactClear, AGlowThatLightsNothing) {
  // Brushed metal has none of a glow that is said to light nothing, through a sheet as without one.
  World w = even({});
  w.steps = 1, w.camera = looking(unit({0.3, 0, 1}), 0.02, 0.05, {0, 0, -1});
  Body metal = sheet_of("metal", {0, 0, -1}, 40), glow = matte(sheet_of("glow", {0, 0, 1}, 40), {});
  metal.color = kOne, metal.metalness = 1, metal.roughness = 0.5, glow.emission = kOne * 2, glow.lights_others = 0;
  w.bodies = {metal, glow, clear_of(sheet_of("sheet", {0, 0, 0}, 40), 1.5, 0, kOne, 0, true)};
  EXPECT_NEAR(seen(Stage(w), 1 << 12).radiance.x, 0, 1e-9);
}

TEST(ExactClear, ALeaningNormalTakesLightWhole) {
  // Thrown light on a floor whose shading normal faces the lamp and whose triangles hardly do.
  World w = even({});
  Lamp sun;
  sun.name = "sun", sun.lux = kPi, sun.across = 0.009, sun.to = unit({1, 0, 0.03});
  w.lamps = {sun}, w.thrown.many = 1 << 22, w.thrown.radius = 0.1;
  Body ground = matte(sheet_of("floor", {0, 0, -1}, 40), kOne * 0.5);
  auto leant = std::make_shared<Shape>(*ground.shape);
  leant->normals.assign(4, unit({0.6, 0, 0.8})), ground.shape = leant;
  // An upright pane, which the light meets nearly straight on.
  w.bodies = {clear_of(box_of("pane", {1, -2, -1.5}, {1.1, 2, 1}), 1.5), ground}, w.camera = looking(unit({-0.2, 0, 1}), 0.2, 0.3, {0, 0, -1});
  const double f = fresnel(sun.to.x, 1.5);
  expect(seen(Stage(w, 8), 1 << 14), kOne * (0.5 * dot(sun.to, unit({0.6, 0, 0.8})) * (1 - f) / (1 + f)), "a leaning normal", 0.02 * 0.3, 0.05);
}

TEST(ExactClear, WhatIsNotDrawn) {
  World w = even(kOne);
  Body open = box_of("open", {-1, -1, -1}, {1, 1, 1});
  auto less = std::make_shared<Shape>(*open.shape);
  less->triangles.pop_back(), open.shape = less;
  w.bodies = {clear_of(open, 1.5)};
  EXPECT_THROW((Stage(w)), std::runtime_error);
  w.bodies[0].clear->thin = true;
  EXPECT_NO_THROW((Stage(w)));
  auto dyed = std::make_shared<Shape>(*open.shape);
  dyed->colors.assign(dyed->points.size(), kOne), w.bodies[0].shape = dyed;
  EXPECT_THROW((Stage(w)), std::runtime_error);
}

}  // namespace
