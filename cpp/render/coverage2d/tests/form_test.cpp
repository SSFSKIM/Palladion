// The paint that a form gives under its lights, against the formulas of its page
// (docs/doperpowers/specs/2026-12-24-c2-form-light-design.md) in binary64.
#include <gtest/gtest.h>

#include <random>

#include "../src/reach.h"
#include "palladion/render/coverage2d/maps.h"
#include "palladion/render/coverage2d/plane_draw.h"
#include "palladion/scene/pictures.h"
#include "rest_scenes.h"

namespace palladion::render::coverage2d {
namespace {
using namespace testing;
using scene::FormPiece;
using scene::FormUse;
using Shape = FormPiece::Shape;

std::shared_ptr<const scene::StopList> list_of(scene::Vec4 a, scene::Vec4 b) {
  return scene::make_stop_list({{0, a}, {1, b}}, schema::Interpolation::Encoded, false);
}
FormPiece capsule(std::array<double, 4> from, std::array<double, 4> to, double flat = 1) { return {.from = from, .to = to, .flat = flat}; }
FormPiece swell(std::array<double, 4> at) { return {.shape = Shape::Swell, .from = at, .to = at}; }

struct Height {
  double melt;
  std::vector<FormPiece> pieces;
  std::function<double(double, double)> picture;  // of a Shape::Picture, in the form's space

