#include "palladion/render/cuts/faces.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <random>
#include <set>
#include <utility>

namespace {
using namespace palladion::render::cuts;
using Shape = palladion::schema::CutterShape;
using U = std::uint32_t;
constexpr double kPi = std::numbers::pi;

Affine placed(double sx, double sy, double sz, Vec3 at = {}, double turn = 0, double tilt = 0) {
  const double c = std::cos(turn), s = std::sin(turn), d = std::cos(tilt), e = std::sin(tilt);
  const Affine size{sx, 0, 0, 0, sy, 0, 0, 0, sz, 0, 0, 0}, about_z{c, s, 0, -s, c, 0, 0, 0, 1, 0, 0, 0}, about_x{1, 0, 0, 0, d, e, 0, -e, d, at[0], at[1], at[2]};
  return after(about_x, after(about_z, size));
}
Affine placed(double size, Vec3 at = {}, double turn = 0, double tilt = 0) { return placed(size, size, size, at, turn, tilt); }

/// Rows of points around the axis, closed at the ends or into a ring.
Solid turned(int n, int rows, bool ring, auto&& profile) {
  std::vector<float> p;
  std::vector<U> t;
  for (int r = 0; r < rows; ++r)
    for (int k = 0; k < n; ++k) {
      const auto [d, z] = profile(double(r) / (ring ? rows : rows - 1));
      p.insert(p.end(), {float(d * std::cos(2 * kPi * k / n)), float(d * std::sin(2 * kPi * k / n)), float(z)});
    }
  for (int r = 0; r < rows - (ring ? 0 : 1); ++r)
    for (int k = 0; k < n; ++k) {
      const U a = r * n + k, b = r * n + (k + 1) % n, c = (r + 1) % rows * n + (k + 1) % n, d = (r + 1) % rows * n + k;
      t.insert(t.end(), {a, b, c, a, c, d});
    }
  return Solid(p, t);
}
const Solid& ball() {  // of radius 1
  static const Solid s = turned(360, 181, false, [](double t) { return std::pair{t == 0 || t == 1 ? 0. : std::sin(kPi * t), -std::cos(kPi * t)}; });
  return s;
}
const Solid& torus() {  // radii 1 and 0.4
  static const Solid s = turned(360, 180, true, [](double t) { return std::pair{1 + .4 * std::cos(2 * kPi * t), .4 * std::sin(2 * kPi * t)}; });
  return s;
}
const Solid& cube() {  // of side 1
  static const Solid s = [] {
    std::vector<float> p;
    for (int k = 0; k < 8; ++k) p.insert(p.end(), {k & 1 ? .5f : -.5f, k & 2 ? .5f : -.5f, k & 4 ? .5f : -.5f});
    return Solid(p, std::vector<U>{0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5});
  }();
  return s;
}

/// The part's area in the world, where the cutter stands under `m`. Triangles must be seen from inside the cutter.
double area(const Faces& f, std::size_t part, const Affine& m) {
  double out = 0;
  for (U k = part ? f.ends[part - 1] : 0; k < f.ends[part]; k += 3) {
    Vec3 p[3], q[3];
    for (int j = 0; j < 3; ++j) {
      const auto& v = f.points[f.triangles[k + j]];
      q[j] = {v[0], v[1], v[2]}, p[j] = mapped(m, q[j]);
    }
    const auto normal = [](const Vec3 (&c)[3]) {
      const Vec3 a{c[1][0] - c[0][0], c[1][1] - c[0][1], c[1][2] - c[0][2]}, b{c[2][0] - c[0][0], c[2][1] - c[0][1], c[2][2] - c[0][2]};
      return Vec3{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    };
    const Vec3 n = normal(p), l = normal(q);
    out += std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) / 2;
    const auto& into = f.normals[f.triangles[k]];
    EXPECT_GE(l[0] * into[0] + l[1] * into[1] + l[2] * into[2], -1e-10);  // but for thin ones as single numbers have them
  }
  return out;
}

struct Body {
  const Solid* solid;
  Affine at;  // in the world
};
Faces cut(Shape shape, const Affine& cutter, const std::vector<Body>& bodies, const std::vector<std::pair<Shape, Affine>>& others = {}, const Fineness& fine = {}) {
  std::vector<Part> parts;
  const Affine back = inverse(cutter);
  for (const Body& b : bodies) {
    Part p{{{b.solid, after(back, b.at)}}, b.solid->volume() * std::abs(determinant(b.at)), {}};
    for (const auto& [s, at] : others) p.others.push_back({s, after(inverse(at), cutter)});
    parts.push_back(std::move(p));
  }
  return faces(shape, parts, fine);
}
constexpr double kTurns[][2] = {{0, 0}, {0.3, 0.7}, {2.1, -1.2}, {4, 2.6}};

TEST(Faces, RingsOfBallsInOneAnother) {
  for (const auto& [turn, tilt] : kTurns)
    for (const double h : {0., .2, -.55, .85}) {
      // Three balls about one middle, given in any order; the plane at height h over it.
      const Affine plane = after(placed(1, {}, turn, tilt), placed(1, {0, 0, h}));
      const double r[3] = {.6, 1, .8};
      const Faces f = cut(Shape::HalfSpace, plane, {{&ball(), placed(r[0])}, {&ball(), placed(r[1])}, {&ball(), placed(r[2])}});
      const auto disc = [&](double q) { return kPi * std::max(0., q * q - h * h); };
      EXPECT_NEAR(area(f, 0, plane), disc(.6), 2e-3);
      EXPECT_NEAR(area(f, 2, plane), disc(.8) - disc(.6), 2e-3);
      EXPECT_NEAR(area(f, 1, plane), disc(1) - disc(.8), 2e-3);
    }
}

TEST(Faces, ABallCutByABall) {
  // Two spheres' cap: the part of the cutter's surface that lies in the body, whichever way its charts lie.
  for (const auto& [turn, tilt] : kTurns)
    for (const double d : {.3, .9, 1.2, 1.45}) {
      const double r = .5, R = 1;  // cutter, body
      const Affine cutter = placed(2 * r, {}, turn, tilt);
      const Faces f = cut(Shape::Ball, cutter, {{&ball(), placed(R, {d * .6, 0, d * .8})}});
      const double x = (r * r - R * R + d * d) / (2 * d);  // of the plane of their circle, from the cutter
      const double expected = d + r <= R ? 4 * kPi * r * r : 2 * kPi * r * std::clamp(r - x, 0., 2 * r);
      EXPECT_NEAR(area(f, 0, cutter), expected, 4e-3) << d;
    }
}

TEST(Faces, ATorusThroughItsMiddle) {
  const Affine flat = placed(1), upright = placed(1, {}, .4, kPi / 2);
  EXPECT_NEAR(area(cut(Shape::HalfSpace, flat, {{&torus(), placed(1)}}), 0, flat), 4 * kPi * .4, 3e-3);  // a ring
  EXPECT_NEAR(area(cut(Shape::HalfSpace, upright, {{&torus(), placed(1)}}), 0, upright), 2 * kPi * .16, 1e-3);  // two discs
  // A cylinder about its axis through the middle of the tube: a band 0.8 high, and no more.
  const Affine tube = placed(2, 2, 3);
  EXPECT_NEAR(area(cut(Shape::Cylinder, tube, {{&torus(), placed(1)}}), 0, tube), 2 * kPi * .8, 5e-3);
}

TEST(Faces, ACornerTakenOutOfACube) {
  for (const auto& [turn, tilt] : kTurns) {
    const Affine all = placed(3, {5, -2, 1}, turn, tilt), box = after(all, placed(1, {.5, .5, .5}));
    // An eighth: three quarters of a side each.
    EXPECT_NEAR(area(cut(Shape::Box, box, {{&cube(), all}}), 0, box), 3 * 9 / 4., 1e-5);
    // From the whole middle, all of the box's own surface.
    const Affine inner = after(all, placed(.5));
    EXPECT_NEAR(area(cut(Shape::Box, inner, {{&cube(), all}}), 0, inner), 6 * 9 / 4., 1e-5);
    // Mirrored bodies stay bodies.
    const Affine turned_over = after(all, placed(-1, 1, 1));
    EXPECT_NEAR(area(cut(Shape::Box, box, {{&cube(), turned_over}}), 0, box), 3 * 9 / 4., 1e-5);
  }
}

TEST(Faces, ACylinderThroughACube) {
  const Affine drill = placed(.4, .4, 2, {.1, -.05, 0});
  EXPECT_NEAR(area(cut(Shape::Cylinder, drill, {{&cube(), placed(1)}}), 0, drill), 2 * kPi * .2, 1e-3);  // through
  const Affine blind = placed(.4, .4, 1, {.1, -.05, .5});
  EXPECT_NEAR(area(cut(Shape::Cylinder, blind, {{&cube(), placed(1)}}), 0, blind), kPi * .2 + kPi * .04, 1e-3);  // and its floor
}

TEST(Faces, ACylinderThroughTheCornersOfABody) {
  // An upright square whose edges are chords of the round: what is left of the cutter's side is nothing but its four corners'
  // lines, and of its ends nothing. Then one that a cube's four corners' edges lie on, and that ends within it.
  const double across = std::sqrt(2.);
  const Affine through = placed(across, across, 3), within = placed(across, across, .5);
  EXPECT_NEAR(area(cut(Shape::Cylinder, through, {{&cube(), placed(1)}}), 0, through), 0, 1e-5);
  EXPECT_NEAR(area(cut(Shape::Cylinder, within, {{&cube(), placed(1)}}), 0, within), 2, 1e-5);  // two squares
  // A channel along a wider body, its corners on the cylinder's round.
  const Affine half = placed(across, across, 3, {.5, 0, 0});
  EXPECT_NEAR(area(cut(Shape::Cylinder, half, {{&cube(), placed(2, 1, 1)}}), 0, half), kPi / 4 * across, 2e-3);
}

TEST(Faces, WhereItLiesInTheBodysOwnSurfaceThereIsNone) {
  const Affine top = placed(1, {0, 0, .5});  // all over the cube is taken: nothing of it
  EXPECT_TRUE(cut(Shape::HalfSpace, top, {{&cube(), placed(1)}}).empty());
  EXPECT_TRUE(cut(Shape::HalfSpace, placed(1, 1, -1, {0, 0, .5}), {{&cube(), placed(1)}}).empty());  // and all of it
  // A box as wide as the cube takes its upper half: one face, not five.
  const Affine half = placed(1, 1, .5, {0, 0, .25});
  EXPECT_NEAR(area(cut(Shape::Box, half, {{&cube(), placed(1)}}), 0, half), 1, 1e-6);
}

TEST(Faces, TwoCuttersOfOneBody) {
  const std::vector<Body> body{{&cube(), placed(1)}};
  const Affine up = placed(1, {0, 0, .2}), down = placed(1, 1, -1, {0, 0, -.2});
  // A slab is left: a whole face on both sides.
  EXPECT_NEAR(area(cut(Shape::HalfSpace, up, body, {{Shape::HalfSpace, down}}), 0, up), 1, 1e-6);
  // They meet: nothing is left, and no sheet without thickness.
  const Affine from_below = placed(1, 1, -1, {0, 0, .2});
  EXPECT_TRUE(cut(Shape::HalfSpace, up, body, {{Shape::HalfSpace, from_below}}).empty());
  // A ball takes a round out of the plane's face.
  const Affine round = placed(.5, {0, 0, .2});
  EXPECT_NEAR(area(cut(Shape::HalfSpace, up, body, {{Shape::Ball, round}}), 0, up), 1 - kPi / 16, 1e-4);
  EXPECT_NEAR(area(cut(Shape::Ball, round, body, {{Shape::HalfSpace, up}}), 0, round), 2 * kPi / 16, 1e-3);
}

TEST(Faces, SeveralMeshesBoundOneBody) {
  // A ball in three pieces, none of them closed, one of which stands elsewhere in a space of its own.
  std::vector<float> p[3];
  std::vector<U> t[3];
  const auto& all = ball().triangles();
  for (std::size_t k = 0; k < all.size(); ++k) {
    const Vec3 a = ball().point(all[k].corners[0]);
    const int n = a[2] > .3 ? 2 : a[0] > 0;
    for (const U c : all[k].corners) {
      const Vec3 v = ball().point(c);
      t[n].push_back(U(t[n].size()));
      for (int i = 0; i < 3; ++i) p[n].push_back(float(n == 2 ? v[std::size_t(i)] * 2 - 3 : v[std::size_t(i)]));
    }
  }
  const Solid pieces[3]{{p[0], t[0]}, {p[1], t[1]}, {p[2], t[2]}};
  const Affine own[3]{placed(1), placed(1), {.5, 0, 0, 0, .5, 0, 0, 0, .5, 1.5, 1.5, 1.5}};
  for (const auto& [turn, tilt] : kTurns)
    for (const Shape shape : {Shape::HalfSpace, Shape::Box, Shape::Ball, Shape::Cylinder}) {
      const Affine cutter = placed(1.1, {.2, .1, .3}, turn, tilt), back = inverse(cutter);
      Part one{{}, 1, {}};
      for (int k = 0; k < 3; ++k) one.pieces.push_back({&pieces[k], after(back, own[k])});
      EXPECT_NEAR(volume(one.pieces) * determinant(cutter), ball().volume(), 1e-5);
      const Part whole{{{&ball(), back}}, 1, {}};
      EXPECT_NEAR(area(faces(shape, {&one, 1}), 0, cutter), area(faces(shape, {&whole, 1}), 0, cutter), 1e-5);
    }
}

TEST(Faces, AHoleIsClosedStraight) {
  // A cube without its lid's half: the plane's face runs straight across the gap.
  std::vector<float> p;
  std::vector<U> t;
  for (U k = 0; k < 8; ++k)
    for (const double x : cube().point(k)) p.push_back(float(x));
  bool gone = false;
  for (const auto& tri : cube().triangles()) {
    const bool lid = std::ranges::all_of(tri.corners, [](U c) { return c >= 4; });
    if (lid && !std::exchange(gone, true)) continue;
    t.insert(t.end(), tri.corners.begin(), tri.corners.end());
  }
  const Solid torn(p, t);
  const Affine upright = placed(1, {}, 0, kPi / 2);
  EXPECT_NEAR(area(cut(Shape::HalfSpace, upright, {{&torn, placed(1)}}), 0, upright), 1, 1e-6);
}

TEST(Faces, OverlappingShellsAreOneBody) {
  // One mesh of two cubes that overlap by half.
  std::vector<float> p;
  std::vector<U> t;
  for (int c = 0; c < 2; ++c) {
    const U first = U(p.size() / 3);
    for (U k = 0; k < 8; ++k) {
      const Vec3 v = cube().point(k);
      p.insert(p.end(), {float(v[0] + .5 * c), float(v[1]), float(v[2])});
    }
    for (const auto& tri : cube().triangles())
      for (const U k : tri.corners) t.push_back(first + k);
  }
  const Solid both(p, t);
  const Affine plane = placed(1, {0, 0, .1});
  EXPECT_NEAR(area(cut(Shape::HalfSpace, plane, {{&both, placed(1)}}), 0, plane), 1.5, 1e-6);
}

TEST(Faces, ABallWhoseMiddleLiesInASideOrACorner) {
  // Straight in the cube, so that outlines go right through the poles of the ball's charts.
  for (const double size : {.3, .5, .8})
    for (int x = -1; x <= 1; ++x)
      for (int y = -1; y <= 1; ++y)
        for (int z = -1; z <= 1; ++z)
          for (const double turn : {0., kPi / 4}) {
            const Affine ball_at = placed(size, {x * .5, y * .5, z * .5}, turn);
            const double share = 1. / (1 << (std::abs(x) + std::abs(y) + std::abs(z)));
            EXPECT_NEAR(area(cut(Shape::Ball, ball_at, {{&cube(), placed(1)}}), 0, ball_at), kPi * size * size * share, 3e-3) << size << " " << x << " " << y << " " << z << " " << turn;
          }
}

/// Every edge of a face is shared by two triangles, or lies on the body's skin: no crack.
TEST(Faces, HasNoCracksWithinAChart) {
  std::mt19937 rng(3);
  std::uniform_real_distribution<double> any(-1, 1);
  for (int round = 0; round < 12; ++round) {
    const auto shape = Shape(round % 4);
    const Affine cutter = placed(1.1, {.4 * any(rng), .4 * any(rng), .4 * any(rng)}, 3 * any(rng), 3 * any(rng));
    const Faces f = cut(shape, cutter, {{&torus(), placed(1)}, {&ball(), placed(.7, {.3, .1, 0})}});
    std::map<std::pair<U, U>, int> edges;
    for (std::size_t k = 0; k < f.triangles.size(); k += 3)
      for (int j = 0; j < 3; ++j) ++edges[{f.triangles[k + j], f.triangles[k + (j + 1) % 3]}];
    for (const auto& [e, n] : edges) ASSERT_EQ(n, 1);
    const Affine to_ball = inverse(placed(.7, {.3, .1, 0}));
    for (const auto& [e, n] : edges) {
      if (edges.contains({e.second, e.first})) continue;
      // On the skin of one of the two, or on the chart's border.
      const auto &a = f.points[e.first], &b = f.points[e.second];
      const Vec3 m{(double(a[0]) + b[0]) / 2, (double(a[1]) + b[1]) / 2, (double(a[2]) + b[2]) / 2}, w = mapped(cutter, m), l = mapped(to_ball, w);
      const double d = std::hypot(std::hypot(w[0], w[1]) - 1, w[2]) - .4, r = std::sqrt(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]) - 1;
      const double x = std::abs(m[0]), y = std::abs(m[1]), z = std::abs(m[2]);
      const bool border = shape == Shape::Box ? int(x > .499999) + int(y > .499999) + int(z > .499999) >= 2
                          : shape == Shape::Ball ? std::abs(x - y) < 1e-5 || std::abs(y - z) < 1e-5 || std::abs(x - z) < 1e-5
                          : shape == Shape::Cylinder ? z > .499999 || std::abs(x - y) < 1e-5
                                                     : false;
      EXPECT_TRUE(std::min(std::abs(d), std::abs(r)) < 2e-3 || border) << round << " " << d << " " << r;
    }
  }
}

