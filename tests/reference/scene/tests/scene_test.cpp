// The exact renderer against closed forms and against integrals written out here, whose reflection model shares no code
// with it; and whether the error it states is the error it has.
#include <gtest/gtest.h>

#include <functional>
#include <random>
#include <set>

#include "frame.h"
#include "world.h"

namespace palladion::reference::scene {
namespace {

constexpr int kThreads = 8;

/// What a surface sends towards `v` of the light `in(l)` from every side of its normal +z, by the light definition,
/// summed over a grid of directions. Written from the page alone.
struct Paper {
  Vec color;
  double metalness, roughness;
  int rings = 1200, sectors = 1200;

  double lobe(const Vec& v, const Vec& l) const {  // D V n·l
    const double a = std::max(roughness * roughness, 0.002), a2 = a * a;
    const Vec h = unit(v + l);
    const double t = h.z * h.z * (a2 - 1) + 1, d = a2 / (kPi * t * t);
    const double lambda = l.z * std::sqrt(v.z * v.z * (1 - a2) + a2) + v.z * std::sqrt(l.z * l.z * (1 - a2) + a2);
    return d * 0.5 / lambda * l.z;
  }
  /// Calls f(l, solid angle) over the half sphere.
  template <class F>
  void around(F&& f) const {
    for (int i = 0; i < rings; ++i) {
      const double q = (i + 0.5) / rings * kPi / 2;
      const double solid = (std::cos(double(i) / rings * kPi / 2) - std::cos(double(i + 1) / rings * kPi / 2)) * 2 * kPi / sectors;
      for (int j = 0; j < sectors; ++j) {
        const double p = (j + 0.5) / sectors * 2 * kPi;
        f(Vec{std::sin(q) * std::cos(p), std::sin(q) * std::sin(p), std::cos(q)}, solid);
      }
    }
  }
  struct Answer {  // at one v: what f times n·l is
    Vec f0, matte, bounce;
  };
  Answer answer(const Vec& v) const {
    double w = 0, edge = 0;
    around([&](const Vec& l, double solid) {
      const double s = lobe(v, l) * solid;
      w += s, edge += s * std::pow(1 - dot(v, unit(v + l)), 5);
    });
    const Vec one{1, 1, 1}, f0 = one * (0.04 * (1 - metalness)) + color * metalness, e = f0 * (w - edge) + one * edge;
    const auto b = [&](double f) { return 1 + f * (1 / w - 1) * std::sqrt(w) / (1 - f * (1 - std::sqrt(w))); };
    return {f0, color * (1 - metalness) * (one - e), {b(f0.x), b(f0.y), b(f0.z)}};
  }
  Vec sent(const Answer& a, const Vec& v, const Vec& l) const {
    const Vec one{1, 1, 1};
    const Vec f = a.f0 + (one - a.f0) * std::pow(1 - dot(v, unit(v + l)), 5);
    return f * a.bounce * lobe(v, l) + a.matte * (l.z / kPi);
  }
  Vec under(const Vec& v, const std::function<Vec(const Vec&)>& in) const {
    const Answer a = answer(v);
    Vec out;
    around([&](const Vec& l, double solid) { out += sent(a, v, l) * in(l) * solid; });
    return out;
  }
};

Body quad(const std::string& name, const Vec& middle, const Vec& right, const Vec& up) {
  Body b{.name = name, .double_sided = true};
  b.points = {middle - right - up, middle + right - up, middle + right + up, middle - right + up};
  b.triangles = {{0, 1, 2}, {0, 2, 3}};
  return b;
}
Body floor_of(const Paper& p) {
  Body b = quad("floor", {}, {50, 0, 0}, {0, 50, 0});
  b.color = p.color, b.metalness = p.metalness, b.roughness = p.roughness;
  return b;
}
/// Looks at the origin along -v from near by, orthographic, and sees `size` metres.
Camera looking(const Vec& v, double size) {
  Camera c;
  const Frame f(v);
  c.place = {f.x, f.y, f.z, v * 0.05};
  c.perspective = false, c.height = size;
  c.ev100 = std::log2(1 / 1.2);  // exposure 1
  return c;
}

/// Every pixel of `world` sees one point of one surface, whose light is `expected`: so the pixels are repeats, their mean
/// tells a bias far under the error of each, and their spread tells whether the error stated is the error there is.
void expect_everywhere(World world, const Vec& expected, const std::string& what, double slack = 0.004) {
  world.look = "none";
  const Stage stage(std::move(world), kThreads);
  const Picture p = draw(stage, Look("none", ""), {.width = 24, .height = 24, .threads = kThreads});
  const Vec want = code(expected);
  for (int k = 0; k < 3; ++k) {
    ASSERT_LT(want[k], 250) << what << ": too bright to tell";
    double mean = 0, squares = 0, stated = 0;
    const std::size_t n = p.samples.size();
    for (std::size_t i = 0; i < n; ++i) {
      const double off = double(p.value[i * 3 + std::size_t(k)]) * 255 - want[k], e = std::max(double(p.error[i * 3 + std::size_t(k)]), 1e-5);
      EXPECT_LT(e, 1) << what;
      mean += off / double(n), stated += e * e / double(n);
      squares += off * off / double(n);
    }
    const double error = std::sqrt(stated), allowed = slack + 5 * error / std::sqrt(double(n));
    EXPECT_LT(std::fabs(mean), allowed) << what << ", channel " << k << ": wants " << want[k] << ", off by " << mean << ", states " << error;
    // Stated against actual, where rounding is no part of either: within a quarter.
    if (error > 0.01) {
      const double ratio = std::sqrt(std::max(0.0, squares - mean * mean)) / error;
      EXPECT_GT(ratio, 0.8) << what << ": states more error than there is";
      EXPECT_LT(ratio, 1.25) << what << ": states less error than there is";
    }
  }
}

Vec slanted(double degrees, double turn = 0.3) {
  const double q = degrees * kPi / 180;
  return {std::sin(q) * std::cos(turn), std::sin(q) * std::sin(turn), std::cos(q)};
}
const Paper kGloss{{0.8, 0.5, 0.2}, 0.0, 0.45}, kMetal{{0.9, 0.6, 0.3}, 1.0, 0.4}, kMixed{{0.6, 0.6, 0.7}, 0.5, 0.7};

TEST(ExactScene, TheTreeMeetsWhatEveryTriangleMeets) {
  std::mt19937_64 r(5);
  std::uniform_real_distribution<double> u(-1, 1);
  const auto any = [&] { return Vec{u(r), u(r), u(r)}; };
  std::vector<Triangle> t;
  for (std::uint32_t i = 0; i < 3000; ++i) {
    const Vec a = any() * 4, size = any() * 0.4;
    t.push_back({a, a + any() * size, a + any() * size, 0, i});
  }
  for (std::uint32_t i = 3000; i < 3050; ++i) t.push_back({{1, 1, 1}, {2, 1, 1}, {1, 2, 1}, 0, i});  // all at one place
  const Tree tree(t);
  std::vector<std::vector<Triangle>> alone;
  for (const Triangle& x : t) alone.push_back({x});
  std::vector<Tree> ones;
  for (auto& x : alone) ones.emplace_back(std::move(x));
  for (int i = 0; i < 400; ++i) {
    Ray ray{any() * 5, any()};
    if (i % 4 == 0) ray.along = i % 8 ? Vec{0, 0, -1} : Vec{1, 0, 0};
    std::set<std::uint32_t> a, b;
    tree.walk(ray, 1e300, [&](const Meeting& m, double&) { a.insert(m.triangle->index); });
    for (const Tree& x : ones) x.walk(ray, 1e300, [&](const Meeting& m, double&) { b.insert(m.triangle->index); });
    ASSERT_EQ(a, b);
  }
}

TEST(ExactScene, NothingPassesBetweenTrianglesThatShareAnEdge) {
  // A bumpy sheet, looked at exactly along its edges and corners from many places.
  std::vector<Vec> p;
  std::mt19937_64 r(7);
  std::uniform_real_distribution<double> u(0, 1);
  constexpr int n = 24;
  for (int y = 0; y <= n; ++y)
    for (int x = 0; x <= n; ++x) p.push_back({double(x) / n, double(y) / n, 0.1 * u(r)});
  std::vector<Triangle> t;
  const auto at = [&](int x, int y) { return p[std::size_t(y * (n + 1) + x)]; };
  for (int y = 0; y < n; ++y)
    for (int x = 0; x < n; ++x) t.push_back({at(x, y), at(x + 1, y), at(x + 1, y + 1), 0, 0}), t.push_back({at(x, y), at(x + 1, y + 1), at(x, y + 1), 0, 0});
  const Tree tree(t);
  for (int i = 0; i < 20000; ++i) {
    const int x = 1 + int(u(r) * (n - 2)), y = 1 + int(u(r) * (n - 2));
    const double s = i % 3 ? u(r) : 0;
    const Vec aim = at(x, y) * (1 - s) + at(x + 1, y + i % 2) * s, from = aim + Vec{u(r) * 0.4 - 0.2, u(r) * 0.4 - 0.2, 2};  // steeper than the bumps
    int met = 0;
    tree.walk({from, aim - from}, 1e300, [&](const Meeting&, double&) { ++met; });
    ASSERT_GT(met, 0);
  }
}

TEST(ExactScene, PointsFillTheSquareEvenly) {
  // Of 2^k points of any two dimensions of a pair, each strip of an axis holds its share.
  for (std::uint32_t k = 0; k < 20; ++k) {
    std::vector<int> a(256), b(256);
    for (std::uint32_t i = 0; i < 256; ++i) {
      const Pair p = Point(mix(k), i).pair(k);
      ++a[std::size_t(p.a * 256)], ++b[std::size_t(p.b * 256)];
    }
    for (int i = 0; i < 256; ++i) ASSERT_EQ(a[std::size_t(i)] * b[std::size_t(i)], 1) << k;
  }
}

TEST(ExactScene, WhatTheLobeSendsBack) {
  for (const double r : {0.0, 0.15, 0.32, 0.6, 1.0}) {
    const Lobe lobe(r);
    for (const double nv : {1e-4, 0.003, 0.02, 0.11, 0.37, 0.72, 1.0}) {
      const auto table = lobe.sent(nv), fine = lobe.integrate(nv, 1500, 3000);
      EXPECT_NEAR(table.all, fine.all, 5e-5) << r << " at " << nv;
      EXPECT_NEAR(table.edge, fine.edge, 5e-5) << r << " at " << nv;
    }
  }
}

TEST(ExactScene, AWhiteMetalUnderAnEvenSkyIsTheSky) {
  // F = 1 and B = 1 / W: all that arrives leaves, at every roughness and slant.
  for (const double r : {0.0, 0.2, 0.5, 1.0})
    for (const double q : {0.0, 60.0, 88.0}) {
      World w;
      w.bodies = {floor_of({{1, 1, 1}, 1, r})};
      w.sky = {{0.5, 0.5, 0.5}, {0.5, 0.5, 0.5}, {0.5, 0.5, 0.5}};
      w.camera = looking(slanted(q), 1e-6);
      expect_everywhere(w, {0.5, 0.5, 0.5}, "roughness " + std::to_string(r) + ", " + std::to_string(q) + " degrees");
    }
}

TEST(ExactScene, AWhitePaintUnderAnEvenSky) {
  // E B + 1 − E: the matte part gets what the first bounce leaves.
  for (const double q : {10.0, 70.0}) {
    const Paper p{{1, 1, 1}, 0, 0.5};
    World w;
    w.bodies = {floor_of(p)};
    w.sky = {{0.4, 0.4, 0.4}, {0.4, 0.4, 0.4}, {0.4, 0.4, 0.4}};
    w.camera = looking(slanted(q), 1e-6);
    const auto a = p.answer(slanted(q));
    const double e = 1 - a.matte.x;
    expect_everywhere(w, Vec{1, 1, 1} * (0.4 * (e * a.bounce.x + 1 - e)), std::to_string(q) + " degrees");
  }
}

TEST(ExactScene, ATiltedPlaneUnderTheSky) {
  const Sky sky{{0.2, 0.4, 0.8}, {0.7, 0.6, 0.5}, {0.1, 0.08, 0.05}};
  for (const Paper& p : {kGloss, kMetal, kMixed}) {
    const Vec n = slanted(50, 1.0);
    const Frame f(n);
    const Vec v = unit(Vec{0.3, -0.5, 0.6});
    World w;
    Body plane = quad("plane", {}, f.x * 50, f.y * 50);
    plane.color = p.color, plane.metalness = p.metalness, plane.roughness = p.roughness;
    w.bodies = {plane};
    w.sky = sky;
    w.camera = looking(f.out(v), 1e-6);
    expect_everywhere(w, p.under(v, [&](const Vec& l) { return sky.from(f.out(l)); }), "metalness " + std::to_string(p.metalness), 0.02);
  }
}

TEST(ExactScene, ASunWithAWidth) {
  for (const double across : {0.0, 0.0093, 0.4})
    for (const Paper& p : {kGloss, kMetal, Paper{{0.7, 0.7, 0.7}, 1, 0.12}}) {
      const Vec to = slanted(35, kPi + 0.3), v = slanted(38);
      World w;
      w.bodies = {floor_of(p)};
      w.lamps = {{.color = {1, 0.9, 0.7}, .to = to, .lux = p.roughness < 0.2 ? 0.001 : p.metalness > 0 ? 0.05 : 0.8, .across = across}};
      w.camera = looking(v, 1e-6);
      // The mean over the disc, by rings of it.
      Paper fine = p;
      if (p.roughness < 0.2) fine.rings = 6000;
      const auto a = fine.answer(v);
      const Frame disc(to);
      Vec want;
      double total = 0;
      for (int i = 0; i < 400; ++i)
        for (int j = 0; j < 400; ++j) {
          const double q = (i + 0.5) / 400 * across / 2, t = (j + 0.5) / 400 * 2 * kPi, weight = across > 0 ? std::sin(q) : 1;
          const Vec l = disc.out({std::sin(q) * std::cos(t), std::sin(q) * std::sin(t), std::cos(q)});
          want += p.sent(a, v, l) * weight, total += weight * std::cos(q);
        }
      expect_everywhere(w, want * (w.lamps[0].lux / total) * w.lamps[0].color, "across " + std::to_string(across), 0.02);
    }
}

TEST(ExactScene, APanelOverAFloor) {
  for (const double height : {0.05, 0.7, 40.0})
    for (const Paper& p : {kGloss, kMetal, Paper{{0.7, 0.7, 0.7}, 1, 0.15}}) {
      const Vec v = slanted(40), middle = Vec{-0.6 * height, -0.1, height};
      Lamp l{.kind = Lamp::Kind::Panel, .color = {1, 0.8, 0.6}};
      l.middle = middle, l.right = {1.4, 0, 0}, l.up = {0, 0.9, 0}, l.way = {0, 0, -1};
      const double area = 1.4 * 0.9;
      l.lumens = kPi * area * (height > 10 ? 300 : 0.25);
      World w;
      w.bodies = {floor_of(p)};
      w.lamps = {l};
      w.camera = looking(v, 1e-6);
      Paper fine = p;
      if (p.roughness < 0.2) fine.rings = 6000;
      const auto a = fine.answer(v);
      Vec want;
      constexpr int n = 1500;
      for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j) {
          const Vec q = middle + l.right * ((i + 0.5) / n - 0.5) + l.up * ((j + 0.5) / n - 0.5);
          const double r2 = dot(q, q);
          const Vec d = q / std::sqrt(r2);
          want += p.sent(a, v, d) * (d.z / r2 * area / n / n);
        }
      expect_everywhere(w, want * (l.lumens / (kPi * area)) * l.color, "height " + std::to_string(height), 0.02);
    }
}

TEST(ExactScene, AHalfPlanesPenumbra) {
  // A sheet that ends over the spot at height 1 hides the part of the disc on its side; the edge moves across the disc.
  const double across = 0.2, lux = 2;
  const Paper p{{0.8, 0.8, 0.8}, 0, 0.8};
  const Vec v = slanted(20);
  const auto a = p.answer(v);
  for (const double edge : {-0.08, -0.03, 0.0, 0.05, 0.12}) {
    World w;
    Body sheet = quad("sheet", {edge + 50, 0, 1}, {50, 0, 0}, {0, 50, 0});
    w.bodies = {floor_of(p), sheet};
    w.lamps = {{.to = {0, 0, 1}, .lux = lux, .across = across}};
    w.camera = looking(v, 1e-6);
    Vec want;
    double total = 0;
    for (int i = 0; i < 1500; ++i)
      for (int j = 0; j < 3000; ++j) {
        const double q = (i + 0.5) / 1500 * across / 2, t = (j + 0.5) / 3000 * 2 * kPi;
        const Vec l{std::sin(q) * std::cos(t), std::sin(q) * std::sin(t), std::cos(q)};
        total += std::sin(q) * std::cos(q);
        if (l.x / l.z < edge) want += p.sent(a, v, l) * std::sin(q);
      }
    expect_everywhere(w, want * (lux / total), "edge at " + std::to_string(edge), 0.05);
  }
}

TEST(ExactScene, TheFillBesideAWall) {
  // A wall 0.5 m off gives back s / 2R of what it takes, up to the reach; and it bars the sky.
  const Paper p{{0.7, 0.6, 0.5}, 0, 0.6};
  const Vec v = slanted(30, 2.5);
  World w;
  w.bodies = {floor_of(p), quad("wall", {0.5, 0, 0}, {0, 1e5, 0}, {0, 0, 1e5})};
  w.fill = {.radiance = {0.5, 0.5, 0.6}, .reach = 1.2};
  w.sky = {{0.1, 0.2, 0.3}, {0.1, 0.2, 0.3}, {}};
  w.camera = looking(v, 1e-6);
  const Vec want = p.under(v, [&](const Vec& l) {
    const double s = l.x > 0 ? 0.5 / l.x : 1e300;
    return (s < 1e299 ? Vec{} : Vec{0.1, 0.2, 0.3}) + w.fill.radiance * (s < 1.2 ? s / 2.4 : 1);
  });
  expect_everywhere(w, want, "beside a wall", 0.05);
}

TEST(ExactScene, ALitSphere) {
  // 98,000 triangles with the sphere's normals, matte but for the first bounce, against the sum over each pixel's points.
  const Paper p{{0.8, 0.8, 0.8}, 0, 1};
  Body ball{.name = "ball", .color = p.color, .roughness = 1};
  constexpr std::uint32_t rings = 160, sides = 320;
  for (std::uint32_t i = 0; i <= rings; ++i)
    for (std::uint32_t j = 0; j <= sides; ++j) {
      const double q = double(i) / rings * kPi, t = double(j) / sides * 2 * kPi;
      ball.points.push_back({std::sin(q) * std::cos(t), std::sin(q) * std::sin(t), std::cos(q)});
    }
  ball.normals = ball.points;
  for (std::uint32_t i = 0; i < rings; ++i)
    for (std::uint32_t j = 0; j < sides; ++j) {
      const std::uint32_t a = i * (sides + 1) + j, b = a + sides + 1;
      ball.triangles.push_back({a, b, b + 1}), ball.triangles.push_back({a, b + 1, a + 1});
    }
  World w;
  w.bodies = {ball};
  w.look = "none";
  const Vec to = unit(Vec{0.5, 0.3, 0.8});
  w.lamps = {{.to = to, .lux = 3}};
  w.camera = {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 3}}, .perspective = false, .height = 1.6, .ev100 = std::log2(1 / 1.2)};
  const Stage stage(w, kThreads);
  const Picture got = draw(stage, Look("none", ""), {.width = 12, .height = 12, .threads = kThreads});
  Paper coarse = p;
  coarse.rings = 300, coarse.sectors = 300;
  for (int y = 0; y < 12; ++y)
    for (int x = 0; x < 12; ++x) {
      double want = 0;
      for (int k = 0; k < 16; ++k) {
        const double px = ((x + (k % 4 + 0.5) / 4) / 12 * 2 - 1) * 0.8, py = (1 - 2 * (y + (k / 4 + 0.5) / 4) / 12) * 0.8;
        const double r2 = px * px + py * py;
        if (r2 >= 0.97) {
          want = -1;  // the outline: its closed form is not a sum over 16 points
          break;
        }
        const Vec n{px, py, std::sqrt(1 - r2)};
        const Frame f(n);
        const Vec v = f.in({0, 0, 1}), l = f.in(to);
        if (l.z > 0) want += coarse.sent(coarse.answer(v), v, l).x * 3 / 16;
      }
      const std::size_t i = std::size_t(y * 12 + x) * 3;
      if (want > 0.01) EXPECT_NEAR(got.value[i] * 255, code(want), 5 * got.error[i] + 0.25) << x << ", " << y;
    }
}

}  // namespace
}  // namespace palladion::reference::scene