  static double of(const FormPiece& p, double x, double y) {
    const double ex = p.to[0] - p.from[0], ey = p.to[1] - p.from[1], square = ex * ex + ey * ey, dx = x - p.from[0], dy = y - p.from[1];
    const double raw = square > 0 ? (dx * ex + dy * ey) / square : 0, t = std::clamp(raw, 0., 1.), d = std::hypot(dx - t * ex, dy - t * ey);
    double s = 0;
    if (square > 0) {
      const double w = std::min(.5, std::max(p.from[3], p.to[3]) / std::sqrt(square));
      const auto up = [&](double v) { return v <= -w ? 0 : v >= w ? v : (v + w) * (v + w) / (4 * w); };
      s = up(raw) - up(raw - 1);
    }
    const double z = p.from[2] + s * (p.to[2] - p.from[2]), r = p.from[3] + s * (p.to[3] - p.from[3]), join = r * 2.25 / std::sqrt(6.0625);
    return z + p.flat * (d <= join ? std::sqrt(r * r - d * d) : std::sqrt(6.0625) * r - 2.25 * d);
  }
  double operator()(double x, double y) const {
    double h = -INFINITY;
    for (const FormPiece& p : pieces) {
      if (p.shape == Shape::Swell) {
        const double left = 1 - (std::pow(x - p.from[0], 2) + std::pow(y - p.from[1], 2)) / (p.from[3] * p.from[3]);
        if (left > 0) h += p.from[2] * left * left * left;
        continue;
      }
      const double v = p.shape == Shape::Picture ? p.from[2] + picture(x, y) : of(p, x, y), less = std::max(melt - std::fabs(h - v), 0.);
      h = std::max(h, v) + (melt > 0 ? less * less / (4 * melt) : 0);
    }
    return h;
  }
  std::array<double, 3> normal(double x, double y) const {
    const double e = 1e-4, gx = ((*this)(x + e, y) - (*this)(x - e, y)) / (2 * e), gy = ((*this)(x, y + e) - (*this)(x, y - e)) / (2 * e), l = 1 / std::sqrt(gx * gx + gy * gy + 1);
    return {-gx * l, -gy * l, l};
  }
};
double dot(const std::array<double, 3>& a, const std::array<double, 3>& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// A light whose red is .5 + q / 2, q its value on the form.
scene::FormLight shows_q(std::array<double, 3> lamp, bool far) {
  scene::FormLight l;
  l.stops = list_of({1, 0, 0, 1}, {0, 0, 0, 1}), l.softness = 2, l.lamp = lamp, l.far = far;
  return l;
}
scene::Draw2 lit(const FormUse& f) {
  auto d = bare();
  d.paint = scene::PaintKind::Form, d.form = scene::make_form_use(f);
  return d;
}
double red(const auto& shot, int x, int y) { return shot[size_t(y * W + x)][0]; }

TEST(Form, ItsLightIsThatOfThePagesFormulas) {
  std::mt19937 rng(7);
  const auto unit = [&] { return std::uniform_real_distribution<double>(0, 1)(rng); };
  const auto pick = [&](int n) { return int(rng() % unsigned(n)); };
  for (int round = 0; round < 24; ++round) {
    Height want{round % 3 ? 4 + 12 * unit() : 0, {}, {}};
    std::array<double, 4> last{20 + 100 * unit(), 20 + 80 * unit(), 0, 15};
    for (int k = 0, n = 1 + pick(round < 20 ? 8 : 40); k < n; ++k) {
      const auto mark = [&] { return std::array{160 * unit(), 120 * unit(), 60 * unit() - 30, 6 + 34 * unit()}; };
      const auto from = pick(3) ? last : mark(), to = pick(4) ? mark() : from;
      if (k && !pick(4)) want.pieces.push_back(swell({160 * unit(), 120 * unit(), 50 * unit() - 25, 8 + 20 * unit()}));
      else want.pieces.push_back(capsule(from, to, .4 + unit())), last = to;
    }
    // The form's space is the frame's, or turned, sheared and of another size.
    const Affine2d place = round % 2 ? Affine2d{1, 0, 0, 1, 0, 0} : turned(40. * round, 1.7, 1.3, 30, 20);
    const bool far = round % 4 == 3;
    const std::array<double, 3> lamp = far ? std::array{.5, -.6, .4} : std::array{160 * unit(), 120 * unit(), 40 + 60 * unit()};
    FormUse f;
    f.form = scene::make_form(want.melt, want.pieces), f.place = place, f.lights = {shows_q(lamp, far)};
    const auto shot = shoot(lit(f));
    double most = 0;  // a pixel shows the mean over itself, and close to the lamp q is not straight over one
    std::array<double, 4> where{};
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const double k = place[0] * place[3] - place[1] * place[2], u = x + .5 - place[4], v = y + .5 - place[5];
        const double X = (place[3] * u - place[2] * v) / k, Y = (place[0] * v - place[1] * u) / k;
        const auto n = want.normal(X, Y);
        std::array<double, 3> to = lamp;
        if (!far) {
          to = {lamp[0] - X, lamp[1] - Y, lamp[2] - want(X, Y)};
          const double l = 1 / std::sqrt(dot(to, to));
          for (double& c : to) c *= l;
        }
        // Where two pieces cross without melting the difference takes both.
        const auto beside = want.normal(X + .003, Y + .002);
        if (std::fabs(beside[0] - n[0]) + std::fabs(beside[1] - n[1]) > .02) continue;
        const double off = std::fabs(red(shot, x, y) - std::clamp(.5 + .5 * dot(n, to), 0., 1.));
        if (off > most) most = off, where = {double(x), double(y), red(shot, x, y), .5 + .5 * dot(n, to)};
      }
    EXPECT_LT(most, .008) << round << " at " << where[0] << ' ' << where[1] << ": " << where[2] << ", not " << where[3];
  }
}

// An edge without a width: a pixel shows the mean over itself, so a picture is the mean of one drawn four times as large.
TEST(Form, AHardEdgeIsAPixelWide) {
  const std::vector<FormPiece> pieces{capsule({40, 60, 0, 30}, {110, 40, 20, 14}), capsule({110, 40, 20, 14}, {130, 90, 0, 22}), swell({60, 60, -12, 14})};
  for (const double size : {1., .25}) {  // a figure, and a far one
    scene::FormLight l;
    l.stops = list_of({1, 0, 0, 1}, {1, 0, 0, 1}), l.lamp = {130, 10, 70}, l.at = .4;
    l.stops = scene::make_stop_list({{.5f, {1, 1, 1, 1}}, {.5f, {0, 0, 0, 1}}}, schema::Interpolation::Encoded, false);
    FormUse f;
    f.form = scene::make_form(8, pieces), f.lights = {l}, f.place = {size, 0, 0, size, 0, 0};
    const auto shot = shoot(lit(f));
    std::vector<double> mean(size_t(W) * H);
    for (int j = 0; j < 4; ++j)
      for (int i = 0; i < 4; ++i) {  // a quarter of the frame at a time
        auto g = f;
        g.place = {4 * size, 0, 0, 4 * size, -double(W) * i, -double(H) * j};
        const auto part = shoot(lit(g));
        for (int y = 0; y < H; ++y)
          for (int x = 0; x < W; ++x) mean[size_t((y + H * j) / 4 * W + (x + W * i) / 4)] += red(part, x, y) / 16;
      }
    double off = 0, most = 0;
    int edge = 0;
    const int w = int(W * size), h = int(H * size);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const double d = std::fabs(red(shot, x, y) - mean[size_t(y * W + x)]);
        off += d, most = std::max(most, d), edge += mean[size_t(y * W + x)] > .02 && mean[size_t(y * W + x)] < .98;
      }
    EXPECT_GT(edge, 20) << size;
    EXPECT_LT(off / edge, .06) << size;
    EXPECT_LT(most, .45) << size;
  }
}

TEST(Form, LightFallsOffIsAddedAndKeepsToTheRim) {
  FormUse f;
  f.form = scene::make_form(0, {capsule({80, 60, 0, 40}, {80, 60, 0, 40})}), f.base = {.2f, .4f, .6f, 1};
  scene::FormLight l;
  l.stops = list_of({1, .5f, 0, 1}, {1, .5f, 0, 1}), l.lamp = {80, 60, 140}, l.reach = 100, l.gain = 1.5, l.cut = .5;
  const auto at = [&](const scene::FormLight& one, int x, int y) {
    f.lights = {one};
    return shoot(lit(f))[size_t(y * W + x)];
  };
  // In the middle the ball is 40 high and the lamp 100 above it: half the light is left, of which 1.5 less .5 is a quarter.
  for (size_t k = 0; k < 3; ++k) EXPECT_NEAR(at(l, 80, 60)[k], f.base[k] + .25 * ((k == 0 ? 1 : k == 1 ? .5 : 0) - f.base[k]), .003);
  l.add = true;
  EXPECT_NEAR(at(l, 80, 60)[0], .2 + .25, .003);
  EXPECT_NEAR(at(l, 80, 60)[3], 1, 1e-6);
  l.add = false, l.reach = 1e-6;  // too short for the kernel's numbers: dark, and the rest is there
  for (size_t k = 0; k < 3; ++k) EXPECT_NEAR(at(l, 80, 60)[k], f.base[k], .003);
  l.reach = 0, l.gain = 1, l.cut = 0, l.rim_from = .2, l.rim_to = .4;  // n.z .8 to .6, which is 24 to 32 from the middle
  EXPECT_NEAR(at(l, 80, 60)[0], .2, .003);
  EXPECT_NEAR(at(l, 80 + 34, 60)[0], 1, .003);
  const double r = 28.5, z = std::sqrt(1 - r * r / 1600);
  EXPECT_NEAR(at(l, 80 + 28, 60)[0], .2 + .8 * (1 - z - .2) / .2, .02);
}

TEST(Form, PicturesOfHeightMeltInAndTurnWithTheNet) {
  Resources r;
  // The spline of a square's cells is the square and a quarter of a cell's, so this bump is known.
  const auto bump = [](double x, double y) { return 24 * std::exp(-(std::pow((x - 6) / 22, 2) + std::pow((y + 4) / 15, 2))); };
  constexpr uint32_t n = 120;
  const auto picture = r.numbers(n, n, 2, [&](double x, double y, uint32_t k) { return k ? bump(x - 60, 60 - y) / 30 : .9; });
  FormPiece p{.shape = Shape::Picture, .from = {0, 0, 3, 0}, .picture = picture, .channel = 1, .place = {1, 0, 0, 1, -60, -60}, .width = n, .height = n, .low = 0, .high = 30};
  const Affine2d m = turned(33, 1.2, 1.2, 80, 60);
  const FormPiece arm = capsule({120, 80, 0, 20}, {90, 70, 8, 12});
  Height want{6, {p, arm}, {}};
  want.picture = [&](double x, double y) {  // the bump under the net, its heights as they are
    const double k = m[0] * m[3] - m[1] * m[2], u = x - m[4], v = y - m[5];
    return bump((m[3] * u - m[2] * v) / k, (m[0] * v - m[1] * u) / k);
  };
  FormUse f;
  const std::array<double, 3> lamp{100, 20, 60};
  f.form = scene::make_form(6, {p, arm}), f.lights = {shows_q(lamp, false)};
  auto d = lit(f);
  d.rest = grid(6, 60, [&](const Point& q) { return at(m, q); });
  const auto shot = shoot(d, r.resources());
  double most = 0;
  for (int y = 10; y < H - 10; ++y)
    for (int x = 30; x < W - 30; ++x) {
      const double X = x + .5, Y = y + .5;
      const Point rest{(m[3] * (X - m[4]) - m[2] * (Y - m[5])) / (1.44), (m[0] * (Y - m[5]) - m[1] * (X - m[4])) / 1.44};
      if (std::fabs(rest[0]) > 57 || std::fabs(rest[1]) > 57) continue;
      const auto normal = want.normal(X, Y);
      std::array<double, 3> to{lamp[0] - X, lamp[1] - Y, lamp[2] - want(X, Y)};
      const double l = 1 / std::sqrt(dot(to, to));
      for (double& c : to) c *= l;
      most = std::max(most, std::fabs(red(shot, x, y) - std::clamp(.5 + .5 * dot(normal, to), 0., 1.)));
    }
  EXPECT_LT(most, .012);
}

// A form of pictures alone has one list for the whole frame. With a swell far off it has its lists by cells.
TEST(Form, ItsListsByCellsChangeNoPixel) {
  Resources r;
  const auto picture = r.numbers(40, 40, 1, [](double x, double y, uint32_t) { return .5 + .4 * std::sin(x / 5) * std::cos(y / 7); });
  FormPiece p{.shape = Shape::Picture, .from = {0, 0, 0, 0}, .picture = picture, .place = {double(W) / 40, 0, 0, double(H) / 40, 0, 0}, .width = 40, .height = 40, .low = 0, .high = 30};
  FormUse f;
  f.form = scene::make_form(6, {p}), f.lights = {shows_q({100, 20, 60}, false)};
  const auto one = shoot(lit(f), r.resources());
  f.form = scene::make_form(6, {p, swell({-1e5, -1e5, 9, 10})});
  EXPECT_TRUE(std::ranges::equal(one, shoot(lit(f), r.resources())));
  EXPECT_GT(std::ranges::max(one, {}, [](const auto& c) { return c[0]; })[0], .5);
}

// Lights over a gradient and an image: each makes its colour of the paint's own there, in linear light.
TEST(Form, LightsTakeThePaintUnderThem) {
  const auto light = [](double c) { return c <= .04045 ? c / 12.92 : std::pow((c + .055) / 1.055, 2.4); };
  const auto code = [](double v) { return v <= .0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - .055; };
  Resources r;
  for (const bool image : {false, true}) {
    auto under = bare();
    if (image) {
      auto u = std::make_shared<scene::PictureUse>();
      u->image = r.image(16, 12, [](double x, double y, uint32_t k) { return k == 0 ? x / 16 : k == 1 ? y / 12 : k == 2 ? .8 - x / 30 : 1 - y / 20; });
      u->place = {double(W) / 16, 0, 0, double(H) / 12, 0, 0};
      under.paint = scene::PaintKind::Picture, under.picture = u, under.color = {0, 0, 0, 1};
    } else {
      auto g = std::make_shared<scene::Gradient>();
      g->stops = list_of({.02f, .3f, 1, 1}, {.9f, .01f, 0, .4f}), g->to = {double(W), 0};
      under.paint = scene::PaintKind::Linear, under.gradient = g, under.color = {0, 0, 0, 1};
    }
    const auto own = shoot(under, r.resources());
    FormUse f;
    f.form = scene::make_form(0, {capsule({80, 60, 0, 40}, {80, 60, 0, 40})});
    f.surface = std::make_shared<const scene::FormSurface>(scene::FormSurface{under.paint, under.color, under.gradient, under.picture});
    f.shade = {.3, .2, .5}, f.shade_sheen = .16;
    scene::FormLight l;  // of one alpha everywhere
    l.stops = scene::make_stop_list({{0, {1, 1, 1, .6f}}}, schema::Interpolation::Encoded, false);
    l.on_base = true, l.factor = {1.4, .9, .6}, l.sheen = .08, l.lamp = {0, 0, 1}, l.far = true;
    f.lights = {l};
    const auto shot = shoot(lit(f), r.resources());
    double most = 0, spread = 0;
    for (size_t i = 0; i < own.size(); ++i) {
      std::array<double, 3> b;
      for (size_t k = 0; k < 3; ++k) b[k] = own[i][3] > 0 ? light(own[i][k] / own[i][3]) : 0;
      const double s = std::pow(std::min(1., 20 * (.2126 * b[0] + .7152 * b[1] + .0722 * b[2])), 2);
      for (size_t k = 0; k < 3; ++k) {
        const auto of = [&](double factor, double sheen) { return code(std::min(1., factor * (b[k] + sheen * s))); };
        most = std::max(most, std::fabs(shot[i][k] - own[i][3] * (.4 * of(f.shade[k], .16) + .6 * of(l.factor[k], .08))));
        spread = std::max(spread, std::fabs(shot[i][k] - shot[0][k]));
      }
      most = std::max(most, std::fabs(shot[i][3] - own[i][3]));
    }
    EXPECT_LT(most * 255, .15) << image;
    EXPECT_GT(spread, .2);
  }
}

// What `c` takes of a lamp from the place (x, y, z), in binary64 and with the point of an axis nearest to the lamp's line searched for.
struct Shade {
  double reach, softness, spread = 0;  // the softness a pixel at least
  double by(const scene::FormCaster& c, std::array<double, 3> p, std::array<double, 3> lamp, bool far) const {
    const auto& m = c.place;
    const double det = m[0] * m[3] - m[1] * m[2], scale = std::sqrt(std::fabs(det));
    std::array<double, 3> v = lamp;
    if (!far)
      for (size_t k = 0; k < 3; ++k) v[k] -= p[k];
    double left = 1;
    for (const FormPiece& q : c.form->pieces) {
      const auto turned = [&](double x, double y, double z) { return std::array{scale * (m[3] * x - m[2] * y) / det, scale * (m[0] * y - m[1] * x) / det, z / q.flat}; };
      const auto u = turned(v[0], v[1], v[2]), at = turned(p[0] - m[4], p[1] - m[5], p[2] - c.rise);
      const double uu = dot(u, u);
      const auto ball = [&](double s, bool line, double* off) {
        const double r = scale * (q.from[3] + s * (q.to[3] - q.from[3]));
        std::array<double, 3> to;
        for (size_t k = 0; k < 3; ++k) to[k] = scale * (q.from[k] + s * (q.to[k] - q.from[k])) / (k == 2 ? q.flat : 1) - at[k];
        double t = dot(to, u) / uu;
        if (!line) t = std::clamp(t, 0., far ? 1e30 : 1);
        const double d = std::hypot(to[0] - t * u[0], to[1] - t * u[1], to[2] - t * u[2]);
        if (off) return *off = d;
        const double across = std::hypot(v[0], v[1]), way = t * across - std::sqrt(std::max(r * r - d * d, 0.)) * across / std::sqrt(uu);
        const auto held = [](double x) { return std::clamp(x, 0., 1.); };
        const double off2 = (u[0] - to[0]) * (u[0] - to[0]) + (u[1] - to[1]) * (u[1] - to[1]) + (u[2] - to[2]) * (u[2] - to[2]);
        const double free = far ? 1 : held((off2 - r * r) / std::max(8 * r * r, 1e-18));  // the lamp is let by what it touches
        const double wide = softness + spread * t * across;
        return free * held((r - d) / wide + .5) * held(2 * r / wide) * held(t * std::sqrt(uu) / softness) * (reach > 0 ? held((reach - way) / (.6 * reach)) : 1);
      };
      double lo = 0, hi = 1;
      for (int k = 0; k < 200; ++k) {
        const double a = lo + (hi - lo) / 3, b = hi - (hi - lo) / 3;
        double fa, fb;
        ball(a, true, &fa), ball(b, true, &fb);
        (fa <= fb ? hi : lo) = fa <= fb ? b : a;
      }
      left *= 1 - c.alpha * std::max({ball(0, false, nullptr), ball(1, false, nullptr), ball((lo + hi) / 2, false, nullptr)});
    }
    return 1 - left;
  }
};
// A form whose light of one colour is black where it is shaded.
FormUse shaded(std::vector<FormPiece> pieces, std::array<double, 3> lamp, bool far, std::vector<scene::FormCaster> by) {
  FormUse f;
  f.form = scene::make_form(0, std::move(pieces)), f.base = {0, 0, 0, 1}, f.casters = std::move(by);
  scene::FormLight l;
  l.stops = list_of({1, 1, 1, 1}, {1, 1, 1, 1}), l.lamp = lamp, l.far = far, l.shadowed = 1;
  f.lights = {l};
  return f;
}

// Trace rays through the drawing to a floor (or turned wall), then from there to the lamp.
TEST(Form, PlanesMeetRaysFromTheEye) {
  for (const bool floor : {false, true})
    for (const bool ortho : {false, true})
      for (const bool far : {false, true}) {
        const std::array<double, 3> n = floor ? (ortho ? std::array{0., .8, .6} : std::array{0., 1., 0.}) : std::array{.6, 0., .8};
        const double r = floor ? -20 : -38;
        const auto lamp = far ? std::array{0., .6, -.8} : std::array{88., 156., -60.};
        FormUse f;
        f.form = scene::make_form(0, {{.shape = Shape::Plane, .from = {n[0], n[1], n[2], r}, .to = {80, 100, ortho ? 0. : .005, 0}}});
        f.lights = {shows_q(lamp, far)};
        f.lights[0].reach = 140;
        const auto shot = shoot(lit(f));
        double most = 0;
        for (int y = 2; y < H; y += 3)
          for (int x = 2; x < W; x += 3) {
            std::array<double, 3> p{x + .5, y + .5, 0}, ray{ortho ? 0. : p[0] - 80, ortho ? 0. : p[1] - 100, -200};
            const double along = -(dot(p, n) + r) / std::min(dot(n, ray), -.001);
            auto v = lamp;
            if (!far)
              for (size_t i = 0; i < 3; ++i) v[i] -= p[i] + along * ray[i];
            const double value = far ? dot(n, v) : dot(n, v) / std::sqrt(dot(v, v)), fall = far ? 1 : 1 / (1 + dot(v, v) / (140 * 140));
            most = std::max(most, std::fabs(red(shot, x, y) - .5 * (1 + value) * fall));
          }
        EXPECT_LT(most, .004) << floor << ortho << far;
      }
}

scene::FormCaster pane(double high, bool tinted = true) {
  scene::Draw2 box = bare();
  box.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{55, 0}, {105, 0}, {105, 120}, {55, 120}}));
  box.color = {1, .5, 0, 1};
  auto content = scene::make_picture_content({box});
  const auto at = [&](double s) {
    auto pic = std::make_shared<scene::PictureUse>();
    pic->soft = scene::make_soft_picture(content, {s, s}, schema::Interpolation::Encoded, tinted, false, !tinted).picture;
    pic->tinted = tinted;
    return pic;
  };
  scene::FormCaster c;
  c.lamp = 0, c.shadow = tinted, c.picture = at(1), c.softer = {at(2), at(4), at(8)};
  c.stands = std::make_shared<const std::array<double, 20>>(std::array<double, 20>{
      0, 0, 1, -high, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, .8, 1, .04, .5});
  return c;
}

