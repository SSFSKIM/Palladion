// Coat, brushed metal, cloth and hair: each against the light definition's formulas written out here once more from the page
// alone, summed over directions, and by what each conserves.
#include <gtest/gtest.h>

#include <functional>

#include "frame.h"
#include "world.h"

namespace palladion::reference::scene {
namespace {

constexpr int kThreads = 8;

Vec slanted(double degrees, double turn = 0.3) {
  const double q = degrees * kPi / 180;
  return {std::sin(q) * std::cos(turn), std::sin(q) * std::sin(turn), std::cos(q)};
}
double fifth(double x) { return x * x * x * x * x; }

/// A surface with normal +z whose u grows along +x and v along +y, by the page.
struct Page {
  Vec color{0.5, 0.5, 0.5};
  double metalness = 0, roughness = 0.5, anisotropy = 0, turn = 0;
  double coat = 0, coat_roughness = 0.2;
  Vec coat_normal{0, 0, 1};
  Vec sheen;
  double sheen_roughness = 0.4;
  int rings = 1500, sectors = 1500;

  /// D V n·l of widths `a` along `t` and `b` along n × t.
  static double lobe(const Vec& v, const Vec& l, const Vec& n, const Vec& t, double a, double b) {
    const Vec u = cross(n, t), h = unit(v + l);
    const double nv = std::max(dot(n, v), 1e-4), nl = dot(n, l);
    if (!(nl > 0)) return 0;
    const auto square = [](double x) { return x * x; };
    const double d = 1 / (kPi * a * b * square(square(dot(h, t) / a) + square(dot(h, u) / b) + square(dot(h, n))));
    const double of_v = std::sqrt(square(dot(v, t) * a) + square(dot(v, u) * b) + nv * nv), of_l = std::sqrt(square(dot(l, t) * a) + square(dot(l, u) * b) + nl * nl);
    return d * 0.5 / (nl * of_v + nv * of_l) * nl;
  }
  template <class F>
  void around(F&& f) const {  // as far down as a coat that leans takes light
    for (int i = 0; i < rings; ++i) {
      const double from = std::cos(kPi * 0.75 * i / rings), to = std::cos(kPi * 0.75 * (i + 1) / rings), z = (from + to) / 2, s = std::sqrt(1 - z * z);
      for (int j = 0; j < sectors; ++j) {
        const double p = (j + 0.5) / sectors * 2 * kPi;
        f(Vec{s * std::cos(p), s * std::sin(p), z}, (from - to) * 2 * kPi / sectors);
      }
    }
  }
  struct Answer {
    Vec f0, matte, bounce, sheen;
    double coat_bounce = 0, coat_all = 0, fibres = 0;
  };
  Vec along() const { return {std::cos(turn), std::sin(turn), 0}; }
  Vec coat_along() const { return Frame(coat_normal).x; }
  double wide() const { return std::max(roughness * roughness, 0.002); }
  double wide_along() const { return wide() + (1 - wide()) * anisotropy * anisotropy; }
  double wide_coat() const { return std::max(coat_roughness * coat_roughness, 0.002); }
  static double bounces(double w, double f) { return 1 + f * (1 / w - 1) * std::sqrt(w) / (1 - f * (1 - std::sqrt(w))); }

  Answer answer(const Vec& v) const {
    double w = 0, edge = 0, coat_w = 0, coat_edge = 0;
    around([&](const Vec& l, double solid) {
      const double e = fifth(1 - dot(v, unit(v + l))), s = lobe(v, l, {0, 0, 1}, along(), wide_along(), wide()) * solid;
      w += s, edge += s * e;
      if (coat > 0) {
        const double c = lobe(v, l, coat_normal, coat_along(), wide_coat(), wide_coat()) * solid;
        coat_w += c, coat_edge += c * e;
      }
    });
    const Vec one{1, 1, 1};
    Answer a;
    a.f0 = one * (0.04 * (1 - metalness)) + color * metalness;
    a.matte = color * (1 - metalness) * (one - (a.f0 * (w - edge) + one * edge));
    a.bounce = {bounces(w, a.f0.x), bounces(w, a.f0.y), bounces(w, a.f0.z)};
    if (coat > 0) a.coat_bounce = bounces(coat_w, 0.04), a.coat_all = a.coat_bounce * (0.04 * (coat_w - coat_edge) + coat_edge);
    if (largest(sheen) > 0) {
      const double r = sheen_roughness, x = v.z;
      const double s = r * (0.0206607 + 1.58491 * r) / (0.0379424 + r * (1.32227 + r));
      const double m = r * (-0.193854 + r * (-1.14885 + r * (1.7932 - 0.95943 * r * r))) / (0.046391 + r);
      const double o = r * (0.000654023 + r * (-0.0207818 + 0.119681 * r)) / (1.26264 + r * (-1.92021 + r));
      a.fibres = std::clamp(std::exp(-0.5 * std::pow((x - m) / s, 2)) / (s * std::sqrt(2 * kPi)) + o, 0.0, 1.0);
    }
    return a;
  }
  double fibre(const Vec& v, const Vec& l) const {  // g(l)
    const double r = sheen_roughness, x = v.z;
    const double a = r * (2.58126 * x + 0.813703 * r) / (1 + 0.310327 * x * x + 2.60994 * x * r);
    const double b = std::sqrt(1 - x) * (r - 1) * r * r * r / (0.0000254053 + 1.71228 * x - 1.71506 * x * r + 1.34174 * r * r);
    const Vec n{0, 0, 1}, side = unit(v - n * x), up = cross(n, side), u{a * dot(l, side) + b * l.z, a * dot(l, up), l.z};
    return std::max(u.z, 0.0) / kPi * std::pow(a / dot(u, u), 2);
  }
  /// f (n·l)
  Vec sent(const Answer& a, const Vec& v, const Vec& l) const {
    const Vec one{1, 1, 1};
    const double e = fifth(1 - dot(v, unit(v + l)));
    Vec out;
    if (l.z > 0) out = (a.f0 + (one - a.f0) * e) * a.bounce * lobe(v, l, {0, 0, 1}, along(), wide_along(), wide()) + a.matte * (l.z / kPi);
    if (coat > 0) out = out * (1 - coat * a.coat_all) + one * (coat * a.coat_bounce * (0.04 + 0.96 * e) * lobe(v, l, coat_normal, coat_along(), wide_coat(), wide_coat()));
    if (largest(sheen) > 0) out = out * (1 - largest(sheen) * a.fibres) + sheen * (a.fibres * fibre(v, l));
    return out;
  }
};

std::shared_ptr<Image> texel(std::array<std::uint8_t, 4> t) {
  auto i = std::make_shared<Image>();
  i->width = i->height = 1, i->texels = {t[0], t[1], t[2], t[3]};
  return i;
}
Body plane_of(const Page& p) {
  auto s = std::make_shared<Shape>();
  s->points = {{-50, -50, 0}, {50, -50, 0}, {50, 50, 0}, {-50, 50, 0}}, s->triangles = {{0, 1, 2}, {0, 2, 3}};
  s->uvs[0] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}}, s->tangents.assign(4, {1, 0, 0}), s->turns.assign(4, 1);
  Body b{.name = "plane", .shape = s, .color = p.color, .metalness = p.metalness, .roughness = p.roughness, .double_sided = true};
  b.anisotropy = p.anisotropy, b.anisotropy_turn = p.turn, b.coat = p.coat, b.coat_roughness = p.coat_roughness, b.sheen = p.sheen, b.sheen_roughness = p.sheen_roughness;
  return b;
}
Camera looking(const Vec& v, double size = 1e-6) {
  Camera c;
  const Frame f(v);
  c.place = {f.x, f.y, f.z, v * 0.05};
  c.perspective = false, c.height = size, c.ev100 = std::log2(1 / 1.2);
  return c;
}
/// Every pixel sees one point, whose light is `expected`: their mean tells a bias far under the error of each, and their spread
/// whether the error stated is the error there is.
void expect_everywhere(World world, const Vec& expected, const std::string& what, double slack = 0.01, int side = 20) {
  world.look = "none";
  const Stage stage(std::move(world), kThreads);
  const Picture p = draw(stage, Look("none", ""), {.width = side, .height = side, .threads = kThreads});
  const Vec want = code(expected);
  for (int k = 0; k < 3; ++k) {
    ASSERT_LT(want[k], 250) << what << ": too bright to tell";
    double mean = 0, squares = 0, stated = 0;
    const std::size_t n = p.samples.size();
    for (std::size_t i = 0; i < n; ++i) {
      const double off = double(p.by_pixel[i * 3 + std::size_t(k)]) * 255 - want[k], e = std::max(double(p.by_pixel_error[i * 3 + std::size_t(k)]), 1e-5);
      EXPECT_LT(e, 1) << what;
      mean += off / double(n), stated += e * e / double(n), squares += off * off / (e * e) / double(n);
    }
    const double error = std::sqrt(stated);
    squares -= mean * mean / stated;  // about their own mean: what the sum here is off by is no part of the spread
    EXPECT_LT(std::fabs(mean), slack + 5 * error / std::sqrt(double(n))) << what << ", channel " << k << ": wants " << want[k] << ", off by " << mean << ", states " << error;
    if (error > 0.01) {
      EXPECT_GT(std::sqrt(squares), 0.8) << what << ": states more error than there is";
      EXPECT_LT(std::sqrt(squares), 1.35) << what << ": states less error than there is";
    }
  }
}

