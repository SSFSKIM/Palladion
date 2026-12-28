// Paints that lie on a drawing at rest, and light between sets of distances, against what they mean.
#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

#include "palladion/render/coverage2d/image.h"
#include "palladion/render/coverage2d/maps.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/scene/pictures.h"
#include "palladion/scene/rest.h"
#include "rest_scenes.h"

namespace palladion::render::coverage2d {
namespace {
using namespace testing;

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
RestPlaces places_at(std::span<const uint32_t> net, int x, int y) { return {{float(x), float(y)}, false, net}; }
RestPlace first_of(std::span<const uint32_t> net, int x, int y) { return places_at(net, x, y).middle(0).at; }
double red(const auto& shot, int x, int y) { return shot[size_t(y * W + x)][0]; }
// The paint of `d` in a drawing of `w` by `h` about the origin, which `d` then carries as a sharp picture.
void drawn_in_a_sheet(scene::Draw2& d, float w, float h) {
  auto inside = d;
  inside.rest = nullptr;
  inside.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-w / 2, -h / 2}, {w / 2, -h / 2}, {w / 2, h / 2}, {-w / 2, h / 2}}));
  const auto rest = d.rest;
  scene::paint_with(d, scene::make_soft_picture(scene::make_picture_content({inside}), {}, schema::Interpolation::Encoded, false), {1, 0, 0, 1, 0, 0}, {}, 1, false);
  d.rest = rest;  // which another paint takes off
}

TEST(Rest, ALongGroundTakesABoundedGrid) {
  constexpr int side = 1 << 20;
  const auto rest = grid(1, side / 2, [](Point p) { return Point{p[0] + side / 2, p[1] + side / 2}; });
  Nets nets;
  ASSERT_EQ(nets.add(*rest, {1, 0, 0, 1, 0, 0}, side, side, false, nullptr, 1920 * 1080), 1u);
  const auto& w = nets.placed[0].words;
  EXPECT_LT(w.size(), 1u << 20);
  EXPECT_NEAR(first_of(w, side - 2, 1).x, side / 2 - 2, .01);
}

TEST(Rest, ANarrowDrawDoesNotShortenTheNextDrawsNet) {
  const auto rest = grid(2, 64, [](Point p) { return Point{p[0] * (p[0] > 0 ? .5 : 1) + 64, p[1] + 64}; });
  const scene::Affine2d map{1, 0, 0, 1, 0, 0};
  Nets with, alone;
  ASSERT_NE(with.add(*rest, map, 32, 128), 0u);
  const auto wide = [&](Nets& nets) {
    const auto n = nets.add(*rest, map, 128, 128);
    return first_of(nets.placed.at(n - 1).words, 88, 24).x;
  };
  EXPECT_EQ(wide(with), wide(alone));
}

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

TEST(Rest, ASharpDrawingOnANetKeepsItsCellsWhileTheNetMoves) {
  auto source = bare(), carrier = bare();
  source.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-20, -10}, {20, -10}, {20, 10}, {-20, 10}}));
  source.color = {.8f, .4f, .1f, 1};
  scene::paint_with(carrier, scene::make_soft_picture(scene::make_picture_content({source}), {}, schema::Interpolation::Encoded, false),
                    {1, 0, 0, 1, 0, 0}, {}, 1, false);
  SoftStore store;
  const auto sample = [&](int dx, double zoom, int x) {
    carrier.rest = grid(4, 80, [&](const Point& p) { return Point{80 + dx + zoom * p[0], 60 + p[1]}; });
    Placed placed;
    const Paint p = paint_draw(carrier, {1, 0, 0, 1, 0, 0}, W, H, {}, store, placed);
    const Paints paints({}, placed.gradients, {}, nullptr, placed.pictures, placed.nets.placed, placed.forms, placed.edges);
    return colour_at(p, paints, x, 60)[3] * 0x1p-24;
  };
  EXPECT_GT(sample(0, 1, 99), .95);
  EXPECT_LT(sample(0, 1, 100), .05);
  const auto made = store.made();
  EXPECT_GT(made, 0u);
  EXPECT_GT(sample(7, 1, 100), .99);
  EXPECT_EQ(store.made(), made);
  EXPECT_NEAR(sample(0, .9999, 99), sample(0, 1.0001, 99), .01);
  EXPECT_NEAR(sample(0, 1.025, 100), .5, .06);
}

