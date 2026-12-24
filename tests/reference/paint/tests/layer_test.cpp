// Layers that stand before the camera, from a package: where they are seen, worked out by hand and against the
// evaluator's own arithmetic, and how a frame of them is drawn.
#include <gtest/gtest.h>

#include <cmath>
#include <optional>
#include <random>

#include "../../../../cpp/eval/tests/scene_build.h"
#include "palladion/eval/world_layers.h"
#include "palladion/reference/flat_frame.h"
#include "standing.h"

namespace palladion::reference {
namespace {

using namespace eval::test;
using P = S::PropertyId;

double encoded(double v) { return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055; }
double decoded(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }

// ---- the arithmetic -----------------------------------------------------------------------------------------------

struct Pose {
  standing::Eye mine;
  std::optional<eval::SeeingCamera> theirs;
};
Pose pose(std::mt19937_64& r, bool turned, const Pose* like) {
  const auto in = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(r); };
  std::array<standing::V3, 3> m{{{1, 0, 0}, {0, 0, 1}, {0, -1, 0}}};  // right, up, back: level along +y
  const auto about = [&](std::size_t a, std::size_t b, double t) {
    const auto x = m[a], y = m[b];
    for (std::size_t k = 0; k < 3; ++k) m[a][k] = std::cos(t) * x[k] + std::sin(t) * y[k], m[b][k] = std::cos(t) * y[k] - std::sin(t) * x[k];
  };
  about(2, 0, in(-3, 3));
  about(1, 2, in(-1.2, 1.2));
  about(0, 1, in(-3, 3));
  Pose p;
  standing::Eye& e = p.mine;
  e.right = m[0], e.up = m[1], e.ahead = {-m[2][0], -m[2][1], -m[2][2]};
  if (!turned && like != nullptr) e.right = like->mine.right, e.up = like->mine.up, e.ahead = like->mine.ahead;
  e.at = {in(-3, 3), in(-3, 3), in(-3, 3)};
  const double fov = in(0.2, 1.2), turn = in(-3, 3);
  e.lens = 4 / std::tan(fov / 2);
  e.plane = 20;
  e.shift = {in(-1, 1), in(-1, 1)};
  e.zoom = in(0.7, 1.4);
  e.turn = {std::cos(turn), std::sin(turn)};
  e.frame = {e.zoom * e.turn.x, e.zoom * e.turn.y, -e.zoom * e.turn.y, e.zoom * e.turn.x, in(-3, 3), in(-3, 3)};
  e.stroke = in(0.5, 2);
  std::array<double, 16> world{};
  for (std::size_t k = 0; k < 3; ++k) world[k] = e.right[k], world[4 + k] = e.up[k], world[8 + k] = -e.ahead[k], world[12 + k] = e.at[k];
  world[15] = 1;
  std::string why;
  p.theirs = eval::SeeingCamera::of(world, fov, {e.shift.x, e.shift.y}, e.plane, 8, {e.frame, e.stroke}, why);
  EXPECT_TRUE(p.theirs) << why;
  return p;
}

TEST(Layers, TheirMapsAreTheEvaluators) {
  std::mt19937_64 r(7);
  const auto in = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(r); };
  int looked = 0;
  for (int k = 0; k < 4000; ++k) {
    const auto stands = std::array{S::Stands::World, S::Stands::World, S::Stands::Flat, S::Stands::Fixed}[std::size_t(k % 4)];
    const Pose then = pose(r, true, nullptr), now = pose(r, k % 3 != 0, &then);
    standing::Layers::Layout l;
    l.stands = stands;
    l.as_seen = k % 5 == 0;
    l.anchor = {in(-5, 5), in(-3, 3)};
    l.eye = then.mine;
    l.distance = in(2, 40);
    const double distance = k % 2 ? l.distance : in(2, 40);
    std::optional<eval::LayerMap> before;
    if (l.as_seen) before = eval::LayerMap{{in(0.5, 2), 0.3, -0.3, in(0.5, 2), in(-2, 2), in(-2, 2)}, in(0.5, 2)};
    if (l.as_seen) l.seen = {before->affine, before->stroke, 0};
    else if (stands != S::Stands::Fixed) l.seen = {then.mine.frame, then.mine.stroke, 0};
    const auto theirs = eval::seen_by(eval::lay_out(stands, before, {l.anchor.x, l.anchor.y}, *then.theirs, l.distance), *now.theirs, distance);
    const auto mine = standing::Layers::seen_by(l, now.mine, distance);
    if (stands == S::Stands::World && theirs.z < 0.6) continue;  // a map is made as if it stood no nearer than half a unit
    ASSERT_TRUE(mine);
    ++looked;
    if (stands == S::Stands::World) EXPECT_NEAR(mine->z, theirs.z, 1e-9 * theirs.z + 1e-11) << k;
    for (std::size_t q = 0; q < 6; ++q) EXPECT_NEAR(mine->map[q], theirs.map.affine[q], 1e-9 * (1 + std::fabs(theirs.map.affine[q]))) << k << " " << q;
    EXPECT_NEAR(mine->stroke, theirs.map.stroke, 1e-9 * theirs.map.stroke) << k;
  }
  EXPECT_GT(looked, 2500);
}

