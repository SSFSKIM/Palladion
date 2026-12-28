// The exact renderer against closed forms and against integrals written out here, whose reflection model shares no code
// with it; and whether the error it states is the error it has.
#include <gtest/gtest.h>

#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <optional>
#include <random>
#include <set>

#include "effects.h"
#include "frame.h"
#include "sparing.h"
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
  double white = 1;  // times the white gloss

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
    double f90 = 1;
  };
  Answer answer(const Vec& v) const {
    double w = 0, edge = 0;
    around([&](const Vec& l, double solid) {
      const double s = lobe(v, l) * solid;
      w += s, edge += s * std::pow(1 - dot(v, unit(v + l)), 5);
    });
    const double f90 = std::min(white, 1.0) * (1 - metalness) + metalness;
    const Vec one{1, 1, 1}, f0 = one * (std::min(0.04 * white, 1.0) * (1 - metalness)) + color * metalness, e = f0 * (w - edge) + one * (f90 * edge);
    const auto b = [&](double f) { return 1 + f * (1 / w - 1) * std::sqrt(w) / (1 - f * (1 - std::sqrt(w))); };
    return {f0, color * (1 - metalness) * (one - e), {b(f0.x), b(f0.y), b(f0.z)}, f90};
  }
  Vec sent(const Answer& a, const Vec& v, const Vec& l) const {
    const Vec one{1, 1, 1};
    const Vec f = a.f0 + (one * a.f90 - a.f0) * std::pow(1 - dot(v, unit(v + l)), 5);
    return f * a.bounce * lobe(v, l) + a.matte * (l.z / kPi);
  }
  Vec under(const Vec& v, const std::function<Vec(const Vec&)>& in) const {
    const Answer a = answer(v);
    Vec out;
    around([&](const Vec& l, double solid) { out += sent(a, v, l) * in(l) * solid; });
    return out;
  }
};

/// What a surface sends towards v of a stated fill of which `gives` arrives along a direction. What is matte gets more of it than
/// arrives: what stands near has its colour too, and sends light on.
Vec of_fill(const Paper& p, const Vec& v, const Vec& fill, const std::function<double(const Vec&)>& gives) {
  double open = 0;
  p.around([&](const Vec& l, double solid) { open += gives(l) * l.z / kPi * solid; });
  const auto more = [&](double c) { return open / (1 - 0.9 * c * (1 - open)) - open; };
  const double m = 1 - p.metalness;
  return p.under(v, [&](const Vec& l) { return fill * gives(l); }) + p.answer(v).matte * fill * Vec{more(p.color.x * m), more(p.color.y * m), more(p.color.z * m)};
}

Body quad(const std::string& name, const Vec& middle, const Vec& right, const Vec& up) {
  auto s = std::make_shared<Shape>();
  s->points = {middle - right - up, middle + right - up, middle + right + up, middle - right + up};
  s->triangles = {{0, 1, 2}, {0, 2, 3}};
  return {.name = name, .shape = s, .double_sided = true};
}
Body floor_of(const Paper& p) {
  Body b = quad("floor", {}, {50, 0, 0}, {0, 50, 0});
  b.color = p.color, b.metalness = p.metalness, b.roughness = p.roughness, b.specular = p.white;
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
void expect_everywhere(World world, const Vec& expected, const std::string& what, double slack = 0.01) {
  world.look = "none";
  const Stage stage(std::move(world), kThreads);
  const Picture p = draw(stage, Look("none", ""), {.width = 24, .height = 24, .threads = kThreads});
  const Vec want = code(expected);
  // By the look of the pixel's mean light, whose error is chance alone, and by that of each place's, which also states what
  // the look may do to noisy means.
  for (const bool by_pixel : {true, false}) for (int k = 0; k < 3; ++k) {
    const std::vector<float>&values = by_pixel ? p.by_pixel : p.value, &errors = by_pixel ? p.by_pixel_error : p.error;
    ASSERT_LT(want[k], 250) << what << ": too bright to tell";
    double mean = 0, squares = 0, stated = 0;
    const std::size_t n = p.samples.size();
    for (std::size_t i = 0; i < n; ++i) {
      const double off = double(values[i * 3 + std::size_t(k)]) * 255 - want[k], e = std::max(double(errors[i * 3 + std::size_t(k)]), 1e-5);
      EXPECT_LT(e, 1) << what;
      mean += off / double(n), stated += e * e / double(n);
      squares += off * off / (e * e) / double(n);
    }
    const double error = std::sqrt(stated), allowed = slack + 5 * error / std::sqrt(double(n));
    EXPECT_LT(std::fabs(mean), allowed) << what << ", channel " << k << ": wants " << want[k] << ", off by " << mean << ", states " << error;
    // Stated against actual, each pixel by its own, where rounding is no part of either. Sixteen batches tell an error no closer.
    if (error > 0.01) {
      const double ratio = std::sqrt(squares);
      if (by_pixel) EXPECT_GT(ratio, 0.8) << what << ": states more error than there is";
      EXPECT_LT(ratio, 1.35) << what << ": states less error than there is";
    }
  }
}

Vec slanted(double degrees, double turn = 0.3) {
  const double q = degrees * kPi / 180;
  return {std::sin(q) * std::cos(turn), std::sin(q) * std::sin(turn), std::cos(q)};
}
const Paper kGloss{{0.8, 0.5, 0.2}, 0.0, 0.45}, kMetal{{0.9, 0.6, 0.3}, 1.0, 0.4}, kMixed{{0.6, 0.6, 0.7}, 0.5, 0.7};

/// What of the fill an opaque thing `t` metres off leaves, of a reach of 1.2: the light page of the 54th.
double left_of_fill(double t) { return t < 0.84 ? t / 2.4 : std::min(1.0, 0.35 + 0.65 * (t - 0.84) / (1.2 * (16 / 13.0 - 0.7))); }

// The page for the 53rd, one place alone, by numbers that C9 worked out by hand.
TEST(ExactScene, WhatAnEvenSurfaceGetsOfWhatIsSentOn) {
  Fill fill;
  fill.rule = Fill::Rule::Second;
  const auto gets = [&](double slope, double open) {
    Fill::Sent sent{};
    for (auto& c : sent) c = {0.5, 0, 0, slope, 0.3};
    return fill.even(&sent, open, Vec{0, 0, 0.6}, Vec{0, 0, 1}, Vec{0.6, 0.6, 0.6}).x;
  };
  EXPECT_NEAR(gets(0.1, 0.5), 0.48767, 1e-5);
  EXPECT_NEAR(gets(0.1, 0.2), 0.20563, 1e-5);
  EXPECT_EQ(gets(-0.5, 0.5), 0);
  fill.rule = Fill::Rule::First;
  EXPECT_NEAR(gets(0.1, 0.5), 0.48767, 1e-5);
}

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

TEST(ExactScene, NoTwoPairsOfAPointAgree) {
  // Of a run of points at one place, those of a part of one pair's square are not those of a part of another's: over many
  // runs a sixteenth of them lies in a quarter of both.
  for (std::uint32_t a = 0; a < 9; ++a)
    for (std::uint32_t b = a + 1; b < 9; ++b) {
      constexpr std::uint32_t runs = 4000, each = 16;
      double both = 0, squares = 0;
      for (std::uint32_t r = 0; r < runs; ++r) {
        int in = 0;
        for (std::uint32_t i = 0; i < each; ++i) {
          const Point p(mix(r / 8), r % 8 * each + i);
          const Pair u = p.pair(a), v = p.pair(b);
          in += u.a < 0.5 && u.b < 0.5 && v.a < 0.5 && v.b < 0.5;
        }
        both += in, squares += in * in;
      }
      const double mean = both / runs, spread = squares / runs - mean * mean;
      ASSERT_NEAR(mean, 1, 5 * std::sqrt(spread / runs) + 1e-9) << a << ", " << b;
      ASSERT_GT(spread, 0.2) << a << ", " << b;  // two that go together always have the same number there
      ASSERT_LT(spread, 1.5) << a << ", " << b;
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

/// Calls f(l, solid angle) over all directions in which `lamp`, a ball, is seen from `at`, each with the ball's light.
template <class F>
void over_ball(const Lamp& lamp, const Vec& at, F&& f, int n = 1500) {
  const Vec to = lamp.middle - at;
  const double d = length(to), least = d > lamp.radius ? std::sqrt(1 - std::pow(lamp.radius / d, 2)) : 0;
  const Frame about(to / d);
  for (int i = 0; i < n; ++i) {
    const double c = least + (1 - least) * (i + 0.5) / n, s = std::sqrt(1 - c * c);
    for (int j = 0; j < n; ++j) {
      const double turn = 2 * kPi * (j + 0.5) / n;
      f(about.out({s * std::cos(turn), s * std::sin(turn), c}), (1 - least) * 2 * kPi / n / n);
    }
  }
}
double sent_by(const Lamp& ball) { return ball.lumens / std::pow(2 * kPi * ball.radius, 2); }

TEST(ExactScene, ABallThatShines) {
  // What falls on a matte floor of 1000 lumens: C5's numbers, and the same by a sum over the ball's directions.
  struct Case {
    double height, radius, x, lux, angle = 2 * kPi, softness = 0;
  };
  for (const Case& c : {Case{2, 0.1, 0, 1000 / (16 * kPi)}, Case{2, 0.1, 1.5, 1000 / (4 * kPi * 6.25) * 0.8}, Case{2, 0, 1.5, 1000 / (4 * kPi * 6.25) * 0.8},
                        Case{0, 0.5, 1, 9.17830}, Case{0.1, 0.5, 0.8, 26.8393}, Case{0.2, 0.5, 0.1, 301.507}, Case{2, 0.1, 0.9, 8.44131, kPi / 3, 0.4},
                        Case{2, 0.1, 1.1, 0.530588, kPi / 3, 0.4}, Case{2, 0.1, 1.1, 1000 / (4 * kPi * 5.21) * 2 / std::sqrt(5.21), kPi / 3, 0},
                        Case{2, 0.1, 1.2, 0, kPi / 3, 0}, Case{2, 0.1, 0.3, 0, 0, 0.5}}) {
    const std::string what = "a ball at " + std::to_string(c.height) + " seen from " + std::to_string(c.x) + ", radius " + std::to_string(c.radius);
    Lamp l{.kind = Lamp::Kind::Ball, .color = {1, 0.8, 0.6}, .middle = {-c.x, 0, c.height}, .way = {0, 0, -1}, .lumens = 1000};
    l.radius = c.radius, l.angle = c.angle, l.softness = c.softness;
    if (c.radius > 0) {
      double lux = 0;
      over_ball(l, {}, [&](const Vec& d, double solid) { lux += std::max(d.z, 0.0) * solid; });
      EXPECT_NEAR(lux * sent_by(l) * l.cone({}), c.lux, 2e-5 * c.lux + 1e-9) << what;
    }
    const double dimmer = 1 / std::max(c.lux, 1.0);
    l.lumens *= dimmer;
    World w;
    w.surfaces = Surfaces::Matte;
    w.bodies = {floor_of({{1, 1, 1}, 0, 1})};
    w.lamps = {l}, w.camera = looking(slanted(40), 1e-6);
    expect_everywhere(w, l.color * (c.lux * dimmer / kPi), what, 0.02);
  }
}

TEST(ExactScene, ABallOnGlossAndMetal) {
  for (const double height : {0.05, 0.7, 40.0})
    for (const Paper& p : {kGloss, kMetal, Paper{{0.7, 0.7, 0.7}, 1, 0.15}}) {
      const Vec v = slanted(40);
      Lamp l{.kind = Lamp::Kind::Ball, .color = {1, 0.8, 0.6}, .middle = {-0.6 * height, -0.1, height}, .way = unit({0.3, 0, -1})};
      l.radius = 0.4, l.angle = 3, l.softness = 0.7, l.lumens = 4 * kPi * dot(l.middle, l.middle) * (height > 1 ? 0.6 : 0.3);
      World w;
      w.bodies = {floor_of(p)}, w.lamps = {l}, w.camera = looking(v, 1e-6);
      Paper fine = p;
      if (p.roughness < 0.2) fine.rings = 6000;
      const auto a = fine.answer(v);
      Vec want;
      over_ball(l, {}, [&](const Vec& d, double solid) { if (d.z > 0) want += p.sent(a, v, d) * solid; });
      expect_everywhere(w, want * (sent_by(l) * l.cone({})) * l.color, "a ball at height " + std::to_string(height), 0.02);
    }
}

TEST(ExactScene, WhatStandsBeforeABall) {
  // An opaque half plane at height 1, x > 0, and a ball at height 2: its half shadow, in C5's numbers. The same plane where the
  // lamp stands in it, or within the ball, hides nothing of it, and all of another lamp.
  for (const auto& [x, lux] : {std::pair{-0.1, 15.9248}, {-0.05, 13.0688}, {0.0, 1000 / (32 * kPi)}, {0.05, 6.80690}, {0.1, 3.89515}}) {
    Lamp l{.kind = Lamp::Kind::Ball, .middle = {-x, 0, 2}, .way = {0, 0, -1}, .lumens = 60};
    l.radius = 0.2;
    World w;
    w.surfaces = Surfaces::Matte;
    w.bodies = {floor_of({{1, 1, 1}, 0, 1}), quad("plane", {10 - x, 0, 1}, {10, 0, 0}, {0, 10, 0})};
    w.lamps = {l}, w.camera = looking(slanted(40, 3), 1e-6);
    const auto lit = [](double much) { return Vec{1, 1, 1} * (much * 0.06 / kPi); };
    double sum = 0;
    over_ball(l, {}, [&](const Vec& d, double solid) { if (d.x / d.z < -x) sum += d.z * solid; });
    EXPECT_NEAR(sum * sent_by(l) / 0.06, lux, 2e-3 * lux) << x;
    expect_everywhere(w, lit(lux), "a half shadow at " + std::to_string(x), 0.03);
    double whole = 0;
    over_ball(l, {}, [&](const Vec& d, double solid) { whole += d.z * solid; });
    w.lamps[0].stands_in = {1}, w.bodies[1].opacity = 0.7;
    expect_everywhere(w, lit(whole * sent_by(l) / 0.06), "in what it stands in", 0.03);
    w.lamps.push_back({.to = {0, 0, 1}, .lux = 0.7});
    const Vec sun = Vec{1, 1, 1} * (0.7 / kPi * (x < 0 ? 1 : x > 0 ? 0.3 : 0));
    if (x != 0) expect_everywhere(w, lit(whole * sent_by(l) / 0.06) + sun, "beside a sun", 0.03);
    w.lamps.pop_back(), w.lamps[0].stands_in.clear(), w.bodies[1].opacity = 1;
    w.bodies[1].place.at = {0, 0, 1};
    expect_everywhere(w, lit(whole * sent_by(l) / 0.06), "a plane within the ball", 0.05);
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
  w.fill = {.radiance = {0.5, 0.5, 0.6}, .reach = 1.2, .rule = Fill::Rule::Second};
  w.sky = {{0.1, 0.2, 0.3}, {0.1, 0.2, 0.3}, {}};
  w.camera = looking(v, 1e-6);
  const auto off = [](const Vec& l) { return l.x > 0 ? 0.5 / l.x : 1e300; };
  const Vec sky = p.under(v, [&](const Vec& l) { return off(l) < 1e299 ? Vec{} : Vec{0.1, 0.2, 0.3}; });
  expect_everywhere(w, sky + of_fill(p, v, w.fill.radiance, [&](const Vec& l) { return off(l) < 1.2 ? off(l) / 2.4 : 1; }), "beside a wall", 0.05);
  // And without a step at the reach: from .7 of it on evenly up to all, 1.23 of it away.
  w.fill.rule = Fill::Rule::Third;
  expect_everywhere(w, sky + of_fill(p, v, w.fill.radiance, [&](const Vec& l) { return std::clamp(0.35 + 0.65 * (off(l) / 1.2 - 0.7) / 0.5307688, std::min(off(l) / 2.4, 0.35), 1.0); }), "beside a wall, evenly", 0.05);
}

TEST(ExactScene, ALitSphere) {
  // 98,000 triangles with the sphere's normals, matte but for the first bounce, against the sum over each pixel's points.
  const Paper p{{0.8, 0.8, 0.8}, 0, 1};
  auto shape = std::make_shared<Shape>();
  Shape& ball = *shape;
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
  w.bodies = {{.name = "ball", .shape = shape, .color = p.color, .roughness = 1}};
  w.look = "none";
  const Vec to = unit(Vec{0.5, 0.3, 0.8});
  w.lamps = {{.to = to, .lux = 3}};
  w.camera = {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 3}}, .perspective = false, .height = 1.6, .ev100 = std::log2(1 / 1.2)};
  const Stage stage(w, kThreads);
  const Picture got = draw(stage, Look("none", ""), {.width = 12, .height = 12, .threads = kThreads});
  // What depends on the viewer's slant alone, once for each of 200 slants.
  Paper coarse = p;
  coarse.rings = 300, coarse.sectors = 300;
  std::vector<Paper::Answer> answers;
  for (int i = 0; i <= 200; ++i) answers.push_back(coarse.answer({std::sqrt(1 - std::pow(std::max(i, 1) / 200.0, 2)), 0, std::max(i, 1) / 200.0}));
  const auto sent = [&](const Vec& v, const Vec& l) {
    const int i = std::min(199, int(v.z * 200));
    const double t = v.z * 200 - i;
    return coarse.sent(answers[std::size_t(i)], v, l).x * (1 - t) + coarse.sent(answers[std::size_t(i + 1)], v, l).x * t;
  };
  constexpr int fine = 24;
  for (int y = 0; y < 12; ++y)
    for (int x = 0; x < 12; ++x) {
      double want = 0;
      for (int k = 0; k < fine * fine; ++k) {
        const double px = ((x + (k % fine + 0.5) / fine) / 12 * 2 - 1) * 0.8, py = (1 - 2 * (y + (k / fine + 0.5) / fine) / 12) * 0.8;
        const double r2 = px * px + py * py;
        if (r2 >= 0.97) {
          want = -1;  // the outline: its closed form is no such sum
          break;
        }
        const Vec n{px, py, std::sqrt(1 - r2)};
        const Frame f(n);
        const Vec v = f.in({0, 0, 1}), l = f.in(to);
        if (l.z > 0) want += sent(v, l) * 3 / (fine * fine);
      }
      const std::size_t i = std::size_t(y * 12 + x) * 3;
      if (want > 0.01) EXPECT_NEAR(got.value[i] * 255, code(want), 5 * got.error[i] + 0.1) << x << ", " << y;
    }
}

/// The code of the single point that a small picture of `w` shows.
Vec one_code(World w, const std::string& look = "none") {
  const Stage stage(std::move(w), 1);
  const Picture p = draw(stage, Look(look, ""), {.width = 1, .height = 1, .least = 16, .most = 256, .threads = 1});
  return Vec{p.value[0], p.value[1], p.value[2]} * 255;
}
void expect_code(const Vec& got, const Vec& linear, const std::string& what, double within = 0.001) {
  const Vec want = code(linear);
  for (int k = 0; k < 3; ++k) EXPECT_NEAR(got[k], want[k], within) << what << ", channel " << k;
}
Body pane(double z, const Vec& emission, double opacity) {
  Body b = quad("pane", {0, 0, z}, {50, 0, 0}, {0, 50, 0});
  b.color = {}, b.emission = emission, b.opacity = opacity;
  return b;
}

/// One paint on each side of x = 0.
struct Halves : Sheet {
  Paint left, right;
  Halves(Paint l, Paint r) : left(l), right(r) {}
  Paint at(double x, double) const override { return x < 0 ? left : right; }
};

TEST(ExactScene, AStackOfGlass) {
  // Lit by nothing but themselves, given in no order: S and W by hand, tone-mapped once, over a display-referred ground.
  World w;
  const Vec a{0.9, 0.2, 0.1}, b{0.1, 3, 0.2}, c{0.2, 0.4, 5};
  w.background = {0.2, 0.1, 0.4};
  w.bodies = {pane(0.01, a, 0.5), pane(0.03, b, 0.25), pane(0.02, c, 0.4)};
  w.camera = looking({0, 0, 1}, 1e-6);
  const Vec light = b * 0.25 + c * (0.75 * 0.4) + a * (0.75 * 0.6 * 0.5);
  const double weight = 1 - 0.75 * 0.6 * 0.5;
  expect_code(one_code(w, "vivid"), pbr_neutral(light / weight) * weight + w.background * (1 - weight), "three panes");
  // A sheet that shows its own colour stands among them, in O and not in S.
  Body sheet = pane(0.025, {}, 0.5);
  sheet.color = {0.3, 0.6, 0.9}, sheet.display_referred = true;
  w.bodies.push_back(sheet);
  const double scene = 0.25 + 0.75 * 0.5 * 0.4 + 0.75 * 0.5 * 0.6 * 0.5, left = 0.75 * 0.5 * 0.6 * 0.5;
  expect_code(one_code(w, "vivid"),
              pbr_neutral((b * 0.25 + c * (0.375 * 0.4) + a * (0.375 * 0.6 * 0.5)) / scene) * scene + sheet.color * 0.375 + w.background * left,
              "with a display-referred sheet");
  // Two opaque ones at one depth: the later is on top.
  w.bodies = {pane(0.01, a * 0.5, 1), pane(0.01, {0.1, 0.2, 0.3}, 1)};
  expect_code(one_code(w), {0.1, 0.2, 0.3}, "at one depth");
  // A hair apart they touch, and the later is on top whichever is nearer; 2^-18 of the depth, here 153 nm, is such a hair, more is none.
  const Vec under{0.4, 0.5, 0.1}, over{0.1, 0.2, 0.3};
  w.bodies = {pane(0.01 + 1.4e-7, under, 1), pane(0.01, over, 1)};
  expect_code(one_code(w), over, "a hair deeper");
  w.bodies[1].opacity = 0.25;
  expect_code(one_code(w), over * 0.25 + under * 0.75, "see-through, a hair deeper");
  w.bodies = {pane(0.01 + 1.65e-7, under, 1), pane(0.01, over, 1)};
  expect_code(one_code(w), under, "more than a hair deeper");
  // It isn't handed on: the third touches the second, but not the first.
  w.bodies = {pane(0.01 + 2.4e-7, under, 1), pane(0.01 + 1.2e-7, over, 1), pane(0.01, {0.7, 0, 0}, 1)};
  expect_code(one_code(w), over, "three, a hair from one to the next");
  // Seen at a slant it is 1/256 of a pixel measured across the surface.
  w.camera = looking(slanted(60), 1e-3);
  w.camera.pixel = 1;
  const double slope = 1e-3 * (std::fabs(w.camera.place.x.z) + std::fabs(w.camera.place.y.z)) / 0.5;
  for (const double part : {0.95, 1.05}) {
    w.bodies = {pane(part * slope / 256 * 0.5, under, 1), pane(0, over, 1)};
    expect_code(one_code(w), part < 1 ? over : under, "at a slant, " + std::to_string(part) + " of the bound");
  }
  w.camera = looking({0, 0, 1}, 1e-6);
  // A card lies before the solid that it touches, whichever came first; and behind it where they are further apart.
  for (const std::uint32_t card : {0u, 2u})
    for (const double deeper : {1.4e-7, 1.65e-7}) {
      w.bodies = {pane(0.01, under, 1)}, w.bodies[0].node = 1;
      w.cards = {{.name = "card", .node = card, .sheet = std::make_shared<Halves>(Paint{over, 1}, Paint{over, 1}), .box = {-9, -9, 9, 9}, .place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 0.01 - deeper}}, .display_referred = true}};
      expect_code(one_code(w), deeper < 1.5e-7 ? decode(over) : under, "a card a hair deeper, " + std::to_string(card));
    }
  w.cards.clear();
  // One-sided, seen from behind: not there.
  w.bodies = {pane(0.01, a, 1)};
  w.bodies[0].double_sided = false;
  auto turned = std::make_shared<Shape>(*w.bodies[0].shape);
  for (auto& t : turned->triangles) std::swap(t[0], t[1]);
  w.bodies[0].shape = turned;
  expect_code(one_code(w), w.background, "from behind");
}

TEST(ExactScene, TheGlowOfWhatALampStandsIn) {
  // A square that glows about a ball in it: by eye it is as bright as it is, a matte floor has nothing of it, and a surface
  // that mirrors sees the lamp where its way meets the ball, the more so the more of the lamp's light comes there, and
  // elsewhere the square.
  const Vec glow{0.9, 0.6, 0.3};
  for (const bool all : {false, true})
    for (const bool small : {false, true})
      for (const auto& [angle, softness] : {std::pair{2 * kPi, 0.0}, {2.0, 0.8}, {0.5, 0.0}})
        for (const Paper& p : {kGloss, kMetal}) {
          if (p.metalness == 1 && angle != 2) continue;
          const double size = small ? 0.02 : 0.5;
          const Vec v = slanted(35), middle = Vec{-0.6, -0.15, 0.9};
          Lamp l{.kind = Lamp::Kind::Ball, .middle = middle, .way = unit({0.1, 0.2, -1})};
          l.radius = size / 2, l.angle = angle, l.softness = softness, l.lumens = small ? 1 : 3, l.stands_in = {1};
          World w;
          w.all_light = all, w.steps = all ? 0 : 1;
          w.bodies = {floor_of(p), quad("square", middle, {size, 0, 0}, {0, size, 0})};
          w.bodies[1].color = {}, w.bodies[1].metalness = 1, w.bodies[1].emission = glow * (small ? 100 : 1);
          w.lamps = {l}, w.camera = looking(v, 1e-6);
          const auto a = p.answer(v);
          auto gloss = a;
          gloss.matte = {};
          Vec from_lamp, want;
          over_ball(l, {}, [&](const Vec& d, double solid) { from_lamp += p.sent(a, v, d) * solid; });
          const double cone = l.cone({});
          from_lamp = from_lamp * (sent_by(l) * cone);
          // The lamp's light, and what of it the square throws on, a little at its edge, are drawn without its glow.
          World dark = w;
          dark.bodies[1].emission = {};
          const Picture base = draw(Stage(dark, kThreads), Look("none", ""), {.width = 24, .height = 24, .tolerance = 0.5, .threads = kThreads});
          for (std::size_t k = 0; k < 576; ++k) want += Vec{double(base.radiance[k * 3]), double(base.radiance[k * 3 + 1]), double(base.radiance[k * 3 + 2])} / 576;
          for (int k = 0; k < 3; ++k) EXPECT_NEAR(want[k], from_lamp[k], 0.03 * from_lamp[k] + 1e-3);
          constexpr int n = 1200;
          const double part = std::pow(2 * size / n, 2);
          for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j) {
              const Vec q = middle + Vec{((i + 0.5) / n * 2 - 1) * size, ((j + 0.5) / n * 2 - 1) * size, 0}, d = unit(q);
              const bool meets = length(cross(middle, d)) <= l.radius;
              want += p.sent(gloss, v, d) * w.bodies[1].emission * ((meets ? 1 - cone : 1) * d.z / dot(q, q) * part);
            }
          expect_everywhere(w, want, std::string(all ? "all the light" : "a step") + (small ? ", small" : "") + ", cone " + std::to_string(angle), 0.06);
        }
  // Seen by the eye.
  World w;
  w.bodies = {quad("square", {}, {1, 0, 0}, {0, 1, 0})};
  w.bodies[0].color = {}, w.bodies[0].metalness = 1, w.bodies[0].emission = glow;
  Lamp l{.kind = Lamp::Kind::Ball, .middle = {0, 0, -1}, .way = {0, 0, -1}, .lumens = 5};
  l.radius = 0.2, l.stands_in = {0};
  w.lamps = {l}, w.camera = looking({0, 0, 1}, 1e-6);
  expect_code(one_code(w), glow, "by eye");
}

TEST(ExactScene, ACardIsPaper) {
  // Of two encoded colours, the right one half there. Seen at x = ±0.01 from either side, lit by a sun on each.
  const Vec left{0.8, 0.5, 0.3}, right{0.2, 0.6, 0.9};
  Card card{.name = "card", .sheet = std::make_shared<Halves>(Paint{left, 1}, Paint{right * 0.5, 0.5}), .box = {-1, -1, 1, 1}};
  World w;
  w.background = {0.05, 0.02, 0.1};
  w.cards = {card};
  const Vec to = slanted(35), behind = Vec{to.x, to.y, -to.z};
  w.lamps = {{.to = to, .lux = 1.5}, {.to = behind, .lux = 0.7}};
  const auto paper = [&](const Vec& encoded, const Vec& v, double lux) {
    const Paper p{decode(encoded), 0, 1};
    // The lamp in the frame of the side that is seen, whose +z is towards the viewer.
    return p.sent(p.answer(v), v, to) * lux;
  };
  for (const double side : {1.0, -1.0})
    for (const double x : {-0.01, 0.01})
      for (const bool mirrored : {false, true}) {
        const Vec v = slanted(20);
        w.camera = looking({v.x, v.y, v.z * side}, 1e-6);
        w.camera.place.at += Vec{x, 0, 0};
        w.cards[0].place.x = {mirrored ? -1.0 : 1.0, 0, 0};
        const bool on_left = (x < 0) != mirrored;
        const Vec lit = paper(on_left ? left : right, v, side > 0 ? 1.5 : 0.7);
        expect_code(one_code(w), on_left ? lit : lit * 0.5 + w.background * 0.5, "a card, x " + std::to_string(x) + ", side " + std::to_string(side));
      }
  // Unlit, it is its colour as it is; and a pane before it goes over it.
  w.cards[0].place = {}, w.cards[0].display_referred = true;
  w.camera = looking({0, 0, 1}, 1e-6);
  w.camera.place.at += Vec{0.01, 0, 0};
  w.bodies = {pane(0.02, {0.5, 0.5, 0.5}, 0.25)};
  w.lamps.clear();
  expect_code(one_code(w, "vivid"), pbr_neutral({0.5, 0.5, 0.5}) * 0.25 + (decode(right) * 0.5 + w.background * 0.5) * 0.75, "an unlit card under a pane");
  // Cards at one depth lie in their order.
  w.bodies.clear();
  w.cards = {card, card};
  for (Card& c : w.cards) c.display_referred = true;
  w.cards[0].sheet = std::make_shared<Halves>(Paint{left, 1}, Paint{left, 1});
  expect_code(one_code(w), decode(right) * 0.5 + decode(left) * 0.5, "two cards at one depth");
}

TEST(ExactScene, ACardIsInNoLightsWay) {
  World w;
  Body floor = quad("floor", {}, {50, 0, 0}, {0, 50, 0});
  floor.color = {0.5, 0.4, 0.3}, floor.roughness = 0.8;
  w.bodies = {floor};
  w.lamps = {{.to = slanted(35), .lux = 1}};
  w.fill.radiance = {0.2, 0.2, 0.2}, w.sky.overhead = w.sky.horizon = {0.1, 0.1, 0.1};
  w.camera = looking({0, 0, 1}, 1e-6);
  const Vec bare = one_code(w);
  // Over the camera, and so between the floor and all of them.
  const Vec white{1, 1, 1};
  w.cards = {{.name = "card", .sheet = std::make_shared<Halves>(Paint{white, 1}, Paint{white, 1}), .box = {-50, -50, 50, 50}}};
  w.cards[0].place.at = {0, 0, 0.5};
  const Vec under = one_code(w);
  for (int k = 0; k < 3; ++k) EXPECT_NEAR(under[k], bare[k], 0.02);
}

/// A quad over ±1 whose (u, v) run over 0 to 1, and whose first tangent is +x.
Body imaged(SurfaceImage image) {
  Body b = quad("imaged", {}, {1, 0, 0}, {0, 1, 0});
  auto s = std::make_shared<Shape>(*b.shape);
  s->uvs[0] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
  s->tangents.assign(4, {2, 0, 0}), s->turns.assign(4, 1);
  b.shape = s, b.color = {1, 1, 1}, b.images = {std::move(image)};
  return b;
}
std::shared_ptr<const Image> texels(std::uint32_t w, std::uint32_t h, std::vector<std::uint8_t> v) { return std::make_shared<const Image>(Image{w, h, std::move(v)}); }
Camera above(double u, double v) {  // the point (u, v) of `imaged`
  Camera c = looking({0, 0, 1}, 1e-7);
  c.place.at += Vec{2 * u - 1, 2 * v - 1, 0};
  return c;
}

TEST(ExactScene, AnImageReadAtAPoint) {
  using Wrap = SurfaceImage::Wrap;
  // Two by two: 0 and 100 above, 200 and 255 below, as red; alpha 255, 128, 64, 0.
  const auto image = texels(2, 2, {0, 0, 0, 255, 100, 0, 0, 128, 200, 0, 0, 64, 255, 0, 0, 0});
  const auto red = [](double v) { return decode(v / 255); };
  World w;
  const auto code_at = [&](SurfaceImage i, double u, double v, double cut = 0) {
    w.bodies = {imaged(std::move(i))};
    w.bodies[0].display_referred = true, w.bodies[0].cut = cut;
    w.camera = above(u, v);
    return one_code(w);
  };
  const SurfaceImage plain{.image = image};
  // Texels' middles lie at quarters, the first row's at v = 0.75; between them it is linear in light.
  expect_code(code_at(plain, 0.25, 0.75), {red(0), 0, 0}, "the first texel");
  expect_code(code_at(plain, 0.75, 0.75), {red(100), 0, 0}, "the second");
  expect_code(code_at(plain, 0.25, 0.25), {red(200), 0, 0}, "the second row");
  expect_code(code_at(plain, 0.35, 0.65), {(red(100) * 0.2 + red(0) * 0.8) * 0.8 + (red(200) * 0.8 + red(255) * 0.2) * 0.2, 0, 0}, "between four");
  // Past the middle of the last column by 0.2 of a texel: the edge, the first column again, or the last one mirrored.
  SurfaceImage i = plain;
  expect_code(code_at(i, 0.85, 0.75), {red(100), 0, 0}, "held at the edge");
  i.wrap_u = Wrap::Repeat;
  expect_code(code_at(i, 0.85, 0.75), {red(100) * 0.8 + red(0) * 0.2, 0, 0}, "again");
  i.place = {0.5, 0, 0, 1, 0, 0};
  expect_code(code_at(i, 0.5 + 0.375, 0.75), {red(100), 0, 0}, "again, half as large");
  i.wrap_u = Wrap::Reflect;
  expect_code(code_at(i, 0.5 + 0.375, 0.75), {red(0), 0, 0}, "mirrored, half as large");
  i = plain, i.nearest = true;
  expect_code(code_at(i, 0.45, 0.55), {red(0), 0, 0}, "the nearest");
  expect_code(code_at(i, 0.55, 0.45), {red(255), 0, 0}, "the nearest, the last");
  // Turned a quarter: the image's u runs up and its v to the left.
  i = plain, i.place = {0, 1, -1, 0, 1, 0};
  expect_code(code_at(i, 0.25, 0.75), {red(100), 0, 0}, "turned");
  // Its alpha only where it says so; a cut keeps what is not under it, whole.
  w.background = {0, 0.3, 0};
  i = plain, i.alpha = true;
  expect_code(code_at(i, 0.75, 0.75), Vec{red(100), 0, 0} * (128 / 255.0) + w.background * (127 / 255.0), "see-through");
  i.kind = SurfaceImage::Kind::Cut, i.alpha = false;
  expect_code(code_at(i, 0.75, 0.75, 0.5), {1, 1, 1}, "not cut");
  expect_code(code_at(i, 0.25, 0.25, 0.5), w.background, "cut");
}