TEST(Rest, ASharpOrNearlySharpDrawingGoesOnPastTheNet) {
  auto source = bare();
  source.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-540, -10}, {-500, -10}, {-500, 10}, {-540, 10}}));
  source.color = {.8f, .4f, .1f, 1};
  for (const double sigma : {0., .0001}) {
    auto carrier = bare();
    scene::paint_with(carrier, scene::make_soft_picture(scene::make_picture_content({source}), {sigma, sigma}, schema::Interpolation::Encoded, false),
                      {1, 0, 0, 1, 0, 0}, {}, 1, false);
    carrier.rest = grid(4, 80, [](const Point& p) { return Point{600 + p[0], 60 + p[1]}; });
    // The same source seen with the net in frame would require trillions of cells on a grid tied to sigma.
    if (sigma > 0) {
      carrier.rest = grid(4, 80, [](const Point& p) { return Point{80 + p[0], 60 + p[1]}; });
      scene::PictureUse use = *carrier.picture;
      use.place[4] = 520;
      carrier.picture = std::make_shared<scene::PictureUse>(use);
    }
    SoftStore store;
    Placed placed;
    const Paint p = paint_draw(carrier, {1, 0, 0, 1, 0, 0}, W, H, {}, store, placed);
    const Paints paints({}, placed.gradients, {}, nullptr, placed.pictures, placed.nets.placed, placed.forms, placed.edges);
    EXPECT_GT(colour_at(p, paints, 80, 60)[3] * 0x1p-24, .95);
    EXPECT_LT(colour_at(p, paints, 101, 60)[3] * 0x1p-24, .05);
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
          double beside = INFINITY, longest = 0;  // a border within so many pixels is of what is over it
          for (size_t c = 0; c < 3; ++c) {
            const Point& from = p[c], by{p[(c + 1) % 3][0] - from[0], p[(c + 1) % 3][1] - from[1]};
            const double t = std::clamp(((here[0] - from[0]) * by[0] + (here[1] - from[1]) * by[1]) / (by[0] * by[0] + by[1] * by[1]), 0., 1.);
            beside = std::min(beside, std::hypot(here[0] - from[0] - t * by[0], here[1] - from[1] - t * by[1]));
            longest = std::max(longest, std::hypot(by[0], by[1]));
          }
          if (std::fabs(all) < .26 * longest) {  // too thin to show
            if (least > -.001 || beside < NET_BESIDE + .01) close = true;
            continue;
          }
          const bool over = (all < 0) == ((net.words[NET_FOLDED] & NET_FOLDS) == NET_FOLDS_BACK);  // which gives way to what else a pixel shows
          if (least >= .001) close = over && beside < NET_BESIDE + .01;
          else if (std::fabs(least) < .001 || beside < NET_BESIDE + .01) close = true;
          if (least >= 0) want = Point{(1 - b - c) * q[0][0] + b * q[1][0] + c * q[2][0], (1 - b - c) * q[0][1] + b * q[1][1] + c * q[2][1]};
        }
        if (!want || close) continue;
        const RestPlaces places = places_at(net.words, x, y);
        if (places.parts() > 1) continue;  // the test of a drawing that lies over itself
        const auto got = places.middle(0).at;
        ++inside;
        const Point there = at(net.frame, *want);
        far = std::max(far, std::hypot(got.x + .5 - there[0], got.y + .5 - there[1]));
      }
    EXPECT_GT(inside, 4000);
    EXPECT_LT(far, .01);
  }
}