// ---- frames -------------------------------------------------------------------------------------------------------

/// A camera 20 ahead of the plane on which the frame's units are true, level along -z; 20 frames.
struct Film {
  Package s;
  std::uint32_t camera, view, whole;
  Film() {
    camera = s.camera();
    s.base(camera, P::VerticalFov, constant({2 * std::atan(4.0 / 20)}));
    s.base(camera, P::Translation, constant({0, 0, 20}));
    view = s.group();
    s.pkg->composition->view_group = view;
    whole = s.frames(20);
  }
  std::uint32_t layer(double distance, S::LayerShutter shutter = S::LayerShutter::Sharp, S::Stands stands = S::Stands::World) {
    const auto g = s.group(view);
    auto e = std::make_unique<S::WorldLayerT>();
    e->stands = stands;
    e->shutter = shutter;
    e->laid_out_at = std::make_unique<S::TimeAnchor>(scene_start());
    s.pkg->composition->nodes[g]->world.push_back(std::move(e));
    s.base(g, P::WorldChoice, constant({1}));
    if (stands == S::Stands::World) s.base(g, P::Distance, constant({distance}));
    return g;
  }
  /// A box about a point of the layout, half as wide and high as said.
  std::uint32_t box(std::uint32_t parent, double x, double y, double wide, double high, double light = 1,
                    std::array<double, 3> color = {1, 1, 1}, double opacity = 1) {
    const auto p = s.path(parent, unit_square());
    s.base(p, P::Translation, constant({x, y, 0}));
    s.base(p, P::Scale, constant({wide, high, 1}));
    s.base(p, P::Opacity, constant({opacity}));
    s.base(p, P::FillColor, constant({color[0], color[1], color[2]}));
    s.base(p, P::FillOpacity, constant({1}));
    s.base(p, P::StrokeOpacity, constant({0}));
    if (light != 1) s.base(p, P::Brightness, constant({light}));
    return p;
  }
  FlatFrame draw(std::int64_t frame, eval::Shutter shutter = {}) {
    s.t().root = s.par({whole});
    const auto built = build(s);
    if (!built) return {};
    ir::Diagnostics d;
    const auto e = eval::SceneEvaluator::create(*built->container, d);
    EXPECT_TRUE(e) << messages(d);
    return e ? draw_flat(*built->container, *e, frame, shutter, 320, 180, 0.25, nullptr, 4) : FlatFrame{};
  }
};
constexpr double kUnit = 180 / 8.0;  // pixels
/// The mean of row j's red values as light from pixel `from` to `to`, and the middle of that light.
std::pair<double, double> along(const FlatFrame& f, int j, int from, int to) {
  double sum = 0, at = 0;
  for (int i = from; i < to; ++i) {
    const double v = decoded(double(f.rgb[std::size_t(j * f.width + i) * 3]));
    sum += v, at += v * (i + 0.5);
  }
  return {sum, at / sum};
}