TEST(ExactScene, AnImageLeansTheNormal) {
  const auto image = texels(1, 1, {200, 90, 230, 255});
  const Vec n = unit({200 / 127.5 - 1, 90 / 127.5 - 1, 230 / 127.5 - 1}), to = slanted(40, 1.1);
  World w;
  w.surfaces = Surfaces::Matte;
  w.lamps = {{.to = to, .lux = 3}};
  w.camera = above(0.3, 0.6);
  const auto expect_normal = [&](const Vec& normal, const std::string& what) {
    const double facing = dot(unit(normal), to) / kPi * 3;
    expect_code(one_code(w), Vec{facing, facing, facing} * 0.5, what);
  };
  SurfaceImage i{.kind = SurfaceImage::Kind::Normal, .image = image};
  w.bodies = {imaged(i)};
  w.bodies[0].color = {0.5, 0.5, 0.5};
  expect_normal(n, "as it is");
  w.bodies[0].images[0].strength = 0.5;
  expect_normal({n.x / 2, n.y / 2, n.z}, "half as strong");
  w.bodies[0].images[0].strength = 1;
  w.bodies[0].images[0].place = {0, 3, -2, 0, 1, 0};
  expect_normal({-n.y, n.x, n.z}, "turned a quarter, and not scaled");
  w.bodies[0].images[0].place = {1, 0, 0, 1, 0, 0};
  w.bodies[0].place.x = {-1, 0, 0};
  w.camera = above(0.7, 0.6);
  expect_normal({-n.x, n.y, n.z}, "mirrored");
  // A formula leans along its own u and v.
  w.bodies[0] = Body{.name = "formula", .place = {}, .color = {0.5, 0.5, 0.5}, .images = {i}};
  struct Sheet2 : Formula {
    At at(double u, double v) const override { return {{v, u, 0}, {0, 0, -1}}; }
    std::array<Vec, 3> moves(double u, double v) const override { return {Vec{v, u, 0}, {0, 1, 0}, {1, 0, 0}}; }
  };
  auto s = std::make_shared<Shape>();
  s->formula = std::make_shared<Sheet2>(), s->domain = {-1, 1, -1, 1};
  s->points = {{-1, -1, 0}, {-1, 1, 0}, {1, 1, 0}, {1, -1, 0}}, s->places = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
  s->triangles = {{0, 1, 2}, {0, 2, 3}};
  w.bodies[0].shape = s, w.bodies[0].double_sided = true;
  // Seen from behind, whose front's normal is -z: u runs along +y and v along +x, and all of it is turned about.
  expect_normal(Vec{-n.y, -n.x, n.z}, "a formula's back");
}

TEST(ExactScene, ImagesOfWhatASurfaceIsMadeOf) {
  // A roughness and a metalness of one number everywhere are that surface; and an occlusion takes of the sky alone.
  World w;
  w.sky.overhead = {0.3, 0.3, 0.3}, w.sky.horizon = {0.1, 0.2, 0.3};
  w.lamps = {{.to = slanted(35), .lux = 2}};
  w.camera = looking(slanted(50), 1e-7);
  const auto picture = [&](std::vector<SurfaceImage> images, double metalness, double roughness) {
    w.bodies = {imaged({})};
    w.bodies[0].images = std::move(images), w.bodies[0].color = {0.9, 0.5, 0.3}, w.bodies[0].metalness = metalness, w.bodies[0].roughness = roughness;
    World copy = w;
    copy.look = "none";
    const Stage stage(std::move(copy), kThreads);
    const Picture p = draw(stage, Look("none", ""), {.width = 1, .height = 1, .least = 4096, .most = 4096, .threads = 1});
    return Vec{p.value[0], p.value[1], p.value[2]} * 255;
  };
  const auto image = texels(1, 1, {0, 153, 51, 255});
  const Vec want = picture({}, 0.2, 0.6), got = picture({{.kind = SurfaceImage::Kind::MetalRoughness, .image = image}}, 1, 1),
            over = picture({{.kind = SurfaceImage::Kind::MetalRoughness, .image = image}}, 0.5, 1.2);
  const Vec more = picture({}, 0.1, 0.72);
  for (int k = 0; k < 3; ++k) {
    EXPECT_NEAR(got[k], want[k], 0.01);
    EXPECT_NEAR(over[k], more[k], 0.01) << "held to its range before the image";
  }
  const SurfaceImage dark{.kind = SurfaceImage::Kind::Occlusion, .image = texels(1, 1, {51, 0, 0, 255}), .strength = 0.5};
  const Vec both = picture({dark}, 0, 0.6), whole = picture({}, 0, 0.6);
  w.sky = {};
  const Vec lamp = picture({dark}, 0, 0.6);
  for (int k = 0; k < 3; ++k) EXPECT_NEAR(decode(both[k] / 255), decode(lamp[k] / 255) + 0.6 * (decode(whole[k] / 255) - decode(lamp[k] / 255)), 1e-4);
}

TEST(ExactScene, LobesOfEveryWidth) {
  const Widths widths(kThreads);
  for (const double r : {0.0, 0.046, 0.0533, 0.0811, 0.1234, 0.31, 0.777, 0.995, 1.0}) {
    const Lobe one(r), among(r, widths);
    for (double nv = 1e-4; nv < 1; nv = nv * 1.7 + 1e-3) {
      EXPECT_NEAR(among.sent(nv).all, one.sent(nv).all, 2e-4) << r << ", " << nv;
      EXPECT_NEAR(among.sent(nv).edge, one.sent(nv).edge, 2e-4) << r << ", " << nv;
    }
  }
}

TEST(ExactScene, LightThroughGlass) {
  // A pane between a floor and what lights it takes its opacity's share, once for each surface, and only where it stands
  // in the way and casts; of the fill it takes less the farther off it stands, and past the reach nothing.
  Body floor = floor_of({{0.6, 0.6, 0.6}, 0, 1});
  Body high = quad("high", {0, 0, 3}, {1e5, 0, 0}, {0, 1e5, 0}), low = quad("low", {0, 0, 1e-4}, {1e4, 0, 0}, {0, 1e4, 0});
  high.opacity = 0.3, low.opacity = 0.4;
  const auto of = [&](std::vector<Body> bodies, int light) {
    World w;
    w.bodies = std::move(bodies);
    if (light == 0) w.lamps = {{.to = unit({0.1, 0.2, 1}), .lux = 2}};
    if (light == 1) w.sky = {{0.5, 0.5, 0.5}, {0.5, 0.5, 0.5}, {}};
    if (light == 2) w.fill = {.radiance = {0.5, 0.5, 0.5}}, w.surfaces = Surfaces::Matte;  // `low` is as good as at no distance
    w.camera = looking({0, 0, 1}, 1e-6);
    w.camera.place.at.z = 5e-5;  // under both panes
    w.look = "none";
    const Stage stage(w, 1);
    Vec sum;
    for (std::uint32_t i = 0; i < 4096; ++i) sum += stage.see(0.5, 0.5, 1, Point(3, i), {}).light / 4096;
    return sum.x;
  };
  for (const int light : {0, 1, 2}) {
    const double bare = of({floor}, light);
    ASSERT_GT(bare, 0.1);
    const double through = light == 2 ? 0.6 / (1 - 0.9 * 0.6 * 0.4) : 0.6;  // a fill's is lifted by what stands near
    EXPECT_NEAR(of({floor, low}, light) / bare, through, 1e-3) << light;
    EXPECT_NEAR(of({floor, high}, light) / bare, light == 2 ? 1 : 0.7, 1e-3) << light;
    EXPECT_NEAR(of({floor, high, low}, light) / bare, light == 2 ? through : 0.42, 1e-3) << light;
    Body still = low;
    still.casts_shadows = false;
    EXPECT_NEAR(of({floor, still}, light) / bare, 1, 1e-3) << light;
    // An opaque one neither.
    still.opacity = 1;
    EXPECT_NEAR(of({floor, still}, light) / bare, 1, 1e-3) << light;
    still.display_referred = true;
    EXPECT_NEAR(of({floor, still}, light) / bare, 1, 1e-3) << light;
  }
}

/// z = k (x² + y²), or its other side: a bowl or a hill, as coarse triangles that lie beside it.
class Dish : public Formula {
 public:
  explicit Dish(double k) : k_(k) {}
  std::array<Vec, 3> moves(double u, double v) const override { return {Vec{u, v, k_ * (u * u + v * v)}, Vec{1, 0, 2 * k_ * u}, Vec{0, 1, 2 * k_ * v}}; }
  At at(double u, double v) const override {
    const auto m = moves(u, v);
    return {m[0], unit(cross(m[1], m[2]))};
  }

 private:
  double k_;
};

TEST(ExactScene, AFilmThatFadesInEndsAsAnOpaqueThing) {
  // In the fill's way at half its reach: opacity · (1 − t / 2R) is taken, up to what an opaque one takes.
  const Paper p{{0.7, 0.7, 0.7}, 0, 1};
  const Vec v = slanted(25);
  for (const double opacity : {0.3, 0.8, 1.0}) {
    World w;
    Body wall = quad("wall", {0.5, 0, 0}, {0, 1e5, 0}, {0, 0, 1e5});
    wall.opacity = opacity;
    w.bodies = {floor_of(p), wall};
    w.fill = {.radiance = {0.5, 0.5, 0.5}, .reach = 1.2};
    w.camera = looking(v, 1e-6);
    const Vec want = of_fill(p, v, w.fill.radiance, [&](const Vec& l) {
      const double t = l.x > 0 ? 0.5 / l.x : 1e300;
      return 1 - opacity * (1 - left_of_fill(t));
    });
    expect_everywhere(w, want, "opacity " + std::to_string(opacity), 0.05);
    // A second one behind it, given first, takes of what the first lets through.
    Body second = quad("second", {0.8, 0, 0}, {0, 1e5, 0}, {0, 0, 1e5});
    second.opacity = 0.6;
    w.bodies = {floor_of(p), second, wall};
    const Vec both = of_fill(p, v, w.fill.radiance, [&](const Vec& l) {
      const double t = l.x > 0 ? 0.5 / l.x : 1e300, u = l.x > 0 ? 0.8 / l.x : 1e300;
      const auto gives = left_of_fill;
      return gives(t) * opacity + (1 - opacity) * (gives(u) * 0.6 + 0.4);
    });
    expect_everywhere(w, both, "two, opacity " + std::to_string(opacity), 0.05);
  }
}

TEST(ExactScene, AColourPastTheRange) {
  // Brighter than white and outside sRGB: as stated in the matte part, and held to 0 to 1 in the mirrored part. A veil
  // over it shows how far under 0 its blue is.
  const Vec bright{2.5, 1.5, -0.4}, v = slanted(30), to = slanted(40, 1.7);
  for (const double metal : {0.0, 0.4, 1.0}) {
    const Paper p{{1, 1, 0}, metal, 0.6};
    Paper::Answer a = p.answer(v);
    a.matte = a.matte * Vec{2.5, 1.5, 1};
    a.matte.z = Paper{{1, 1, 1e-9}, metal, 0.6}.answer(v).matte.z * -0.4e9;  // of what a colour of none leaves to the matte part
    World w;
    w.bodies = {floor_of(p)};
    w.bodies[0].color = bright;
    w.lamps = {{.to = to, .lux = 0.6}};
    w.camera = looking(v, 1e-6);
    const Vec light = p.sent(a, v, to) * 0.6;
    if (metal == 0) {
      EXPECT_LT(light.z, -0.02);
    }
    Body veil = pane(0.01, {}, 0.5);  // unlit, and in no light's way
    veil.color = {0.2, 0.2, 0.2}, veil.display_referred = true;
    w.bodies.push_back(veil);
    expect_code(one_code(w), Vec{0.1, 0.1, 0.1} + light * 0.5, "metalness " + std::to_string(metal), 0.01);
    w.bodies.pop_back();
    w.bodies[0].display_referred = true;
    expect_code(one_code(w), {1, 1, 0}, "shown as it is");
  }
}

TEST(ExactScene, ColoursAndOpacitiesOfCorners) {
  // They multiply the body's, and the opacity only that of a body that is not opaque by itself.
  World w;
  w.background = {0.1, 0.1, 0.1};
  Body b = quad("sheet", {}, {1, 0, 0}, {0, 1, 0});
  auto s = std::make_shared<Shape>(*b.shape);
  s->colors = {{0, 0.4, 1}, {1, 0.4, 1}, {1, 0.4, 1}, {0, 0.4, 1}}, s->alphas = {0, 1, 1, 0};
  b.shape = s, b.color = {0.8, 0.5, 0.6}, b.display_referred = true;
  w.bodies = {b};
  w.camera = looking({0, 0, 1}, 1e-7), w.camera.place.at += Vec{0.5, 0.2, 0};  // three quarters of the way
  const Vec shown{0.6, 0.2, 0.6};
  expect_code(one_code(w), shown, "opaque");
  w.bodies[0].opacity = 0.8;
  expect_code(one_code(w), shown * 0.6 + w.background * 0.4, "see-through");
}

TEST(ExactScene, WhatSurfacesSendOn) {
  // The definition's sum, written out: two places reach the point, from 1 and 2 metres off, and one does not. By both rules.
  for (const Fill::Rule rule : {Fill::Rule::First, Fill::Rule::Second}) {
    const bool first = rule == Fill::Rule::First;
    World w;
    w.fill.rule = rule;
    w.surfaces = Surfaces::Matte, w.camera = looking(slanted(20), 1e-6);
    const Vec color{0.6, 0.4, 0.8};
    w.bodies = {floor_of({color, 0, 1})};
    const Fill::Sent near{{{0.5, 0.2, 0.05, 0.1, 0.3}, {0.4, 0, 0, 0.2, 0.1}, {0.3, 0, 0.1, -0.1, 0}}}, off{{{0.1, -0.2, 0, 0.1, 0.1}, {0.2, 0, 0, 0, 0.1}, {0.3, 0, 0.1, 0.1, 0}}}, none{{{9, 9, 9, 9, 9}, {9, 0, 0, 0, 0}, {9, 0, 0, 0, 0}}};
    w.fill.places = {{{1, 0, 0}, 1, near}, {{0, -2, 0}, 2, off}, {{0, 0, 50}, 1, none}};
    const double pn = 1 / 20.25, po = 1 / 81.0, vn = pn * std::pow(1 - pn, 3), vo = po * std::pow(1 - 4 * po, 3);
    const auto number = [&](std::size_t c, std::size_t k) { return (vn * near[c][k] + vo * off[c][k]) / (vn + vo); };
    const std::array<double, 3> of{color.x, color.y, color.z};
    // On a floor under something wide only what is kept off along z counts: `open` of even light, and its way `up`.
    const auto even = [&](double open, double up) {
      std::array<double, 3> out{};
      for (std::size_t c = 0; c < 3; ++c) {
        const double keeps = open / (1 - 0.9 * of[c] * (1 - open));
        const double sum = number(c, 0) + keeps / open * number(c, 3) * up - (1 - keeps) * number(c, 4);
        out[c] = first ? std::min(open / 0.1, 1.0) * std::max(sum, 0.1 * keeps * number(c, 0))
                       : std::min(open / 0.4, 1.0) * std::max(std::min(sum, keeps / open * std::max(number(c, 0) + number(c, 3), 0.0)), 0.0);
      }
      return Vec{out[0], out[1], out[2]};
    };
    expect_code(one_code(w), color * even(1, 1), "in the open", 0.05);
    // What stands `t` off keeps all but t / 2R of it off, within the reach R.
    const auto kept = [&](double high) {
      double open = 0, shut = 0;
      constexpr int n = 200000;
      for (int k = 0; k < n; ++k) {
        const double z = std::sqrt((k + 0.5) / n), t = high / z, gives = t < 1.2 ? t / 2.4 : 1;
        open += gives / n, shut += (1 - gives) * z / n;
      }
      return std::pair{open, 1 - 1.5 * shut};
    };
    for (const double high : {0.6, 0.05}) {  // half the reach; and so near that the least share holds
      const auto [open, up] = kept(high);
      w.bodies.resize(1), w.bodies.push_back(pane(high, {}, 1));
      expect_everywhere(w, color * even(open, up), high > 0.1 ? "under a lid" : "under a near one", 0.03);
      // A stated fill beside it gets the same lift.
      w.fill.radiance = {0.2, 0.3, 0.1};
      Vec stated;
      for (const auto c : {&Vec::x, &Vec::y, &Vec::z}) stated.*c = w.fill.radiance.*c * open / (1 - 0.9 * color.*c * (1 - open));
      expect_everywhere(w, color * (even(open, up) + stated), "with a stated fill", 0.03);
      w.fill.radiance = {};
    }
    // To a mirror it comes by the way that it sees, under the lid as much less; and never under three tenths of what is even. Or by the second
    // rule never over twice what comes along its normal, and less where little even light comes at all.
    w.surfaces = Surfaces::Mirror, w.bodies.resize(1), w.bodies[0].roughness = 0;
    const Vec v = slanted(20), to{-v.x, -v.y, v.z};
    const auto seen = [&](std::size_t c) {
      const double comes = number(c, 0) + number(c, 1) * to.x + number(c, 2) * to.y + number(c, 3) * to.z;
      return first ? std::max(comes, 0.3 * number(c, 0)) : std::min(std::max(comes, 0.0), 2 * std::max(number(c, 0) + number(c, 3), 0.0));
    };
    expect_code(one_code(w), {seen(0), seen(1), seen(2)}, "in a mirror", 0.05);
    w.bodies.push_back(pane(0.6, {}, 1));
    expect_everywhere(w, Vec{seen(0), seen(1), seen(2)} * (0.6 / v.z / 2.4) * (first ? 1 : std::min(kept(0.6).first / 0.4, 1.0)), "under the lid", 0.05);
    w.bodies.back() = pane(0.05, {}, 1);
    expect_everywhere(w, Vec{seen(0), seen(1), seen(2)} * (0.05 / v.z / 2.4) * (first ? 1 : std::min(kept(0.05).first / 0.4, 1.0)), "under the near lid", 0.05);
    // Where no place reaches all of them count, by another fall.
    Fill far;
    far.places = {{{100, 0, 0}, 1, near}, {{0, 0, 300}, 2, off}};
    const double fn = pn * std::pow(1 + 1e4 * pn, -4), fo = po * std::pow(1 + 9e4 * po, -4);
    EXPECT_NEAR(far.sent({})[0][1], (fn * 0.2 - fo * 0.2) / (fn + fo), 1e-12);
  }
  // To a rougher one less than twice, by its width: from below its horizon much comes, and it has (2 - alpha) of what its normal has.
  Fill::Sent slanting{};
  for (auto& c : slanting) c = {0.5, 3, 0, -0.4, 0};
  EXPECT_NEAR(Fill::along(slanting, {0.8, 0, 0.6}, {0, 0, 1}, 0.25).x, 1.75 * 0.1, 1e-12);
  EXPECT_NEAR(Fill::along(slanting, {-0.8, 0, 0.6}, {0, 0, 1}, 0.25).x, 0, 1e-12);
  // What comes from all round alike is as a sky of it, to a coat and to a cloth as well.
  for (const double metal : {0.0, 1.0}) {
    World w;
    Body b = floor_of({{0.6, 0.3, 0.2}, metal, 0.5});
    b.coat = 0.7, b.coat_roughness = 0.3, b.sheen = {0.5, 0.4, 0.3}, b.sheen_roughness = 0.4;
    w.bodies = {b}, w.camera = looking(slanted(50), 1e-6);
    const Vec all{0.3, 0.2, 0.4};
    Fill::Sent sent{};
    sent[0][0] = all.x, sent[1][0] = all.y, sent[2][0] = all.z;
    const auto light = [&](const World& w) {
      const Picture q = draw(Stage(w, kThreads), Look("none", ""), {.width = 12, .height = 12, .tolerance = 0.05, .threads = kThreads});
      Vec mean;
      for (std::size_t k = 0; k < 144; ++k) mean += Vec{double(q.radiance[k * 3]), double(q.radiance[k * 3 + 1]), double(q.radiance[k * 3 + 2])} / 144;
      return mean;
    };
    w.sky = {all, all, all};
    const Vec by_sky = light(w);
    w.sky = {}, w.fill.places = {{{}, 1, sent}};
    const Vec by_places = light(w);
    for (int c = 0; c < 3; ++c) EXPECT_NEAR(by_places[c], by_sky[c], 2e-3 * by_sky[c]) << "metalness " << metal;
  }
}

TEST(ExactScene, ASkyThatNothingKeepsOff) {
  // Under a lid, and in a mirror under it, the sky is whole where it is told not to cast.
  World w;
  w.sky = {{0.3, 0.4, 0.5}, {0.3, 0.4, 0.5}, {}}, w.sky_kept_off = false;
  w.bodies = {floor_of({{1, 1, 1}, 0, 1}), pane(0.5, {}, 1)}, w.camera = looking(slanted(10), 1e-6);
  for (const Surfaces s : {Surfaces::Matte, Surfaces::Mirror}) w.surfaces = s, w.bodies[0].roughness = s == Surfaces::Matte, expect_everywhere(w, w.sky.overhead, "a sky that casts nothing", 0.05);
}

TEST(ExactScene, WhiteGlossByItsShare) {
  const Vec to = slanted(50, 2.5), v = slanted(65);
  for (const double white : {0.0, 0.3, 1.0, 4.0, 40.0})
    for (Paper p : {kGloss, kMixed}) {
      p.white = white;
      const auto a = p.answer(v);
      World w;
      w.bodies = {floor_of(p)}, w.camera = looking(v, 1e-6);
      w.lamps = {{.to = to, .lux = 1}};
      const std::string what = std::to_string(white) + ", metalness " + std::to_string(p.metalness);
      const Vec want = p.sent(a, v, to);
      expect_code(one_code(w), want, what, 0.01);
      if (white == 0 && p.metalness == 0) expect_code(one_code(w), p.color * (to.z / kPi), "none at all", 1e-3);
      w.lamps.clear(), w.sky = {{0.3, 0.3, 0.3}, {0.3, 0.3, 0.3}, {0.3, 0.3, 0.3}};
      if (white != 1) expect_everywhere(w, p.under(v, [](const Vec&) { return Vec{0.3, 0.3, 0.3}; }), what + ", an even sky", 0.03);
    }
  // An image's alpha multiplies it.
  World w;
  Paper p{{0.6, 0.5, 0.2}, 0, 0.5};
  p.white = 2.5 * 102 / 255;
  w.bodies = {imaged({.kind = SurfaceImage::Kind::Specular, .image = texels(1, 1, {9, 9, 9, 102})})};
  w.bodies[0].color = p.color, w.bodies[0].roughness = p.roughness, w.bodies[0].specular = 2.5;
  w.lamps = {{.to = slanted(40), .lux = 1}}, w.camera = looking(v, 1e-7);
  expect_code(one_code(w), p.sent(p.answer(v), v, slanted(40)), "by an image", 0.01);
}

TEST(ExactScene, WhatOfALightIsMatteAndWhatGlints) {
  const double matte = 0.4, glint = 2.5;
  const Vec v = slanted(40);
  for (const Paper& p : {kGloss, kMixed}) {
    const auto a = p.answer(v);
    auto dull = a, gloss = a;
    dull.bounce = {}, gloss.matte = {};
    const auto by_part = [&](const Vec& l) { return p.sent(dull, v, l) * matte + p.sent(gloss, v, l) * glint; };
    World w;
    w.bodies = {floor_of(p)}, w.camera = looking(v, 1e-6);
    // A point, and each lamp that has a size.
    const Vec to = slanted(30, 3.2);
    w.lamps = {{.diffuse = matte, .specular = glint, .to = to, .lux = 0.6}};
    expect_code(one_code(w), by_part(to) * 0.6, "a point", 0.01);
    const auto parted = [&](Lamp l, const std::string& what) {
      const auto drawn = [&](double d, double s) {
        l.diffuse = d, l.specular = s, w.lamps = {l};
        const Picture q = draw(Stage(w, kThreads), Look("none", ""), {.width = 12, .height = 12, .tolerance = 0.1, .threads = kThreads});
        Vec mean;
        for (std::size_t k = 0; k < 144; ++k) mean += Vec{double(q.radiance[k * 3]), double(q.radiance[k * 3 + 1]), double(q.radiance[k * 3 + 2])} / 144;
        return mean;
      };
      const Vec m = drawn(1, 0), g = drawn(0, 1), both = drawn(matte, glint);
      EXPECT_GT(m.y, 0.01) << what;
      EXPECT_GT(g.y, 0.001) << what;
      for (int k = 0; k < 3; ++k) EXPECT_NEAR(both[k], m[k] * matte + g[k] * glint, 1e-3 * both[k] + 1e-5) << what;
      // The matte part is what a surface of the same matte colour and no gloss gives.
      World flat = w;
      flat.surfaces = Surfaces::Matte, flat.bodies[0].color = {1, 1, 1}, flat.lamps[0].diffuse = 1;
      const Picture q = draw(Stage(flat, kThreads), Look("none", ""), {.width = 12, .height = 12, .tolerance = 0.1, .threads = kThreads});
      double mean = 0;
      for (std::size_t k = 0; k < 144; ++k) mean += double(q.radiance[k * 3 + 1]) / 144;
      EXPECT_NEAR(m.y, a.matte.y * mean, 2e-3 * m.y + 1e-5) << what;
    };
    parted({.to = to, .lux = 0.6, .across = 0.4}, "a wide sun");
    parted({.kind = Lamp::Kind::Panel, .middle = to, .right = {0.8, 0, 0}, .up = {0, 0.6, 0}, .way = {0, 0, -1}, .lumens = 3}, "a panel");
    parted({.kind = Lamp::Kind::Ball, .middle = to, .lumens = 8, .radius = 0.2}, "a ball");
    // From all round, by each of the ways in which that is gathered; the fill's the other way about.
    w.lamps.clear();
    const Sky sky{{0.1, 0.2, 0.3}, {0.3, 0.2, 0.1}, {}};
    const auto times = [](const Sky& s, double k) { return Sky{s.overhead * k, s.horizon * k, s.ground * k}; };
    w.sky = times(sky, matte), w.sky_mirrored = times(sky, glint);
    w.fill.radiance = {0.05, 0.1, 0.02}, w.fill_mirrored = Vec{0.01, 0.01, 0.1};
    for (const int way : {0, 1, 2}) {
      w.steps = way == 1, w.all_light = way == 2;
      Vec want;
      p.around([&](const Vec& l, double solid) {
        const Vec from = sky.from(l), fill = way == 2 ? Vec{} : w.fill.radiance, mirrored = way == 2 ? Vec{} : *w.fill_mirrored;
        want += (p.sent(dull, v, l) * (from * matte + fill) + p.sent(gloss, v, l) * (from * glint + mirrored)) * solid;
      });
      expect_everywhere(w, want, "from all round, " + std::to_string(way), 0.04);
    }
  }
}

TEST(ExactScene, WhatALampIsFor) {
  // A small sheet over a floor, in the way of a sun; the floor's place is in its shadow, and the sheet's top in the light.
  const Vec to = slanted(30, 0), v{0, 0, 1};
  World w;
  w.bodies = {floor_of({{0.5, 0.4, 0.3}, 0, 0.8}), quad("sheet", to * 0.5, {0.1, 0, 0}, {0, 0.1, 0})};
  w.bodies[1].color = {0.2, 0.7, 0.7}, w.bodies[1].roughness = 0.8;
  w.lamps = {{.to = to, .lux = 1}};
  const auto on = [&](const Vec& at) {
    w.camera = looking(v, 1e-6), w.camera.place.at += at;
    return one_code(w);
  };
  const Paper floor{{0.5, 0.4, 0.3}, 0, 0.8}, sheet{{0.2, 0.7, 0.7}, 0, 0.8};
  const Vec lit = floor.sent(floor.answer(v), v, to), top = sheet.sent(sheet.answer(v), v, to), over = to * 0.5;
  Lamp& l = w.lamps[0];
  expect_code(on({}), {}, "in the shadow"), expect_code(on(over), top, "over it");
  l.lights = l.casts = {.all = false, .bodies = {0}};
  expect_code(on({}), lit, "what it does not light is in nobody's way", 0.01), expect_code(on(over), {}, "nor lit");
  l.casts = {};
  expect_code(on({}), {}, "unless it is said to be"), expect_code(on(over), {}, "and is not lit then either");
  l.lights = {}, l.casts = {.all = false, .bodies = {0}};
  expect_code(on({}), lit, "lit, and without a shadow", 0.01), expect_code(on(over), top, "lit as ever", 0.01);
  l.casts = {.all = false, .bodies = {0, 1}}, l.stands_in = {1};
  expect_code(on({}), lit, "what it stands in is never in its way", 0.01);
  // A card is one of those things too.
  l = {.lights = {.all = false, .bodies = {0, 1}}, .casts = {.all = false}, .to = to, .lux = 1};
  w.cards = {{.name = "card", .sheet = std::make_shared<Halves>(Paint{{1, 1, 1}, 1}, Paint{{1, 1, 1}, 1}), .box = {-1, -1, 1, 1}}};
  w.cards[0].place.at = {0, 0, 0.02};
  expect_code(on({0.01, 0, 0}), {}, "a card that it does not light");
  l.lights.cards = {0};
  const Paper paper{{1, 1, 1}, 0, 1};
  expect_code(on({0.01, 0, 0}), paper.sent(paper.answer(v), v, to), "and one that it does", 0.01);
  // The glow of a globe about a lamp, in a floor that mirrors: the lamp's own where it lights the floor, and else nobody's.
  World m;
  m.bodies = {floor_of({{0.9, 0.9, 0.9}, 1, 0.1}), quad("square", {0, 0, 1}, {0.2, 0, 0}, {0, 0.2, 0})};
  m.bodies[1].color = {}, m.bodies[1].specular = 0, m.bodies[1].emission = {0.5, 0.5, 0.5};
  m.lamps = {{.kind = Lamp::Kind::Ball, .lights = {.all = false, .bodies = {1}}, .middle = {0, 0, 1}, .way = {0, 0, 1}, .lumens = 1, .radius = 0.3, .angle = 1, .stands_in = {1}}};
  m.steps = 1, m.camera = looking(slanted(1), 1e-6);
  expect_everywhere(m, {}, "a glow that is a lamp's for others");
  m.lamps[0].lights = {};  // its cone looks up, so that the floor has nothing of it and mirrors the globe
  const Picture shown = draw(Stage(m, kThreads), Look("none", ""), {.width = 4, .height = 4, .threads = kThreads});
  EXPECT_GT(double(shown.radiance[0]), 0.4);
}

TEST(ExactScene, WhatAThingThrowsBesideWhatItShows) {
  // Under a ceiling that glows, which goes on for ever: a matte part has k times what is seen of it, a polished one what is seen,
  // and between them it goes over from a roughness of .1 to one of .4.
  const double glow = 0.12;
  const Vec v = slanted(35);
  for (const double k : {0.0, 3.0})
    for (const double r : {0.1, 0.25, 0.6}) {
      const Paper p{{0.6, 0.5, 0.3}, 0.3, r};
      const auto a = p.answer(v);
      auto dull = a, gloss = a;
      dull.bounce = {}, gloss.matte = {};
      const double t = std::clamp((r - 0.1) / 0.3, 0.0, 1.0), much = 1 + (k - 1) * t * t * (3 - 2 * t);
      Vec matte, mirrored;
      p.around([&](const Vec& l, double solid) { matte += p.sent(dull, v, l) * (glow * solid), mirrored += p.sent(gloss, v, l) * (glow * solid); });
      World w;
      w.bodies = {floor_of(p), quad("ceiling", {0, 0, 1}, {1e4, 0, 0}, {0, 1e4, 0})};
      w.bodies[1].color = {}, w.bodies[1].specular = 0, w.bodies[1].emission = {glow, glow, glow}, w.bodies[1].lights_others = k;
      const std::string what = std::to_string(k) + " times, roughness " + std::to_string(r);
      w.camera = looking(v, 1e-6), w.all_light = true;
      expect_everywhere(w, matte * k + mirrored * much, what, 0.05);
      w.all_light = false, w.steps = 1;
      expect_everywhere(w, mirrored * much, what + ", in a mirror", 0.05);
      w.camera = looking({0, 0, -1}, 1e-6), w.camera.place.at.z = 0.5, w.all_light = true;
      expect_code(one_code(w), {glow, glow, glow}, what + ", as it is seen");
    }
}

TEST(ExactScene, AGlowingRoomInWhatStandsInIt) {
  // Walls and a ceiling that glow alike, at different distances: a white metal shows them as they are at any width of its
  // lobe, and any other surface as much of them as it mirrors of an even light. The matte part has the fill alone.
  const Vec glow{0.4, 0.5, 0.3}, white{1, 1, 1};
  for (const Paper& p : {Paper{white, 1, 0.02}, Paper{white, 1, 0.4}, Paper{white, 1, 1}, kMetal, kMixed, kGloss})
    for (const double slant : {15.0, 80.0}) {
      World w;
      w.steps = 1;
      w.bodies = {floor_of(p), pane(3, glow, 1)};
      const bool filled = slant < 45;
      for (const double side : {-2.0, 2.0})
        for (const bool turned : {false, true}) {
          Body wall = quad("wall", turned ? Vec{0, side, 1.5} : Vec{side, 0, 1.5}, turned ? Vec{2, 0, 0} : Vec{0, 2, 0}, {0, 0, 1.6});
          wall.color = {}, wall.emission = glow, wall.casts_shadows = false;
          w.bodies.push_back(wall);
        }
      // With a fill the walls show a colour of their own, so that they neither answer it nor stand in its way.
      if (filled) {
        for (std::size_t b = 1; b < w.bodies.size(); ++b) w.bodies[b].display_referred = true, w.bodies[b].color = glow;
        w.fill = {.radiance = {0.3, 0.2, 0.1}};
      }
      const Vec v = slanted(slant);
      w.camera = looking(v, 1e-6);
      Vec want;
      if (p.metalness == 1 && p.color.x == 1) want = glow;  // whatever the lobe
      else {
        const Paper::Answer all = p.answer(v);
        Paper::Answer gloss = all;
        gloss.matte = {};
        p.around([&](const Vec& l, double solid) { want += p.sent(gloss, v, l) * glow * solid; });
        want += all.matte * w.fill.radiance;
      }
      expect_everywhere(w, want, "in a glowing room, roughness " + std::to_string(p.roughness) + ", slant " + std::to_string(slant), 0.05);
    }
}

TEST(ExactScene, ALitWallInAPolishedFloor) {
  // What the camera sees of the wall from the floor's far side it sees in the floor: the wall under a sun that a post
  // bars in part, a panel, the sky and the fill, its metal and gloss included.
  World w;
  Body floor = floor_of({{1, 1, 1}, 1, 0}), wall = quad("wall", {1, 0, 0}, {0, 40, 0}, {0, 0, 40}), post = quad("post", {0.7, 0.15, 0.5}, {0, 0.1, 0}, {0, 0, 0.5});
  wall.color = {0.7, 0.5, 0.3}, wall.roughness = 0.5, wall.metalness = 0.3;
  post.color = {0.2, 0.5, 0.2}, post.roughness = 0.8;
  w.bodies = {floor, wall, post};
  w.lamps = {{.to = unit({-1, 0.5, 0.8}), .lux = 1.5, .across = 0.2},
             {.kind = Lamp::Kind::Panel, .middle = {-1, 1, 2}, .right = {0, 1, 0}, .up = {1, 0, 0}, .way = {0, 0, -1}, .lumens = 4}};
  w.sky = {{0.2, 0.3, 0.4}, {0.3, 0.3, 0.3}, {0.1, 0.1, 0.1}};
  w.fill = {.radiance = {0.1, 0.1, 0.1}};
  for (const double y : {-0.2, 0.06, 0.12}) {  // in the light, by the post's edge, behind it
    const Vec v = unit({-1, 0, 0.45});
    World seen = w, in_floor = w;
    in_floor.steps = 1;
    in_floor.camera = looking(v, 1e-6), in_floor.camera.place.at += Vec{0, y, 0};
    // The same ray after the floor: from its point along the mirrored way.
    seen.camera = looking({v.x, v.y, -v.z}, 1e-6);
    seen.camera.place.at = Vec{0, y, 1e-5};
    const auto mean = [&](World x) {
      const Stage stage(std::move(x), kThreads);
      const Picture p = draw(stage, Look("none", ""), {.width = 12, .height = 12, .tolerance = 0.5, .threads = kThreads});
      Vec m;
      for (std::size_t i = 0; i < p.samples.size(); ++i) m += Vec{p.value[i * 3], p.value[i * 3 + 1], p.value[i * 3 + 2]} * (255.0 / double(p.samples.size()));
      return m;
    };
    const Vec got = mean(in_floor), want = mean(seen);
    EXPECT_GT(want.x, 40) << y;
    for (int k = 0; k < 3; ++k) EXPECT_NEAR(got[k], want[k], 0.4) << y << ", channel " << k;
  }
}

std::shared_ptr<Shape> cube_shape() {
  auto s = std::make_shared<Shape>();
  for (int k = 0; k < 8; ++k) s->points.push_back({k & 1 ? 1.0 : -1.0, k & 2 ? 1.0 : -1.0, k & 4 ? 1.0 : -1.0});
  s->triangles = {{0, 2, 3}, {0, 3, 1}, {4, 5, 7}, {4, 7, 6}, {0, 1, 5}, {0, 5, 4}, {2, 6, 7}, {2, 7, 3}, {0, 4, 6}, {0, 6, 2}, {1, 3, 7}, {1, 7, 5}};
  return s;
}