// A border's pixels lie beside the net: they go on from what is there, and not from a large triangle of another limb.
TEST(Rest, APlaceBesideTheNetIsThatOfTheNearestTriangle) {
  // The round end of a limb, of small triangles about (80, 60), and one that goes a long way off beneath it.
  std::vector<scene::Vec2> rest{{0, 0}, {900, 900}, {920, 900}, {910, 2855}}, now{{80, 60}, {70, 45}, {90, 45}, {80, 2000}};
  std::vector<uint32_t> ts{1, 2, 3};
  constexpr int n = 24;
  for (int i = 0; i < n; ++i) {
    const double a = 2 * std::numbers::pi * i / n;
    rest.push_back({float(20 * std::cos(a)), float(20 * std::sin(a))}), now.push_back({float(80 + 20 * std::cos(a)), float(60 + 20 * std::sin(a))});
    ts.insert(ts.end(), {0, uint32_t(4 + i), uint32_t(4 + (i + 1) % n)});
  }
  const auto of = scene::make_rest(scene::make_rest_net(std::vector(rest), std::vector(ts)), std::vector(now));
  Nets nets;
  ASSERT_EQ(nets.add(*of, {1, 0, 0, 1, 0, 0}, W, H), 1u);
  const PlacedNet& net = nets.placed[0];
  int beside = 0, over = 0;
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      const double dx = x + .5 - 80, dy = y + .5 - 60, off = std::hypot(dx, dy);
      const bool held = dy > 0 && std::fabs(dx) < 9.5;  // by the one beneath
      if (off < 20.05 || off > (held ? 20.5 : 21.5) || dy > 0 && !held) continue;
      ++(held ? over : beside);
      const auto got = first_of(net.words, x, y);
      const Point there = at(net.frame, {dx, dy});  // the limb lies as it was drawn
      // In the middle of its part of a pixel that the one beneath has the rest of.
      EXPECT_LT(std::hypot(got.x + .5 - there[0], got.y + .5 - there[1]), held ? .71 : .01) << x << ' ' << y;
    }
  EXPECT_GT(over, 3);
  EXPECT_GT(beside, 60);
}

// Under a form's light a bend shows by how places at rest go by a pixel: that has no step from triangle to triangle, and is each one's own
// where all of them go one way.
TEST(Rest, HowPlacesGoHasNoStepInASmoothNet) {
  const auto bent = [](const Point& p) {
    const double a = p[1] * .025;
    return Point{20 + (p[0] + 60) * std::cos(a), 60 + (p[0] + 60) * std::sin(a)};
  };
  const auto leaning = [](const Point& p) { return Point{50 + 1.2 * p[0] + .3 * p[1], 30 - .2 * p[0] + .9 * p[1]}; };
  const auto off = [](const RestPlace& a, const RestPlace& b) {
    double most = 0;
    for (size_t i = 0; i < 4; ++i) most = std::max(most, std::fabs(double(a.turn[i]) - double(b.turn[i])));
    return most;
  };
  for (const bool bends : {true, false}) {
    const auto rest = bends ? grid(5, 60, bent) : grid(5, 60, leaning);
    Nets nets;
    ASSERT_EQ(nets.add(*rest, {1, 0, 0, 1, 0, 0}, W, H), 1u);
    ASSERT_EQ(nets.add(*rest, {1, 0, 0, 1, 0, 0}, W, H, true), 2u);
    ASSERT_EQ(nets.add(*rest, {1, 0, 0, 1, 0, 0}, W, H, true), 2u);
    double step = 0, was = 0, apart = 0;
    int inside = 0;
    for (int y = 0; y < H; ++y)
      for (int x = 0; x + 1 < W; ++x) {
        const RestPlace p[]{first_of(nets.placed[0].words, x, y), first_of(nets.placed[0].words, x + 1, y)};
        const RestPlace q[]{first_of(nets.placed[1].words, x, y), first_of(nets.placed[1].words, x + 1, y)};
        EXPECT_EQ(p[0].x, q[0].x);
        EXPECT_EQ(p[0].y, q[0].y);
        if (std::hypot(p[1].x - p[0].x, p[1].y - p[0].y) > 3) continue;  // over a side of it
        ++inside, was = std::max(was, off(p[0], p[1])), step = std::max(step, off(q[0], q[1])), apart = std::max(apart, off(p[0], q[0]));
      }
    EXPECT_GT(inside, 2000);
    if (bends) {
      EXPECT_GT(was, .1);
      EXPECT_LT(step, .25 * was);
      EXPECT_LT(apart, 1.5 * was);
    } else {
      EXPECT_LT(apart, 1e-4);
    }
  }
}