TEST(Layers, ANearerOneMovesMoreUnderAPan) {
  Film f;
  f.box(f.layer(10), 0, 2, 1, 0.5);
  f.box(f.layer(40), 0, -2, 1, 0.5);
  f.box(f.view, 3, 0, 1, 0.5);
  f.s.tween(f.camera, P::Translation, f.whole, constant({0, 0, 20}), constant({4, 0, 20}));
  const FlatFrame at = f.draw(10);  // the camera 2 to the right
  ASSERT_EQ(at.width, 320);
  EXPECT_EQ(at.layers, 2);
  const auto near = along(at, 45, 0, 320), far = along(at, 135, 0, 320), flat = along(at, 90, 0, 320);
  EXPECT_NEAR(near.second, 160 - 4 * kUnit, 0.01);  // 2 times 20 / 10
  EXPECT_NEAR(far.second, 160 - 1 * kUnit, 0.01);
  EXPECT_NEAR(near.first, 2 * kUnit, 0.01);          // laid out so large, and as large as long as nothing comes nearer
  EXPECT_NEAR(flat.second, 160 + 3 * kUnit, 0.01);   // what is flat stays
}

TEST(Layers, ANearerOneGrowsMoreUnderAPush) {
  Film f;
  f.box(f.layer(10), 0, 1, 1, 0.5);
  f.box(f.layer(40), 0, -1, 1, 0.5);
  f.s.tween(f.camera, P::Translation, f.whole, constant({0, 0, 20}), constant({0, 0, 12}));
  const FlatFrame at = f.draw(10);  // 4 nearer
  const auto near = along(at, 90 - int(kUnit * 10 / 6), 0, 320), far = along(at, 90 + int(kUnit * 40 / 36), 0, 320);
  EXPECT_NEAR(near.first, 2 * kUnit * 10 / 6, 0.01);
  EXPECT_NEAR(far.first, 2 * kUnit * 40 / 36, 0.01);
}

TEST(Layers, TheFartherLiesBehindWhateverComesFirst) {
  Film f;
  const auto front = f.layer(10), back = f.layer(30);  // the later node would lie on the earlier one
  f.box(front, 0, 0, 1, 1, 1, {1, 0, 0});
  f.box(back, 0, 0, 2, 2);
  const FlatFrame at = f.draw(0);
  EXPECT_EQ(at.rgb[(90 * 320 + 160) * 3 + 1], 0.0F);
  EXPECT_EQ(at.rgb[(90 * 320 + 160 + 30) * 3 + 1], 1.0F);
}

TEST(Layers, ALampOutOfFocus) {
  Film f;
  f.box(f.layer(10), 0, 0, 0.1, 0.1, 70);
  f.s.base(f.camera, P::Aperture, constant({1}));
  f.s.base(f.camera, P::FocusDistance, constant({20}));
  // A disc of 1 times 20 times (20 - 10) / (10 times 20) units.
  const FlatFrame at = f.draw(0);
  const double radius = 0.5 * kUnit, light = 70 * 0.04 * kUnit * kUnit / (M_PI * radius * radius);
  EXPECT_NEAR(double(at.rgb[(90 * 320 + 160) * 3]), encoded(light), 1e-3);
  EXPECT_NEAR(double(at.rgb[(90 * 320 + 160 + 5) * 3]), encoded(light), 1e-3);
  EXPECT_EQ(at.rgb[(90 * 320 + 160 + 15) * 3], 0.0F);
  double all = 0;
  for (int j = 60; j < 120; ++j) all += along(at, j, 0, 320).first;
  EXPECT_NEAR(all, 70 * 0.04 * kUnit * kUnit, 0.3);
}