TEST(ExactScene, AllTheLight) {
  // In a closed room whose walls glow by e and send c of what they get on evenly, e / (1 - c) comes from everywhere, through
  // glass of the same stuff too.
  const Vec glow{0.1, 0.1, 0.1}, sends{0.8, 0.5, 0};
  World w;
  w.surfaces = Surfaces::Matte, w.all_light = true;
  w.bodies = {{.name = "room", .shape = cube_shape(), .color = sends, .emission = glow, .double_sided = true}, quad("glass", {0.2, 0, -0.3}, {0.5, 0, 0}, {0, 0.6, 0.2})};
  w.bodies[1].color = sends, w.bodies[1].emission = glow, w.bodies[1].opacity = 0.4, w.bodies[1].double_sided = true;
  w.fill.radiance = {9, 9, 9};  // counts for nothing
  w.camera = {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 0.5}}, .height = 1.5, .ev100 = std::log2(1 / 1.2)};
  const Ask ask{.width = 6, .height = 4, .tolerance = 0.3, .most = 65536, .threads = kThreads};
  const Look none("none", "");
  const auto stated = [&](const Picture& p, const auto& want, const std::string& what) {
    double squares = 0;
    for (std::size_t i = 0; i < p.value.size(); ++i) {
      const double off = double(p.value[i]) * 255 - want(i), error = double(p.error[i]);
      EXPECT_NEAR(off, 0, 4.5 * error + 0.05) << what << ", " << i;
      squares += std::pow(off / (error + 0.01), 2);
    }
    EXPECT_LT(std::sqrt(squares / double(p.value.size())), 1.4) << what;
  };
  const Vec all = code(Vec{0.1 / 0.2, 0.1 / 0.5, 0.1});
  stated(draw(Stage(w), none, ask), [&](std::size_t i) { return all[int(i % 3)]; }, "a glowing room");
  // With so much of what surfaces send on: the glow comes whole all the same, and what was sent on is counted once however often it was.
  for (const double k : {0.0, 0.5, 2.0}) {
    w.surfaces_send = k;
    const auto one = [&](double c) { return 0.1 + c * (0.1 + k * (0.1 / (1 - c) - 0.1)); };
    const Vec some = code(Vec{one(0.8), one(0.5), 0.1});
    stated(draw(Stage(w), none, ask), [&](std::size_t i) { return some[int(i % 3)]; }, "a glowing room, sent on " + std::to_string(k));
  }
  w.surfaces_send = 1;
  // A white metal under an even sky sends all of it on, in whatever stands about it; a sheet that is not lit shows its colour.
  w.surfaces = Surfaces::Defined, w.sky = {{0.4, 0.4, 0.4}, {0.4, 0.4, 0.4}, {0.4, 0.4, 0.4}};
  w.bodies = {quad("floor", {0, 0, -1}, {3, 0, 0}, {0, 3, 0}), quad("wall", {0, 1, 0}, {3, 0, 0}, {0, 0, 1})};
  for (Body& b : w.bodies) b.color = {1, 1, 1}, b.metalness = 1, b.roughness = 0.4, b.double_sided = true;
  w.background = {0.4, 0.4, 0.4};
  const Vec sky = code(Vec{0.4, 0.4, 0.4});
  const Picture metal = draw(Stage(w), none, ask);
  for (const float v : metal.value) EXPECT_NEAR(double(v) * 255, sky.x, 2.5);  // the lobe's own light is within 0.008 by the definition
  // Of what mirrors alone it is the chain of mirrored neighbours, however long.
  World room;
  room.camera = w.camera;
  room.bodies = {{.name = "room", .shape = cube_shape(), .color = {0.4, 0.3, 0.2}, .emission = {0.02, 0.05, 0.1}, .metalness = 1, .roughness = 0.35, .double_sided = true},
                 quad("lit", {0, 0.99, 0}, {0.3, 0, 0}, {0, 0, 0.3}), quad("glass", {0.2, 0, -0.3}, {0.5, 0, 0}, {0, 0.6, 0.2})};
  room.bodies[1].color = {}, room.bodies[1].emission = {3, 3, 3}, room.bodies[1].metalness = 1, room.bodies[1].double_sided = true;
  room.bodies[2].color = {0.5, 0.5, 0.5}, room.bodies[2].metalness = 1, room.bodies[2].opacity = 0.4, room.bodies[2].double_sided = true;
  room.lamps = {{.kind = Lamp::Kind::Panel, .middle = {0, 0, 0.9}, .right = {0.4, 0, 0}, .up = {0, 0.4, 0}, .way = {0, 0, -1}, .lumens = 1}};
  Ask loose = ask;
  loose.tolerance = 1, loose.width = 4, loose.height = 3;
  room.all_light = true;
  const Picture whole = draw(Stage(room), none, loose);
  room.all_light = false, room.steps = 8;
  const Picture chain = draw(Stage(room), none, loose);
  double squares = 0;
  for (std::size_t i = 0; i < whole.value.size(); ++i) {
    const double error = std::hypot(double(whole.error[i]), double(chain.error[i])) + 0.1;
    squares += std::pow(double(whole.value[i] - chain.value[i]) * 255 / error, 2);
    EXPECT_NEAR(double(whole.value[i]) * 255, double(chain.value[i]) * 255, 4.5 * error) << i;
  }
  EXPECT_LT(std::sqrt(squares / double(whole.value.size())), 1.4);
  // Where nothing is sent on and nothing glows, that chain is all there is of things that are matte as well: a mirror shows them as they are lit.
  for (Body& b : room.bodies) b.metalness = 0.5, b.emission = {};
  room.lamps[0].lumens = 8;
  const Picture alone = draw(Stage(room), none, loose);
  room.all_light = true, room.surfaces_send = 0;
  const Picture unsent = draw(Stage(room), none, loose);
  room.surfaces_send = 1;
  const Picture sent = draw(Stage(room), none, loose);
  double brighter = 0;
  squares = 0;
  for (std::size_t i = 0; i < alone.value.size(); ++i) {
    const double error = std::hypot(double(alone.error[i]), double(unsent.error[i])) + 0.1;
    squares += std::pow(double(alone.value[i] - unsent.value[i]) * 255 / error, 2), brighter += double(sent.value[i] - unsent.value[i]) * 255 / double(alone.value.size());
    EXPECT_NEAR(double(alone.value[i]) * 255, double(unsent.value[i]) * 255, 4.5 * error) << i;
  }
  EXPECT_LT(std::sqrt(squares / double(alone.value.size())), 1.4);
  EXPECT_GT(brighter, 5);
}

TEST(ExactScene, WhatKeepsNoLightOff) {
  // Under a sheet without an end that casts nothing a matte floor gets the whole sky and what that sheet sends, a mirror sees the sheet
  // alone, and of two such sheets the lower one sends. Under one that casts there is no sky. One that the scene doesn't light is for the eye
  // and for mirrors alone.
  const Vec sky{0.4, 0.3, 0.2}, one{1, 1, 1};
  enum class Way { Casts, Uncast, OwnColour };
  const auto over = [&](std::vector<Way> ways, double opacity, bool mirror) {
    World w;
    w.all_light = true, w.sky = {sky, sky, sky}, w.look = "none", w.background = {};
    w.camera = looking(slanted(20), 1e-6), w.camera.ev100 = std::log2(1 / 1.2);
    w.bodies = {quad("floor", {}, {900, 0, 0}, {0, 900, 0})};
    w.bodies[0].color = mirror ? one : one * 0.5, w.bodies[0].metalness = mirror, w.bodies[0].roughness = mirror ? 0 : 1;
    if (!mirror) w.surfaces = Surfaces::Matte;
    double at = 2;  // above the camera
    for (const Way way : ways) {
      Body lid = quad("lid", {0, 0, at}, {9000, 0, 0}, {0, 9000, 0});
      lid.color = {}, lid.metalness = 1, lid.opacity = opacity, lid.double_sided = true, at += 1;  // it mirrors nothing
      if (way == Way::OwnColour) lid.color = one * 0.1, lid.display_referred = true;
      else lid.emission = one * 0.1, lid.casts_shadows = way == Way::Casts;
      w.bodies.push_back(lid);
    }
    return one_code(w);
  };
  const Vec lid = one * 0.1;
  expect_code(over({Way::Uncast}, 1, false), (sky + lid) * 0.5, "a sheet that casts nothing", 0.6);
  expect_code(over({Way::Uncast}, 0.5, false), (sky + lid * 0.5) * 0.5, "half of one", 0.6);
  expect_code(over({Way::OwnColour}, 1, false), sky * 0.5, "one that isn't lit", 0.6);
  expect_code(over({Way::OwnColour}, 1, true), lid, "one that isn't lit, in a mirror", 0.6);
  expect_code(over({Way::OwnColour, Way::Casts}, 1, false), lid * 0.5, "one that casts above one that isn't lit", 0.6);
  expect_code(over({Way::OwnColour, Way::Uncast, Way::Uncast}, 1, false), (sky + lid) * 0.5, "three", 0.6);
  expect_code(over({Way::Casts}, 1, false), lid * 0.5, "one that casts", 0.6);
  expect_code(over({Way::Casts}, 0.5, false), (sky + lid) * 0.25, "half of one that casts", 0.6);
  expect_code(over({Way::Uncast, Way::Casts}, 1, false), lid * 0.5, "one that casts above one that doesn't", 0.6);
  expect_code(over({Way::Uncast, Way::Casts}, 0.5, false), (sky * 0.5 + lid * 0.75) * 0.5, "half of both", 0.6);
  expect_code(over({Way::Uncast}, 1, true), lid, "in a mirror", 0.6);
}

TEST(ExactScene, SmallThingsThatGlow) {
  // A square of a centimetre a metre above a floor under a dim sky, and pixels that all see one point of it: each has its
  // light, by all the light on a matte floor and by mirrored neighbours on a rough metal one.
  const double half = 0.005, sent = 4000;
  for (const bool all : {true, false}) {
    World w;
    w.all_light = all, w.steps = all ? 0 : 1, w.surfaces = all ? Surfaces::Matte : Surfaces::Mirror;
    w.sky = {{0.02, 0.02, 0.02}, {0.02, 0.02, 0.02}, {0.02, 0.02, 0.02}};
    w.bodies = {quad("floor", {}, {50, 0, 0}, {0, 50, 0}), quad("small", {0.3, 0, 1}, {half, 0, 0}, {0, half, 0})};
    w.bodies[0].color = {0.5, 0.5, 0.5}, w.bodies[0].roughness = 0.6;
    w.bodies[1].color = {}, w.bodies[1].emission = {sent, sent, sent}, w.bodies[1].double_sided = true;
    w.camera = looking(slanted(30, 2), 1e-6);
    const Picture p = draw(Stage(w), Look("none", ""), {.width = 12, .height = 12, .tolerance = 0.5, .most = 65536, .threads = kThreads});
    double want = 0;
    const double d2 = 1 + 0.09, facing = 1 / std::sqrt(d2);
    if (all) want = 0.5 / kPi * sent * 4 * half * half * facing * facing / d2 + 0.5 * 0.02;
    else {  // against many points' mean
      for (std::size_t i = 0; i < 144; ++i) want += double(p.radiance[i * 3]) / 144;
      EXPECT_GT(want, 0.05);
    }
    double squares = 0;
    for (std::size_t i = 0; i < 144; ++i) {
      const double off = double(p.value[i * 3]) * 255 - code(Vec{want, want, want}).x, error = double(p.error[i * 3]);
      EXPECT_NEAR(off, 0, 5 * error + 0.1) << all << ", " << i;
      squares += std::pow(off / (error + 0.02), 2) / 144;
    }
    EXPECT_LT(std::sqrt(squares), 1.3) << all;
  }
}

TEST(ExactScene, AThingThatGlowsBehindACard) {
  // A card that lets a quarter through hides three quarters of a small bright thing from a floor, however it is found.
  World w;
  w.all_light = true, w.surfaces = Surfaces::Matte;
  w.bodies = {quad("floor", {}, {50, 0, 0}, {0, 50, 0}), quad("small", {0.3, 0, 1}, {0.05, 0, 0}, {0, 0.05, 0})};
  w.bodies[0].color = {0.5, 0.5, 0.5}, w.bodies[1].color = {}, w.bodies[1].emission = {60, 60, 60};
  w.cards = {{.name = "card", .sheet = std::make_shared<Halves>(Paint{{}, 0.75}, Paint{{}, 0.75}), .box = {-1, -1, 1, 1}, .display_referred = true}};
  w.cards[0].place.at = {0, 0, 0.7};
  w.camera = looking(slanted(30, 2), 1e-6);
  const double d2 = 1 + 0.09, facing = 1 / std::sqrt(d2), lit = 0.5 / kPi * 60 * 0.01 * facing * facing / d2 / 4;
  expect_everywhere(w, {lit, lit, lit}, "behind a card", 0.05);
}

TEST(ExactScene, AGlareThatFewDirectionsMeet) {
  // A rough metal floor sees a lamp's glare in a polished plate beside it, by a small patch of its directions. Of pixels that
  // see nearly the same of the floor none lacks it.
  World w;
  w.all_light = true, w.surfaces = Surfaces::Mirror;
  w.bodies = {quad("floor", {}, {50, 0, 0}, {0, 50, 0}), quad("plate", {1.2, 0, 0.8}, {0, 0.25, 0}, {-0.027, 0, 0.25})};
  w.bodies[0].roughness = 0.6, w.bodies[1].roughness = 0.035, w.bodies[1].double_sided = true;
  w.lamps = {{.kind = Lamp::Kind::Panel, .middle = {-0.6, 0.1, 1.5}, .right = {0.05, 0, 0}, .up = {0, 0.05, 0}, .way = unit({1, 0, -0.3}), .lumens = 30}};
  w.camera = looking(slanted(60, 2.6), 0.03);
  const Picture p = draw(Stage(w), Look("none", ""), {.width = 14, .height = 14, .tolerance = 1, .most = 65536, .threads = kThreads});
  double mean = 0, direct = 0;
  for (std::size_t i = 0; i < 196; ++i) mean += double(p.radiance[i * 3]) / 196;
  w.all_light = false;
  const Picture without = draw(Stage(w), Look("none", ""), {.width = 14, .height = 14, .tolerance = 1, .most = 65536, .threads = kThreads});
  for (std::size_t i = 0; i < 196; ++i) direct += double(without.radiance[i * 3]) / 196;
  EXPECT_GT(mean, 1.05 * direct);
  int lack = 0;
  for (std::size_t i = 0; i < 196; ++i) lack += double(p.radiance[i * 3] - without.radiance[i * 3]) < 0.4 * (mean - direct);
  EXPECT_EQ(lack, 0) << mean << " against " << direct;
}

TEST(ExactScene, LayersInAMirror) {
  // Straight up from a white metal: a pane that glows and casts nothing, a card half there, a ceiling half there that
  // shows its own colour, and the sky and the fill by what these let through. The exposure is 2, and what is not lit by
  // the scene is white at 1 after it.
  const Vec glow{0.2, 0.05, 0.1}, sky{0.1, 0.2, 0.3}, fill{0.05, 0.1, 0.02}, ink{0.6, 0.7, 0.2}, shown{0.5, 0.2, 0.7};
  World w;
  w.steps = 1;
  w.bodies = {floor_of({{1, 1, 1}, 1, 0}), pane(1, glow, 0.4), pane(3, {}, 0.5)};
  w.bodies[1].metalness = 1, w.bodies[1].roughness = 0, w.bodies[1].casts_shadows = false;  // it mirrors nothing straight back
  w.bodies[1].double_sided = false;                                                        // and is seen from behind
  w.bodies[2].color = shown, w.bodies[2].display_referred = true;
  w.cards = {{.name = "card", .sheet = std::make_shared<Halves>(Paint{ink * 0.5, 0.5}, Paint{ink * 0.5, 0.5}), .box = {-9, -9, 9, 9}, .display_referred = true}};
  w.cards[0].place.at = {0, 0, 2};
  w.sky = {sky, sky, {}}, w.fill.radiance = fill;
  w.camera = looking({0, 0, 1}, 1e-6);
  w.camera.ev100 -= 1;
  const Vec behind = shown * 0.5 + (sky + fill) * 0.5 * 2;
  expect_code(one_code(w), glow * 0.4 * 2 + (decode(ink) * 0.5 + behind * 0.5) * 0.6, "all of them", 0.2);
  w.cards[0].mirrored = false;
  expect_code(one_code(w), glow * 0.4 * 2 + behind * 0.6, "a card that is an annotation", 0.2);
  // Of what a second mirror would show it shows the sky's and the fill's share, as everything did before.
  w.bodies = {w.bodies[0], pane(1, {}, 1)}, w.cards.clear();
  w.bodies[1].color = {1, 1, 1}, w.bodies[1].metalness = 1, w.bodies[1].roughness = 0, w.bodies[1].emission = glow;
  expect_code(one_code(w), (glow + fill * left_of_fill(1)) * 2, "a mirror over a mirror", 0.2);
  // With more steps it goes on: the floor shows itself in the ceiling, and in that the ceiling's glow once more.
  for (const auto& [steps, times] : {std::pair{0, 0}, {2, 1}, {3, 2}, {4, 2}}) {
    w.steps = steps;
    expect_code(one_code(w), (glow * times + fill * left_of_fill(1)) * 2, std::to_string(steps) + " steps", 0.2);
  }
}

TEST(ExactScene, AFormulaIsItselfAndNotItsTriangles) {
  constexpr int n = 40;
  for (const double k : {1.0, -1.0}) {
    auto shape = std::make_shared<Shape>();
    Shape& dish = *shape;
    dish.formula = std::make_shared<Dish>(k);
    for (int j = 0; j <= n; ++j)
      for (int i = 0; i <= n; ++i) dish.places.push_back({2.0 * i / n - 1, 2.0 * j / n - 1}), dish.points.push_back(dish.formula->moves(dish.places.back()[0], dish.places.back()[1])[0]);
    for (std::uint32_t j = 0; j < n; ++j)
      for (std::uint32_t i = 0; i < n; ++i) {
        const std::uint32_t a = j * (n + 1) + i;
        dish.triangles.push_back({a, a + 1, a + n + 2}), dish.triangles.push_back({a, a + n + 2, a + n + 1});
      }
    World w;
    w.bodies = {{.name = "dish", .shape = shape, .color = {0.7, 0.7, 0.7}, .roughness = 1, .double_sided = true}};
    const Vec to = unit({std::cos(0.5), 0, std::sin(0.5)});
    w.lamps = {{.to = to, .lux = 3}};
    w.surfaces = Surfaces::Matte;
    int lit = 0, dark = 0;
    for (int i = 0; i < 700; ++i) {
      const Pair p = Point(11, std::uint32_t(i)).pair(0);
      const double x = 1.6 * p.a - 0.8, y = 1.6 * p.b - 0.8;
      w.camera = {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {x, y, 3}}, .perspective = false, .height = 1e-9, .ev100 = std::log2(1 / 1.2)};
      // The sun from the point (x, y): in the plane y it meets z = k (x² + y²) again at x' = tan / k − x.
      const Vec normal = unit(Vec{-2 * k * x, -2 * k * y, 1});
      const double facing = dot(normal, to), again = std::tan(0.5) / k - x;
      const bool barred = k > 0 && again > x && again < 1;
      // Not where the rim's straight edge counts, nor where the ray leaves and meets the bowl within one of these cells: the
      // triangles, which lie above the bowl, then miss it. A frame's lie within 0.01 pixel.
      if (std::fabs(facing) < 1e-3 || (k > 0 && (std::fabs(again - 1) < 0.05 || std::fabs(again - x) < 0.1))) continue;
      const double want = facing > 0 && !barred ? 0.7 * 3 / kPi * facing : 0;
      const double got = Stage(w, 1).see(0.5, 0.5, 1, Point(5, 0), {}).light.x;
      ASSERT_NEAR(got, want, 0.02 * (want + 0.15)) << k << " at " << x << ", " << y;
      (want > 0 ? lit : dark) += 1;
    }
    EXPECT_GT(lit, 100);
    EXPECT_GT(dark, 20) << k;
  }
}

/// A flat board of u and v from 0 to 1.
class Board : public Formula {
 public:
  Board(const Vec& at, const Vec& u, const Vec& v) : at_(at), u_(u), v_(v) {}
  std::array<Vec, 3> moves(double u, double v) const override { return {at_ + u_ * u + v_ * v, u_, v_}; }
  At at(double u, double v) const override { return {moves(u, v)[0], unit(cross(u_, v_))}; }

 private:
  Vec at_, u_, v_;
};
/// A black one with white lines, not lit.
Body board(const Vec& at, const Vec& u, const Vec& v, const SurfaceLines& lines) {
  auto s = std::make_shared<Shape>();
  s->formula = std::make_shared<Board>(at, u, v);
  s->places = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
  for (const auto& p : s->places) s->points.push_back(at + u * p[0] + v * p[1]);
  s->triangles = {{0, 1, 2}, {0, 2, 3}};
  return {.name = "board", .shape = s, .color = {}, .display_referred = true, .double_sided = true, .lines = lines};
}

TEST(ExactScene, LinesOnASurface) {
  constexpr double kWidth = 0.004;
  const SurfaceLines white{.color = {1, 1, 1}, .width = kWidth, .pixel = 1e-4};
  World w;
  w.camera = {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {}}, .height = 1, .shift = {0.1, -0.05}};
  const auto ink = [](const Stage& s, double x, double y) { return s.see(x, y, 1, Point(1, 0), {}).display.x; };
  {  // On a floor that goes away from the eye, each line is as wide in the picture wherever it lies.
    SurfaceLines l = white;
    l.count = {0, 5};
    w.bodies = {board({-9, -0.8, -2}, {18, 0, 0}, {0, 0.2, -4}, l)};
    const Stage stage(w);
    constexpr int n = 200000;
    std::array<double, 5> wide{}, middle{};
    for (int i = 0; i < n; ++i) {
      const double y = (i + 0.5) / n;
      if (!(ink(stage, 0.5, y) > 0.5)) continue;
      const double up = 0.55 - y, v = (0.8 + 2 * up) / (0.2 - 4 * up);
      const std::size_t k = std::size_t(std::clamp(std::lround(v * 4), 0l, 4l));
      wide[k] += 1.0 / n, middle[k] += y / n;
    }
    for (std::size_t k = 0; k < 5; ++k) {
      const double v = double(k) / 4, y = 0.55 - (-0.8 + 0.2 * v) / (2 + 4 * v), whole = k == 0 || k == 4 ? 0.5 : 1;
      EXPECT_NEAR(wide[k], kWidth * whole, kWidth * 0.02) << k;
      if (whole == 1) EXPECT_NEAR(middle[k] / wide[k], y, kWidth * 0.02) << k;
    }
  }
  {  // Counted over more than the surface has, u's lines stand at its start, its middle and its end.
    SurfaceLines l = white;
    l.count = {5, 0}, l.from = 0.25, l.to = 0.75;
    w.camera.shift = {};
    w.bodies = {board({-0.4, -0.4, -1}, {0.8, 0, 0}, {0, 0.8, 0}, l)};
    const Stage stage(w);
    for (const auto& [x, want] : std::initializer_list<std::pair<double, double>>{{0.1 + 0.4 * kWidth, 1}, {0.1 + 0.6 * kWidth, 0}, {0.3, 0}, {0.5 - 0.4 * kWidth, 1}, {0.5 + 0.6 * kWidth, 0}, {0.9 - 0.4 * kWidth, 1}, {0.9 + 0.1 * kWidth, 0}})
      EXPECT_EQ(ink(stage, x, 0.37), want) << x;
  }
  {  // Four widths apart they are half as strong, and where two families cross what shows between one's shows of the other.
    SurfaceLines l = white;
    l.count = {101, 101}, l.opacity = 0.5, l.width = 0.8 / 400;
    w.bodies = {board({-0.4, -0.4, -1}, {0.8, 0, 0}, {0, 0.8, 0}, l)};
    const Stage stage(w);
    EXPECT_NEAR(ink(stage, 0.5, 0.5), 0.375, 1e-9);
    EXPECT_NEAR(ink(stage, 0.5, 0.5 + 0.8 / 200), 0.25, 1e-9);
    EXPECT_NEAR(ink(stage, 0.5 + 0.8 / 200, 0.5), 0.25, 1e-9);
    // Those thinner than a pixel by the pixel: at two of them apart they are gone.
    w.bodies[0].lines->width = 0.8 / 1000, w.bodies[0].lines->pixel = 0.8 / 400;
    EXPECT_NEAR(ink(Stage(w), 0.5, 0.5 + 0.8 / 200), 0.25, 1e-9);
    w.bodies[0].lines->pixel = 0.8 / 200;
    EXPECT_NEAR(ink(Stage(w), 0.5, 0.5 + 0.8 / 200), 0, 1e-9);
  }
  {  // On what is see-through the ink covers by itself: half of it over a surface of 0.4 that fades by 0.7, over white.
    SurfaceLines l = white;
    l.count = {3, 0}, l.opacity = 0.5, l.color = {0.6, 0, 0};
    w.bodies = {board({-0.4, -0.4, -1}, {0.8, 0, 0}, {0, 0.8, 0}, l)};
    w.bodies[0].color = {0, 0.5, 0}, w.bodies[0].fade = 0.7, w.bodies[0].opacity = 0.4 * 0.7;
    w.background = {1, 1, 1};
    const double all = 0.4 + 0.6 * 0.5, through = 1 - all * 0.7;
    for (const bool lit : {false, true}) {
      w.bodies[0].display_referred = !lit, w.bodies[0].emission = {};
      const Stage::Seen on = Stage(w).see(0.5, 0.4, 1, Point(1, 0), {}), beside = Stage(w).see(0.63, 0.4, 1, Point(1, 0), {});
      EXPECT_NEAR(on.display.z, through, 1e-9);
      EXPECT_NEAR(beside.display.z, 1 - 0.28, 1e-9);
      if (lit) {
        EXPECT_NEAR(on.scene.x, all * 0.7, 1e-9);
        continue;
      }
      EXPECT_NEAR(on.display.x, through + 0.7 * 0.5 * 0.6, 1e-9);
      EXPECT_NEAR(on.display.y, through + 0.7 * 0.5 * 0.4 * 0.5, 1e-9);
    }
    // Light finds the surface without them: a lamp behind it lights a floor through it as through 0.28 everywhere.
    Body floor = quad("floor", {0, 0, -3}, {9, 0, 0}, {0, 9, 0});
    floor.color = {1, 1, 1};
    w.bodies.push_back(floor), w.surfaces = Surfaces::Matte, w.lamps = {{.to = {0, 0, 1}, .lux = 1}};
    w.bodies[0].double_sided = true;
    w.camera.place.at = {0, 0, -1.5};
    EXPECT_NEAR(Stage(w).see(0.5, 0.45, 1, Point(1, 0), {}).radiance.x, (1 - 0.28) / kPi, 1e-6);
    w.camera.place.at = {}, w.background = {}, w.lamps.clear(), w.surfaces = Surfaces::Defined;
  }
  {  // Where a cut image leaves no surface there are no lines on it.
    SurfaceLines l = white;
    l.count = {3, 0};
    w.bodies = {board({-0.4, -0.4, -1}, {0.8, 0, 0}, {0, 0.8, 0}, l)};
    auto s = std::make_shared<Shape>(*w.bodies[0].shape);
    s->uvs[0] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    w.bodies[0].shape = s, w.bodies[0].cut = 0.5;
    w.bodies[0].images = {{.kind = SurfaceImage::Kind::Cut, .image = std::make_shared<const Image>(Image{1, 2, {0, 0, 0, 255, 0, 0, 0, 0}}), .nearest = true}};
    EXPECT_EQ(ink(Stage(w), 0.5, 0.3), 1);
    EXPECT_EQ(ink(Stage(w), 0.5, 0.7), 0);
  }
  {  // In a mirror as wide as so far away, whichever way the mirror stands.
    SurfaceLines l = white;
    l.count = {0, 3};
    for (const double turn : {0.0, 0.3}) {
      const Vec away{0, -std::sin(turn), -std::cos(turn)}, up{0, std::cos(turn), -std::sin(turn)};  // the mirror's normal is -away
      Body mirror = quad("mirror", {0, 0, -2}, {9, 0, 0}, up * 9);
      mirror.color = {1, 1, 1}, mirror.metalness = 1, mirror.roughness = 0;
      const auto over = [&](const Vec& p) { return p - away * (2 * dot(p, away)); };
      const Vec middle = over(Vec{0, 0, -5} - Vec{0, 0, -2}) + Vec{0, 0, -2};  // what the eye sees 5 metres ahead
      w.bodies = {mirror, board(middle - over({3, 1, 0}), over({6, 0, 0}), over({0, 2, 0}), l)};
      w.steps = 1;
      const Stage stage(w);
      double wide = 0, middle_of = 0;
      constexpr int n = 40000;
      for (int i = 0; i < n; ++i) {
        const double y = 0.45 + 0.1 * (i + 0.5) / n, light = stage.see(0.5, y, 1, Point(1, std::uint32_t(i)), {}).light.x;
        wide += light * 0.1 / n, middle_of += light * y * 0.1 / n;
      }
      EXPECT_NEAR(wide, kWidth, kWidth * 0.05) << turn;
      EXPECT_NEAR(middle_of / wide, 0.5, kWidth * 0.1) << turn;
    }
  }
}

/// Grey light through a look that bends hard.
Vec filmed(double light) { return Look("vivid", "")({light, light, light}); }

/// Of pixel (x, 0), by `at`, with the error that is stated.
void expect_code(const Picture& p, int x, double linear, const std::string& what, double slack = 0.05) {
  const double got = double(p.value[std::size_t(x) * 3]) * 255, error = double(p.error[std::size_t(x) * 3]);
  EXPECT_LT(error, 0.5) << what;
  EXPECT_NEAR(got, code(linear), 4 * error + slack) << what;
}

TEST(ExactScene, TheLookOfEachPlaceInThePixel) {
  const Look film("vivid", "");
  const Ask ask{.width = 5, .height = 1, .tolerance = 0.25, .threads = kThreads};
  // A lamp's edge over a wall, through a third of the middle pixel; five pixels are 5 metres.
  World w;
  w.camera = {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 5}}, .perspective = false, .height = 1, .ev100 = std::log2(1 / 1.2)};
  w.bodies = {quad("wall", {}, {50, 0, 0}, {0, 50, 0}), quad("lamp", {25 - 0.5 + 2.0 / 3, 0, 1}, {25, 0, 0}, {0, 50, 0})};
  for (Body& b : w.bodies) b.color = {}, b.roughness = 1;
  w.bodies[0].emission = {0.05, 0.05, 0.05}, w.bodies[1].emission = {50, 50, 50};
  const double dark = filmed(0.05).x, white = filmed(50).x;
  {
    const Picture p = draw(Stage(w), film, ask);
    expect_code(p, 2, dark * 2 / 3 + white / 3, "an edge");
    expect_code(p, 0, dark, "beside it");
    EXPECT_NEAR(double(p.by_pixel[2 * 3]) * 255, code(filmed(0.05 * 2 / 3 + 50.0 / 3).x), 0.5);
    Ask old = ask;
    old.look_at = LookAt::Pixel;
    const Picture q = draw(Stage(w), film, old);
    expect_code(q, 2, filmed(0.05 * 2 / 3 + 50.0 / 3).x, "an edge, the pixel's light first");
    EXPECT_TRUE(q.by_pixel.empty());
  }
  // The lamp there for a quarter of the shutter, over what is not lit: as before a black wall where that is black, as a
  // quarter of the page covered where it is white, and between them by the colour.
  for (const double behind : {0.0, 0.3, 1.0}) {
    std::vector<std::unique_ptr<const Stage>> instants;
    for (int k = 0; k < 16; ++k) {
      World at = w;
      at.background = {behind, behind, behind};
      at.bodies.erase(at.bodies.begin());
      if (k % 4 != 1) at.bodies.clear();
      instants.push_back(std::make_unique<const Stage>(std::move(at)));
    }
    const Picture p = draw(instants, film, ask);
    const double o = 0.75 * behind, k = o / 0.75;
    expect_code(p, 4, o + (1 - k) * filmed(12.5).x + k * 0.25 * white, "crossing " + std::to_string(behind));
    expect_code(p, 0, behind, "nothing there");
  }
  // One that is half see-through and rests covers half, and one before what shines more than white leaves it its share.
  w.bodies.erase(w.bodies.begin()), w.bodies[0].opacity = 0.5, w.background = {0.4, 0.4, 0.4};
  expect_code(draw(Stage(w), film, ask), 4, 0.2 + 0.5 * white, "half see-through");
}

/// How much of a density there is at a place, and the sum of that along the line it is stated for, by its page.
double thick(const Density& d, const Vec& at) {
  using Kind = Density::Kind;
  if (d.kind == Kind::Haze) return d.height > 0 ? std::exp(-std::max(dot(at - d.place.at, unit(d.place.z)), 0.0) / d.height) : 1;
  const Vec p = d.place.inverse().point(at);
  const double r2 = dot(p, p), a = d.core, end = std::pow(1 - p.z * p.z, 3);
  const auto smooth = [](double u) { return u <= 0 ? 0 : u >= 1 ? 1 : u * u * (3 - 2 * u); };
  if (d.kind == Kind::Ball) return r2 < 1 ? std::pow(1 - r2, 2) : 0;
  if (d.kind == Kind::Halo) return r2 < 1 ? 1 / (r2 + a * a) * std::pow((1 - r2) / (1 + a * a), 3) : 0;
  if (p.z <= 0 || p.z >= 1) return 0;
  if (d.kind == Kind::Shaft) return smooth((1 - std::fabs(p.x)) / a) * smooth((1 - std::fabs(p.y)) / a) * end;
  const double wide = a + (1 - a) * p.z, v2 = (p.x * p.x + p.y * p.y) / (wide * wide);
  return v2 < 1 ? std::pow(1 - v2, 2) / (wide * wide) * end : 0;
}
double summed(const Density& d) {
  if (d.kind == Density::Kind::Haze) return 1;
  Density own = d;
  own.place = {};
  const double z = d.kind == Density::Kind::Ball || d.kind == Density::Kind::Halo ? 0 : 0.5;
  double sum = 0;
  constexpr int n = 200000;
  for (int i = 0; i < n; ++i) sum += thick(own, {(i + 0.5) / n * 2 - 1, 0, z}) * 2 / n;
  return sum;
}
double length_in(const Density& d, const Vec& way) { return d.kind == Density::Kind::Haze ? length(way) : length(d.place.inverse().direction(way)); }