// A limb that bends so far that its far half comes to lie over its near one, as an elbow does, and one that goes round like a hose and lies
// over its own start with nothing folded over: the border of the one part before the other is as smooth as an outline, against so many
// places in each pixel, each of the last triangle that holds it.
TEST(Rest, WhereADrawingLiesOverItselfAPixelHasItsPartOfEach) {
  constexpr int kFine = 16;
  struct Case {
    double leaning, bend, wide;  // `bend` 0: a hose
  };
  std::vector<Case> cases;
  for (const double leaning : {0., 17., 45., 71., 90.}) {
    for (const double bend : {100., 140., 165.}) cases.push_back({leaning, bend, 12}), cases.push_back({leaning, bend, 20});
    cases.push_back({leaning, 0, 10});
  }
  const auto shade = [](double along, double across) {  // from end to end light and dark in turn, and nowhere at once
    return std::array{.5 + .5 * std::sin(along * .09), .5 + .4 * std::cos(across * .05 + along * .02), .5 - .5 * std::sin(along * .09)};
  };
  // Painted up to where the net ends, and with a soft edge past that.
  const auto painted = [](double across, double wide) { return std::clamp(.9 + .5 * (wide - std::fabs(across)), 0., 1.); };
  for (const bool sheet : {false, true}) {
  double worst = 0, sum = 0;
  int shared = 0, hosed = 0;
  for (const auto& [leaning, bend, wide] : cases) {
    const double first = leaning * std::numbers::pi / 180;
    const auto to = [&](const Point& p) {
      if (bend == 0) {  // round and round, and a little inwards
        const double a = first + p[0] / 32, far = 36 - .05 * p[0] + p[1];
        return Point{80 + far * std::cos(a), 60 + far * std::sin(a)};
      }
      // Two straight halves and a bend between them that goes round over 16 units.
      const double a = first + bend * std::clamp(p[0] / 16 + .5, 0., 1.) * std::numbers::pi / 180, before = std::min(p[0], 0.), after = std::max(p[0], 0.);
      return Point{80 + before * std::cos(first) + after * std::cos(a) - p[1] * std::sin(a), 60 + before * std::sin(first) + after * std::sin(a) + p[1] * std::cos(a)};
    };
    std::vector<double> rows{-56, -40, -24, -16, -8, -4, 0, 4, 8, 16, 24, 40, 56};
    if (bend == 0) {
      rows.clear();
      for (int i = -30; i <= 30; ++i) rows.push_back(4 * i);
    }
    std::vector<scene::Vec2> rest, now;
    std::vector<uint32_t> ts;
    for (const double x : rows)
      for (const double y : {-1., 0., 1.}) {
        const Point p = to({x, y * wide});
        rest.push_back({float(x), float(y * wide)}), now.push_back({float(p[0]), float(p[1])});
      }
    for (uint32_t i = 0; i + 1 < rows.size(); ++i)
      for (const uint32_t a : {3 * i, 3 * i + 1})
        for (const uint32_t t : {a, a + 3, a + 4, a, a + 4, a + 1}) ts.push_back(t);
    Resources r;
    auto d = bare();
    d.rest = scene::make_rest(scene::make_rest_net(std::move(rest), std::move(ts)), std::move(now));
    scene::PictureUse u;
    u.image = r.image(280, 60, [&](double x, double y, uint32_t k) { return k == 3 ? painted(y - 30, wide) : shade(x - 140, y - 30)[k]; });
    u.place = {1, 0, 0, 1, -140, -30};
    d.paint = scene::PaintKind::Picture, d.picture = std::make_shared<scene::PictureUse>(u);
    if (sheet) drawn_in_a_sheet(d, 280, 60);
    const auto shot = shoot(d, r.resources());
    Nets nets;
    ASSERT_EQ(nets.add(*d.rest, {1, 0, 0, 1, 0, 0}, W, H), 1u);
    const PlacedNet& net = nets.placed[0];
    const auto& w = net.words;
    const uint32_t folds = w[NET_FOLDED] & NET_FOLDS;
    EXPECT_EQ(folds != 0, bend != 0);
    const auto back = maps::inverse(net.frame).value();
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const auto cell = [&](int at, uint32_t corner, uint32_t count) { return uint32_t(std::clamp((at - int32_t(corner)) >> w[NET_SHIFT], 0, int32_t(count) - 1)); };
        const uint32_t c = NET_HEADER + 2 * (cell(y, w[NET_CORNER + 1], w[NET_ROWS]) * w[NET_COLUMNS] + cell(x, w[NET_CORNER], w[NET_COLUMNS]));
        std::array<double, 3> mean{};
        Point low{INFINITY, INFINITY}, high{-INFINITY, -INFINITY};
        bool all = true, over = false;
        for (int j = 0; j < kFine * kFine && all; ++j) {
          const double px = x + (j % kFine + .5) / kFine - .5, py = y + (j / kFine + .5) / kFine - .5;  // as pixels' numbers are
          bool held = false;
          for (uint32_t k = w[c + 1] & NET_COUNT; k-- > 0 && !held;) {
            const uint32_t* t = w.begin() + w[NET_TRIANGLES] + size_t(TRIANGLE_WORDS) * w[w[NET_LIST] + w[c] + k];
            const auto real = [&](size_t i) { return double(std::bit_cast<float>(t[i])); };
            const double a = real(0) * px + real(1) * py + real(2), b = real(3) * px + real(4) * py + real(5);
            if (std::min({a, b, 1 - a - b}) < -1e-6) continue;
            held = true, over |= folds && (real(0) * real(4) < real(1) * real(3)) == (folds == NET_FOLDS_BACK);
            const Point p = at(back, {real(6) + a * real(8) + b * real(10) + .5, real(7) + a * real(9) + b * real(11) + .5});
            const auto s = shade(p[0], p[1]);
            for (size_t q = 0; q < 3; ++q) mean[q] += s[q] * painted(p[1], wide) / (kFine * kFine);
            for (size_t q = 0; q < 2; ++q) low[q] = std::min(low[q], p[q]), high[q] = std::max(high[q], p[q]);
          }
          all = held;
        }
        // Not past its end, not where its other side shows, and of two parts.
        if (!all || over || std::hypot(high[0] - low[0], high[1] - low[1]) < 8) continue;
        double off = 0;
        for (size_t q = 0; q < 3; ++q) off = std::max(off, 255 * std::fabs(shot[size_t(y * W + x)][q] - mean[q]));
        ++shared, hosed += bend == 0, worst = std::max(worst, off), sum += off * off;
      }
  }
  EXPECT_GT(hosed, 150);
  EXPECT_GT(shared, 1200);
  EXPECT_LT(worst, 16) << sheet;  // of 255: with each pixel whole of the one part or the other it was 126, and 53 at the root
  EXPECT_LT(std::sqrt(sum / shared), sheet ? 6 : 5) << sheet;  // a sheet's cells are the image's, drawn once more
  }
}