/// The page's own coat normal for an image of these bytes.
constexpr std::array<std::uint8_t, 4> kLean{200, 90, 230, 255};
struct Case {
  std::string name;
  Page page;
  bool leant = false;
};
std::vector<Case> cases() {
  std::vector<Case> out;
  out.push_back({"brushed metal", {.color = {0.9, 0.6, 0.3}, .metalness = 1, .roughness = 0.4, .anisotropy = 0.7, .turn = 0.5}});
  out.push_back({"a coat over paint", {.color = {0.7, 0.2, 0.1}, .roughness = 0.7, .coat = 0.8, .coat_roughness = 0.45}});
  out.push_back({"cloth", {.color = {0.3, 0.1, 0.4}, .roughness = 0.8, .sheen = {0.9, 0.7, 0.5}, .sheen_roughness = 0.35}});
  Case all{"all of them, the coat leant", {.color = {0.5, 0.6, 0.7}, .metalness = 0.5, .roughness = 0.5, .anisotropy = 0.6, .turn = -0.4, .coat = 1, .coat_roughness = 0.5, .sheen = {0.4, 0.6, 0.3}, .sheen_roughness = 0.5}, true};
  all.page.coat_normal = unit({kLean[0] / 127.5 - 1, kLean[1] / 127.5 - 1, kLean[2] / 127.5 - 1});
  out.push_back(all);
  return out;
}
World world_of(const Case& c, const Vec& v) {
  World w;
  w.bodies = {plane_of(c.page)};
  if (c.leant) w.bodies[0].images = {{.kind = SurfaceImage::Kind::CoatNormal, .image = texel(kLean)}};
  w.camera = looking(v);
  return w;
}

TEST(ExactLobes, WhatADrawnOutLobeSendsBack) {
  for (const auto& [r, a] : {std::array{0.0, 1.0}, std::array{0.12, 0.4}, std::array{0.35, 0.8}, std::array{0.7, 0.3}, std::array{0.9, 1.0}}) {
    const DrawnOut table(r, a, kThreads);
    const Lobe among = Lobe::drawn(r, a, &table), alone = Lobe::drawn(r, a);
    for (const double nv : {1e-4, 0.0021, 0.013, 0.09, 0.41, 0.83, 0.99})
      for (const double turn : {0.0, 0.33, 0.9, 1.37, 1.55, 2.5, 4.0}) {
        const double s = std::sqrt(1 - nv * nv);
        const Vec v{s * std::cos(turn), s * std::sin(turn), nv};
        const auto got = among.sent(v, nv), want = alone.integrate(v, nv, 400, 800);
        EXPECT_NEAR(got.all, want.all, 1.5e-4) << r << ", " << a << " at " << nv << " turned " << turn;
        EXPECT_NEAR(got.edge, want.edge, 1.5e-4) << r << ", " << a << " at " << nv << " turned " << turn;
      }
  }
}

TEST(ExactLobes, DrawnOutLobesOfEveryWidth) {
  const DrawnOut all(kThreads);
  for (const auto& [r, a] : {std::array{0.05, 0.03}, std::array{0.1, 0.9}, std::array{0.27, 0.45}, std::array{0.52, 0.13}, std::array{0.77, 0.77}, std::array{1.0, 0.5}})
    for (const double nv : {2e-4, 0.007, 0.05, 0.3, 0.7})
      for (const double turn : {0.1, 0.8, 1.3, 1.54}) {
        const double s = std::sqrt(1 - nv * nv);
        const Vec v{s * std::cos(turn), s * std::sin(turn), nv};
        const auto got = Lobe::drawn(r, a, &all).sent(v, nv), want = Lobe::drawn(r, a).integrate(v, nv, 300, 600);
        EXPECT_NEAR(got.all, want.all, 8e-4) << r << ", " << a << " at " << nv << " turned " << turn;
        EXPECT_NEAR(got.edge, want.edge, 8e-4) << r << ", " << a << " at " << nv << " turned " << turn;
      }
}