TEST(ExactScene, TheAirAlongALine) {
  // Every kind, as light and as mist, lit and written, stretched, turned and across one another, before, between and behind
  // panes that are lit and that are not: against many small steps.
  const Frame turned(unit({0.4, -0.3, 0.8})), other(unit({-0.7, 0.2, 0.3}));
  using Kind = Density::Kind;
  const std::vector<Density> all = {
      {.kind = Kind::Ball, .place = {turned.x * 0.9, turned.y * 0.4, turned.z * 1.3, {0.1, 0, 0.3}}, .color = {2, 1, 0.5}, .amount = 1.5},
      {.kind = Kind::Ball, .place = {other.x, other.y * 0.7, other.z, {0, 0.2, -0.5}}, .covers = true, .color = {0.3, 0.6, 0.9}, .amount = 1.2},
      {.kind = Kind::Halo, .place = {turned.x, turned.y, turned.z, {-0.1, 0.05, -0.2}}, .color = {5, 4, 3}, .amount = 0.7, .core = 0.03},
      {.kind = Kind::Halo, .place = {other.x, other.y, other.z, {0.1, 0.1, 0.9}}, .display_referred = true, .color = {0.9, 0.5, 0.2}, .amount = 0.8, .core = 0.3},
      {.kind = Kind::Haze, .place = {turned.x * 3, turned.y * 3, turned.z * 3, {0, 0, -0.4}}, .covers = true, .color = {0.2, 0.3, 0.4}, .amount = 0.3, .height = 0.8},
      {.kind = Kind::Haze, .covers = true, .display_referred = true, .color = {0.7, 0.6, 0.5}, .amount = 0.1},
      {.kind = Kind::Cone, .place = {turned.x, turned.y, -turned.z * 2, {0.3, -0.2, 0.9}}, .color = {1, 2, 3}, .amount = 0.9, .core = 0.05},
      {.kind = Kind::Shaft, .place = {other.x * 0.5, other.y * 0.8, other.z * 2, {0.2, 0, -0.8}}, .color = {3, 2, 1}, .amount = 0.6, .core = 0.4},
      {.kind = Kind::Ball, .place = {{0.8, 0, 0}, {0, 0.8, 0}, {0, 0, 0.8}, {0, 0, 0.2}}, .covers = true, .display_referred = true, .color = {0.1, 0.9, 0.4}, .amount = 2},
      {.kind = Kind::Shaft, .place = {{0.6, 0, 0}, {0, 0.6, 0}, {0, 0, -1.5}, {0, 0.1, 1}}, .display_referred = true, .color = {0.2, 0.7, 1.5}, .amount = 0.9, .core = 1}};
  std::mt19937_64 random(8);
  std::uniform_real_distribution<double> u(-1, 1);
  for (int turn = 0; turn < 40; ++turn) {
    World w;
    w.camera = {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.3 * u(random), 0.3 * u(random), turn % 5 ? 3 : 0.1}}, .height = 0.5, .near = 0.05, .far = 7, .ev100 = std::log2(1 / 1.2) - 1};
    w.background = {0.3, 0.2, 0.6};
    if (turn < int(all.size())) w.air = {all[std::size_t(turn)]};
    else
      for (const Density& d : all)
        if (u(random) > -0.3) w.air.push_back(d);
    for (Density& d : w.air) d.place.at += Vec{u(random), u(random), u(random)} * 0.2;
    w.bodies = {pane(0.6, {0.5, 1, 2}, 0.3), pane(-0.1, {}, 0.4), pane(-0.9, {1, 0.2, 0.1}, turn % 2 ? 1 : 0.5)};
    w.bodies[1].display_referred = true, w.bodies[1].color = {0.8, 0.9, 0.1};
    const double x = 0.5 + 0.4 * u(random), y = 0.5 + 0.4 * u(random);
    const Vec along{(2 * x - 1) / 2 * 0.5, (1 - 2 * y) / 2 * 0.5, -1}, from = w.camera.place.at;
    constexpr int n = 200000;
    std::vector<double> scale;
    for (const Density& d : w.air) scale.push_back(length_in(d, along) / summed(d) * d.amount * 7 / n);
    double left = 1, through = 1;
    std::vector<Vec> glare(w.air.size());
    Vec display, scene, light, sent, veil, sends, shows, covers, veils;  // the last four: of the air so far, for all beyond
    const auto surface = [&](const Vec& emits, const Vec& color, bool is_lit, double opacity) {
      Vec open{1, 1, 1};
      for (const Vec& g : glare) open = open * (Vec{1, 1, 1} - Vec{std::min(g.x, 1.0), std::min(g.y, 1.0), std::min(g.z, 1.0)});
      const double much = left * opacity;
      display += (Vec{1, 1, 1} - open) * much + open * (shows + color * through) * much;
      scene += open * (covers + Vec{1, 1, 1} * (is_lit ? through : 0)) * much, light += open * (sends + emits * through) * much;
      left -= much;
    };
    std::size_t next = 0;
    for (int i = 0; i < n; ++i) {
      const double t = 7 * (i + 0.5) / n;
      while (next < 3 && from.z - t < w.bodies[next].shape->points[0].z) {
        const Body& b = w.bodies[next++];
        if (b.shape->points[0].z < from.z - 0.05) surface(b.display_referred ? Vec{} : b.emission, b.display_referred ? b.color : Vec{}, !b.display_referred, b.opacity);
      }
      double mist = 0;
      Vec lit, written;
      double lit_mist = 0;
      const Vec at = from + along * t;
      for (std::size_t k = 0; k < w.air.size(); ++k) {
        const Density& d = w.air[k];
        const double much = thick(d, at) * scale[k];
        if (d.covers) mist += much;
        if (d.display_referred && !d.covers) glare[k] += d.color * (much * through);
        else (d.display_referred ? written : lit) += d.color * much, lit_mist += d.covers && !d.display_referred ? much : 0;
      }
      const double step = through * (mist > 1e-9 ? (1 - std::exp(-mist)) / mist : 1);
      sends += lit * step, shows += written * step, covers += Vec{1, 1, 1} * (lit_mist * step), through *= std::exp(-mist);
    }
    surface({}, w.background, false, 1);
    light = light * w.camera.exposure();
    const Stage::Seen got = Stage(w).see(x, y, 1, Point(1, 0), {});
    for (int k = 0; k < 3; ++k) {
      EXPECT_NEAR(got.display[k], display[k], 2e-4) << turn << ", " << k;
      EXPECT_NEAR(got.scene[k], scene[k], 2e-4) << turn << ", " << k;
      EXPECT_NEAR(got.light[k], light[k], 5e-4 * (1 + light[k])) << turn << ", " << k;
    }
  }
}

TEST(ExactScene, AHazeThinnerThanItsWay) {
  // A haze that thins out by height over far less than the way through it, from the ground, from above it and from within: in
  // closed form.
  for (const double height : {0.01, 0.3, 1.0, 40.0})
    for (const double far : {7.0, 1000.0, 1e6})
      for (const double start : {-0.5, 0.0, 0.2, 30.0})
        for (const double up : {1.0, 0.3, 1e-3, -0.02, -1.0}) {
          const std::vector<Density> haze = {{.kind = Density::Kind::Haze, .covers = true, .amount = 0.3, .height = height}};
          Air air(haze, {{0, 0, start}, {std::sqrt(1 - up * up), 0, up}});
          air.to(far);
          // The metres that count, up to the height z along the way.
          const auto upto = [&](double z) { return (z < 0 ? z : height * -std::expm1(-z / height)) / up; };
          const double want = std::exp(-0.3 * (upto(start + up * far) - upto(start)));
          EXPECT_NEAR(air.through(), want, 1e-7) << height << " high, " << far << " far, from " << start << ", up " << up;
        }
}

/// Answers as a function here says, and keeps what it was told.
struct Says : Written {
  std::function<Answered(const Told&)> say;
  mutable std::mutex one;
  mutable std::vector<Told> told;
  explicit Says(std::function<Answered(const Told&)> say) : say(std::move(say)) {}
  Answered at(const Told& t) const override {
    const std::lock_guard<std::mutex> only(one);
    if (told.size() < 1u << 16) told.push_back(t);
    return say(t);
  }
};

TEST(ExactScene, WhatAShaderIsTold) {
  // The page's table, against the geometry worked out here by itself: a triangle with normals and two sets of coordinates, and a
  // formula, stretched, turned and mirrored, from a camera that is tilted and moved off, straight and in a mirror.
  std::mt19937_64 random(5);
  std::uniform_real_distribution<double> u(-1, 1);
  const auto any = [&] { return Vec{u(random), u(random), u(random)}; };
  for (int turn = 0; turn < 24; ++turn) {
    const bool formula = turn % 3 == 2, perspective = turn % 4 != 3, mirrors = turn % 5 == 4;
    Body b = quad("it", {}, {40, 0, 0}, {0, 40, 0});
    auto shape = std::make_shared<Shape>(*b.shape);
    if (formula) {
      struct Bowl : Formula {
        At at(double u, double v) const override { return {{u, v, 0.01 * u * v}, unit({-0.01 * v, -0.01 * u, 1})}; }
        std::array<Vec, 3> moves(double u, double v) const override { return {Vec{u, v, 0.01 * u * v}, Vec{1, 0, 0.01 * v}, Vec{0, 1, 0.01 * u}}; }
      };
      shape->points.clear(), shape->triangles.clear(), shape->domain = {-40, 40, 40, -40};
      constexpr int n = 40;
      for (int j = 0; j <= n; ++j)
        for (int i = 0; i <= n; ++i) shape->places.push_back({-40 + 80.0 * i / n, -40 + 80.0 * j / n});
      shape->formula = std::make_shared<Bowl>();
      for (const auto& p : shape->places) shape->points.push_back(shape->formula->at(p[0], p[1]).point);
      for (std::uint32_t j = 0; j < n; ++j)
        for (std::uint32_t i = 0; i < n; ++i) {
          const std::uint32_t a = j * (n + 1) + i;
          shape->triangles.push_back({a, a + 1, a + n + 2}), shape->triangles.push_back({a, a + n + 2, a + n + 1});
        }
    } else {
      for (int k = 0; k < 4; ++k) {
        shape->normals.push_back(Vec{0.3 * u(random), 0.3 * u(random), 1} * 2);
        for (auto& set : shape->uvs) set.push_back({u(random), u(random)});
        shape->tangents.push_back({1, 0.1 * k, 0}), shape->turns.push_back(-1), shape->colors.push_back({0.1 * k, 0.5, 1}), shape->alphas.push_back(0.2 * k), shape->values.push_back(k);
      }
    }
    b.shape = shape;
    const Frame f(unit(Vec{0.4, 0.2, 1} * 1.0 + any() * 0.3));
    b.place = {f.x * 1.5, f.y * (turn % 2 ? -0.7 : 0.7), f.z * 1.2, any() * 0.3};
    b.color = {0.3, 0.4, 0.5};
    const auto says = std::make_shared<Says>([](const Told& t) { return Answered{.base = {}, .light = {1, 1, 1}, .alone = true, .opacity = t.front ? 1.0 : 1.0}; });
    b.written = says;
    World w;
    const Frame look(unit(Vec{0.1, -0.2, turn % 7 ? 1.0 : -1.0} + any() * 0.2));
    w.camera = {.place = {look.x, look.y, look.z, look.z * 3 + any() * 0.2}, .perspective = perspective, .height = 0.8, .pixel = 1.0 / 100, .aperture = turn % 6 == 5 && perspective ? 0.1 : 0, .focus = 2, .shift = {0.1, -0.05}};
    w.steps = 1, w.bodies = {b};
    if (mirrors) {  // a polished pane between: what it shows is what an eye behind it would see
      w.bodies.push_back(quad("mirror", {}, {30, 0, 0}, {0, 30, 0}));
      w.bodies[1].place = {look.x, unit(look.y + look.z * 0.3), unit(look.z - look.y * 0.3), look.z * 2};
      w.bodies[1].metalness = 1, w.bodies[1].roughness = 0, w.bodies[1].color = {1, 1, 1};
      w.bodies[0].place.at = look.z * 5 + look.y * 1.5;
    }
    const double x = 0.5 + 0.3 * u(random), y = 0.5 + 0.3 * u(random);
    Stage(w).see(x, y, 1.5, Point(turn, 0), {.ways = 1, .mirrored = 1});
    ASSERT_FALSE(says->told.empty()) << turn;
    const Told& t = says->told.back();
    const Place into = b.place.inverse(), back{into.x, into.y, into.z, -into.direction(w.bodies[0].place.at)};
    EXPECT_LT(length(t.own - back.point(t.at)), 1e-9) << turn;
    EXPECT_NEAR(length(t.to_eye), 1, 1e-12);
    EXPECT_GT(dot(t.flat, t.to_eye), 0) << turn;
    EXPECT_GT(dot(t.normal, t.flat), 0) << turn;
    EXPECT_NEAR(length(t.normal), 1, 1e-12);
    // A step lies in the plane, and 1024 of them are a pixel of the picture to the right, or below.
    EXPECT_LT(std::fabs(dot(t.at_x, t.flat)) + std::fabs(dot(t.at_y, t.flat)), 1e-12);
    if (!mirrors) {
      const auto seen = [&](const Vec& p) -> Pair {
        const Vec to = p - w.camera.place.at;
        const double depth = perspective ? -dot(to, w.camera.place.z) : 1;
        return {dot(to, w.camera.place.x) / depth / 0.8 * 100, -dot(to, w.camera.place.y) / depth / 0.8 * 100};
      };
      const Pair here = seen(t.at), right = seen(t.at + t.at_x), below = seen(t.at + t.at_y);
      EXPECT_NEAR((right.a - here.a) * 1024, 1, 1e-6) << turn;
      EXPECT_NEAR((right.b - here.b) * 1024, 0, 1e-6) << turn;
      EXPECT_NEAR((below.a - here.a) * 1024, 0, 1e-6) << turn;
      EXPECT_NEAR((below.b - here.b) * 1024, 1, 1e-6) << turn;
      EXPECT_NEAR(t.frame, perspective ? -dot(t.at - w.camera.place.at, w.camera.place.z) * 0.8 : 0.8, 1e-9) << turn;
      if (!(w.camera.aperture > 0) && perspective) EXPECT_LT(length(t.to_eye - unit(w.camera.place.at - t.at)), 5e-3);  // it is met on a chord
    } else if (perspective) {
      const Vec& z = w.bodies[1].place.z;
      const Vec eye = w.camera.place.at - z * (2 * dot(w.camera.place.at - w.bodies[1].place.at, z));  // its image
      EXPECT_NEAR(t.frame, length(t.at - eye) * 0.8, 0.02) << turn;  // the mirror's lobe has a little width
    }
    EXPECT_EQ(t.base, (Vec{0.3, 0.4, 0.5}));
    // What the corners hold goes on by the same shares: at a place a step on it is what the step says, to its square.
    const auto held = [&](const Vec& own) {
      struct {
        Vec n;
        std::array<double, 2> uv, uv2;
      } out{};
      if (formula) out.n = shape->formula->at(own.x, own.y).normal, out.uv = {(own.x + 40) / 80, (own.y - 40) / -80};
      else {
        const bool upper = own.y > own.x;
        const std::array<std::size_t, 3> c = upper ? std::array<std::size_t, 3>{0, 2, 3} : std::array<std::size_t, 3>{0, 1, 2};
        const double p = (own.x + 40) / 80, q = (own.y + 40) / 80;
        const std::array<double, 3> k = upper ? std::array<double, 3>{1 - q, p, q - p} : std::array<double, 3>{1 - p, p - q, q};
        for (std::size_t i = 0; i < 3; ++i) {
          out.n += shape->normals[c[i]] * k[i];
          for (std::size_t j = 0; j < 2; ++j) out.uv[j] += shape->uvs[0][c[i]][j] * k[i], out.uv2[j] += shape->uvs[1][c[i]][j] * k[i];
        }
      }
      const Vec n = unit(b.place.normal(out.n));
      out.n = dot(n, t.normal) < 0 ? -n : n;
      return out;
    };
    const auto at = held(t.own), right = held(t.own + t.own_x), below = held(t.own + t.own_y);
    EXPECT_LT(length(at.n - t.normal), 1e-9) << turn;
    const double small = 1e-7;
    EXPECT_LT(length(right.n - at.n - t.normal_x), small) << turn;
    EXPECT_LT(length(below.n - at.n - t.normal_y), small) << turn;
    for (std::size_t k = 0; k < 2; ++k) {
      EXPECT_NEAR(at.uv[k], t.uv[0][k], 1e-9) << turn;
      EXPECT_NEAR(at.uv2[k], t.uv[1][k], 1e-9) << turn;
      EXPECT_NEAR(right.uv[k] - at.uv[k], t.uv_x[0][k], small) << turn;
      EXPECT_NEAR(below.uv2[k] - at.uv2[k], t.uv_y[1][k], small) << turn;
    }
    EXPECT_EQ(t.hand, formula ? 0 : turn % 2 ? 1 : -1);
    if (formula) {
      EXPECT_EQ(t.color, (Vec{1, 1, 1}));
      EXPECT_EQ(t.value, 0);
    }
  }
}

TEST(ExactScene, WhatAShaderAnswers) {
  // Each part of an answer by the page: held to its range, a normal turned back towards the eye, slopes that widen the lobe, the
  // light from all round held back and no lamp's, a share of the opacity, and light alone.
  const Vec v = unit({0.3, -0.4, 0.9}), l = unit({-0.5, 0.2, 0.8});
  const auto drawn = [&](const Answered& a, bool lamp, bool sky, double opacity = 1) {
    World w;
    w.bodies = {floor_of({{0.5, 0.5, 0.5}, 0, 1})};
    w.bodies[0].opacity = opacity, w.bodies[0].written = std::make_shared<Says>([a](const Told&) { return a; });
    if (lamp) w.lamps = {{.to = l, .lux = 2}};
    if (sky) w.sky = {{0.3, 0.3, 0.3}, {0.3, 0.3, 0.3}, {0.3, 0.3, 0.3}};
    w.camera = looking(v, 1e-6), w.background = {0.1, 0.2, 0.3};
    return w;
  };
  const auto plain = [&](const Paper& p, double lux, double sky) {
    World w;
    w.bodies = {floor_of(p)}, w.camera = looking(v, 1e-6);
    if (lux > 0) w.lamps = {{.to = l, .lux = lux}};
    w.sky = {{sky, sky, sky}, {sky, sky, sky}, {sky, sky, sky}};
    return w;
  };
  const auto same = [](const World& a, const World& b, const char* what, double within = 0.3) {
    const Vec x = one_code(a), y = one_code(b);
    EXPECT_LT(largest(x - y), within) << what << ": " << x.x << " " << x.y << " " << x.z << ", wants " << y.x << " " << y.y << " " << y.z;
  };
  same(drawn({.base = {0.8, 0.3, 0.1}, .metalness = 0.4, .roughness = 0.3}, true, false), plain({{0.8, 0.3, 0.1}, 0.4, 0.3}, 2, 0), "a gloss under a lamp", 2e-3);
  same(drawn({.base = {0.8, 0.3, 0.1}, .metalness = -1, .roughness = 7}, true, true), plain({{0.8, 0.3, 0.1}, 0, 1}, 2, 0.3), "held to its range");
  same(drawn({.base = {0.8, 0.3, 0.1}, .roughness = 0.4, .normal = Vec{0, 0, 3}, .spread = 0.03}, true, false),
       plain({{0.8, 0.3, 0.1}, 0, std::sqrt(std::sqrt(0.4 * 0.4 * 0.4 * 0.4 + 0.03))}, 2, 0), "slopes that spread", 2e-3);
  World dull = drawn({.base = {0.8, 0.3, 0.1}, .roughness = 0.3}, true, false);
  dull.bodies[0].specular = 0;
  expect_code(one_code(dull), Vec{0.8, 0.3, 0.1} * (2 * l.z / kPi), "the surface's own Specular", 1e-3);
  World dark = plain({{0.8, 0.3, 0.1}, 0, 1}, 0, 0.3 * 0.25);
  same(drawn({.base = {0.8, 0.3, 0.1}, .shaded = 0.25}, false, true), dark, "a quarter of the sky");
  same(drawn({.base = {0.8, 0.3, 0.1}, .shaded = 0.25}, true, false), plain({{0.8, 0.3, 0.1}, 0, 1}, 2, 0), "a lamp is not held back", 2e-3);
  const Vec light{0.2, 0.05, 0.4}, ground{0.1, 0.2, 0.3};
  expect_code(one_code(drawn({.base = {1, 1, 1}, .light = light, .alone = true}, true, true)), light, "light alone", 1e-4);
  expect_code(one_code(drawn({.base = {}, .light = light, .opacity = 0.5, .alone = true}, true, true, 0.8)), light * 0.4 + ground * 0.6, "seen through", 0.01);
  // With all the light it is asked along each way as by the eye: what it sends out lights a floor under it, light alone or not,
  // and a lit one's own light comes back from it.
  const Paper floor{{0.6, 0.5, 0.3}, 0, 0.6};
  for (const bool alone : {true, false}) {
    World w;
    w.all_light = true, w.camera = looking(v, 1e-6);
    w.bodies = {floor_of(floor), quad("ceiling", {0, 0, 1}, {1e4, 0, 0}, {0, 1e4, 0})};
    w.bodies[0].specular = 0, w.surfaces = Surfaces::Matte;
    w.bodies[1].written = std::make_shared<Says>([=](const Told& t) { return Answered{.base = t.to_eye.z < 0 ? Vec{0.5, 0.5, 0.5} : Vec{}, .light = {0.1, 0.1, 0.1}, .alone = alone}; });
    const auto comes = [&](double c) { return alone ? 0.1 * c : 0.1 * c / (1 - 0.5 * c); };
    expect_everywhere(w, {comes(floor.color.x), comes(floor.color.y), comes(floor.color.z)}, alone ? "a ceiling of light alone" : "a ceiling that sends on too", 0.05);
  }
  // Matte under a lamp the cosine to the normal is all there is: turned back in the plane of itself and the way to the eye.
  for (const Vec& n : {Vec{0.2, 0.1, 1}, Vec{-3, 4, -1}, v * -2.0 + Vec{0.1, 0, 0}, v * -1.0}) {
    World w = drawn({.base = {0.8, 0.3, 0.1}, .normal = n}, true, false);
    w.surfaces = Surfaces::Matte;
    Vec to = unit(n);
    if (dot(to, v) < 0.01) {
      const Vec beside = to - v * dot(to, v);
      to = length(beside) > 1e-9 ? v * 0.01 + unit(beside) * std::sqrt(1 - 1e-4) : v;
      EXPECT_NEAR(dot(to, v), length(beside) > 1e-9 ? 0.01 : 1, 1e-12);
    }
    expect_code(one_code(w), Vec{0.8, 0.3, 0.1} * (2 / kPi * std::max(dot(to, l), 0.0)), "another normal", 0.01);
  }
}

/// A painted surface that shows what a function here says of what arrives, and keeps the last it was told.
struct Paints : Written {
  std::function<Shown(const Told&, const Arriving&)> say;
  mutable std::mutex one;
  mutable Arriving told;
  explicit Paints(std::function<Shown(const Told&, const Arriving&)> say) : say(std::move(say)) {}
  Answered at(const Told&) const override { throw std::runtime_error("a painted surface has no matter"); }
  bool painted() const override { return true; }
  Shown shown(const Told& t, const Arriving& a) const override {
    const std::lock_guard<std::mutex> only(one);
    told = a;
    return say(t, a);
  }
};

TEST(ExactScene, WhatArrivesAtAPaintedSurface) {
  // A panel straight above, which a sheet hides by half, and beside it a wide sun and a ball that aren't named; from the lit side,
  // and from below, where the light is on its back.
  const auto near_ = [](const Vec& got, const Vec& want, double within, const std::string& what) {
    EXPECT_LT(largest(got - want), within * (1e-3 + largest(want))) << what << ": " << got.x << " " << got.y << " " << got.z << ", wants " << want.x << " " << want.y << " " << want.z;
  };
  for (const Primaries primaries : {Primaries::Srgb, Primaries::Rec2020})
    for (const double side : {1.0, -1.0}) {
      World w;
      w.primaries = primaries;
      const auto light = [&](const Vec& c) { return lit_in(primaries, c); };
      const Vec warm{1, 0.7, 0.4}, blue{0.3, 0.5, 1}, sky{0.2, 0.3, 0.5};
      Lamp panel{.kind = Lamp::Kind::Panel, .color = light(warm), .middle = {0, 0, 2}, .right = {1.5, 0, 0}, .up = {0, 1, 0}, .way = {0, 0, -1}, .lumens = 10};
      Lamp sun{.color = light(blue), .to = slanted(40, 2), .lux = 0.8, .across = 0.3}, ball{.kind = Lamp::Kind::Ball, .color = light(warm), .middle = {-1, -1, 1}, .lumens = 6, .radius = 0.2};
      Lamp elsewhere{.lights = {.all = false, .bodies = {1}}, .to = {0, 0, 1}, .lux = 5};
      ball.diffuse = 0.5, ball.specular = 3;
      w.lamps = {sun, panel, ball, elsewhere};
      const Paper p{{0.6, 0.5, 0.3}, 0.2, 0.4};
      w.bodies = {floor_of(p), quad("sheet", {0.5, 0, 1}, {0.5, 0, 0}, {0, 0.4, 0})};
      const auto paints = std::make_shared<Paints>([](const Told&, const Arriving& a) { return Shown{Vec{1, 1, 1} * (a.lamps[0].arrives * a.lamps[0].arrives)}; });
      w.bodies[0].written = paints, w.bodies[0].told_of = {1, 3, ~0u};
      w.sky = {light(sky), light(sky), light(sky)}, w.fill.radiance = light({0.05, 0.05, 0.05}), w.fill.reach = 1e-9;
      const Vec v = {slanted(30).x, slanted(30).y, slanted(30).z * side};
      w.camera = looking(v, 1e-6);
      const std::string what = std::string(side > 0 ? "lit" : "from below") + (primaries == Primaries::Srgb ? "" : ", in wider primaries");
      expect_code(one_code(w), {0.25, 0.25, 0.25}, what, 0.6);
      const Arriving a = paints->told;
      EXPECT_NEAR(a.lamps[0].arrives, 0.5, 0.01) << what;
      EXPECT_NEAR(a.lamps[0].facing, side, 1e-12) << what;
      near_(a.lamps[0].to, {0, 0, 1}, 1e-6, what);
      double falls = 0;  // on what is square to it
      constexpr int n = 400;
      for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j) {
          const Vec q{((i + 0.5) / n - 0.5) * 1.5, (j + 0.5) / n - 0.5, 2};
          falls += 10 / (kPi * 1.5) * (1.5 / (n * n)) * std::pow(q.z, 2) / std::pow(dot(q, q), 2);
        }
      near_(a.lamps[0].light, warm * (falls / kPi), 1e-3, what + ", the panel's light");
      for (const std::size_t none : {1, 2, 3}) {
        EXPECT_EQ(a.lamps[none].arrives, 0) << what;
        EXPECT_EQ(a.lamps[none].facing, -1) << what;
        near_(a.lamps[none].light, {}, 1e-12, what), near_(a.lamps[none].to, {0, 0, -side}, 1e-12, what);
      }
      const double d2 = 3, from_ball = 0.5 * 6 / (4 * kPi * d2), cos_ball = 1 / std::sqrt(3.0);
      const double strongest = std::max({luminance(warm) * falls, luminance(blue) * 0.8, luminance(warm) * from_ball});
      near_(a.unshaded, blue * (0.8 / kPi) + warm * (from_ball / kPi), 1e-6, what + ", unshaded");
      near_(a.around, (sky + Vec{0.05, 0.05, 0.05}) * (side > 0 ? 1 : 1), side > 0 ? 0.35 : 1e-9, what + ", from all round");
      if (side < 0) {
        EXPECT_NEAR(a.together, 0, 1e-12) << what;
        near_(a.rest, {}, 1e-12, what), near_(a.highlight, {}, 1e-12, what);
        EXPECT_NEAR(a.open, 1, 1e-12);
        continue;
      }
      const Vec rest = blue * (0.8 * slanted(40, 2).z / kPi) + warm * (from_ball * cos_ball / kPi);
      near_(a.rest, rest, 0.01, what + ", the rest");
      EXPECT_NEAR(a.together, (luminance(rest) * kPi + luminance(warm) * falls * 0.5) / strongest, 0.01) << what;
      // What it mirrors of them all, as the light page's surface does with no matte part.
      auto gloss = p.answer(v);
      gloss.matte = {};
      if (primaries == Primaries::Srgb) {
        Vec want;
        const Frame disc(sun.to);
        const double whole = 1 - std::cos(0.15);
        for (int i = 0; i < n; ++i)
          for (int j = 0; j < n; ++j) {
            const double c = (i + 0.5) / n * whole, s = std::sqrt(c * (2 - c)), turn = 2 * kPi * (j + 0.5) / n;
            want += p.sent(gloss, v, disc.out({s * std::cos(turn), s * std::sin(turn), 1 - c})) * blue * (0.8 / std::pow(std::sin(0.15), 2) * 2 * whole / (n * n));
            const Vec q{-(i + 0.5) / n * 0.75, (j + 0.5) / n - 0.5, 2};  // the half that no sheet hides
            want += p.sent(gloss, v, unit(q)) * warm * (10 / (kPi * 1.5) * 0.75 / (n * n) * q.z / std::pow(length(q), 3));
          }
        over_ball(ball, {}, [&](const Vec& l, double solid) { want += p.sent(gloss, v, l) * warm * (3 * 6 / (4 * kPi * kPi * 0.04) * solid); });
        near_(a.highlight, want, 0.03, what + ", the highlight");
        EXPECT_NEAR(a.shine, luminance(want) / std::max({luminance(warm) * falls, luminance(blue) * 0.8, luminance(warm) * from_ball * 6}), 0.03 * a.shine);
      }
    }
  // A wall hides half of all round, and one of the sky's two sides of light; shown it is a colour that no look and no exposure
  // changes, as light it is the scene's.
  World w;
  w.bodies = {floor_of({{0.6, 0.5, 0.3}, 0, 1}), quad("wall", {0.01, 0, 0}, {0, 1e4, 0}, {0, 0, 1e4})};
  w.sky = {{0.4, 0.2, 0.1}, {0.4, 0.2, 0.1}, {}};
  const auto paints = [&](std::function<Shown(const Told&, const Arriving&)> say) { w.bodies[0].written = std::make_shared<Paints>(std::move(say)); };
  w.camera = looking(slanted(20, kPi), 1e-6), w.camera.ev100 = 2;
  paints([](const Told&, const Arriving& a) { return Shown{{a.open, a.around.x, a.around.y}}; });
  for (const char* look : {"none", "vivid"}) expect_code(one_code(w, look), {0.5, 0.2, 0.1}, "half of all round", 0.6);
  paints([](const Told&, const Arriving& a) { return Shown{a.around, true}; });
  expect_code(one_code(w), Vec{0.2, 0.1, 0.05} * (1 / 4.8), "as light", 0.6);
  w.background = {0.5, 0.5, 0.5}, w.bodies.pop_back();
  paints([](const Told&, const Arriving&) { return Shown{{0.1, 0.2, 0.3}, false, 0.25}; });
  expect_code(one_code(w), Vec{0.1, 0.2, 0.3} * 0.25 + w.background * 0.75, "seen through");
  // A drawn edge in a half shadow stands where so much arrives: over a view that is even about it, half is dark.
  World edge;
  edge.bodies = {floor_of({{0.6, 0.5, 0.3}, 0, 1}), quad("half", {50, 0, 1}, {50, 0, 0}, {0, 50, 0})};
  edge.lamps = {{.to = {0, 0, 1}, .lux = 1, .across = 0.2}};
  edge.bodies[0].told_of = {0};
  edge.bodies[0].written = std::make_shared<Paints>([](const Told&, const Arriving& a) { return a.lamps[0].arrives >= 0.5 ? Shown{{1, 1, 1}} : Shown{}; });
  edge.camera = looking({0, 0, 1}, 0.1);
  expect_code(one_code(edge), {0.5, 0.5, 0.5}, "a drawn edge", 1.5);
  // The rays that ask what arrives leave the ray that met it as it is: a painted ball that a cutter opens, in light from all round.
  {
    World c;
    Body sheet = quad("low", {0, 0, -1}, {1, 0, 0}, {0, 1, 0}), high = quad("high", {}, {1, 0, 0}, {0, 1, 0}), other = quad("other", {0, 0, 0.5}, {1, 0, 0}, {0, 1, 0});
    c.cutters = {{.shape = Cutter::Shape::HalfSpace, .place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 0.2}}}};
    sheet.color = {0.1, 0.6, 0.2}, sheet.display_referred = true;
    high.written = std::make_shared<Paints>([](const Told&, const Arriving& a) { return Shown{{a.open, 0, 0}, false, 0.5}; });
    high.cut_by = sheet.cut_by = other.cut_by = {0};
    c.bodies = {sheet, high, other}, c.sky = {{1, 1, 1}, {1, 1, 1}, {1, 1, 1}};
    c.camera = looking({0, 0, 1}, 1e-6), c.camera.place.at.z = 2;
    expect_code(one_code(c), Vec{1, 0, 0} * 0.5 + sheet.color * 0.5, "a painted sheet among what is cut", 0.6);
  }
  // In a mirror, and where light goes on from it, it is matte in its own colour.
  World m;
  m.bodies = {floor_of({{0.9, 0.9, 0.9}, 1, 0.3}), quad("wall", {0, 1, 1}, {3, 0, 0}, {0, 0, 1})};
  m.bodies[1].color = {0.7, 0.4, 0.2}, m.bodies[1].roughness = 1, m.bodies[1].specular = 0;
  m.lamps = {{.to = unit({0.2, -1, 1}), .lux = 1}}, m.camera = looking(unit({0, -1, 1}), 1e-6);
  for (const bool all : {false, true}) {
    m.all_light = all, m.steps = all ? 0 : 1, m.bodies[1].written = nullptr;
    const Picture plain = draw(Stage(m, kThreads), Look("none", ""), {.width = 4, .height = 4, .tolerance = 0.1, .threads = kThreads});
    m.bodies[1].written = std::make_shared<Paints>([](const Told&, const Arriving&) { return Shown{{0, 1, 0}}; });
    const Picture painted = draw(Stage(m, kThreads), Look("none", ""), {.width = 4, .height = 4, .tolerance = 0.1, .threads = kThreads});
    for (std::size_t i = 0; i < 48; ++i) EXPECT_NEAR(double(plain.value[i]), double(painted.value[i]), 3e-3) << i;
  }
}

