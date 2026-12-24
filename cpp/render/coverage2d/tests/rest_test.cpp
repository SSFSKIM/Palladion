// Paints that lie on a drawing at rest, and light between sets of distances, against what they mean.
#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

#include "palladion/render/coverage2d/image.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/scene/pictures.h"
#include "palladion/scene/rest.h"

namespace palladion::render::coverage2d {
namespace {
using scene::Affine2d;
using Point = std::array<double, 2>;

constexpr int W = 160, H = 120;

struct Resources {
  std::vector<std::vector<uint8_t>> all;
  static ir::Hash name(size_t n) {
    ir::Hash h{};
    h.bytes[0] = uint8_t(n), h.bytes[1] = 1;
    return h;
  }
  ir::Hash put(flatbuffers::FlatBufferBuilder& b) {
    all.emplace_back(b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize());
    return name(all.size() - 1);
  }
  // `at(x, y, channel)`, 0 to 1, x and y in cells at their middles, rows from the top.
  ir::Hash numbers(uint32_t w, uint32_t h, uint32_t channels, auto&& at) {
    std::vector<uint16_t> v;
    for (uint32_t y = 0; y < h; ++y)
      for (uint32_t x = 0; x < w; ++x)
        for (uint32_t k = 0; k < channels; ++k) v.push_back(uint16_t(std::lround(std::clamp(double(at(x + .5, y + .5, k)), 0., 1.) * 65535)));
    flatbuffers::FlatBufferBuilder b;
    b.Finish(schema::CreateImageData(b, w, h, 0, b.CreateVector(v), uint8_t(channels)));
    return put(b);
  }
  ir::Hash image(uint32_t w, uint32_t h, auto&& at) {
    std::vector<uint8_t> v;
    for (uint32_t y = 0; y < h; ++y)
      for (uint32_t x = 0; x < w; ++x)
        for (uint32_t k = 0; k < 4; ++k) v.push_back(uint8_t(std::lround(std::clamp(double(at(x + .5, y + .5, k)), 0., 1.) * 255)));
    flatbuffers::FlatBufferBuilder b;
    b.Finish(schema::CreateImageData(b, w, h, b.CreateVector(v)));
    return put(b);
  }
  CpuResources resources() const {
    return [this](const ir::Hash& h) { return std::span<const uint8_t>(all.at(h.bytes[0])); };
  }
};

scene::Draw2 bare() {
  scene::Draw2 d;
  d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{0, 0}, {float(W), 0}, {float(W), float(H)}, {0, float(H)}}));
  d.transform = {1, 0, 0, 1, 0, 0};
  d.color = {0, 0, 0, 1}, d.opacity = 1;
  return d;
}
// The colours of a frame whose units are pixels, y down.
std::vector<std::array<double, 4>> shoot(const scene::Draw2& d, const CpuResources& resources = {}) {
  Placed placed;
  SoftStore store;
  const Paint p = paint_draw(d, {1, 0, 0, 1, 0, 0}, W, H, resources, store, placed);
  const Paints paints({}, placed.gradients, {}, nullptr, placed.pictures, placed.nets.placed);
  std::vector<std::array<double, 4>> out;
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      const C4 c = colour_at(p, paints, x, y);
      out.push_back({c[0] * 0x1p-24, c[1] * 0x1p-24, c[2] * 0x1p-24, c[3] * 0x1p-24});
    }
  return out;
}
double apart(const auto& a, const auto& b) {  // in codes of 255
  double most = 0;
  for (size_t i = 0; i < a.size(); ++i)
    for (size_t k = 0; k < 4; ++k) most = std::max(most, std::fabs(a[i][k] - b[i][k]) * 255);
  return most;
}
Affine2d of(const Affine2d& m, const Affine2d& n) {  // m of n
  return {m[0] * n[0] + m[2] * n[1], m[1] * n[0] + m[3] * n[1], m[0] * n[2] + m[2] * n[3], m[1] * n[2] + m[3] * n[3],
          m[0] * n[4] + m[2] * n[5] + m[4], m[1] * n[4] + m[3] * n[5] + m[5]};
}
Affine2d turned(double degrees, double sx, double sy, double e, double f) {
  const double t = degrees * std::numbers::pi / 180, c = std::cos(t), s = std::sin(t);
  return {c * sx, s * sx, -s * sy, c * sy, e, f};
}
Point at(const Affine2d& m, const Point& p) { return {m[0] * p[0] + m[2] * p[1] + m[4], m[1] * p[0] + m[3] * p[1] + m[5]}; }

