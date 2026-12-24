// Layers that stand before the camera, from a package: where they are seen, worked out by hand and against the
// evaluator's own arithmetic, and how a frame of them is drawn.
#include <gtest/gtest.h>

#include <cmath>
#include <optional>
#include <random>

#include "../../../../cpp/eval/tests/scene_build.h"
#include "palladion/eval/world_layers.h"
#include "palladion/reference/flat_frame.h"
#include "leaning.h"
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

// A plane's: what the layout's own camera sees is the layout; one in plan that doesn't turn is the upright card while the
// camera only moves; and a point of it goes where a point of the world does.
TEST(Planes, TheirMaps) {
  std::mt19937_64 r(11);
  const auto in = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(r); };
  int looked = 0;
  for (int k = 0; k < 4000; ++k) {
    const bool turned = k % 2 != 0;
    const Pose then = pose(r, true, nullptr), now = pose(r, turned, &then);
    standing::PlaneLayout l;
    l.eye = then.mine;
    l.anchor = {in(-5, 5), in(-3, 3)};
    l.distance = in(2, 40);
    const auto& f = l.eye.frame;
    l.seen = {f[0], f[2], f[4], f[1], f[3], f[5], 0, 0, 1};
    if (k % 3 == 0) l.seen[6] = in(-0.02, 0.02), l.seen[7] = in(-0.02, 0.02);
    const P2 p{in(-7, 7), in(-4, 4)};
    const auto close = [&](P2 a, P2 b, double size, const char* what) { EXPECT_LT(std::hypot(a.x - b.x, a.y - b.y), size) << k << " " << what; };

    // In plan.
    auto m = standing::onto_plane(l, standing::Drawn::InPlan, l, l.distance, l.turn);
    ASSERT_TRUE(m);
    const double distance = in(2, 40);
    if (!turned && k % 3 != 0) {
      standing::Layers::Layout card;
      card.stands = S::Stands::World;
      card.anchor = l.anchor, card.eye = l.eye, card.distance = l.distance, card.seen = {f, 1, 0};
      const auto seen = standing::Layers::seen_by(card, now.mine, distance);
      if (seen && seen->z > 0.5) {
        const auto& a = seen->map;
        const Nine h = product(standing::plane_seen(l, now.mine, distance, {0, 0, 0, 1}), *m);
        close(on(h, p), {a[0] * p.x + a[2] * p.y + a[4], a[1] * p.x + a[3] * p.y + a[5]}, 1e-8 * (1 + std::fabs(a[0]) + std::fabs(a[1])) * 10, "the card");
        EXPECT_NEAR(at(row_of(h, 2), p), seen->z, 1e-9 * seen->z);
        ++looked;
      }
    }

    // As seen, on a plane that turns any way, by its own layout's camera and then by another.
    std::array<double, 4> q{in(-1, 1), in(-1, 1), in(-1, 1), in(-1, 1)};
    const double n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (double& v : q) v /= n;
    l.turn = q;
    m = standing::onto_plane(l, standing::Drawn::AsSeen, l, l.distance, l.turn);
    ASSERT_TRUE(m);
    const Nine there = standing::plane_seen(l, l.eye, l.distance, q);
    if (at(row_of(*m, 2), p) > 1e-3 && at(row_of(l.seen, 2), p) > 0) {
      close(on(product(there, *m), p), on(l.seen, p), 1e-7, "the layout");
      EXPECT_GT(at(row_of(there, 2), on(*m, p)), 0) << k;
    }
    // What lies on it, laid out by the other camera when the plane had moved: in plan its place of the anchor's is the
    // plane's own, and a step from there as long as it is drawn; as seen it is where that camera draws it.
    standing::PlaneLayout on_it;
    on_it.eye = now.mine;
    on_it.anchor = {99, 99};  // which serves nothing here
    const auto& g = on_it.eye.frame;
    on_it.seen = {g[0], g[2], g[4], g[1], g[3], g[5], 0, 0, 1};
    m = standing::onto_plane(on_it, standing::Drawn::InPlan, l, distance, {0, 0, 0, 1});
    ASSERT_TRUE(m);
    close(on(*m, l.anchor), {0, 0}, 1e-9, "the anchor");
    const P2 step = on(*m, l.anchor + P2{1, 0}), size = on_it.eye.zoom * l.distance / l.eye.lens * P2{1, 0};
    close(step, size, 1e-9 * (1 + size.x), "a step");
    const standing::Turn other{q[1], q[2], -q[0], q[3]};
    m = standing::onto_plane(on_it, standing::Drawn::AsSeen, l, distance, other);
    if (m && at(row_of(*m, 2), p) > 1e-3) close(on(product(standing::plane_seen(l, on_it.eye, distance, other), *m), p), on(on_it.seen, p), 1e-6, "what lies on it");
    // The same point of the plane by hand: the anchor, and the two axes that the quaternion's matrix has.
    const auto [x, y, z, w] = q;
    const standing::V3 u{1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)}, v{2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)};
    const P2 c = l.eye.across(), a = on(l.seen, l.anchor);
    const double co = l.eye.turn.x, si = l.eye.turn.y, d = distance;
    const P2 uv{in(-3, 3), in(-3, 3)};
    standing::V3 local{c.x + (co * a.x + si * a.y - l.eye.shift.x) * l.distance / l.eye.lens, c.y + (co * a.y - si * a.x - l.eye.shift.y) * l.distance / l.eye.lens, -(l.eye.forward() + d)};
    standing::V3 world{};
    for (std::size_t i = 0; i < 3; ++i) local[i] += uv.x * u[i] + uv.y * v[i];
    for (std::size_t i = 0; i < 3; ++i) world[i] = l.eye.at[i] + local[0] * l.eye.right[i] + local[1] * l.eye.up[i] - local[2] * l.eye.ahead[i] - now.mine.at[i];
    const auto dot3 = [](const standing::V3& s, const standing::V3& t) { return s[0] * t[0] + s[1] * t[1] + s[2] * t[2]; };
    const auto& e = now.mine;
    const double ahead = dot3(world, e.ahead) - e.forward();
    if (std::fabs(ahead) < 0.1) continue;
    const double px = e.lens * (dot3(world, e.right) - e.across().x) / ahead + e.shift.x, py = e.lens * (dot3(world, e.up) - e.across().y) / ahead + e.shift.y;
    const Nine h = standing::plane_seen(l, e, d, q);
    close(on(h, uv), {e.turn.x * px - e.turn.y * py, e.turn.y * px + e.turn.x * py}, 1e-9 * (1 + std::fabs(px) + std::fabs(py)) * 100, "a point of the world");
    EXPECT_NEAR(at(row_of(h, 2), uv), ahead, 1e-9 * (1 + std::fabs(ahead)));
  }
  EXPECT_GT(looked, 500);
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

