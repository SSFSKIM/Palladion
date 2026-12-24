// The camera's arithmetic for layers in the world (world_layers.h) against points of space put through a camera one by
// one: a layout's point is carried out into the world along its ray, and the world's point is seen by dividing by its
// depth. The camera here is matrices alone, in extended precision.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>

#include "palladion/eval/world_layers.h"

namespace palladion::eval {
namespace {

using schema::Stands;
using R = long double;
using V = std::array<R, 3>;

constexpr double kHeight = 8;

/// What a camera is made of: turned about the vertical, then pitched, then rolled, standing at `at`.
struct Setting {
  std::array<double, 3> at{};
  double yaw = 0, pitch = 0, roll = 0;
  double fov = 0.3947911196997615;  // 4 / tan(fov / 2) = 20
  Vec2d shift{};
  double frame_distance = 20;
  double zoom = 1, turn = 0;
  Vec2d move{};
};

/// The pose's axes in the world, as columns: right, up and back.
std::array<V, 3> axes(const Setting& s) {
  // Looking along +y with z up, then the turns in the camera's own axes.
  std::array<V, 3> m = {V{1, 0, 0}, V{0, 0, 1}, V{0, -1, 0}};
  const auto about = [&](std::size_t a, std::size_t b, R angle) {
    const V x = m[a], y = m[b];
    for (std::size_t k = 0; k < 3; ++k) {
      m[a][k] = std::cos(angle) * x[k] + std::sin(angle) * y[k];
      m[b][k] = std::cos(angle) * y[k] - std::sin(angle) * x[k];
    }
  };
  about(2, 0, s.yaw), about(1, 2, s.pitch), about(0, 1, s.roll);
  return m;
}
R dot(const V& a, const V& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

/// The view group's transform.
LayerMap frame(const Setting& s) {
  const double c = s.zoom * std::cos(s.turn), n = s.zoom * std::sin(s.turn);
  return {{c, n, -n, c, s.move[0], s.move[1]}, s.zoom};
}
SeeingCamera camera(const Setting& s) {
  const auto m = axes(s);
  std::array<double, 16> pose{};
  for (std::size_t c = 0; c < 3; ++c)
    for (std::size_t k = 0; k < 3; ++k) pose[c * 4 + k] = double(m[c][k]);
  pose[12] = s.at[0], pose[13] = s.at[1], pose[14] = s.at[2], pose[15] = 1;
  std::string why;
  const auto out = SeeingCamera::of(pose, s.fov, s.shift, s.frame_distance, kHeight, frame(s), why);
  EXPECT_TRUE(out) << why;
  return out.value_or(SeeingCamera{});
}

/// The eye: over the layout's point that the frame's transform puts in the middle, as far from the plane as the zoom says.
V eye(const Setting& s) {
  const auto m = axes(s);
  const R c = std::cos(R(s.turn)), n = std::sin(R(s.turn));
  const R x = -(c * s.move[0] + n * s.move[1]) / s.zoom, y = -(c * s.move[1] - n * s.move[0]) / s.zoom;
  const R ahead = s.frame_distance - R(s.frame_distance) / s.zoom;
  V out;
  for (std::size_t k = 0; k < 3; ++k) out[k] = s.at[k] + m[0][k] * x + m[1][k] * y - m[2][k] * ahead;
  return out;
}
R lens(const Setting& s) { return R(kHeight) / 2 / std::tan(R(s.fov) / 2); }
/// A point of the world on the screen, and its depth.
struct Shown {
  std::array<R, 2> at{};
  R depth = 0;
};
Shown show(const Setting& s, const V& p) {
  const auto m = axes(s);
  const V e = eye(s);
  const V q = {p[0] - e[0], p[1] - e[1], p[2] - e[2]};
  const R z = -dot(q, m[2]);
  const R x = lens(s) * dot(q, m[0]) / z + s.shift[0], y = lens(s) * dot(q, m[1]) / z + s.shift[1];
  const R c = std::cos(R(s.turn)), n = std::sin(R(s.turn));
  return {{c * x - n * y, n * x + c * y}, z};
}
/// Where a point of the picture lies in the world, `depth` ahead of the eye; `more`: moved on so far straight ahead.
V carry(const Setting& s, const std::array<R, 2>& p, R depth, R more = 0) {
  const auto m = axes(s);
  const R c = std::cos(R(s.turn)), n = std::sin(R(s.turn));
  const R x = (c * p[0] + n * p[1] - s.shift[0]) / lens(s), y = (c * p[1] - n * p[0] - s.shift[1]) / lens(s);
  V out = eye(s);
  for (std::size_t k = 0; k < 3; ++k) out[k] += depth * (m[0][k] * x + m[1][k] * y - m[2][k]) - more * m[2][k];
  return out;
}

struct Dice {
  std::mt19937_64 rng{20261224};
  double in(double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); }
  Setting setting(bool turned = true) {
    Setting s;
    s.at = {in(-30, 30), in(-30, 30), in(-5, 5)};
    if (turned) s.yaw = in(-3, 3), s.pitch = in(-1, 1), s.roll = in(-3, 3);
    s.fov = in(0.1, 1.5);
    s.shift = {in(-3, 3), in(-2, 2)};
    s.frame_distance = in(5, 40);
    s.zoom = std::exp(in(-1.2, 1.2)), s.turn = in(-3, 3);
    s.move = {in(-6, 6), in(-4, 4)};
    return s;
  }
};

constexpr std::array<Vec2d, 5> kPoints = {Vec2d{0, 0}, {7, 4}, {-7, 4}, {-7, -4}, {3.5, -1.25}};

TEST(WorldLayers, WhatTheEyeSeesAfterMovingIsThePlaneItLeft) {
  Dice dice;
  int seen = 0;
  for (int trial = 0; trial < 4000; ++trial) {
    const Setting then = dice.setting();
    Setting now = then;  // the pose keeps its axes; all the rest is another
    const Setting other = dice.setting(false);
    now.fov = other.fov, now.shift = other.shift, now.zoom = other.zoom, now.turn = other.turn, now.move = other.move;
    for (std::size_t k = 0; k < 3; ++k) now.at[k] = then.at[k] + dice.in(-6, 6);
    const double d0 = std::exp(dice.in(0, 6)), d = dice.in(0, 1) < 0.5 ? d0 : d0 * dice.in(0.5, 2);
    const Vec2d anchor = {dice.in(-7, 7), dice.in(-4, 4)};
    const LaidOut l = lay_out(Stands::World, std::nullopt, anchor, camera(then), d0);
    const SeenAt at = seen_by(l, camera(now), d);
    for (const Vec2d& x : kPoints) {
      const Vec2d laid = frame(then)(x);
      const Shown want = show(now, carry(then, {laid[0], laid[1]}, d0, d - d0));
      EXPECT_NEAR(double(want.depth), at.z, 1e-10 * (100 + std::fabs(at.z)));
      if (want.depth < 1) continue;  // behind, or nearer than a map is made for
      ++seen;
      const Vec2d got = at.map(x);
      const double off = std::hypot(double(want.at[0]) - got[0], double(want.at[1]) - got[1]);
      EXPECT_LE(off, 1e-10 * (100 + std::hypot(got[0], got[1]))) << "trial " << trial;
    }
  }
  EXPECT_GT(seen, 5000);
}

/// The camera turns: the anchor is where the world's point is seen, and the layer about it has the size of something as
/// large held up to the camera there.
TEST(WorldLayers, ATurnLeavesTheAnchorInTheWorldAndTheLayerFacing) {
  Dice dice;
  int seen = 0;
  for (int trial = 0; trial < 4000; ++trial) {
    const Setting then = dice.setting(), now = dice.setting();
    const double d0 = dice.in(5, 60);
    const Vec2d anchor = {dice.in(-7, 7), dice.in(-4, 4)};
    const Vec2d laid = frame(then)(anchor);
    const V p = carry(then, {laid[0], laid[1]}, d0);
    const Shown want = show(now, p);
    const SeenAt at = seen_by(lay_out(Stands::World, std::nullopt, anchor, camera(then), d0), camera(now), d0);
    EXPECT_NEAR(double(want.depth), at.z, 1e-9 * (100 + std::fabs(at.z)));
    if (want.depth < 1) continue;
    ++seen;
    const Vec2d got = at.map(anchor);
    EXPECT_LE(std::hypot(double(want.at[0]) - got[0], double(want.at[1]) - got[1]), 1e-9 * (100 + std::hypot(got[0], got[1])));
    // A unit of the layout is so long in the world, and so long on the screen at the anchor's depth.
    const R length = R(then.zoom) * d0 / lens(then);
    const auto& m = at.map.affine;
    EXPECT_NEAR(std::hypot(m[0], m[1]), double(length * lens(now) / want.depth), 1e-9 * std::hypot(m[0], m[1]));
    EXPECT_NEAR(m[0], m[3], 1e-9 * std::hypot(m[0], m[1]));
    EXPECT_NEAR(m[1], -m[2], 1e-9 * std::hypot(m[0], m[1]));
    EXPECT_NEAR(at.map.stroke, std::hypot(m[0], m[1]), 1e-9 * at.map.stroke);
  }
  EXPECT_GT(seen, 500);
}

/// Seen level, a drawn tree stands as straight as a pole beside it, wherever the camera has gone.
TEST(WorldLayers, ATreeStaysUprightUnderAnOrbitAndRollsWithTheCamera) {
  Dice dice;
  for (int trial = 0; trial < 500; ++trial) {
    Setting then = dice.setting(), now = dice.setting();
    then.pitch = now.pitch = 0;
    const Vec2d anchor = {dice.in(-3, 3), dice.in(-2, 2)};
    const Vec2d laid = frame(then)(anchor);
    const V foot = carry(then, {laid[0], laid[1]}, 20);
    V top = foot;
    top[2] += 1;
    // The way the pole points in the layout, and where that way points now.
    const auto pole = [&](const Setting& s) {
      const Shown a = show(s, foot), b = show(s, top);
      return std::array<R, 2>{b.at[0] - a.at[0], b.at[1] - a.at[1]};
    };
    if (show(now, foot).depth < 1) continue;
    const SeenAt at = seen_by(lay_out(Stands::World, std::nullopt, anchor, camera(then), 20), camera(now), 20);
    const auto first = pole(then), last = pole(now);
    // The layout's own direction of it: the frame's transform undone.
    const Vec2d up = {std::cos(-then.turn) * double(first[0]) - std::sin(-then.turn) * double(first[1]),
                      std::sin(-then.turn) * double(first[0]) + std::cos(-then.turn) * double(first[1])};
    const auto& m = at.map.affine;
    const Vec2d got = {m[0] * up[0] + m[2] * up[1], m[1] * up[0] + m[3] * up[1]};
    const double angle = std::atan2(got[0] * double(last[1]) - got[1] * double(last[0]), got[0] * double(last[0]) + got[1] * double(last[1]));
    EXPECT_NEAR(angle, 0, 1e-9) << "trial " << trial;
  }
  // Looking down at it, all the way round.
  Setting then;
  then.pitch = -0.4;
  const LaidOut l = lay_out(Stands::World, std::nullopt, {}, camera(then), 20);
  const V tree = carry(then, {0, 0}, 20);
  for (double yaw = 0; yaw < 6.3; yaw += 0.1) {
    Setting now = then;
    now.yaw = yaw;
    const auto m = axes(now);
    for (std::size_t k = 0; k < 3; ++k) now.at[k] = double(tree[k] + 20 * m[2][k]);
    const auto& a = seen_by(l, camera(now), 20).map.affine;
    EXPECT_NEAR(a[0], 1, 1e-9);
    EXPECT_NEAR(a[1], 0, 1e-9);
    EXPECT_NEAR(a[4], 0, 1e-9);
    EXPECT_NEAR(a[5], 0, 1e-9);
  }
  // Laid out looking straight down, there is no vertical to keep: the layout's own.
  then.pitch = -std::numbers::pi / 2 + 0.01;
  Setting now = then;
  now.roll = 0.5;
  const auto& a = seen_by(lay_out(Stands::World, std::nullopt, {}, camera(then), 20), camera(now), 20).map.affine;
  EXPECT_NEAR(std::atan2(a[1], a[0]), -0.5, 1e-9);
}

/// A camera that starts to turn after it has moved: nothing jumps, looking up or down too.
TEST(WorldLayers, ATurnBeginsWithoutAJump) {
  Dice dice;
  for (int trial = 0; trial < 500; ++trial) {
    const Setting then = dice.setting();
    Setting moved = then;
    for (std::size_t k = 0; k < 3; ++k) moved.at[k] += dice.in(-3, 3);
    Setting turned = moved;
    turned.yaw += 1e-7, turned.pitch += 1e-7;
    const LaidOut l = lay_out(Stands::World, std::nullopt, {2, -1}, camera(then), 30);
    const SeenAt a = seen_by(l, camera(moved), 30), b = seen_by(l, camera(turned), 30);
    if (a.z < 5 || std::fabs(axes(then)[2][2]) > 0.9) continue;
    for (const Vec2d& x : kPoints)
      EXPECT_LE(std::hypot(a.map(x)[0] - b.map(x)[0], a.map(x)[1] - b.map(x)[1]), 1e-3) << "trial " << trial;
  }
}

/// At the camera it was laid out for, a drawing given a distance is where it was, to the bit; and so it is where it
/// passes from one way of standing to another.
TEST(WorldLayers, NothingMovesAtTheMomentOfItsLayout) {
  Dice dice;
  for (int trial = 0; trial < 500; ++trial) {
    const SeeingCamera first = camera(dice.setting());
    std::optional<LayerMap> before;  // as the entry before it shows, at the camera of its moment
    LayerMap shown = first.frame;    // plain flat
    LaidOut l = lay_out(Stands::World, std::nullopt, {1, 1}, first, 12);
    EXPECT_EQ(seen_by(l, first, 12).map, shown);
    EXPECT_EQ(seen_by(l, first, 12).z, 12);
    double d = 12;
    for (const Stands next : {Stands::Fixed, Stands::World, Stands::Flat, Stands::Flat, Stands::Fixed, Stands::World, Stands::World}) {
      const SeeingCamera now = camera(dice.setting());
      before = seen_by(l, now, d).map;
      d = dice.in(3, 80);
      l = lay_out(next, before, {dice.in(-7, 7), 0}, now, d);
      EXPECT_EQ(seen_by(l, now, d).map, *before);
    }
    // Laid out again without the look it had: the layout's.
    l = lay_out(Stands::Fixed, std::nullopt, {}, first, 0);
    EXPECT_EQ(seen_by(l, first, 0).map, (LayerMap{}));
    const SeeingCamera now = camera(dice.setting());
    EXPECT_EQ(seen_by(lay_out(Stands::Flat, std::nullopt, {}, first, 0), now, 0).map, now.frame);
  }
}

/// What is flat keeps to the frame's transform from the look it began with; what is fixed keeps to nothing.
TEST(WorldLayers, FlatFollowsTheFrameAndFixedFollowsNothing) {
  Setting then, now;
  then.zoom = 2, then.turn = 0.3, then.move = {1, -2};
  now.zoom = 0.5, now.turn = -0.4, now.move = {-3, 1}, now.at = {5, 6, 7}, now.yaw = 0.4;
  const LayerMap look = {{0, 1.5, -1.5, 0, 2, 1}, 1.25};
  const LaidOut flat = lay_out(Stands::Flat, look, {}, camera(then), 0);
  const SeenAt a = seen_by(flat, camera(now), 0);
  const auto undone = [&](const Vec2d& p) {  // the layout's frame, undone
    const double x = (p[0] - then.move[0]) / then.zoom, y = (p[1] - then.move[1]) / then.zoom;
    return Vec2d{std::cos(then.turn) * x + std::sin(then.turn) * y, std::cos(then.turn) * y - std::sin(then.turn) * x};
  };
  for (const Vec2d& x : kPoints) {
    const Vec2d want = frame(now)(undone(look(x)));
    EXPECT_NEAR(a.map(x)[0], want[0], 1e-12);
    EXPECT_NEAR(a.map(x)[1], want[1], 1e-12);
  }
  EXPECT_DOUBLE_EQ(a.map.stroke, 1.25 * 0.5 / 2);
  EXPECT_DOUBLE_EQ(a.z, 40);  // the frame's plane, from an eye drawn back to twice its distance
  EXPECT_EQ(seen_by(lay_out(Stands::Flat, std::nullopt, {}, camera(then), 0), camera(now), 0).map, frame(now));
  EXPECT_EQ(seen_by(lay_out(Stands::Fixed, look, {}, camera(then), 0), camera(now), 0).map, look);
  EXPECT_EQ(seen_by(lay_out(Stands::Fixed, std::nullopt, {}, camera(then), 0), camera(now), 0).map, LayerMap{});
}

/// On the frame's plane the world and the flat drawings move alike under camera.frame.
TEST(WorldLayers, OnTheFramesPlaneAMoveOfTheFrameIsTodaysPanAndZoom) {
  Setting then, now;
  now.zoom = 1.6, now.turn = 0.2, now.move = {-2, 1};
  const SeenAt at = seen_by(lay_out(Stands::World, std::nullopt, {3, 1}, camera(then), 20), camera(now), 20);
  for (std::size_t k = 0; k < 6; ++k) EXPECT_NEAR(at.map.affine[k], frame(now).affine[k], 1e-12);
  EXPECT_NEAR(at.map.stroke, 1.6, 1e-12);
  EXPECT_NEAR(at.z, 12.5, 1e-12);
}

TEST(WorldLayers, TheFartherLiesBelowAndOnePlaneKeepsItsOrder) {
  Setting then, now;
  const auto stand = [&](const Setting& laid, Vec2d anchor, double d, const Setting& seen) {
    const LaidOut l = lay_out(Stands::World, std::nullopt, anchor, camera(laid), d);
    return standing(l, d, seen_by(l, camera(seen), d).z);
  };
  using Order = std::vector<std::uint32_t>;
  EXPECT_EQ(back_to_front(std::vector{stand(then, {}, 5, then), stand(then, {}, 90, then), stand(then, {4, 0}, 20, then)}),
            (Order{1, 2, 0}));
  // Two at one distance whose anchors the camera now sees one behind the other, each way round; and one that stands on
  // that plane though it was laid out by a camera that had gone on 3 units.
  Setting on = then;
  on.at = {0, 3, 0};
  for (const double yaw : {0.5, -0.5}) {
    now.yaw = yaw;
    const std::vector<StandingLayer> layers = {stand(then, {6, 0}, 20, now), stand(then, {-6, 0}, 20, now), stand(on, {0, 0}, 17, now),
                                               stand(then, {0, 0}, 20.5, now)};
    EXPECT_NE(layers[0].z, layers[1].z);
    const Order order = back_to_front(layers);
    EXPECT_LT(std::find(order.begin(), order.end(), 0u), std::find(order.begin(), order.end(), 1u));
    EXPECT_LT(std::find(order.begin(), order.end(), 1u), std::find(order.begin(), order.end(), 2u));
  }
}

// -- planes fixed in the world (WorldLayer.plane)

using Q = std::array<double, 4>;
Q about(const std::array<double, 3>& axis, double angle) {
  const double n = std::hypot(axis[0], axis[1], axis[2]), s = std::sin(angle / 2) / n;
  return {axis[0] * s, axis[1] * s, axis[2] * s, std::cos(angle / 2)};
}
/// `v` of the layout's camera's axes, right, up and back, turned by `q` and laid into the world: by v + 2 w (q x v) + 2 q x (q x v).
V placed(const Setting& s, const Q& q, const V& v) {
  const auto cross = [](const V& a, const V& b) { return V{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; };
  const V axis{q[0], q[1], q[2]}, once = cross(axis, v), twice = cross(axis, once);
  const auto m = axes(s);
  V out{};
  for (std::size_t j = 0; j < 3; ++j)
    for (std::size_t k = 0; k < 3; ++k) out[k] += m[j][k] * (v[j] + 2 * q[3] * once[j] + 2 * twice[j]);
  return out;
}
V plus(const V& a, const V& b, R by = 1) { return {a[0] + by * b[0], a[1] + by * b[1], a[2] + by * b[2]}; }
/// A plane through `at`, turned by `q` in the axes of `s`: where the ray of its eye through a place of its picture meets it,
/// in the plane's own coordinates; and how far along it, below 0 behind the eye.
struct Met {
  std::array<R, 2> at{};
  R along = 0;
};
Met met(const Setting& s, const V& at, const Q& q, const Setting& seer, const Vec2d& picture) {
  const V e = eye(seer), ray = plus(carry(seer, {picture[0], picture[1]}, 1), e, -1), n = placed(s, q, {0, 0, 1});
  const R t = dot(n, plus(at, e, -1)) / dot(n, ray);
  const V p = plus(plus(e, ray, t), at, -1);
  return {{dot(p, placed(s, q, {1, 0, 0})), dot(p, placed(s, q, {0, 1, 0}))}, t};
}
void expect_seen(const Homography& got, const Vec2d& x, const Shown& want, int trial) {
  const Vec3d g = got(x);
  if (want.depth < 0.5) return;
  EXPECT_LE(std::hypot(double(want.at[0]) - g[0] / g[2], double(want.at[1]) - g[1] / g[2]), 1e-9 * (100 + std::hypot(double(want.at[0]), double(want.at[1])))) << "trial " << trial;
}

TEST(WorldPlanes, ADrawingLiesWhereTheRaysOfItsLayoutMeetThePlane) {
  Dice dice;
  int seen = 0;
  for (int trial = 0; trial < 4000; ++trial) {
    const Setting then = dice.setting(), now = dice.setting();
    const Q q0 = about({dice.in(-1, 1), dice.in(-1, 1), dice.in(-1, 1)}, dice.in(-1.5, 1.5)), q = about({dice.in(-1, 1), dice.in(-1, 1), 0.1}, dice.in(-3, 3));
    const double d0 = std::exp(dice.in(0, 5)), d = d0 * dice.in(0.5, 2);
    const Vec2d anchor = {dice.in(-7, 7), dice.in(-4, 4)}, laid = frame(then)(anchor);
    const V a0 = carry(then, {laid[0], laid[1]}, d0), a = carry(then, {laid[0], laid[1]}, d0, d - d0);
    const LaidOut l = lay_on_plane(schema::LayerPlane::AsSeen, std::nullopt, anchor, camera(then), d0, q0);
    ASSERT_TRUE(l.plane->place);
    const Homography first = after(see(l.stands_on(d0, q0), camera(then)), *l.plane->place);
    const Homography later = after(see(l.stands_on(d, q), camera(now)), *l.plane->place);
    for (const Vec2d& x : kPoints) {
      const Vec2d p = frame(then)(x);
      const Met m = met(then, a0, q0, then, p);
      const Vec3d uv = (*l.plane->place)(x);
      EXPECT_EQ(uv[2] > 0, m.along > 0) << "what the ray meets behind the eye isn't shown";
      if (!(m.along > 1e-3 * d0 && m.along < 1e3 * d0)) continue;
      ++seen;
      EXPECT_NEAR(uv[2], double(d0 / m.along), 1e-9 * (1 + uv[2])) << "the scale of a card that isn't turned";
      EXPECT_LE(std::hypot(uv[0] / uv[2] - double(m.at[0]), uv[1] / uv[2] - double(m.at[1])), 1e-8 * (d0 + std::hypot(double(m.at[0]), double(m.at[1]))));
      const Vec3d f = first(x);
      EXPECT_LE(std::hypot(f[0] / f[2] - p[0], f[1] / f[2] - p[1]), 1e-8 * (100 + std::hypot(p[0], p[1]))) << "at its own layout it is as drawn";
      expect_seen(later, x, show(now, plus(a, placed(then, q, {m.at[0], m.at[1], 0}))), trial);
    }
  }
  EXPECT_GT(seen, 5000);
}

TEST(WorldPlanes, APlanHasItsTrueLengthsAndUnturnedItIsTheUprightCard) {
  Dice dice;
  for (int trial = 0; trial < 2000; ++trial) {
    const Setting then = dice.setting();
    Setting now = dice.setting();
    const Q q = about({dice.in(-1, 1), dice.in(-1, 1), dice.in(-1, 1)}, dice.in(-3, 3));
    const double d0 = std::exp(dice.in(0, 5)), d = d0 * dice.in(0.5, 2);
    const Vec2d anchor = {dice.in(-7, 7), dice.in(-4, 4)}, laid = frame(then)(anchor);
    const V a = carry(then, {laid[0], laid[1]}, d0, d - d0);
    const LaidOut l = lay_on_plane(schema::LayerPlane::InPlan, std::nullopt, anchor, camera(then), d0, {0.6, 0, 0, 0.8});
    const Homography later = after(see(l.stands_on(d, q), camera(now)), *l.plane->place);
    const R unit = then.zoom * d0 / lens(then);  // of the layout, on the plane
    for (const Vec2d& x : kPoints) expect_seen(later, x, show(now, plus(a, placed(then, q, {unit * (x[0] - anchor[0]), unit * (x[1] - anchor[1]), 0}))), trial);
    // The camera only moves: an upright card.
    now.yaw = then.yaw, now.pitch = then.pitch, now.roll = then.roll;
    const SeenAt card = seen_by(lay_out(Stands::World, std::nullopt, anchor, camera(then), d0), camera(now), d);
    if (card.z < 1) continue;
    for (const schema::LayerPlane how : {schema::LayerPlane::InPlan, schema::LayerPlane::AsSeen}) {
      const LaidOut p = lay_on_plane(how, std::nullopt, anchor, camera(then), d0, {0, 0, 0, 1});
      const Homography h = after(see(p.stands_on(d, {0, 0, 0, 1}), camera(now)), *p.plane->place);
      for (const Vec2d& x : kPoints) {
        const Vec3d g = h(x);
        EXPECT_NEAR(g[2], card.z, 1e-9 * (100 + d));
        EXPECT_LE(std::hypot(g[0] / g[2] - card.map(x)[0], g[1] / g[2] - card.map(x)[1]), 1e-8 * (100 + std::hypot(card.map(x)[0], card.map(x)[1])));
      }
      EXPECT_NEAR(p.plane->width * std::hypot(card.map.affine[0], card.map.affine[1]), card.map.stroke, 1e-9 * card.map.stroke);
    }
  }
}

/// A drawing goes on to another plane, and what lies on it with it: at that moment every place is where it was seen.
TEST(WorldPlanes, NothingMovesAsAPlaneChangesAndWhatLiesOnItIsCarriedOver) {
  Dice dice;
  int seen = 0;
  for (int trial = 0; trial < 2000; ++trial) {
    const Setting s0 = dice.setting();
    Setting s1 = s0, s2 = dice.setting();
    for (std::size_t k = 0; k < 3; ++k) s1.at[k] += dice.in(-1, 1);
    s1.yaw += dice.in(-0.2, 0.2);
    const Q q0 = about({1, 0.1, 0}, dice.in(-1.4, 1.4)), q1 = about({0.2, 1, 0}, dice.in(-1.2, 1.2));
    const LaidOut ground = lay_on_plane(schema::LayerPlane::InPlan, std::nullopt, {0, 0}, camera(s0), 20, q0);
    const WorldPlane before = ground.stands_on(22, q0);
    // On the ground: a plan, which comes to the ground's own places, and one as it was seen from another camera.
    const LaidOut plan = lie_on_plane(schema::LayerPlane::InPlan, ground.plane->place, std::nullopt, {3, 1}, camera(s1), before);
    EXPECT_EQ(*plan.plane->place, *ground.plane->place);
    const LaidOut painted = lie_on_plane(schema::LayerPlane::AsSeen, ground.plane->place, std::nullopt, {3, 1}, camera(s1), before);
    const Homography was = after(see(before, camera(s1)), *painted.plane->place);
    for (const Vec2d& x : kPoints)
      if (const Vec3d g = was(x), p = (*painted.plane->place)(x); g[2] / p[2] > 1)
        EXPECT_LE(std::hypot(g[0] / g[2] - frame(s1)(x)[0], g[1] / g[2] - frame(s1)(x)[1]), 1e-8 * (100 + std::hypot(frame(s1)(x)[0], frame(s1)(x)[1])));
    // The next entry of the ground, begun as it is seen, on a plane of its own.
    const Drawn as_seen{after(see(before, camera(s1)), *ground.plane->place), ground.plane->width};
    if (!(as_seen.seen({1, 1})[2] > 1)) continue;
    const LaidOut next = lay_on_plane(schema::LayerPlane::AsSeen, as_seen, {1, 1}, camera(s1), 15, q1);
    const WorldPlane plane = next.stands_on(15, q1);
    const std::optional<Homography> carried = meet(plane, camera(s1), see(before, camera(s1)), 1);
    if (!next.plane->place || !carried) continue;
    EXPECT_EQ(next.plane->width, ground.plane->width);
    ++seen;
    for (const Vec2d& x : kPoints) {
      // On the new plane the ground's own places and those of what lies on it stay one, from everywhere.
      const Homography a = after(see(plane, camera(s2)), *next.plane->place), b = after(see(plane, camera(s2)), after(*carried, *plan.plane->place));
      const Vec3d p = a(x), q = b(x);
      if (!(std::fabs(p[2]) > 1e-2 * std::hypot(p[0], p[1]))) continue;
      EXPECT_LE(std::hypot(p[0] / p[2] - q[0] / q[2], p[1] / p[2] - q[1] / q[2]), 1e-6 * (1 + std::hypot(p[0] / p[2], p[1] / p[2]))) << "trial " << trial;
    }
    // On its own plane again nothing changes, behind the eye neither.
    const std::optional<Homography> same = meet(before, camera(s1), see(before, camera(s1)), 1);
    if (!same) continue;
    for (std::size_t k = 0; k < 9; ++k) EXPECT_NEAR(same->m[k] / same->m[8], k % 4 == 0 ? 1 : 0, 1e-7);
  }
  EXPECT_GT(seen, 500);
}

TEST(WorldPlanes, APlaneThroughItsLayoutsEyeHasNoDrawingAsSeen) {
  const SeeingCamera c = camera({});
  // Turned upright and edge-on: about up by a right angle, at an anchor straight ahead.
  const Q edge = about({0, 1, 0}, std::numbers::pi / 2);
  EXPECT_FALSE(lay_on_plane(schema::LayerPlane::AsSeen, std::nullopt, {0, 0}, c, 20, edge).plane->place);
  EXPECT_TRUE(lay_on_plane(schema::LayerPlane::InPlan, std::nullopt, {0, 0}, c, 20, edge).plane->place);
  // A positive turn about up takes its right side away from the viewer.
  const LaidOut l = lay_on_plane(schema::LayerPlane::InPlan, std::nullopt, {0, 0}, c, 20, {0, 0, 0, 1});
  const Homography h = after(see(l.stands_on(20, about({0, 1, 0}, 0.3)), c), *l.plane->place);
  EXPECT_NEAR(h({1, 0})[2], 20 + std::sin(0.3), 1e-9);
  EXPECT_TRUE(flattens(Homography::of({1, 0, 2, 0, 3, 3})));
  EXPECT_FALSE(flattens(Homography::of({1e-6, 0, 0, 1e6, 3, 3})));
}

TEST(WorldLayers, TheLensSpreadsAFarPointByItsAperture) {
  const SeeingCamera c = camera({});
  EXPECT_NEAR(lens_disc(c, 0.35, 20, 0.1, 1e12, kHeight), 0.35, 1e-9);  // the frame's plane in focus: as wide as the lens
  EXPECT_EQ(lens_disc(c, 0.35, 12, 0.1, 12, kHeight), 0);
  EXPECT_EQ(lens_disc(c, 0, 12, 0.1, 1, kHeight), 0);
  EXPECT_NEAR(lens_disc(c, 0.35, 12, 0.1, 6, kHeight), 0.35 * 20 * (1.0 / 6 - 1.0 / 12), 1e-12);
  EXPECT_EQ(lens_disc(c, 0.01, 0.4, 0.1, 0.4, kHeight), 0);  // a close shot
  EXPECT_NEAR(lens_disc(c, 0.01, 0.4, 0.1, 0.8, kHeight), 0.01 * 20 * (1 / 0.4 - 1 / 0.8), 1e-12);
  EXPECT_EQ(lens_disc(c, 0.01, -3, 0.25, 2, kHeight), lens_disc(c, 0.01, 0.25, 0.25, 2, kHeight));  // no nearer than near
  EXPECT_DOUBLE_EQ(lens_disc(c, 0.01, 0, 0, 2, kHeight), 0.32 * kHeight);
  EXPECT_DOUBLE_EQ(lens_disc(c, 10, 100, 0.1, 1, kHeight), 0.32 * kHeight);
  EXPECT_EQ(near_fade(1, 20), 1);
  EXPECT_EQ(near_fade(0.75, 20), 0.5);
  EXPECT_EQ(near_fade(0.5, 20), 0);
  EXPECT_EQ(near_fade(-3, 20), 0);
  EXPECT_EQ(near_fade(0.05, 1), 1);
  EXPECT_NEAR(near_fade(0.0375, 1), 0.5, 1e-12);
  EXPECT_EQ(near_fade(0.025, 1), 0);
}

TEST(WorldLayers, ACameraThatShowsNoLayerIsNamed) {
  std::string why;
  const std::array<double, 16> pose = {1, 0, 0, 0, 0, 0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1};
  EXPECT_TRUE(SeeingCamera::of(pose, 0.4, {}, 20, 8, {}, why));
  for (const LayerMap& m : {LayerMap{{1, 0, 0, 2, 0, 0}, 1}, {{1, 0, 0, -1, 0, 0}, 1}, {{0, 0, 0, 0, 0, 0}, 1}, {{NAN, 0, 0, 1, 0, 0}, 1}}) {
    EXPECT_FALSE(SeeingCamera::of(pose, 0.4, {}, 20, 8, m, why));
    EXPECT_NE(why.find("view group"), std::string::npos);
  }
  EXPECT_FALSE(SeeingCamera::of(pose, 0, {}, 20, 8, {}, why));
  EXPECT_FALSE(SeeingCamera::of(pose, 3.2, {}, 20, 8, {}, why));
  std::array<double, 16> flat = pose;
  flat[0] = 0;
  EXPECT_FALSE(SeeingCamera::of(flat, 0.4, {}, 20, 8, {}, why));
}

TEST(WorldLayers, ACameraThatLooksAlongTheVerticalTurnsNoLayer) {
  const auto turn = [](const SeeingCamera& then, const SeeingCamera& now) {
    const auto m = seen_by(lay_out(Stands::World, std::nullopt, {0, 0}, then, 20), now, 20).map.affine;
    return std::atan2(m[1], m[0]);
  };
  // Straight down by numbers that are exact, as a camera without a rotation; and at 70 degrees from the horizontal.
  std::string why;
  const std::array<double, 16> pose{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 20, 1};
  const auto down = SeeingCamera::of(pose, 0.4, {}, 20, kHeight, {}, why);
  ASSERT_TRUE(down) << why;
  Setting s;
  s.pitch = -70 * std::numbers::pi / 180;
  EXPECT_NEAR(turn(camera(s), *down), 0, 1e-9) << "laid out leaning, seen from the top";
  s.pitch = 0;
  EXPECT_NEAR(turn(*down, camera(s)), 0, 1e-9) << "laid out from the top, seen level";
  s.pitch = -1e-5 * std::numbers::pi / 180;
  EXPECT_NEAR(turn(*down, camera(s)), 0, 1e-9) << "and from just beside level";
}

}  // namespace
}  // namespace palladion::eval