// n x n squares over (-size, -size) to (size, size) at rest, their corners now at `to`.
std::shared_ptr<const scene::Rest> grid(uint32_t n, double size, auto&& to) {
  std::vector<scene::Vec2> rest, now;
  std::vector<uint32_t> triangles;
  for (uint32_t j = 0; j <= n; ++j)
    for (uint32_t i = 0; i <= n; ++i) {
      const Point r{size * (2. * i / n - 1), size * (2. * j / n - 1)}, p = to(r);
      rest.push_back({float(r[0]), float(r[1])}), now.push_back({float(p[0]), float(p[1])});
      const uint32_t a = j * (n + 1) + i;
      if (i < n && j < n)
        for (const uint32_t t : {a, a + 1, a + n + 1, a + 1, a + n + 2, a + n + 1}) triangles.push_back(t);
    }
  return scene::make_rest(scene::make_rest_net(std::move(rest), std::move(triangles)), std::move(now));
}

std::shared_ptr<const scene::StopList> white_to_black() {
  return scene::make_stop_list({{0, {1, 1, 1, 1}}, {1, {0, 0, 0, 1}}}, schema::Interpolation::Encoded, false);
}
// The distance from the line through `middle` with the slope `to`, lengths being the frame's, over W x H.
scene::FieldSet line(Resources& r, const Point& middle, const Point& to, double weight, double softness = -1) {
  constexpr uint32_t w = 40, h = 30;
  scene::FieldSet s;
  s.weight = weight, s.low = -400, s.high = 400;
  s.picture = r.numbers(w, h, 2, [&](double x, double y, uint32_t k) {
    return k ? 1. : (to[0] * (x * W / w - middle[0]) + to[1] * (y * H / h - middle[1]) + 400) / 800;
  });
  if (softness >= 0) s.softness = 1, s.softness_high = softness;
  return s;
}
scene::Draw2 lit(scene::FieldUse f) {  // its first row at the frame's top
  auto d = bare();
  if (!f.stops) f.stops = white_to_black();
  f.width = W, f.height = H, f.place = {1, 0, 0, -1, 0, double(H)};
  d.paint = scene::PaintKind::Field, d.field = scene::make_field(std::move(f));
  return d;
}
double red(const auto& shot, int x, int y) { return shot[size_t(y * W + x)][0]; }

