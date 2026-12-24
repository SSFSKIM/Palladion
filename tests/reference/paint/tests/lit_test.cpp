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

}  // namespace
}  // namespace palladion::reference