// Light through a window: panes that throw on a page (`near`: by a lamp at twice their height) or stand as a sheet before a wall, `size` pixels
// wide there and `soft`. What it takes of the light at the row 60, from the pane's right edge on.
struct Pane {
  double size = 150, soft = 0;
  bool near = false, sheet = false, colour = false;
  double wide = 0;   // of a pane that is not as wide as it is high
  double shift = 0;  // where its edge lies in its own drawing, and so between two cells
  double zoom = 1;   // of the camera
  std::vector<double> takes(double edge, SoftStore* store = nullptr) const {
    edge -= shift;
    const double scale = near ? .5 : 1, across = wide > 0 ? wide : size;
    scene::Draw2 box = bare();
    box.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{float(shift - across), float(-size / 2)}, {float(shift), float(-size / 2)}, {float(shift), float(size / 2)}, {float(shift - across), float(size / 2)}}));
    if (colour) box.color = {1, .5f, 0, 1};
    auto pic = std::make_shared<scene::PictureUse>();
    pic->soft = scene::make_soft_picture(scene::make_picture_content({box}), {soft, soft}, colour ? schema::Interpolation::Linear : schema::Interpolation::Encoded, !colour, false, colour).picture;
    pic->tinted = !colour;
    scene::FormCaster c;
    c.picture = pic, c.place = {scale, 0, 0, scale, scale * edge + (1 - scale) * 80, 60}, c.rise = 50, c.lamp = 0, c.inverse = true;
    if (sheet) c.place = {1, 0, 0, 1, edge, 60}, c.stands = std::make_shared<const std::array<double, 20>>(std::array<double, 20>{0, 0, 1, -50, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0, 1});
    auto f = shaded({FormPiece{.shape = Shape::Plane, .from = {0, 0, 1, 0}}}, {near ? 80. : 0., near ? 60. : 0., near ? 100. : 1.}, !near, {c});
    Placed placed;
    SoftStore own;
    const auto d = lit(f);
    const Paint p = paint_draw(d, {zoom, 0, 0, zoom, 0, 0}, W, H, {}, store ? *store : own, placed);
    const Paints paints({}, placed.gradients, {}, nullptr, placed.pictures, placed.nets.placed, placed.forms, placed.edges);
    std::vector<double> out;
    for (int x = 0; x < W; ++x) out.push_back(1 - colour_at(p, paints, x, 60)[0] * 0x1p-24);
    return out;
  }
  // Where the light ends, beside the edge, and the width that a Gaussian would have, over a pixel's phases.
  std::array<double, 2> edge() const {
    constexpr int kPhases = 16;
    std::vector<double> all(size_t(W * kPhases));
    for (int k = 0; k < kPhases; ++k) {
      const auto row = takes(90 + double(k) / kPhases);
      for (int x = 0; x < W; ++x) all[size_t(x * kPhases + kPhases - 1 - k)] = row[size_t(x)];
    }
    const int middle = 90 * kPhases, reach = int((4 + 5 * soft) * kPhases);
    double sum = 0, mean = 0, square = 0;
    for (int i = middle - reach; i < middle + reach; ++i) {
      const double d = all[size_t(i + 1)] - all[size_t(i)], x = double(i + 1 - middle) / kPhases - .5 + .5 / kPhases;
      sum += d, mean += d * x, square += d * x * x;
    }
    EXPECT_NEAR(sum, 1, .002);
    mean /= sum;
    return {mean, std::sqrt(std::max(0., square / sum - mean * mean))};
  }
};

TEST(Form, LightThroughAWindowIsAsSoftAsWasSaid) {
  double hard = 0;
  for (const bool sheet : {false, true})
    for (const bool near : {false, true})
      for (const bool colour : {false, true})
        for (const double size : {40., 150., 1500., 40000.})
          for (const double soft : {0., .2, 1., 2.5, 7.})
            for (const double shift : {0., .4}) {
              if ((sheet && near) || size < 9 * soft) continue;
              const Pane pane{.size = size, .soft = soft, .near = near, .sheet = sheet, .colour = colour, .shift = shift};
              const auto [at, wide] = pane.edge();
              const std::string which = (sheet ? "sheet " : near ? "near " : "far ") + std::string(colour ? "colour " : "") + std::to_string(size) + " soft " + std::to_string(soft) + " at " + std::to_string(shift);
              EXPECT_NEAR(at, 0, .03) << which;
              if (soft >= 1) EXPECT_NEAR(wide, soft, .02 * soft + .08 / soft) << which;  // but for where in a cell the edge lies
              else EXPECT_LT(wide, .57) << which;                                         // a pixel's own is .29
              if (soft == 0) hard = std::max(hard, wide);
              if (soft == 0) EXPECT_GT(wide, .3) << which;
            }
  std::cout << "a hard edge is as wide as a Gaussian of " << hard << " px at the most\n";
}

// Of a very large picture what the frame reads is made, and towards the horizon of its sheet that is any way off.
TEST(Form, AHardSheetIsThereUpToItsHorizon) {
  scene::Draw2 box = bare();
  box.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{4650, -40000}, {90000, -40000}, {90000, 40000}, {4650, 40000}}));
  auto pic = std::make_shared<scene::PictureUse>();
  pic->soft = scene::make_soft_picture(scene::make_picture_content({box}), {0, 0}, schema::Interpolation::Encoded, true).picture, pic->tinted = true;
  scene::FormCaster c;
  c.picture = pic, c.lamp = 0, c.inverse = true;
  c.stands = std::make_shared<const std::array<double, 20>>(std::array<double, 20>{0, 0, 1, -50, 1, 0, 0, 0, 0, 1, 0, -60, -1. / 155, 0, 0, 1, 1, 0, 0, 1});
  const auto shot = shoot(lit(shaded({FormPiece{.shape = Shape::Plane, .from = {0, 0, 1, 0}}}, {0, 0, 1}, true, {c})));
  for (int x = 0; x < W; ++x)
    if (x < 148 || x > 156) EXPECT_NEAR(red(shot, x, 60), 0, .01) << x;
    else if (x > 151 && x < 154) EXPECT_NEAR(red(shot, x, 60), 1, .01) << x;  // it is seen from 150 on
}

// What is as narrow as a pixel gives as much light wherever it lies between two, and what moves is made once.
TEST(Form, ASlatsLightHoldsStillAsItMoves) {
  for (const double wide : {.5, 1., 1.7, 3.}) {
    Pane pane{.size = 1200, .wide = wide};
    SoftStore store;
    double least = INFINITY, most = 0;
    for (int k = 0; k < 32; ++k) {
      double sum = 0;
      for (const double v : pane.takes(80 + k / 32., &store)) sum += 1 - v;
      least = std::min(least, sum), most = std::max(most, sum);
    }
    EXPECT_NEAR(.5 * (least + most), wide, .02) << wide;
    EXPECT_LT(most - least, .05 * wide) << wide;
    EXPECT_EQ(store.made(), 1u) << wide;
  }
  SoftStore store;
  for (int k = 0; k < 60; ++k) Pane{.zoom = std::pow(1.01, k)}.takes(80, &store);  // and few times as the camera comes nearer
  EXPECT_LE(store.made(), 5u);
}

// A pixel along the width of a narrow pane near its vanishing point sees many
// divisions. Across it the same pixel still resolves one pane from the next.
TEST(Form, ALongFootprintReadsAlongItsLengthOnly) {
  const FormPiece wall{.shape = Shape::Plane, .from = {0, 0, 1, 0}};
  auto c = pane(30);
  auto screen = *c.stands;
  screen[4] = 32, screen[7] = 80 - 32 * 80.5;
  screen[17] = .5, screen[18] = 0;
  c.stands = std::make_shared<const std::array<double, 20>>(screen);
  std::vector<scene::Draw2> blinds;
  for (int x = 0; x < 160; x += 8) {
    auto box = bare();
    const float a = float(x) - 2;
    box.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{a, 0}, {a + 4, 0}, {a + 4, 60}, {a, 60}}));
    blinds.push_back(box);
  }
  const auto content = scene::make_picture_content(blinds);
  const auto at = [&](double s) {
    auto pic = std::make_shared<scene::PictureUse>();
    pic->soft = scene::make_soft_picture(content, {s, s}, schema::Interpolation::Encoded, true).picture;
    pic->tinted = true;
    return pic;
  };
  c.picture = at(.5), c.softer = {at(1), at(2), at(4), at(8)};
  const auto shot = shoot(lit(shaded({wall}, {0, 0, 1}, true, {c})));
  for (int x = 79; x <= 81; ++x) {
    EXPECT_NEAR(red(shot, x, 40), .6, .025);  // .8 of the light, blocked half of the way
    EXPECT_LT(red(shot, x, 57), .65);
    EXPECT_GT(red(shot, x, 62), .95);
  }
  // The authored softness may end well before the width of a minified pixel.
  c.softer.clear();
  screen[4] = screen[9] = 16;
  screen[11] = 32 - 16 * 60.5;
  for (int shift = 0; shift < 8; ++shift) {
    screen[7] = 80 - 16 * 80.5 + shift;
    c.stands = std::make_shared<const std::array<double, 20>>(screen);
    const auto far = shoot(lit(shaded({wall}, {0, 0, 1}, true, {c})));
    EXPECT_NEAR(red(far, 80, 60), .6, .025) << shift;
  }
}