TEST(Rest, AnUnbentNetShowsWhatThePaintShowsWithoutOne) {
  Resources r;
  SoftStore store;
  const auto picture = r.image(64, 48, [](double x, double y, uint32_t k) { return k == 3 ? 1 : .5 + .4 * std::sin(x * (.2 + .1 * k) + y * .3); });
  const auto hills = r.numbers(30, 30, 2, [](double x, double y, uint32_t k) { return k ? .3 : std::hypot(x - 14, y - 17) / 25; });
  const auto stops = scene::make_stop_list({{0, {.9f, .2f, .1f, 1}}, {.4f, {.1f, .8f, .2f, .5f}}, {.4f, {.1f, .1f, .9f, 1}}, {1, {1, 1, 0, 1}}}, schema::Interpolation::OkLab, false);
  std::vector<std::pair<const char*, scene::Draw2>> all;
  const auto with = [&](const char* name, auto&& set) { set(all.emplace_back(name, bare()).second); };
  for (const auto kind : {scene::PaintKind::Linear, scene::PaintKind::Radial})
    with(kind == scene::PaintKind::Linear ? "linear" : "radial", [&](scene::Draw2& d) {
      scene::Gradient g;
      g.stops = stops, g.spread = schema::Spread::Reflect, g.from = {-20, 4}, g.to = {25, -8}, g.to_radius = kind == scene::PaintKind::Radial ? 60 : 0;  // no cone, whose edge is found along the pixel's own axes
      d.paint = kind, d.gradient = std::make_shared<scene::Gradient>(g);
    });
  with("image", [&](scene::Draw2& d) {
    scene::PictureUse u;
    u.image = picture, u.place = {1.1, 0, 0, 1.1, -30, -25};
    d.paint = scene::PaintKind::Picture, d.picture = std::make_shared<scene::PictureUse>(u);
  });
  with("blurred", [&](scene::Draw2& d) {
    auto content = bare();
    content.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-15, -10}, {20, -10}, {20, 12}, {-15, 12}}));
    content.color = {.8f, .4f, .1f, 1};
    scene::paint_with(d, scene::make_soft_picture(scene::make_picture_content({content}), {6, 6}, schema::Interpolation::Encoded, false), {1, 0, 0, 1, 0, 0}, {}, 1, false);
    d.geometry = bare().geometry;
  });
  for (const double softness : {0., 6.})
    with(softness > 0 ? "a soft field" : "a hard field", [&](scene::Draw2& d) {
      scene::FieldUse f;
      f.stops = stops, f.width = f.height = 80, f.place = {1, 0, 0, 1, -40, -40}, f.softness = softness;
      scene::FieldSet s;
      s.picture = hills, s.weight = 1, s.low = -20, s.high = 45;
      f.sets = {s};
      d.paint = scene::PaintKind::Field, d.field = scene::make_field(std::move(f));
    });
  for (const Affine2d& m : {turned(0, 1.3, 1.3, 80, 60), turned(37, 2, 1.1, 75, 66), of(turned(-70, 1.6, 1.2, 80, 60), {1, 0, .5, 1, 0, 0}), turned(15, -1.5, 1.5, 80, 60)})
    for (const auto& [name, d] : all) {
      auto laid = d, placed = d;
      laid.rest = grid(6, 100, [&](const Point& p) { return at(m, p); });
      if (d.gradient) {
        auto g = *d.gradient;
        g.place = of(m, g.place), placed.gradient = std::make_shared<scene::Gradient>(g);
      } else if (d.picture) {
        auto u = *d.picture;
        u.place = of(m, u.place), placed.picture = std::make_shared<scene::PictureUse>(u);
      } else {
        auto f = *d.field;
        f.place = of(m, f.place), placed.field = scene::make_field(std::move(f));
      }
      const auto a = shoot(laid, r.resources()), b = shoot(placed, r.resources());
      EXPECT_LE(apart(a, b), 1.01) << name << " under " << m[0] << ' ' << m[1] << ' ' << m[2] << ' ' << m[3];
      double least = 1, most = 0;  // and it shows something
      for (const auto& c : a) least = std::min(least, c[1]), most = std::max(most, c[1]);
      EXPECT_GT(most - least, .2) << name;
    }
}