// Where a drawing is squeezed, as inside a bend just before it folds, a pixel has the mean of all that it goes over, and not one place of it.
TEST(Rest, WhereADrawingIsSqueezedAPixelHasTheMeanOfWhatItGoesOver) {
  constexpr int kFine = 32;
  // Bands with hard borders, 24 wide on average and no two alike, seen from end to end at 0 or 1.
  const auto band = [](double along) { return std::sin(along * .13) + std::sin(along * .083 + 1) > 0 ? 1. : 0.; };
  for (const bool sheet : {false, true})  // which reads all that a pixel covers at once
  for (const double squeeze : {1.4, 2.5, 4., 6.})
    for (const double turn : {0., 30., 45., 80.}) {
      Resources r;
      // As drawn to either side, and squeezed for 40 units between.
      const auto to = [&](const Point& p) {
        const double x = p[0] < -20 ? p[0] + 20 - 20 / squeeze : p[0] > 20 ? p[0] - 20 + 20 / squeeze : p[0] / squeeze;
        return at(turned(turn, 1, 1, 80, 60), {x, p[1]});
      };
      std::vector<scene::Vec2> rest, now;
      std::vector<uint32_t> ts;
      const std::vector<double> rows{-160, -20, -10, 0, 10, 20, 160};
      for (const double x : rows)
        for (const double y : {-120., 120.}) {
          const Point p = to({x, y});
          rest.push_back({float(x), float(y)}), now.push_back({float(p[0]), float(p[1])});
        }
      for (uint32_t i = 0; i + 1 < rows.size(); ++i)
        for (const uint32_t t : {2 * i, 2 * i + 2, 2 * i + 3, 2 * i, 2 * i + 3, 2 * i + 1}) ts.push_back(t);
      auto d = bare();
      d.rest = scene::make_rest(scene::make_rest_net(std::move(rest), std::move(ts)), std::move(now));
      scene::PictureUse u;
      constexpr int kCells = 4;  // of the image, to a unit
      u.image = r.image(320 * kCells, 8, [&](double x, double, uint32_t k) { return k == 3 ? 1. : band(x / kCells - 160); });
      u.place = {1. / kCells, 0, 0, 30, -160, -120};
      d.paint = scene::PaintKind::Picture, d.picture = std::make_shared<scene::PictureUse>(u);
      if (sheet) drawn_in_a_sheet(d, 320, 240);
      const auto shot = shoot(d, r.resources());
      Nets nets;
      ASSERT_EQ(nets.add(*d.rest, {1, 0, 0, 1, 0, 0}, W, H), 1u);
      double sum = 0, one = 0;
      int inside = 0, several = 0;
      for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
          const auto along = [&](double px, double py) {  // the place at rest, from end to end
            const double q = std::cos(turn * std::numbers::pi / 180) * (px - 80) + std::sin(turn * std::numbers::pi / 180) * (py - 60);
            return std::fabs(q) < 20 / squeeze ? q * squeeze : q + std::copysign(20 - 20 / squeeze, q);
          };
          const RestPlaces places = places_at(nets.placed[0].words, x, y);
          const double here = std::fabs(along(x + .5, y + .5));
          if (here > 30) { EXPECT_EQ(places.size(0), 1u); }
          if (here > 20 - squeeze) continue;
          double mean = 0;
          for (int k = 0; k < kFine * kFine; ++k) mean += band(along(x + (k % kFine + .5) / kFine, y + (k / kFine + .5) / kFine)) / (kFine * kFine);
          ++inside, several += places.size(0) > 1;
          sum += std::pow(255 * (red(shot, x, y) - mean), 2), one += std::pow(255 * (band(along(x + .5, y + .5)) - mean), 2);
        }
      ASSERT_GT(inside, 100);
      EXPECT_EQ(several, squeeze < NET_SQUEEZED ? 0 : inside);
      EXPECT_LT(std::sqrt(sum / inside), 7) << (sheet ? "a sheet " : "an image ") << squeeze << " turned " << turn;  // of 255
      if (squeeze > 3) { EXPECT_GT(std::sqrt(one / inside), 15) << squeeze << " turned " << turn; }  // the pixels ask for it
    }
}