TEST(Layers, ComingCloseItFades) {
  for (const auto& [distance, left] : {std::pair{1.0, 1.0}, {0.75, 0.5}, {0.6, 0.2}, {0.5, 0.0}, {0.2, 0.0}}) {
    Film f;
    f.box(f.layer(distance), 0, 0, 3, 3);
    EXPECT_NEAR(decoded(double(f.draw(0).rgb[(90 * 320 + 160) * 3])), left, 1e-6) << distance;
  }
}

TEST(Layers, SmearedOverTheShutterOrSeenInItsMiddle) {
  for (const auto shutter : {S::LayerShutter::Blurred, S::LayerShutter::Sharp}) {
    Film f;
    f.box(f.layer(10, shutter), 0, 0, 1, 1);
    f.s.tween(f.camera, P::Translation, f.whole, constant({0, 0, 20}), constant({10, 0, 20}));
    const FlatFrame at = f.draw(4, {16, 180});  // from frame 4 to halfway to frame 5
    const auto row = along(at, 90, 0, 320);
    EXPECT_NEAR(row.first, 2 * kUnit, 0.02);
    EXPECT_NEAR(row.second, 160 - 4.25 * kUnit, 0.02);
    // Its edge goes 0.5 units, 11.25 pixels.
    int between = 0;
    for (int i = 0; i < 320; ++i) between += at.rgb[std::size_t(90 * 320 + i) * 3] > 0.05F && at.rgb[std::size_t(90 * 320 + i) * 3] < 0.99F;
    EXPECT_EQ(between > 15, shutter == S::LayerShutter::Blurred) << between;
  }
}

TEST(Layers, WhatIsFlatLiesOnThem) {
  Film f;
  f.box(f.layer(10), 0, 0, 3, 3, 9);
  f.box(f.view, 0, 0, 1, 1, 1, {0, 0, 0}, 0.5);
  const FlatFrame at = f.draw(0);
  EXPECT_NEAR(double(at.rgb[(90 * 320 + 160 + 40) * 3]), encoded(9), 1e-5);
  EXPECT_NEAR(double(at.rgb[(90 * 320 + 160) * 3]), 0.5 * encoded(9), 1e-5);
}

TEST(Layers, AMaskTakesNoBrightnessFromAboveIt) {
  // White at the brightness 0.25, through the luminance 0.5 of a grey mask: the same in a layer as flat.
  for (const bool in_layer : {false, true}) {
    Film f;
    const auto g = f.s.group(in_layer ? f.layer(20) : f.view);
    f.s.base(g, P::Brightness, constant({0.25}));
    f.s.pkg->composition->nodes[g]->mask_kind = S::MaskKind::Luminance;
    f.box(g, 0, 0, 2, 2);
    const auto mask = f.box(g, 0, 0, 2, 2, 1, {0.5, 0.5, 0.5});
    f.s.pkg->composition->nodes[mask]->part = S::Part::Mask;
    const double v = double(f.draw(0).rgb[(90 * 320 + 160) * 3]);
    // The picture has the alpha 0.5: flat it is mixed encoded with black, in the world as light.
    EXPECT_NEAR(v, in_layer ? encoded(0.5 * 0.25) : 0.5 * encoded(0.25), 1e-5) << in_layer;
  }
}

TEST(Layers, FixedToTheFrame) {
  Film f;
  f.box(f.layer(0, S::LayerShutter::Sharp, S::Stands::Fixed), 0, 1, 1, 0.5);
  f.box(f.view, 0, -1, 1, 0.5);
  f.s.tween(f.view, P::Translation, f.whole, constant({0, 0, 0}), constant({4, 0, 0}));
  const FlatFrame at = f.draw(10);
  EXPECT_EQ(at.layers, 0);
  EXPECT_NEAR(along(at, 90 - int(kUnit), 0, 320).second, 160, 0.01);
  EXPECT_NEAR(along(at, 90 + int(kUnit), 0, 320).second, 160 + 2 * kUnit, 0.01);
}

}  // namespace
}  // namespace palladion::reference
