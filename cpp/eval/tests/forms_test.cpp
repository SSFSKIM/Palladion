// Noise and the skin of a body of triangles, against closed forms.
#include "palladion/eval/forms.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

namespace palladion::eval {
namespace {

std::vector<double> strewn(std::size_t count, double wide, unsigned seed) {
  std::minstd_rand random(seed);
  std::uniform_real_distribution<double> of(-wide, wide);
  std::vector<double> out(3 * count);
  for (double& v : out) v = of(random);
  return out;
}

TEST(Noise, StaysWithinItsBoundsAndGoesUpAndDown) {
  const std::vector<double> places = strewn(1'000'000, 50, 1);  // so many that some lie over 1 from every point
  std::vector<double> out(places.size() / 3);
  for (const NoiseKind kind : {NoiseKind::kSoft, NoiseKind::kRidges, NoiseKind::kBillows, NoiseKind::kCells, NoiseKind::kCracks, NoiseKind::kPieces}) {
    noise({kind, 7, 1, .5}, places, out);
    const auto [low, high] = std::ranges::minmax(out);
    EXPECT_GE(low, kind == NoiseKind::kSoft ? -1.7 : -1e-12);
    EXPECT_LE(high, kind == NoiseKind::kSoft ? 1.7 : 1);
    EXPECT_GT(high - low, .5) << int(kind);
  }
}

TEST(Noise, HasNoStepBetweenItsCells) {
  // From one side of a cell's border to the other, for the kinds that are continuous.
  std::vector<double> before = strewn(5'000, 20, 2), after = before;
  for (std::size_t k = 0; k < before.size(); k += 3) before[k] = std::round(before[k]) - 1e-9, after[k] = before[k] + 2e-9;
  std::vector<double> a(before.size() / 3), b(a.size());
  for (const NoiseKind kind : {NoiseKind::kSoft, NoiseKind::kRidges, NoiseKind::kBillows, NoiseKind::kCells, NoiseKind::kCracks}) {
    noise({kind, 3, 3, .5}, before, a), noise({kind, 3, 3, .5}, after, b);
    for (std::size_t k = 0; k < a.size(); ++k) ASSERT_NEAR(a[k], b[k], 1e-6) << int(kind);
  }
}

TEST(Noise, TheSameWhateverTheThreadsAndOthersByTheSeed) {
  const std::vector<double> places = strewn(20'000, 9, 3);
  std::vector<double> all(places.size() / 3), one(all.size()), other(all.size());
  noise({NoiseKind::kSoft, 1, 4, .5}, places, all);
  for (std::size_t k = 0; k < one.size(); ++k) noise({NoiseKind::kSoft, 1, 4, .5}, std::span(places).subspan(3 * k, 3), std::span(one).subspan(k, 1));
  EXPECT_EQ(all, one);
  noise({NoiseKind::kSoft, 2, 4, .5}, places, other);
  EXPECT_NE(all, other);
}

TEST(Skin, ABallOfTriangles) {
  constexpr std::size_t kRound = 96, kUp = 48;
  std::vector<double> points;
  std::vector<std::uint32_t> triangles;
  for (std::size_t i = 0; i <= kUp; ++i)
    for (std::size_t j = 0; j <= kRound; ++j) {
      const double a = M_PI * double(i) / kUp - M_PI / 2, b = 2 * M_PI * double(j) / kRound;
      points.insert(points.end(), {std::cos(a) * std::cos(b), std::cos(a) * std::sin(b), std::sin(a)});
    }
  for (std::uint32_t i = 0; i < kUp; ++i)
    for (std::uint32_t j = 0; j < kRound; ++j) {
      const std::uint32_t p = i * (kRound + 1) + j, q = p + kRound + 1;
      triangles.insert(triangles.end(), {p, p + 1, q + 1, p, q + 1, q});
    }
  const Skin skin(points, points, triangles);  // a ball's points are its normals
  const std::vector<double> places = strewn(3'000, 1.5, 4);
  std::vector<double> away(places.size() / 3), drawn(places.size()), straight(places.size());
  skin.at(places, false, away, drawn);
  skin.at(places, true, away, straight);
  for (std::size_t k = 0; k < away.size(); ++k) {
    const double* p = &places[3 * k];
    const double far = std::hypot(p[0], p[1], p[2]);
    ASSERT_NEAR(away[k], far - 1, 2e-3);
    if (far < .2) continue;
    ASSERT_GT((drawn[3 * k] * p[0] + drawn[3 * k + 1] * p[1] + drawn[3 * k + 2] * p[2]) / far, .999);
    if (std::abs(away[k]) > .1) { ASSERT_GT((straight[3 * k] * p[0] + straight[3 * k + 1] * p[1] + straight[3 * k + 2] * p[2]) / far, .99); }
  }
}

TEST(Forms, ATubeAlongAnArcIsOneOfARing) {
  constexpr int kPieces = 24;
  std::vector<double> way, places, away, out;
  for (int k = 0; k <= kPieces; ++k) way.insert(way.end(), {std::cos(k * 0.1), std::sin(k * 0.1), 0, 0.3});
  for (int k = 5; k < 200; ++k) {
    const double turn = 0.1 + 0.0105 * k, round = 0.7 * k;
    places.insert(places.end(), {std::cos(turn) * (1 + 0.35 * std::cos(round)), std::sin(turn) * (1 + 0.35 * std::cos(round)), 0.35 * std::sin(round)});
  }
  away.resize(places.size() / 3), out.resize(places.size());
  tube(way, places, away, out);
  for (int k = 0; k < int(away.size()); ++k) {
    const double turn = 0.1 + 0.0105 * (k + 5), round = 0.7 * (k + 5);
    EXPECT_NEAR(away[std::size_t(k)], 0.05, 1e-4);
    const double same = out[3 * std::size_t(k)] * std::cos(turn) * std::cos(round) + out[3 * std::size_t(k) + 1] * std::sin(turn) * std::cos(round) + out[3 * std::size_t(k) + 2] * std::sin(round);
    EXPECT_GT(same, 1 - 1e-4);
  }
}

}  // namespace
}  // namespace palladion::eval