TEST(ExactLobes, DirectionsAreAsLikelyAsStated) {
  // The mean over chosen directions of x / density is the integral of x.
  const Lobe lobe = Lobe::drawn(0.4, 0.7);
  const Vec v = slanted(55, 0.8);
  const Cloth cloth(0.4, v);
  const Hair hair({{0.6, 0.4, 0.2}, 0.35, 0.05, 1}, v);
  const auto of = [](const Vec& l) { return 1 + l.x + 0.5 * l.y * l.y + 0.3 * l.x * l.z; };
  const auto test = [&](const auto& direction, const auto& density, bool whole, const std::string& what) {
    double want = 0, all = 0, got = 0;
    constexpr int n = 1200, many = 1 << 21;
    for (int i = 0; i < n; ++i)
      for (int j = 0; j < n; ++j) {
        const double z = whole ? 1 - 2 * (i + 0.5) / n : 1 - (i + 0.5) / n, s = std::sqrt(1 - z * z), p = 2 * kPi * (j + 0.5) / n;
        const Vec l{s * std::cos(p), s * std::sin(p), z};
        const double d = density(l) * (whole ? 4 : 2) * kPi / n / n;
        all += d, want += d * of(l);
      }
    for (std::uint32_t i = 0; i < many; ++i) {
      const Vec l = direction(Point(7, i).pair(3));
      if (whole || l.z > 0) got += of(l) / many;
    }
    EXPECT_NEAR(got, want, 1e-3) << what;
    return all;
  };
  test([&](Pair p) { return lobe.direction(v, p); }, [&](const Vec& l) { return lobe.density(v, l); }, false, "a drawn out lobe");
  EXPECT_NEAR(test([&](Pair p) { return cloth.direction(p); }, [&](const Vec& l) { return cloth.density(l); }, false, "a cloth"), 1, 1e-4);
  EXPECT_NEAR(test([&](Pair p) { return hair.toward_outside(p); }, [&](const Vec& l) { return hair.density_outside(l); }, true, "a hair's outside"), 1, 1e-4);
  EXPECT_NEAR(test([&](Pair p) { return hair.toward_inside(p); }, [&](const Vec& l) { return hair.density_inside(l); }, true, "a hair's inside"), 1, 1e-4);
}

TEST(ExactLobes, UnderASky) {
  // By light that comes once, by mirrored neighbours and by all the light, which are one where nothing else stands.
  const Sky sky{{0.2, 0.3, 0.5}, {0.6, 0.5, 0.4}, {0.1, 0.08, 0.05}};
  for (const Case& c : cases())
    for (const double q : {25.0, 75.0}) {
      const Vec v = slanted(q, 1.1);
      const auto a = c.page.answer(v);
      Vec want;
      c.page.around([&](const Vec& l, double solid) { want += c.page.sent(a, v, l) * sky.from(l) * solid; });
      for (const int how : {0, 1, 2}) {
        World w = world_of(c, v);
        w.sky = sky, w.steps = how == 1 ? 1 : 0, w.all_light = how == 2;
        expect_everywhere(w, want, c.name + ", " + std::to_string(q) + " degrees, way " + std::to_string(how), 0.03);
      }
    }
}

TEST(ExactLobes, UnderLamps) {
  const Vec v = slanted(40, 0.3 + kPi), at{0.5, 0.3, 0.8};
  for (const Case& c : cases()) {
    const auto a = c.page.answer(v);
    for (const bool all : {false, true}) {
      World w = world_of(c, v);
      w.all_light = all;
      w.lamps = {{.to = slanted(35), .lux = 0.5}};
      expect_everywhere(w, c.page.sent(a, v, slanted(35)) * 0.5, c.name + ", a point of a sun", 0.03, 4);
      w.lamps[0].across = 0.5;
      const Frame disc(slanted(35));
      Vec want;
      double total = 0;
      constexpr int n = 500;
      for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j) {
          const double q = (i + 0.5) / n * 0.25, t = (j + 0.5) / n * 2 * kPi, weight = std::sin(q);
          want += c.page.sent(a, v, disc.out({std::sin(q) * std::cos(t), std::sin(q) * std::sin(t), std::cos(q)})) * weight, total += weight * std::cos(q);
        }
      expect_everywhere(w, want * (0.5 / total), c.name + ", a wide sun", 0.03);
      Lamp panel{.kind = Lamp::Kind::Panel, .middle = at, .right = {1.1, 0, 0}, .up = {0, 0.7, 0}, .way = {0, 0, -1}};
      panel.lumens = kPi * 0.77 * 0.4;
      w.lamps = {panel}, want = {};
      for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j) {
          const Vec p = at + panel.right * ((i + 0.5) / n - 0.5) + panel.up * ((j + 0.5) / n - 0.5), l = unit(p);
          want += c.page.sent(a, v, l) * (l.z / dot(p, p) * 0.77 / n / n);
        }
      expect_everywhere(w, want * 0.4, c.name + ", a panel", 0.03);
      Lamp ball{.kind = Lamp::Kind::Ball, .middle = at, .radius = 0.3};
      ball.lumens = 4 * kPi * kPi * 0.09;
      w.lamps = {ball}, want = {};
      const double d = length(at), least = std::sqrt(1 - 0.09 / (d * d));
      const Frame about(at / d);
      for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j) {
          const double z = least + (1 - least) * (i + 0.5) / n, s = std::sqrt(1 - z * z), t = 2 * kPi * (j + 0.5) / n;
          want += c.page.sent(a, v, about.out({s * std::cos(t), s * std::sin(t), z})) * ((1 - least) * 2 * kPi / n / n);
        }
      expect_everywhere(w, want, c.name + ", a ball", 0.03);
    }
  }
}

TEST(ExactLobes, WhatALayerKeeps) {
  // Over a white metal, which sends back all of an even light, a coat sends back all and a cloth 1 - (max S - S) R.
  for (const double q : {5.0, 60.0, 86.0}) {
    const Vec v = slanted(q);
    World w;
    w.sky = {{0.5, 0.5, 0.5}, {0.5, 0.5, 0.5}, {0.5, 0.5, 0.5}}, w.camera = looking(v);
    Page p{.color = {1, 1, 1}, .metalness = 1, .roughness = 0.3, .anisotropy = 0.9};
    w.bodies = {plane_of(p)};
    expect_everywhere(w, {0.5, 0.5, 0.5}, "brushed", 0.03);
    p.coat = 0.7, p.coat_roughness = 0.1, w.bodies = {plane_of(p)};
    expect_everywhere(w, {0.5, 0.5, 0.5}, "coated", 0.03);
    Page narrow{.color = {1, 1, 1}, .metalness = 1, .roughness = 0, .anisotropy = 1, .coat = 1, .coat_roughness = 0};
    w.bodies = {plane_of(narrow)};
    expect_everywhere(w, {0.5, 0.5, 0.5}, "as narrow as they get, one of them drawn out all the way", 0.03);
    p.sheen = {0.2, 0.9, 0.5}, w.bodies = {plane_of(p)};
    const double sent = Cloth(p.sheen_roughness, v).sent();
    expect_everywhere(w, Vec{1 - 0.7 * sent, 1, 1 - 0.4 * sent} * 0.5, "and with a sheen", 0.03);
  }
}