TEST(ExactScene, AnAuthorsCode) {
  // The author's Slang and the module as they stand, run here: every kind of value arrives, images are read as the light page
  // reads them, the material's functions hold what they are given, and what cannot be made is refused with slangc's words.
  std::ifstream file(PALLADION_PACKAGE_MODULE);
  const std::string module{std::istreambuf_iterator<char>(file), {}};
  const bool counted = module.find("float steps;") != std::string::npos;  // else none may ask how wide a pixel is
  std::string text = R"(
import palladion.shader;
import parts.more;
struct Tells : ISurfaceMaterial {
    struct Params { float one; float3 three; float2x3 rows; float2 pairs[3]; int whole; uint many; bool yes; Tex2D picture; Tex2D colours; Sampler way; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        const int which = int(at.value + 0.5);
        if (which == 0) return Material.lightOnly(float3(p.one, p.rows[1].z, p.pairs[2].y));
        if (which == 1) return Material.lightOnly(p.three + p.rows[0]);
        if (which == 2) return Material.lightOnly(float3(p.whole, p.many, p.yes ? 1.0 : 0.0));
        if (which == 3) return Material.lightOnly(at.sample(p.picture, p.way).xyz);
        if (which == 4) return Material.lightOnly(at.sample(p.colours, p.way).xyz);
        if (which == 5) return metalRough(float3(2.0, 0.5, -1.0), 3.0, -1.0).emitting(float3(-1.0, 2.0, 3.0)).occluded(1.5).withOpacity(-0.5);
        if (which == 6) return metalRough(0.5, 0.0, 1.0).withNormal(float3(0.0, 0.0, 2.0), 0.25);
        if (which == 7) return Material.lightOnly(float3(at.pixel, at.frame, at.front ? 1.0 : 0.0));
        return Material.lightOnly(twice(at.position) + at.toEye);
    }
};
)";
  if (!counted) {
    EXPECT_THROW(Code(module, {{"tells.slang", text}}, "Tells", {}), std::runtime_error);
    text.replace(text.find("at.pixel"), 8, "0.0");
  }
  const std::vector<Code::File> files = {{"tells.slang", text}, {"parts/more.slang", "public float3 twice(float3 v) { return 2.0 * v; }\n"}};
  using Type = Code::Field::Type;
  const Code code(module, files, "Tells",
                  {{Type::Float, "one", 1, 1}, {Type::Float, "three", 3, 1}, {Type::Float, "rows", 3, 2}, {Type::Float, "pairs", 2, 3}, {Type::Int, "whole", 1, 1}, {Type::Uint, "many", 1, 1},
                   {Type::Bool, "yes", 1, 1}, {Type::Texture, "picture", 4, 1}, {Type::Texture, "colours", 4, 1}, {Type::Sampler, "way", 1, 1}});
  auto image = std::make_shared<Image>(Image{5, 3, {}});
  for (int k = 0; k < 60; ++k) image->texels.push_back(std::uint8_t((k * 73 + 11) % 256));
  const std::vector<double> numbers = {0.25, 1, 2, 3, 10, 20, 30, 40, 50, 60, 1, 2, 3, 4, 5, 6, -7.4, 8.6, 1};
  using Wrap = Code::Sampler::Wrap;
  const auto ask = [&](const Written& of, double which, Told t = {}) {
    t.value = which;
    return of.at(t);
  };
  const auto plain = code.with({numbers, {{image, false}, {image, true}}, {{}}});
  EXPECT_EQ(ask(*plain, 0).light, (Vec{0.25, 60, 6}));
  EXPECT_EQ(ask(*plain, 1).light, (Vec{11, 22, 33}));
  EXPECT_EQ(ask(*plain, 2).light, (Vec{-7, 9, 1}));
  EXPECT_TRUE(ask(*plain, 0).alone);
  const Answered held = ask(*plain, 5), bent = ask(*plain, 6);
  // Its colours are held to their range by the module or, once they are light's, here.
  EXPECT_EQ((Vec{std::min(held.base.x, 1.0), held.base.y, std::max(held.base.z, 0.0)}), (Vec{1, 0.5, 0}));
  EXPECT_EQ((Vec{std::max(held.light.x, 0.0), held.light.y, held.light.z}), (Vec{0, 2, 3}));
  EXPECT_EQ((std::array{held.metalness, held.roughness, held.shaded, held.opacity}), (std::array{1.0, 0.0, 1.0, 0.0}));
  EXPECT_FALSE(held.normal || held.alone);
  ASSERT_TRUE(bent.normal);
  EXPECT_EQ(unit(*bent.normal), (Vec{0, 0, 1}));
  EXPECT_EQ(bent.spread, 0.25);
  Told place{.at = {1, 2, 3}, .at_x = {0, 3e-5, 4e-5}, .at_y = {1e-5, 0, 0}, .to_eye = {0, 0, 1}, .front = false, .frame = 1.5};
  EXPECT_EQ(ask(*plain, 8, place).light, (Vec{2, 4, 7}));
  EXPECT_LT(largest(ask(*plain, 7, place).light - Vec{counted ? 5e-5 * 1024 : 0, 1.5, 0}), 1e-8);
  std::mt19937_64 random(9);
  std::uniform_real_distribution<double> u(-2, 3);
  for (const bool smooth : {true, false})
    for (const Wrap wu : {Wrap::Clamp, Wrap::Repeat, Wrap::Mirror})
      for (const Wrap wv : {Wrap::Clamp, Wrap::Repeat, Wrap::Mirror}) {
        const auto of = [](Wrap w) { return w == Wrap::Clamp ? SurfaceImage::Wrap::Pad : w == Wrap::Repeat ? SurfaceImage::Wrap::Repeat : SurfaceImage::Wrap::Reflect; };
        const auto read = code.with({numbers, {{image, false}, {image, true}}, {{smooth, wu, wv}}});
        SurfaceImage page{.kind = SurfaceImage::Kind::Color, .wrap_u = of(wu), .wrap_v = of(wv), .image = image, .nearest = !smooth};
        for (int k = 0; k < 40; ++k) {
          Told t;
          t.uv[0] = {double(float(u(random))), double(float(u(random)))};
          const auto light = page.at(t.uv[0][0], t.uv[0][1]);
          EXPECT_LT(largest(ask(*read, 4, t).light - Vec{light[0], light[1], light[2]}), 1e-5) << t.uv[0][0] << ", " << t.uv[0][1];
          page.kind = SurfaceImage::Kind::Occlusion;
          const auto number = page.at(t.uv[0][0], t.uv[0][1]);
          page.kind = SurfaceImage::Kind::Color;
          EXPECT_LT(largest(ask(*read, 3, t).light - Vec{number[0], number[1], number[2]}), 1e-5);
        }
      }
  try {
    Code(module, {{"bad.slang", "import palladion.shader;\nstruct Bad : ISurfaceMaterial { struct Params {}; static const uint reads = 0u; static Material eval(Params p, MaterialPoint at) { return nothing; } };"}}, "Bad", {});
    ADD_FAILURE() << "a shader that is none";
  } catch (const std::runtime_error& e) {
    EXPECT_NE(std::string(e.what()).find("nothing"), std::string::npos) << e.what();
  }
  EXPECT_THROW(Code("module shader;", files, "Tells", {}), std::runtime_error);
  // One that is painted: all that arrives comes to its field, and each kind of answer back.
  const Code painter(module, {{"paints.slang", R"(
import palladion.shader;
struct Paints : IPaintedSurface {
    struct Params { float edge; };
    static const uint reads = 0u;
    static const uint lamps = 2u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const int which = int(at.value + 0.5);
        if (which == 0) return shown(float3(light.lamps[0].arrives.value, light.lamps[1].facing.value, light.lamps[1].lit.value));
        if (which == 1) return asLight(light.lamps[1].light + light.lamps[0].toLamp);
        if (which == 2) return shown(float3(light.together.value, light.open.value, light.shine.value)).withOpacity(0.25);
        if (which == 3) return asLight(light.around + light.rest * 100.0).withOpacity(3.0);
        if (which == 4) return asLight(light.highlight + light.unshaded * 100.0);
        return shown(float3(step(light.lamps[0].arrives, p.edge, 0.0), step(light.lamps[0].arrives, p.edge, 0.5), 0.0));
    }
};
)"}}, "Paints", {{Type::Float, "edge", 1, 1}}, Code::Kind::Painted);
  const auto paints = painter.with({{0.4}, {}, {}});
  EXPECT_TRUE(paints->painted() && !plain->painted());
  Arriving a{.together = 0.5, .open = 0.125, .shine = 3, .around = {1, 2, 3}, .rest = {4, 5, 6}, .highlight = {7, 8, 9}, .unshaded = {10, 11, 12}};
  a.lamps[0] = {0.5, 0.75, {13, 14, 15}, {0, 0.5, 0.25}}, a.lamps[1] = {0.5, 0.25, {16, 17, 18}, {1, 0, 0}};
  const auto told = [&](double which) {
    Told t;
    t.value = which;
    return paints->shown(t, a);
  };
  const auto is = [](const Shown& s, const Vec& color, bool light, double opacity) { return largest(s.color - color) < 1e-4 && s.light == light && s.opacity == opacity; };
  EXPECT_TRUE(is(told(0), {0.5, 0.25, 0.125}, false, 1));
  EXPECT_TRUE(is(told(1), {16, 17.5, 18.25}, true, 1));
  EXPECT_TRUE(is(told(2), {0.5, 0.125, 3}, false, 0.25));
  EXPECT_TRUE(is(told(3), {401, 502, 603}, true, 1));
  EXPECT_TRUE(is(told(4), {1007, 1108, 1209}, true, 1));
  const double part = (0.5 - 0.15) / 0.5;  // smoothstep over .15 to .65
  EXPECT_TRUE(is(told(5), {1, part * part * (3 - 2 * part), 0}, false, 1));
}

/// The module as the package's shaders import it.
std::string shader_module() {
  std::ifstream file(PALLADION_PACKAGE_MODULE);
  return {std::istreambuf_iterator<char>(file), {}};
}

TEST(ExactScene, WhatAnEffectMakesOfAFrame) {
  using Kind = Code::Kind;
  using Type = Code::Field::Type;
  const std::string module = shader_module(), import = "import palladion.shader;\n";
  Pixels frame{.width = 5, .height = 3, .rgba = {}};
  for (unsigned y = 0; y < 3; ++y)
    for (unsigned x = 0; x < 5; ++x) frame.rgba.insert(frame.rgba.end(), {float(x) + 10 * float(y), -0.5f, 3.25f, 1.0f});
  const auto red = [](const Pixels& p, unsigned x, unsigned y, unsigned k = 0) { return double(p.rgba[(std::size_t(y) * p.width + x) * 4 + k]); };
  // From its own colour: its place in the frame's units, y up, a pixel's side, and its alpha is what it answers.
  const Code own(module, {{"e.slang", import + "struct Own : IFrameEffect { struct Params { float a; }; static float4 eval(Params p, FramePoint at, float4 colour, uint seed) "
                                              "{ return float4(at.position, colour.r * p.a + at.step, colour.a * 0.25 + float(at.extent.x)); } };"}}, "Own", {{Type::Float, "a", 1, 1}}, Kind::Frame);
  const Pixels at = own.over({{2}, {}, {}, {}}, 1, frame, 6, 0, 2);
  EXPECT_FLOAT_EQ(red(at, 0, 0, 0), -4); EXPECT_FLOAT_EQ(red(at, 0, 0, 1), 2); EXPECT_FLOAT_EQ(red(at, 4, 2, 1), -2);
  EXPECT_FLOAT_EQ(red(at, 3, 1, 2), 28); EXPECT_FLOAT_EQ(red(at, 3, 1, 3), 5.25);
  // From those round it: no farther than its reach, and then no farther than the frame.
  const Code round(module, {{"e.slang", import + "struct Round : IFrameFilter { struct Params { int far; }; static float4 eval(Params p, FramePoint at, FrameIn frame, uint seed) "
                                                "{ return float4(frame.load(int2(p.far, 0)).r, frame.load(int2(0, -p.far)).r, frame.load(int2(0)).gb); } };"}}, "Round", {{Type::Int, "far", 1, 1}}, Kind::FrameFilter);
  const Pixels near = round.over({{3}, {}, {}, {}}, 1, frame, 6, 2, 2);
  EXPECT_EQ(red(near, 0, 1), 12); EXPECT_EQ(red(near, 4, 1), 14); EXPECT_EQ(red(near, 1, 2, 1), 1); EXPECT_EQ(red(near, 1, 0, 1), 1); EXPECT_EQ(red(near, 2, 2, 2), -0.5); EXPECT_EQ(red(near, 2, 2, 3), 3.25);
  // In several passes: the first is given the frame itself, each the one before, and all the frame; the last colour goes out as it is.
  const std::string several = import + "struct Adds : IFramePasses, IPassSize { struct Params { float a; Sampler way; }; static int passes(Params p, int2 extent, float step) { return extent.x + int(step); } "
      "static int2 size(Params p, Pass pass, int2 extent) { return pass.first ? int2(1, 1) : extent; } "
      "static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) "
      "{ if (pass.first) return float4(before.load(int2(9, 9)).r, float2(at.pixel), at.step); const float4 v = before.sample(p.way, at.uv); "
      "return pass.last ? float4(v.r, frame.load(at.pixel).r, frame.sample(p.way, float2(0.2, 0.5)).r, v.a) : float4(v.r + p.a, v.gba); } };";
  const Pixels added = Code(module, {{"e.slang", several}}, "Adds", {{Type::Float, "a", 1, 1}, {Type::Sampler, "way", 1, 1}}, Kind::FramePasses).over({{0.5}, {}, {{}}, {}}, 1, frame, 6, 0, 2);
  // Five pixels wide and 2 units a pixel's side: seven passes, of which five add. Between the first two pixels of the middle row.
  EXPECT_FLOAT_EQ(red(added, 3, 1), 24 + 2.5); EXPECT_EQ(red(added, 3, 1, 1), 13); EXPECT_FLOAT_EQ(red(added, 3, 1, 2), 10.5); EXPECT_EQ(red(added, 0, 0, 3), 6);
  // What is too large to be handed on is held, and what is no number stays none.
  const Pixels large = Code(module, {{"e.slang", import + "struct Large : IFrameEffect { struct Params { float a; }; static float4 eval(Params p, FramePoint at, float4 colour, uint seed) "
                                                         "{ return float4(colour.r * 1e5, colour.g * 1e6, sqrt(colour.g), colour.a); } };"}}, "Large", {{Type::Float, "a", 1, 1}}, Kind::Frame).over({{0}, {}, {}, {}}, 1, frame, 6, 0, 1);
  EXPECT_EQ(red(large, 0, 0), 0); EXPECT_EQ(red(large, 1, 0), 65504); EXPECT_EQ(red(large, 1, 0, 1), -65504); EXPECT_TRUE(std::isnan(red(large, 1, 0, 2)));
  // How far a filter reads.
  EXPECT_EQ(pixels_of_reach(0.3, false, 0.1f), 3); EXPECT_EQ(pixels_of_reach(0.31, false, 0.1), 4); EXPECT_EQ(pixels_of_reach(2.5, true, 0.1), 3); EXPECT_EQ(pixels_of_reach(-1, true, 1), 0); EXPECT_EQ(pixels_of_reach(1e9, true, 1), 16384);
}

TEST(ExactScene, APaintByAShader) {
  using Type = Code::Field::Type;
  const std::string text = "import palladion.shader;\nstruct Hatch : IPaint { struct Params { [Color] float4 ink; float gap; }; static const uint reads = 0; static float4 eval(Params p, PaintPoint at, uint seed) "
                           "{ return float4(at.position / p.gap, at.box.x, p.ink.a) + float4(0, 0, resolved(p.gap, at.step) - 1.0, float(seed)); } };";
  const Code code(shader_module(), {{"p.slang", text}}, "Hatch", {{Type::Float, "ink", 4, 1}, {Type::Float, "gap", 1, 1}}, Code::Kind::Paint);
  const auto paint = code.painter({{0, 0, 0, 0.25, 4}, {}, {}, {}}, 0);
  const auto v = paint->at({.at = {1, 2}, .at_x = {1e-3, 0}, .at_y = {0, -1e-3}, .box = {0.75, 0.5}, .box_x = {1e-4, 0}, .box_y = {0, -1e-4}});
  EXPECT_EQ(v, (std::array{0.25, 0.5, 0.75, 0.25}));
  EXPECT_EQ(paint->at({.at = {9, -2}, .at_x = {1e-3, 0}, .at_y = {0, -1e-3}, .box = {2, 0}, .box_x = {}, .box_y = {}}), (std::array{1.0, 0.0, 1.0, 0.25}));  // held to 0 to 1
  // The change that it is told of is a 1024th of a pixel, and `pixel` the whole one: by a module whose point counts them.
  std::string module = shader_module();
  if (module.find("float pixel { get { return steps * step; } }", module.find("public struct PaintPoint {")) == std::string::npos) {
    const std::string after = "    public float2 alongStep, acrossStep;\n";
    const std::size_t at = module.find(after, module.find("public struct PaintPoint {"));
    ASSERT_NE(at, std::string::npos);
    module.insert(at + after.size(), "    public float steps;\n    public property float pixel { get { return steps * step; } }\n");
  }
  const std::string wide = "import palladion.shader;\nstruct Wide : IPaint { struct Params { float a; }; static const uint reads = 0; static float4 eval(Params p, PaintPoint at, uint seed) "
                           "{ return float4(at.step, at.pixel, 0.0, 1.0); } };";
  EXPECT_EQ(Code(module, {{"p.slang", wide}}, "Wide", {{Type::Float, "a", 1, 1}}, Code::Kind::Paint).painter({{0}, {}, {}, {}}, 0)->at({.at = {1, 2}, .at_x = {0x1p-12, 0}, .at_y = {0, -0x1p-12}}),
            (std::array{0x1p-12, 0.25, 0.0, 1.0}));
  // Whether the field colours of an older package find the ground flat goes by the whole pixel's change, not by the 1024th that they are told of.
  const std::string field = "import palladion.shader;\nstruct NumberColours { static float line(float change, float lines) { return smoothstep(1e-5, 1e-4, change / lines); } };\n"
                            "struct Lined : IPaint { struct Params { float lines; }; static const uint reads = 0; static float4 eval(Params p, PaintPoint at, uint seed) { return float4(NumberColours.line(at.step, p.lines), 0.0, 0.0, 1.0); } };";
  const auto lined = Code(shader_module(), {{"p.slang", field}}, "Lined", {{Type::Float, "lines", 1, 1}}, Code::Kind::Paint).painter({{1}, {}, {}, {}}, 0);
  const auto line = [&](double pixel) { return lined->at({.at = {1, 2}, .at_x = {pixel / 1024, 0}, .at_y = {0, -pixel / 1024}})[0]; };
  EXPECT_EQ((std::array{line(0x1p-7), line(0x1p-20)}), (std::array{1.0, 0.0}));
  EXPECT_NEAR(line(5.5e-5), 0.5, 1e-5);
}

TEST(ExactScene, TheLinesOfAFieldInColours) {
  // Whether the ground is flat goes by the change from one sample to the next, so a line is as strong however large the picture is.
  using Type = Code::Field::Type;
  std::ifstream in(PALLADION_FIELD_COLOURS);
  const std::string colours((std::istreambuf_iterator<char>(in)), {});
  ASSERT_FALSE(colours.empty());
  const std::string text = R"(import palladion.shader;
import numbers;
struct Ground : INumbers {
    float level, rise, step;  // so high, so much higher from one column to the next, and a step up at every other place or so
    float2 sample(int2 at, bool holes) { return float2(level + rise * float(at.x) + (random(1u, 2u, int3(at, 3)) < 0.5 ? step : 0.0), 1.0); }
    float3 read(float2 q, bool mask) {  // straight between them, and its changes per step
        if (mask) return float3(1.0, 0.0, 0.0);
        const int2 i = int2(floor(q));
        const float2 t = q - floor(q);
        const float a = sample(i, false).x, b = sample(i + int2(1, 0), false).x, c = sample(i + int2(0, 1), false).x, d = sample(i + int2(1, 1), false).x;
        return float3(lerp(lerp(a, b, t.x), lerp(c, d, t.x), t.y), lerp(b - a, d - c, t.y), lerp(c - a, d - b, t.x));
    }
    bool one() { return false; }
    float2 size() { return 1e4; }
    bool summed() { return false; }
};
struct Lined : IPaint {
    struct Params { Tex2D palette; Sampler s; float lines, level, rise, step, grain; };
    static const uint reads = kAskedOnce;
    static float4 eval(Params p, PaintPoint at, uint seed) {
        const NumberColours c = { p.palette, p.s, float2(0.0, 1.0), 0.0, p.lines, float4(1.0), 1.0, 1.0, 0.0, float4(0.0), 0.0, p.grain };
        const Ground g = { p.level, p.rise, p.step };
        return c.at(g, g, g, at.position, at.positionX, at.positionY, 1.0, at.step);
    }
};)";
  const Code code(shader_module(), {{"p.slang", text}, {"numbers.slang", colours}}, "Lined",
                  {{Type::Texture, "palette", 4, 1}, {Type::Sampler, "s", 1, 1}, {Type::Float, "lines", 1, 1}, {Type::Float, "level", 1, 1}, {Type::Float, "rise", 1, 1}, {Type::Float, "step", 1, 1}, {Type::Float, "grain", 1, 1}},
                  Code::Kind::Paint);
  const auto black = std::make_shared<Image>(Image{1, 1, {0, 0, 0, 255}});
  const auto most = [&](double lines, double level, double rise, double step, double grain, double pixel, int places = 1) {
    const auto paint = code.painter({{lines, level, rise, step, grain}, {{black, true}}, {{}}, {}}, 0);
    double out = 0;
    for (int k = 0; k < places; ++k) out = std::max(out, paint->at({.at = {k * 0.37, k * 0.23}, .at_x = {pixel / 1024, 0}, .at_y = {0, -pixel / 1024}})[0]);
    return out;
  };
  for (const double pixel : {0.5, 0.05, 0.005}) {
    EXPECT_NEAR(most(10, 0.01, 5e-4, 0, 0, pixel), 0.4170, 1e-3) << pixel;  // 4/9 of the way from a 100000th to a 10000th of the way between two lines
    EXPECT_NEAR(most(10, 0.01, 2e-2, 0, 0, pixel), 1, 1e-6) << pixel;
    EXPECT_EQ(most(10, 0.01, 5e-5, 0, 0, pixel), 0) << pixel;
    // Air at sea level in Pa, whose numbers go in steps of a 128th: what their rounding does is no slope, and told nothing of it a line would be drawn.
    EXPECT_EQ(most(100, 101300.1, 0, 0x1p-7, 0x1p-7, pixel, 200), 0) << pixel;
    EXPECT_GT(most(100, 101300.1, 0, 0x1p-7, 0, pixel, 200), 0.3) << pixel;
  }
}

TEST(ExactScene, ATextureThatAShaderMakes) {
  using Type = Code::Field::Type;
  const std::string module = shader_module(), import = "import palladion.shader;\n";
  const auto number = [](const Numbers& n, unsigned x, unsigned y, unsigned k = 0) { return double(std::bit_cast<float>(n.words[(y * n.width + x) * n.channels + k])); };
  // Each texel from its place, the size and the seed; and a value of the scene's.
  const std::string telling = import + "struct Tells : IDataTexel { struct Params { float a; }; typealias Texel = float2; static float2 eval(Params p, uint2 xy, uint2 extent, uint seed) "
                              "{ return xy.y == 0u ? float2(p.a * float(xy.x), float(extent.x * 10u + extent.y)) : float2(random(seed, 3u, int3(int2(xy), 5)), 2049.0 + 2.0 * float(xy.x)); } };";
  const auto told = [&](Code::Texel texel, double a) { return Code(module, {{"t.slang", telling}}, "Tells", {{Type::Float, "a", 1, 1}}, Code::Kind::Texel, texel).make({{a}, {}, {}, {}}, 77, 3, 2, 2); };
  const auto whole = told({2, false, false}, 0.1), half = told({2, false, true}, 0.1);
  ASSERT_EQ(whole->words.size(), 12u);
  EXPECT_EQ((std::array{whole->width, whole->height, whole->channels}), (std::array{3u, 2u, 2u}));
  EXPECT_EQ(number(*whole, 2, 0), double(0.1f * 2));
  EXPECT_EQ(number(*whole, 1, 0, 1), 32);
  EXPECT_EQ(number(*half, 1, 0), 0.0999755859375);  // 1638 / 2^14
  EXPECT_EQ((std::array{number(*half, 0, 1, 1), number(*half, 1, 1, 1), number(*half, 2, 1, 1)}), (std::array{2048.0, 2052.0, 2052.0}));  // of 2049, 2051 and 2053
  EXPECT_EQ(number(*told({2, false, true}, 3e-8), 1, 0), std::ldexp(1.0, -24));  // of about half the least, the least
  EXPECT_THROW(told({2, false, true}, 65520), std::runtime_error);
  // The page's `random`, by numbers of our own: PCG's hash of three.
  const auto random_of = [](std::uint32_t seed, std::uint32_t n, std::array<std::uint32_t, 3> v) {
    v[0] ^= seed, v[1] ^= n * 0x9e3779b9u, v[2] ^= seed * 0x85ebca6bu + n;
    for (auto& x : v) x = x * 1664525u + 1013904223u;
    const std::array<std::uint32_t, 3> a{v[0] + v[1] * v[2], v[1] + v[2] * v[0], v[2] + v[0] * v[1]};
    std::array<std::uint32_t, 3> b = a;
    for (auto& x : b) x ^= x >> 16;
    return double((b[0] + b[1] * b[2]) >> 8) / 16777216.0;
  };
  for (unsigned x = 0; x < 3; ++x) EXPECT_EQ(number(*whole, x, 1), random_of(77, 3, {x, 1, 5})) << x;

  // In several passes, each from all of the one before, which is empty for the first.
  const std::string passes = import + "struct Grows : IDataPasses { struct Params { int n; }; typealias Texel = uint; static int passes(Params p, int2 extent) { return p.n + extent.y; }\n"
                             "static uint eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<uint> before, uint seed) {\n"
                             "  if (pass.first) return uint(before.extent.x + pass.count * 100) + before.load(int2(1, 1)) + xy.x;\n"
                             "  return before.load(int2(xy) + int2(1, 0)) * 2u + uint(pass.index); } };";
  const Code grows(module, {{"t.slang", passes}}, "Grows", {{Type::Int, "n", 1, 1}}, Code::Kind::Passes, {1, true, false});
  const auto grown = grows.make({{2}, {}, {}, {}}, 1, 4, 1, 3);  // three passes: 300 + x; twice its neighbour, and 1; twice that one's, and 2
  for (unsigned x = 0; x < 4; ++x) EXPECT_EQ(grown->words[x], 4 * (300 + std::min(x + 2, 3u)) + 2 + 2) << x;
  EXPECT_THROW(grows.make({{-1}, {}, {}, {}}, 1, 4, 1, 1), std::runtime_error);
  EXPECT_THROW(grows.make({{4096}, {}, {}, {}}, 1, 4, 1, 1), std::runtime_error);
  // Where the passes have sizes of their own, all but the last: a picture halved until it is one texel, and grown again.
  const std::string sized = import + "struct Mean : IDataPasses, IPassSize { struct Params { [Color] Tex2D picture; }; typealias Texel = float4; static int passes(Params p, int2 extent) { return 4; }\n"
                            "static int2 size(Params p, Pass pass, int2 extent) { return extent >> int2(pass.index); }\n"
                            "static float4 eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<float4> before, uint seed) {\n"
                            "  if (pass.first) return p.picture.Load(int3(int2(xy), 0));\n"
                            "  if (pass.last) return before.load(int2(xy)) + float4(0.0, 0.0, 0.0, float(before.extent.x) + 0.5 * float(extent.x));\n"
                            "  const int2 q = 2 * int2(xy);\n"
                            "  return 0.25 * (before.load(q) + before.load(q + int2(1, 0)) + before.load(q + int2(0, 1)) + before.load(q + 1)); } };";
  auto image = std::make_shared<Image>(Image{4, 4, {}});
  for (int k = 0; k < 64; ++k) image->texels.push_back(std::uint8_t(k % 4 == 3 ? 255 : (k * 73 + 11) % 256));
  double mean = 0;
  for (std::size_t k = 0; k < 16; ++k) mean += decode(image->texels[4 * k] / 255.0) / 16;
  const auto shrunk = Code(module, {{"t.slang", sized}}, "Mean", {{Type::Texture, "picture", 4, 1}}, Code::Kind::Passes, {4, false, false}).make({{}, {{image, true}}, {}, {}}, 1, 4, 4, 2);
  EXPECT_NEAR(number(*shrunk, 3, 2), mean, 1e-6);
  EXPECT_EQ(number(*shrunk, 0, 0, 3), 1 + 1 + 2);  // its alpha; one texel before; four now

  // A material reads what was made: what a texture lacks is 0, and its alpha 1; whole numbers as they are.
  const std::string reading = import + "struct Reads : ISurfaceMaterial { struct Params { Tex2D two; Tex2DUint many; Sampler way; }; static const uint reads = 0u; static Material eval(Params p, MaterialPoint at) {\n"
                              "  if (at.value < 0.5) { const float4 c = p.two.SampleLevel(p.way, float2(0.5, 0.25), 0.0); return Material.lightOnly(float3(c.x, c.y, c.z * 10.0 + c.w)); }\n"
                              "  return Material.lightOnly(float3(float(p.many.Load(int3(2, 0, 0))), 0.0, 0.0)); } };";
  const auto reads = Code(module, {{"t.slang", reading}}, "Reads", {{Type::Texture, "two", 4, 1}, {Type::Whole, "many", 1, 1}, {Type::Sampler, "way", 1, 1}})
                         .with({{}, {{.image = {}, .numbers = whole}, {.image = {}, .numbers = grown}}, {{}}, {}});
  EXPECT_LT(largest(reads->at({}).light - Vec{0.1, 32, 1}), 1e-6);
  EXPECT_EQ(reads->at({.value = 1}).light.x, grown->words[2]);
}