/// The charts of a cutter meet in the same places: seen as one surface, by where its points are, it ends only at the skin.
TEST(Faces, HasNoCracksBetweenCharts) {
  std::mt19937 rng(5);
  std::uniform_real_distribution<double> any(-1, 1);
  using P = std::array<float, 3>;
  std::size_t open = 0;
  for (int round = 0; round < 24; ++round) {
    const auto shape = Shape(1 + round % 3);
    const bool within = round < 12;  // the ball's own skin is not reached then
    const Affine cutter = placed(within ? .7 : 1.1, {.4 * any(rng), .4 * any(rng), .4 * any(rng)}, 3 * any(rng), 3 * any(rng));
    const Fineness fine{std::pow(10, -1.3 + .6 * any(rng)), std::pow(10, -1.2 + .6 * any(rng))};
    std::vector<Body> bodies{{&ball(), placed(within ? 1.5 : 1)}};
    if (round % 2) bodies.push_back({&torus(), placed(.5, {.1, 0, .1}, 0, .5)});
    const Faces f = cut(shape, cutter, bodies, {}, fine);
    std::map<std::pair<P, P>, int> edges;
    for (std::size_t k = 0; k < f.triangles.size(); k += 3) {
      const P p[3] = {f.points[f.triangles[k]], f.points[f.triangles[k + 1]], f.points[f.triangles[k + 2]]};
      for (int j = 0; j < 3; ++j)
        if (p[j] != p[(j + 1) % 3]) ++edges[{p[j], p[(j + 1) % 3]}];
    }
    const double apart = std::max(3e-4, fine.rim * fine.rim);
    for (const auto& [e, n] : edges) {
      const auto back = edges.find({e.second, e.first});
      if (back != edges.end() && back->second == n) continue;
      ++open;
      const Vec3 m{(double(e.first[0]) + e.second[0]) / 2, (double(e.first[1]) + e.second[1]) / 2, (double(e.first[2]) + e.second[2]) / 2}, w = mapped(cutter, m);
      const double r = std::abs(std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]) - 1);
      EXPECT_TRUE(!within && r < apart) << round << " " << m[0] << " " << m[1] << " " << m[2] << " " << r;
    }
  }
  EXPECT_GT(open, 1000u);  // of the skin's
}