// Where a sheet's picture is looked up at all, and how soft its pictures are made, follows from where its shadow can fall: which must not
// change a pixel. And its softer pictures are made from the sharper ones, which nobody may see.
struct Plainly {
  explicit Plainly(PlainShadows with) { plain_shadows = with; }
  ~Plainly() { plain_shadows = {}; }
};
FormUse sheets_before_a_plane(std::mt19937& rng, bool lean) {
  const auto unit = [&] { return std::uniform_real_distribution<double>(0, 1)(rng); };
  const auto about = [&](double by) { return (2 * unit() - 1) * by; };
  const auto way = [&](double off) {  // a direction near the z axis
    std::array<double, 3> v{about(off), about(off), 1};
    const double l = std::sqrt(dot(v, v));
    for (double& x : v) x /= l;
    return v;
  };
  const std::array<double, 2> middle = lean ? std::array{0., 0.} : std::array{80., 60.};
  const double wide = lean ? 240 : 80;
  std::vector<FormPiece> pieces;
  const int kind = int(3 * unit());
  if (kind == 1) {  // a wall, seen straight or by an eye
    const auto n = way(.8);
    pieces = {{.shape = Shape::Plane, .from = {n[0], n[1], n[2], about(30) - n[0] * middle[0] - n[1] * middle[1]}, .to = {middle[0], middle[1], unit() < .5 ? 0 : .002 + .003 * unit(), 0}}};
  } else if (kind == 2) {  // a floor up to its horizon
    pieces = {{.shape = Shape::Plane, .from = {about(.1), 1, about(.1), -middle[1] - 10 - 20 * unit()}, .to = {middle[0], middle[1] + about(30), .003 + .004 * unit(), 0}}};
  }
  const bool far = unit() < .5;
  std::array<double, 3> lamp = far ? way(1.5) : std::array{middle[0] + about(1.5 * wide), middle[1] + about(1.5 * wide), 60 + 250 * unit()};
  if (far && kind == 2) lamp[1] = .5 + unit();
  std::vector<scene::FormCaster> by;
  for (int k = 1 + int(3 * unit()); k; --k) {
    std::vector<scene::Draw2> draws;
    for (int i = 1 + int(3 * unit()); i; --i) {
      auto box = bare();
      const float x = float(about(.6 * wide)), y = float(about(.6 * wide)), w = float(2 + .3 * wide * unit()), h = float(2 + .3 * wide * unit());
      box.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}}));
      box.color = {1, .5, float(unit()), float(.4 + .6 * unit())};
      draws.push_back(box);
    }
    const auto content = scene::make_picture_content(draws);
    const bool tinted = unit() < .7;
    const double finest = std::exp2(3 * unit() - 3), step = unit() < .7 ? 2 : 1.3 + 3 * unit();
    const auto at = [&](double s) {
      auto pic = std::make_shared<scene::PictureUse>();
      pic->soft = scene::make_soft_picture(content, {s, s}, schema::Interpolation::Encoded, tinted, false, !tinted).picture, pic->tinted = tinted;
      return pic;
    };
    scene::FormCaster c;
    c.lamp = unit() < .5 ? 0 : -1, c.shadow = tinted, c.picture = at(finest);
    if (!tinted) c.lamp = 0;
    double s = finest;
    for (int i = int(6 * unit()); i; --i) c.softer.push_back(at(s *= step));
    const auto n = way(1.2);
    const std::array<double, 3> o{middle[0] + about(.4 * wide), middle[1] + about(.4 * wide), 80 * unit()};
    const double turn = 6 * unit(), size = std::exp2(about(1)), ca = std::cos(turn) * size, sa = std::sin(turn) * size;
    std::array<double, 20> m{n[0], n[1], n[2], -dot(n, o), ca, sa, about(.3), 0, -sa, ca, about(.3), 0, 0, 0, 0, 1, .5 + .5 * unit(), size * std::exp2(about(2)), .1 * unit() * size, unit()};
    if (unit() < .4) for (size_t i = 0; i < 3; ++i) m[12 + i] = about(.6 / wide);  // as an eye sees it
    for (size_t r = 1; r < 4; ++r) m[4 * r + 3] = (r == 3) - (m[4 * r] * o[0] + m[4 * r + 1] * o[1] + m[4 * r + 2] * o[2]);
    c.stands = std::make_shared<const std::array<double, 20>>(m);
    by.push_back(std::move(c));
  }
  auto f = shaded(std::move(pieces), lamp, far, std::move(by));
  f.shadow_softness = unit() < .5 ? 0 : 3 * unit(), f.shadow_lift = unit() < .5 ? 0 : 2 * unit();
  if (unit() < .3) f.lights.push_back(f.lights[0]), f.lights[1].lamp[0] += .3, f.lights[1].which = 1;
  return f;
}
// Its picture in codes of 255, level or on a plane that leans, and how many pictures were drawn for it.
std::vector<std::array<double, 4>> shown(const FormUse& f, bool lean, double pitch, uint64_t* pictures = nullptr) {
  SoftStore store;
  std::vector<std::array<double, 4>> out;
  if (!lean) {
    Placed placed;
    const auto d = lit(f);
    const Paint p = paint_draw(d, {1, 0, 0, 1, 0, 0}, W, H, {}, store, placed);
    const Paints paints({}, placed.gradients, {}, nullptr, placed.pictures, placed.nets.placed, placed.forms, placed.edges);
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const C4 c = colour_at(p, paints, x, y);
        out.push_back({c[0] * (255 * 0x1p-24), c[1] * (255 * 0x1p-24), c[2] * (255 * 0x1p-24), c[3] * (255 * 0x1p-24)});
      }
    if (pictures) *pictures += placed.pictures.size();
    return out;
  }
  auto d = lit(f);
  d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-900, -900}, {900, -900}, {900, 900}, {-900, 900}}));
  scene::PictureContent content;
  content.draws = {d}, content.hash = scene::card_content_hash(content.draws, {});
  const double c = std::cos(pitch), s = std::sin(pitch), eye = 200;
  const PlaneMap::Row X{std::cos(.3), -std::sin(.3), 0}, Y{c * std::sin(.3), c * std::cos(.3), 0}, Z{-s * std::sin(.3), -s * std::cos(.3), -eye};
  PlaneMap map;
  for (size_t i = 0; i < 3; ++i) map.w[i] = -Z[i], map.x[i] = eye * X[i] - .5 * W * Z[i], map.y[i] = -eye * Y[i] - .5 * H * Z[i];
  map.keep = {{map.w[0], map.w[1], map.w[2] - 1}};
  const CpuResources none = [](const ir::Hash&) { return std::span<const uint8_t>{}; };
  const auto drawing = plane_drawing(content, map, {0, 0, W, H}, none);
  EXPECT_TRUE(drawing);
  const Cells got = draw_cells({drawing->content, {1, 0, 0, 1, 0, 0}, W, H, {true, false, 0}, {}, {}}, none, store);
  for (uint32_t y = 0; y < H; ++y)
    for (uint32_t x = 0; x < W; ++x) out.push_back({got.at(x, y, 0) / 257., got.at(x, y, 1) / 257., got.at(x, y, 2) / 257., got.at(x, y, 3) / 257.});
  return out;
}

TEST(Form, SheetsAreLookedUpWhereTheirShadowsFallAndNoPixelChanges) {
  std::mt19937 rng(20261228);
  uint64_t all = 0, read = 0;
  int shaded_ones = 0;
  for (int k = 0; k < 160; ++k) {
    const bool lean = k % 4 == 3;
    const double pitch = .2 + .3 * (k % 5);
    const FormUse f = sheets_before_a_plane(rng, lean);
    std::vector<std::array<double, 4>> plain, got;
    {
      const Plainly with({true, true});
      plain = shown(f, lean, pitch, &all);
    }
    {
      const Plainly with({false, true});
      got = shown(f, lean, pitch, &read);
    }
    size_t off = 0, at = 0;
    for (size_t i = 0; i < got.size(); ++i)
      if (got[i] != plain[i]) ++off, at = i;
    EXPECT_EQ(off, 0u) << "scene " << k << ", as at " << at % W << " " << at / W << ": " << got[at][0] << " for " << plain[at][0];
    const auto [lo, hi] = std::ranges::minmax(plain, {}, [](const auto& c) { return c[0]; });
    shaded_ones += hi[0] - lo[0] > 20;
  }
  EXPECT_GT(shaded_ones, 60);
  EXPECT_LT(read, .8 * double(all));
  std::cout << "pictures: " << read << " of " << all << ", " << shaded_ones << " scenes with a shadow in them\n";
}

TEST(Form, SofterPicturesFromSharperOnesAreTheSame) {
  std::mt19937 rng(28);
  double most = 0;
  for (int k = 0; k < 80; ++k) {
    const bool lean = k % 4 == 3;
    const double pitch = .2 + .3 * (k % 5);
    const FormUse f = sheets_before_a_plane(rng, lean);
    std::vector<std::array<double, 4>> plain;
    {
      const Plainly with({true, true});
      plain = shown(f, lean, pitch);
    }
    const Plainly with({true, false});
    const double off = apart(shown(f, lean, pitch), plain) / 255;
    EXPECT_LT(off, .5) << "scene " << k;  // where several draws share a cell those of today are off by as much themselves
    most = std::max(most, off);
  }
  std::cout << "at most " << most << " of 255\n";
}

TEST(Form, TheSheetAndItsLimbsDarkenOnceAndGlassHasItsOwnColour) {
  const FormPiece wall{.shape = Shape::Plane, .from = {0, 0, 1, 0}, .to = {}};
  const auto ball = capsule({80, 60, 30, 10}, {80, 60, 30, 10});
  auto f = shaded({wall}, {0, 0, 1}, true, {{scene::make_form(0, {ball})}, pane(30)});
  f.lights[0].shadowed = .5;
  EXPECT_NEAR(red(shoot(lit(f)), 80, 60), .5, .003);
  f.casters = {pane(30, false)};
  const auto glass = shoot(lit(f))[size_t(60 * W + 80)];
  for (size_t i = 0; i < 3; ++i) EXPECT_NEAR(glass[i], .6 - .2 * double(i), .004);
  f.lights[0].far = false, f.lights[0].lamp = {80, 60, 20};
  EXPECT_NEAR(red(shoot(lit(f)), 80, 60), 1, .003);  // beyond the lamp
  // The sheet still exists beyond its drawing's eye. There is no aperture there.
  auto c = pane(30);
  auto screen = *c.stands;
  screen[14] = -.1;
  c.stands = std::make_shared<const std::array<double, 20>>(screen);
  c.shadow = false, c.inverse = true;
  f.casters = {c}, f.lights[0].lamp[2] = 40;
  EXPECT_NEAR(red(shoot(lit(f)), 80, 60), .2, .003);
}