TEST(ExactScene, NumbersOnAGrid) {
  using Past = Grid::Axis::Past;
  const auto numbers = [](std::vector<double> v) -> Grid::Of { return [v = std::move(v)](std::size_t i) { return v.at(i); }; };
  // Linear between samples along each axis, and past the ends as each axis says.
  Grid line{.axes = {{4, Past::Pad, 10, -2}}, .now = numbers({1, 2, 4, 8})};
  const auto at = [&](const Grid& g, double q) { return g.at({q, 0, 0})[0]; };
  EXPECT_EQ((std::array{at(line, 0), at(line, 0.25), at(line, 2.5), at(line, 3), at(line, 7), at(line, -1e30)}), (std::array{1.0, 1.25, 6.0, 8.0, 8.0, 1.0}));
  line.axes[0].past = Past::Repeat;
  EXPECT_EQ((std::array{at(line, 3.5), at(line, 4), at(line, -1), at(line, -5.5)}), (std::array{4.5, 1.0, 8.0, 3.0 * 2}));
  line.axes[0].past = Past::Reflect;
  EXPECT_EQ((std::array{at(line, 3.5), at(line, 4), at(line, -1), at(line, 6), at(line, 7.5)}), (std::array{6.0, 4.0, 2.0, 1.0, 3.0}));
  line.nearest = true;
  EXPECT_EQ((std::array{at(line, 0.49), at(line, 0.5), at(line, 4)}), (std::array{1.0, 2.0, 4.0}));
  // Three axes, two numbers to a place: x + 10 y + 100 z + 1000 x y z is what linear along each axis gives of itself.
  const auto f = [](double x, double y, double z) { return x + 10 * y + 100 * z + 1000 * x * y * z; };
  std::vector<double> v;
  for (int z = 0; z < 2; ++z)
    for (int y = 0; y < 3; ++y)
      for (int x = 0; x < 4; ++x) v.push_back(f(x, y, z)), v.push_back(-1);
  const Grid solid{.axes = {{4}, {3}, {2}}, .width = 2, .now = numbers(v)};
  EXPECT_NEAR(solid.at({2.25, 1.5, 0.75})[0], f(2, 1.5, 0.75) * 0.75 + f(3, 1.5, 0.75) * 0.25, 1e-9);
  EXPECT_EQ(solid.at({2.25, 1.5, 0.75})[1], -1);
  // Between moments: linear; a cubic, which gives a cubic back; and carried along.
  Grid moving{.axes = {{3}}, .now = numbers({0, 1, 2}), .next = numbers({4, 5, 6}), .between = Grid::Between::Mixed, .share = 0.25, .seconds = 2};
  EXPECT_EQ(at(moving, 1), 2);
  const auto cubic = [](double t) { return 3 - 2 * t + 5 * t * t - 4 * t * t * t; };
  const auto slope = [](double t) { return -2 + 10 * t - 12 * t * t; };
  const Grid curved{.axes = {{1}}, .now = numbers({cubic(0)}), .next = numbers({cubic(2)}), .from = numbers({slope(0)}), .to = numbers({slope(2)}), .between = Grid::Between::Cubic, .share = 0.3, .seconds = 2};
  EXPECT_NEAR(at(curved, 0), cubic(0.6), 1e-12);
  const Grid carried{.axes = {{8, Past::Pad, 0, 0.5}}, .now = numbers({0, 0, 1, 0, 0, 0, 0, 0}), .next = numbers({0, 0, 0, 0, 0, 0, 1, 0}), .from = numbers(std::vector<double>(8, 1)), .to = numbers(std::vector<double>(8, 1)),
                     .between = Grid::Between::Followed, .share = 0.25, .seconds = 2};  // four samples in two seconds: one by now
  EXPECT_EQ((std::array{at(carried, 2), at(carried, 3), at(carried, 3.5), at(carried, 4)}), (std::array{0.0, 1.0, 0.5, 0.0}));
  // A colour counts by its alpha; one that is encoded is light after it is mixed.
  const Grid light{.axes = {{2}}, .width = 4, .now = numbers({1, 0, 0, 0.25, 0, 1, 0, 0.75}), .weighed = true};
  EXPECT_LT(largest(Vec{light.at({0.5, 0, 0})[0], light.at({0.5, 0, 0})[1], light.at({0.5, 0, 0})[2]} - Vec{0.25, 0.75, 0}), 1e-12);
  EXPECT_EQ(light.at({0.5, 0, 0})[3], 0.5);
  const Grid clear{.axes = {{1}}, .width = 4, .now = numbers({1, 1, 1, 0}), .weighed = true};
  EXPECT_EQ(clear.at({0, 0, 0}), (std::array{0.0, 0.0, 0.0, 0.0}));
  const Grid ink{.axes = {{2}}, .width = 3, .now = numbers({0, 0, 0, 1, 1, 1}), .encoded = true};
  EXPECT_NEAR(ink.at({0.5, 0, 0})[1], decode(0.5), 1e-12);

  // And as a shader reads them, in the axes' units.
  using Type = Code::Field::Type;
  const Code code(shader_module(), {{"g.slang", R"(import palladion.shader;
struct Reads : ISurfaceMaterial {
    struct Params { Field1<float> line; float k; Field3<float2> solid; Field2<float3> ink; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        if (p.k < 0.5) return Material.lightOnly(float3(p.line.at(at.position.x), p.line.sample(-1), p.line.first + 100.0 * p.line.step + 10000.0 * float(p.line.count)));
        if (p.k < 1.5) return Material.lightOnly(float3(p.solid.at(at.position), p.solid.sample(int3(3, 2, 1)).x));
        if (p.k < 2.5) return Material.lightOnly(p.ink.at(at.position.xy));
        if (p.k < 3.5) return Material.lightOnly(float3(p.line.mean(at.position.x, 4.0), p.line.mean(at.position.x, 0.0), 0.0));
        return Material.lightOnly(p.ink.mean(at.position.xy, float2(7.0, 0.0), float2(0.0, 4.0)));
    }
};)"}}, "Reads", {{Type::Grid, "line", 1, 1, 1}, {Type::Float, "k", 1, 1}, {Type::Grid, "solid", 2, 1, 3}, {Type::Grid, "ink", 3, 1, 2}});
  line.nearest = false;
  const std::vector<std::shared_ptr<const Grid>> grids = {
      std::make_shared<const Grid>(line), std::make_shared<const Grid>(solid),
      std::make_shared<const Grid>(Grid{.axes = {{1}, {2, Past::Pad, -1, 4}}, .width = 3, .now = numbers({1, 2, 3, 5, 6, 7})})};
  const auto told = [&](double k, const Vec& place) { return code.with({{k}, {}, {}, grids})->at({.at = place}).light; };
  EXPECT_LT(largest(told(0, {5, 0, 0}) - Vec{6, 2, 10 - 200 + 40000}), 1e-2);  // two samples and a half from 10, two apart downwards
  EXPECT_LT(largest(told(1, {1, 0.5, 1}) - Vec{f(1, 0.5, 1), -1, f(3, 2, 1)}), 1e-2);
  EXPECT_LT(largest(told(2, {9, 0, 0}) - Vec{2, 3, 4}), 1e-6);
  EXPECT_LT(largest(told(3, {7, 0, 0}) - Vec{(1.75 + 3 * 2 + 5) / 4, 3, 0}), 1e-6);  // from 5 to 9
  EXPECT_LT(largest(told(4, {9, 1, 0}) - Vec{3, 4, 5}), 1e-6);
}

TEST(ExactScene, ReadingsOfAGrid) {
  using Past = Grid::Axis::Past;
  using Way = Grid::Way;
  using Between = Grid::Between;
  const auto numbers = [](std::vector<double> v) -> Grid::Of { return [v = std::move(v)](std::size_t i) { return v.at(i); }; };
  const auto read = [](const Grid& g, double x, double y = 0, int around = 0) { return GridReading(std::make_shared<const Grid>(g), around).at({x, y}); };
  // By hand. A round top at two equal samples between steps up and down; a hold where the numbers go on; straight, and by steps.
  Grid line{.axes = {{6, Past::Pad}}, .now = numbers({0, 0, 1, 1, 0, 0}), .way = Way::Curve};
  EXPECT_EQ(read(line, 2.5), (std::array{1.125, 0.0, 0.0}));
  EXPECT_EQ(read(line, 2), (std::array{1.0, 0.5, 0.0}));
  line.now = numbers({0, 0, 1, 1, 2, 2});
  EXPECT_EQ(read(line, 2.5), (std::array{1.0, 0.0, 0.0}));
  line.now = numbers({0, 2, 3, 3, 3, 7});  // its ends are held: the slope of the one step there is, and beyond them none
  EXPECT_EQ(read(line, 0), (std::array{0.0, 2.0, 0.0}));
  EXPECT_EQ(read(line, 5), (std::array{7.0, 4.0, 0.0}));
  EXPECT_EQ((std::array{read(line, -0.1), read(line, 5.1)}), (std::array{std::array{0.0, 0.0, 0.0}, std::array{7.0, 0.0, 0.0}}));
  line.way = Way::Straight;
  EXPECT_EQ(read(line, 0.25), (std::array{0.5, 2.0, 0.0}));
  line.way = Way::Nearest;
  EXPECT_EQ((std::array{read(line, 0.49), read(line, 0.5)}), (std::array{std::array{0.0, 0.0, 0.0}, std::array{2.0, 0.0, 0.0}}));

  std::mt19937 random(5);
  const auto any = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(random); };
  const auto some = [&](std::size_t n) {
    std::vector<double> v(n);
    for (double& x : v) x = std::floor(any(-3, 4)) * (any(0, 1) < 0.7 ? 1 : 0.37);
    return v;
  };
  // Its slopes are those of its numbers, on every kind of axis, between all kinds of moments, and where a period is given.
  for (int k = 0; k < 400; ++k) {
    const auto axis = [&](std::int64_t n) { return Grid::Axis{n, Past(k / (n == 5 ? 1 : 3) % 3), any(-2, 2), any(0, 1) < 0.5 ? any(0.3, 2) : any(-2, -0.3)}; };
    const bool two = k % 4 != 3;
    Grid g{.axes = {axis(5)}, .way = k % 5 ? Way::Curve : Way::Straight, .change_way = k % 7 ? Way::Curve : Way::Straight};
    if (two) g.axes.push_back(axis(4));
    const std::size_t places = two ? 20 : 5;
    g.between = Between(k % 4), g.share = any(0, 1), g.seconds = 0.4;
    g.now = numbers(some(places)), g.next = numbers(some(places)), g.from = numbers(some(2 * places)), g.to = numbers(some(2 * places));
    const int around = k % 11 == 0 ? 5 : k % 11 == 1 ? 3 : 0;
    const auto held = std::make_shared<const Grid>(g);
    const GridReading of(held, around);
    const double x = any(-6, 10), y = any(-6, 10), h = 1e-6;
    const auto v = of.at({x, y});
    // Where a fold or an end lies between the two places a slope is no difference; for a flow such places are moved, so there most must agree.
    EXPECT_NEAR((of.at({x + h, y})[0] - of.at({x - h, y})[0]) / (2 * h), v[1], 1e-4 * (1 + std::abs(v[1]))) << k;
    if (two) EXPECT_NEAR((of.at({x, y + h})[0] - of.at({x, y - h})[0]) / (2 * h), v[2], 1e-4 * (1 + std::abs(v[2]))) << k;
    // At a sample it is the sample, and a period of all of them is an axis that begins again.
    if (g.between == Between::Still) {
      const int i = int(any(0, 5)), j = two ? int(any(0, 4)) : 0;
      EXPECT_EQ(GridReading(held, 0).at({double(i), double(j)})[0], g.now(std::size_t(i + 5 * j))) << k;
      EXPECT_EQ(GridReading(held, 0).at({double(i), double(j)})[0], GridReading(held, 5).at({double(i - 5), double(j)})[0]) << k;
    }
    Grid again = g;
    again.axes[0].past = Past::Repeat;
    EXPECT_EQ(GridReading(held, 5).at({x, y}), read(again, x, y)) << k;
  }
  // No axis goes first: the grid the other way round has the same numbers.
  for (int k = 0; k < 50; ++k) {
    const auto v = some(20);
    std::vector<double> w(20);
    for (std::size_t i = 0; i < 20; ++i) w[i / 5 + 4 * (i % 5)] = v[i];
    const Grid g{.axes = {{5}, {4, Past::Reflect}}, .now = numbers(v), .way = Way::Curve}, t{.axes = {{4, Past::Reflect}, {5}}, .now = numbers(w), .way = Way::Curve};
    const double x = any(-1, 5), y = any(-3, 8);
    const auto a = read(g, x, y), b = read(t, y, x);
    EXPECT_LT(std::abs(a[0] - b[0]) + std::abs(a[1] - b[2]) + std::abs(a[2] - b[1]), 1e-12) << k;
  }

  // And as a shader asks for them.
  std::string module = shader_module();
  if (module.find("reading<") == std::string::npos) {  // of a module before it had them
    const auto add = [&](const std::string& after, const std::string& line) {
      const std::size_t at = module.find(after);
      ASSERT_NE(at, std::string::npos);
      module.insert(module.find('\n', at) + 1, line);
    };
    add("public T sample(int index)", "    public float2 reading(float index) { return grid.reading<1>(float2(index, 0.0), 0).xy; }\n");
    add("public T sample(int2 index)", "    public float3 reading(float2 index, int around = 0) { return grid.reading<2>(index, around); }\n");
  }
  using Type = Code::Field::Type;
  const Code code(module, {{"r.slang", R"(import palladion.shader;
struct Reads : ISurfaceMaterial {
    struct Params { Field1<float> line; float k; Field2<float> sheet; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        if (p.k < 0.5) return Material.lightOnly(float3(p.line.reading(at.position.x), p.line.sample(1)));
        return Material.lightOnly(p.sheet.reading(at.position.xy, int(at.position.z)));
    }
};)"}}, "Reads", {{Type::Grid, "line", 1, 1, 1}, {Type::Float, "k", 1, 1}, {Type::Grid, "sheet", 1, 1, 2}});
  line.way = Way::Curve;
  const Grid sheet{.axes = {{5, Past::Pad, 3, 7}, {4, Past::Pad, 1, -1}}, .now = numbers(some(20)), .way = Way::Curve};
  const std::vector<std::shared_ptr<const Grid>> grids = {std::make_shared<const Grid>(line), std::make_shared<const Grid>(sheet)};
  const auto told = [&](double k, const Vec& place) { return code.with({{k}, {}, {}, grids})->at({.at = place}).light; };
  const auto one = read(line, 0.625);
  EXPECT_LT(largest(told(0, {0.625, 0, 0}) - Vec{one[0], one[1], 2}), 1e-6);
  for (const int around : {0, 5, 4}) {
    const auto v = read(sheet, 4.375, 1.25, around);
    EXPECT_LT(largest(told(1, {4.375, 1.25, double(around)}) - Vec{v[0], v[1], v[2]}), 1e-5) << around;
  }
}

TEST(ExactScene, TheAirWithAllTheLight) {
  // In a closed room whose walls glow by e and send c of what they get on, all is e / (1 - c); a mist of just that colour, thick or
  // thin, in a ball or everywhere, takes as much on every way as it gives.
  const Vec glow{0.1, 0.1, 0.1}, sends{0.8, 0.5, 0}, even{0.5, 0.2, 0.1};
  const Place here{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {}};
  World room;
  room.surfaces = Surfaces::Matte, room.all_light = true;
  room.bodies = {{.name = "room", .shape = cube_shape(), .color = sends, .emission = glow, .double_sided = true}};
  room.air = {{.kind = Density::Kind::Haze, .place = here, .covers = true, .color = even, .amount = 0.4}, {.kind = Density::Kind::Ball, .place = {{0.7, 0, 0}, {0, 0.7, 0}, {0, 0, 0.7}, {0.2, 0, -0.2}}, .covers = true, .color = even, .amount = 3}};
  room.camera = {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 0.5}}, .height = 1.5, .ev100 = std::log2(1 / 1.2)};
  const Picture all = draw(Stage(room), Look("none", ""), {.width = 6, .height = 4, .tolerance = 0.3, .most = 65536, .threads = kThreads});
  for (std::size_t i = 0; i < all.value.size(); ++i) EXPECT_NEAR(double(all.value[i]) * 255, code(even)[int(i % 3)], 4.5 * double(all.error[i]) + 0.05) << i;

  // A white floor seen from just above it, through a haze that begins to count beyond that.
  World w;
  w.surfaces = Surfaces::Matte, w.all_light = true;
  w.bodies = {floor_of({{1, 1, 1}, 0, 1})};
  w.camera = looking({0, 0, 1}, 1e-6), w.camera.place.at = {0, 0, 1e-6};
  const auto same = [&](const World& at, const Vec& want, const std::string& what, double within = 0.05) { expect_everywhere(at, want, what, within); };
  // A black ceiling h above it: the haze between shines on it by c (1 - 2 E3(σh)).
  const double h = 0.01, depth = 0.7;
  const Vec grey{0.3, 0.2, 0.6};
  World under = w;
  under.bodies.push_back(quad("ceiling", {0, 0, h}, {0, 40, 0}, {40, 0, 0})), under.bodies[1].color = {}, under.bodies[1].double_sided = true;
  under.air = {{.kind = Density::Kind::Haze, .place = here, .covers = true, .color = grey, .amount = depth / h}};
  double e3 = 0;
  for (int k = 0; k < 100000; ++k) e3 += (k + 0.5) / 1e5 * std::exp(-depth / ((k + 0.5) / 1e5)) / 1e5;
  same(under, grey * (1 - 2 * e3), "a haze lights a floor");
  under.air[0].display_referred = true;
  same(under, grey * (1 - 2 * e3), "a haze that is shown as it is written");
  under.air[0].display_referred = false, under.bodies.pop_back(), under.sky = {{0.2, 0.2, 0.2}, {0.2, 0.2, 0.2}, {}};
  same(under, {0.2, 0.2, 0.2}, "a sky is stated as it arrives");
  // A ball of mist before the sky overhead, of the depth a (1 - b^2)^2.5 at the offset b.
  under.air = {{.kind = Density::Kind::Ball, .place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 2}}, .covers = true, .color = {}, .amount = 3}};
  double kept = 0;
  for (int k = 0; k < 100000; ++k) kept += std::exp(-3 * std::pow((k + 0.5) / 1e5, 2.5)) / 1e5;
  same(under, Vec{0.2, 0.2, 0.2} * (0.75 + 0.25 * kept), "a cloud before the sky");

  // Lamps through mist: a point above the floor, and a sun.
  const auto lit = [&](double lux) { return Vec{1, 1, 1} * (lux / kPi); };
  World lamp = w;
  lamp.lamps = {{.kind = Lamp::Kind::Ball}};
  lamp.lamps[0].lumens = 4 * kPi * 4 * 2, lamp.lamps[0].middle = {0, 0, 2};
  lamp.air = {{.kind = Density::Kind::Haze, .place = here, .covers = true, .color = {}, .amount = 0.2}, {.kind = Density::Kind::Ball, .place = {{0.5, 0, 0}, {0, 0.5, 0}, {0, 0, 0.5}, {0, 0, 1}}, .covers = true, .color = {}, .amount = 0.7}};
  same(lamp, lit(2 * std::exp(-0.4 - 0.7)), "a lamp through haze and mist");
  lamp.lamps[0].casts = {.all = false, .bodies = {}, .cards = {}, .air = {0}};
  same(lamp, lit(2 * std::exp(-0.4)), "a lamp that the mist is not for");
  lamp.lamps[0].casts = {}, lamp.lamps[0].stands_in_air = {1};
  same(lamp, lit(2 * std::exp(-0.4)), "a lamp that stands in the mist");
  lamp.lamps[0].casts_shadows = false;
  same(lamp, lit(2), "a lamp that casts no shadows");
  lamp.lamps = {{.kind = Lamp::Kind::Sun, .to = {0, 0, 1}, .lux = 2}};
  same(lamp, lit(2 * std::exp(-0.7)), "a sun, which a haze does not dim");
  lamp.all_light = false;
  same(lamp, lit(2), "and by the page's rules nothing does");

  // A light in the air shines on the floor as if it all came from its middle: color R^2 2π / 7 to each way. A lamp's picture doesn't.
  World flame = w;
  flame.air = {{.kind = Density::Kind::Ball, .place = {{0.5, 0, 0}, {0, 0.5, 0}, {0, 0, 0.5}, {0, 0, 1.25}}, .color = {2, 1, 4}, .amount = 1.5}};
  same(flame, Vec{2, 1, 4} * (1.5 * 0.25 * 2 / 7 / (1.25 * 1.25)), "a flame", 0.2);
  flame.air[0].pictures = true;
  same(flame, {}, "a lamp's picture");

  // What glows, found by the point that is aimed at it and by chance, through a haze; to what is matte and to what mirrors.
  World small = w;
  const double half = 0.05, side = half / std::sqrt(1 + half * half);
  small.bodies.push_back(quad("small", {0, 0, 1}, {0, half, 0}, {half, 0, 0}));
  small.bodies[1].color = {}, small.bodies[1].emission = {100, 100, 100}, small.bodies[1].double_sided = true;
  small.air = {{.kind = Density::Kind::Haze, .place = here, .covers = true, .color = {}, .amount = 0.9}};
  same(small, Vec{1, 1, 1} * (100 * 4 / kPi * side * std::atan(side) * std::exp(-0.9 * (1 + half * half / 3))), "a small thing that glows", 0.1);
}

TEST(ExactScene, APictureAsTheSky) {
  // Which way it lies: of four columns and two rows the second of the upper row is a little left of +y and up.
  const auto shade = [](int x, int y) { return Vec{x + 1.0, y + 1.0, x * 10.0 + y}; };
  std::vector<float> colors;
  for (int y = 0; y < 2; ++y)
    for (int x = 0; x < 4; ++x)
      for (int k = 0; k < 3; ++k) colors.push_back(float(shade(x, y)[k]));
  const auto to = [](double u, double v) { return Vec{std::sin(kPi * v) * std::sin(2 * kPi * (u - 0.5)), std::sin(kPi * v) * std::cos(2 * kPi * (u - 0.5)), std::cos(kPi * v)}; };
  EXPECT_LT(largest(to(0.5, 0.5) - Vec{0, 1, 0}), 1e-12);
  EXPECT_LT(largest(to(0.75, 0.5) - Vec{1, 0, 0}), 1e-12);
  const SkyPicture small(4, 2, colors);
  const auto is = [&](double u, double v, const Vec& want) { EXPECT_LT(largest(small.seen(to(u, v)) - want), 1e-6) << u << ", " << v; };
  is(1.5 / 4, 0.25, shade(1, 0));
  is(2.0 / 4, 0.5, (shade(1, 0) + shade(2, 0) + shade(1, 1) + shade(2, 1)) * 0.25);
  is(0, 0.75, (shade(3, 1) + shade(0, 1)) * 0.5);           // round at the sides
  is(0.5 / 4, 0.05, shade(0, 0) * 0.6 + shade(2, 0) * 0.4);  // on over the pole
  // Its mean over all directions, by many.
  Vec mean;
  for (int j = 0; j < 400; ++j)
    for (int i = 0; i < 400; ++i) mean += small.seen(to((i + 0.5) / 400, std::acos(1 - 2 * (j + 0.5) / 400) / kPi)) / 160000;
  EXPECT_LT(largest(mean - small.mean()), 1e-3 * largest(mean));
  // A cap scales down what is brighter in it, for what is lit alone.
  std::vector<float> even(64 * 32 * 3, 1.0F);
  const std::size_t bright = (std::size_t(8) * 64 + 40) * 3;
  even[bright] = 200, even[bright + 1] = 100, even[bright + 2] = 0;
  const Vec there = to(40.5 / 64, 8.5 / 32);
  const SkyPicture capped(64, 32, even, {{there * 3, 0.02, 2}, {{0, 0, -1}, 0.1, 0.5}});
  const double y = 200 * 0.2126 + 100 * 0.7152;
  EXPECT_LT(largest(capped.seen(there) - Vec{200, 100, 0}), 1e-3);
  EXPECT_LT(largest(capped.lights(there) - Vec{400 / y, 200 / y, 0}), 1e-5);
  EXPECT_LT(largest(capped.lights(to(41.5 / 64, 8.5 / 32)) - Vec{1, 1, 1}), 1e-6);
  EXPECT_LT(largest(capped.lights({0, 0, -1}) - Vec{0.5, 0.5, 0.5}), 1e-6);

  // One that is the same all round is the environment of its colour.
  const auto plain = std::make_shared<const SkyPicture>(8, 4, std::vector<float>(96, 0.5F));
  World w;
  w.bodies = {floor_of(kGloss)};
  w.camera = looking(slanted(40), 1e-6);
  World by_picture = w;
  w.sky = {{0.4, 0.2, 0.1}, {0.4, 0.2, 0.1}, {0.4, 0.2, 0.1}};
  by_picture.sky.pictures = {{plain, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.8, 0.4, 0.2}}};
  EXPECT_LT(largest(by_picture.sky.from({0.6, 0, 0.8}) - Vec{0.4, 0.2, 0.1}), 1e-7);
  for (const Vec& c : by_picture.sky.as_three()) EXPECT_LT(largest(c - Vec{0.4, 0.2, 0.1}), 1e-5);
  // One that goes over evenly by the height's sine is the sky of its three colours.
  std::vector<float> rising;
  for (int row = 0; row < 512; ++row)
    for (int k = 0; k < 8 * 3; ++k) {
      const double z = std::cos((row + 0.5) / 512 * kPi);
      rising.push_back(float(z > 0 ? 0.2 + 0.5 * z : 0.1));
    }
  Sky as;
  as.pictures = {{std::make_shared<const SkyPicture>(8, 512, rising), {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 1}}};
  const auto [over, level, under] = as.as_three();
  EXPECT_LT(largest(Vec{over.x, level.y, under.z} - Vec{0.7, 0.2, 0.1}), 2e-3);
  // A bright row of texels from pole to pole in a wide picture, however its node is turned: with as much light in both halves.
  std::vector<float> narrow(std::size_t(4096) * 64 * 3);
  for (std::size_t row = 0; row < 64; ++row) std::fill_n(narrow.begin() + std::ptrdiff_t(row * 4096 * 3), 3, 4096.0F);
  const auto strip = std::make_shared<const SkyPicture>(4096, 64, narrow);
  EXPECT_LT(largest(strip->mean() - Vec{1, 1, 1}), 1e-5);
  for (const double turn : {0.0, 0.3, 1.0}) {
    const auto [upper, by_sine, lower] = strip->halves({0, -std::sin(turn), std::cos(turn)});  // about the axis that the row lies across
    EXPECT_NEAR((upper.x + lower.x) / 2, 1, 1e-3) << turn;
    EXPECT_NEAR(upper.x, 1 + std::sin(turn), 0.02) << turn;
  }
  const auto brought = [](const World& at) {
    const Stage stage(at);
    Vec sum;
    for (std::uint32_t k = 0; k < 256; ++k) sum += stage.see(0.5, 0.5, 1, Point(5, k), {}).radiance / 256;
    return sum;
  };
  EXPECT_LT(largest(brought(w) - brought(by_picture)), 1e-6);
  // The half above +y lights a wall that faces it with what is above, by the cosine: its lower half is dark.
  std::vector<float> halves;
  for (int row = 0; row < 64; ++row) halves.insert(halves.end(), 128 * 3, row < 32 ? 1.0F : 0.0F);
  const auto above = std::make_shared<const SkyPicture>(128, 64, halves);
  World wall;
  wall.surfaces = Surfaces::Matte;
  wall.bodies = {quad("wall", {0, 0, 0}, {-3, 0, 0}, {0, 0, 3})};
  wall.bodies[0].color = {1, 1, 1};
  wall.camera = looking({0, 1, 0}, 1e-6);
  wall.sky.pictures = {{above, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.6, 0.6, 0.6}}};
  expect_everywhere(wall, {0.3, 0.3, 0.3}, "a wall under half a sky", 0.3);
  // Turned a quarter about y, what was above is to the side: +z of its own is +x.
  wall.sky.pictures[0].x = {0, 0, -1}, wall.sky.pictures[0].z = {1, 0, 0};
  wall.bodies = {floor_of({{1, 1, 1}, 0, 1})}, wall.camera = looking({0, 0, 1}, 1e-6);
  expect_everywhere(wall, {0.3, 0.3, 0.3}, "a floor beside half a sky", 0.3);

  // The camera sees it whole behind everything, in light, through glass and mist, and not its flat background.
  World behind;
  behind.background = {0.9, 0.9, 0.9};
  behind.behind = {{std::make_shared<const SkyPicture>(64, 32, even), {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.01, 0.01, 0.02}}};
  behind.camera = {.place = {{1, 0, 0}, {0, 0, 1}, {0, -1, 0}, {5, 6, 7}}, .height = 1e-6, .far = 10, .ev100 = std::log2(1 / 1.2) + 1};
  const auto seen = Stage(behind).see(0.5, 0.5, 1, Point(1, 0), {});  // along +y
  EXPECT_LT(largest(seen.radiance - Vec{0.01, 0.01, 0.02}), 1e-9);
  EXPECT_LT(largest(seen.light - Vec{0.005, 0.005, 0.01}), 1e-9);
  EXPECT_EQ(seen.scene, (Vec{1, 1, 1}));
  EXPECT_EQ(seen.display, Vec{});
  behind.air = {{.kind = Density::Kind::Haze, .covers = true, .color = {0.5, 0, 0}, .amount = 0.1}};
  behind.bodies = {quad("glass", {5.2, 9, 7}, {1, 0, 0}, {0, 0, 1})};  // seen beside the edge between its two triangles
  behind.bodies[0].double_sided = true, behind.bodies[0].color = {}, behind.bodies[0].opacity = 0.25, behind.surfaces = Surfaces::Matte;
  const auto through = Stage(behind).see(0.5, 0.5, 1, Point(1, 0), {});
  EXPECT_LT(largest(through.radiance - Vec{0.5 * 0.25 * (1 - std::exp(-0.3)) + 0.75 * (0.5 * (1 - std::exp(-1.0)) + 0.01 * std::exp(-1.0)), 0.75 * 0.01 * std::exp(-1.0), 0.75 * 0.02 * std::exp(-1.0)}), 1e-6);
}

TEST(ExactScene, MistThatSpreadsLight) {
  // The room again, whose walls send c of what they get and glow by the rest: a mist that sends on a of what it takes, and by itself
  // 1 - a of the even light there is, changes nothing, whichever way it throws, seen straight, in a mirror and by the walls.
  const Vec glow{0.1, 0.1, 0.1}, sends{0.8, 0.5, 0}, even{0.5, 0.2, 0.1}, on{0.9, 0.5, 0.2}, one{1, 1, 1};
  const auto ball = [](double r, const Vec& at) { return Place{{r, 0, 0}, {0, r, 0}, {0, 0, r}, at}; };
  World room;
  room.surfaces = Surfaces::Matte, room.all_light = true;
  room.bodies = {{.name = "room", .shape = cube_shape(), .color = sends, .emission = glow, .double_sided = true}};
  room.air = {{.kind = Density::Kind::Haze, .place = ball(1, {0, 0, -0.5}), .covers = true, .color = even * (one - on), .amount = 0.6, .height = 0.4, .on = on, .forward = 0.7},
              {.kind = Density::Kind::Ball, .place = ball(0.7, {0.2, 0, -0.2}), .covers = true, .color = even * (one - on), .amount = 3, .on = on, .forward = -0.4},
              {.kind = Density::Kind::Ball, .place = ball(0.5, {-0.3, 0, -0.4}), .covers = true, .color = even, .amount = 1}};
  room.camera = {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 0.5}}, .height = 1.5, .ev100 = std::log2(1 / 1.2)};
  const auto same = [&](const World& w, const std::string& what) {
    const Picture p = draw(Stage(w), Look("none", ""), {.width = 6, .height = 4, .tolerance = 0.5, .most = 65536, .threads = kThreads});
    double squares = 0;
    for (std::size_t i = 0; i < p.value.size(); ++i) {
      const double off = double(p.value[i]) * 255 - code(even)[int(i % 3)], error = double(p.error[i]);
      EXPECT_NEAR(off, 0, 4.5 * error + 0.05) << what << ", " << i;
      squares += std::pow(off / (error + 0.01), 2) / double(p.value.size());
    }
    EXPECT_LT(std::sqrt(squares), 1.4) << what;
  };
  same(room, "a room with mist");

  // So little of it that light is thrown once at most: a sun's by the angle that it is turned.
  World thin;
  thin.all_light = true;
  thin.air = {{.kind = Density::Kind::Ball, .place = ball(1, {0, 0, -5}), .covers = true, .color = {}, .amount = 1e-4, .on = {1, 0.5, 0.25}, .forward = 0.6}};
  thin.camera = {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {}}, .perspective = false, .height = 1e-4, .far = 20, .ev100 = std::log2(1 / 1.2)};
  thin.lamps = {{.kind = Lamp::Kind::Sun, .to = unit({0.6, 0, -0.8}), .lux = 2e4}};
  const auto brought = [&](const World& w, int points = 4096) {
    const Stage stage(w);
    Vec sum;
    for (int k = 0; k < points; ++k) sum += stage.see(0.5, 0.5, 1, Point(5, std::uint32_t(k)), {}).radiance / points;
    return sum;
  };
  const auto phase = [](double g, double cosine) { return (1 - g * g) / (4 * kPi * std::pow(1 + g * g - 2 * g * cosine, 1.5)); };
  // It comes from behind the mist, and goes on towards the eye by an angle whose cosine is .8.
  const Vec want = Vec{1, 0.5, 0.25} * (2e4 * 1e-4 * phase(0.6, 0.8));
  EXPECT_LT(largest(brought(thin) - want), 0.002 * want.x) << brought(thin).x << " for " << want.x;
  // A round lamp as wide as a fifth of the sky, and a small thing that glows, are found by chance as well as by looking for them.
  thin.lamps = {{.kind = Lamp::Kind::Ball}};
  thin.lamps[0].lumens = 4e5, thin.lamps[0].middle = {3, 0, -5}, thin.lamps[0].radius = 1.8, thin.air[0].place = ball(0.01, {0, 0, -5});
  double mean = 0;  // of the phase over the lamp's disc
  const double reach = 1 - std::sqrt(1 - 0.36);
  for (int i = 0; i < 400; ++i)
    for (int j = 0; j < 400; ++j) {
      const double c = 1 - (i + 0.5) / 400 * reach, side = std::sqrt(1 - c * c);
      mean += phase(0.6, -(side * std::cos(2 * kPi * (j + 0.5) / 400))) / 160000;  // towards the eye, square to the lamp's way
    }
  const Vec lit = Vec{1, 0.5, 0.25} * (1e-4 * mean * 4e5 / (4 * kPi * kPi * 1.8 * 1.8) * 2 * kPi * reach);
  EXPECT_LT(largest(brought(thin) - lit), 0.01 * lit.x) << brought(thin).x << " for " << lit.x;
  // A lamp that isn't for it gives it nothing.
  thin.lamps[0].lights = {.all = false, .bodies = {}, .cards = {}, .air = {}};
  EXPECT_EQ(largest(brought(thin, 16)), 0);
  thin.all_light = false;
  EXPECT_THROW(Stage{thin}, std::runtime_error);

  // Where light is thrown for the first time lies as deep as chance has it, whichever way and from wherever one looks.
  std::mt19937_64 random(3);
  std::uniform_real_distribution<double> u(0, 1);
  const std::vector<Density> mists = {{.kind = Density::Kind::Haze, .place = ball(1, {0, 0, 0.5}), .covers = true, .amount = 0.7, .height = 0.8, .on = one},
                                      {.kind = Density::Kind::Haze, .covers = true, .amount = 0.2, .on = one},
                                      {.kind = Density::Kind::Ball, .place = {{1, 0, 0}, {0, 0.5, 0}, {0.3, 0, 1}, {0, 0, 2}}, .covers = true, .amount = 1.2, .on = one},
                                      {.kind = Density::Kind::Halo, .place = ball(1.5, {0.5, 0, 1}), .covers = true, .amount = 0.8, .core = 0.3, .on = one}};
  for (const Vec& from : {Vec{0, 0, 0}, Vec{0.1, 0.2, 3}, Vec{0, 0.1, 1.9}})
    for (const Vec& to : {Vec{0, 0, 1}, Vec{0.1, 0, -1}, Vec{1, 0.3, 0}, Vec{0.5, 0.1, 0.9}}) {
      const Ray ray{from, to};
      for (const double end : {0.7, 4.0}) {
        Air all(mists, ray);
        all.to(end);
        int past = 0, near = 0;
        Air half(mists, ray);
        half.to(end / 2);
        constexpr int n = 20000;
        for (int k = 0; k < n; ++k) {
          const auto t = thrown(mists, ray, end, [&] { return std::max(u(random), 1e-300); });
          past += !t, near += t && t->at < end / 2;
        }
        const auto expect = [&](double got, double p, const char* what) { EXPECT_NEAR(got / n, p, 4.5 * std::sqrt(p * (1 - p) / n) + 1e-4) << what << " from " << from.z << " to " << to.x << ", " << to.z << ", " << end; };
        expect(past, all.through(), "through all");
        expect(near, 1 - half.through(), "in the first half");
      }
    }
}

TEST(ExactScene, LightInsideThings) {
  // The page's known answers: what an endless flat layer in even light on one side sends back and lets through, by walks that
  // are none of ours. The three channels have layers of three depths of their own, which tells their shared ways apart.
  const auto cube = [](const Vec& at, const Vec& half) { return Body{.name = "body", .shape = cube_shape(), .place = {{half.x, 0, 0}, {0, half.y, 0}, {0, 0, half.z}, at}}; };
  const auto even = [](double c) { return Vec{c, c, c}; };
  const auto mean = [](const World& w, int side = 12) {  // of the pixels' radiance, and how sure that is
    const Picture p = draw(Stage(w, kThreads), Look("none", ""), {.width = side, .height = side, .tolerance = 4, .least = 128, .most = 128, .threads = kThreads});
    std::array<double, 3> sum{}, squares{};
    const double n = double(p.radiance.size() / 3);
    for (std::size_t i = 0; i < p.radiance.size(); ++i) sum[i % 3] += double(p.radiance[i]) / n, squares[i % 3] += std::pow(double(p.radiance[i]), 2) / n;
    const auto off = [&](std::size_t k) { return std::sqrt(std::max(0.0, squares[k] - sum[k] * sum[k]) / n); };
    return std::pair{Vec{sum[0], sum[1], sum[2]}, Vec{off(0), off(1), off(2)}};
  };
  const auto near = [&](const std::pair<Vec, Vec>& got, const Vec& want, double within, const std::string& what) {
    for (int k = 0; k < 3; ++k) EXPECT_NEAR(got.first[k], want[k], within + 4.5 * got.second[k]) << what << ", channel " << k;
  };
  const auto top = looking({0, 0, 1}, 1e-3), below = looking({0, 0, -1}, 1e-3);
  struct Row {
    double g, c;
    Vec back, through;
    double endless;
  };
  // At h/ℓ of 0.5, 2 and 8.
  for (const Row& r : {Row{0, 0.1, {.0780, .1011, .1019}, {.5091, .0907, .0002}, .1020}, Row{0, 0.4, {.2261, .3781, .4011}, {.6407, .2274, .0052}, .4019},
                       Row{0, 0.8, {.2910, .5898, .7797}, {.6997, .3737, .0980}, .8000}, Row{0, 0.95, {.2955, .6096, .8535}, {.7040, .3884, .1387}, .9500},
                       Row{0.8, 0.1, {.0527, .0900, .0990}, {.7453, .3534, .0232}, .0985}, Row{0.8, 0.4, {.0902, .2219, .3718}, {.8769, .6552, .2528}, .4000},
                       Row{0.8, 0.8, {.0978, .2623, .5455}, {.9003, .7302, .4249}, .7999}, Row{0.8, 0.95, {.0978, .2646, .5592}, {.9021, .7350, .4392}, .9502}}) {
    const std::string what = "g " + std::to_string(r.g) + ", C " + std::to_string(r.c);
    World w;
    w.surfaces = Surfaces::Matte, w.sky = {even(1), even(1), {}};
    w.bodies = {cube({0, 0, -0.5}, {2000, 2000, 0.5})};
    // A body grows with its inside: it states its lengths at rest.
    const double grown = std::cbrt(2000.0 * 2000 * 0.5);
    w.bodies[0].color = even(r.c), w.bodies[0].inside = Body::Inside{.free = Vec{2, 0.5, 0.125} / grown, .forward = r.g};
    w.camera = top;
    near(mean(w), r.back, 0.001, what + " back");
    w.camera = below, w.camera.place.at.z -= 1;
    near(mean(w), r.through, 0.001, what + " through");
    if (r.c > 0.9) continue;
    w.camera = top, w.bodies[0].place.z.z = 1000, w.bodies[0].place.at.z = -1000;
    w.bodies[0].inside->free = Vec{1, 2, 0.5} / std::cbrt(2000.0 * 2000 * 1000);
    near(mean(w), even(r.endless), 0.0015, what + " endless");
    w.bodies[0].inside->share = 0.25, w.bodies[0].inside->free = {};  // no length at all: matte
    near(mean(w), even(r.c), 1e-6, what + " matte");
  }

  // White in even light from all sides sends all of it back, whatever its shape; by the page's rule for surfaces and by all the light.
  World w;
  w.surfaces = Surfaces::Matte, w.sky = {even(0.5), even(0.5), even(0.5)};
  w.bodies = {cube({0, 0, -1}, {1, 0.6, 1})};
  w.bodies[0].color = even(1), w.bodies[0].inside = Body::Inside{.free = {1, 0.3, 0.1}, .forward = 0.3};
  w.camera = top;
  for (const bool all : {false, true}) w.all_light = all, near(mean(w), even(0.5), 0.001, "a white body");
  // What it is matte of besides, and what a mirror over it leaves, count as they do for what is matte.
  w.bodies[0].color = {0.7, 0.4, 0.2}, w.bodies[0].inside->free = {1e9, 1e9, 1e9}, w.bodies[0].inside->share = 0.25;
  for (const bool all : {false, true}) w.all_light = all, near(mean(w), (even(0.25) + Vec{0.7, 0.4, 0.2} * 0.75) * 0.5, 0.001, "a quarter goes through");
  w.surfaces = Surfaces::Defined, w.bodies[0].inside->share = 1, w.bodies[0].metalness = 0.3, w.bodies[0].roughness = 1;
  World matte = w;
  matte.bodies[0].inside.reset(), matte.bodies[0].color = even(1);
  w.all_light = matte.all_light = false, w.bodies[0].color = even(1);
  near(mean(w), mean(matte).first, 0.002, "under a gloss");

  // Things within: a white solid sends a way back, a see-through one by its opacity, and another body has numbers of its own.
  World in;
  in.surfaces = Surfaces::Matte, in.sky = {even(1), even(1), {}};
  in.bodies = {cube({0, 0, -0.5}, {2000, 2000, 0.5}), cube({0, 0, -0.5}, {1999, 1999, 0.499})};
  in.bodies[0].color = {}, in.bodies[0].inside = Body::Inside{.free = even(1e9)};
  in.bodies[1].color = {0.6, 0.3, 0.1};
  in.camera = top;
  near(mean(in), {0.6, 0.3, 0.1}, 0.002, "a bone");
  in.bodies[1].display_referred = true;
  near(mean(in), {}, 0.002, "what is not lit is not met");
  in.camera = below, in.camera.place.at.z -= 1;
  near(mean(in), even(1), 0.002, "clear");
  in.bodies[1].display_referred = false, in.bodies[1].opacity = 0.5, in.bodies[1].color = {};
  near(mean(in), even(0.25), 0.004, "through two sides of half a thing");
  in.bodies[1].opacity = 1, in.bodies[1].inside = Body::Inside{.free = Vec{4, 1, 0.5} / std::cbrt(1999.0 * 1999 * 0.499)};
  const auto e3 = [](double x) {  // twice the third exponential integral: what a slab that swallows lets through of even light
    double sum = 0;
    for (int k = 0; k < 20000; ++k) sum += (k + 0.5) / 2e4 * std::exp(-x / ((k + 0.5) / 2e4)) / 2e4;
    return 2 * sum;
  };
  const double h = 0.998;
  near(mean(in), {e3(h / 4), e3(h), e3(h / 0.5)}, 0.003, "a body within a body");

  // So near the skin that it is matte, or with a part that is, another body turns a way back; and what is all one colour past the
  // primaries leaves the others as they are.
  in.camera = top;
  in.bodies[1].color = {0.6, 0.3, 0.1}, in.bodies[1].inside->free = {};
  near(mean(in), {0.6, 0.3, 0.1}, 0.002, "a matte body within a body");
  in.bodies[1].inside = Body::Inside{.free = even(1e9), .share = 0.75};
  near(mean(in), Vec{0.6, 0.3, 0.1} * 0.25, 0.003, "one that is a quarter matte");
  in.bodies[1].inside.reset(), in.bodies[1].color = {0.8, 0.5, -0.4};
  in.bodies[0].inside->free = Vec{4, 1, 0.5} / std::cbrt(2000.0 * 2000 * 0.5);
  in.bodies[1].place.at.z = -0.6, in.bodies[1].place.z.z = 0.4;  // a fifth of a metre under the skin
  near(mean(in), Vec{0.8 * e3(0.05) * e3(0.05), 0.5 * e3(0.2) * e3(0.2), -0.4 * e3(0.4) * e3(0.4)}, 0.003, "a colour past the primaries");
  EXPECT_THROW((in.bodies[0].through = even(0.1), Stage{in}), std::runtime_error);

  // A sheet: what it sends back of the one side and lets through of the other, no more than all together, and of a lamp behind it.
  World sheet;
  sheet.surfaces = Surfaces::Matte, sheet.sky = {even(0.8), even(0.8), even(0.4)};
  sheet.bodies = {floor_of({{0.3, 0.8, 0.1}, 0, 1})};
  sheet.bodies[0].double_sided = true, sheet.bodies[0].through = Vec{0.5, 0.8, 0};
  sheet.camera = top;
  const Vec back{0.3, 0.5, 0.1}, through{0.5, 0.5, 0};
  for (const bool all : {false, true}) sheet.all_light = all, expect_everywhere(sheet, back * 0.8 + through * 0.4, "a sheet");
  {  // Both its colours pass over to light's primaries, before they are held.
    World other = sheet;
    other.primaries = Primaries::Rec2020, other.bodies[0].through = Vec{0.2, 0.1, 0};
    const Vec want = to_rec2020({0.3, 0.8, 0.1}) * 0.8 + to_rec2020({0.2, 0.1, 0}) * 0.4;
    EXPECT_LT(largest(mean(other).first - want), 1e-3);
  }
  sheet.primaries = Primaries::Srgb, sheet.camera = below;
  for (const bool all : {false, true}) sheet.all_light = all, expect_everywhere(sheet, back * 0.4 + through * 0.8, "a sheet from below");
  sheet.sky = {}, sheet.camera = top;
  sheet.lamps = {{.kind = Lamp::Kind::Sun, .to = unit({0.6, 0, -0.8}), .lux = 2}};
  for (const bool all : {false, true}) sheet.all_light = all, expect_everywhere(sheet, through * (2 * 0.8 / kPi), "a sheet before a lamp");
}