TEST(ExactLobes, NarrowOnesUnderAPanel) {
  // Polished and drawn out: the panel is far wider than the one side of the lobe and narrower than the other.
  const Vec v = slanted(40, 0.3 + kPi), at{0.6, 0.2, 0.8};
  for (const Page& p : {Page{.color = {0.9, 0.6, 0.3}, .metalness = 1, .roughness = 0.12, .anisotropy = 0.65, .turn = 0.9, .rings = 4000, .sectors = 4000},
                        Page{.color = {0.05, 0.02, 0.02}, .roughness = 0.6, .coat = 1, .coat_roughness = 0.12, .rings = 4000, .sectors = 4000}}) {
    const auto a = p.answer(v);
    World w = world_of({"", p}, v);
    Lamp panel{.kind = Lamp::Kind::Panel, .middle = at, .right = {0.5, 0, 0}, .up = {0, 0.5, 0}, .way = {0, 0, -1}};
    panel.lumens = kPi * 0.25 * 0.6;
    w.lamps = {panel};
    Vec want;
    constexpr int n = 2500;
    for (int i = 0; i < n; ++i)
      for (int j = 0; j < n; ++j) {
        const Vec q = at + panel.right * ((i + 0.5) / n - 0.5) + panel.up * ((j + 0.5) / n - 0.5), l = unit(q);
        want += p.sent(a, v, l) * (l.z / dot(q, q) * 0.25 / n / n);
      }
    expect_everywhere(w, want * 0.6, p.coat > 0 ? "a polished coat" : "polished and drawn out", 0.03);
  }
}

TEST(ExactLobes, CoatsThatMirrorOneAnother) {
  // Of coats over black, and brushed metal, all the light is the chain of mirrored neighbours.
  World room;
  const auto wall = [&](const Vec& middle, const Vec& right, const Vec& up) {
    Body b = plane_of({.color = {0, 0, 0}, .roughness = 0.5, .coat = 1, .coat_roughness = 0.3, .sheen = {0.5, 0.4, 0.3}});
    b.place = {right / 50, up / 50, unit(cross(right, up)), middle};
    b.specular = 0;
    return b;
  };
  room.bodies = {wall({0, 0, -1}, {1, 0, 0}, {0, 1, 0}), wall({0, 1, 0}, {1, 0, 0}, {0, 0, 1}), wall({1, 0, 0}, {0, 1, 0}, {0, 0, 1}), wall({-1, 0, 0}, {0, 1, 0}, {0, 0, 1})};
  room.bodies[1].coat = 0, room.bodies[1].sheen = {}, room.bodies[1].metalness = 1, room.bodies[1].color = {0.9, 0.7, 0.5}, room.bodies[1].anisotropy = 0.8;
  room.sky = {{2, 2, 2}, {1, 1.5, 2}, {0.5, 0.5, 0.5}};
  room.lamps = {{.kind = Lamp::Kind::Panel, .middle = {0, 0, 0.9}, .right = {0.4, 0, 0}, .up = {0, 0.4, 0}, .way = {0, 0, -1}, .lumens = 4}};
  room.camera = {.place = {{1, 0, 0}, {0, std::sqrt(0.5), std::sqrt(0.5)}, {0, -std::sqrt(0.5), std::sqrt(0.5)}, {0, -0.9, 0.3}}, .height = 1.4, .ev100 = std::log2(1 / 1.2)};
  room.look = "none";
  const Ask ask{.width = 8, .height = 6, .tolerance = 0.5, .most = 65536, .threads = kThreads};
  room.steps = 8;
  const Picture chain = draw(Stage(room, kThreads), Look("none", ""), ask);
  room.steps = 0, room.all_light = true;
  const Picture whole = draw(Stage(room, kThreads), Look("none", ""), ask);
  double squares = 0;
  for (std::size_t i = 0; i < whole.value.size(); ++i) {
    const double error = std::hypot(double(whole.error[i]), double(chain.error[i])) + 0.05;
    squares += std::pow(double(whole.value[i] - chain.value[i]) * 255 / error, 2);
    EXPECT_NEAR(double(whole.value[i]) * 255, double(chain.value[i]) * 255, 4.5 * error) << i;
  }
  EXPECT_LT(std::sqrt(squares / double(whole.value.size())), 1.4);
}

/// What a plane sends towards `v` of a sun of 1 lux that is a point in the way of `l`, over n·l: its f.
Vec f_of(const Page& p, const Vec& v, const Vec& l, Surfaces surfaces = Surfaces::Defined) {
  World w;
  w.look = "none", w.surfaces = surfaces, w.bodies = {plane_of(p)}, w.lamps = {{.to = l, .lux = 1}}, w.camera = looking(v);
  const Picture one = draw(Stage(w, kThreads), Look("none", ""), {.width = 1, .height = 1, .threads = 1});
  return Vec{one.radiance[0], one.radiance[1], one.radiance[2]} / l.z;
}

TEST(ExactLobes, TheOtherWayRound) {
  const Vec v = slanted(70, 0.4), l = slanted(30, 2.5);
  const Page metal{.color = {0.9, 0.6, 0.3}, .metalness = 1, .roughness = 0.4, .anisotropy = 0.7, .turn = 0.5};
  const Vec a = f_of(metal, v, l, Surfaces::Mirror), b = f_of(metal, l, v, Surfaces::Mirror);
  EXPECT_NEAR(a.x / b.x, 1, 1e-6) << "D V is the same both ways";
  Page coated{.color = {0.7, 0.2, 0.1}, .roughness = 1, .coat = 1, .coat_roughness = 0.2}, cloth{.color = {0.3, 0.1, 0.4}, .roughness = 1, .sheen = {1, 1, 1}};
  for (const Page& p : {coated, cloth}) EXPECT_GT(std::fabs(f_of(p, v, l).x / f_of(p, l, v).x - 1), 0.02) << "a layer dims what is beneath by the eye's side alone";
}