TEST(Rest, APlaceIsThatOfTheLastTriangleThatHoldsIt) {
  // Bent round, and over itself.
  const auto to = [](const Point& p) {
    const double a = p[1] * .05;
    return Point{80 + (p[0] + 20) * std::cos(a), 60 + (p[0] + 20) * std::sin(a) + .2 * p[1]};
  };
  for (const uint32_t n : {5u, 40u}) {
    const auto rest = grid(n, 60, to);
    Nets nets;
    const uint32_t k = nets.add(*rest, {1, 0, 0, 1, 0, 0}, W, H);
    ASSERT_EQ(k, 1u);
    EXPECT_EQ(nets.add(*rest, {1, 0, 0, 1, 0, 0}, W, H), 1u);
    const PlacedNet& net = nets.placed[0];
    EXPECT_EQ(net.words[NET_SHIFT], n == 5 ? 4u : 3u);
    int inside = 0;
    double far = 0;
    const auto& ts = rest->net->triangles;
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        std::optional<Point> want;
        bool close = false;  // to a side, where roundings choose
        for (size_t i = 0; i < ts.size(); i += 3) {
          std::array<Point, 3> p, q;
          for (size_t c = 0; c < 3; ++c)
            p[c] = {double(rest->corners[ts[i + c]][0]), double(rest->corners[ts[i + c]][1])}, q[c] = {double(rest->net->places[ts[i + c]][0]), double(rest->net->places[ts[i + c]][1])};
          const auto cross = [](const Point& a, const Point& b, const Point& c) { return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]); };
          const Point here{x + .5, y + .5};
          const double all = cross(p[0], p[1], p[2]), b = cross(p[0], here, p[2]) / all, c = cross(p[0], p[1], here) / all, least = std::min({1 - b - c, b, c});
          if (std::fabs(least) < .001) close = true;
          if (least >= 0) want = Point{(1 - b - c) * q[0][0] + b * q[1][0] + c * q[2][0], (1 - b - c) * q[0][1] + b * q[1][1] + c * q[2][1]};
        }
        if (!want || close) continue;
        ++inside;
        const auto got = rest_at(net.words, x, y);
        const Point there = at(net.frame, *want);
        far = std::max(far, std::hypot(got.x + .5 - there[0], got.y + .5 - there[1]));
      }
    EXPECT_GT(inside, 4000);
    EXPECT_LT(far, .01);
  }
}

TEST(Rest, ANetWithoutAnAreaPaintsNothing) {
  auto d = bare();
  scene::Gradient g;
  g.stops = white_to_black(), g.to = {10, 0};
  d.paint = scene::PaintKind::Linear, d.gradient = std::make_shared<scene::Gradient>(g);
  for (const double v : {0., double(NAN)}) {
    d.rest = grid(2, 50, [&](const Point& p) { return Point{p[0], v}; });
    for (const auto& c : shoot(d)) EXPECT_EQ(c, (std::array<double, 4>{}));
  }
}

TEST(Field, AHardEdgeIsAPixelWideAndASoftOneAsAsked) {
  Resources r;
  for (const Point& to : {Point{1, 0}, Point{.6, .8}, Point{0, 1}}) {
    scene::FieldUse f;
    f.sets = {line(r, {80, 60}, to, 1)};
    const auto hard = shoot(lit(f), r.resources());
    f.softness = 12;
    const auto soft = shoot(lit(f), r.resources());
    f.softness = 0, f.sets = {line(r, {80, 60}, to, 1, 12)};
    const auto same = shoot(lit(f), r.resources());
    f.softness = 0, f.offset = 5, f.sets = {line(r, {80, 60}, to, 1)};
    const auto moved = shoot(lit(f), r.resources());
    for (int y = 20; y < 100; ++y)
      for (int x = 20; x < 140; ++x) {
        const double d = to[0] * (x + .5 - 80) + to[1] * (y + .5 - 60);
        EXPECT_NEAR(red(hard, x, y), std::clamp(.5 - d, 0., 1.), .02) << x << ' ' << y;
        EXPECT_NEAR(red(soft, x, y), std::clamp(.5 - d / 12, 0., 1.), .01) << x << ' ' << y;
        EXPECT_NEAR(red(same, x, y), std::clamp(.5 - d / 12, 0., 1.), .01) << x << ' ' << y;
        EXPECT_NEAR(red(moved, x, y), std::clamp(-4.5 - d, 0., 1.), .02) << x << ' ' << y;
      }
  }
}