// Triangles too thin to show, the last in the list, along a net's rim: a row just before it folds over, and corners on one line.
TEST(Rest, AThinTriangleGivesNoPixelItsPlace) {
  const auto placed = [](std::vector<std::array<scene::Vec2, 3>> thin) {
    std::vector<scene::Vec2> rest{{0, 0}, {60, 0}, {60, 40}, {0, 40}}, now{{40, 30}, {100, 30}, {100, 70}, {40, 70}};
    std::vector<uint32_t> ts{0, 1, 2, 0, 2, 3};
    for (const auto& t : thin) {
      for (const uint32_t k : {0u, 1u, 2u}) ts.push_back(uint32_t(rest.size())), rest.push_back({k == 1 ? 60.f : 0.f, k == 2 ? 60.f : 40.f}), now.push_back(t[k]);
    }
    const auto of = scene::make_rest(scene::make_rest_net(std::move(rest), std::move(ts)), std::move(now));
    auto nets = std::make_unique<Nets>();
    EXPECT_EQ(nets->add(*of, {1, 0, 0, 1, 0, 0}, W, H), 1u);
    return nets;
  };
  const auto plain = placed({}), with = placed({
    {{{40, 70}, {100, 70}, {40, 70.01f}}},         // a row 20 high, squashed; nothing has folded over
    {{{40, 70.2f}, {100, 70.2f}, {40, 70.0f}}},    // the same, gone over a little
    {{{0, 40}, {100, 73.3f}, {30, 49.99f}}},       // on one line, up to what a float holds
  });
  int beside = 0;
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      const Point here{x + .5, y + .5};
      const double dx = std::max({40 - here[0], here[0] - 100, 0.}), dy = std::max({30 - here[1], here[1] - 70, 0.});
      if (std::hypot(dx, dy) > 1.5) continue;
      beside += dx > 0 || dy > 0;
      const auto a = first_of(plain->placed[0].words, x, y), b = first_of(with->placed[0].words, x, y);
      const auto back = [&](const RestPlace& p, const Nets& n) { return at(maps::inverse(n.placed[0].frame).value(), {p.x + .5, p.y + .5}); };
      const Point p = back(a, *plain), q = back(b, *with);
      EXPECT_LT(std::hypot(p[0] - q[0], p[1] - q[1]), .01) << x << ' ' << y;
    }
  EXPECT_GT(beside, 150);
}