TEST(ExactLobes, WithoutALayerItIsWhatItWas) {
  // To the last bit of every number.
  const Page plain{.color = {0.7, 0.4, 0.2}, .metalness = 0.3, .roughness = 0.35};
  const auto draw_of = [&](auto&& change, bool all) {
    World w;
    w.look = "none", w.all_light = all, w.sky = {{0.2, 0.3, 0.5}, {0.6, 0.5, 0.4}, {0.1, 0.1, 0.1}}, w.camera = looking(slanted(60), 0.1);
    w.lamps = {{.to = slanted(35), .lux = 0.5, .across = 0.2}};
    w.bodies = {plane_of(plain)};
    change(w.bodies[0]);
    return draw(Stage(w, kThreads), Look("none", ""), {.width = 8, .height = 8, .least = 16, .most = 32, .threads = kThreads});
  };
  for (const bool all : {false, true}) {
    const Picture was = draw_of([](Body& b) { b.shape = [&] { auto s = std::make_shared<Shape>(*b.shape); s->tangents.clear(), s->turns.clear(); return s; }(); }, all);
    const Picture none = draw_of([](Body& b) { b.coat = 0, b.coat_roughness = 0.9, b.anisotropy = 0, b.anisotropy_turn = 1, b.sheen = {}, b.sheen_roughness = 0.1; }, all);
    EXPECT_EQ(was.radiance, none.radiance);
    EXPECT_EQ(was.error, none.error);
    const Picture faint = draw_of([](Body& b) { b.coat = 1e-9, b.anisotropy = 1e-5, b.sheen = {1e-9, 1e-9, 1e-9}; }, all);
    for (std::size_t i = 0; i < was.value.size(); ++i) EXPECT_NEAR(double(faint.value[i] - was.value[i]) * 255, 0, 6 * std::hypot(double(was.error[i]), double(faint.error[i])) + 0.1);
  }
}

TEST(ExactLobes, ImagesOfTheLayers) {
  // One number everywhere is that number.
  const Vec v = slanted(50, 0.7);
  const auto seen = [&](const Page& p, std::vector<SurfaceImage> images) {
    World w;
    w.look = "none", w.bodies = {plane_of(p)}, w.bodies[0].images = std::move(images), w.lamps = {{.to = slanted(35, 2), .lux = 1}}, w.camera = looking(v);
    const Picture one = draw(Stage(w, kThreads), Look("none", ""), {.width = 1, .height = 1, .threads = 1});
    return Vec{one.radiance[0], one.radiance[1], one.radiance[2]};
  };
  const auto same = [&](const Vec& a, const Vec& b, const std::string& what, double share) {
    for (int k = 0; k < 3; ++k) EXPECT_NEAR(a[k] / b[k], 1, share) << what;
  };
  Page p{.color = {0.6, 0.6, 0.6}, .metalness = 1, .roughness = 0.4, .anisotropy = 0.9};
  const double way = std::atan2(200 / 127.5 - 1, 80 / 127.5 - 1);
  Page drawn = p;
  drawn.anisotropy = 0.9 * 102 / 255, drawn.turn = way;
  same(seen(p, {{.kind = SurfaceImage::Kind::Anisotropy, .image = texel({80, 200, 102, 255})}}), seen(drawn, {}), "drawn out by an image", 2e-3);
  SurfaceImage turned{.kind = SurfaceImage::Kind::Anisotropy, .image = texel({80, 200, 102, 255})};
  turned.place = {0, 1, -1, 0, 1, 0};  // a quarter against the clock
  drawn.turn = way + kPi / 2;
  same(seen(p, {turned}), seen(drawn, {}), "a turned picture turns the scratches", 2e-3);
  p.turn = 0.3, drawn.turn = way + 0.3;
  same(seen(p, {{.kind = SurfaceImage::Kind::Anisotropy, .image = texel({80, 200, 102, 255})}}), seen(drawn, {}), "and then the turn that is stated", 2e-3);
  Page coated{.color = {0.2, 0.3, 0.4}, .roughness = 1, .coat = 0.9, .coat_roughness = 0.8}, thinner = coated;
  thinner.coat = 0.9 * 153 / 255, thinner.coat_roughness = 0.8 * 102 / 255;
  same(seen(coated, {{.kind = SurfaceImage::Kind::Coat, .image = texel({153, 102, 0, 255})}}), seen(thinner, {}), "a coat's image", 1e-3);
  Page cloth{.color = {0.2, 0.3, 0.4}, .roughness = 1, .sheen = {1, 0.5, 0.8}, .sheen_roughness = 0.9}, dyed = cloth;
  dyed.sheen = Vec{decode(120 / 255.0), decode(200 / 255.0), 1} * cloth.sheen, dyed.sheen_roughness = 0.9 * 100 / 255;
  same(seen(cloth, {{.kind = SurfaceImage::Kind::Sheen, .image = texel({120, 200, 255, 100})}}), seen(dyed, {}), "a sheen's image", 1e-6);
}

/// A thread by the page, whose x runs along it and whose normal is z where it is seen from `v`. Written with the plain series
/// of I0 and by the angles themselves.
struct Strand {
  Vec color;
  double roughness, tilt, specular;
  static double bessel(double x) {
    double sum = 0, term = 1;
    for (int k = 1; k < 400; ++k) sum += term, term *= x * x / 4 / k / k;
    return sum;
  }
  double wide(int p) const {
    const double b = roughness, v = std::pow(0.726 * b + 0.812 * b * b + 3.7 * std::pow(b, 20), 2);
    return p == 0 ? v : p == 1 ? v / 4 : 4 * v;
  }
  double along(int p, double from, double to) const {  // of the two angles from the plane across it
    const double leant = from + (p == 0 ? -2 : p == 1 ? 1 : p == 2 ? 4 : 0) * tilt, v = wide(p);
    return std::exp(-std::sin(to) * std::sin(leant) / v) * bessel(std::cos(to) * std::fabs(std::cos(leant)) / v) / (2 * v * std::sinh(1 / v));
  }
  double about(int p, double turned, double gamma_o, double gamma_t) const {
    if (p == 3) return 1 / (2 * kPi);
    const double b = roughness, s = std::sqrt(kPi / 8) * (0.265 * b + 1.194 * b * b + 5.372 * std::pow(b, 22));
    const double off = std::remainder(turned - (2 * p * gamma_t - 2 * gamma_o + p * kPi), 2 * kPi);
    const auto below = [&](double x) { return 1 / (1 + std::exp(-x / s)); };
    return std::exp(-off / s) / (s * std::pow(1 + std::exp(-off / s), 2)) / (below(kPi) - below(-kPi));
  }
  /// f |cos|: what its outside throws back, and all of it
  std::array<Vec, 2> sent(const Vec& v, const Vec& l) const {
    const double from = std::asin(v.x), to = std::asin(l.x), h = dot(Vec{0, 0, 1}, cross(unit(Vec{0, v.y, v.z}), Vec{1, 0, 0}));
    const double gamma_o = std::asin(h), bent = std::sqrt(1.55 * 1.55 - v.x * v.x) / std::cos(from), gamma_t = std::asin(h / bent), turned = std::atan2(l.z, l.y) - std::atan2(v.z, v.y);
    const double c = std::cos(from) * std::cos(gamma_o), t = std::sqrt(1 - (1 - c * c) / 1.55 / 1.55);
    const double back = std::min(1.0, specular * (std::pow((1.55 * c - t) / (1.55 * c + t), 2) + std::pow((c - 1.55 * t) / (c + 1.55 * t), 2)) / 2);
    std::array<Vec, 2> out;
    const auto channel = [&](double colour) {
      const double q = roughness, k = std::log(std::clamp(colour, 0.001, 1.0)) / (5.969 - 0.215 * q + 2.532 * q * q - 10.73 * q * q * q + 5.574 * std::pow(q, 4) + 0.245 * std::pow(q, 5));
      const double through = std::exp(-k * k * 2 * std::cos(gamma_t) / std::cos(std::asin(v.x / 1.55)));
      const double shares[4] = {back, (1 - back) * (1 - back) * through, (1 - back) * (1 - back) * through * through * back,
                                back < 1 ? (1 - back) * (1 - back) * std::pow(through, 3) * back * back / (1 - through * back) : 0};
      std::array<double, 2> sum{};
      for (int p = 0; p < 4; ++p) {
        const double one = shares[p] * along(p, from, to) * about(p, turned, gamma_o, gamma_t);
        sum[0] += p ? 0 : one, sum[1] += one;
      }
      return sum;
    };
    const auto r = channel(color.x), g = channel(color.y), b = channel(color.z);
    return {Vec{r[0], g[0], b[0]}, Vec{r[1], g[1], b[1]}};
  }
};