TEST(Form, AShadowFollowsTheGroundUnderAnOverheadLamp) {
  const FormPiece floor{.shape = Shape::Plane, .from = {0, 1, 0, -20}, .to = {80, 100, .005, 0}};
  const auto ball = capsule({125, 80, -200, 14}, {125, 80, -200, 14});
  auto f = shaded({floor}, {0, 1, 0}, true, {{scene::make_form(0, {ball})}});
  f.shadow_softness = 4;
  const auto shot = shoot(lit(f));
  double most = 0, dark = 0;
  for (int y = 0; y < 100; ++y)
    for (int x = 0; x < W; ++x) {
      const double s = 80 / (99.5 - y), d = std::hypot(s * (x - 79.5) - 45, 400 - 200 * s);
      const double takes = std::clamp(.5 + (14 - d) / 4, 0., 1.);
      most = std::max(most, std::fabs(red(shot, x, y) - (1 - takes))), dark += takes;
    }
  EXPECT_LT(most, .003);
  EXPECT_GT(dark, 10);
}

TEST(Form, SheetBetweenTheFloorAndTheLamp) {
  const FormPiece floor{.shape = Shape::Plane, .from = {0, 1, 0, -20}, .to = {80, 100, .005, 0}};
  for (const bool far : {true, false})
    for (const double side : {-1., 1.}) {
      const auto lamp = far ? std::array{.15, .6, side} : std::array{98., 124., side * 85};
      auto f = shaded({floor}, lamp, far, {pane(0)});
      f.lights[0].shadowed = .5;
      const auto shot = shoot(lit(f));
      double most = 0, dark = 0;
      for (int y = 2; y < 52; y += 2)
        for (int x = 8; x < W; x += 3) {
          const double scale = 80 / (100 - y - .5);
          const std::array<double, 3> p{80 + scale * (x + .5 - 80), 20, 200 * (1 - scale)};
          auto v = lamp;
          if (!far)
            for (size_t i = 0; i < 3; ++i) v[i] -= p[i];
          const double t = -p[2] / v[2];
          double takes = 0;
          if (t > 0 && (far || t < 1)) {
            const double u = p[0] + t * v[0], w = p[1] + t * v[1], blur = std::clamp(.04 * t * std::sqrt(dot(v, v)), 1., 8.);
            const auto at = [&](double s) {
              const auto cdf = [&](double x) { return .5 * std::erfc(-x / (s * std::sqrt(2.))); };
              return (cdf(105 - u) - cdf(55 - u)) * (cdf(120 - w) - cdf(-w));
            };
            const double a = std::exp2(std::floor(std::log2(blur)));
            takes = .4 * std::lerp(at(a), at(a * 2), blur / a - 1);
          }
          most = std::max(most, std::fabs(red(shot, x, y) - (1 - takes))), dark += takes;
        }
      EXPECT_LT(most, .014) << far << side;
      EXPECT_GT(dark, 2);
    }
}

TEST(Form, ItsShadowIsThatOfThePagesFormulas) {
  std::mt19937 rng(11);
  const auto unit = [&] { return std::uniform_real_distribution<double>(0, 1)(rng); };
  double most = 0, dark = 0;
  size_t count = 0;
  Resources r;
  const auto slant = r.image(1, 1, [](double, double, uint32_t of) { return of == 2 ? .5 : 1; });  // a stroke that leads as far along x as along y
  for (int k = 0; k < 60; ++k) {
    const Height ground{0, {capsule({80, 60, -100, 160}, {80, 60, -100, 160})}, {}};
    const bool far = k % 3 == 2;
    const std::array<double, 3> lamp = far ? std::array{unit() - .5, unit() - .5, .1 + unit()} : std::array{200 * unit() - 20, 160 * unit() - 20, 70 + 120 * unit()};
    std::vector<scene::FormCaster> by;
    for (int n = 1 + int(rng() % 3); n; --n) {
      std::vector<FormPiece> bodies;
      std::array<double, 4> last{30 * unit() - 15, 30 * unit() - 15, 10 * unit(), 2 + 8 * unit()};
      for (int m = 1 + int(rng() % 3); m; --m) {
        const std::array<double, 4> next{30 * unit() - 15, 30 * unit() - 15, 10 * unit(), 2 + 8 * unit()};
        bodies.push_back(capsule(last, rng() % 4 ? next : last, rng() % 2 ? 1 : .4 + unit())), last = next;
      }
      const double a = 6 * unit(), g = .6 + unit(), h = rng() % 2 ? g : .4 + unit();
      by.push_back({scene::make_form(0, bodies), {g * std::cos(a), g * std::sin(a), -h * std::sin(a), h * std::cos(a), 30 + 100 * unit(), 30 + 60 * unit()}, 60 + 15 * unit(), rng() % 2 ? 1 : .7});
    }
    auto f = shaded(ground.pieces, lamp, far, by);
    f.shadow_reach = k % 4 ? 20 + 60 * unit() : 0, f.shadow_softness = k % 5 ? 8 * unit() : 0, f.shadow_lift = k % 2 ? 4 * unit() : 0, f.shadow_spread = k % 3 == 1 ? .5 * unit() : 0;
    const Shade shade{f.shadow_reach, std::max(1., f.shadow_softness), f.shadow_spread};
    const double way = k % 3 ? 0 : 45, share = k % 2 ? 1 : .4, to = way * share;
    if (way > 0) f.strokes = slant, f.strokes_place = {double(W), 0, 0, double(H), 0, 0}, f.stroke_reach = way, f.stroke_share = share;
    const auto shot = shoot(lit(f), r.resources());
    for (int n = 0; n < 60; ++n) {
      const int x = int(rng() % W), y = int(rng() % H);
      const std::array<double, 3> p{x + .5 + to, y + .5 + to, ground(x + .5, y + .5) * (1 - share) + ground(x + .5 + way, y + .5 + way) * share + f.shadow_lift};
      double want = 1;
      for (const auto& c : by) want *= 1 - shade.by(c, p, lamp, far);
      want = 1 - want;
      most = std::max(most, std::fabs(red(shot, x, y) - (1 - want))), dark += want, ++count;
    }
  }
  EXPECT_LT(most, 2e-3);
  EXPECT_GT(dark / double(count), .03);
}

// A picture in the way: what it has at the one place where the line to the lamp goes through its plane, or what it leaves there; and
// of one that takes this lamp alone all of that.
TEST(Form, WhatIsFlatShadesByWhatItCovers) {
  std::mt19937 rng(23);
  const auto unit = [&] { return std::uniform_real_distribution<double>(0, 1)(rng); };
  const auto cdf = [](double x) { return .5 * std::erfc(-x / std::sqrt(2)); };
  const auto held = [](double x) { return std::clamp(x, 0., 1.); };
  double most = 0, dark = 0;
  size_t count = 0;
  Resources r;
  const auto slant = r.image(1, 1, [](double, double, uint32_t of) { return of == 2 ? .5 : 1; });
  for (int k = 0; k < 90; ++k) {
    const Height ground{0, {capsule({80, 60, -100, 160}, {80, 60, -100, 160})}, {}};
    const bool far = k % 3 == 2;
    const std::array<double, 3> lamp = far ? std::array{unit() - .5, unit() - .5, k % 4 ? .1 + unit() : -unit() * (k % 8 != 0)} : std::array{200 * unit() - 20, 160 * unit() - 20, 70 + 120 * unit()};
    struct Flat {
      std::array<double, 4> box;
      std::array<double, 2> sigma;
      std::array<double, 6> whole;  // to the form's space
      double rise, alpha;
      bool lies;
      double far;
      bool inverse, alone;
    };
    std::vector<Flat> flats;
    std::vector<scene::FormCaster> by;
    for (int n = 1 + int(rng() % 2); n; --n) {
      Flat q{{-14 - 10 * unit(), -8 - 8 * unit(), 10 + 10 * unit(), 6 + 10 * unit()}, {2 + 4 * unit(), 2 + 4 * unit()}, {}, 0, rng() % 2 ? 1 : .6, bool(rng() % 2), 0, rng() % 3 == 0, rng() % 3 == 0};
      q.far = q.inverse || rng() % 2 ? 0 : 5 + 30 * unit();
      q.rise = q.lies ? 3 + 16 * unit() : 62 + 14 * unit();
      const double a = 6 * unit(), g = .7 + unit();
      const scene::Affine2d own{.5, 0, .1, .5, 3, -2}, place{g * std::cos(a), g * std::sin(a), -g * std::sin(a), g * std::cos(a), 40 + 80 * unit(), 30 + 60 * unit()};
      q.whole = maps::after(place, own);
      for (double& v : q.box) v *= 2;
      for (double& v : q.sigma) v *= 2;
      scene::Draw2 box = bare();
      box.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{float(q.box[0]), float(q.box[1])}, {float(q.box[2]), float(q.box[1])}, {float(q.box[2]), float(q.box[3])}, {float(q.box[0]), float(q.box[3])}}));
      box.color = {0, 0, 0, 1};
      auto shown = std::make_shared<scene::PictureUse>();
      shown->soft = scene::make_soft_picture(scene::make_picture_content({box}), q.sigma, schema::Interpolation::Encoded, true).picture, shown->tinted = true, shown->place = own;
      by.push_back({nullptr, place, q.rise, q.alpha, shown, q.lies, q.far, q.inverse, q.alone ? 0 : -1}), flats.push_back(q);
    }
    auto f = shaded(ground.pieces, lamp, far, by);
    const double shadowed = f.lights[0].shadowed = std::ranges::all_of(flats, &Flat::alone) ? 0 : k % 2 ? 1 : .7;
    f.shadow_reach = k % 4 ? 20 + 60 * unit() : 0, f.shadow_softness = 1, f.shadow_lift = k % 2 ? 4 * unit() : 0;
    const double way = k % 5 ? 0 : 45, share = k % 2 ? 1 : .4, to = way * share;
    if (way > 0) f.strokes = slant, f.strokes_place = {double(W), 0, 0, double(H), 0, 0}, f.stroke_reach = way, f.stroke_share = share;
    const auto shot = shoot(lit(f), r.resources());
    for (int n = 0; n < 60; ++n) {
      const int x = int(rng() % W), y = int(rng() % H);
      const std::array<double, 3> p{x + .5 + to, y + .5 + to, ground(x + .5, y + .5) * (1 - share) + ground(x + .5 + way, y + .5 + way) * share + f.shadow_lift};
      std::array<double, 3> v = lamp;
      if (!far)
        for (size_t i = 0; i < 3; ++i) v[i] -= p[i];
      double left = 1, own = 1;
      for (const Flat& q : flats) {
        const double high = q.rise - (q.lies ? 0 : p[2]);
        const bool through = v[2] > 0 || q.far > 0;
        if (high <= 0 || (!through && !q.inverse)) continue;
        const double across = std::hypot(v[0], v[1]), t = 1 / std::hypot(std::max(v[2], 0.) / high, q.far > 0 ? across / q.far : 0), X = p[0] + t * v[0] - q.whole[4], Y = p[1] + t * v[1] - q.whole[5], det = q.whole[0] * q.whole[3] - q.whole[1] * q.whole[2];
        const std::array<double, 2> at{(q.whole[3] * X - q.whole[2] * Y) / det, (q.whole[0] * Y - q.whole[1] * X) / det};
        double seen = 1;
        for (size_t i = 0; i < 2; ++i) seen *= cdf((q.box[i + 2] - at[i]) / q.sigma[i]) - cdf((q.box[i] - at[i]) / q.sigma[i]);
        if (!through) seen = 0;
        const double free = far ? 1 : held(2 - 2 * t), ends = f.shadow_reach > 0 ? held((f.shadow_reach - t * across) / (.6 * f.shadow_reach)) : 1;
        const double takes = q.alpha * (q.inverse ? 1 - seen : seen) * free * (q.inverse || q.alone ? 1 : ends) * (q.alone ? 1 : held(high));  // the softness is one
        (q.alone ? own : left) *= 1 - takes;
      }
      const double want = (1 - shadowed * (1 - left)) * own;
      most = std::max(most, std::fabs(red(shot, x, y) - want)), dark += 1 - want, ++count;
    }
  }
  EXPECT_LT(most, 4e-3);
  EXPECT_GT(dark / double(count), .05);
}