// Three corners in one place have no lean of their own, and leave those that they share it.
TEST(Rest, ATriangleOfNoSizeLeavesItsNeighboursTheirLean) {
  const auto placed = [](bool more) {
    std::vector<scene::Vec2> rest{{0, 0}, {60, 0}, {60, 40}, {0, 40}, {70, 40}, {70, 50}}, now{{40, 30}, {100, 30}, {100, 70}, {40, 70}, {100, 70}, {100, 70}};
    std::vector<uint32_t> ts{0, 1, 2, 0, 2, 3};
    if (more) ts.insert(ts.end(), {2, 4, 5});
    const auto of = scene::make_rest(scene::make_rest_net(std::move(rest), std::move(ts)), std::move(now));
    auto nets = std::make_unique<Nets>();
    EXPECT_EQ(nets->add(*of, {1, 0, 0, 1, 0, 0}, W, H, true), 1u);
    return nets;
  };
  const auto plain = placed(false), with = placed(true);
  for (int y = 30; y < 70; ++y)
    for (int x = 40; x < 100; ++x) {
      const auto a = first_of(plain->placed[0].words, x, y), b = first_of(with->placed[0].words, x, y);
      for (size_t k = 0; k < 4; ++k) ASSERT_FLOAT_EQ(a.turn[k], b.turn[k]) << x << ' ' << y;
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

// Its image starts at the border here and is white in its left half, black in its right one.
TEST(Field, GrainGoesOnPastItsImageAsThatSays) {
  Resources r;
  const auto halves = r.image(16, 16, [](double x, double, uint32_t k) { return k == 3 || x < 8 ? 1. : 0.; });
  scene::FieldUse f;
  f.softness = 400, f.sets = {line(r, {80, 60}, {1, 0}, 1)}, f.grain = halves, f.grain_strength = .4, f.grain_place = {1, 0, 0, -1, 80, 60};
  // Whether it is lighter than half at 4, 12, 20 and 28 pixels to the left of it.
  const auto light = [&](schema::Spread across) {
    f.grain_u = across;
    const auto grain = shoot(lit(f), r.resources());
    std::string said;
    for (const int left : {4, 12, 20, 28}) said += red(grain, 80 - left, 50) < .5 + left / 400. ? 'w' : 'b';
    return said;
  };
  EXPECT_EQ(light(schema::Spread::Pad), "wwww");
  EXPECT_EQ(light(schema::Spread::Repeat), "bwbw");
  EXPECT_EQ(light(schema::Spread::Reflect), "wbbw");
}

TEST(Field, GrainIsNumbersSoItsImageHasNoHoles) {
  Resources r;
  scene::FieldUse f;
  f.softness = 40, f.sets = {line(r, {80, 60}, {1, 0}, 1)}, f.grain_strength = .4;
  f.grain = r.image(8, 8, [](double x, double, uint32_t k) { return k == 3 && x < 4 ? 0. : .5; });
  EXPECT_THROW(shoot(lit(f), r.resources()), std::invalid_argument);
}

}  // namespace
}  // namespace palladion::render::coverage2d