TEST(ExactLobes, AThreadByThePage) {
  for (const Strand& s : {Strand{{0.6, 0.3, 0.1}, 0.3, 0.035, 1}, Strand{{0.9, 0.5, 0.05}, 0.8, -0.1, 0.5}, Strand{{1, 0.5, 0}, 0.2, 0, 3}})
    for (const Vec& v : {slanted(30, 1.2), slanted(80, 2.9), slanted(65, -1.4), unit(Vec{0.999, 0.02, 0.02})}) {
      const Hair hair({s.color, s.roughness, s.tilt, s.specular}, v);
      for (int i = 0; i < 200; ++i) {
        const Pair p = Point(11, std::uint32_t(i)).pair(1);
        const double z = 1 - 2 * p.a, r = std::sqrt(1 - z * z);
        const Vec l{r * std::cos(2 * kPi * p.b), r * std::sin(2 * kPi * p.b), z}, outside = hair.outside(l), all = outside + hair.inside(l);
        const auto want = s.sent(v, l);
        for (int k = 0; k < 3; ++k) {
          ASSERT_NEAR(outside[k], want[0][k], 1e-9 + 1e-8 * want[0][k]);
          ASSERT_NEAR(all[k], want[1][k], 1e-9 + 1e-8 * want[1][k]);
        }
      }
    }
}

TEST(ExactLobes, AWhiteThreadKeepsAll) {
  for (const double rough : {0.0, 0.1, 0.3, 0.6, 1.0})
    for (const double specular : {0.0, 0.7, 1.0, 5.0})
      for (const Vec& v : {slanted(10, 1.6), slanted(70, 1.2), slanted(89.9, 1.5), slanted(60, 0.01), Vec{1, 0, 0}}) {
        const Hair hair({{1, 1, 1}, rough, 0.035, specular}, v);
        double shares = 0;
        for (int p = 0; p < 4; ++p) shares += hair.share(p).x;
        EXPECT_NEAR(shares, 1, 1e-12) << rough << ", " << specular;
        if (rough < 0.2) continue;
        double all = 0;
        constexpr int n = 700;
        for (int i = 0; i < n; ++i)
          for (int j = 0; j < n; ++j) {
            const double angle = kPi * (i + 0.5) / n, x = std::cos(angle), s = std::sin(angle), t = 2 * kPi * (j + 0.5) / n;
            const Vec l{x, s * std::cos(t), s * std::sin(t)};
            all += (hair.outside(l).x + hair.inside(l).x) * s * 2 * kPi * kPi / n / n;
          }
        EXPECT_NEAR(all, 1, 1e-4) << rough << ", " << specular << ": M and N have the integral 1";
      }
}

TEST(ExactLobes, AThreadsGlintIsAMirrors) {
  // Seen from beside its normal, a thread throws what its outside mirrors to the normal's other side.
  const Vec v = unit(Vec{0, 0.5, 0.8});
  const Hair hair({{0, 0, 0}, 0.1, 0, 1}, v);
  EXPECT_GT(hair.outside({0, -v.y, v.z}).x, 100 * hair.outside(v).x);
}

/// A round thread of radius `r` along x from -length to length about `middle`, closed, with normals that are smooth.
std::shared_ptr<const Shape> thread_shape(double r, double length, int sides, bool closed = true) {
  auto s = std::make_shared<Shape>();
  for (int j = 0; j <= sides; ++j) {
    const double t = 2 * kPi * j / sides;
    const Vec n{0, std::cos(t), std::sin(t)};
    for (const double x : {-length, length}) s->points.push_back(n * r + Vec{x, 0, 0}), s->normals.push_back(n), s->uvs[0].push_back({(x + length) / 2 / length, t}), s->tangents.push_back({1, 0, 0}), s->turns.push_back(1);
  }
  for (std::uint32_t j = 0; j < std::uint32_t(sides); ++j) s->triangles.push_back({2 * j, 2 * j + 2, 2 * j + 1}), s->triangles.push_back({2 * j + 1, 2 * j + 2, 2 * j + 3});
  if (closed)
    for (std::uint32_t j = 1; j + 1 < std::uint32_t(sides); ++j) s->triangles.push_back({0, 2 * j + 2, 2 * j}), s->triangles.push_back({1, 2 * j + 1, 2 * j + 3});
  return s;
}