TEST(ExactScene, WhatStandsBesideTheAir) {
  // A lit pane there for some of the shutter before or within what is shown of the air: as if so many shown cards stood there.
  const Look vivid("vivid", "");
  const Ask ask{.width = 2, .height = 1, .tolerance = 0.2, .threads = kThreads};
  World w;
  w.camera = {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 5}}, .perspective = false, .height = 1e-4, .far = 20, .ev100 = std::log2(1 / 1.2)};
  const auto with_pane = [&](const World& w, double z, const Vec& light, int often) {
    std::vector<std::unique_ptr<const Stage>> instants;
    for (int k = 0; k < 10; ++k) {
      World at = w;
      if (k < often) at.bodies = {pane(z, light, 1)};
      instants.push_back(std::make_unique<const Stage>(std::move(at)));
    }
    return draw(instants, vivid, ask);
  };
  const auto cards = [&](double part, const Vec& color, int many, double nearest, double length) {
    World out = w;
    const double alpha = 1 - std::pow(1 - part, 1.0 / many);
    for (int k = 0; k < many; ++k) {
      const Paint paint{Vec{encode(color.x), encode(color.y), encode(color.z)} * alpha, alpha};
      out.cards.push_back({.name = "card", .sheet = std::make_shared<Halves>(paint, paint), .box = {-50, -50, 50, 50}, .place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 5 - nearest - length * (k + 0.5) / many}}, .display_referred = true});
    }
    return out;
  };
  for (const double c : {0.2, 0.4, 0.7}) {
    World glow = w;
    glow.air = {{.kind = Density::Kind::Ball, .place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, -3}}, .display_referred = true, .color = {c, c, c}}};
    for (const double z : {0.0, -6.0}) {
      const double want = with_pane(cards(c, {1, 1, 1}, 1, 8, 0), z, {5, 5, 5}, 1).value[0];
      expect_code(with_pane(glow, z, {5, 5, 5}, 1), 0, decode(want), "a pane at " + std::to_string(z) + " and a shown glow of " + std::to_string(c), 0.3);
    }
  }
  for (const double depth : {0.5, 0.9})
    for (const double at : {0.2, 0.3}) {
      const Vec grey{0.6, 0.6, 0.6};
      World haze = w;
      haze.air = {{.kind = Density::Kind::Haze, .covers = true, .display_referred = true, .color = grey, .amount = depth / 20}};
      const double want = with_pane(cards(1 - std::exp(-depth), grey, 400, 0, 20), 5 - 20 * at, {6, 6, 6}, 2).value[0];
      expect_code(with_pane(haze, 5 - 20 * at, {6, 6, 6}, 2), 0, decode(want), "a pane in a shown haze of " + std::to_string(depth) + " at " + std::to_string(at), 0.3);
    }
  // A dark card that half covers, still, in the middle of a lit glow: the light behind it counts by half, the rest in full.
  World halved = w;
  halved.air = {{.kind = Density::Kind::Ball, .place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, -3}}, .color = {6, 6, 6}}};
  halved.cards = cards(0.5, {}, 1, 8, 0).cards;
  const double half = (0.5 + 0.25 * 0.5) / 0.75, sent = 6 * 0.75 / half;
  expect_code(draw(Stage(halved), vivid, ask), 0, half * pbr_neutral({sent, sent, sent}).x, "a still dark card within a glow", 0.1);
  // A shown card that comes for half the shutter within a lit glow, whose light from beyond the card alone has it before itself.
  for (const double z : {-3.0, -2.6}) {
    World glow = w;
    glow.air = {{.kind = Density::Kind::Ball, .place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, -3}}, .color = {3, 3, 3}}};
    std::vector<std::unique_ptr<const Stage>> instants;
    for (int k = 0; k < 10; ++k) {
      World now = glow;
      if (k < 5) now.cards = cards(0.5, {1, 1, 1}, 1, 5 - z, 0).cards;
      instants.push_back(std::make_unique<const Stage>(std::move(now)));
    }
    // The part of the ball nearer than the card, of radius 1 about -3.
    const auto upto = [](double x) { return x - 2 * x * x * x / 3 + x * x * x * x * x / 5; };  // of (1 - x²)²
    const double before = (upto(1) - upto(z + 3)) / (16.0 / 15), sent = 0.5 + 0.5 * (before + (1 - before) * 0.5);
    const double weight = (1 - before) * 0.75 / sent, V = 0.25 * weight, o = 1 - (1 - before) * (0.25 * 1) / sent * 0.5;
    const double b = (0.25 - V) / (1 - V), light = 3 * sent, want = 0.25 + (1 - b) * o * pbr_neutral({light / o, light / o, light / o}).x;
    expect_code(draw(instants, vivid, ask), 0, want, "a card within a glow at " + std::to_string(z), 0.3);
  }
}

TEST(ExactScene, WhatStandsBeforeTheLight) {
  // A shown white card that half covers a light: what it takes of the picture it keeps, and the light has all of the rest. Over
  // black, grey and white; a glow, a lamp there for a tenth of the shutter, and card and lamp both for that tenth.
  const Look vivid("vivid", "");
  const Ask ask{.width = 2, .height = 1, .tolerance = 0.2, .threads = kThreads};
  const auto look = [](double v) { return pbr_neutral({v, v, v}).x; };
  Card card{.name = "card", .sheet = std::make_shared<Halves>(Paint{Vec{0.5, 0.5, 0.5}, 0.5}, Paint{Vec{0.5, 0.5, 0.5}, 0.5}), .box = {-50, -50, 50, 50}, .display_referred = true};
  World w;
  w.camera = {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 5}}, .perspective = false, .height = 1e-4, .far = 20, .ev100 = std::log2(1 / 1.2)};
  w.cards = {card};
  const double bright = 40;
  for (const double g : {0.0, 0.214, 1.0}) {
    w.background = {g, g, g};
    World glow = w;
    glow.air = {{.kind = Density::Kind::Ball, .place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, -3}}, .color = {bright, bright, bright}}};
    expect_code(draw(Stage(glow), vivid, ask), 0, 0.5 + 0.5 * (g + (1 - g) * look(bright)), "a glow behind a card, over " + std::to_string(g));
    glow.cards[0].place.at = {0, 0, -4};  // behind the glow
    const double below = 0.5 + 0.5 * g;
    expect_code(draw(Stage(glow), vivid, ask), 0, below + (1 - below) * look(bright), "a glow before a card, over " + std::to_string(g));
    for (const bool both : {false, true}) {
      std::vector<std::unique_ptr<const Stage>> instants;
      for (int k = 0; k < 10; ++k) {
        World at = w;
        if (k == 3) at.bodies = {pane(-2, {bright, bright, bright}, 1)};
        else if (both) at.cards.clear();
        instants.push_back(std::make_unique<const Stage>(std::move(at)));
      }
      // The colour beside the light and behind it is the background alone.
      const double o = both ? 0.05 + 0.9 * g : 0.5 + 0.5 * 0.9 * g, half = 0.5;
      const double want = o + (1 - g) * half * look(0.05 * bright / half) + g * 0.05 * look(bright);
      expect_code(draw(instants, vivid, ask), 0, want, std::string(both ? "both" : "the lamp") + " for a tenth, over " + std::to_string(g), 0.3);
    }
  }
}

TEST(ExactScene, LightInWiderPrimaries) {
  // A colour over sRGB's primaries is the same over Rec. 2020's and back, white is white, and red, green and blue are what the
  // two recommendations make of them.
  const Vec red = to_rec2020({1, 0, 0}), mixed{0.2, 0.7, 0.05};
  EXPECT_LT(largest(to_rec2020({1, 1, 1}) - Vec{1, 1, 1}), 1e-12);
  EXPECT_LT(largest(from_rec2020(to_rec2020(mixed)) - mixed), 1e-14);
  EXPECT_LT(largest(red - Vec{0.6274, 0.0691, 0.0164}), 1e-4);
  EXPECT_NEAR(luminance(to_rec2020(mixed), Primaries::Rec2020), luminance(mixed), 2e-4);
  // A painted floor, whose colour a corner's multiplies, under a coloured lamp and a coloured sky, by the page: the matte part is
  // the whole colour's in those primaries. A written card, a written glow and the background stay what they are.
  const Vec base{0.9, 0.1, 0.05}, lamp{1, 0.6, 0.2}, sky{0.2, 0.3, 0.9};
  World w;
  w.primaries = Primaries::Rec2020, w.surfaces = Surfaces::Matte, w.look = "none";
  w.bodies = {floor_of({base, 0, 1})};
  auto shape = std::make_shared<Shape>(*w.bodies[0].shape);
  shape->colors.assign(4, {0.5, 1, 1}), w.bodies[0].shape = shape;
  w.lamps = {{.color = to_rec2020(lamp), .to = {0, 0, 1}, .lux = 1.5}};
  w.sky = {to_rec2020(sky), to_rec2020(sky), to_rec2020(sky)};
  w.camera = looking({0, 0, 1}, 1e-6), w.camera.far = 10;
  w.background = {0.3, 0.6, 0.1};
  const Vec lit = to_rec2020(base * Vec{0.5, 1, 1}) * (to_rec2020(lamp) * (1.5 / kPi) + to_rec2020(sky));
  const auto drawn = [&] {
    const Picture p = draw(Stage(w, kThreads), Look("none", "", Primaries::Rec2020), {.width = 8, .height = 8, .tolerance = 0.1, .threads = kThreads});
    Vec mean;
    for (std::size_t i = 0; i < 64; ++i) mean += Vec{p.value[i * 3], p.value[i * 3 + 1], p.value[i * 3 + 2]} * (255.0 / 64);
    return mean;
  };
  expect_code(drawn(), from_rec2020(lit), "a floor", 0.1);
  w.bodies.clear();
  expect_code(drawn(), w.background, "nothing");
  const Vec glow{0.1, 0.2, 0.7};
  w.air = {{.kind = Density::Kind::Ball, .place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, -3}}, .display_referred = true, .color = glow}};
  expect_code(drawn(), w.background + (Vec{1, 1, 1} - w.background) * glow, "a written glow", 0.01);
  // White metal mirrors a written pane as it is.
  w.air.clear(), w.surfaces = Surfaces::Defined, w.steps = 1, w.lamps.clear();
  w.bodies = {floor_of({{1, 1, 1}, 1, 0.3}), pane(2, {}, 1)};
  w.bodies[1].display_referred = true, w.bodies[1].color = {0.7, 0.2, 0.1}, w.bodies[1].double_sided = true;
  w.camera.place.at.z = 0.05;
  expect_code(drawn(), w.bodies[1].color, "a written pane in a mirror", 0.3);
}

TEST(ExactScene, TheFilmThatKeepsAStrongColour) {
  // C4's page "The look `film`, version 2": its table for an ordinary screen, in over Rec. 2020's primaries.
  struct Row {
    const char* what;
    Vec in, out;
  };
  const Look film("film-2", "", Primaries::Rec2020), of_srgb("film-2", "");
  for (const Row& r : std::initializer_list<Row>{
           {"black", {0.00000000, 0.00000000, 0.00000000}, {0.000000, 0.000000, 0.000000}},
           {"dark grey", {0.02000000, 0.02000000, 0.02000000}, {0.014427, 0.014427, 0.014427}},
           {"grey card", {0.18000000, 0.18000000, 0.18000000}, {0.214848, 0.214848, 0.214848}},
           {"white surface", {1.00000000, 1.00000000, 1.00000000}, {0.607044, 0.607044, 0.607044}},
           {"white lamp", {16.00000000, 16.00000000, 16.00000000}, {0.953325, 0.953325, 0.953325}},
           {"skin in daylight", {0.43369755, 0.31406517, 0.21404659}, {0.474041, 0.312825, 0.230431}},
           {"face by a candle", {0.43766237, 0.20748695, 0.06597905}, {0.565853, 0.216158, 0.072478}},
           {"scarlet", {0.62889340, 0.10472421, 0.03749605}, {0.827294, 0.055355, 0.028665}},
           {"scarlet in shade", {0.06414415, 0.01061062, 0.00378239}, {0.145519, 0.000044, 0.000022}},
           {"blood red, lit twice", {1.14007177, 0.15218858, 0.05005689}, {1.000000, 0.126313, 0.087598}},
           {"sRGB red", {0.62740390, 0.06909729, 0.01639144}, {0.870920, 0.019973, 0.010362}},
           {"orange", {0.70972466, 0.29898239, 0.03839477}, {0.734928, 0.209809, 0.015142}},
           {"half-saturated yellow", {0.93458690, 0.89952422, 0.31950223}, {0.625305, 0.566109, 0.250205}},
           {"yellow-green", {0.77279707, 0.96904473, 0.18904684}, {0.454216, 0.603986, 0.098201}},
           {"sRGB green", {0.32928304, 0.91954040, 0.08801331}, {0.049555, 0.627340, 0.020938}},
           {"cyan", {0.30673950, 0.74699463, 0.96600590}, {0.044401, 0.536218, 0.650752}},
           {"sRGB blue", {0.04331307, 0.01136232, 0.89559525}, {0.000761, 0.032280, 0.924665}},
           {"blue lamp", {0.47572477, 0.31711600, 7.18719653}, {0.361929, 0.473248, 1.000000}},
           {"magenta", {0.65772304, 0.07705091, 0.64330812}, {0.765241, 0.039284, 0.549955}},
           {"flame", {29.15583496, 13.82678210, 3.95080538}, {0.956442, 0.954320, 0.917230}},
           {"red lamp", {38.34611290, 5.99628047, 2.05510820}, {0.964862, 0.852881, 0.828200}},
           {"Rec. 2020 red", {1, 0, 0}, {1.000000, 0.039755, 0.050847}},
           {"neon red, bright", {6, 0.06, 0.02}, {1.000000, 0.403249, 0.385025}},
           {"Rec. 2020 green", {0, 1, 0}, {0.004545, 0.778562, 0.004545}},
           {"teal wall, warm lamp", {0.05, 0.3, 0.16}, {0.000000, 0.369201, 0.174871}},
           {"deep cyan", {0, 0.7, 0.9}, {0.000000, 0.609353, 0.707735}},
           {"Rec. 2020 blue", {0, 0, 1}, {0.005236, 0.042066, 1.000000}},
           {"a channel below 0", {-0.05, 0.4, 0.1}, {0.000000, 0.485921, 0.082967}},
       }) {
    EXPECT_LT(largest(film(r.in) - r.out), 2e-6) << r.what;
    EXPECT_LT(largest(of_srgb(from_rec2020(r.in)) - r.out), 2e-6) << r.what;
  }
  EXPECT_NE(film.definition(), Look("vivid", "").definition());
  // A colour outside sRGB has nothing below 0 for vivid.
  EXPECT_EQ(Look("vivid", "", Primaries::Rec2020)({0, 0.7, 0.9}), pbr_neutral([](Vec c) { return Vec{std::max(c.x, 0.0), c.y, c.z}; }(from_rec2020({0, 0.7, 0.9}))));
}

TEST(ExactScene, SeveralLooksOfOnePicture) {
  // Each look's picture of the same points is within what it states of what it is alone, and they go on until all are.
  World w;
  w.bodies = {floor_of({{0.7, 0.4, 0.2}, 0, 0.5}), quad("post", {0.3, 0, 0.5}, {0.1, 0, 0}, {0, 0, 0.5})};
  w.lamps = {{.to = unit({1, 0.5, 1}), .lux = 9, .across = 0.3}};
  w.sky = {{0.2, 0.3, 0.6}, {0.4, 0.4, 0.4}, {0.1, 0.1, 0.1}};
  w.camera = looking(slanted(50), 2);
  const Stage stage(w, kThreads);
  const Look none("none", ""), vivid("vivid", "");
  Ask ask{.width = 24, .height = 16, .tolerance = 0.4, .threads = kThreads};
  const Picture a = draw(stage, none, ask), b = draw(stage, vivid, ask);
  ask.also = {&vivid};
  const Picture both = draw(stage, none, ask);
  ASSERT_EQ(both.others.size(), 1u);
  std::size_t above = 0;
  for (const auto& [one, other] : {std::pair{&a, &both}, {&b, &both.others[0]}})
    for (std::size_t i = 0; i < one->value.size(); ++i) {
      EXPECT_NEAR(double(one->value[i]) * 255, double(other->value[i]) * 255, 6 * std::hypot(one->error[i], other->error[i]) + 0.01) << i;
      above += other->error[i] > 0.4F;
    }
  EXPECT_LE(above, 12u);
}

TEST(ExactScene, HazeInAMirror) {
  // An even sky in an even haze, as far as the camera sees, in a white metal of any width of its lobe; a white wall has the sky
  // as if there were none. A small thing that glows reaches the metal through the haze, by both ways of finding it.
  const Vec haze{0.2, 0.3, 0.5}, sky{0.6, 0.5, 0.4};
  const double much = 0.03, far = 20, open = std::exp(-much * far);
  for (const bool all : {false, true})
    for (const double roughness : {0.02, 0.5}) {
      World w;
      w.all_light = all, w.steps = all ? 0 : 1;
      w.bodies = {floor_of({{1, 1, 1}, 1, roughness})};
      w.sky = {sky, sky, sky};
      w.air = {{.kind = Density::Kind::Haze, .covers = true, .color = haze, .amount = much}};
      w.camera = looking(slanted(30), 1e-6), w.camera.far = far;
      const double near = std::exp(-much * 0.05);  // from the camera
      const auto seen = [&](const Vec& light) { return light * near + haze * (1 - near); };
      expect_everywhere(w, seen(sky * open + haze * (1 - open)), "haze in a mirror", 0.05);
      w.air[0].display_referred = true;
      const Stage stage(w);
      const Vec got = stage.see(0.5, 0.5, 1, Point(1, 0), {}).radiance / near, want = sky * open + haze * (1 - open);
      for (int k = 0; k < 3; ++k) EXPECT_NEAR(got[k], want[k], roughness < 0.1 ? 0.01 : 0.2) << k;
      w.air[0].display_referred = false;
      if (all) {
        w.surfaces = Surfaces::Matte, w.bodies[0].metalness = 0;
        expect_everywhere(w, seen(sky), "a wall in haze", 0.05);
      }
      if (roughness < 0.1) continue;
      w.surfaces = Surfaces::Mirror, w.sky = {}, w.air[0].color = {}, w.air[0].amount = 0.7;
      const double size = 0.01;
      w.bodies.push_back(quad("small", {0.5, 0, 1}, {size, 0, 0}, {0, size, 0}));
      w.bodies[1].color = {}, w.bodies[1].emission = {4000, 4000, 4000};
      World clear = w;
      clear.air.clear();
      const auto mean = [](const World& x) {
        const Picture p = draw(Stage(x, kThreads), Look("none", ""), {.width = 16, .height = 16, .tolerance = 0.3, .threads = kThreads});
        double sum = 0;
        for (std::size_t i = 0; i < 256; ++i) sum += double(p.radiance[i * 3]) / 256;
        return sum;
      };
      const double without = mean(clear);
      EXPECT_GT(without, 0.02);
      EXPECT_NEAR(mean(w) / without, std::exp(-0.7 * (std::sqrt(1.25) + 0.05)), 0.004) << all;
    }
}

TEST(ExactScene, ASmallLampOutOfFocus) {
  // Half a pixel wide and 300 bright, seen as a disc of 5 pixels' radius: at every place of the disc it is there in
  // 1 of some 300 places on the lens, and shows as so much of its light before a black wall does.
  World w;
  const double pixel = 0.01;  // of a metre at a metre
  w.camera = {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {}}, .height = 1 * pixel, .ev100 = std::log2(1 / 1.2), .aperture = 10 * pixel, .focus = 1e6};
  w.bodies = {quad("lamp", {0, 0, -1}, {0.25 * pixel, 0, 0}, {0, 0.25 * pixel, 0})};
  w.bodies[0].color = {}, w.bodies[0].emission = {300, 300, 300};
  const double share = 0.25 / (kPi * 25);
  const Look film("vivid", "");
  for (const bool wall : {true, false}) {
    World at = w;
    if (wall) {
      at.bodies.push_back(quad("wall", {0, 0, -50}, {500, 0, 0}, {0, 500, 0}));
      at.bodies[1].color = {}, at.bodies[1].roughness = 1;
    }
    const Picture p = draw(Stage(at), film, {.width = 5, .height = 1, .tolerance = 0.5, .least = 1024, .most = 65536, .threads = kThreads});
    for (const int x : {0, 2}) {
      const double got = double(p.value[std::size_t(x) * 3]) * 255, error = double(p.error[std::size_t(x) * 3]);
      EXPECT_NEAR(got, code(filmed(300 * share).x), 4 * error + 0.1) << wall;
      EXPECT_LT(error, 1) << wall;
    }
  }
}

/// A cube of 2 metres, a ball of radius 1 in facets, and a ring about z: closed and facing outward.
/// Black, and bright by itself.
Body glowing(const Vec& middle, const Vec& right, const Vec& up, double light) {
  Body b = quad("glowing", middle, right, up);
  b.color = {}, b.roughness = 1, b.emission = {light, light, light};
  return b;
}
/// A row of pixels, of which 1000 are a metre at a metre, through a lens of 0.3 metres that is sharp at 10.
Camera open_lens() {
  return {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {}}, .height = 1e-3, .ev100 = std::log2(1 / 1.2), .aperture = 0.3, .focus = 10};
}
/// Of all values against `want`, by the errors stated.
void expect_stated(const Picture& p, const std::vector<double>& want, const std::string& what, double most = 0.5) {
  double squares = 0;
  for (std::size_t i = 0; i < want.size(); ++i) {
    const double got = double(p.value[i * 3]) * 255, error = double(p.error[i * 3]);
    EXPECT_NEAR(got, want[i], 4 * error + 0.05) << what << ", " << i;
    EXPECT_LT(error, most) << what << ", " << i;
    squares += std::pow((got - want[i]) / (error + 0.02), 2);
  }
  EXPECT_LT(std::sqrt(squares / double(want.size())), 1.2 + 1.5 / std::sqrt(double(want.size()))) << what;
}

TEST(ExactScene, LightThroughAPartOfTheLens) {
  // A lamp just before the lens, in the way of so much of it: every pixel sees that share of its light, or with light beside
  // it what the two are together. First an eighth to a half by angle, then rectangles inside the lens, down to 1 in 2000 of it.
  constexpr int n = 6;
  struct Part {
    double x0, x1, y0, y1, share;
  };
  const auto rect = [](double x0, double x1, double y0, double y1) { return Part{x0, x1, y0, y1, (x1 - x0) * (y1 - y0) / (kPi * 0.15 * 0.15)}; };
  const std::vector<Part> parts = {{0, 9, 0, 9, 0.25}, {-9, 0, 0, 9, 0.25}, {-9, 9, -9, 0, 0.5}, {0, 9, -9, 9, 0.5}, rect(0, 0.1, 0, 0.1), rect(-0.1, -0.05, 0.02, 0.1), rect(0.03, 0.08, -0.09, -0.04), rect(-0.0955, -0.0855, 0.031, 0.0345)};
  const Look film("vivid", "");
  for (const Part& part : parts)
    for (const double light : {2.0, 60.0})
      for (const double beside : {0.0, 0.3}) {
        World w;
        w.camera = open_lens();
        w.bodies = {glowing({(part.x0 + part.x1) / 2, (part.y0 + part.y1) / 2, -1e-3}, {(part.x1 - part.x0) / 2, 0, 0}, {0, (part.y1 - part.y0) / 2, 0}, light),
                    glowing({0, 0, -10}, {50, 0, 0}, {0, 50, 0}, beside)};
        const Picture p = draw(Stage(w), film, {.width = n, .height = 1, .most = 65536, .threads = kThreads});
        expect_stated(p, std::vector<double>(n, code(filmed(light * part.share + beside * (1 - part.share)).x)), std::to_string(part.share) + " of " + std::to_string(light) + " beside " + std::to_string(beside), part.share < 1e-3 ? 1 : 0.5);
      }
}

TEST(ExactScene, ARareLightBesideASteadyOne) {
  // In the left of a pixel a steady bright wall, in its right a black one, and before both a small lamp that a few of the
  // points through the lens meet. The wall's light must not make up for what the right half lacks.
  constexpr int n = 4;
  const Look film("vivid", "");
  for (const double wall : {0.5, 20.0}) {
    World w;
    w.camera = open_lens();
    w.bodies = {glowing({0.0301, 0.0201, -1e-3}, {0.004, 0, 0}, {0, 0.004, 0}, 100), glowing({0, 0, -10.1}, {500, 0, 0}, {0, 500, 0}, 0)};
    // Stripes half a pixel wide, sharp.
    for (int x = 0; x < n; ++x) w.bodies.push_back(glowing({(x - n / 2 + 0.25) * 0.01, 0, -10}, {0.0025, 0, 0}, {0, 50, 0}, wall));
    const double share = 0.008 * 0.008 / (kPi * 0.15 * 0.15);
    const Picture p = draw(Stage(w), film, {.width = n, .height = 1, .most = 65536, .threads = kThreads});
    expect_stated(p, std::vector<double>(n, code((filmed(100 * share + wall * (1 - share)) + filmed(100 * share)).x / 2)), "beside " + std::to_string(wall));
  }
}

TEST(ExactScene, TheErrorIsWhatManyMorePointsChange) {
  // Things out of focus before others, under a small sun and a sky, in a row of pixels: with 16 times the points, four times
  // as many at each place, they change by what was stated.
  World w;
  w.camera = open_lens();
  w.camera.height = 0.02, w.camera.focus = 3, w.camera.aperture = 0.08, w.camera.ev100 = 0;
  w.sky = {{0.2, 0.3, 0.5}, {0.4, 0.4, 0.4}, {}};
  w.bodies = {quad("paper", {0, 0, -3}, {3, 0, 0}, {0, 3, 0})};
  w.bodies[0].color = {0.6, 0.5, 0.4}, w.bodies[0].roughness = 0.3;
  for (int k = 0; k < 12; ++k) w.bodies.push_back(glowing({0.05 * k - 0.29, 0.002 * (k % 5), -1.0 - 0.17 * k}, {k % 3 ? 0.0004 : 0.004, 0, 0}, {0, k % 2 ? 0.0004 : 0.5, 0}, k % 3 ? 400 : 1.5));
  w.lamps = {{.to = slanted(40), .lux = 6, .across = 0.1}};
  const Look film("vivid", "");
  Ask ask{.width = 24, .height = 2, .tolerance = 0.5, .most = 65536, .threads = kThreads};
  const Picture few = draw(Stage(w), film, ask);
  ask.times = 16, ask.seed = 7;
  const Picture many = draw(Stage(w), film, ask);
  double squares = 0, over = 0;
  for (std::size_t i = 0; i < few.value.size(); ++i) {
    const double off = double(few.value[i] - many.value[i]) * 255 / (std::hypot(double(few.error[i]), double(many.error[i])) + 0.01);
    squares += off * off, over += std::fabs(off) > 4;
  }
  EXPECT_LT(std::sqrt(squares / double(few.value.size())), 1.4);
  EXPECT_LE(over, 2);
}

TEST(ExactScene, AGapBesideAnOverlay) {
  // An opaque black sheet leaves a strip at each pixel's right open. Behind it a white thing begins in the strip's middle:
  // the strip shows half of it, and all of the pixel next to nothing.
  struct Sheet : Over {
    double gap;
    explicit Sheet(double g) : gap(g) {}
    Paint mean(int, int) const override { return {{}, 1 - gap}; }
    double error(int, int) const override { return 0; }
    double alpha(double x, double) const override { return x - std::floor(x) < 1 - gap ? 1 : 0; }
  };
  constexpr int n = 8;
  for (const LookAt at : {LookAt::Place, LookAt::Pixel})
    for (const double gap : {0.1, 0.02, 0.003}) {
      const Sheet sheet(gap);
      World w;
      w.camera = {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 5}}, .perspective = false, .height = 1};
      for (int x = 0; x < n; ++x) {
        w.bodies.push_back(quad("strip", {x - n / 2 + 1 - gap / 4, 0, 0}, {gap / 4, 0, 0}, {0, 5, 0}));
        w.bodies.back().display_referred = true, w.bodies.back().color = {1, 1, 1};
      }
      const Stage stage(w);
      Ask ask{.look_at = at, .width = n, .height = 1, .most = 65536, .threads = kThreads, .over = {&sheet}};
      const double want = 255 * gap * encode(0.5);
      expect_stated(draw(stage, Look("none", ""), ask), std::vector<double>(n, want), "a gap of " + std::to_string(gap));
      // With too few points to find it the error says so.
      ask.least = ask.most = 16;
      const Picture poor = draw(stage, Look("none", ""), ask);
      for (std::size_t i = 0; i < std::size_t(n); ++i) EXPECT_NEAR(double(poor.value[i * 3]) * 255, want, 4 * double(poor.error[i * 3])) << gap;
    }
}

TEST(ExactScene, WhatAnOverlayLeavesOpenIsWhatShows) {
  // A black sheet over nine tenths of each pixel. What it hides, a bright wall, says nothing of how sure the light in the open
  // tenth is, where a lamp comes through a hundredth of the lens.
  struct Sheet : Over {
    double from, to;
    Sheet(double f, double t) : from(f), to(t) {}
    Paint mean(int, int) const override { return {{}, to - from}; }
    double error(int, int) const override { return 0; }
    double alpha(double x, double) const override { return x - std::floor(x) >= from && x - std::floor(x) < to ? 1 : 0; }
  };
  constexpr int n = 8;
  const Look film("vivid", "");
  const double share = 0.0266 * 0.0266 / (kPi * 0.15 * 0.15), light = 0.1 / share;
  const Sheet sheet(0, 0.9);
  World w;
  w.camera = open_lens();
  w.bodies = {glowing({0.05, 0.03, -1e-3}, {0.0133, 0, 0}, {0, 0.0133, 0}, light), glowing({0, 0, -10.1}, {500, 0, 0}, {0, 500, 0}, 0)};
  for (int x = 0; x < n; ++x) w.bodies.push_back(glowing({(x - n / 2 + 0.45) * 0.01, 0, -10}, {0.0045, 0, 0}, {0, 50, 0}, 20));
  const Picture p = draw(Stage(w), film, {.width = n, .height = 1, .tolerance = 0.5, .most = 65536, .threads = kThreads, .over = {&sheet}});
  expect_stated(p, std::vector<double>(n, 25.5 * encode(filmed(0.1).x)), "a tenth open", 0.7);
  // Two instants of which one leaves the left half open and the other the right, before a wall that is white on the left: the
  // means are alike and the light is not.
  const Sheet right(0.5, 1), left(0, 0.5);
  std::vector<std::unique_ptr<const Stage>> two;
  for (int k = 0; k < 2; ++k) {
    World at;
    at.camera = {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 5}}, .perspective = false, .height = 1};
    at.bodies = {quad("white", {-50, 0, 0}, {50, 0, 0}, {0, 50, 0})};
    at.bodies[0].display_referred = true, at.bodies[0].color = {1, 1, 1};
    two.push_back(std::make_unique<const Stage>(std::move(at)));
  }
  for (const LookAt at : {LookAt::Place, LookAt::Pixel}) {
    const Picture q = draw(two, Look("none", ""), {.look_at = at, .width = 1, .height = 1, .most = 65536, .threads = 1, .over = {&right, &left}});
    EXPECT_NEAR(double(q.value[0]) * 255, code(Vec{1, 1, 1} * (decode(0.5) / 2)).x, 4 * double(q.error[0]) + 0.05);
  }
}

TEST(ExactScene, PlacesUnderAnOverlayThatChanges) {
  // A light that is there for a part of the shutter, under a veil that changes with it: each class is seen through the look
  // by itself, of every instant in it, at given places as over the whole pixel, whether or not the instants are a power of two.
  struct Veil : Over {
    double a;
    explicit Veil(double alpha) : a(alpha) {}
    Paint mean(int, int) const override { return {Vec{0.5, 0.5, 0.5} * a, a}; }
    double error(int, int) const override { return 0; }
    double alpha(double, double) const override { return a; }
  };
  for (const std::size_t many : {5u, 16u}) {
    std::vector<World> worlds(many);
    std::vector<std::unique_ptr<Veil>> veils;
    std::vector<const Over*> over;
    Vec want, light;
    double held = 0;
    for (std::size_t k = 0; k < many; ++k) {
      const double glow = k % 3 == 1 ? 30 : 0.02, a = double(k / 3) / double(many);  // three instants to a class
      worlds[k].camera = looking({0, 0, 1}, 1e-6), worlds[k].bodies = {pane(0.01, {glow, glow, glow}, 1)};
      veils.push_back(std::make_unique<Veil>(a)), over.push_back(veils.back().get());
      light += Vec{glow, glow, glow}, ++held;
      if (k % 3 == 2 || k + 1 == many) {
        const double shows = decode(0.5 * a + (1 - a) * encode(filmed(light.x / held).x));
        want += Vec{shows, shows, shows} * (held / double(many)), light = {}, held = 0;
      }
    }
    const Trees trees(worlds);
    std::vector<std::unique_ptr<const Stage>> stages;
    for (const World& w : worlds) stages.push_back(std::make_unique<const Stage>(w, trees, 1));
    for (const int places : {0, 4}) {
      Ask ask{.width = 4, .height = 1, .tolerance = 0.5, .most = 65536, .threads = kThreads, .over = over};
      if (places) ask.places = sample_places(places);
      expect_stated(draw(stages, Look("vivid", ""), ask), std::vector<double>(4, code(want.x)), std::to_string(many) + " instants, places " + std::to_string(places), 1);
    }
  }
}

TEST(ExactScene, EveryGivenPlaceIsLookedAt) {
  // One of a pixel's four places sees a lamp through a hundredth of the lens, the others a black wall: whichever it is, it
  // gets its points.
  const std::vector<Pair> places = sample_places(4);
  const Look film("vivid", "");
  for (const Pair& lit : places) {
    World w;
    w.camera = open_lens();
    w.bodies = {glowing({(lit.a - 0.5) * 1e-2, 0, -10}, {1e-4, 0, 0}, {0, 50, 0}, 5), glowing({0, 0, -10.1}, {50, 0, 0}, {0, 50, 0}, 0)};
    // A dark sheet with a hole in it hides the stripe from the rest of the lens.
    Body sheet = glowing({0, 0, -1e-3}, {9, 0, 0}, {0, 9, 0}, 0);
    auto holed = std::make_shared<Shape>();
    const double r = 0.0133;  // the hole's half side: its share is 4 r² / (pi 0.15²)
    for (const double y : {-9.0, -r, r, 9.0})
      for (const double x : {-9.0, -r, r, 9.0}) holed->points.push_back({x, y, 0});
    for (std::uint32_t j = 0; j < 3; ++j)
      for (std::uint32_t i = 0; i < 3; ++i)
        if (i != 1 || j != 1) holed->triangles.push_back({4 * j + i, 4 * j + i + 1, 4 * j + i + 5}), holed->triangles.push_back({4 * j + i, 4 * j + i + 5, 4 * j + i + 4});
    sheet.shape = holed, sheet.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, -1e-3}}, sheet.double_sided = true;
    w.bodies.push_back(sheet);
    const double share = 4 * r * r / (kPi * 0.15 * 0.15);
    const Picture p = draw(Stage(w), film, {.width = 1, .height = 1, .tolerance = 0.5, .most = 65536, .places = places, .threads = kThreads});
    expect_stated(p, {code(filmed(5 * share).x / 4)}, "the place at " + std::to_string(lit.a), 1);
  }
}