// A gradient under a form's shade, in a layer that the camera has come nearer to and passed by. (On a card a package can't have it.)
TEST(Layers, WhatLiesUnderAFormsLightGoesWithIt) {
  const auto lit = [](Package& s, std::uint32_t path) {
    const auto n = [&](double v) { return s.b.constant(v).id; };
    const auto paint = s.form_paint(s.form({n(0), n(0), n(0), n(1)}, {S::FormPieceT{}}), {1, 1, 1});
    s.base(paint, P::Shade, constant({0.7, 0.7, 0.7}));
    auto& t = *s.pkg->composition->nodes[paint]->kind.AsFormPaint();
    t.base = std::make_unique<S::PaintUseT>();
    t.base->node = s.gradient<S::LinearGradientT>(s.stop_list({{0, {0, 0, 0}}, {1, {1, 1, 1}}}), {-1, 0, 0}, {1, 0, 0});
    s.paint_with(path, true, paint);
  };
  const auto shade = [](double x) { return encoded(decoded(0.7) * decoded((x + 1) / 2)); };  // x of the path's own
  Film f;
  lit(f.s, f.box(f.layer(10), 1, 0.5, 2, 1));
  f.s.tween(f.camera, P::Translation, f.whole, constant({0, 0, 20}), constant({2, 0, 12}));
  const FlatFrame at = f.draw(10);  // 6 before it now, and 1 to the side: a place x of the layout is seen at (10 x - 20) / 6
  for (const double x : {-0.8, -0.3, 0.1, 0.7}) {
    const int i = int(160 + kUnit * (1 + 2 * x) * 10 / 6 - kUnit * 20 / 6), j = int(90 - kUnit * 0.5 * 10 / 6);
    const double own = (((i + 0.5 - 160 + kUnit * 20 / 6) / kUnit) * 6 / 10 - 1) / 2;
    EXPECT_NEAR(double(at.rgb[std::size_t(j * 320 + i) * 3]), shade(own), 1e-4) << x;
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