TEST(ExactLobes, AThreadInTheScene) {
  // Seen at one place of its width, against the sum over directions; from a coarse tube too, whose light from behind goes in
  // under a face and out through its far side.
  const Strand s{{0.6, 0.35, 0.15}, 0.4, 0.035, 0.8};
  const Sky sky{{0.2, 0.3, 0.5}, {0.6, 0.5, 0.4}, {0.3, 0.2, 0.4}};
  World w;
  w.bodies = {{.name = "thread", .shape = thread_shape(0.01, 3, 9), .color = s.color, .roughness = s.roughness}};
  w.bodies[0].specular = s.specular, w.bodies[0].scale_tilt = s.tilt, w.bodies[0].strand = true;
  const double across = 40.0 / 9 * kPi / 180;  // the middle of a face, where the normal is the face's own
  for (const double slant : {0.0, 40.0}) {
    // In the thread's own frame the normal is z; the scene's is turned about x by where the face looks.
    const double face = 2 * kPi * 2.5 / 9;
    const Vec n{0, std::cos(face), std::sin(face)}, along{1, 0, 0}, b = cross(n, along);
    const Vec v = unit(along * std::sin(slant * kPi / 180) + (n * std::cos(across * 5) + b * std::sin(across * 5)) * std::cos(slant * kPi / 180));
    w.camera = looking(v, 1e-9);
    w.camera.place.at = n * (0.01 * std::cos(kPi / 9)) + v * 0.05;
    const Vec own{dot(v, along), dot(v, b), dot(v, n)};
    const auto out = [&](const Vec& l) { return along * l.x + b * l.y + n * l.z; };
    Vec want;
    constexpr int rows = 1500;
    for (int i = 0; i < rows; ++i)
      for (int j = 0; j < rows; ++j) {
        const double z = 1 - 2 * (i + 0.5) / rows, r = std::sqrt(1 - z * z), t = 2 * kPi * (j + 0.5) / rows;
        const Vec l{r * std::cos(t), r * std::sin(t), z};
        want += s.sent(own, l)[1] * sky.from(out(l)) * (4 * kPi / rows / rows);
      }
    for (const int how : {0, 1, 2}) {
      World lit = w;
      lit.sky = sky, lit.steps = how == 1 ? 1 : 0, lit.all_light = how == 2;
      expect_everywhere(lit, want, "a thread under a sky, way " + std::to_string(how), 0.03);
    }
    for (const Vec& to : {unit(n + b * 0.4), unit(n * -1 + b * 0.3 + along * 0.2)}) {
      World lit = w;
      lit.lamps = {{.to = to, .lux = 1}};
      const Vec got = s.sent(own, {dot(to, along), dot(to, b), dot(to, n)})[1];
      expect_everywhere(lit, got, "a thread before a sun that is a point", 0.02, 2);
      lit.bodies.push_back(lit.bodies[0]);  // and another behind it
      lit.bodies[1].place.at = to * 0.1;
      expect_everywhere(lit, {}, "and one that another shades", 0.02, 2);
      lit.bodies.pop_back(), lit.lamps[0].across = 0.6, lit.all_light = slant > 0;
      const Frame disc(to);
      Vec wide;
      double total = 0;
      for (int i = 0; i < 400; ++i)
        for (int j = 0; j < 400; ++j) {
          const double q = (i + 0.5) / 400 * 0.3, t = (j + 0.5) / 400 * 2 * kPi, weight = std::sin(q);
          const Vec l = disc.out({std::sin(q) * std::cos(t), std::sin(q) * std::sin(t), std::cos(q)});
          wide += s.sent(own, {dot(l, along), dot(l, b), dot(l, n)})[1] * weight, total += weight * std::cos(q);
        }
      expect_everywhere(lit, wide * (1 / total), "a thread before a wide sun", 0.03);
    }
  }
}

TEST(ExactLobes, SmallThingsThatGlow) {
  // A square of a centimetre, by all the light: over a plane with every layer, over a thread and behind one.
  const double half = 0.005;
  const auto lit = [&](World w, const Vec& at, const Vec& expected, const std::string& what) {
    const Frame f(unit(at));
    auto s = std::make_shared<Shape>();
    s->points = {at - f.x * half - f.y * half, at + f.x * half - f.y * half, at + f.x * half + f.y * half, at - f.x * half + f.y * half}, s->triangles = {{0, 1, 2}, {0, 2, 3}};
    const double sent = 0.3 / largest(expected) * dot(at, at) / (4 * half * half);
    w.bodies.push_back({.name = "small", .shape = s, .color = {}, .emission = {sent, sent, sent}, .double_sided = true});
    w.all_light = true;
    expect_everywhere(w, expected * (0.3 / largest(expected)), what, 0.15, 10);
  };
  for (const Case& c : cases()) {
    const Vec v = slanted(40, 2), at{0.4, -0.2, 1};
    lit(world_of(c, v), at, c.page.sent(c.page.answer(v), v, unit(at)), c.name);
  }
  const Strand s{{0.6, 0.35, 0.15}, 0.4, 0.035, 1};
  World w;
  w.bodies = {{.name = "thread", .shape = thread_shape(1e-4, 0.5, 64), .color = s.color, .roughness = s.roughness}};
  w.bodies[0].scale_tilt = s.tilt, w.bodies[0].strand = true;
  w.camera = looking({0, 0, 1}, 1e-9);
  for (const Vec& at : {Vec{0.3, 0.4, 0.6}, Vec{-0.2, 0.3, -0.7}}) lit(w, at, s.sent({0, 0, 1}, unit(at))[1], at.z > 0 ? "a thread" : "a thread before it");
}

/// The same thread as a formula, cut into `sides` that lie inside it.
std::shared_ptr<const Shape> rolled(double r, double length, int sides) {
  struct Roll : Formula {
    double r;
    explicit Roll(double radius) : r(radius) {}
    At at(double u, double v) const override { return {{u, r * std::sin(v), r * std::cos(v)}, {0, std::sin(v), std::cos(v)}}; }
    std::array<Vec, 3> moves(double u, double v) const override { return {at(u, v).point, {1, 0, 0}, {0, r * std::cos(v), -r * std::sin(v)}}; }
  };
  auto s = std::make_shared<Shape>();
  s->formula = std::make_shared<Roll>(r), s->domain = {-length, length, 0, 2 * kPi};
  for (int j = 0; j <= sides; ++j)
    for (const double x : {-length, length}) s->places.push_back({x, 2 * kPi * j / sides}), s->points.push_back(s->formula->at(x, 2 * kPi * j / sides).point);
  for (std::uint32_t j = 0; j < std::uint32_t(sides); ++j) s->triangles.push_back({2 * j, 2 * j + 1, 2 * j + 2}), s->triangles.push_back({2 * j + 1, 2 * j + 3, 2 * j + 2});
  return s;
}