/// Of rings of points about z, each closed, from one to the next round and round.
std::shared_ptr<Shape> ring_shape(double radius, double thick, std::uint32_t n) {
  auto s = std::make_shared<Shape>();
  for (std::uint32_t i = 0; i < n; ++i)
    for (std::uint32_t j = 0; j < n; ++j) {
      const double a = 2 * kPi * i / n, b = 2 * kPi * j / n, r = radius + thick * std::cos(b);
      s->points.push_back({r * std::cos(a), r * std::sin(a), thick * std::sin(b)});
      const std::uint32_t p = i * n + j, q = (i + 1) % n * n + j, u = i * n + (j + 1) % n, v = (i + 1) % n * n + (j + 1) % n;
      s->triangles.push_back({p, q, v}), s->triangles.push_back({p, v, u});
    }
  return s;
}
std::shared_ptr<Shape> ball_shape(std::uint32_t n) {
  auto s = std::make_shared<Shape>();
  s->points = {{0, 0, -1}, {0, 0, 1}};
  for (std::uint32_t i = 1; i < n; ++i)
    for (std::uint32_t j = 0; j < 2 * n; ++j) {
      const double a = kPi * i / n - kPi / 2, b = kPi * j / n;
      s->points.push_back({std::cos(a) * std::cos(b), std::cos(a) * std::sin(b), std::sin(a)});
    }
  const auto at = [&](std::uint32_t i, std::uint32_t j) { return 2 + (i - 1) * 2 * n + j % (2 * n); };
  for (std::uint32_t j = 0; j < 2 * n; ++j) {
    s->triangles.push_back({0, at(1, j + 1), at(1, j)}), s->triangles.push_back({1, at(n - 1, j), at(n - 1, j + 1)});
    for (std::uint32_t i = 1; i + 1 < n; ++i) s->triangles.push_back({at(i, j), at(i, j + 1), at(i + 1, j + 1)}), s->triangles.push_back({at(i, j), at(i + 1, j + 1), at(i + 1, j)});
  }
  return s;
}
/// Shows its own colour, and another where it is cut.
Body cut_body(std::shared_ptr<const Shape> shape, const Vec& skin, const Vec& face, std::vector<std::uint32_t> by) {
  return {.name = "body", .shape = std::move(shape), .color = skin, .display_referred = true, .cut_by = std::move(by), .solid = true, .cut_color = face};
}

TEST(ExactScene, SolidsCutOpen) {
  // What random rays meet first of a ring, a cube and three balls in one another, cut by each shape and by two at once,
  // against small steps along the ray and what lies in each body and in no cutter there.
  using Kind = Cutter::Shape;
  const Frame f(unit(Vec{0.3, -0.5, 0.8}));
  const Place leaning{f.x, f.y, f.z, {0.15, -0.1, 0.2}};
  const std::vector<std::vector<Cutter>> cuts = {{{Kind::HalfSpace, leaning}},
                                                 {{Kind::Box, {leaning.x * 1.4, leaning.y * 1.5, leaning.z * 5, leaning.at + leaning.x * 0.6}}},
                                                 {{Kind::Ball, {leaning.x * 2.2, leaning.y * 1.9, leaning.z * 2, {0.5, 0.2, 0.7}}}},
                                                 {{Kind::Cylinder, {leaning.x * 1.6, leaning.y * 1.4, leaning.z * 1.8, {0.3, 0.1, 0.7}}}},
                                                 {{Kind::HalfSpace, leaning}, {Kind::Ball, {{1.6, 0, 0}, {0.3, 1.6, 0}, {0, 0, 1.6}, {-0.5, 0.2, -0.6}}}}};
  struct Whole {
    Body body;
    std::function<double(const Vec&)> depth;  // over 0 in it, in its own space
  };
  const auto in_ball = [](const Vec& p) { return 1 - length(p); };
  const auto ball = ball_shape(120);
  const std::vector<std::vector<Whole>> things = {
      {{cut_body(cube_shape(), {1, 0, 0}, {0, 1, 0}, {}), [](const Vec& p) { return 1 - largest(p); }}},
      {{cut_body(ring_shape(0.8, 0.4, 240), {1, 0, 0}, {0, 1, 0}, {}), [](const Vec& p) { return 0.4 - std::hypot(std::hypot(p.x, p.y) - 0.8, p.z); }}},
      {{cut_body(ball, {1, 0, 0}, {0, 1, 0}, {}), in_ball}, {cut_body(ball, {0, 0, 1}, {1, 1, 0}, {}), in_ball}, {cut_body(ball, {0, 1, 1}, {1, 0, 1}, {}), in_ball}}};
  for (std::size_t t = 0; t < things.size(); ++t)
    for (std::size_t c = 0; c < cuts.size(); ++c) {
      World w;
      w.cutters = cuts[c];
      const double sizes[] = {1, 0.7, 0.45};
      for (std::size_t k = 0; k < things[t].size(); ++k) {
        Body b = things[t][k].body;
        for (std::uint32_t j = 0; j < w.cutters.size(); ++j) b.cut_by.push_back(j);
        const double s = sizes[k] * (c == 1 ? -1 : 1);  // mirrored, it is a body as well
        b.place = {{s, 0, 0}, {0, sizes[k], 0}, {0, 0, sizes[k]}, {0.1 * double(k), 0, 0}};
        w.bodies.push_back(b);
      }
      const auto in_cutter = [&](const Vec& at) {
        for (const Cutter& x : w.cutters) {
          const Vec p = x.place.inverse().point(at);
          if (x.shape == Kind::HalfSpace ? p.z > 0 : x.shape == Kind::Box ? largest(p) < 0.5 : x.shape == Kind::Ball ? length(p) < 0.5 : std::hypot(p.x, p.y) < 0.5 && std::fabs(p.z) < 0.5) return true;
        }
        return false;
      };
      int wrong = 0, faces = 0, rings[3] = {0, 0, 0};
      constexpr std::uint32_t kViews = 12, kRays = kSanitized ? 12 : 250;
      constexpr int kSteps = 6000;
      std::optional<Stage> stage;
      Frame of({0, 0, 1});
      for (std::uint32_t i = 0; i < kViews * kRays; ++i) {
        if (i % kRays == 0) {
          const Pair p = Point(31, i / kRays).pair(0);
          const double up = 2 * p.a - 1, turn = 2 * kPi * p.b, flat = std::sqrt(1 - up * up);
          of = Frame({flat * std::cos(turn), flat * std::sin(turn), up});
          w.camera = {.place = {of.x, of.y, of.z, of.z * 4}, .perspective = false, .height = 2.6};
          stage.emplace(w, kThreads);
        }
        const Pair q = Point(32, i).pair(0);
        const Vec from = of.z * 4 + of.x * (2.6 * q.a - 1.3) + of.y * (1.3 - 2.6 * q.b);
        const auto inside = [&](double at) {  // the smallest that is there
          const Vec x = from - of.z * at;
          int found = -1;
          for (std::size_t k = 0; k < w.bodies.size(); ++k)
            if (things[t][k].depth(w.bodies[k].place.inverse().point(x)) > 0) found = int(k);
          return found;
        };
        Vec want;
        double last = 0;
        for (int j = 1; j <= kSteps; ++j) {
          const double at = 8.0 * j / kSteps;
          const int now = inside(at);
          if (now >= 0 && !in_cutter(from - of.z * at)) {
            double a = last, b = at;
            for (int m = 0; m < 50; ++m) {
              const double middle = (a + b) / 2;
              (inside(middle) >= 0 && !in_cutter(from - of.z * middle) ? b : a) = middle;
            }
            const bool face = in_cutter(from - of.z * (b - 1e-7)) && inside(b - 1e-7) >= 0;
            const Body& body = w.bodies[std::size_t(inside(b + 1e-7))];
            want = face ? body.cut_color : body.color, faces += face, rings[inside(b + 1e-7)] += face;
            break;
          }
          last = at;
        }
        wrong += !(stage->see(q.a, q.b, 1, Point(1, 0), {}).display == want);
      }
      EXPECT_LE(wrong, 12) << "thing " << t << ", cut " << c;  // near an edge, by the facets and the steps
      EXPECT_GT(faces, 100) << t << ", " << c;
      if (t == 2) EXPECT_GT(std::min({rings[0], rings[1], rings[2]}), 5) << c << ": " << rings[0] << ", " << rings[1] << ", " << rings[2];
    }
}

TEST(ExactScene, ABodyOfSeveralSurfaces) {
  // A cube whose six sides are surfaces of their own, cut through the middle: the face looks as the first says, glows as it
  // does, and lies over that of a larger cube about it. Without the first the others are sheets, whose backs show.
  const auto whole = cube_shape();
  World w;
  w.camera = {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 6}}, .perspective = false, .height = 6};
  w.cutters = {{Cutter::Shape::HalfSpace, {}}};
  for (std::size_t k = 0; k < 6; ++k) {
    auto side = std::make_shared<Shape>(*whole);
    side->triangles = {whole->triangles[2 * k], whole->triangles[2 * k + 1]};
    Body b = cut_body(side, {1, 0, 0}, {0, 0.25, 0}, {0});
    b.node = std::uint32_t(k), b.solid = k == 0, b.with = k ? 0 : -1, b.double_sided = true;
    w.bodies.push_back(b);
  }
  w.bodies.push_back(cut_body(whole, {1, 1, 0}, {0, 0, 1}, {0}));
  w.bodies.back().place = {{2, 0, 0}, {0, 2, 0}, {0, 0, 2}, {}};
  EXPECT_EQ(Stage(w).see(0.5, 0.5, 1, Point(1, 0), {}).display, (Vec{0, 0.25, 0}));
  EXPECT_EQ(Stage(w).see(0.5 + 1.5 / 6, 0.5, 1, Point(1, 0), {}).display, (Vec{0, 0, 1}));
  w.bodies[0].display_referred = false, w.bodies[0].cut_emission = {0.1, 0.2, 0.3};
  EXPECT_EQ(Stage(w).see(0.5, 0.5, 1, Point(1, 0), {}).radiance, (Vec{0.1, 0.2, 0.3}));
  World open = w;
  open.bodies.pop_back(), open.bodies.erase(open.bodies.begin());
  for (Body& b : open.bodies) b.with = -1;
  const Vec seen = Stage(open).see(0.5, 0.5, 1, Point(1, 0), {}).display;
  EXPECT_TRUE(seen == (Vec{1, 0, 0}) || seen == Vec{}) << seen.x << seen.y << seen.z;  // the far side, unless that was the first
  EXPECT_FALSE(seen == (Vec{0, 0.25, 0}));
}

TEST(ExactScene, TheSmallestOfSeveralBodies) {
  // A ball in a cube whose sides are surfaces of their own, in either order and with each side as the first: the ball's face
  // shows. Of two equal cubes the later one's does, turned or not. And a side that has faded away still bounds its cube.
  const auto whole = cube_shape();
  const Vec outer{0, 0.25, 0}, inner{0, 0, 1};
  const Camera above{.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.03, 0.02, 6}}, .perspective = false, .height = 6};
  const auto at = [&](const World& w, double x) { return Stage(w).see(0.5 + x / 6, 0.5, 1, Point(1, 0), {}).display; };
  for (const Place& place : {Place{}, Place{{-1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {}}})
    for (std::size_t first = 0; first < 6; ++first) {
      World w;
      w.camera = above, w.cutters = {{Cutter::Shape::HalfSpace, {}}};
      for (std::size_t k = 0; k < 6; ++k) {
        auto side = std::make_shared<Shape>(*whole);
        const std::size_t f = (first + k) % 6;
        side->triangles = {whole->triangles[2 * f], whole->triangles[2 * f + 1]};
        Body b = cut_body(side, {1, 0, 0}, outer, {0});
        b.solid = k == 0, b.with = k ? 0 : -1, b.double_sided = true, b.place = place;
        w.bodies.push_back(b);
      }
      World about = w;
      w.bodies.push_back(cut_body(ball_shape(16), {1, 1, 0}, inner, {0}));
      w.bodies.back().place = {{0.7, 0, 0}, {0, 0.7, 0}, {0, 0, 0.7}, {}};
      EXPECT_EQ(at(w, 0), inner) << first;
      EXPECT_EQ(at(w, 0.95), outer) << first;
      std::swap(w.bodies.front().shape, w.bodies[3].shape);
      EXPECT_EQ(at(w, 0), inner) << first;
      w.bodies[1].opacity = 0;  // seen from the side that has faded: nothing before the cube, and its face in the cut
      EXPECT_EQ(at(w, 0.95), outer) << first;
      EXPECT_EQ(at(w, 1.5), Vec{}) << first;
      about.cutters[0].place = {{0, 0, -1}, {0, 1, 0}, {1, 0, 0}, {0.5, 0, 0}};  // what is beyond x = 1/2
      for (std::size_t k = 1; k < 6; ++k) {
        World gone = about;
        gone.bodies[k].opacity = 0;
        gone.camera = {.place = {{0, 1, 0}, {0, 0, 1}, {1, 0, 0}, {6, 0.03, 0.02}}, .perspective = false, .height = 6};
        EXPECT_EQ(at(gone, 0), outer) << first << ", " << k;
        EXPECT_EQ(at(gone, 1.5), Vec{}) << first << ", " << k;
      }
    }
  for (const double turn : {0.0, 0.7, 1.1}) {
    World w;
    w.camera = above, w.cutters = {{Cutter::Shape::HalfSpace, {}}};
    w.bodies = {cut_body(whole, {1, 0, 0}, outer, {0}), cut_body(whole, {1, 0, 0}, inner, {0})};
    for (const std::size_t turned : {0u, 1u}) {
      w.bodies[turned].place = {{std::cos(turn), std::sin(turn), 0}, {-std::sin(turn), std::cos(turn), 0}, {0, 0, 1}, {}}, w.bodies[1 - turned].place = {};
      EXPECT_EQ(at(w, 0), inner) << turn;
    }
  }
}

TEST(ExactScene, ARayThroughABodysEdge) {
  // A prism whose back edge and front corner the ray meets exactly: before it in the air a cutter leaves nothing, and in it a
  // face. And a cube along a face's diagonal, where two triangles share each edge that it passes.
  auto prism = std::make_shared<Shape>();
  prism->points = {{-1, -1, 1}, {1, -1, 1}, {0, -1, -1}, {-1, 1, 1}, {1, 1, 1}, {0, 1, -1}};
  prism->triangles = {{0, 2, 1}, {3, 4, 5}, {0, 1, 4}, {0, 4, 3}, {1, 2, 5}, {1, 5, 4}, {2, 0, 3}, {2, 3, 5}};
  World w;
  w.camera = {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 6}}, .perspective = false, .height = 4};
  const Vec skin{1, 0, 0}, face{0, 1, 0};
  for (const auto& shape : {std::shared_ptr<const Shape>(prism), std::shared_ptr<const Shape>(cube_shape())})
    for (const bool in_it : {false, true}) {
      w.cutters = {{Cutter::Shape::Box, {{5, 0, 0}, {0, 5, 0}, {0, 0, 1}, {0, 0, in_it ? 0.9 : 3.0}}}};
      w.bodies = {cut_body(shape, skin, face, {0})};
      const Stage stage(w);
      for (const auto& [x, y] : std::initializer_list<std::pair<double, double>>{{0.5, 0.5}, {0.5, 0.4}, {0.5 + 1e-7, 0.4}, {0.45, 0.45}, {0.45, 0.55}, {0.5, 0.3}})
        EXPECT_EQ(stage.see(x, y, 1, Point(1, 0), {}).display, in_it ? face : skin) << in_it << ", " << x << ", " << y;
    }
}

TEST(ExactScene, WhatCutsLeaveForLight) {
  const auto along = [](const Vec& z, const Vec& at) {
    const Frame f(z);
    return Place{f.x, f.y, f.z, at};
  };
  World w;
  w.camera = looking({0, 0, 1}, 1e-6), w.camera.place.at = {0.2, 0.1, 5};
  w.surfaces = Surfaces::Matte;
  Body ball = cut_body(ball_shape(40), {1, 1, 1}, {0.5, 0.5, 0.5}, {0});
  ball.display_referred = false, ball.roughness = 1;
  const Vec slope = unit({0.6, 0, 0.8}), sun = unit({0.1, -0.2, 0.9});
  const auto seen = [&] { return Stage(w).see(0.5, 0.5, 1, Point(3, 0), {}); };
  // A slanted face faces its cutter, whose light it has.
  w.bodies = {ball}, w.cutters = {{Cutter::Shape::HalfSpace, along(slope, {})}};
  w.lamps = {{.to = sun, .lux = 2}};
  EXPECT_NEAR(seen().radiance.x, 0.5 * 2 / kPi * dot(slope, sun), 1e-9);
  w.bodies[0].place = {{-1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {}};
  EXPECT_NEAR(seen().radiance.x, 0.5 * 2 / kPi * dot(slope, sun), 1e-9);
  w.bodies[0].place = {};
  // A slab between two half spaces lets no light through to a floor; and two that meet leave nothing.
  Body floor = quad("floor", {0, 0, -3}, {50, 0, 0}, {0, 50, 0});
  floor.color = {1, 1, 1};
  w.bodies = {floor, ball}, w.bodies[1].cut_by = {0, 1};
  w.camera.place.at = {0.2, 0.1, -2};
  w.lamps[0].to = {0, 0, 1};
  for (const double half : {0.1, 1e-4, 0.0}) {
    w.cutters = {{Cutter::Shape::HalfSpace, along({0, 0, 1}, {0, 0, half})}, {Cutter::Shape::HalfSpace, along({0, 0, -1}, {0, 0, -half})}};
    EXPECT_NEAR(seen().radiance.x, half > 0 ? 0 : 2 / kPi, 1e-9) << half;
  }
  w.camera.place.at = {0.2, 0.1, 5};
  EXPECT_NEAR(seen().radiance.x, 2 / kPi, 1e-9);
  // Half see-through, a slab is crossed twice.
  w.cutters = {{Cutter::Shape::HalfSpace, along({0, 0, 1}, {0, 0, 0.1})}, {Cutter::Shape::HalfSpace, along({0, 0, -1}, {0, 0, -0.1})}};
  w.bodies[1].opacity = 0.5, w.camera.place.at = {0.2, 0.1, -2};
  EXPECT_NEAR(seen().radiance.x, 2 / kPi / 4, 1e-9);
}

TEST(ExactScene, CutsAtABodysOwnSide) {
  // A cutter whose surface lies in a cube's side: outside it the side shows, and inside it, a slab deep, the face below.
  World w;
  w.camera = looking({0, 0, 1}, 1e-6), w.camera.place.at = {0.2, 0.1, 5};
  w.bodies = {cut_body(cube_shape(), {1, 0, 0}, {0, 1, 0}, {0})};
  const auto shown = [&](Cutter c) {
    w.cutters = {c};
    return Stage(w).see(0.5, 0.5, 1, Point(3, 0), {}).display;
  };
  using Kind = Cutter::Shape;
  const Vec skin{1, 0, 0}, face{0, 1, 0};
  EXPECT_EQ(shown({Kind::HalfSpace, {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 1}}}), skin);
  EXPECT_EQ(shown({Kind::Box, {{4, 0, 0}, {0, 4, 0}, {0, 0, 1}, {0, 0, 1.5}}}), skin);
  EXPECT_EQ(shown({Kind::Box, {{4, 0, 0}, {0, 4, 0}, {0, 0, 0.5}, {0, 0, 0.75}}}), face);
  EXPECT_EQ(shown({Kind::HalfSpace, {{1, 0, 0}, {0, -1, 0}, {0, 0, -1}, {0, 0, -1}}}), skin);  // from its far side down
  EXPECT_EQ(shown({Kind::Ball, {{4, 0, 0}, {0, 4, 0}, {}, {0, 0, 1}}}), skin);                  // pressed flat it takes nothing
  // All of it, and a sheet, of which the inside shows.
  EXPECT_EQ(shown({Kind::Box, {{2, 0, 0}, {0, 2, 0}, {0, 0, 2}, {}}}), Vec{});
  w.bodies[0].solid = false, w.bodies[0].double_sided = true, w.bodies[0].cut_color = {0, 0, 1};
  EXPECT_EQ(shown({Kind::Box, {{4, 0, 0}, {0, 4, 0}, {0, 0, 0.5}, {0, 0, 0.75}}}), skin);
}

TEST(ExactScene, AnEdgeUnderAnOverlay) {
  // Root I4's own case: a pixel half white and half black, half under an opaque white sheet. 128 with the sheet over the
  // white half, 255 with it over the black one. Then a half-open sheet over a third of it, by I4's formula.
  struct Sheet : Over {
    double from, to, opacity;
    Vec color;
    Sheet(double f, double t, double o, Vec c) : from(f), to(t), opacity(o), color(c) {}
    Paint mean(int, int) const override { return {color * (opacity * (to - from)), opacity * (to - from)}; }
    double error(int, int) const override { return 0; }
    double alpha(double x, double) const override { return x >= from && x < to ? opacity : 0; }
  };
  World w;
  Body half = quad("half", {-50, 0, 0}, {50, 0, 0}, {0, 50, 0});
  half.color = {}, half.emission = {1, 1, 1};
  w.bodies = {half};  // its edge runs down the middle of the pixel; its right is the black background
  w.camera = looking({0, 0, 1}, 1);
  w.camera.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 1}};
  const Stage stage(w, 1);
  const auto under = [&](const Sheet& sheet) {
    const Picture p = draw(stage, Look("none", ""), {.width = 1, .height = 1, .least = 1024, .threads = 1, .over = {&sheet}});
    EXPECT_LT(p.error[0], 0.25);
    return p.value[0] * 255;
  };
  EXPECT_NEAR(under(Sheet(0, 0.5, 1, {1, 1, 1})), 127.5, 0.01);
  EXPECT_NEAR(under(Sheet(0.5, 1, 1, {1, 1, 1})), 255, 0.01);
  EXPECT_NEAR(under(Sheet(0, 1, 1, {0.25, 0, 0})), 0.25 * 255, 1e-4);
  EXPECT_NEAR(under(Sheet(0, 0, 0, {})), 255 * encode(0.5), 0.5);
  // Over (1/3, 2/3) at 0.6: open white 1/3 + 1/6 · 0.4, open black 1/3 + 1/6 · 0.4, so the backdrop is 1/2 again.
  EXPECT_NEAR(under(Sheet(1 / 3.0, 2 / 3.0, 0.6, {0.5, 0.5, 0.5})), 255 * (0.1 + 0.8 * encode(0.5)), 0.5);
  // Over (0, 1/2) at 0.6: open white 0.2, black 0.5.
  EXPECT_NEAR(under(Sheet(0, 0.5, 0.6, {0.5, 0.5, 0.5})), 255 * (0.15 + 0.7 * encode(0.2 / 0.7)), 0.5);
}

TEST(ExactScene, AnOverlayThatChangesWithinTheShutter) {
  // A glow over two instants of four and dark in the others, seen through a flat veil: one class while the veil keeps
  // still, whatever the glow does; and where the veil changes between instants, each run tone-mapped by itself.
  struct Veil : Over {
    double a;
    explicit Veil(double alpha) : a(alpha) {}
    Paint mean(int, int) const override { return {Vec{0.2, 0.5, 0.8} * a, a}; }
    double error(int, int) const override { return 0; }
    double alpha(double, double) const override { return a; }
  };
  std::vector<World> worlds(4);
  const Vec glow{6, 3, 1}, dim{0.1, 0.2, 0.05};
  for (std::size_t k = 0; k < 4; ++k) worlds[k].camera = looking({0, 0, 1}, 1e-6), worlds[k].bodies = {pane(0.01, k < 2 ? glow : dim, 1)};
  const Trees trees(worlds);
  std::vector<std::unique_ptr<const Stage>> stages;
  for (const World& w : worlds) stages.push_back(std::make_unique<const Stage>(w, trees, 1));
  const Veil thin(0.25), thick(0.75), same(0.25);
  const auto over = [&](const Vec& b, const Veil& v) {
    const auto one = [&](double o, double x) { return decode(o * v.a + (1 - v.a) * encode(x)); };
    return Vec{one(0.2, b.x), one(0.5, b.y), one(0.8, b.z)};
  };
  const auto got = [&](std::vector<const Over*> o) {
    const Picture p = draw(stages, Look("vivid", ""), {.width = 1, .height = 1, .threads = 1, .over = std::move(o)});
    return Vec{p.value[0], p.value[1], p.value[2]} * 255;
  };
  expect_code(got({&thin}), over(pbr_neutral((glow + dim) / 2), thin), "still");
  expect_code(got({&thin, &same, &thin, &same}), over(pbr_neutral((glow + dim) / 2), thin), "alike");
  expect_code(got({&thin, &thick, &thick, &thick}), over(pbr_neutral(glow), thin) * 0.25 + over(pbr_neutral((glow + dim * 2) / 3), thick) * 0.75, "two runs", 0.01);
  expect_code(got({&thin, &thick, &thin, &thick}),
              (over(pbr_neutral(glow), thin) + over(pbr_neutral(glow), thick) + over(pbr_neutral(dim), thin) + over(pbr_neutral(dim), thick)) * 0.25, "four runs", 0.01);
}

TEST(ExactScene, AThingOutOfFocus) {
  // A half plane that shows its colour, seen through a lens: at x from its edge, as much of it as a chord cuts of the disc
  // A K |z - s| / (z s) across. Before and behind the focus, and sharp in it; and the picture moved.
  constexpr int n = 48;
  for (const double z : {1.5, 2.0, 5.0})
    for (const double shift : {0.0, 0.25}) {
      World w;
      w.camera.height = 0.005, w.camera.aperture = 0.3, w.camera.focus = 2, w.camera.near = 0.1, w.camera.shift = {shift, 0};
      w.bodies = {quad("half", {-50, 0, -z}, {50, 0, 0}, {0, 50, 0})};
      w.bodies[0].display_referred = true, w.bodies[0].color = {1, 1, 1};
      const Stage stage(w, 1);
      const Picture p = draw(stage, Look("none", ""), {.width = n, .height = 1, .threads = kThreads});
      const double radius = 0.3 * 200 * std::fabs(z - 2) / (z * 2) / 2;  // in pixels, 200 of which are a metre at a metre
      const auto left = [&](double x) {  // of the disc about x that lies left of 0
        const double t = radius > 0 ? std::clamp(x / radius, -1.0, 1.0) : x < 0 ? -1 : 1;
        return (std::acos(t) - t * std::sqrt(1 - t * t)) / kPi;
      };
      for (int i = 0; i < n; ++i) {
        double want = 0;
        for (int k = 0; k < 2000; ++k) want += left(i + (k + 0.5) / 2000 - n / 2.0 - shift) / 2000;
        EXPECT_NEAR(double(p.value[std::size_t(i) * 3]) * 255, code(Vec{want, want, want}).x, 5 * double(p.error[std::size_t(i) * 3]) + 0.05) << z << ", " << i;
      }
    }
}

TEST(ExactScene, ThePictureIsItsPointsAlone) {
  // Neither the threads nor the room for sums changes a bit, where some pixels need few points and some very many; nor is
  // a part of the picture another picture.
  World w;
  w.steps = 2, w.look = "none";
  w.bodies = {floor_of({{0.9, 0.8, 0.7}, 1, 0.15}), quad("wall", {0, 0.5, 0.4}, {0.4, 0, 0}, {0, 0, 0.4}), quad("glow", {0.4, 0, 0.6}, {0.02, 0, 0}, {0, 0.3, 0})};
  w.bodies[2].emission = {40, 30, 20};
  w.sky = {{0.2, 0.3, 0.5}, {0.4, 0.4, 0.4}, {}};
  w.camera = looking(slanted(50, -1.2), 1.5), w.camera.place.at = slanted(50, -1.2) * 3;
  const Stage stage(std::move(w), kThreads);
  Ask ask{.width = 12, .height = 12, .tolerance = 0.3, .least = 16, .most = 4096, .threads = kThreads};
  const Picture all = draw(stage, Look("none", ""), ask);
  EXPECT_GT(*std::max_element(all.samples.begin(), all.samples.end()), 1024u * kBatches);
  EXPECT_LT(*std::min_element(all.samples.begin(), all.samples.end()), 1024u * kBatches);
  ask.threads = 3, ask.room = 1;
  const Picture again = draw(stage, Look("none", ""), ask);
  EXPECT_EQ(all.value, again.value);
  EXPECT_EQ(all.error, again.error);
  EXPECT_EQ(all.samples, again.samples);
  ask.only.assign(144, 0);
  for (const std::size_t i : {40u, 41u, 77u, 143u}) ask.only[i] = 1;
  const Picture some = draw(stage, Look("none", ""), ask);
  for (std::size_t i = 0; i < 144; ++i)
    if (ask.only[i]) EXPECT_EQ(all.value[i * 3], some.value[i * 3]) << i;
}

TEST(ExactScene, APixelOfPlaces) {
  // An upright edge at each sixteenth of a pixel: as many of the places as lie left of it, and each place once in a column
  // of its own among 4, 8, 16 and 64.
  for (const int n : {4, 8, 16, 64}) {
    const std::vector<Pair> places = sample_places(n);
    std::set<int> columns, rows;
    for (const Pair& p : places) columns.insert(int(p.a * n)), rows.insert(int(p.b * n));
    EXPECT_EQ(columns.size(), std::size_t(n));
    EXPECT_EQ(rows.size(), std::size_t(n));
    World w;
    w.camera = looking({0, 0, 1}, 1);
    const double edge = 0.3;
    w.bodies = {quad("half", {edge - 0.5 - 5, 0, 0}, {5, 0, 0}, {0, 5, 0})};
    w.bodies[0].display_referred = true, w.bodies[0].color = {1, 1, 1};
    const Stage stage(w, 1);
    const Picture p = draw(stage, Look("none", ""), {.width = 1, .height = 1, .places = places, .threads = 1});
    const double left = double(std::count_if(places.begin(), places.end(), [&](const Pair& q) { return q.a < edge; })) / n;
    EXPECT_NEAR(double(p.value[0]) * 255, code(Vec{left, left, left}).x, 1e-3) << n;
    EXPECT_EQ(p.error[0], 0) << n;
  }
}

TEST(ExactScene, LightLaidOnStopsAtWhite) {
  // A glow without alpha over half of the shutter: held at white in its own class, before the classes are averaged.
  struct Glow : Over {
    double o, a;
    Glow(double light, double alpha) : o(light), a(alpha) {}
    Paint mean(int, int) const override { return {Vec{o, o / 4, 0}, a}; }
    double error(int, int) const override { return 0; }
    double alpha(double, double) const override { return a; }
  };
  std::vector<World> worlds(2);
  const double behind = 0.7;
  for (World& w : worlds) w.camera = looking({0, 0, 1}, 1e-6), w.background = Vec{1, 1, 1} * decode(behind);
  const Trees trees(worlds);
  std::vector<std::unique_ptr<const Stage>> stages;
  for (const World& w : worlds) stages.push_back(std::make_unique<const Stage>(w, trees, 1));
  const Glow glow(0.8, 0), none(0, 0), solid(1.6, 1);
  const auto got = [&](const Over& first) {
    const Picture p = draw(stages, Look("none", ""), {.width = 1, .height = 1, .threads = 1, .over = {&first, &none}});
    return Vec{p.value[0], p.value[1], p.value[2]} * 255;
  };
  const double rest = decode(behind) / 2;
  expect_code(got(glow), {0.5 + rest, decode(0.9) / 2 + rest, 2 * rest}, "a glow");
  expect_code(got(solid), {0.5 + rest, decode(0.4) / 2 + rest, rest}, "on what covers all");
}

TEST(ExactScene, WhatMovesIsMetWhereItIs) {
  // One scene twice: its bodies placed by transforms (a turn, a stretch, a mirror) and moved between two instants, and the
  // same corners put there by hand, still. Every point of the picture brings the same light.
  std::mt19937_64 r(3);
  std::uniform_real_distribution<double> u(-1, 1);
  auto blob = std::make_shared<Shape>();
  for (int i = 0; i < 60; ++i) blob->points.push_back({u(r), u(r), u(r)}), blob->normals.push_back({u(r), u(r), 2});
  for (std::uint32_t i = 0; i < 60; i += 3) blob->triangles.push_back({i, i + 1, i + 2});
  const Place places[] = {{{0.8, 0.6, 0}, {-0.6, 0.8, 0}, {0, 0, 1}, {0.4, 0, 1}}, {{0.5, 0, 0}, {0.1, 0.9, 0}, {0, 0, 0.4}, {-1, 0.3, 0.6}}, {{-1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, -1, 0.7}}, {{1, 0, 0}, {0, 1, 0}, {}, {-0.4, -0.6, 0.2}}, {{}, {}, {}, {0, 0, 1}}};  // the last two pressed flat, and to a point
  World moving, flat;
  for (const Place& p : places) {
    const bool one_sided = &p == &places[2];
    const double roughness = &p == &places[4] ? 0.123 : 0.5;  // the point's, which no other body has
    moving.bodies.push_back({.shape = blob, .place = p, .color = {0.6, 0.5, 0.4}, .roughness = roughness, .double_sided = !one_sided});
    auto put = std::make_shared<Shape>(*blob);
    for (Vec& x : put->points) x = p.point(x);
    for (Vec& x : put->normals) x = p.normal(x);
    if (p.determinant() < 0)
      for (auto& t : put->triangles) std::swap(t[1], t[2]);
    flat.bodies.push_back({.shape = put, .color = {0.6, 0.5, 0.4}, .roughness = roughness, .double_sided = !one_sided});
  }
  for (World* w : {&moving, &flat}) {
    w->bodies.push_back(floor_of(kGloss));
    w->lamps = {{.to = unit({0.3, 0.2, 1}), .lux = 2, .across = 0.05}};
    w->sky = {{0.3, 0.4, 0.5}, {0.5, 0.5, 0.5}, {0.1, 0.1, 0.1}};
    w->fill = {.radiance = {0.2, 0.2, 0.2}};
    w->camera = {.place = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 5}}, .height = 1.2};
    for (std::uint32_t b = 0; b < w->bodies.size(); ++b) w->bodies[b].node = b;
  }
  World later = moving;
  for (int b = 0; b < 5; ++b) later.bodies[std::size_t(b)].place.at.x += 0.1;
  const World two[] = {moving, later};
  const Trees trees(two);
  EXPECT_FALSE(trees.still(moving.bodies[0]));
  EXPECT_TRUE(trees.still(moving.bodies[5]));
  const Stage a(moving, trees, 1), b(flat, 1);
  int differ = 0, lit = 0;
  for (std::uint32_t i = 0; i < 4000; ++i) {
    const Point point(9, i);
    const Pair p = point.pair(0);
    const Vec x = a.see(p.a, p.b, 1, point, {}).light, y = b.see(p.a, p.b, 1, point, {}).light;
    lit += largest(x) > 0;
    differ += largest(x - y) > 1e-6 * (1e-3 + largest(x));
  }
  EXPECT_GT(lit, 3000);
  EXPECT_LE(differ, 16);  // a ray within rounding of an edge may go either way
}

TEST(ExactScene, TheShutterIsTheMeanBeforeTheLook) {
  // A pane that glows in one instant of four and is not there in the others.
  std::vector<World> worlds(4);
  for (World& w : worlds) w.background = {0.1, 0.1, 0.1}, w.camera = looking({0, 0, 1}, 1e-6);
  worlds[2].bodies = {pane(0.01, {8, 4, 1}, 1)};
  const Trees trees(worlds);
  std::vector<std::unique_ptr<const Stage>> stages;
  for (const World& w : worlds) stages.push_back(std::make_unique<const Stage>(w, trees, 1));
  const Picture p = draw(stages, Look("vivid", ""), {.width = 1, .height = 1, .threads = 1});
  const Vec behind{0.075, 0.075, 0.075};
  expect_code(Vec{p.value[0], p.value[1], p.value[2]} * 255, behind + pbr_neutral({2, 1, 0.25}) * 0.9 + pbr_neutral({8, 4, 1}) * (0.1 * 0.25), "one of four");
  expect_code(Vec{p.by_pixel[0], p.by_pixel[1], p.by_pixel[2]} * 255, behind + pbr_neutral({8, 4, 1}) * 0.25, "one of four, by its cover");
}

TEST(ExactScene, APalette) {
  Palette p{.stops = {{0.2, {1, 0, 0}}, {0.5, {0, 1, 0}}, {0.5, {0, 0, 1}}, {1, {1, 1, 1}}}, .low = 10, .high = 20};
  const auto near = [](const Vec& a, const Vec& b) { EXPECT_LT(largest(a - b), 2e-6) << a.x << " " << a.y << " " << a.z; };
  for (const auto space : {Palette::Space::Encoded, Palette::Space::Linear, Palette::Space::OkLab}) {
    p.space = space;
    near(p.color(5, {}), {1, 0, 0}), near(p.color(12, {}), {1, 0, 0}), near(p.color(14.9999999, {}), {0, 1, 0}), near(p.color(15, {}), {0, 0, 1});
    near(p.color(99, {}), {1, 1, 1});
  }
  p.space = Palette::Space::Linear;
  near(p.color(13.5, {}), {0.5, 0.5, 0});
  p.space = Palette::Space::Encoded;
  near(p.color(13.5, {}), decode(Vec{0.5, 0.5, 0}));
  p.share = 0.25;
  near(p.color(5, {0.2, 0.4, 0.8}), {0.4, 0.3, 0.6});
}

}  // namespace
}  // namespace palladion::reference::scene