// Glass in the way of one lamp: each colour of what comes through it is less by the glass's own, between what the place is without the
// lamp and with it; and a place that is higher than the glass is as if right under it.
TEST(Form, GlassColoursWhatComesThrough) {
  std::mt19937 rng(29);
  const auto unit = [&] { return std::uniform_real_distribution<double>(0, 1)(rng); };
  const auto cdf = [](double x) { return .5 * std::erfc(-x / std::sqrt(2)); };
  const auto held = [](double x) { return std::clamp(x, 0., 1.); };
  const auto light = [](double c) { return c <= .04045 ? c / 12.92 : std::pow((c + .055) / 1.055, 2.4); };
  const auto code = [](double v) { return v <= .0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - .055; };
  double most = 0, turned = 0;
  size_t higher = 0;
  for (int k = 0; k < 60; ++k) {
    const Height ground{0, {capsule({80, 60, -100, 160}, {80, 60, -100, 160})}, {}};
    const bool far = k % 3 == 2, linear = k % 2;
    const std::array<double, 3> lamp = far ? std::array{unit() - .5, unit() - .5, .3 + unit()} : std::array{200 * unit() - 20, 160 * unit() - 20, 90 + 100 * unit()};
    struct Pane {
      std::array<double, 4> box;
      std::array<float, 3> colour;
    };
    struct Glass {
      std::vector<Pane> panes;  // beside each other
      double sigma, x, y, rise, alpha;
      bool over_all;
    };
    std::vector<Glass> all;
    std::vector<scene::FormCaster> by;
    for (int n = 1 + k % 2; n; --n) {
      Glass g{{}, 1 + 3 * unit(), 40 + 80 * unit(), 30 + 60 * unit(), k % 4 ? 62 + 14 * unit() : 45 + 10 * unit(), k % 5 ? 1 : .6, k % 4 == 0 || k % 7 == 0};
      std::vector<scene::Draw2> content;
      double at = -40;
      for (int m = 0; m < 3; ++m) {
        const double wide = 15 + 15 * unit();
        const Pane pane{{at, -30, at + wide, 30}, {float(.1 + .9 * unit()), float(.1 + .9 * unit()), float(.1 + .9 * unit())}};
        at += wide + (m ? 6 : 0);
        scene::Draw2 box = bare();
        box.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{float(pane.box[0]), -30}, {float(pane.box[2]), -30}, {float(pane.box[2]), 30}, {float(pane.box[0]), 30}}));
        box.color = {pane.colour[0], pane.colour[1], pane.colour[2], 1};
        content.push_back(box), g.panes.push_back(pane);
      }
      auto shown = std::make_shared<scene::PictureUse>();
      shown->soft = scene::make_soft_picture(scene::make_picture_content(std::move(content)), {g.sigma, g.sigma}, linear ? schema::Interpolation::Linear : schema::Interpolation::Encoded, false, false, true).picture;
      by.push_back({nullptr, {1, 0, 0, 1, g.x, g.y}, g.rise, g.alpha, shown, false, 0, true, 0, g.over_all}), all.push_back(g);
    }
    auto f = shaded(ground.pieces, lamp, far, by);
    f.lights[0].shadowed = 0, f.base = {.2, .1, .3, 1}, f.lights[0].stops = list_of({1, .8, .9, 1}, {1, .8, .9, 1});
    const auto shot = shoot(lit(f));
    for (int n = 0; n < 80; ++n) {
      const int x = int(rng() % W), y = int(rng() % H);
      const std::array<double, 3> p{x + .5, y + .5, ground(x + .5, y + .5)};
      std::array<double, 3> v = lamp, comes{1, 1, 1};
      if (!far)
        for (size_t i = 0; i < 3; ++i) v[i] -= p[i];
      for (const Glass& g : all) {
        const double high = g.over_all ? std::max(g.rise - p[2], 0.) : g.rise - p[2];
        higher += g.rise < p[2];
        if (high < 0) continue;
        const double t = high / v[2], X = p[0] + t * v[0] - g.x, Y = p[1] + t * v[1] - g.y, free = far ? 1 : held(2 - 2 * t);
        std::array<double, 4> has{};
        for (const Pane& q : g.panes) {
          const double covers = (cdf((q.box[2] - X) / g.sigma) - cdf((q.box[0] - X) / g.sigma)) * (cdf((q.box[3] - Y) / g.sigma) - cdf((q.box[1] - Y) / g.sigma));
          for (size_t i = 0; i < 3; ++i) has[i] += covers * (linear ? light(q.colour[i]) : q.colour[i]);
          has[3] += covers;
        }
        for (size_t i = 0; i < 3; ++i) {
          const double own = has[3] > 1e-9 ? has[i] / has[3] : 0;
          comes[i] *= 1 - g.alpha * free + g.alpha * free * has[3] * (linear ? code(own) : own);
        }
      }
      const std::array<double, 3> without{.2, .1, .3}, with{1, .8, .9};
      for (size_t i = 0; i < 3; ++i) most = std::max(most, std::fabs(shot[size_t(y * W + x)][i] - (without[i] + comes[i] * (with[i] - without[i]))));
      turned = std::max(turned, std::fabs(comes[0] - comes[1]));
    }
  }
  EXPECT_LT(most, 6e-3);
  EXPECT_GT(turned, .4);
  EXPECT_GT(higher, 300u);
}

// Of two lamps at one place the one is shut out by blinds, and what stands before both takes of both what their shadow leaves it.
TEST(Form, WhatTakesOneLampLeavesTheOthers) {
  auto f = shaded({capsule({80, 60, -300, 310}, {80, 60, -300, 310})}, {80, 60, 90}, false, {});
  f.base = {0, 0, 0, 1}, f.lights.push_back(f.lights[0]);
  f.lights[0].stops = list_of({1, 0, 0, 1}, {1, 0, 0, 1}), f.lights[1].stops = list_of({0, 1, 0, 1}, {0, 1, 0, 1});
  f.lights[0].add = f.lights[1].add = true, f.lights[1].which = 1, f.lights[0].shadowed = .5, f.lights[1].shadowed = 0;
  const auto over = [](double x, bool inverse, int32_t lamp) {
    scene::Draw2 box = bare();
    box.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-20, -40}, {20, -40}, {20, 40}, {-20, 40}}));
    auto shown = std::make_shared<scene::PictureUse>();
    shown->soft = scene::make_soft_picture(scene::make_picture_content({box}), {1, 1}, schema::Interpolation::Encoded, true).picture, shown->tinted = true;
    return scene::FormCaster{nullptr, {1, 0, 0, 1, x, 60}, 40, 1, shown, false, 0, inverse, lamp};
  };
  f.casters = {over(50, false, -1), over(110, false, 0), over(80, true, 1)};
  f.shadow_reach = 4000;
  const auto shot = shoot(lit(f));
  const auto at = [&](int x, size_t channel) { return shot[size_t(60) * W + size_t(x)][channel]; };
  // The first lamp's: half behind what stands before both, none behind its own; the second's: through its window alone, and there whole.
  EXPECT_NEAR(at(40, 0), .5, .01);
  EXPECT_NEAR(at(120, 0), 0, .01);
  EXPECT_NEAR(at(80, 0), 1, .01);
  EXPECT_NEAR(at(40, 1), 0, .01);
  EXPECT_NEAR(at(120, 1), 0, .01);
  EXPECT_NEAR(at(80, 1), 1, .01);
}

TEST(Form, WhatHasNoSizeToCastWithLeavesTheLightAlone) {
  const auto dark = [](scene::FormCaster by, double reach = 40) {
    auto f = shaded({capsule({80, 60, -300, 310}, {80, 60, -300, 310})}, {150, 60, 60}, false, {std::move(by)});
    f.shadow_reach = reach;
    return 1 - red(shoot(lit(f)), 70, 60);
  };
  const auto of = [](double length) { return scene::make_form(0, {capsule({80, 60, 25, 9}, {80 + length, 60, 25, 9})}); };
  for (const double length : {0., 1e-9, 1e-7, 1e-6, 1e-5, 1e-4, 1e-2}) EXPECT_NEAR(dark({of(length), {1, 0, 0, 1, 0, 0}, 0, 1}), dark({of(0), {1, 0, 0, 1, 0, 0}, 0, 1}), 1e-2) << length;
  EXPECT_GT(dark({of(0), {1, 0, 0, 1, 0, 0}, 0, 1}), .5);
  EXPECT_LT(dark({of(5), {6e-17, 0, 0, 1, 80, 0}, 0, 1}), 1e-3);  // edge-on
  EXPECT_LT(dark({of(5), {1, 0, 0, 1, 0, 0}, 0, 1}, 1e-12), 1e-3);
}