TEST(ExactLobes, LightThatGoesIntoAFormulasThread) {
  // At every slant, through triangles that lie beside the formula where it goes in and where it comes out. And another thread of
  // the same surface stands in its way.
  const Strand s{{0.6, 0.35, 0.15}, 0.5, 0.035, 1};
  const auto seen = [&](std::shared_ptr<const Shape> shape, double y, const Vec& to) {
    World w;
    w.look = "none", w.bodies = {{.name = "thread", .shape = std::move(shape), .color = s.color, .roughness = s.roughness}};
    w.bodies[0].strand = true, w.bodies[0].scale_tilt = s.tilt, w.lamps = {{.to = to, .lux = 1}}, w.camera = looking({0, 0, 1}, 1e-9), w.camera.place.at = {0, y, 0.5};
    return double(draw(Stage(w), Look("none", ""), {.width = 1, .height = 1, .least = 2, .most = 2, .threads = 1}).radiance[0]);
  };
  int wrong = 0;
  for (const int sides : {16, 32, 64, 200})
    for (int k = 0; k < 40; ++k) {
      const double y = 0.0095 * std::sin(k * 2.4), turn = 2 * kPi * (k + 0.37) / 40, along = 0.2 * std::sin(k * 1.7);
      const Vec to = unit(Vec{along, std::cos(turn), std::sin(turn)}), n = [&] {
        // The formula's own place at a triangle's point is told by the share of its side.
        const double step = 2 * kPi / sides, j = std::floor(std::asin(y / 0.01) / step), low = std::sin(j * step), high = std::sin((j + 1) * step);
        double v = (j + (y / 0.01 - low) / (high - low)) * step;
        if (const double i = y > 0 ? j + 1 : j - 1; y / 0.01 > std::max(low, high) || y / 0.01 < std::min(low, high)) v = i * step;
        return Vec{0, std::sin(v), std::cos(v)};
      }(), b = cross(n, {1, 0, 0});
      const auto own = [&](const Vec& d) { return Vec{d.x, dot(d, b), dot(d, n)}; };
      const double want = s.sent(own({0, 0, 1}), own(to))[1].x, got = seen(rolled(0.01, 3, sides), y, to);
      if (!(std::fabs(got - want) < 1e-6 * want + 1e-9)) ++wrong, ADD_FAILURE() << sides << " sides, y " << y << ", " << to.y << ", " << to.z << ": " << got << " for " << want;
      if (dot(to, n) < -0.2) {
        auto two = std::make_shared<Shape>(*thread_shape(0.01, 3, 24));
        const auto many = std::uint32_t(two->points.size());
        for (std::uint32_t i = 0; i < many; ++i) two->points.push_back(two->points[i] + Vec{0, to.y, to.z} * 0.1), two->normals.push_back(two->normals[i]), two->tangents.push_back({1, 0, 0}), two->turns.push_back(1), two->uvs[0].push_back({});
        for (std::size_t i = 0, end = two->triangles.size(); i < end; ++i) { const auto t = two->triangles[i]; two->triangles.push_back({t[0] + many, t[1] + many, t[2] + many}); }
        if (to.z < 0) EXPECT_EQ(seen(two, y, to), 0) << "another thread of the same mesh";
      }
    }
  EXPECT_EQ(wrong, 0);
}

TEST(ExactLobes, AThreadSeenFromWithin) {
  // Out through its own wall no far side of it is ahead: the next thing is in the way, a thread of the same mesh too. Into
  // it the far wall is its own.
  auto two = std::make_shared<Shape>(*thread_shape(0.01, 3, 24, false));
  const auto many = std::uint32_t(two->points.size());
  for (std::uint32_t i = 0; i < many; ++i) two->points.push_back(two->points[i] + Vec{0, 0, -0.1}), two->normals.push_back(two->normals[i]), two->tangents.push_back({1, 0, 0}), two->turns.push_back(1), two->uvs[0].push_back({});
  for (std::size_t i = 0, end = two->triangles.size(); i < end; ++i) { const auto t = two->triangles[i]; two->triangles.push_back({t[0] + many, t[1] + many, t[2] + many}); }
  World w;
  w.look = "none", w.bodies = {{.name = "threads", .shape = two, .color = {0.6, 0.6, 0.6}, .roughness = 0.5, .double_sided = true}}, w.bodies[0].strand = true;
  w.camera = looking({0, 0, 1}, 1e-9), w.camera.place.at = {0, 0.001, 0};  // in the first, looking down at the inside of its wall
  const auto by = [&](const Vec& to) {
    w.lamps = {{.to = unit(to), .lux = 1}};
    return draw(Stage(w), Look("none", ""), {.width = 1, .height = 1, .least = 2, .most = 2, .threads = 1}).radiance[0];
  };
  EXPECT_EQ(by({0, 0.005, -1}), 0);
  EXPECT_GT(by({0, 0.9, -1}), 0);
  EXPECT_GT(by({0, 0.1, 1}), 0);
}

TEST(ExactLobes, ACoatFromUnderItsNormal) {
  // It keeps all of an even light there too.
  Page p{.color = {1, 1, 1}, .metalness = 1, .roughness = 0.4, .coat = 1, .coat_roughness = 0.4};
  for (const double q : {60.0, 80.0}) {
    World w = world_of({"", p, true}, slanted(q, 2.7));
    w.sky = {{0.5, 0.5, 0.5}, {0.5, 0.5, 0.5}, {0.5, 0.5, 0.5}};
    expect_everywhere(w, {0.5, 0.5, 0.5}, "from under the coat's normal", 0.03);
  }
}

TEST(ExactLobes, WhatIsNoThreadIsRefused) {
  World w;
  w.bodies = {{.name = "thread", .shape = thread_shape(0.01, 1, 12)}};
  w.bodies[0].strand = true;
  EXPECT_NO_THROW(Stage{w});
  w.surfaces = Surfaces::Matte;
  EXPECT_THROW(Stage{w}, std::runtime_error);
  w.surfaces = Surfaces::Defined;
  auto turned = std::make_shared<Shape>(*w.bodies[0].shape);
  for (auto& t : turned->triangles) std::swap(t[1], t[2]);
  w.bodies[0].shape = turned;
  EXPECT_THROW(Stage{w}, std::runtime_error);
  auto bare = std::make_shared<Shape>(*thread_shape(0.01, 1, 12));
  bare->tangents[3] = bare->normals[3];
  w.bodies[0].shape = bare;
  EXPECT_THROW(Stage{w}, std::runtime_error);
}

TEST(ExactLobes, AHeadOfWhiteHair) {
  // White threads lose nothing: in an even light a crowd of them can't be told from it, however often light goes from one to
  // the next. By all the light, and with a floor of white metal beneath.
  World w;
  w.look = "none", w.all_light = true, w.sky = {{0.5, 0.5, 0.5}, {0.5, 0.5, 0.5}, {0.5, 0.5, 0.5}};
  const auto shape = thread_shape(0.05, 3, 24);
  for (int k = 0; k < 40; ++k) {
    Body b{.name = "thread", .shape = shape, .color = {1, 1, 1}, .roughness = 0.35};
    b.place.at = {0, (k % 8 - 3.5) * 0.13 + 0.05 * (k / 8 % 2), (k / 8) * 0.12};
    const double c = std::cos(0.2 * (k % 5 - 2)), s = std::sin(0.2 * (k % 5 - 2));
    b.place.x = {c, s, 0}, b.place.y = {-s, c, 0}, b.strand = true;
    w.bodies.push_back(b);
  }
  w.camera = looking(slanted(20), 0.5), w.background = {0.5, 0.5, 0.5};
  w.camera.place.at = slanted(20) * 5;
  const Picture p = draw(Stage(w, kThreads), Look("none", ""), {.width = 8, .height = 8, .tolerance = 0.5, .threads = kThreads});
  const double want = code(Vec{0.5, 0.5, 0.5}).x;
  double mean = 0, stated = 0;
  for (std::size_t i = 0; i < p.value.size(); i += 3) {
    const double off = double(p.value[i]) * 255 - want;
    EXPECT_NEAR(off, 0, 5 * double(p.error[i]) + 0.05);
    mean += off / 64, stated += std::pow(double(p.error[i]) / 64, 2);
  }
  EXPECT_NEAR(mean, 0, 5 * std::sqrt(stated) + 0.02);
}

}  // namespace
}  // namespace palladion::reference::scene
