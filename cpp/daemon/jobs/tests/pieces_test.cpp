#include "pieces.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <numeric>

using namespace palladion::daemon::jobs;

namespace {
constexpr double kPi = std::numbers::pi;

Motion about(int axis, double angle, Point at = {}) {
  Motion m;
  const std::size_t a = std::size_t(axis + 1) % 3, b = std::size_t(axis + 2) % 3;
  m.turn[a][a] = m.turn[b][b] = std::cos(angle), m.turn[b][a] = std::sin(angle), m.turn[a][b] = -std::sin(angle), m.at = at;
  return m;
}
double far(const Point& a, const Point& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

struct Net {
  std::vector<Point> at;
  std::vector<Face> faces;
  /// A pipe along x from x0, closed at its ends.
  void pipe(double x0, double x1, double r, std::uint32_t rings, std::uint32_t round = 16, Point off = {}) {
    const std::uint32_t from = std::uint32_t(at.size());
    for (std::uint32_t i = 0; i <= rings; ++i)
      for (std::uint32_t k = 0; k < round; ++k) at.push_back({off[0] + x0 + (x1 - x0) * i / rings, off[1] + r * std::cos(2 * kPi * k / round), off[2] + r * std::sin(2 * kPi * k / round)});
    at.push_back({off[0] + x0, off[1], off[2]}), at.push_back({off[0] + x1, off[1], off[2]});
    const std::uint32_t ends = from + (rings + 1) * round;
    for (std::uint32_t k = 0; k < round; ++k) {
      const std::uint32_t l = (k + 1) % round;
      for (std::uint32_t i = 0; i < rings; ++i) {
        const std::uint32_t a = from + i * round + k, b = from + i * round + l, c = a + round, d = b + round;
        faces.push_back({a, b, d}), faces.push_back({a, d, c});
      }
      faces.push_back({ends, from + l, from + k}), faces.push_back({ends + 1, from + rings * round + k, from + rings * round + l});
    }
  }
};
bool closed(const Piece& p) {
  std::map<std::pair<std::uint32_t, std::uint32_t>, int> sides;
  for (const Face& f : p.faces)
    for (std::size_t k = 0; k < 3; ++k) sides[std::minmax(f[k], f[(k + 1) % 3])] += f[k] < f[(k + 1) % 3] ? 1 : -1;
  return std::ranges::all_of(sides, [](const auto& s) { return s.second == 0; });
}
double volume(const Piece& p) {
  double all = 0;
  for (const Face& f : p.faces) {
    const Point &a = p.points[f[0]], &b = p.points[f[1]], &c = p.points[f[2]];
    all += (a[0] * (b[1] * c[2] - b[2] * c[1]) + a[1] * (b[2] * c[0] - b[0] * c[2]) + a[2] * (b[0] * c[1] - b[1] * c[0])) / 6;
  }
  return all;
}
/// How far any point is from where one of the pieces that go by it has it.
double missed(const Pieces& its, const std::vector<std::vector<Point>>& at) {
  double worst = 0;
  for (std::size_t m = 0; m < at.size(); ++m)
    for (std::size_t p = 0; p < its.all.size(); ++p)
      for (const std::uint32_t v : its.all[p].of) worst = std::max(worst, far(its.motions[m][p](at[0][v]), at[m][v]));
  return worst;
}
}  // namespace

TEST(Motion, IsFoundFromAnyGuess) {
  Net n;
  n.pipe(0, 2, .1, 12);
  std::vector<std::uint32_t> all(n.at.size());
  std::iota(all.begin(), all.end(), 0u);
  for (int axis = 0; axis < 3; ++axis)
    for (const double angle : {.001, .7, 1.6, 2.9, kPi, -2.2}) {
      const Motion is = about(axis, angle, {.3, -4, 9});
      std::vector<Point> now;
      for (const Point& p : n.at) now.push_back(is(p));
      const Motion got = motion_of(n.at, now, all, {});
      for (const Point& p : n.at) ASSERT_LT(far(got(p), is(p)), 1e-9) << axis << " " << angle;
    }
}
TEST(Motion, OfALineGoesOnAsItWas) {
  const std::vector<Point> line{{0, 0, 0}, {1, 0, 0}, {2, 0, 0}};
  const std::vector<std::uint32_t> all{0, 1, 2};
  Motion m = about(0, .5);  // turned about itself, which its points don't say
  std::vector<Point> now;
  for (const Point& p : line) now.push_back(about(2, .01)(p));
  const Motion got = motion_of(line, now, all, m);
  EXPECT_LT(far(got({2, 0, 0}), now[2]), 1e-9);
  EXPECT_LT(far(got({0, 1, 0}), about(2, .01)(about(0, .5)({0, 1, 0}))), 1e-3);
}

TEST(Pieces, WhatKeepsItsShapeIsOne) {
  Net n;
  n.pipe(0, 1, .1, 20), n.pipe(0, .5, .1, 10, 16, {0, 0, 2});  // two that go together, though nothing joins them
  std::vector<std::vector<Point>> at{n.at};
  for (int m = 1; m < 9; ++m) {
    at.emplace_back();
    for (const Point& p : n.at) at.back().push_back(about(2, .7 * m, {1. * m, 0, 0})(p));
  }
  const Pieces its = pieces_of(at, n.faces, 1e-3, 64);
  ASSERT_EQ(its.all.size(), 1u);
  EXPECT_EQ(its.all[0].faces.size(), n.faces.size());
  EXPECT_LT(missed(its, at), 1e-9);
}
TEST(Pieces, AnArmBendsAtItsElbow) {
  Net n;
  n.pipe(-1, 1, .1, 80);
  std::vector<std::vector<Point>> at{n.at};
  for (int m = 1; m < 12; ++m) {
    at.emplace_back();
    const double bend = 1.6 * m / 11;
    for (const Point& p : n.at) {  // as a rig's skin does: two places mixed about the joint
      const double w = std::clamp((p[0] + .12) / .24, 0., 1.);
      const Point q = about(1, -bend)(p);
      at.back().push_back({p[0] + w * (q[0] - p[0]), p[1] + w * (q[1] - p[1]), p[2] + w * (q[2] - p[2])});
    }
  }
  const Pieces its = pieces_of(at, n.faces, .005, 64);
  EXPECT_GE(its.all.size(), 2u);
  EXPECT_LT(its.all.size(), 64u);
  EXPECT_LT(missed(its, at), .0101);
  std::size_t large = 0;
  double whole = 0;
  for (const Piece& p : its.all) {
    EXPECT_TRUE(closed(p));
    EXPECT_FALSE(p.open);
    EXPECT_GT(volume(p), 0) << p.of.size();
    large += p.of.size() > 400, whole += volume(p);
  }
  EXPECT_EQ(large, 2u) << "each side of the elbow is one";
  EXPECT_GT(whole, .9 * 2 * kPi * .01);
}
TEST(Pieces, AWaveIsPatchesOfASheet) {
  Net n;
  constexpr std::uint32_t kAcross = 41;
  for (std::uint32_t j = 0; j < kAcross; ++j)
    for (std::uint32_t i = 0; i < kAcross; ++i) n.at.push_back({.05 * i, .05 * j, 0});
  for (std::uint32_t j = 0; j + 1 < kAcross; ++j)
    for (std::uint32_t i = 0; i + 1 < kAcross; ++i) {
      const std::uint32_t a = j * kAcross + i;
      n.faces.push_back({a, a + 1, a + kAcross + 1}), n.faces.push_back({a, a + kAcross + 1, a + kAcross});
    }
  std::vector<std::vector<Point>> at;
  for (int m = 0; m < 12; ++m) {
    at.emplace_back(n.at);
    for (Point& p : at.back()) p[2] = .1 * std::sin(4 * p[0] - .5 * m);
  }
  const Pieces fine = pieces_of(at, n.faces, .01, 1000), few = pieces_of(at, n.faces, .01, 5);
  EXPECT_LT(missed(fine, at), .021);
  EXPECT_GT(fine.all.size(), 6u);
  EXPECT_LE(few.all.size(), 5u);
  EXPECT_GT(few.off, .01) << "it says by how much so few miss it";
  std::size_t of = 0;
  for (const Piece& p : fine.all) {
    EXPECT_TRUE(p.open);
    of += p.of.size();
  }
  EXPECT_GE(of, n.at.size()) << "none is left out";
}
TEST(Pieces, WhatIsAtOnePlaceAtFirstComesToAnEnd) {
  Net n;
  n.pipe(-1, 1, .1, 20);
  std::vector<std::vector<Point>> at(3, n.at);
  for (std::size_t m = 0; m < at.size(); ++m)
    for (Point& p : at[m])
      for (double& x : p) x = .3 + x * double(m);
  for (const double off : {0., -1., 1e-300}) EXPECT_LE(pieces_of(at, n.faces, off, 4).all.size(), 4u) << off;
}
TEST(Pieces, ASleeveIsClosedAndASkirtIsNot) {
  Net sleeve, skirt;
  for (const auto& [n, wide] : {std::pair{&sleeve, .1}, {&skirt, 1.}}) {
    n->pipe(0, 1, wide, 20);
    std::erase_if(n->faces, [&](const Face& f) { return f[0] >= n->at.size() - 2; });
    n->at.resize(n->at.size() - 2);
    std::vector<std::vector<Point>> at{n->at, n->at};
    const Pieces its = pieces_of(at, n->faces, 1e-3, 64);
    ASSERT_EQ(its.all.size(), 1u);
    EXPECT_EQ(its.all[0].open, wide == 1);
    EXPECT_EQ(closed(its.all[0]), wide != 1);
  }
}
