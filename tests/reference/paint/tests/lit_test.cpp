// Paints on a drawing at rest, the light of a field and of a form, from a package: pixels worked out by hand from the
// definition pages. A box from (-1, -1) to (1, 1) of its own coordinates, 67.5 pixels to the unit.
#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

#include "../../../../cpp/eval/tests/scene_build.h"
#include "palladion/reference/flat_frame.h"
#include "palladion/reference/picture.h"

namespace palladion::reference {
namespace {

using namespace eval::test;
using P = S::PropertyId;
using Six = std::array<double, 6>;
constexpr double kUnit = 3 * 180 / 8.0;

struct Box {
  Package s;
  std::uint32_t node;
  Box() {
    node = s.path(0, unit_square());
    s.base(node, P::Scale, constant({3, 3, 1}));
    s.base(node, P::Opacity, constant({1}));
    s.base(node, P::FillOpacity, constant({1}));
    s.base(node, P::StrokeOpacity, constant({0}));
  }
  std::uint32_t dark_to_light() { return s.stop_list({{0, {0, 0, 0}}, {1, {1, 1, 1}}}); }
  /// A net whose corners are now at `now`, x and y of each.
  std::uint32_t net(std::vector<float> rest, std::vector<double> now, std::vector<std::uint32_t> triangles) {
    const eval::E one = s.b.constant(1), zero = s.b.constant(0);
    std::vector<double> columns;  // all x, then all y
    for (std::size_t k = 0; k < now.size(); ++k) columns.push_back(now[k < now.size() / 2 ? 2 * k : 2 * k - now.size() + 1]);
    return s.rest_mesh(std::move(rest), std::move(triangles), {{linear_data(std::uint32_t(now.size() / 2), columns), {one, zero, zero, one}}});
  }
  FlatFrame draw() {
    s.t().root = s.frames(4);
    const auto built = build(s);
    if (!built) return {};
    ir::Diagnostics d;
    const auto e = eval::SceneEvaluator::create(*built->container, d);
    EXPECT_TRUE(e) << messages(d);
    return e ? draw_flat(*built->container, *e, 0, {}, 320, 180, 0.25, nullptr, 4) : FlatFrame{};
  }
};
/// The red of the pixel that holds a point of the box, and that pixel's centre.
struct At {
  double v, x, y;
};
At at(const FlatFrame& f, double x, double y) {
  if (f.rgb.empty()) return {NAN, x, y};
  const int i = int(160 + kUnit * x), j = int(90 - kUnit * y);
  return {double(f.rgb[std::size_t(j * f.width + i) * 3]), (i + 0.5 - 160) / kUnit, (90 - j - 0.5) / kUnit};
}
/// What is lit, white on black, in square units, and its middle.
struct Spot {
  double area = 0;
  P2 middle;
};
Spot spot(const FlatFrame& f) {
  Spot s;
  for (int j = 0; j < f.height; ++j)
    for (int i = 0; i < f.width; ++i) {
      const double v = double(f.rgb[std::size_t(j * f.width + i) * 3]);
      s.area += v;
      s.middle = s.middle + v * P2{i + 0.5, j + 0.5};
    }
  s.middle = (1 / s.area) * s.middle;
  return {s.area / (kUnit * kUnit), {(s.middle.x - 160) / kUnit, (90 - s.middle.y) / kUnit}};
}

TEST(AtRest, APaintBendsWithItsNetAndTheLaterTriangleCounts) {
  Box c;
  // The square at rest, twice as wide now and leaning; and over its right part a piece whose corners were all at its left end.
  const auto bent = c.net({-1, -1, 1, -1, 1, 1, -1, 1, -1, -1, -1, 0, -1, 1}, {-2.5, -1, 1.5, -1, 2.5, 1, -1.5, 1, 0.5, -3, 9, -3, 0.5, 9},
                          {0, 1, 2, 0, 2, 3, 4, 5, 6});
  c.s.lies_on(c.node, bent);
  c.s.paint_with(c.node, true, c.s.gradient<S::LinearGradientT>(c.dark_to_light(), {0, 0, 0}, {1, 0, 0}), S::PaintUnit::Rest, Six{2, 0, 0, 2, -1, 0});
  const FlatFrame f = c.draw();
  for (const auto [x, y] : {std::pair(-0.9, 0.8), std::pair(-0.2, -0.7), std::pair(0.3, 0.1)}) {
    const At p = at(f, x, y);
    EXPECT_NEAR(p.v, ((p.x - 0.5 * p.y) / 2 + 1) / 2, 1e-5) << x << " " << y;  // now = (2 x + y / 2, y) of the rest
  }
  EXPECT_NEAR(at(f, 0.8, 0.3).v, 0, 1e-6);
}

TEST(AtRest, AnImageOfSquares) {
  Box b;
  const auto net = b.net({0, 0, 1, 0, 1, 1, 0, 1}, {1, -1, 1, 1, -1, 1, -1, -1}, {0, 1, 2, 0, 2, 3});  // a quarter of a turn
  b.s.lies_on(b.node, net);
  const auto image = b.s.image_paint(image_data(2, 2, {0, 0, 0, 255, 51, 51, 51, 255, 102, 102, 102, 255, 204, 204, 204, 255}));
  b.s.pkg->composition->nodes[image]->kind.AsImagePaint()->pixelated = true;
  b.s.paint_with(b.node, true, image, S::PaintUnit::Rest);
  const FlatFrame f = b.draw();
  // Its bottom row, 102 and 204, stood along the bottom at rest and stands on the right now, from the bottom up.
  EXPECT_NEAR(at(f, 0.5, -0.5).v, 0.4, 1e-5);
  EXPECT_NEAR(at(f, 0.5, 0.5).v, 0.8, 1e-5);
  EXPECT_NEAR(at(f, -0.5, -0.5).v, 0, 1e-5);
  EXPECT_NEAR(at(f, -0.5, 0.5).v, 0.2, 1e-5);
}

TEST(AtRest, AnEdgesGrain) {
  // Black to the left of the drawing at rest and white to the right; it stands a quarter turned, so that is below and above now.
  Box b;
  const auto e = b.s.edge(0.4);
  auto& edge = b.s.edge_with(b.node, e);
  edge.grain = std::make_unique<S::PaintUseT>();
  edge.grain->node = b.s.image_paint(image_data(2, 1, {0, 0, 0, 255, 255, 255, 255, 255}));
  edge.grain->place = std::make_unique<S::Affine2d>(flatbuffers::span<const double, 6>(Six{0.02, 0, 0, 2, -0.01, -1}));
  b.s.base(e, P::Grain, constant({1}));
  b.s.lies_on(b.node, b.net({-1, -1, 1, -1, 1, 1, -1, 1}, {1, -1, 1, 1, -1, 1, -1, -1}, {0, 1, 2, 0, 2, 3}));
  const FlatFrame f = b.draw();
  // All of the edge's 0.4 shows where the grain is black, none of it where it is white.
  EXPECT_NEAR(at(f, 1.15, -0.5).v, 1, 1e-6);
  EXPECT_NEAR(at(f, 1.25, -0.5).v, 0, 1e-6);
  EXPECT_NEAR(at(f, 0.85, 0.5).v, 0, 1e-6);
  EXPECT_NEAR(at(f, 0.75, 0.5).v, 1, 1e-6);
}

/// Numbers whose spline is a x + b y + c over the middle of (0, 0) to (2, 2), -10 to 10 for 0 to 1.
std::vector<std::uint8_t> slope(double a, double b, double c) {
  std::vector<std::uint16_t> v;
  for (int j = 0; j < 16; ++j)
    for (int i = 0; i < 16; ++i) v.push_back(std::uint16_t(std::lround((a * (i + 0.5) / 8 + b * (2 - (j + 0.5) / 8) + c + 10) / 20 * 65535)));
  return number_data(16, 16, 1, v);
}

TEST(Lit, AFieldBetweenTwoLamps) {
  for (const bool keeps : {true, false}) {
    Box b;
    const auto field = b.s.field_paint(b.dark_to_light(), {2, 2});
    b.s.pkg->composition->nodes[field]->kind.AsFieldPaint()->keeps_width = keeps;
    b.s.field_set(field, slope(1, 0, -1), {-10, 10}, 0.5);
    b.s.field_set(field, slope(0, 1, -1), {-10, 10}, 0.5);
    b.s.base(field, P::FieldSoftness, constant({0.8}));
    b.s.base(field, P::FieldOffset, constant({0.1}));
    b.s.paint_with(b.node, true, field, S::PaintUnit::User, Six{1, 0, 0, 1, -1, -1});
    const FlatFrame f = b.draw();
    const double wide = 0.8 * (keeps ? (std::sqrt(0.5) + 0x1p-10) / (1 + 0x1p-10) : 1);
    for (const auto [x, y] : {std::pair(0.1, -0.2), std::pair(-0.3, 0.2), std::pair(0.0, 0.05), std::pair(0.8, 0.8), std::pair(-0.8, -0.6)}) {
      const At p = at(f, x, y);
      EXPECT_NEAR(p.v, std::clamp((0.5 * p.x + 0.5 * p.y + 0.1) / wide + 0.5, 0.0, 1.0), 6e-4) << x << " " << y << " " << keeps;
    }
  }
}

// A form at rest: its picture of heights goes through the use's place once, and then through the net. The heights rise to the
// right and the light comes from the left, but within a cell of the picture's sides they are level and take none.
TEST(Lit, APictureOfHeightsAtRest) {
  Box b;
  std::vector<std::uint16_t> v;
  for (int j = 0; j < 16; ++j)
    for (int i = 0; i < 16; ++i) v.push_back(std::uint16_t(i < 8 ? 2000 * i : 14000 + 1000 * (i - 7)));
  S::FormPieceT piece;
  piece.shape = S::FormShape::Picture;
  piece.picture = std::make_unique<S::ResourceRef>(b.s.ref(number_data(16, 16, 1, v)));
  piece.width = piece.height = 1;
  piece.high = 65.535 / 16;  // 1000 a cell is a slope of 1
  const auto n = [&](double w) { return b.s.b.constant(w).id; };
  const auto form = b.s.form({n(0), n(0), n(0), n(0)}, {piece});
  const auto paint = b.s.form_paint(form, {0, 0, 0});
  // Lit where the slope is above 3/4.
  b.s.form_light(paint, b.s.form_lamp({-1, 0, 0}, 0, S::FormLampKind::Far), b.s.stop_list({{0, {1, 1, 1}}, {0.5, {1, 1, 1}}, {0.5, {0, 0, 0}, 0}}), 0.6);
  // At rest it fills (-1, -1) to (1, 1), and the drawing is half as wide now: a cell is 1/16.
  b.s.paint_with(b.node, true, paint, S::PaintUnit::Rest, Six{2, 0, 0, 2, -1, -1});
  b.s.lies_on(b.node, b.net({-1, -1, 1, -1, 1, 1, -1, 1}, {-0.5, -1, 0.5, -1, 0.5, 1, -0.5, 1}, {0, 1, 2, 0, 2, 3}));
  const FlatFrame f = b.draw();
  EXPECT_NEAR(at(f, -0.25, 0.3).v, 1, 1e-6);
  EXPECT_NEAR(at(f, 0.25, 0.3).v, 1, 1e-6);
  EXPECT_NEAR(at(f, 0.48, 0.3).v, 0, 1e-6);
  EXPECT_NEAR(at(f, -0.48, 0.3).v, 0, 1e-6);
  EXPECT_NEAR(at(f, 0.42, 0.3).v, 1, 1e-6);
}

TEST(Lit, StrokesOnATriangleThatHadNoAreaAreNamed) {
  Box b;
  const auto n = [&](double w) { return b.s.b.constant(w).id; };
  const auto paint = b.s.form_paint(b.s.form({n(0), n(0), n(0), n(1)}, {S::FormPieceT{}}), {0, 0, 0});
  auto& t = *b.s.pkg->composition->nodes[paint]->kind.AsFormPaint();
  t.strokes = std::make_unique<S::PaintUseT>();
  t.strokes->node = b.s.image_paint(image_data(1, 1, {255, 192, 128, 255}));
  t.stroke_reach = 0.25, t.stroke_share = 1;
  b.s.form_light(paint, b.s.form_lamp({0, 0, 2}, 0, S::FormLampKind::Far), b.dark_to_light(), 1.6);
  b.s.paint_with(b.node, true, paint, S::PaintUnit::Rest);
  b.s.lies_on(b.node, b.net({-1, -1, 0, -1, 1, -1}, {-3, -3, 9, -3, -3, 9}, {0, 1, 2}));
  EXPECT_THROW(b.draw(), Refused);
}

// Two lights that are as strong everywhere, over a paint of each kind: a laid one that takes the surface's colour, then an
// added one.
TEST(Lit, LightOnAGradientAnImageAndAField) {
  const auto light = [](double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
  const auto code = [](double v) { return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055; };
  for (const int kind : {0, 1, 2, 3, 4}) {  // a gradient, one that is clear in part, squares of an image, a field, a gradient at rest
    Box b;
    const auto n = [&](double v) { return b.s.b.constant(v).id; };
    const auto paint = b.s.form_paint(b.s.form({n(0), n(0), n(0), n(1)}, {S::FormPieceT{}}), {1, 0, 1});
    const auto lamp = b.s.form_lamp({0, 0, 1}, 0, S::FormLampKind::Far);
    b.s.base(lamp, P::FillColor, constant({0.8, 0.8, 0.8}));
    b.s.base(paint, P::Shade, constant({0.7, 0.7, 0.7}));
    b.s.base(paint, P::Opacity, constant({0.9}));
    const auto all = [&](double alpha) { return b.s.stop_list({{0, {0, 0, 0}, alpha}, {1, {0, 0, 0}, alpha}}); };  // whose black doesn't count
    for (const bool add : {false, true}) {
      auto& l = *b.s.pkg->composition->nodes[b.s.form_light(paint, lamp, all(add ? 0.25 : 0.5))]->kind.AsFormLight();
      l.on_base = true, l.add = add, l.strength = 1.5, l.power = 2, l.sheen = 0.1;
    }
    auto& t = *b.s.pkg->composition->nodes[paint]->kind.AsFormPaint();
    t.shade_sheen = 0.2;
    t.base = std::make_unique<S::PaintUseT>();
    const auto place = [&](Six m) { t.base->place = std::make_unique<S::Affine2d>(flatbuffers::span<const double, 6>(m)); };
    if (kind == 2) {
      t.base->node = b.s.image_paint(image_data(2, 1, {51, 0, 0, 255, 204, 0, 0, 255}));
      b.s.pkg->composition->nodes[t.base->node]->kind.AsImagePaint()->pixelated = true;
      place({2, 0, 0, 2, -1, -1});
    } else if (kind == 3) {
      t.base->node = b.s.field_paint(b.dark_to_light(), {2, 2});
      b.s.field_set(t.base->node, slope(1, 0, -1), {-10, 10});  // x
      b.s.base(t.base->node, P::FieldSoftness, constant({2}));
      place({1, 0, 0, 1, -1, -1});
    } else {
      const auto stops = kind == 1 ? b.s.stop_list({{0, {0, 0, 0}, 0.2}, {1, {1, 1, 1}, 1}}) : b.dark_to_light();
      t.base->node = b.s.gradient<S::LinearGradientT>(stops, {0, 0, 0}, {1, 0, 0});
      place({2, 0, 0, 2, -1, 0});
    }
    if (kind == 4) {
      // Black at the left and white at the right at rest, which is a quarter turned now: from the bottom up.
      t.base->unit = S::PaintUnit::Rest;
      b.s.lies_on(b.node, b.net({-1, -1, 1, -1, 1, 1, -1, 1}, {1, -1, 1, 1, -1, 1, -1, -1}, {0, 1, 2, 0, 2, 3}));
    }
    b.s.paint_with(b.node, true, paint, kind == 4 ? S::PaintUnit::Rest : S::PaintUnit::User);
    const FlatFrame f = b.draw();
    for (const auto [x, y] : {std::pair(-0.7, 0.1), std::pair(-0.45, -0.6), std::pair(0.2, 0.5), std::pair(0.6, -0.3)}) {
      const At p = at(f, x, y);
      const double own = kind == 2 ? (p.x < 0 ? 0.2 : 0.8) : ((kind == 4 ? p.y : p.x) + 1) / 2;
      const double cover = 0.9 * (kind == 1 ? 0.2 + 0.8 * own : 1), c = light(own), bright = (kind == 2 ? 0.2126 : 1) * c;
      const double s = std::pow(std::min(1.0, 20 * bright), 2);
      const double shade = code(std::min(1.0, light(0.7) * (c + 0.2 * s))), lit = code(std::min(1.0, 1.5 * std::pow(light(0.8), 2) * (c + 0.1 * s)));
      EXPECT_NEAR(p.v, cover * std::min(1.0, 0.5 * (shade + lit) + 0.25 * lit), 1.2e-3) << kind << " " << x << " " << y;
    }
  }
}

// Light that is added is held to what the paint covers once, after the last: one laid over it still sees what passed.
TEST(Lit, AddedLightStaysWithinThePaint) {
  Box b;
  const auto n = [&](double v) { return b.s.b.constant(v).id; };
  const auto paint = b.s.form_paint(b.s.form({n(0), n(0), n(0), n(1)}, {S::FormPieceT{}}), {0.6, 0.6, 0.6});
  b.s.base(paint, P::Opacity, constant({0.5}));
  const auto lamp = b.s.form_lamp({0, 0, 1}, 0, S::FormLampKind::Far);
  const auto lay = [&](double c, double alpha, bool add) {
    const auto l = b.s.form_light(paint, lamp, b.s.stop_list({{0, {c, c, c}, alpha}, {1, {c, c, c}, alpha}}));
    b.s.pkg->composition->nodes[l]->kind.AsFormLight()->add = add;
  };
  lay(1, 0.9, true);
  lay(0, 0.4, false);
  b.s.paint_with(b.node, true, paint);
  // 0.3 + 0.9 = 1.2 at the alpha 0.5; then 0.72 at 0.7.
  EXPECT_NEAR(at(b.draw(), 0.3, 0.3).v, 0.7, 1e-6);
}

TEST(Lit, APoolOnTheGroundEndsAtTheHorizon) {
  Box b;
  const auto n = [&](double v) { return b.s.b.constant(v).id; };
  S::FormPieceT plane;
  plane.shape = S::FormShape::Plane, plane.to = 1;
  // 0.8 y + 0.6 z = 0.22, eye at (0.25, -1, 2), horizon y = 0.5.
  const auto form = b.s.form({n(0), n(0.8), n(0.6), n(-0.22), n(0.25), n(-1), n(0.5), n(0)}, {plane});
  const auto paint = b.s.form_paint(form, {0, 0, 0});
  // The ray through the pixel centre (0.6, 0.2) meets the ground at (0.5125, -0.1, 0.5).
  // One unit along the normal from there, in the frame's units.
  const auto lamp = b.s.form_lamp({3 * 0.5125, 3 * 0.7, 3 * 1.1});
  b.s.base(lamp, P::LampReach, constant({3}));
  b.s.form_light(paint, lamp, b.s.stop_list({{0, {1, 1, 1}}}));
  b.s.paint_with(b.node, true, paint);
  const FlatFrame f = b.draw();
  EXPECT_NEAR(at(f, 0.6, 0.2).v, 0.5, 1e-3);
  EXPECT_NEAR(at(f, 0.6, 0.8).v, 0, 1e-6);
}

TEST(Lit, LightThroughASheetIsNamedRatherThanDrawnAsTheBareLamp) {
  Box b;
  const auto z = b.s.b.constant(0).id, one = b.s.b.constant(1).id;
  const auto paint = b.s.form_paint(b.s.form({z, z, z, one}, {S::FormPieceT{}}), {0, 0, 0});
  const auto lamp = b.s.form_lamp({0, 0, 6});
  b.s.form_light(paint, lamp, b.dark_to_light());
  b.s.paint_with(b.node, true, paint);
  S::FormPieceT plane;
  plane.shape = S::FormShape::Plane, plane.to = 1;
  auto& c = b.s.cast(paint, b.node);
  c.stands = b.s.form({z, z, one, b.s.b.constant(-1).id, one, z, z, z, z, one, z, z, z, z, z, one, one, z, z, z}, {plane});
  c.lamp = lamp, c.inverse = true;
  c.picture = b.s.soft_picture(b.node, {0.1, 0.1}, true);
  EXPECT_THROW(b.draw(), Refused);
}

TEST(Lit, ABallUnderAFarLampAndANearOne) {
  const auto ball = [](Box& b) {
    S::FormPieceT piece;
    const auto n = [&](double v) { return b.s.b.constant(v).id; };
    return b.s.form({n(0.1), n(-0.1), n(0.3), n(0.5)}, {piece});
  };
  {
    // Lit where its normal is less than a certain angle from the viewer: a disc of 0.6 of its radius.
    Box b;
    const auto paint = b.s.form_paint(ball(b), {0, 0, 0});
    b.s.form_light(paint, b.s.form_lamp({0, 0, 2}, 0, S::FormLampKind::Far), b.s.stop_list({{0, {1, 1, 1}}, {0.5, {1, 1, 1}}, {0.5, {0, 0, 0}, 0}}), 1.6);
    b.s.paint_with(b.node, true, paint);
    const Spot s = spot(b.draw());
    EXPECT_NEAR(s.area, std::numbers::pi * 0.09, 1e-4);
    EXPECT_NEAR(s.middle.x, 0.1, 1e-4);
    EXPECT_NEAR(s.middle.y, -0.1, 1e-4);
  }
  {
    // Every place of it reads the light of the one 0.25 to its right and 0.125984 above.
    Box b;
    const auto paint = b.s.form_paint(ball(b), {0, 0, 0});
    auto& t = *b.s.pkg->composition->nodes[paint]->kind.AsFormPaint();
    t.strokes = std::make_unique<S::PaintUseT>();
    t.strokes->node = b.s.image_paint(image_data(1, 1, {255, 192, 128, 255}));
    t.stroke_reach = 0.25, t.stroke_share = 1;
    b.s.form_light(paint, b.s.form_lamp({0, 0, 2}, 0, S::FormLampKind::Far), b.s.stop_list({{0, {1, 1, 1}}, {0.5, {1, 1, 1}}, {0.5, {0, 0, 0}, 0}}), 1.6);
    b.s.paint_with(b.node, true, paint);
    const Spot s = spot(b.draw());
    // One middle a pixel, so whole pixels.
    EXPECT_NEAR(s.area, std::numbers::pi * 0.09, 0.01);
    EXPECT_NEAR(s.middle.x, -0.15, 5e-3);
    EXPECT_NEAR(s.middle.y, -0.1 - 0.25 * 64 / 127, 5e-3);
  }
  {
    // Right under the lamp, 1.2 over the ball's front, a light that reaches 1.2 has half its strength.
    Box b;
    const auto paint = b.s.form_paint(ball(b), {0, 0, 0});
    const auto lamp = b.s.form_lamp({0.3, -0.3, 6});  // of the frame, three times the box's units
    b.s.base(lamp, P::LampReach, constant({3.6}));
    b.s.form_light(paint, lamp, b.s.stop_list({{0, {1, 1, 1}}}), 0, 1);
    b.s.paint_with(b.node, true, paint);
    const At p = at(b.draw(), 0.1, -0.1);
    EXPECT_NEAR(p.v, 0.5, 1e-3);
  }
}

// ---- the shadow of one part on another --------------------------------------------------------------------
// A white light on a black form that is flat at height 0, and one capsule that takes it away.
struct Shaded : Box {
  std::uint32_t paint, lamp, light, by;
  S::FormPaintT& form_of() { return *s.pkg->composition->nodes[paint]->kind.AsFormPaint(); }
  std::uint32_t n(double v) { return s.b.constant(v).id; }
  /// `from_lamp`: a direction, or a place in the box's units. The caster's node lies as `place`, x and y scaled, its origin.
  Shaded(std::array<double, 3> from_lamp, S::FormLampKind kind, std::array<double, 4> from, std::array<double, 4> to, double flat = 1,
         std::array<double, 2> scale = {1, 1}, std::array<double, 3> origin = {0, 0, 0}, double shadowed = 1) {
    S::FormPieceT flat_one;
    flat_one.shape = S::FormShape::Swell;
    paint = s.form_paint(s.form({n(0), n(0), n(0), n(1)}, {flat_one}), {0, 0, 0});
    for (double& v : from_lamp) v *= 3;
    lamp = s.form_lamp(from_lamp, 0, kind);
    light = s.form_light(paint, lamp, s.stop_list({{0, {1, 1, 1}}, {1, {1, 1, 1}}}));
    s.base(light, P::LightShadowed, constant({shadowed}));
    s.paint_with(node, true, paint);
    S::FormPieceT body;
    body.to = 1, body.flat = flat;
    std::vector<std::uint32_t> marks;
    for (const auto& m : {from, to})
      for (const double v : m) marks.push_back(n(v));
    by = s.group();
    s.base(by, P::Scale, constant({3 * scale[0], 3 * scale[1], 1}));
    s.base(by, P::Translation, constant({3 * origin[0], 3 * origin[1], 3 * origin[2]}));
    s.cast(paint, by, s.form(marks, {body}));
  }
  /// What is taken of the light, in square units, and its middle.
  Spot shade() {
    FlatFrame f = draw();
    for (int j = 0; j < f.height; ++j)
      for (int i = 0; i < f.width; ++i) {
        float& v = f.rgb[std::size_t(j * f.width + i) * 3];
        v = std::max(std::fabs(i + 0.5 - 160), std::fabs(j + 0.5 - 90)) < 66 ? 1 - v : 0;
      }
    return spot(f);
  }
};
constexpr auto kFar = S::FormLampKind::Far, kNear = S::FormLampKind::Near;

TEST(Shadows, ABallsHardShadowHasItsPlaceAndSize) {
  const auto is = [](Shaded&& b, double area, P2 middle, const char* what, double close = 2e-4) {
    const Spot s = b.shade();
    EXPECT_NEAR(s.area, area, close) << what;
    EXPECT_NEAR(s.middle.x, middle.x, close) << what;
    EXPECT_NEAR(s.middle.y, middle.y, close) << what;
  };
  constexpr double pi = std::numbers::pi;
  {
    const std::array<double, 4> ball{0, 0, 0.5, 0.2};
    is({{0, 0, 1}, kFar, ball, ball, 1, {2, 0.5}, {0.3, -0.1, 0}}, pi * 0.04, {0.3, -0.1}, "squashed, under a lamp straight above it");
  }
  const std::array<double, 4> ball{0.2, -0.1, 0.3, 0.2};
  is({{1, 0, 1}, kFar, ball, ball, 0.5}, pi * 0.2 * std::hypot(0.2, 0.1), {-0.1, -0.1}, "a flat one under a slanting light");
  {
    // As high over the form as its node, its own height and `raise` say, less the lift.
    Shaded b{{1, 0, 1}, kFar, ball, ball, 0.5, {1, 1}, {0, 0, 0.1}};
    b.form_of().casters[0]->raise = 0.15;
    b.form_of().shadow_lift = 0.05;
    is(std::move(b), pi * 0.2 * std::hypot(0.2, 0.1), {-0.3, -0.1}, "raised");
  }
  {
    const std::array<double, 4> under{0.2, 0, 0.4, 0.2};
    is({{0.2, 0, 1}, kNear, under, under}, pi * 0.125, {0.2, 0}, "a cone from a near lamp");  // sin 1/3, tan sqrt(1/8)
  }
  is({{0, 0, 1}, kFar, {-0.4, 0, 0.5, 0.2}, {0.4, 0, 0.9, 0.2}}, pi * 0.04 + 0.8 * 0.4, {0, 0}, "a limb from above");
  {
    // A lamp below a ball isn't shaded by it, nor one between the form and the ball.
    const std::array<double, 4> high{0, 0, 0.8, 0.2};
    EXPECT_NEAR((Shaded{{0, 0, -1}, kFar, high, high}.shade().area), 0, 1e-6);
    EXPECT_NEAR((Shaded{{0, 0, 0.5}, kNear, high, high}.shade().area), 0, 1e-6);
  }
}

TEST(Shadows, HowMuchOfTheLightIsTaken) {
  {
    // Its edge, the way from the form to its middle where it is round, and how much of it is there.
    Shaded b{{0, 0, 1}, kFar, {-0.5, 0.1, 0.05, 0.3}, {0.5, 0.1, 0.05, 0.3}, 0.5, {1, 1}, {0, 0, 0}, 0.8};
    b.form_of().shadow_softness = 0.2;
    b.s.base(b.by, P::Opacity, constant({0.5}));
    const FlatFrame f = b.draw();
    for (const auto [x, y] : {std::pair(0.0, 0.1), std::pair(-0.2, 0.38), std::pair(0.3, -0.2), std::pair(0.4, 0.45), std::pair(0.7, 0.2)}) {
      const At p = at(f, x, y);
      const double d = std::hypot(std::max(std::fabs(p.x) - 0.5, 0.0), p.y - 0.1);
      EXPECT_NEAR(p.v, 1 - 0.8 * 0.5 * std::clamp((0.3 - d) / 0.2 + 0.5, 0.0, 1.0) * (0.05 / 0.5 / 0.2), 1e-4) << x << " " << y;
    }
  }
  {
    // One that is smaller than its edge is soft.
    const std::array<double, 4> ball{0, 0, 0.5, 0.05};
    Shaded b{{0, 0, 1}, kFar, ball, ball};
    b.form_of().shadow_softness = 0.2;
    const At p = at(b.draw(), 0.05, 0);
    EXPECT_NEAR(p.v, 1 - ((0.05 - std::hypot(p.x, p.y)) / 0.2 + 0.5) * 0.5, 1e-3);
  }
  {
    // It ends with the way across the picture to where the light leaves the ball.
    const std::array<double, 4> ball{0.4, 0, 0.5, 0.3};
    Shaded b{{1, 0, 1}, kFar, ball, ball};
    b.form_of().shadow_reach = 0.4;
    const FlatFrame f = b.draw();
    for (const auto [x, y] : {std::pair(-0.1, 0.0), std::pair(-0.05, 0.1), std::pair(-0.2, 0.05)}) {
      const At p = at(f, x, y);
      const double along = (0.9 - p.x) / std::sqrt(2), d2 = p.y * p.y + (p.x + 0.1) * (p.x + 0.1) / 2, way = (along - std::sqrt(0.09 - d2)) / std::sqrt(2);
      EXPECT_NEAR(p.v, 1 - (0.4 - way) / 0.24, 1e-3) << x << " " << y;
    }
  }
}

TEST(Shadows, SofterTheFartherItLiesFromWhatThrowsIt) {
  const std::array<double, 4> ball{0.5, 0, 0.5, 0.2};
  Shaded b{{1, 0, 1}, kFar, ball, ball};
  b.form_of().shadow_softness = 0.05, b.form_of().shadow_spread = 0.5;
  const FlatFrame f = b.draw();
  for (const auto [x, y] : {std::pair(0.0, 0.0), std::pair(-0.2, 0.1), std::pair(0.2, 0.15), std::pair(0.1, -0.2)}) {
    const At p = at(f, x, y);
    // The way goes to the ball's nearest by `along`, half of whose square is across the picture.
    const double along = (1 - p.x) / std::sqrt(2), d = std::hypot(p.y, p.x / std::sqrt(2)), w = 0.05 + 0.5 * along / std::sqrt(2);
    EXPECT_NEAR(p.v, 1 - std::clamp((0.2 - d) / w + 0.5, 0.0, 1.0), 1e-3) << x << " " << y;
  }
}

TEST(Shadows, ALampIsLetByWhatItTouches) {
  // Straight over a ball's middle: none of its shadow a radius away, all of it from three on.
  const std::array<double, 4> ball{0, 0, 0.5, 0.2};
  for (const auto [away, much] : {std::pair(0.15, 0.0), std::pair(0.4, 0.375), std::pair(0.7, 1.0)}) {
    Shaded b{{0, 0, 0.5 + away}, kNear, ball, ball};
    EXPECT_NEAR(at(b.draw(), 0, 0).v, 1 - much, 1e-3) << away;
  }
  // Of a limb whose near end the lamp stands on, the far one goes on.
  Shaded b{{0.4, 0, 0.5}, kNear, {-0.1, 0, 0.25, 0.2}, {0.4, 0, 0.5, 0.2}};
  EXPECT_NEAR(at(b.draw(), -0.6, 0.05).v, 1 - ((0.25 + 0.0625) / 0.04 - 1) / 8, 1e-6);
}

TEST(Shadows, WhatTheyTakeTogether) {
  // Two that lie on one another, of which 0.6 and a filled path's 0.5 of 0.8 are there.
  const std::array<double, 4> ball{0, 0, 0.5, 0.3};
  Shaded b{{0, 0, 1}, kFar, ball, ball};
  b.s.base(b.by, P::Opacity, constant({0.6}));
  const auto other = b.s.path(0, unit_square());
  b.s.base(other, P::Scale, constant({3, 3, 1}));
  b.s.base(other, P::Opacity, constant({0.5}));
  b.s.base(other, P::FillOpacity, constant({0.8}));
  b.s.base(other, P::StrokeOpacity, constant({0}));
  b.s.base(other, P::FillColor, constant({0, 0, 0}));
  b.s.base(other, P::ZIndex, constant({-1}));
  S::FormPieceT body;
  std::vector<std::uint32_t> marks;
  for (const double v : ball) marks.push_back(b.n(v));
  b.s.cast(b.paint, other, b.s.form(marks, {body})).filled = true;
  EXPECT_NEAR(at(b.draw(), 0, 0).v, 1 - (1 - 0.4 * 0.6), 1e-4);
}

TEST(Shadows, WithStrokesTheirShareOfTheWayToTheirMiddle) {
  const std::array<double, 4> ball{0.1, -0.1, 0.5, 0.3};
  for (const double share : {0.0, 0.5, 0.8}) {
    Shaded b{{0, 0, 1}, kFar, ball, ball};
    auto& t = b.form_of();
    t.strokes = std::make_unique<S::PaintUseT>();
    t.strokes->node = b.s.image_paint(image_data(1, 1, {255, 192, 128, 255}));
    t.stroke_reach = 0.25, t.stroke_share = share;
    const Spot s = b.shade();
    EXPECT_NEAR(s.area, std::numbers::pi * 0.09, 0.01) << share;
    EXPECT_NEAR(s.middle.x, 0.1 - 0.25 * share, 5e-3) << share;
    EXPECT_NEAR(s.middle.y, -0.1 - 0.25 * share * 64 / 127, 5e-3) << share;
  }
}

// ---- borders that the strokes tear --------------------------------------------------------------------------
constexpr double kHairs = 191.0 / 255 - 0.5;  // of the strokes in these
double torn_over(double t, double torn, double strength) { return (t + strength * kHairs * std::max(1 - 4 * t * t, 0.0)) / (1 - 0.9 * torn); }
void with_strokes(Shaded& b, double torn, double grain) {
  auto& t = b.form_of();
  t.strokes = std::make_unique<S::PaintUseT>();
  t.strokes->node = b.s.image_paint(image_data(1, 1, {128, 128, 191, 255}));
  t.stroke_reach = 0.25, t.torn = torn;
  b.s.pkg->composition->nodes[b.light]->kind.AsFormLight()->grain = grain;
}

TEST(Torn, ALightsBorder) {
  const std::array<double, 4> nothing{0, 0, 0, -1};
  for (const double at_ : {0.8, 1.0, 1.2, 1.6})
    for (const double torn : {0.5, 1.0}) {
      Shaded b{{0, 0, 1}, kFar, nothing, nothing};
      with_strokes(b, torn, 0.4);
      b.light = b.s.form_light(b.paint, b.lamp, b.s.stop_list({{0, {0, 0, 0}}, {1, {1, 1, 1}}}), at_ + 2, 1);  // over the first; the lamp is as strong as its way is long, 3
      auto& l = *b.s.pkg->composition->nodes[b.light]->kind.AsFormLight();
      l.grain = 0.4;
      l.from = -4, l.to = 4;
      EXPECT_NEAR(at(b.draw(), 0.2, 0.2).v, std::clamp((torn_over(at_ - 1, torn, 0.4) + 4) / 8, 0.0, 1.0), 1e-5) << at_ << " " << torn;
    }
}

TEST(Torn, AShadowsBorder) {
  for (const double torn : {0.5, 1.0}) {
    Shaded b{{0, 0, 1}, kFar, {-0.5, 0.1, 0.5, 0.3}, {0.5, 0.1, 0.5, 0.3}, 1, {1, 1}, {0, 0, 0}, 0.8};
    b.form_of().shadow_softness = 0.2;
    b.s.base(b.by, P::Opacity, constant({0.6}));
    with_strokes(b, torn, 0.4);
    const FlatFrame f = b.draw();
    // Of this alone 0.6 is there, whatever of it counts.
    for (const double y : {0.1, 0.36, 0.395, 0.42, 0.45, 0.51}) {
      const At p = at(f, 0, y);
      const auto taken = [&](double up) { return 0.6 * std::clamp(torn_over(std::clamp((0.3 - up) / 0.2 + 0.5, 0.0, 1.0) - 0.5, torn, 0.4 * torn) + 0.5, 0.0, 1.0); };
      double mean = 0;  // over the pixel, a sixtieth of the box's unit
      for (int k = 0; k < 1000; ++k) mean += taken(std::fabs(p.y - 0.1 + ((k + 0.5) / 1000 - 0.5) / 66)) / 1000;
      EXPECT_NEAR(p.v, 1 - 0.8 * mean, 2e-3) << y << " " << torn;
    }
  }
}

}  // namespace
}  // namespace palladion::reference