// What moves, grows or fades by a little changes its shadow by a little: at joints, through the way to the lamp, from nothing.
TEST(Form, ItsShadowHasNoStep) {
  constexpr int kSteps = 240;
  constexpr double kNone = 0;
  const auto of = [](std::vector<FormPiece> bodies, double alpha = 1) { return scene::FormCaster{scene::make_form(0, std::move(bodies)), {1, 0, 0, 1, 0, 0}, 0, alpha}; };
  const std::array<double, 3> lamp{150, 60, 60};
  const auto leaf = [](double rise, double x, bool lies, float w = 15, bool inverse = false, int32_t lamp = -1) {
    scene::Draw2 box = bare();
    box.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-w, -w}, {w, -w}, {w, w}, {-w, w}}));
    auto shown = std::make_shared<scene::PictureUse>();
    shown->soft = scene::make_soft_picture(scene::make_picture_content({box}), {3, 3}, schema::Interpolation::Encoded, true).picture, shown->tinted = true;
    return scene::FormCaster{nullptr, {1, 0, 0, 1, x, 60}, rise, 1, shown, lies, lies ? 12. : 0., inverse, lamp};
  };
  const std::function<scene::FormCaster(double)> moves[] = {
      [&](double u) { const double a = 6.2832 * u; return of({capsule({80, 60, 30, 9}, {80 + 30 * std::cos(a), 60 + 30 * std::sin(a), 30, 9})}); },
      [&](double u) { const double a = 6.2832 * u; return of({capsule({80, 60, 30, 10}, {80 + 34 * std::cos(a), 60 + 34 * std::sin(a), 38, 3})}); },
      [&](double u) { const double a = 6.2832 * u; return of({capsule({80, 60, 30, 3}, {80 + 34 * std::cos(a), 60 + 34 * std::sin(a), 30, 10})}); },
      [&](double u) { const double a = 2.8 * u - 1.4; return of({capsule({60, 60, 25, 9}, {90, 60, 25, 8}), capsule({90, 60, 25, 8}, {90 + 25 * std::cos(a), 60 + 25 * std::sin(a), 25, 6})}); },
      [&](double u) { return of({capsule({80, 60, 30, 14 * u}, {100, 70, 30, kNone})}); },
      [&](double u) { return of({capsule({80, 60, 30, 14}, {100, 70, 30, 9})}, 1 - .999 * u); },
      [&](double u) { return of({capsule({80, 60, -20 + 70 * u, 12}, {100, 50, -20 + 70 * u, 12})}); },
      [&](double u) { return of({capsule({80, 60, 30, 12}, {80 + 90 * u, 60, 30 + 40 * u, 8})}); },  // an arm that reaches for the lamp, and past it
      [&](double u) { return leaf(-20 + 100 * u, 80, false); },  // from under the form up past the lamp
      [&](double u) { return leaf(20, 20 + 120 * u, true); },
      [&](double u) { return leaf(-20 + 100 * u, 80, false, 15, true); },
      [&](double u) { return leaf(40, 80, false, float(60 * (1 - u)), true); },  // a window that shuts
      [&](double u) { return leaf(40, 80, false, float(60 * (1 - u)), true, 0); },
  };
  for (size_t k = 0; k < std::size(moves); ++k) {
    std::vector<std::array<double, 4>> before;
    double most = 0, dark = 0;
    for (int i = 0; i <= kSteps; ++i) {
      auto f = shaded({capsule({80, 60, -300, 310}, {80, 60, -300, 310})}, lamp, false, {moves[k](double(i) / kSteps)});
      f.shadow_reach = 40, f.shadow_softness = 6, f.shadow_spread = k % 2 ? .1 : 0;
      auto shot = shoot(lit(f));
      for (int y = 10; y < H; y += 5)
        for (int x = 10; x < W; x += 5) {
          if (i) most = std::max(most, std::fabs(red(shot, x, y) - red(before, x, y)));
          dark = std::max(dark, 1 - red(shot, x, y));
        }
      before = std::move(shot);
    }
    EXPECT_LT(most, .2) << k;
    EXPECT_GT(dark, .6) << k;
  }
}

TEST(Form, StrokesReadTheNormalAtTheirMiddle) {
  Resources r;
  // One stroke: every place's way goes to x = 60, up to 40 of the drawing's units, along x alone.
  const auto ways = r.image(W, H, [](double x, double, uint32_t k) { return k == 0 ? (128 + 127 * std::clamp((60 - x) / 40, -1., 1.)) / 255 : k == 1 ? 128. / 255 : k == 2 ? .5 : 1; });
  Height want{0, {capsule({70, 60, 0, 50}, {70, 60, 0, 50})}, {}};
  FormUse f;
  f.form = scene::make_form(0, want.pieces), f.lights = {shows_q({.7, .3, .5}, true)};
  f.strokes = ways, f.strokes_place = {double(W), 0, 0, -double(H), 0, double(H)}, f.stroke_reach = 40, f.stroke_share = .55;
  f.strokes_place = {1, 0, 0, -1, 0, double(H)};
  const auto shot = shoot(lit(f), r.resources());
  for (const auto& [x, y] : {std::pair{60, 60}, {80, 40}, {45, 70}, {90, 75}}) {
    const auto own = want.normal(x + .5, y + .5), middle = want.normal(60, y + .5);
    std::array<double, 3> n;
    for (size_t k = 0; k < 3; ++k) n[k] = .45 * own[k] + .55 * middle[k];
    EXPECT_NEAR(red(shot, x, y), .5 + .5 * dot(n, {.7, .3, .5}), .008) << x << ' ' << y;
  }
}

// Marks of a brush, 12 by 6 pixels each and turned a little: a way to its middle, and a number of its own.
struct Marks {
  static constexpr int kFine = 4;  // pixels of the picture in one of the output's
  static constexpr double kReach = 8, kC = .96, kS = .28;
  static double hairs(int i, int j) { return .5 + .35 * std::sin(12.9898 * i + 78.233 * j); }
  static std::array<double, 3> at(double x, double y) {  // how far its middle is, and that number less a half
    const double u = kC * x + kS * y, v = kC * y - kS * x;
    const int i = int(std::floor(u / 12)), j = int(std::floor(v / 6));
    const double a = 12 * i + 6 - u, b = 6 * j + 3 - v;
    return {kC * a - kS * b, kS * a + kC * b, hairs(i, j) - .5};
  }
  static bool inside(double x, double y, double by) {
    double u = kC * x + kS * y, v = kC * y - kS * x;
    u -= 12 * std::floor(u / 12), v -= 6 * std::floor(v / 6);
    return u > by && u < 12 - by && v > by && v < 6 - by;
  }
  static void put(FormUse& f, Resources& r, double size, std::array<double, 2> fine = {kFine, kFine}) {
    const std::array<uint32_t, 2> side{uint32_t(std::lround(W * fine[0])), uint32_t(std::lround(H * fine[1]))};
    const double u = double(W) / side[0], v = double(H) / side[1];
    f.strokes = r.image(side[0], side[1], [&](double x, double y, uint32_t k) {
      const auto m = at(x * u, y * v);
      return k < 2 ? (128 + 127 * m[k] / kReach) / 255 : k == 2 ? m[2] + .5 : 1;
    });
    f.strokes_place = {size * u, 0, 0, size * v, 0, 0}, f.stroke_reach = kReach * size;
  }
};

// Each stroke by the light and the shadow at its own middle, in the page's formulas.
TEST(Form, TornBordersRunAlongStrokes) {
  Resources r;
  const Height want{0, {capsule({70, 60, 0, 50}, {90, 62, 0, 46})}, {}};
  const std::array<double, 3> lamp{150, 20, 90};
  const scene::FormCaster by{scene::make_form(0, {capsule({95, 45, 62, 8}, {120, 60, 66, 10})}), {1, 0, 0, 1, 0, 0}, 0, .8};
  for (const bool cast : {false, true})
    for (const double torn : {.4, 1.}) {
      FormUse f;
      f.form = scene::make_form(0, want.pieces);
      scene::FormLight l;
      l.stops = list_of({1, 1, 1, 1}, {0, 0, 0, 1}), l.lamp = lamp, l.at = cast ? -40 : .6, l.softness = .3, l.grain = .9;
      f.lights = {l}, f.base = {0, 0, 0, 1};
      if (cast) f.casters = {by}, f.lights[0].shadowed = 1, f.shadow_softness = 9, f.shadow_lift = .5;
      Marks::put(f, r, 1), f.stroke_share = .5, f.torn = torn;
      const auto shot = shoot(lit(f), r.resources());
      const double w = 1 - .9 * torn, share = .5 + .5 * torn;
      const Shade shade{0, 9, 0};
      double most = 0, low = 1, high = 0;
      for (int y = 20; y < 100; ++y)
        for (int x = 30; x < 125; ++x) {
          const double X = x + .5, Y = y + .5;
          if (!Marks::inside(X, Y, 1.4)) continue;
          const auto m = Marks::at(X, Y);
          const double grain = std::round(255 * (m[2] + .5)) / 255 - .5;
          double is;
          if (cast) {
            const std::array<double, 3> p{X + share * m[0], Y + share * m[1], want(X, Y) + share * (want(X + m[0], Y + m[1]) - want(X, Y)) + .5};
            const double v = std::min(shade.by(by, p, lamp, false) / .8, 1.) - .5;
            is = 1 - .8 * std::clamp((v + torn * .9 * grain * (1 - 4 * v * v)) / w + .5, 0., 1.);
          } else {
            const auto own = want.normal(X, Y), middle = want.normal(X + m[0], Y + m[1]);
            std::array<double, 3> n, to{lamp[0] - X, lamp[1] - Y, lamp[2] - want(X, Y)};
            for (size_t k = 0; k < 3; ++k) n[k] = (1 - share) * own[k] + share * middle[k];
            const double t = (.6 - dot(n, to) / std::sqrt(dot(to, to))) / .3;
            is = std::clamp(.5 - (t + .9 * grain * std::max(1 - 4 * t * t, 0.)) / w, 0., 1.);
          }
          most = std::max(most, std::fabs(red(shot, x, y) - is)), low = std::min(low, is), high = std::max(high, is);
        }
      EXPECT_LT(most, torn < 1 ? .06 : .22) << cast << ' ' << torn;  // the edge is a tenth as wide, and averaged over what the form turns in a pixel
      EXPECT_LT(low, .25);
      EXPECT_GT(high, .9);
    }
}

using Shot = decltype(shoot(bare()));

// How far each of the pictures of `f` is from the mean of one drawn four times as large, where that is no single stroke: as a share of what it
// would be with one or the other in a pixel.
std::vector<double> off_by(const FormUse& f, Resources& r, double size, const std::vector<Shot>& shots) {
  std::vector<double> off(shots.size());
  double spread = 0;
  size_t count = 0;
  for (int j = 0; j < 4; ++j)
    for (int i = 0; i < 4; ++i) {
      auto g = f;
      Marks::put(g, r, 4 * size);
      g.place = {4, 0, 0, 4, -double(W) * i, -double(H) * j}, g.strokes_place[4] = -double(W) * i, g.strokes_place[5] = -double(H) * j;
      const auto part = shoot(lit(g), r.resources());
      for (int y = 0; y < H / 4; ++y)
        for (int x = 0; x < W / 4; ++x) {
          const int X = i * W / 4 + x, Y = j * H / 4 + y;
          if (std::hypot(X - 80, Y - 60) > 42) continue;
          double mean = 0;
          for (int b = 0; b < 4; ++b)
            for (int a = 0; a < 4; ++a) mean += red(part, 4 * x + a, 4 * y + b) / 16;
          if (mean < .03 || mean > .97) continue;
          for (size_t k = 0; k < shots.size(); ++k) off[k] += std::pow(red(shots[k], X, Y) - mean, 2);
          spread += std::pow(std::round(mean) - mean, 2), ++count;
        }
    }
  EXPECT_GT(count, 150u);
  for (double& v : off) v = std::sqrt(v / spread);
  return off;
}

