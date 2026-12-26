// Layers on planes that stand anywhere before the camera (world.h's Plane), among upright ones: against rays drawn at
// random, and what can be worked out by hand.
#include <algorithm>
#include <numeric>

#include "../src/order.h"
#include "world_cases.h"

namespace palladion::reference {
namespace {

using namespace testing;
using V3 = std::array<double, 3>;  // across, up, ahead

V3 operator*(double k, V3 a) { return {k * a[0], k * a[1], k * a[2]}; }
V3 operator+(V3 a, V3 b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
double dot(V3 a, V3 b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3 across(V3 a, V3 b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
V3 unit(V3 a) { return (1 / std::sqrt(dot(a, a))) * a; }

struct Eye {
  double lens = 20;  // pixels for one across at one ahead
  P2 middle{12, 8};
  V3 at{0, 0, 0}, right{1, 0, 0}, up{0, 1, 0}, ahead{0, 0, 1};
  void look(double yaw, double pitch) {
    ahead = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    right = {std::cos(yaw), 0, -std::sin(yaw)};
    up = across(ahead, right);
  }
};
struct Stand {
  V3 at, u, v;  // a point of the plane, and its two axes
};
std::array<double, 9> seen(const Stand& p, const Eye& e) {
  std::array<double, 9> m{};
  const V3 columns[3] = {p.u, p.v, p.at + (-1.0) * e.at};
  for (std::size_t k = 0; k < 3; ++k) {
    const double x = dot(columns[k], e.right), y = dot(columns[k], e.up), z = dot(columns[k], e.ahead);
    m[k] = e.lens * x + e.middle.x * z;
    m[3 + k] = -e.lens * y + e.middle.y * z;
    m[6 + k] = z;
  }
  return m;
}
// The picture's pixels in plan, `scale` units to one, about (12, 8); and as they are seen by an eye at the origin.
std::array<double, 9> in_plan(double scale) { return {scale, 0, -12 * scale, 0, -scale, 8 * scale, 0, 0, 1}; }
std::array<double, 9> as_seen(const Stand& p, const Eye& e) {
  const V3 n = across(p.u, p.v);
  // The ray (x - 12, 8 - y, lens) / lens, as rows of numbers by x, y and 1.
  const std::array<V3, 3> ray{V3{1 / e.lens, 0, -e.middle.x / e.lens}, V3{0, -1 / e.lens, e.middle.y / e.lens}, V3{0, 0, 1}};
  std::array<double, 9> m{};
  for (std::size_t k = 0; k < 3; ++k) {
    const double facing = (n[0] * ray[0][k] + n[1] * ray[1][k] + n[2] * ray[2][k]) / dot(n, p.at);
    m[k] = p.u[0] * ray[0][k] + p.u[1] * ray[1][k] + p.u[2] * ray[2][k] - dot(p.u, p.at) * facing;
    m[3 + k] = p.v[0] * ray[0][k] + p.v[1] * ray[1][k] + p.v[2] * ray[2][k] - dot(p.v, p.at) * facing;
    m[6 + k] = facing;
  }
  return m;
}

std::array<double, 9> after(const std::array<double, 9>& p, const std::array<double, 9>& q) {
  std::array<double, 9> m{};
  for (std::size_t k = 0; k < 27; ++k) m[k / 9 * 3 + k % 3] += p[k / 9 * 3 + k / 3 % 3] * q[k / 3 % 3 * 3 + k % 3];
  return m;
}

// One plane or two, and maybe something that lies on them, among upright layers.
World random_world(std::uint64_t seed, bool moves) {
  Random r{seed * 7919 + 3};
  World w;
  w.width = 24;
  w.height = 16;
  w.background = {r.unit(), r.unit(), r.unit()};
  Eye eye;
  eye.lens = std::exp(r.in(std::log(12), std::log(50)));
  std::array<Eye, 3> eyes{eye, eye, eye};
  const V3 by{r.in(-0.5, 0.5), r.in(-0.2, 0.2), r.in(-0.8, 0.8)}, was{r.in(-0.3, 0.3), r.in(-0.2, 0.2), r.in(-0.5, 0.5)};
  const double yaw = r.one_in(2) ? 0 : r.in(-0.1, 0.1), pitch = r.one_in(2) ? 0 : r.in(-0.3, 0.1);
  for (std::size_t k = 0; k < 3; ++k) {
    const double s = moves ? 0.5 * double(k) - 0.5 : 0;
    eyes[k].at = was + s * by;
    eyes[k].look(yaw + (moves ? 0.1 * s * yaw : 0), pitch);
  }
  const double lens = r.one_in(4) ? 0 : std::exp(r.in(1, 4)), focus = std::exp(r.in(0, 2.5));
  const bool meeting = seed > 20000 && seed < 30000;  // planes that cut one another in the frame
  const bool lit = seed > 12000 && !meeting;
  const auto content = [&](std::uint64_t k, bool images) {
    Picture p = testing::random_picture(seed * 37 + k, {.gradients = r.one_in(8), .groups = r.one_in(3), .images = images, .lit = lit, .edges = seed > 9000 && !lit && !meeting, .based = lit, .cast = lit});
    p.above_white = true;
    return std::make_shared<const Picture>(std::move(p));
  };
  const auto finish = [&](WorldLayer& l) {
    l.opacity = r.one_in(2) ? 1 : r.unit();
    l.brightness = r.one_in(2) ? 1 : std::exp(r.in(-1, 1.5));
    l.blend = r.one_in(5) ? Blend::Plus : l.leans() && r.one_in(6) ? Blend::Multiply : Blend::Normal;
  };
  // The upright ones, by an eye that moves as the planes' does.
  std::vector<double> z;
  for (int n = int(3.5 * r.unit()); n > 0; --n) z.push_back(std::exp(r.in(0.5, 2.8)));
  std::sort(z.rbegin(), z.rend());
  // Uprights of one layout keep their order though one is nearer than the next.
  if (z.size() > 1 && r.one_in(3)) std::swap(z[0], z[1]);
  for (std::size_t n = 0; n < z.size(); ++n) {
    WorldLayer l;
    l.picture = content(n, false);
    const P2 at{r.in(-4, 4), r.in(-3, 3)};
    const double size = std::exp(r.in(-0.5, 0.5));
    for (std::size_t k = 0; k < 3; ++k) {
      l.z[k] = z[n] - eyes[k].at[2] + eyes[1].at[2];
      const double large = size * z[n] / l.z[k];
      l.seen[k] = {large, 0, 0, large, at.x - eyes[k].at[0] * eye.lens / l.z[k], at.y + eyes[k].at[1] * eye.lens / l.z[k]};
    }
    l.blur = std::min(5.0, lens * std::fabs(1 / focus - 1 / z[n]));
    if (r.one_in(4)) {  // it was seen on a plane once
      l.upright = true;
      l.plane = Plane{};
      l.plane->lens = lens, l.plane->focus = focus, l.plane->most = 0.32 * 16, l.plane->fades = {1e-3, 1e-3};
      l.plane->drawing.fill({1, r.in(-0.3, 0.3), 0, r.in(-0.3, 0.3), 1, 0, r.in(-0.02, 0.02), r.in(-0.02, 0.02), 1});
      for (std::size_t k = 0; k < 3; ++k)
        l.plane->seen[k] = {z[n] * l.seen[k][0], z[n] * l.seen[k][2], z[n] * l.seen[k][4], z[n] * l.seen[k][1], z[n] * l.seen[k][3], z[n] * l.seen[k][5], 0, 0, z[n]};
    }
    finish(l);
    w.layers.push_back(std::move(l));
  }
  const std::size_t uprights = w.layers.size(), planes = meeting ? (r.one_in(3) ? 3 : 2) : r.one_in(2) ? 1 : 2;
  Stand before{};
  for (std::size_t n = 0; n < planes; ++n) {
    WorldLayer l;
    Plane p;
    const int kind = int(4 * r.unit());
    Stand s{{r.in(-2, 2), r.in(-1, 1), std::exp(r.in(0.7, 2.3))}, {1, 0, 0}, {0, 1, 0}};
    if (kind == 0) s.at[1] = r.one_in(5) ? r.in(0.3, 3) : -std::exp(r.in(-1.2, 1)), s.v = unit({0, r.in(-0.1, 0.1), 1});  // a floor or a ceiling
    if (kind == 1) s.u = unit({r.in(-0.2, 0.2), 0, r.one_in(2) ? 1.0 : -1.0}), s.at[0] = r.in(0.5, 3) * (r.one_in(2) ? 1 : -1);  // a wall
    if (kind > 1) s.u = unit({r.in(-1, 1), r.in(-0.3, 0.3), r.in(-1, 1)}), s.v = unit(across(s.u, unit({r.in(-0.5, 0.5), r.in(-0.5, 0.5), -1})));  // any
    if (uprights > 0 && yaw == 0 && pitch == 0 && r.one_in(4)) s = {{0, 0, z[0] + eyes[1].at[2]}, {1, 0, 0}, {0, 1, 0}};  // at one distance with one of them
    if (n > 0 && meeting) {  // through a place of the one before it that is in the frame
      const V3 ray{r.in(-10, 10) / eye.lens, r.in(-7, 7) / eye.lens, 1}, normal = across(before.u, before.v);
      const double far = dot(normal, before.at) / dot(normal, ray);
      if (far > 0.5 && far < 30) s.at = far * ray;
    } else if (n > 0 && r.one_in(2)) {  // beside the first, in its plane
      s = before;
      const double x = r.in(-1, 1), y = r.in(-1, 1), turn = r.in(-1, 1);
      s.at = s.at + x * s.u + y * s.v;
      const V3 u = s.u;
      s.u = std::cos(turn) * u + std::sin(turn) * s.v, s.v = std::cos(turn) * s.v + -std::sin(turn) * u;
    }
    before = s;
    for (std::size_t k = 0; k < 3; ++k) p.seen[k] = seen(s, eyes[k]);
    const bool plan = r.one_in(2);
    const auto drawing = [&] { return plan ? in_plan(s.at[2] / eye.lens * std::exp(r.in(-0.5, 0.8))) : as_seen(s, eye); };
    p.drawing.fill(drawing());
    const auto shifted = [&](Plane& of) {  // it slides in its layout meanwhile
      if (!moves || !r.one_in(3)) return;
      const double x = r.in(-3, 3), y = r.in(-3, 3), size = r.in(-0.2, 0.2);
      for (std::size_t k = 0; k < 3; ++k) of.drawing[k] = after(of.drawing[k], {1 + size * (double(k) - 1), 0, x * (double(k) - 1), 0, 1, y * double(k), 0, 0, 1});
    };
    shifted(p);
    p.lens = lens;
    p.focus = focus;
    p.most = 0.32 * 16;
    p.fades = {0.5, 1};
    l.plane = p;
    l.picture = content(10 + n, plan && kind > 1 && r.one_in(2));
    finish(l);
    const std::size_t ground = w.layers.size();
    w.layers.push_back(l);
    for (std::size_t u = 0; u < uprights; ++u)
      if (!w.layers[u].ground && r.one_in(3)) w.layers[u].ground = ground;
    for (std::size_t on_it = 0; on_it < 2 && r.one_in(3); ++on_it) {  // what lies on it, and on that
      WorldLayer on;
      on.plane = p;
      on.plane->seen.fill(seen({{0, 0, 2}, {1, 0, 0}, {0, 1, 0}}, eye));  // which doesn't count
      on.plane->drawing.fill(drawing());
      shifted(*on.plane);
      on.picture = content(20 + n + 10 * on_it, false);
      on.ground = ground + on_it;
      finish(on);
      w.layers.push_back(std::move(on));
    }
  }
  std::vector<std::size_t> paint(w.layers.size());
  std::iota(paint.begin(), paint.end(), std::size_t(0));
  for (std::size_t k = paint.size(); k > 1; --k) std::swap(paint[k - 1], paint[std::size_t(double(k) * r.unit())]);
  for (std::size_t k = 0; k < paint.size(); ++k) w.layers[k].painted = paint[k];
  return w;
}

TEST(Slant, Still) { agree(random_world, 1, 12, false, 4); }
TEST(Slant, Moving) { agree(random_world, 5012, 5, true, 3); }
// Of those with dense drawings one takes a quarter of an hour: these end within a minute or so.
TEST(Slant, Meeting) { agree(random_world, 20001, 0, false, 3, false, true, {20151, 20175, 20160, 20167, 20190, 20163}); }
TEST(Slant, MeetingInMotion) { agree(random_world, 25001, 0, true, 2, false, true, {25025}); }
TEST(Slant, SoftEdges) { agree(random_world, 9004, 5, false, 3, true); }
TEST(Slant, Lit) { agree(random_world, 12005, 5, false, 3, true); }
TEST(Slant, GivenStill) { agree_on_given(random_world, 1, 0, false, 4, 1, 10, 8, false, {211, 223, 249, 245, 202, 248, 250, 20}); }
TEST(Slant, GivenMoving) { agree_on_given(random_world, 1, 0, true, 3, 1, 14, 7, false, {5205, 5204, 5214, 5206}); }
TEST(Slant, GivenMeeting) { agree_on_given(random_world, 20001, 0, false, 3, 1, 10, 8, true, {20123, 20122, 20112, 20105}); }

// ---- by hand ---------------------------------------------------------------------------------------------------

// A floor 1.6 under the eye, in plan a pixel to the unit about the point under it.
WorldLayer floor_with(std::shared_ptr<const Picture> p, double lens = 0, double focus = 5, double most = 1000) {
  WorldLayer l;
  l.picture = std::move(p);
  Plane plane;
  plane.seen.fill(seen({{0, -1.6, 0}, {1, 0, 0}, {0, 0, 1}}, Eye{}));
  plane.lens = lens;
  plane.focus = focus;
  plane.most = most;
  plane.fades = {0.5, 1};
  l.plane = plane;
  return l;
}
WorldLayer at_distance(WorldLayer l, double z, std::size_t painted = 0) {
  l.z.fill(z);
  l.painted = painted;
  return l;
}

TEST(Slant, AFloorStaysWhole) {
  // Its horizon is the picture's middle, 8 rows down.
  const auto white = picture({box(-1e7, -10, 1e7, 1e7)});
  for (double lens : {0.0, 3.0, 40.0}) {
    World w{24, 16, {0, 0, 0}, {floor_with(white, lens)}};
    const WorldImage image = draw_layers(w);
    for (int j : {0, 4, 7, 8, 9, 12, 15})
      if (lens == 0 || j > 12 || lens < 40) near(image, 11, j, lens == 0 ? (j < 8 ? 0 : 1) : j > 9 ? 1 : j < 6 ? 0 : image.light[std::size_t(j) * 72 + 33], "a white floor");
    double all = 0;
    for (int j = 0; j < 16; ++j) all += image.light[std::size_t(j) * 72 + 33];
    if (lens < 40) EXPECT_NEAR(all, 8, 0.05) << "what the horizon loses below it has above";
  }
}

TEST(Slant, ALampOnTheFloor) {
  // It is spread over a disc of the size at its own place, whole.
  Eye eye;
  const double z = 4, lens = 40, focus = 8, size = 0.03;
  World w{40, 40, {0, 0, 0}, {floor_with(picture({box(0.3 - size / 2, z - size / 2, 0.3 + size / 2, z + size / 2)}, encoded(400)), lens, focus)}};
  eye.middle = {20, 20 - 2};
  w.layers[0].plane->seen.fill(seen({{0, -1.6, 0}, {1, 0, 0}, {0, 0, 1}}, eye));
  const double radius = 0.5 * lens * (1 / z - 1 / focus), area = size * size * 20 * 1.6 * 20 / (z * z * z);
  const WorldImage image = draw_layers(w);
  double all = 0;
  for (std::size_t p = 0; p < 1600; ++p) all += image.light[p * 3];
  EXPECT_NEAR(all / (400 * area), 1, 2e-3);
  const P2 centre{20 + 20 * 0.3 / z, 18 + 20 * 1.6 / z};
  // Of the lens's places those that see it lie the denser the more the disc grows towards them: by 20 / 32 a pixel here.
  for (const auto& [i, j] : {std::array{0, 0}, std::array{1, -1}, std::array{-1, 1}}) {
    const double down = (int(centre.y) + j + 0.5 - centre.y) / radius;
    near(image, int(centre.x) + i, int(centre.y) + j, 400 * area / (M_PI * radius * radius) * (1 + down * 0.625), "the disc");
  }
  near(image, int(centre.x), int(centre.y + radius + 2), 0, "past it");
}

TEST(Slant, WhereAFloorPassesUnderACard) {
  // At a distance of 5 the floor is 6.4 rows under the horizon, at 14.4.
  const auto floor = picture({box(-1e6, 0, 1e6, 1e6)}, 0.5), card = picture({box(-99, -99, 99, 99)});
  const double grey = decoded(0.5);
  World w{24, 16, {0, 0, 0}, {at_distance(still(card), 5), floor_with(floor)}};
  WorldImage image = draw_layers(w);
  near(image, 3, 13, 1, "the card before it");
  near(image, 3, 14, 0.4 * 1 + 0.6 * grey, "the line");
  near(image, 3, 15, grey, "the floor before the card");
  // A half-transparent one that stands on it has the floor behind it everywhere, and so has one that is only light.
  w.layers[0].ground = 1;
  w.layers[0].opacity = 0.5;
  image = draw_layers(w);
  for (int j : {10, 13, 14, 15}) near(image, 3, j, 0.5 + 0.5 * grey, "who stands on it");
  w.layers[0].blend = Blend::Plus;
  image = draw_layers(w);
  for (int j : {10, 13, 14, 15}) near(image, 3, j, 0.5 + grey, "light that stands on it");
  // A wall between them hides the one who stands behind it, and where the floor comes before the wall, that too.
  w.layers[0].blend = Blend::Normal;
  w.layers[0].z.fill(9);
  w.layers.insert(w.layers.begin() + 1, at_distance(still(picture({box(-99, -99, 99, 99)}, 0.7)), 5));
  w.layers[0].ground = 2;
  image = draw_layers(w);
  near(image, 3, 13, decoded(0.7), "the wall");
  near(image, 3, 15, 0.5 * decoded(0.7) + 0.5 * grey, "the page's rule: his share is the wall's, the rest the floor's");
}

TEST(Slant, TwoWallsThatCross) {
  // They meet at 45 degrees along the upright line 3 ahead of the eye.
  const double half = std::sqrt(0.5);
  const auto wall = [&](double lean, double white, std::size_t painted) {
    WorldLayer l = floor_with(picture({box(-50, -50, 50, 50)}, white));
    l.plane->seen.fill(seen({{0.03, 0, 3}, {half, 0, lean * half}, {0, 1, 0}}, Eye{}));
    l.painted = painted;
    return l;
  };
  World w{24, 16, {0, 0, 0}, {wall(1, 0.5, 0), wall(-1, 1, 1)}};
  const WorldImage image = draw_layers(w);
  // At 0.03 across the line is at 12.2: left of it the first is nearer.
  near(image, 11, 5, decoded(0.5), "the first");
  near(image, 13, 5, 1, "the second");
  near(image, 12, 5, 0.2 * decoded(0.5) + 0.8, "the line");
}

TEST(Slant, WhatEndsWhereItMeetsAnotherClosesTheCorner) {
  // Black, before white light, each to an edge that lies on the other: nothing comes through between them, in focus or out of it.
  const auto wall = [&](V3 u) {  // from x = 13.33 on
    WorldLayer l = floor_with(picture({box(12, -200, 300, 200)}, 0));
    l.plane->drawing.fill(in_plan(0.05));
    l.plane->seen.fill(seen({{0.2, 0, 3}, unit(u), {0, 1, 0}}, Eye{}));
    return l;
  };
  WorldLayer upright = still(picture({box(-200, -200, 200, 11.4)}, 0)), floor = floor_with(picture({box(-300, 8, 300, 200)}, 0));
  upright.z.fill(3);
  floor.plane->seen.fill(seen({{0, -3 * 3.4 / 20, 3}, {1, 0, 0}, {0, 0, -1}}, Eye{}));
  floor.plane->drawing.fill({0.05, 0, 0, 0, 0.05, -0.4, 0, 0, 1});
  floor.painted = 1;
  struct Case {
    const char* what;
    std::vector<WorldLayer> layers;
    std::array<int, 2> along;
  };
  for (Case c : {Case{"the corner of a room", {wall({-1, 0, -0.8}), wall({1, 0, -1.2})}, {0, 1}}, Case{"the corner of a house", {wall({-1, 0, 0.8}), wall({1, 0, 1.2})}, {0, 1}},
                 Case{"one behind the other", {wall({-1, 0, -0.8}), wall({1, 0, 0.5})}, {0, 1}}, Case{"a floor before a wall", {upright, floor}, {1, 0}}})
    for (const double lens : {0.0, 6.0, 14.0}) {  // with a larger one the floor comes too near for all of it
      for (WorldLayer& l : c.layers)
        if (l.plane)
          l.plane->lens = lens, l.plane->focus = 1.5;
        else
          l.blur = lens * (1 / 1.5 - 1.0 / 3);
      const WorldImage image = draw_layers(World{24, 16, {1, 1, 1}, c.layers});
      for (int k = -5; k <= 2; ++k) near(image, c.along[0] != 0 ? 12 : 13 + k, c.along[0] != 0 ? 11 + k : 7, 0, c.what);
    }
}

TEST(Slant, ACornerOfAPixel) {
  // A black plane comes before a white one that faces the eye, but for a corner of pixel (15, 6): x + y < 21.06.
  const double lean = 0.7, x = 3 * 5.0 / 20, y = 3 * (8 - (21.06 - 17)) / 20;
  WorldLayer white = floor_with(picture({box(-50, -50, 50, 50)})), black = floor_with(picture({box(-90, -90, 90, 90)}, 0));
  white.plane->seen.fill(seen({{0, 0, 3}, {1, 0, 0}, {0, 1, 0}}, Eye{}));
  const V3 u = unit({1, 1, 0}), v = unit({lean, -lean, -2 * lean * lean});  // both across (lean, -lean, 1)
  black.plane->seen.fill(seen({{x, y, 3}, u, v}, Eye{}));
  for (double lens : {0.0, 2.0}) {
    white.plane->lens = black.plane->lens = lens;
    const WorldImage image = draw_layers(World{24, 16, {0, 0, 0}, {white, black}});
    if (lens == 0) near(image, 15, 6, 0.06 * 0.06 / 2, "the corner");
    near(image, 13, 5, 1, "the white one");
    near(image, 18, 9, 0, "the black one");
    EXPECT_LE(image.error[(6 * 24 + 15) * 3], 0.25F);
  }
}

TEST(Slant, ACurvedEdgeInCoordinatesOfAnySize) {
  // A round fill with an edge of no width, seen a thousand times as large as it is drawn, and the edge said in other
  // coordinates still: as without an edge, nearer than what the stated error would tell.
  const auto round = [](double r) {
    const double k = 0.5522847498 * r;
    return Region{{{{r, 0}, {{3, {P2{r, k}, P2{k, r}, P2{0, r}}}, {3, {P2{-k, r}, P2{-r, k}, P2{-r, 0}}}, {3, {P2{-r, -k}, P2{-k, -r}, P2{0, -r}}}, {3, {P2{k, -r}, P2{r, -k}, P2{r, 0}}}}, true}}};
  };
  const auto drawn = [&](std::shared_ptr<const Picture> p) {
    WorldLayer card = floor_with(std::move(p));
    card.plane->seen.fill(seen({{0, 0, 3}, {150, 0, 0}, {0, 150, 0}}, Eye{}));
    return draw_layers(World{24, 16, {0, 0, 0}, {card}});
  };
  const WorldImage plain = drawn(picture({round(0.006)}));
  for (const double times : {1.0, 1.0 / 200, 200.0}) {
    auto p = picture({box(-0.01, -0.01, 0.01, 0.01)});
    auto e = std::make_shared<SoftEdge>();
    e->outline = round(0.006 * times);
    p->draws[0].edge = e;
    p->draws[0].to_edge = {times, 0, 0, times, 0, 0};
    const WorldImage image = drawn(p);
    double worst = 0;
    for (std::size_t k = 0; k < image.light.size(); ++k) worst = std::max(worst, std::fabs(encoded(image.light[k]) - encoded(plain.light[k])));
    EXPECT_LT(255 * worst, 0.1) << times;
  }
}

TEST(Slant, ASmallDisc) {
  // The edge of a card lies on the pixels' sides: of a disc of radius r about it 2 r / (3 pi) of the light crosses.
  for (double radius : {0.01, 0.06, 0.11, 0.3, 0.7}) {
    WorldLayer card = floor_with(picture({box(-50, -50, 0, 50)}), 2 * radius / (1.0 / 3 - 1.0 / 5));
    card.plane->seen.fill(seen({{0, 0, 3}, {1, 0, 0}, {0, 1, 0}}, Eye{}));
    const WorldImage image = draw_layers(World{24, 16, {0, 0, 0}, {card}});
    near(image, 12, 5, 2 * radius / (3 * M_PI), "past the edge");
    near(image, 11, 5, 1 - 2 * radius / (3 * M_PI), "within it");
  }
}

TEST(Slant, BehindWhomTheGroundStands) {
  // Two upright ones in the order of their layout though the first is the nearer, and a plane between the two: behind the
  // first of them, where that one shows and where it doesn't.
  WorldLayer first = at_distance(still(picture({box(0, 0, 12, 16)}, 0.5)), 5), second = at_distance(still(picture({box(0, 0, 24, 16)})), 6);
  WorldLayer plane = floor_with(picture({box(-50, -50, 50, 50)}, 0));
  plane.plane->seen.fill(seen({{0, 0, 5.5}, {1, 0, 0}, {0, 1, 0}}, Eye{}));
  const WorldImage image = draw_layers(World{24, 16, {0, 0, 0}, {first, second, plane}});
  near(image, 5, 5, 1, "both");
  near(image, 18, 5, 1, "the second alone");
}

// All that is in one plane is one drawing before the lens and the shutter act on it.
TEST(Slant, WhatASmallLampGivesOnAPlaneNearlyInFocus) {
  // In the middle of a pixel, a quarter of one wide, under a disc of a tenth: each quarter of the pixel has less light than gives anything.
  World w;
  w.width = w.height = 9;
  WorldLayer l = still(picture({box(4.375, 4.375, 4.625, 4.625)}, encoded(4)));
  l.plane = Plane{};
  for (auto& m : l.plane->seen) m = {10, 0, 0, 0, 10, 0, 0, 0, 10};
  l.plane->lens = 2, l.plane->focus = 20, l.plane->fades = {1e-3, 1e-3};  // 2 |1/20 - 1/10| = 0.1
  w.layers = {l};
  Picture none;
  none.width = none.height = 9;
  const auto of = give_layers(w, none, {{gives, 0.3}}, 1, std::vector<double>(81, 2e-3), 2).of.front();
  double sum = 0;
  for (int b = 0; b < 200; ++b)
    for (int a = 0; a < 200; ++a) {
      double light = 0;
      for (int k = 0; k < 400; ++k) {
        const double r = 0.05 * std::sqrt((k + 0.5) / 400), t = 2.399963 * k, x = 4.3 + 0.4 * (a + 0.5) / 200 + r * std::cos(t), y = 4.3 + 0.4 * (b + 0.5) / 200 + r * std::sin(t);
        light += std::fabs(x - 4.5) < 0.125 && std::fabs(y - 4.5) < 0.125 ? 4.0 / 400 : 0;
      }
      sum += std::max(0.0, 2 * light - 0.6) * 0.16 / 40000;
    }
  const std::size_t at = (4 * 9 + 4) * 4;
  EXPECT_NEAR(of.mean[at], sum, of.off[at] + 2e-3);
  EXPECT_GT(sum, 0.2);
  EXPECT_LT(of.off[at], 0.02);
}

TEST(Slant, OneDrawingBeforeTheLens) {
  const auto both = [](WorldLayer ground, WorldLayer cover, Blend blend, double opacity) {
    ground.painted = 0, cover.painted = 1, cover.blend = blend, cover.opacity = opacity;
    cover.ground = 0;
    return World{24, 16, {0.5, 0.5, 0.5}, {ground, cover}};
  };
  const double lens = 20;
  const auto tile = picture({box(-1, 4.2, 0.8, 8)});
  for (const bool moves : {false, true}) {
    const auto laid = [&](std::shared_ptr<const Picture> p) {
      WorldLayer l = floor_with(std::move(p), lens, 2);
      if (moves)
        for (std::size_t k = 0; k < 3; ++k) l.plane->seen[k] = seen({{0.1 * double(k), -1.6, 0.1 - 0.1 * double(k)}, {1, 0, 0}, {0, 0, 1}}, Eye{});
      return l;
    };
    World alone = both(laid(tile), laid(tile), Blend::Normal, 1);
    alone.layers.pop_back();
    const WorldImage ground = draw_layers(alone);
    // A black patch with the ground's own edges leaves a share of it and of what is behind, and no rim of light.
    const WorldImage dark = draw_layers(both(laid(tile), laid(picture({box(-1, 4.2, 0.8, 8)}, 0)), Blend::Normal, 0.75));
    // What multiplies by a half does so to the ground, and where that is clear to the scene behind.
    const WorldImage half = draw_layers(both(laid(tile), laid(picture({box(-90, 0.8, 90, 1e4)}, encoded(0.5))), Blend::Multiply, 1));
    const double behind = decoded(0.5);
    double most = 0;
    for (int j = 9; j < 16; ++j)
      for (int i = 0; i < 24; ++i) {
        const double v = ground.light[(std::size_t(j) * 24 + std::size_t(i)) * 3], cover = (v - behind) / (1 - behind);
        near(dark, i, j, cover * 0.25 + (1 - cover) * behind, "dark");
        if (j > 12) near(half, i, j, 0.5 * v, "half");
        most = std::max(most, std::min(cover, 1 - cover));
      }
    EXPECT_GT(most, 0.4) << "it is out of focus";
  }
}

TEST(Slant, OnePlaneThatIsSeenFromItsEdgeAtFirst) {
  World w{24, 16, {0, 0, 0}, {floor_with(picture({box(0, 0, 1, 1)})), floor_with(picture({box(0, 0, 1, 1)}, 0)), floor_with(picture({box(0, 0, 1, 1)}))}};
  for (std::size_t k = 0; k < 3; ++k) {
    // The third is beside the two, a little farther to the right.
    const double turn = 0.5 * M_PI - 0.2 * double(k);
    for (std::size_t l = 0; l < 3; ++l) w.layers[l].plane->seen[k] = seen({{l == 2 ? 0.1 : 0, 0.3 * double(l % 2), 5}, {std::cos(turn), 0, std::sin(turn)}, {0, 1, 0}}, Eye{});
    if (k == 0) EXPECT_FALSE(Stance::at(*w.layers[0].plane, 0));
  }
  w.layers[1].painted = 1, w.layers[2].painted = 2;
  EXPECT_EQ(drawings(w), (std::vector<std::vector<std::size_t>>{{0, 1}, {2}}));
}

TEST(Slant, EachFadesInItsPlaceBeforeTheEye) {
  // White and black over it, both as much there as f, before white: 1 - f is left.
  World w{24, 16, {1, 1, 1}, {floor_with(picture({box(-90, 0, 90, 90)})), floor_with(picture({box(-90, 0, 90, 90)}, 0))}};
  for (WorldLayer& l : w.layers) l.plane->fades = {3, 6};
  w.layers[1].ground = 0, w.layers[1].painted = 1;
  const WorldImage image = draw_layers(w);
  for (int j : {14, 15}) near(image, 7, j, 2 - 32 * std::log((j - 7.0) / (j - 8.0)) / 3, "both fade");
}

TEST(Slant, APavementDoesntCutWhoStandsOnTheRoadBesideIt) {
  World w{24, 16, {0, 0, 0}, {at_distance(still(picture({box(0, 0, 24, 16)})), 5), floor_with(picture({box(-90, 0, 0, 90)}, 0.5)), floor_with(picture({box(0, 0, 90, 90)}, 0.7))}};
  for (auto& column : w.layers[2].plane->seen) column = seen({{0, -1.6, 0}, {1, 0, 0}, {0, 0, 1}}, Eye{});
  w.layers[1].painted = 1, w.layers[2].painted = 2;
  near(draw_layers(w), 18, 15, decoded(0.7), "before him, who stands on nothing");
  w.layers[0].ground = 1;
  const WorldImage image = draw_layers(w);
  for (int i : {5, 18}) near(image, i, 15, 1, "whole");
}

}  // namespace
}  // namespace palladion::reference
