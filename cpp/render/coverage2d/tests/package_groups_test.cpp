// Groups that show as one, from a package's nodes to pixels: the package is built, opened and described as the engine
// does, and the CPU executor draws the description.
#include <gtest/gtest.h>

#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/scene/frame_program.h"
#include "scene_build.h"

namespace palladion::render::coverage2d {
namespace {
using namespace eval::test;
using P = S::PropertyId;
using Color = std::array<double, 4>;  // encoded, premultiplied

struct Art : Package {
  S::NodeT& node(std::uint32_t n) { return *pkg->composition->nodes[n]; }
  std::uint32_t group_at(std::uint32_t parent, double x) {
    const auto n = group(parent);
    base(n, P::Translation, constant({x, 0, 0}));
    return n;
  }
  // Two units wide and high, about (x, 0) of its parent.
  std::uint32_t square(std::uint32_t parent, std::array<double, 3> color, double x = 0, double opacity = 1, double scale = 1) {
    const auto n = path(parent, unit_square());
    base(n, P::Translation, constant({x, 0, 0}));
    base(n, P::Scale, constant({scale, scale, 1}));
    base(n, P::FillColor, constant({color[0], color[1], color[2]}));
    base(n, P::FillOpacity, constant({opacity}));
    base(n, P::StrokeOpacity, constant({0}));
    return n;
  }
  std::uint32_t part(std::uint32_t n, S::Part p) {
    node(n).part = p;
    return n;
  }
};

struct Pixels {
  int width, height;
  std::vector<Y5> pixels;
  // The pixel over a point of the scene.
  Color at(double x, double y = 0) const {
    const double unit = height / 8.0;
    const Y5& p = pixels.at(std::size_t(height / 2.0 - y * unit) * std::size_t(width) + std::size_t(width / 2.0 + x * unit));
    return {from_half(std::uint16_t(p[0])), from_half(std::uint16_t(p[0] >> 16)), from_half(std::uint16_t(p[1])),
            from_half(std::uint16_t(p[1] >> 16))};
  }
};

// The frames of a package, 320 by 180.
std::vector<Pixels> drawn(Package& s, std::int64_t frames = 1) {
  if (s.t().intervals.empty()) s.t().root = s.frames(frames);
  const auto built = build(s);
  if (!built) return {};
  ir::Diagnostics d;
  const auto opened = scene::OpenedScene::open(built->file, d);
  EXPECT_TRUE(opened) << messages(d);
  if (!opened) return {};
  scene::Worker worker(opened);
  CpuExecutor executor;
  std::vector<Pixels> out;
  for (std::int64_t f = 0; f < frames; ++f) {
    const auto description = worker.describe(f, {1}, d);
    EXPECT_TRUE(description) << messages(d);
    if (!description) return {};
    CpuFrame frame(description, 320, 180, [&](const ir::Hash& h) { return opened->evaluator().resource(h).value(); });
    out.push_back({320, 180, frame.sizes(0, executor).finish().pixels});
  }
  return out;
}

void expect(const Pixels& p, double x, const Color& want, const char* what) {
  const Color got = p.at(x);
  for (std::size_t c = 0; c < 4; ++c) EXPECT_NEAR(got[c], want[c], 0.004) << what << ", channel " << c;
}

// The screen is a blur of the very thing it lights. The film shows that same blur too.
TEST(WideLight, ThePictureOfTheScreenIsNotThePictureItShowsInTheFilm) {
  Art s;
  const auto face = s.square(0, {1, 1, 1});
  const auto z = s.b.constant(0).id, one = s.b.constant(1).id;
  const auto paint = s.form_paint(s.form({z, z, z, one}, {S::FormPieceT{}}), {1, .5, .25});
  s.paint_with(face, true, paint);
  const auto screen = s.whole_picture(0, s.soft_picture(face, {.1, .1}));
  S::FormPieceT piece;
  piece.shape = S::FormShape::Plane, piece.to = 1;
  const auto sheet = s.form({z,z,one,one, one,z,z,z, z,one,z,z, z,z,z,one, one,z,z,z}, {piece});
  S::WideLightT w;
  w.values = std::make_unique<S::ExprRefT>();
  w.values->outputs = {s.b.constant(4).id, (s.b.time() + 1).id};
  S::WidePictureT p;
  p.nodes = {screen}, p.strength = 1;
  auto& g = *w.gives.emplace_back(std::make_unique<S::WideGiverT>());
  g.stands = sheet, g.kind.Set(std::move(p));
  S::NodeKindUnion k;
  k.Set(std::move(w));
  s.node(paint).kind.AsFormPaint()->wide = s.add(std::move(k), 0, "WideLight");
  s.t().root = s.frames(5);
  const auto built = build(s);
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  const auto opened = scene::OpenedScene::open(built->file, d);
  ASSERT_TRUE(opened) << messages(d);
  scene::Worker worker(opened);
  const auto a = worker.describe(0, {1}, d), b = worker.describe(4, {1}, d), c = scene::Worker(opened).describe(4, {1}, d);
  ASSERT_TRUE(a && b && c) << messages(d);
  EXPECT_NE(a->digest, b->digest);
  EXPECT_EQ(b->digest, c->digest);
  const auto& draws = b->overlay.at(0)->draws;
  ASSERT_EQ(draws.size(), 2u);
  ASSERT_TRUE(draws[0]->form && draws[1]->picture);
  ASSERT_TRUE(draws[0]->form->wide);
  const auto& direct = *draws[0]->form->wide->room->sheets.at(0).picture;
  EXPECT_TRUE(direct.direct);
  ASSERT_EQ(direct.draws.size(), 1u);
  const auto& inner = *direct.draws.front().picture->soft->content;
  EXPECT_TRUE(inner.direct);
  ASSERT_FALSE(inner.draws.empty());
  ASSERT_TRUE(inner.draws[0].form);
  EXPECT_FALSE(inner.draws[0].form->wide);
  EXPECT_FALSE(draws[1]->picture->soft->content->direct);
  EXPECT_NE(inner.hash, draws[1]->picture->soft->content->hash);
  EXPECT_NE(draws[0]->form->hash, a->overlay.at(0)->draws[0]->form->hash);
  EXPECT_NE(draws[1]->picture->soft->hash, a->overlay.at(0)->draws[1]->picture->soft->hash);
}

TEST(PackageGroups, FadeClipMaskAndBlendAsOne) {
  Art s;
  // Red under blue, faded together: no red shows through.
  const auto faded = s.group_at(0, -5);
  s.square(faded, {1, 0, 0}, -0.5), s.square(faded, {0, 0, 1}, 0.5);
  s.base(faded, P::LayerOpacity, constant({0.5}));
  // Green, clipped to its right half by a square that is no colour itself.
  const auto cut = s.group_at(0, -2);
  s.square(cut, {0, 1, 0});
  s.part(s.square(cut, {1, 0, 1}, 1, 0.1), S::Part::Clip);
  // White under a mask, by its alpha and by its grey.
  for (const bool alpha : {true, false}) {
    const auto masked = s.group_at(0, alpha ? 1 : 3.2);
    s.square(masked, {1, 1, 1}, 0, 1, 0.8);
    const auto mask = s.part(s.group(masked), S::Part::Mask);
    s.square(mask, {0.6, 0.6, 0.6}, -0.4, alpha ? 0.25 : 1, 0.4);
    s.node(masked).mask_kind = alpha ? S::MaskKind::Alpha : S::MaskKind::Luminance;
  }
  // Magenta over cyan multiplied as one with the yellow below: cyan does not dim magenta.
  s.square(0, {1, 1, 0}, 5.8);
  const auto times = s.group_at(0, 5.8);
  s.square(times, {0, 1, 1}, 0, 1, 0.8), s.square(times, {1, 0, 1}, 0.4, 1, 0.4);
  s.node(times).blend = S::BlendMode::Multiply;

  const auto frames = drawn(s);
  ASSERT_EQ(frames.size(), 1u);
  // Something blends with the ground, so the black background lies under all of it, opaque.
  const Pixels& p = frames[0];
  expect(p, -6.2, {0.5, 0, 0, 1}, "red, faded");
  expect(p, -5, {0, 0, 0.5, 1}, "blue over red, faded");
  expect(p, -2.5, {0, 0, 0, 1}, "clipped away");
  expect(p, -1.5, {0, 1, 0, 1}, "inside the clip");
  expect(p, -0.5, {0, 0, 0, 1}, "inside the clip, past the green");
  expect(p, 0.6, {0.25, 0.25, 0.25, 1}, "under the alpha mask");
  expect(p, 1.5, {0, 0, 0, 1}, "beside the alpha mask");
  expect(p, 2.8, {0.6, 0.6, 0.6, 1}, "under the luminance mask");
  expect(p, 3.7, {0, 0, 0, 1}, "beside the luminance mask");
  expect(p, 4.9, {1, 1, 0, 1}, "yellow alone");
  expect(p, 5.4, {0, 1, 0, 1}, "cyan times yellow");
  expect(p, 6.2, {1, 0, 0, 1}, "magenta times yellow");
}

// A shadow laid on a shape by Atop, uncut: at the shape's edge the ground is what the shape alone lets through, and what
// covers it is the shape with its shadow. Drawn as Normal, inside the same outline, it would count the outline twice.
TEST(PackageGroups, WhatLiesAtopAShapeAddsNoEdge) {
  Art s;
  s.square(0, {1, 1, 1}, 0, 1, 12);
  const auto alone = s.group_at(0, 0.013);
  s.node(alone).isolate = true;
  s.square(alone, {1, 0, 0});
  s.node(s.square(alone, {0, 0, 0}, 0, 0.5, 3)).blend = S::BlendMode::Atop;
  const auto frames = drawn(s);
  ASSERT_EQ(frames.size(), 1u);
  const Pixels& p = frames[0];
  expect(p, 0, {0.5, 0, 0, 1}, "the shape in its shadow");
  expect(p, 2, {1, 1, 1, 1}, "the ground, beside the shape");
  int edges = 0;
  for (int k = 0; k < 90; ++k) {
    const Color c = p.at(k / 22.5);
    EXPECT_NEAR(c[0], c[1] + (1 - c[1]) * 0.5, 0.004) << k;
    edges += c[1] > 0.1 && c[1] < 0.9;
  }
  EXPECT_EQ(edges, 1);
}

// A thing's own shape in white over it, laid Atop as a picture without a blur of it, as P.Glow(white=...) does: what covers a
// part of a pixel is as white as what covers all of one, at the edge of a line, of a square, and of several beside one another
// whose boxes meet.
TEST(PackageGroups, APictureOfAThingLaidAtopItAddsNoEdge) {
  using V = S::PathVerb;
  Art s;
  const auto whitened = [&](std::uint32_t alone, double white, std::uint32_t source) {
    s.node(alone).isolate = true;
    const auto over = s.whole_picture(alone, s.soft_picture(source, {0, 0}, true), white);
    s.base(over, P::FillColor, constant({1, 1, 1}));
    s.base(over, P::StrokeOpacity, constant({0}));  // one draw, that has the mode itself
    s.node(over).blend = S::BlendMode::Atop;
  };
  const auto line = [&](std::uint32_t parent, std::vector<double> points, double width) {
    std::vector<V> verbs(points.size() / 2, V::LineTo);
    verbs[0] = V::MoveTo;
    const auto n = s.path(parent, eval::test::path_data(verbs, points));
    s.base(n, P::FillOpacity, constant({0}));
    s.base(n, P::StrokeOpacity, constant({1}));
    s.base(n, P::StrokeColor, constant({1, 0, 0}));
    s.base(n, P::StrokeWidth, constant({width}));
    return n;
  };
  const auto first = s.group_at(0, -5);
  whitened(first, .6, line(first, {-1, -2, 1, 2.3}, .05));
  const auto second = s.group_at(0, -2);
  s.base(second, P::Angle, constant({.3}));
  whitened(second, .6, s.square(second, {1, 0, 0}, 0, 1, .7));
  const auto third = s.group_at(0, 2), several = s.group(third);
  for (const double x : {-.8, 0., .8}) line(several, {x - .5, -2, x + .5, 2}, .1);
  whitened(third, .6, several);
  const auto fourth = s.group_at(0, 5), crossed = s.group(fourth);
  for (const double x : {-.5, .5}) line(crossed, {x, -2, -x, 2}, .1);
  whitened(fourth, 1, crossed);
  const auto frames = drawn(s);
  ASSERT_EQ(frames.size(), 1u);
  std::array<int, 4> edges{}, inside{};
  for (double y = -3.9; y < 3.9; y += 1 / 22.5)
    for (double x = -7; x < 7; x += 1 / 22.5) {
      const Color c = frames[0].at(x, y);
      const std::size_t of = x < -3.6 ? 0 : x < -.2 ? 1 : x < 4 ? 2 : 3;
      EXPECT_NEAR(c[0], c[3], .004) << x << ", " << y;
      ASSERT_NEAR(c[1], c[3] * (of == 3 ? 1 : .6), .004) << x << ", " << y;
      edges[of] += c[3] > .1 && c[3] < .9, inside[of] += c[3] > .99;
    }
  for (std::size_t k = 0; k < 4; ++k) EXPECT_GT(edges[k], 40) << k;
  for (std::size_t k = 1; k < 4; ++k) EXPECT_GT(inside[k], 40) << k;
}

// A lamp goes from one place to another in ten frames: one border, that moves, as sharp all the way.
TEST(PackagePaints, ALightTravelsBetweenThePlacesOfALamp) {
  Art s;
  const auto wall = s.path(0, eval::test::path_data({S::PathVerb::MoveTo, S::PathVerb::LineTo, S::PathVerb::LineTo, S::PathVerb::LineTo, S::PathVerb::Close}, {-6, -3, 6, -3, 6, 3, -6, 3}));
  s.base(wall, P::StrokeOpacity, constant({0}));
  s.base(wall, P::FillOpacity, constant({1}));
  const auto stops = s.stop_list({{0, {1, 1, 1}}, {1, {0, 0, 1}}});
  const auto light = s.field_paint(stops, {12, 6});
  // Borders at x = -4 and x = 4 of the wall, whose left edge is at -6.
  const auto first = s.field_set(light, eval::test::line_data(24, 12, 2), {-100, 100}), second = s.field_set(light, eval::test::line_data(24, 12, 10), {-100, 100}, 0);
  s.paint_with(wall, true, light, S::PaintUnit::User, std::array<double, 6>{1, 0, 0, 1, -6, -3});
  const auto run = s.frames(10);
  s.t().root = s.seq({run, s.frames(1)});
  s.tween(first, P::FieldWeight, run, constant({1}), constant({0}));
  s.tween(second, P::FieldWeight, run, constant({0}), constant({1}));
  const auto frames = drawn(s, 11);
  ASSERT_EQ(frames.size(), 11u);
  double last = -5;
  for (std::size_t f = 0; f < frames.size(); ++f) {
    SCOPED_TRACE(f);
    int soft = 0;
    double lit = 0;
    for (double x = -6 + 0.5 / 22.5; x < 6; x += 1 / 22.5) {
      const double red = frames[f].at(x, 0)[0];
      soft += red > 0.01 && red < 0.99, lit += red / 22.5;
    }
    EXPECT_LE(soft, 2);
    EXPECT_GT(lit - 6, last);
    last = lit - 6;
    if (f == 0) EXPECT_NEAR(last, -4, 0.02);
    if (f == 10) EXPECT_NEAR(last, 4, 0.02);
  }
}

// A ball on a part that is moved, turned and grown, under a lamp that hangs in the scene and one far away: wherever the part
// goes, its light is that of a ball there.
TEST(PackagePaints, ALampLightsAPartWhereverItGoes) {
  for (const bool far : {false, true}) {
    Art s;
    const auto arm = s.group_at(0, -2), hand = s.group_at(arm, 1);
    s.base(hand, P::Scale, constant({1.5, 1.5, 1}));
    s.base(hand, P::Angle, constant({0.7}));
    const auto card = s.square(hand, {0, 0, 0}, 0, 1, 1.6);
    const auto run = s.frames(2);
    s.t().root = run;
    // The ball's middle, a unit from the part's own, and its radius grow with time: 0 at the first frame.
    const auto t = s.b.time(), none = s.b.constant(0), x = 0.25 + t * 0.0, r = s.b.constant(0.8);
    S::FormPieceT ball;
    const auto form = s.form({x.id, none.id, none.id, r.id}, {ball});
    const auto lamp = far ? s.form_lamp({0.6, 0.48, 0.64}, arm, S::FormLampKind::Far) : s.form_lamp({1.5, 1.2, 2}, arm);
    s.tween(arm, P::Translation, run, constant({-2, 0, 0}), constant({2, 0.5, 0}));
    s.tween(lamp, P::Translation, run, far ? constant({0.6, 0.48, 0.64}) : constant({1.5, 1.2, 2}), far ? constant({-0.6, 0.48, 0.64}) : constant({-1.5, 1.2, 2}));
    const auto paint = s.form_paint(form, {0, 0, 1}, hand);
    // Red is 1/2 + q / 2.
    s.form_light(paint, lamp, s.stop_list({{0, {1, 0, 0}}, {1, {0, 0, 0}}}), 0, 2);
    s.paint_with(card, true, paint, S::PaintUnit::User, std::array<double, 6>{1 / 1.6, 0, 0, 1 / 1.6, 0, 0});
    const auto built = build(s);
    ASSERT_TRUE(built);
    ir::Diagnostics d;
    const auto opened = scene::OpenedScene::open(built->file, d);
    ASSERT_TRUE(opened) << messages(d);
    const auto frames = drawn(s, 2);
    ASSERT_EQ(frames.size(), 2u);
    for (std::size_t f = 0; f < 2; ++f) {
      const auto now = opened->evaluator().evaluate(std::int64_t(f) * s.frame);
      const auto &w = now.nodes[hand].world, &l = now.nodes[lamp].world, &over = now.nodes[arm].world;
      const double unit = 1.5, mx = w[0] * 0.25 + w[12], my = w[1] * 0.25 + w[13];
      const std::array<double, 3> way{now.nodes[lamp].properties[std::size_t(P::Translation)][0], 0.48, 0.64};
      EXPECT_NEAR(over[13], f ? 0.25 : 0, 1e-9);
      for (const auto& [dx, dy] : {std::pair{0., 0.}, {0.5, 0.3}, {-0.6, 0.2}, {0.1, -0.7}}) {
        // The middle of the pixel that `at` takes.
        const double px = (std::floor(160 + (mx + dx) * 22.5) + 0.5 - 160) / 22.5, py = (90 - std::floor(90 - (my + dy) * 22.5) - 0.5) / 22.5;
        const double u = (px - mx) / unit, v = (py - my) / unit, z = std::sqrt(0.64 - u * u - v * v);
        std::array<double, 3> to{(l[12] - px) / unit, (l[13] - py) / unit, 2 / unit - z};
        if (far) to = way;
        const double size = far ? 1 : std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
        const double q = (u * to[0] + v * to[1] + z * to[2]) / 0.8 / size;
        EXPECT_NEAR(frames[f].at(mx + dx, my + dy)[0], 0.5 + 0.5 * q, 0.01) << far << ", frame " << f << ": " << dx << ' ' << dy;
      }
    }
  }
}

TEST(PackageGroups, OpacityFadesWholeWhatIsolatesAndEachDrawOfTheRest) {
  Art s;
  for (const bool isolate : {true, false}) {
    const auto g = s.group_at(0, isolate ? -3 : 3);
    s.square(g, {1, 0, 0}, -0.5), s.square(g, {0, 0, 1}, 0.5);
    s.base(g, P::Opacity, constant({0.5}));
    s.node(g).isolate = isolate;
  }
  const Pixels p = drawn(s)[0];
  expect(p, -3, {0, 0, 0.5, 0.5}, "blue over red, as one");
  expect(p, 3, {0.25, 0, 0.5, 0.75}, "red through blue");
}

TEST(PackageGroups, AMaskMovesAndAFadeEnds) {
  Art s;
  const auto g = s.group();
  s.square(g, {1, 1, 1}, 0, 1, 3);
  const auto mask = s.part(s.group(g), S::Part::Mask);
  s.square(mask, {0, 0, 0});
  s.t().root = s.frames(4);
  s.tween(mask, P::Translation, s.t().root, constant({0, 0, 0}), constant({4, 0, 0}));  // frame f at f
  const auto h = s.group_at(0, -5);
  s.square(h, {1, 0, 0});
  s.tween(h, P::LayerOpacity, s.t().root, constant({1}), constant({0}));
  const auto frames = drawn(s, 4);
  ASSERT_EQ(frames.size(), 4u);
  for (int f = 0; f < 4; ++f) {
    const std::string what = "frame " + std::to_string(f);
    if (f < 3) expect(frames[std::size_t(f)], f, {1, 1, 1, 1}, what.c_str());
    if (f > 0) expect(frames[std::size_t(f)], f - 1.2, {0, 0, 0, 0}, what.c_str());
    const double left = 1 - f / 4.0;
    expect(frames[std::size_t(f)], -5, {left, 0, 0, left}, what.c_str());
  }
}

// The shadow of a square moves with it, tinted and faded by half; a blur in place is its source, blurred.
TEST(PackagePictures, AShadowFollowsItsSourceAndABlurInPlaceShowsItAlone) {
  Art s;
  const auto stage = s.group();
  const auto shadow = s.whole_picture(stage, 0, 0.5);
  const auto walker = s.group_at(stage, -4);
  s.square(walker, {1, 0, 0});
  s.paint_with(shadow, true, s.soft_picture(walker, {0.2, 0.2}, true), S::PaintUnit::User, std::array<double, 6>{1, 0, 0, 1, 3, 0});
  s.base(shadow, P::FillColor, constant({0, 0, 1}));
  s.t().root = s.frames(2);
  s.tween(walker, P::Translation, s.t().root, constant({-4, 0, 0}), constant({-3, 0, 0}));
  const auto badge = s.group_at(stage, 5);
  const auto ink = s.part(s.square(badge, {0, 1, 0}), S::Part::Source);
  s.whole_picture(badge, s.soft_picture(ink, {0.2, 0.2}));
  const auto frames = drawn(s, 2);
  ASSERT_EQ(frames.size(), 2u);
  expect(frames[0], -4, {1, 0, 0, 1}, "the walker");
  expect(frames[0], -1, {0, 0, 0.5, 0.5}, "its shadow, three to the right");
  EXPECT_NEAR(frames[0].at(-2 + 1.0 / 45)[3], 0.25, 0.03) << "the shadow's edge";
  expect(frames[1], -0.5, {0, 0, 0.5, 0.5}, "its shadow a frame on");
  expect(frames[0], 5, {0, 1, 0, 1}, "the badge");
  EXPECT_NEAR(frames[0].at(4 + 1.0 / 45)[1], 0.5, 0.06) << "the badge's edge";
}

}  // namespace
}  // namespace palladion::render::coverage2d