// Where strokes meet, a pixel shows how much of it each takes: a picture is the mean of one drawn four times as large. Those
// of strokes with numbers, of ones that only their middles tell apart, under a far lamp, of ones smaller than a pixel, and of ones on both sides of a
// crease, whose mean lies in it.
TEST(Form, TornBordersHaveNoStairs) {
  Resources r;
  for (const int kind : {0, 1, 2, 3, 4}) {
    const double size = kind == 2 ? 1 / 16. : 1;
    FormUse f;
    f.form = scene::make_form(0, {capsule({70, 60, 0, 50}, {90, 62, 0, 46})}), f.base = {0, 0, 0, 1};
    if (kind == 3) {
      f = shaded({capsule({80, 60, -300, 310}, {80, 60, -300, 310})}, {.3, .1, 1}, true, {{scene::make_form(0, {capsule({60, 50, 35, 14}, {100, 66, 35, 18})}), {1, 0, 0, 1, 0, 0}, 0, 1}});
      f.shadow_softness = 12;
    } else {
      scene::FormLight l;
      l.stops = list_of({1, 1, 1, 1}, {0, 0, 0, 1}), l.at = .6, l.softness = .3, l.grain = kind == 1 ? 0 : .9;
      l.lamp = {150, 20, 90};
      if (kind == 1) l.far = true, l.lamp = {.6, -.3, .74};
      f.lights = {l};
      if (kind == 4) f.form = scene::make_form(0, {capsule({62, 20, 0, 22}, {62, 100, 0, 22}), capsule({98, 20, 0, 22}, {98, 100, 0, 22})}), f.lights[0].grain = 0, f.lights[0].at = .5, f.lights[0].lamp = {80, 60, 120};
    }
    f.stroke_share = .5, f.torn = 1, Marks::put(f, r, size);
    f.strokes_u = f.strokes_v = schema::Spread::Repeat;
    const auto far = off_by(f, r, size, {shoot(lit(f), r.resources())})[0];
    // Drawn with one or the other it would be 1.
    EXPECT_LT(far, .5) << kind;
  }
}

// The same whatever the picture measures: one that isn't as many pixels to the output's along both axes is read several times a pixel.
TEST(Form, TornBordersStayWhereTheyAreInPicturesOfAnySize) {
  Resources r;
  FormUse f;
  scene::FormLight l;
  l.stops = list_of({1, 1, 1, 1}, {0, 0, 0, 1}), l.at = .6, l.softness = .3, l.grain = .9, l.lamp = {150, 20, 90};
  f.form = scene::make_form(0, {capsule({70, 60, 0, 50}, {90, 62, 0, 46})}), f.base = {0, 0, 0, 1}, f.lights = {l}, f.stroke_share = .5, f.torn = 1;
  f.strokes_u = f.strokes_v = schema::Spread::Repeat;
  const std::vector<std::array<double, 2>> fine{{2, 2}, {2.1, 2}, {2, 2.2}, {3.2, 3}, {3.8, 4}, {5, 4.6}, {2, 3.5}};
  std::vector<Shot> shots;
  for (const auto& by : fine) Marks::put(f, r, 1, by), shots.push_back(shoot(lit(f), r.resources()));
  const auto far = off_by(f, r, 1, shots);
  for (size_t k = 0; k < fine.size(); ++k) EXPECT_LT(far[k], .55) << fine[k][0] << " by " << fine[k][1];
}

// Between two strokes on one side of a border a pixel that is nearly all of one is as dark as they are, and no dot of a line along them.
TEST(Form, NoPixelStandsOutBetweenStrokesOfOneSide) {
  Resources r;
  FormUse f;  // nearly level, its border so narrow that no stroke is half over it
  scene::FormLight l;
  l.stops = list_of({1, 1, 1, 1}, {0, 0, 0, 1}), l.at = .74, l.softness = .05, l.far = true, l.lamp = {.6, -.3, .74};
  f.form = scene::make_form(0, {capsule({80, 60, -300, 310}, {80, 60, -300, 310})}), f.base = {0, 0, 0, 1}, f.lights = {l}, f.stroke_share = .5, f.torn = 1;
  f.strokes_u = f.strokes_v = schema::Spread::Repeat;
  int out = 0;
  for (const std::array<double, 2>& fine : {std::array{2., 2.}, {1.3, 1.3}, {2.6, 2.7}}) {
    Marks::put(f, r, 1, fine);
    const auto shot = shoot(lit(f), r.resources());
    for (int y = 1; y < H - 1; ++y)
      for (int x = 1; x < W - 1; ++x) {
        double least = 1, most = 0;
        for (int j = -1; j <= 1; ++j)
          for (int i = -1; i <= 1; ++i)
            if (i || j) least = std::min(least, red(shot, x + i, y + j)), most = std::max(most, red(shot, x + i, y + j));
        out += most - least < .001 && std::fabs(red(shot, x, y) - least) > .02;
      }
  }
  EXPECT_EQ(out, 0);
}

// Soft borders are read so too: between two strokes on both sides of a crease the mean of their ways leads into it, and drew a line of its light.
TEST(Form, SoftBordersHaveNoLinesBetweenStrokes) {
  Resources r;
  FormUse f;
  scene::FormLight l;
  l.stops = list_of({1, 1, 1, 1}, {0, 0, 0, 1}), l.at = .5, l.softness = .3, l.lamp = {80, 60, 120};
  f.form = scene::make_form(0, {capsule({62, 20, 0, 22}, {62, 100, 0, 22}), capsule({98, 20, 0, 22}, {98, 100, 0, 22})});
  f.base = {0, 0, 0, 1}, f.lights = {l}, f.stroke_share = .9, Marks::put(f, r, 1), f.strokes_u = f.strokes_v = schema::Spread::Repeat;
  EXPECT_LT(off_by(f, r, 1, {shoot(lit(f), r.resources())})[0], .3);
}

// As a shadow goes over the strokes, each darkens once and brightens once.
TEST(Form, AStrokeFlipsOnce) {
  Resources r;
  auto f = shaded({capsule({80, 60, -300, 310}, {80, 60, -300, 310})}, {.3, .1, 1}, true, {});
  f.shadow_softness = 10, Marks::put(f, r, 1), f.stroke_share = .5, f.torn = .9, f.lights[0].grain = 1;
  std::vector<int> turns(size_t(W) * H);
  std::vector<int> dark(size_t(W) * H);
  for (int k = 0; k <= 160; ++k) {
    f.casters = {{scene::make_form(0, {capsule({double(k) - 10, 60, 35, 14}, {double(k) - 10, 60, 35, 14})}), {1, 0, 0, 1, 0, 0}, 0, 1}};
    const auto shot = shoot(lit(f), r.resources());
    for (size_t i = 0; i < turns.size(); ++i) {
      const int now = shot[i][0] < .3 ? 1 : shot[i][0] > .7 ? 0 : dark[i];
      turns[i] += now != dark[i], dark[i] = now;
    }
  }
  EXPECT_LE(*std::max_element(turns.begin(), turns.end()), 2);
  EXPECT_GT(std::count(turns.begin(), turns.end(), 2), 400);
}

// The same where the drawing at rest is of another size than what it is posed to: the reach is a length at rest.
TEST(Form, StrokesReachAsFarOnANetOfAnotherSize) {
  Resources r;
  const auto ways = r.image(W, H, [](double x, double, uint32_t k) { return k == 0 ? (128 + 127 * std::clamp((60 - x) / 40, -1., 1.)) / 255 : k == 1 ? 128. / 255 : k == 2 ? .5 : 1; });
  const Height want{0, {capsule({70, 60, 0, 50}, {70, 60, 0, 50})}, {}};
  for (const double size : {4., .02}) {  // how many pixels a unit at rest is
    FormUse f;
    f.form = scene::make_form(0, want.pieces), f.lights = {shows_q({.7, .3, .5}, true)};
    f.strokes = ways, f.strokes_place = {1 / size, 0, 0, -1 / size, -80 / size, 60 / size}, f.stroke_reach = 40 / size, f.stroke_share = .55;
    auto d = lit(f);
    d.rest = grid(4, 90 / size, [&](const Point& q) { return Point{q[0] * size + 80, q[1] * size + 60}; });
    const auto shot = shoot(d, r.resources());
    for (const auto& [x, y] : {std::pair{60, 60}, {80, 40}, {45, 70}, {90, 75}}) {
      const auto own = want.normal(x + .5, y + .5), middle = want.normal(60, y + .5);
      std::array<double, 3> n;
      for (size_t k = 0; k < 3; ++k) n[k] = .45 * own[k] + .55 * middle[k];
      EXPECT_NEAR(red(shot, x, y), .5 + .5 * dot(n, {.7, .3, .5}), .008) << size << ": " << x << ' ' << y;
    }
  }
}

// A limb that points at the viewer is the ball of its nearer mark, whichever of the two is named first.
TEST(Form, ACapsuleSeenFromItsEndIsItsNearerMark) {
  FormUse f;
  f.lights = {shows_q({.6, .2, .6}, true)};
  const std::array<double, 4> elbow{80, 60, 0, 30}, hand{80, 60, 50, 20}, beside{30, 60, 30, 24};
  const auto shown = [&](std::vector<FormPiece> pieces) {
    f.form = scene::make_form(0, std::move(pieces));
    return shoot(lit(f));
  };
  const auto want = shown({capsule(hand, hand), capsule(beside, beside)});
  EXPECT_EQ(shown({capsule(elbow, hand), capsule(beside, beside)}), want);
  EXPECT_EQ(shown({capsule(hand, elbow), capsule(beside, beside)}), want);
}

TEST(Form, StrokesAreNumbersSoTheirImageHasNoHoles) {
  Resources r;
  FormUse f;
  f.form = scene::make_form(0, {capsule({70, 60, 0, 50}, {70, 60, 0, 50})}), f.lights = {shows_q({0, 0, 1}, true)};
  f.strokes = r.image(8, 8, [](double x, double, uint32_t k) { return k == 3 && x < 4 ? 0. : .5; }), f.stroke_reach = 10, f.stroke_share = .5;
  EXPECT_THROW(shoot(lit(f), r.resources()), std::invalid_argument);
}

TEST(Form, OneThatCannotBeReadPaintsNothing) {
  FormUse f;
  f.base = {1, 0, 0, 1}, f.lights = {shows_q({0, 0, 1}, true)};
  f.form = scene::make_form(2, {capsule({80, 60, 0, 30}, {80, 60, 0, 30})});
  auto flat = f, wide = f;
  flat.place = {1e-16, 0, 0, 1, 0, 0};
  wide.form = scene::make_form(2, {capsule({80, 60, 1e20, 30}, {80, 60, 0, 30})});
  auto thin = flat;  // which a melt too narrow to see doesn't hide
  thin.form = scene::make_form(1e-12, f.form->pieces);
  for (const auto& one : {flat, wide, thin})
    for (const auto& c : shoot(lit(one))) EXPECT_EQ(c, (std::array<double, 4>{}));
  // Without pieces it is level, and without lights its base.
  auto bare_ = f, dark = f;
  bare_.form = scene::make_form(2, {}), dark.lights = {};
  EXPECT_NEAR(shoot(lit(bare_))[500][0], 1, .003);
  EXPECT_NEAR(shoot(lit(dark))[500][0], 1, .003);
}

}  // namespace
}  // namespace palladion::render::coverage2d
