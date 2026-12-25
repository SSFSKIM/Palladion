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
    // What lies on it as seen, laid out by the other camera when the plane had moved: it is where that camera draws it.
    standing::PlaneLayout on_it;
    on_it.eye = now.mine;
    on_it.anchor = {99, 99};  // which serves nothing here
    const auto& g = on_it.eye.frame;
    on_it.seen = {g[0], g[2], g[4], g[1], g[3], g[5], 0, 0, 1};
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
  /// An interval from frame `from` on, `length` frames long or of no length: a property that goes through it there jumps.
  std::uint32_t after(std::int64_t from, std::int64_t length = 0) {
    const auto i = length ? s.frames(length) : s.elastic(0);
    more.push_back(from ? s.seq({s.frames(from), i}) : i);
    return i;
  }
  std::vector<std::uint32_t> more;
  /// Of a group: one more way to stand in the world, on a plane, laid out at the start or at the start of `at`.
  S::WorldLayerT& plane(std::uint32_t g, S::LayerPlane as, P2 anchor = {}, std::optional<std::uint32_t> at = {}, bool as_seen = false) {
    auto& all = s.pkg->composition->nodes[g]->world;
    all.push_back(std::make_unique<S::WorldLayerT>());
    S::WorldLayerT& e = *all.back();
    e.plane = as, e.as_seen = as_seen;
    e.anchor = std::make_unique<S::Vec2>(anchor.x, anchor.y);
    e.laid_out_at = std::make_unique<S::TimeAnchor>(at ? start(*at) : scene_start());
    return e;
  }
  std::uint32_t on_plane(S::LayerPlane as, double distance, P2 anchor, std::array<double, 4> turn) {
    const auto g = s.group(view);
    plane(g, as, anchor);
    s.base(g, P::WorldChoice, constant({1}));
    s.base(g, P::Distance, constant({distance}));
    s.base(g, P::PlaneTurn, constant({turn[0], turn[1], turn[2], turn[3]}));
    return g;
  }
  std::uint32_t lies(std::uint32_t on, S::LayerPlane as, std::optional<std::uint32_t> at = {}) {
    const auto g = s.group(view);
    s.base(g, P::WorldChoice, constant({1}));
    S::WorldLayerT& e = plane(g, as, {50, 50}, at);  // an anchor that serves nothing
    e.on = on, e.on_as = S::OnLayer::Lies;
    return g;
  }
  /// `later`: what no package says yet, for the renderer alone: the evaluator is the package's without it.
  FlatFrame draw(std::int64_t frame, eval::Shutter shutter = {}, const std::function<void(ir::PackageBuild&)>& later = {}) {
    more.push_back(whole);
    s.t().root = s.par(more);
    const auto built = build(s), drawn = later ? build(s, later) : nullptr;
    if (!built || (later && !drawn)) return {};
    ir::Diagnostics d;
    const auto e = eval::SceneEvaluator::create(*built->container, d);
    EXPECT_TRUE(e) << messages(d);
    return e ? draw_flat(*(drawn ? drawn : built)->container, *e, frame, shutter, 320, 180, 0.25, nullptr, 4) : FlatFrame{};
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

// ---- on planes ----------------------------------------------------------------------------------------------------

/// The film's camera by hand, level along -z, with a view group that is scaled and moved.
struct Hand {
  standing::V3 at{0, 0, 20};
  double zoom = 1;
  P2 move{};
  double forward() const { return 20 * (1 - 1 / zoom); }
  P2 seen(const standing::V3& p) const {
    const double z = at[2] - p[2] - forward();
    return {20 * (p[0] - at[0] + move.x / zoom) / z, 20 * (p[1] - at[1] + move.y / zoom) / z};
  }
  /// Where the ray through a place of the frame meets the plane through `o` with the normal `n`.
  standing::V3 meets(P2 q, const standing::V3& o, const standing::V3& n) const {
    const standing::V3 eye{at[0] - move.x / zoom, at[1] - move.y / zoom, at[2] - forward()}, ray{q.x / 20, q.y / 20, -1};
    double to = 0, by = 0;
    for (std::size_t k = 0; k < 3; ++k) to += n[k] * (o[k] - eye[k]), by += n[k] * ray[k];
    return {eye[0] + to / by * ray[0], eye[1] + to / by * ray[1], eye[2] + to / by * ray[2]};
  }
};
std::array<P2, 4> corners(P2 about, double wide, double high) {
  return {about + P2{-wide, -high}, about + P2{wide, -high}, about + P2{wide, high}, about + P2{-wide, high}};
}
/// The light of one colour in the frame is the white four-sided shape with its corners there: its area and its middle.
template <class Place>
void shows(const FlatFrame& f, std::size_t color, const std::array<P2, 4>& drawn, const Hand& eye, const Place& place, const char* what, bool flat = false) {
  std::array<P2, 4> at;
  for (std::size_t k = 0; k < 4; ++k) {
    const P2 q = eye.seen(place(drawn[k]));
    at[k] = {160 + kUnit * q.x, 90 - kUnit * q.y};
    ASSERT_TRUE(at[k].x > 0 && at[k].x < 320 && at[k].y > 0 && at[k].y < 180) << what << ": the test's own shape leaves the frame at " << at[k].x << " " << at[k].y;
  }
  double area = 0, x = 0, y = 0;
  for (std::size_t k = 0; k < 4; ++k) {
    const P2 a = at[k], b = at[(k + 1) % 4];
    const double c = (a.x * b.y - b.x * a.y) / 2;
    area += c, x += c * (a.x + b.x) / 3, y += c * (a.y + b.y) / 3;
  }
  double sum = 0, sx = 0, sy = 0;
  for (int j = 0; j < f.height; ++j)
    for (int i = 0; i < f.width; ++i) {
      const double shown = double(f.rgb[std::size_t(j * f.width + i) * 3 + color]), v = flat ? shown : decoded(shown);  // a flat one's edges are means of codes
      sum += v, sx += v * (i + 0.5), sy += v * (j + 0.5);
    }
  EXPECT_NEAR(sum, std::fabs(area), 2e-4 * std::fabs(area)) << what;
  EXPECT_NEAR(sx / sum, x / area, 0.03) << what;  // a pixel's light is counted in its middle
  EXPECT_NEAR(sy / sum, y / area, 0.03) << what;
}
constexpr std::array<double, 3> kRed{1, 0, 0}, kGreen{0, 1, 0}, kBlue{0, 0, 1};
std::array<double, 4> about_x(double angle) { return {std::sin(angle / 2), 0, 0, std::cos(angle / 2)}; }
std::array<double, 4> about_y(double angle) { return {0, std::sin(angle / 2), 0, std::cos(angle / 2)}; }
const auto kInPlan = S::LayerPlane::InPlan, kAsSeen = S::LayerPlane::AsSeen;
// A floor 1.5 below the eye, laid out 10 before it: in plan half a unit for one that is drawn, its up away from us.
constexpr P2 kFoot{0, -3};
standing::V3 on_floor(P2 p) { return {p.x / 2, -1.5, 10 - (p.y + 3) / 2}; }

TEST(LayersOnPlanes, AFloorAPaintedOneAndADoor) {
  for (const int frame : {0, 10}) {
    Film f;
    f.box(f.on_plane(kInPlan, 10, kFoot, about_x(-M_PI / 2)), 1, 0, 1.5, 2, 1, kRed);
    f.box(f.on_plane(kAsSeen, 10, kFoot, about_x(-M_PI / 2)), -2.5, -2.5, 1, 0.5, 1, kGreen);
    const auto door = f.on_plane(kInPlan, 8, {-1, 2}, about_y(0));
    f.box(door, 1, 2, 2, 1, 1, kBlue);
    f.s.tween(door, P::PlaneTurn, f.whole, constant({0, 0, 0, 1}), constant({0, std::sin(0.6), 0, std::cos(0.6)}));  // by 1.2 in all
    f.s.tween(f.camera, P::Translation, f.whole, constant({0, 0, 20}), constant({1, 0.5, 18}));
    const FlatFrame at = f.draw(frame);
    Hand eye;
    if (frame) eye.at = {0.5, 0.25, 19};
    shows(at, 0, corners({1, 0}, 1.5, 2), eye, on_floor, "in plan");
    shows(at, 1, corners({-2.5, -2.5}, 1, 0.5), eye, [](P2 p) { return Hand{}.meets(p, {0, -1.5, 0}, {0, 1, 0}); }, "as seen");
    const double turn = frame ? 0.6 : 0;
    shows(at, 2, corners({1, 2}, 2, 1), eye, [&](P2 p) {
      const double along = (p.x + 1) * 0.4;  // from the hinge, away from us
      return standing::V3{-0.4 + along * std::cos(turn), p.y * 0.4, 12 - along * std::sin(turn)};
    }, "a door");
  }
}

// A door that stands open is taken off its hinges at frame 8, while the camera moves on: from there on it keeps the shape that
// it was seen in, and goes with the frame, or stays. From frame 14 on a flat one is fixed. (The build and
// the evaluator refuse a package that says so, as yet.)
TEST(LayersOnPlanes, WhatIsTakenOffItsPlaneKeepsItsShape) {
  for (const auto stands : {S::Stands::Flat, S::Stands::Fixed})
    for (const int frame : {8, 12, 16}) {
      Film f;
      const auto door = f.on_plane(kInPlan, 8, {-1, 2}, about_y(1));
      const auto off = f.after(8), again = f.after(14);
      std::vector<S::Stands> ways;
      for (const auto& [at, as] : {std::pair(off, stands), std::pair(again, S::Stands::Fixed)}) {
        f.plane(door, S::LayerPlane::AsSeen, {0, 0}, at, true);
        ways.push_back(as);
      }
      f.s.tween(door, P::WorldChoice, off, constant({1}), constant({2}));
      f.s.tween(door, P::WorldChoice, again, constant({2}), constant({3}));
      f.box(door, 1, 1, 2, 0.7, 1, kBlue);
      // A line a third as wide as it is long, in the drawing's own units.
      const auto line = f.s.path(door, path_data({S::PathVerb::MoveTo, S::PathVerb::LineTo}, {-0.5, -1, 2.5, -1}));
      f.s.base(line, P::StrokeWidth, constant({1}));
      f.s.base(line, P::StrokeColor, constant({1, 0, 0}));
      f.s.base(line, P::StrokeOpacity, constant({1}));
      f.s.base(line, P::FillOpacity, constant({0}));
      f.s.tween(f.camera, P::Translation, f.whole, constant({0, 0, 20}), constant({1, 0.5, 18}));
      f.s.tween(f.view, P::Scale, f.whole, constant({1, 1, 1}), constant({1.5, 1.5, 1}));
      f.s.tween(f.view, P::Translation, f.whole, constant({0, 0, 0}), constant({-1, 0.5, 0}));
      SCOPED_TRACE(std::to_string(frame) + (stands == S::Stands::Flat ? " flat" : " fixed"));
      const FlatFrame at = f.draw(frame, {}, [&](ir::PackageBuild& b) {
        auto& all = b.object().composition->nodes[door]->world;
        for (std::size_t k = 0; k < ways.size(); ++k) all[k + 1]->plane = S::LayerPlane::Upright, all[k + 1]->stands = ways[k];
      });
      const auto zoom = [](double t) { return 1 + 0.5 * t; };
      const auto move = [](double t) { return P2{-t, 0.5 * t}; };
      const Hand then{{0.4, 0.2, 19.2}, zoom(0.4), move(0.4)};
      const double now = stands == S::Stands::Flat ? std::min(frame, 14) / 20.0 : 0.4;
      const auto place = [&](P2 p) {
        const double along = (p.x + 1) * 0.4;
        const P2 q = (1 / then.zoom) * (then.seen({-0.4 + along * std::cos(1.0), p.y * 0.4, 12 - along * std::sin(1.0)}) - then.move);
        return standing::V3{zoom(now) * q.x + move(now).x, zoom(now) * q.y + move(now).y, 0};  // which `Hand{}` sees there
      };
      shows(at, 2, corners({1, 1}, 2, 0.7), Hand{}, place, "the door", true);
      shows(at, 0, corners({1, -1}, 1.5, 0.5), Hand{}, place, "a line on it", true);
    }
}

TEST(LayersOnPlanes, WhatLiesOnAFloorThatShowsNothing) {
  Film f;
  const auto floor = f.on_plane(kInPlan, 10, kFoot, about_x(-M_PI / 2));
  f.s.base(floor, P::Opacity, constant({0}));
  f.box(floor, 0, 0, 9, 9);
  const auto late = f.after(8, 1);
  f.box(f.lies(floor, kInPlan), -1, 5, 1, 1.5, 1, kRed);
  f.box(f.lies(floor, kInPlan, late), 2, 5, 1, 1.5, 1, kGreen);
  f.box(f.lies(floor, kAsSeen, late), 0.5, -1.6, 0.5, 0.2, 1, kBlue);
  // The frame grows and moves, as the camera goes on: a place of the plan is one whenever something was laid there.
  f.s.tween(f.view, P::Scale, f.whole, constant({1, 1, 1}), constant({1.5, 1.5, 1}));
  f.s.tween(f.view, P::Translation, f.whole, constant({0, 0, 0}), constant({-1, 0.5, 0}));
  f.s.tween(f.camera, P::Translation, f.whole, constant({0, 0, 20}), constant({1, 0.5, 18}));
  const auto eye = [](double t) { return Hand{{t, 0.5 * t, 20 - 2 * t}, 1 + 0.5 * t, {-t, 0.5 * t}}; };
  const FlatFrame at = f.draw(10);
  shows(at, 0, corners({-1, 5}, 1, 1.5), eye(0.5), on_floor, "laid out with it");
  shows(at, 1, corners({2, 5}, 1, 1.5), eye(0.5), on_floor, "laid out later");
  shows(at, 2, corners({0.5, -1.6}, 0.5, 0.2), eye(0.5), [&](P2 p) {
    const Hand then = eye(0.4);
    return then.meets(then.zoom * p + then.move, {0, -1.5, 0}, {0, 1, 0});
  }, "as seen");
}

TEST(LayersOnPlanes, AFloorLaidOutAgainTakesAlongWhatLiesOnIt) {
  for (const int frame : {5, 8, 16}) {
    Film f;
    const auto floor = f.on_plane(kInPlan, 10, kFoot, about_x(-M_PI / 2)), cover = f.lies(floor, kInPlan), patch = f.lies(cover, kAsSeen);
    f.box(floor, -2.5, 3, 1, 3, 1, kRed);
    f.box(cover, 0.5, 3, 1, 3, 1, kGreen);
    f.box(patch, 2, -2, 0.5, 0.5, 1, kBlue);
    // From frame 8 on it is a ramp, 12 before the camera of then, with its drawings as they were seen.
    const auto again = f.after(8);
    f.plane(floor, kAsSeen, kFoot, again, true);
    f.s.tween(floor, P::WorldChoice, again, constant({1}), constant({2}));
    f.s.tween(floor, P::Distance, again, constant({10}), constant({12}));
    const auto was = about_x(-M_PI / 2), is = about_x(-1);
    f.s.tween(floor, P::PlaneTurn, again, constant({was[0], was[1], was[2], was[3]}), constant({is[0], is[1], is[2], is[3]}));
    f.s.tween(f.camera, P::Translation, f.whole, constant({0, 0, 20}), constant({1, 0.5, 18}));
    const auto eye = [](double t) { return Hand{{t, 0.5 * t, 20 - 2 * t}}; };
    SCOPED_TRACE(frame);
    const FlatFrame at = f.draw(frame);
    const auto now = [&](const standing::V3& p) {
      if (frame < 8) return p;
      const Hand then = eye(0.4);
      const P2 foot = then.seen(on_floor(kFoot));
      return then.meets(then.seen(p), {then.at[0] + foot.x * 0.6, then.at[1] + foot.y * 0.6, then.at[2] - 12}, {0, std::sin(1.0), std::cos(1.0)});
    };
    shows(at, 0, corners({-2.5, 3}, 1, 3), eye(frame / 20.0), [&](P2 p) { return now(on_floor(p)); }, "its own drawing");
    shows(at, 1, corners({0.5, 3}, 1, 3), eye(frame / 20.0), [&](P2 p) { return now(on_floor(p)); }, "a cover");
    shows(at, 2, corners({2, -2}, 0.5, 0.5), eye(frame / 20.0), [&](P2 p) { return now(Hand{}.meets(p, {0, -1.5, 0}, {0, 1, 0})); }, "a patch on the cover");
  }
}

TEST(LayersOnPlanes, WhatLiesOnACoverThatWentToAWallAndBack) {
  // Laid on a cover that lies on a floor; from frame 6 on the cover is on a wall and from 12 on the floor again, each time
  // as it was seen, while the camera moves: so its places aren't where they were.
  Film f;
  const auto floor = f.on_plane(kInPlan, 10, kFoot, about_x(-M_PI / 2)), wall = f.on_plane(kInPlan, 14, {0, 0}, about_x(-0.2));
  const auto cover = f.lies(floor, kInPlan), patch = f.lies(cover, kAsSeen);
  f.box(cover, -1, 3, 1, 3, 1, kGreen);
  f.box(patch, 2, -2, 0.5, 0.5, 1, kBlue);
  const auto away = f.after(6), back = f.after(12);
  for (const auto& [at, on] : {std::pair(away, wall), std::pair(back, floor)}) {
    S::WorldLayerT& e = f.plane(cover, kAsSeen, {0, -2.5}, at, true);
    e.on = on, e.on_as = S::OnLayer::Lies;
  }
  f.s.tween(cover, P::WorldChoice, away, constant({1}), constant({2}));
  f.s.tween(cover, P::WorldChoice, back, constant({2}), constant({3}));
  f.s.tween(f.camera, P::Translation, f.whole, constant({0, 0, 20}), constant({1, 0.5, 18}));
  const auto eye = [](double t) { return Hand{{t, 0.5 * t, 20 - 2 * t}}; };
  const auto moved = [&](const standing::V3& p) {
    const Hand first = eye(0.3), second = eye(0.6);
    const standing::V3 there = first.meets(first.seen(p), {0, 0, 6}, {0, std::sin(0.2), std::cos(0.2)});
    return second.meets(second.seen(there), {0, -1.5, 0}, {0, 1, 0});
  };
  const FlatFrame at = f.draw(16);
  shows(at, 1, corners({-1, 3}, 1, 3), eye(0.8), [&](P2 p) { return moved(on_floor(p)); }, "the cover");
  shows(at, 2, corners({2, -2}, 0.5, 0.5), eye(0.8), [&](P2 p) { return moved(Hand{}.meets(p, {0, -1.5, 0}, {0, 1, 0})); }, "what lies on it");
}

TEST(LayersOnPlanes, WhatLiesOnAGroundThatShowsNothingKeepsItsPlaceInPaintOrder) {
  for (const int kind : {0, 1, 2}) {  // clear, without a drawing, hidden
    Film f;
    const auto ground = f.on_plane(kInPlan, 10, kFoot, about_x(-M_PI / 2)), paving = f.on_plane(kInPlan, 10, kFoot, about_x(-M_PI / 2));
    const auto shadow = f.lies(ground, kInPlan);
    if (kind != 1) f.box(ground, 0, 0, 3, 3);
    if (kind == 0) f.s.base(ground, P::Opacity, constant({0}));
    if (kind == 2) f.s.base(ground, P::Visible, constant({0}));
    f.box(paving, 0, 0, 3, 3, 1, kGreen);
    f.box(shadow, 0, 0, 3, 3, 1, kRed);
    const FlatFrame at = f.draw(0);
    const std::size_t p = std::size_t(int(90 + kUnit * 2.5) * 320 + 160) * 3;
    EXPECT_NEAR(double(at.rgb[p]), 1, 1e-6) << kind << ": it is painted after the paving, which lies in the same plane";
    EXPECT_NEAR(double(at.rgb[p + 1]), 0, 1e-6) << kind;
  }
}

TEST(LayersOnPlanes, PaintOrderHoldsButNothingLiesUnderItsGround) {
  struct Sheet {
    int on;  // -1: the floor itself
    double high;
    std::array<double, 3> color;
  };
  // Each is a box about the plan's middle, as high as said; the pixels at 0, 1.25, 1.75 and 2.5 tell who is seen there.
  const auto seen = [](const std::vector<Sheet>& sheets, const std::vector<int>& painted, bool clear) {
    Film f;
    const auto group = f.s.group(f.view);
    std::vector<std::uint32_t> node(sheets.size());
    for (int k : painted) node[std::size_t(k)] = sheets[std::size_t(k)].on < 0 ? f.on_plane(kInPlan, 10, kFoot, about_x(-M_PI / 2)) : f.s.group(f.view);
    for (std::size_t k = 0; k < sheets.size(); ++k) {
      if (sheets[k].on >= 0) {
        f.s.base(node[k], P::WorldChoice, constant({1}));
        S::WorldLayerT& e = f.plane(node[k], kInPlan);
        e.on = node[std::size_t(sheets[k].on)], e.on_as = S::OnLayer::Lies;
      } else if (clear) {  // in a clear group that is painted before all
        f.s.pkg->composition->nodes[node[k]]->parent = std::int32_t(group);
        f.s.base(group, P::Opacity, constant({0}));
      }
      f.box(node[k], 0, 0, 3, sheets[k].high, 1, sheets[k].color);
    }
    const FlatFrame at = f.draw(0);
    std::string out;
    for (const double y : {0., 1.25, 1.75, 2.5}) {
      const P2 q = Hand{}.seen(on_floor({0.1, y}));
      const float* c = &at.rgb[std::size_t(int(90 - kUnit * q.y) * 320 + int(160 + kUnit * q.x)) * 3];
      out += c[0] > 0.5F ? (c[1] > 0.5F ? (c[2] > 0.5F ? 'w' : 'y') : 'r') : c[1] > 0.5F ? 'g' : c[2] > 0.5F ? 'b' : '-';
    }
    return out;
  };
  const std::array<double, 3> white{1, 1, 1}, yellow{1, 1, 0};
  // A floor, a rug on it, a mat on the rug, a poster on the floor, letters on the rug.
  const std::vector<Sheet> all{{-1, 20, white}, {0, 3, kBlue}, {1, 2, kGreen}, {0, 1.5, yellow}, {1, 1, kRed}};
  for (const bool clear : {false, true}) {
    EXPECT_EQ(seen(all, {0, 1, 2, 3, 4}, clear), "rygb") << "as they are painted, whatever lies on what";
    EXPECT_EQ(seen(all, {4, 2, 1, 3, 0}, clear), "yygb") << "the floor, the rug, all that waited for it, the poster " << clear;
    EXPECT_EQ(seen(all, {1, 2, 3, 0, 4}, clear), "rygb") << "all wait for the floor, and then go as they are painted " << clear;
    EXPECT_EQ(seen(all, {0, 2, 3, 1, 4}, clear), "rggb") << "the mat comes when its rug does, and so after the poster " << clear;
  }
  // Two floors in one plane, a rug on the first: one drawing, in which paint order holds.
  const std::vector<Sheet> two{{-1, 20, white}, {-1, 1.5, yellow}, {0, 3, kBlue}};
  EXPECT_EQ(seen(two, {0, 1, 2}, false), "bbbb");
  EXPECT_EQ(seen(two, {0, 2, 1}, false), "yybb");
  EXPECT_EQ(seen(two, {2, 1, 0}, false), "bbbb") << "the second floor, the first, and the rug that waited for it";
}

TEST(LayersOnPlanes, WhoStandsOnWhatIsOnNoPlaneStandsByHimself) {
  for (const bool flat : {false, true}) {
    Film f;
    const auto floor = f.on_plane(kInPlan, 10, kFoot, about_x(-M_PI / 2)), boy = f.layer(10);
    f.box(floor, 0, 0, 1, 1, 1, kGreen);
    f.box(boy, 0, -2.5, 1, 1, 1, kRed);
    f.s.pkg->composition->nodes[boy]->world[0]->on = floor;
    // From frame 5 on the floor is a flat drawing, or an upright layer.
    const auto off = f.after(5);
    if (!flat) f.plane(floor, S::LayerPlane::Upright, {}, off);
    f.s.tween(floor, P::WorldChoice, off, constant({1}), constant({flat ? 0. : 2.}));
    const FlatFrame at = f.draw(6);
    EXPECT_NEAR(double(at.rgb[std::size_t(int(90 + kUnit * 3.2) * 320 + 160) * 3]), 1, 1e-6) << flat;
  }
}

TEST(LayersOnPlanes, WhoStandsOnTheFloorIsWholeBeforeIt) {
  for (const bool stands : {false, true}) {
    Film f;
    const auto floor = f.on_plane(kInPlan, 10, kFoot, about_x(-M_PI / 2));
    f.box(floor, 0, 0, 20, 40, 1, kGreen);
    const auto cover = f.lies(floor, kInPlan), boy = f.layer(10);
    f.box(boy, 0, -2.5, 1, 1, 1, kRed);
    f.box(cover, 0, 0, 0.5, 40, 1, kBlue);
    if (stands) f.s.pkg->composition->nodes[boy]->world[0]->on = cover;  // on that one's ground
    const FlatFrame at = f.draw(0);
    const auto pixel = [&](double x, double y, std::size_t c) { return double(at.rgb[std::size_t(int(90 - kUnit * y) * 320 + int(160 + kUnit * x)) * 3 + c]); };
    // Above the line where he stands he is before the floor, and below it only as one that stands on it.
    EXPECT_NEAR(pixel(0.8, -2.5, 0), 1, 1e-6);
    EXPECT_NEAR(pixel(0.8, -3.3, 0), stands ? 1 : 0, 1e-6);
    EXPECT_NEAR(pixel(0.8, -3.3, 1), stands ? 0 : 1, 1e-6);
    EXPECT_NEAR(pixel(0, -3.3, 2), stands ? 0 : 1, 1e-6) << "the cover, which lies on the floor whatever the distance";
    EXPECT_NEAR(pixel(2, -3.3, 1), 1, 1e-6);
  }
}

TEST(LayersOnPlanes, WhatLiesIsAsSharpAsItsGround) {
  for (const auto shutter : {S::LayerShutter::Blurred, S::LayerShutter::Sharp}) {
    Film f;
    const auto wall = f.on_plane(kInPlan, 10, {0, 0}, about_x(0)), sign = f.lies(wall, kInPlan);
    f.box(sign, 0, 0, 1, 1);
    f.s.pkg->composition->nodes[wall]->world[0]->shutter = shutter;
    f.s.pkg->composition->nodes[sign]->world[0]->shutter = shutter == S::LayerShutter::Sharp ? S::LayerShutter::Blurred : S::LayerShutter::Sharp;
    f.s.tween(f.camera, P::Translation, f.whole, constant({0, 0, 20}), constant({10, 0, 20}));
    const FlatFrame at = f.draw(4, {16, 180});
    EXPECT_NEAR(along(at, 90, 0, 320).second, 160 - 4.25 * kUnit, 0.02);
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