TEST(Field, BetweenTwoSetsItsEdgeStaysAsWideAsAsked) {
  Resources r;
  // Two borders across one another at a right angle: the mix has .707 of their slope.
  scene::FieldUse f;
  f.softness = 16;
  f.sets = {line(r, {80, 60}, {.6, .8}, .5), line(r, {80, 60}, {-.8, .6}, .5)};
  const auto shot = shoot(lit(f), r.resources());
  f.keeps_width = false;
  const auto wide = shoot(lit(f), r.resources());
  const double gx = .5 * (.6 - .8), gy = .5 * (.8 + .6), slope = std::hypot(gx, gy);
  for (int y = 20; y < 100; ++y)
    for (int x = 20; x < 140; ++x) {
      const double d = (gx * (x + .5 - 80) + gy * (y + .5 - 60)) / slope;
      EXPECT_NEAR(red(shot, x, y), std::clamp(.5 - d / 16, 0., 1.), .01) << x << ' ' << y;
      EXPECT_NEAR(red(wide, x, y), std::clamp(.5 - d * slope / 16, 0., 1.), .01) << x << ' ' << y;
    }
}

TEST(Field, WithoutSetsItIsTheColourOfItsOffset) {
  for (const auto& [offset, want] : {std::pair{-1., 1.}, {1., 0.}, {0., .5}}) {
    scene::FieldUse f;
    f.offset = offset;
    for (const auto& c : shoot(lit(f))) EXPECT_NEAR(c[0], want, .002);
  }
}

TEST(Field, OneTooFlatOrTooLargeToReadPaintsNothing) {
  Resources r;
  scene::FieldUse f;
  f.softness = 12, f.sets = {line(r, {80, 60}, {1, 0}, 1)};
  const auto clear = [&](const scene::Draw2& d) {
    for (const auto& c : shoot(d, r.resources())) EXPECT_EQ(c, (std::array<double, 4>{}));
  };
  for (const double flat : {1e-16, 1e-10}) {
    auto d = lit(f);
    auto g = *d.field;
    g.place = {flat, 0, 0, -1, 0, double(H)}, d.field = scene::make_field(std::move(g));
    clear(d);
  }
  auto high = f, thin = f, lost = f;
  high.sets[0].high = 1e39, thin.from = 0, thin.to = 1e-39, lost.sets[0].weight = INFINITY;
  for (const auto& one : {high, thin, lost}) clear(lit(one));
}

TEST(Field, OneOutsideOfTheFrameReadsNoPicture) {
  Resources r;
  SoftStore store;
  scene::FieldUse f;
  f.sets = {line(r, {80, 60}, {1, 0}, 1)};
  Placed to;
  paint_draw(lit(f), {1, 0, 0, 1, 0, 0}, W, H, r.resources(), store, to);
  EXPECT_EQ(to.pictures.size(), 1u);
  paint_draw(lit(f), {1, 0, 0, 1, 10. * W, 0}, W, H, r.resources(), store, to);
  EXPECT_EQ(to.pictures.size(), 1u);
}

TEST(Field, GrainMovesItMostOnTheBorderAndNotPastTheEdge) {
  Resources r;
  const auto white = r.image(4, 4, [](double, double, uint32_t) { return 1.; });
  scene::FieldUse f;
  f.softness = 40, f.sets = {line(r, {80, 60}, {1, 0}, 1)};
  const auto plain = shoot(lit(f), r.resources());
  f.grain = white, f.grain_strength = .4;
  const auto grain = shoot(lit(f), r.resources());
  for (int x = 0; x < W; ++x) {
    const double t = (x + .5 - 80) / 40, by = std::fabs(t) < .5 ? .2 * (1 - 4 * t * t) : 0;
    EXPECT_NEAR(red(grain, x, 50), std::clamp(.5 - t - by, 0., 1.), .01) << x;
    if (std::fabs(t) >= .5) { EXPECT_EQ(red(grain, x, 50), red(plain, x, 50)); }
  }
}

}  // namespace
}  // namespace palladion::render::coverage2d