TEST(Faces, RandomPlacesAreWhereTheFacesAre) {
  // The faces' area of random cuts of nests, against points strewn over the cutter's surface and asked one by one.
  std::mt19937 rng(11);
  std::uniform_real_distribution<double> any(-1, 1);
  for (int round = 0; round < 24; ++round) {
    const auto shape = Shape(round % 4);
    const Affine cutter = placed(1.3 + .4 * any(rng), {.6 * any(rng), .6 * any(rng), .6 * any(rng)}, 3 * any(rng), 3 * any(rng));
    const Affine second = placed(.8, {.6 * any(rng), .6 * any(rng), .6 * any(rng)}, 3 * any(rng), 3 * any(rng));
    const auto other = Shape(rng() % 4);
    const std::vector<Body> bodies{{&ball(), placed(1)}, {&cube(), placed(.9, {.2, 0, .1}, .4, .8)}, {&torus(), placed(.5, {-.2, .1, 0}, 0, .5)}};
    const Faces f = cut(shape, cutter, bodies, {{other, second}});
    // Points of the surface in the cutter's space, evenly by its area there (which the uniform size keeps).
    constexpr int kCount = 60000;
    double all = 0, expected[3]{};
    std::vector<Vec3> at;
    for (int k = 0; k < kCount; ++k) {
      const double a = any(rng) / 2, b = any(rng) / 2;
      switch (shape) {
        case Shape::HalfSpace: all = 16, at.push_back({4 * a, 4 * b, 0}); break;
        case Shape::Box: {
          all = 6;
          Vec3 p{a, b, k % 2 ? .5 : -.5};
          std::rotate(p.begin(), p.begin() + k % 3, p.end());
          at.push_back(p);
          break;
        }
        case Shape::Ball: all = kPi, at.push_back({std::sqrt(.25 - a * a) * std::cos(2 * kPi * b), std::sqrt(.25 - a * a) * std::sin(2 * kPi * b), a}); break;
        default: {
          all = 1.5 * kPi;
          if (k % 3) at.push_back({std::cos(2 * kPi * b) / 2, std::sin(2 * kPi * b) / 2, a});
          else at.push_back({std::sqrt((a + .5) / 4) * std::cos(2 * kPi * b), std::sqrt((a + .5) / 4) * std::sin(2 * kPi * b), k % 2 ? .5 : -.5});
        }
      }
    }
    const double size = std::cbrt(std::abs(determinant(cutter)));
    const Affine to_other = inverse(second), to_cube = inverse(bodies[1].at), to_torus = inverse(bodies[2].at);
    for (const Vec3& p : at) {
      const Vec3 w = mapped(cutter, p);
      if (inside(other, mapped(to_other, w))) continue;
      const Vec3 t = mapped(to_torus, w);
      const double d = std::hypot(std::hypot(t[0], t[1]) - 1, t[2]);
      const int shows = d < .4 ? 2 : inside(Shape::Box, mapped(to_cube, w)) ? 1 : w[0] * w[0] + w[1] * w[1] + w[2] * w[2] < 1 ? 0 : -1;
      if (shows >= 0) expected[shows] += all * size * size / kCount;
    }
    // Volumes: the torus 0.39, the cube 0.73, the ball 4.19.
    for (int k = 0; k < 3; ++k) EXPECT_NEAR(area(f, k, cutter), expected[k], 5 * all * size * size / std::sqrt(kCount) * .5 + 5e-3) << round << " " << k;
  }
}
}  // namespace
