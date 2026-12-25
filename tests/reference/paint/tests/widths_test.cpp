// Lines whose width varies along them, their areas worked out by hand.
#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

#include "palladion/reference/overlay.h"
#include "palladion/reference/point_picture.h"
#include "random_picture.h"

namespace palladion::reference {
namespace {

constexpr double kPi = std::numbers::pi;

Picture picture(std::vector<Contour> lines, Join join, Cap cap, double limit = 4) {
  Picture f;
  f.width = 40;
  f.height = 30;
  Region r;
  r.stroke = true;
  r.half_width = 2;
  r.join = join;
  r.cap = cap;
  r.miter_limit = limit;
  r.contours = std::move(lines);
  f.regions.push_back(std::move(r));
  Draw d;
  d.paint.color = {1, 1, 1, 1};
  f.draws.push_back(d);
  return f;
}
// By the renderer; the judge's points, a fixed grid of them, have to say nearly the same.
double area(const Picture& f) {
  const OverlayImage drawn = Overlay(f).draw(Ground::Nothing);
  double sum = 0, points = 0;
  for (std::size_t k = 3; k < drawn.rgba.size(); k += 4) sum += drawn.rgba[k];
  constexpr int fine = 8;
  for (int y = 0; y < f.height * fine; ++y)
    for (int x = 0; x < f.width * fine; ++x) points += covers(f.regions[0], {(x + 0.37) / fine, (y + 0.61) / fine});
  EXPECT_NEAR(points / (fine * fine), sum, 0.6);
  return sum;
}
Contour straight(P2 from, P2 to, double w0, double w1) { return {from, {{1, {to}}}, false, {w0, w1}}; }

// 20 pixels long, 4 pixels wide on either side at the start and 2 at the end.
TEST(Widths, EndsOfAStraightTaper) {
  const double a = 0.1, s = std::sqrt(1 - a * a);
  const double body = (4 + 2) * 20 * s;  // two trapezoids between radii that lean alike
  // Behind the start's radii: back to the straight line across it, two sectors; ahead of the end's, to their own line.
  const double back = 4 * 4 * std::asin(a), front = 2 * 2 * a * s;
  const auto of = [&](Cap cap) { return area(picture({straight({10, 15}, {30, 15}, 2, 1)}, Join::Miter, cap)); };
  EXPECT_NEAR(of(Cap::Butt), body + back + front, 2e-3);
  EXPECT_NEAR(of(Cap::Round), body + 4 * 4 * std::acos(-a) + 2 * 2 * std::acos(a), 1e-2);
  // The box at the end lies on what the body's sides, 2 / s from the line there, have ahead of it, but for a sliver above 2.
  const double above = 2 / s - 2, ahead = (2 / s) * (2 * a) - above * above * s / a;
  EXPECT_NEAR(of(Cap::Square), body + back + 4 * 8 + 2 * 4 - ahead, 2e-3);
}
// It widens by more than it is long: each circle lies in the next.
TEST(Widths, FasterThanTheLine) {
  for (Cap cap : {Cap::Butt, Cap::Round}) {
    EXPECT_NEAR(area(picture({straight({20, 15}, {22, 15}, 0.5, 3)}, Join::Miter, cap)), 36 * kPi, 2e-2);
    EXPECT_NEAR(area(picture({straight({20, 15}, {20, 15}, 0.5, 3)}, Join::Miter, cap)), cap == Cap::Butt ? 0 : 36 * kPi, 2e-2);
  }
}
// Straight on, but it grows and then falls: a small join on both sides.
TEST(Widths, WhereItsGrowthChanges) {
  const double a = 0.3, s = std::sqrt(1 - a * a), body = 2 * (1 + 4) * 10 * s, ends = 2 * a * s, half = std::asin(a);
  const auto of = [&](Join join, double limit = 4) {
    return area(picture({{{10, 15}, {{1, {P2{20, 15}}}, {1, {P2{30, 15}}}}, false, {0.5, 2, 0.5}}}, join, Cap::Butt, limit));
  };
  EXPECT_NEAR(of(Join::Round), body + ends + 2 * 16 * half, 3e-3);
  EXPECT_NEAR(of(Join::Miter), body + ends + 2 * 16 * std::tan(half), 3e-3);
  EXPECT_NEAR(of(Join::Bevel), body + ends + 16 * std::sin(2 * half), 3e-3);
  EXPECT_NEAR(of(Join::Miter, 1), of(Join::Bevel), 1e-6);
}
// A corner on a line that goes on growing: the outer side's join stands on radii that lean, and is as wide open as the turn.
TEST(Widths, ACorner) {
  const auto grown = [](Join join) {
    return area(picture({{{8, 8}, {{1, {P2{20, 8}}}, {1, {P2{20, 20}}}}, false, {0.4, 1, 1.6}}}, join, Cap::Butt));
  };
  EXPECT_NEAR(grown(Join::Miter) - grown(Join::Bevel), 2, 2e-3);
  EXPECT_NEAR(grown(Join::Round) - grown(Join::Bevel), kPi - 2, 2e-3);
}
// A line whose shares are all 1 is the even line.
TEST(Widths, AllOne) {
  for (std::uint64_t seed = 1; seed <= 30 / testing::kShare; ++seed) {
    Picture f = testing::random_picture(100000 + seed, {.strokes = true, .gradients = false, .groups = false});
    const OverlayImage even = Overlay(f).draw(Ground::Nothing);
    for (Region& r : f.regions)
      for (Contour& c : r.contours) {
        std::size_t n = 1;
        for (const Segment& s : c.segments) n += std::size_t(s.degree);
        if (r.stroke) c.widths.assign(n, 1);
      }
    const OverlayImage as = Overlay(f).draw(Ground::Nothing);
    for (std::size_t k = 0; k < even.rgba.size(); ++k)
      ASSERT_NEAR(255 * even.rgba[k], 255 * as.rgba[k], even.error[k] + as.error[k] + 1e-3) << "seed " << seed << " value " << k;
  }
}

}  // namespace
}  // namespace palladion::reference
