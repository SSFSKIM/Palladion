#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>
#include <vector>

#include "palladion/render/tier0/pattern.h"

using namespace palladion::render::tier0;

namespace {

// N-rooks, multi-jittered, sample k in row k, and the 3D positions at their bits exactly.
void expect_well_formed(const SamplePattern& p, std::span<const SamplePosition> positions) {
  std::set<int> cols, cells;
  for (int k = 0; k < kSamples; ++k) {
    float x = p.x[size_t(k)], y = p.y[size_t(k)];
    EXPECT_EQ(int(std::floor(y * 64)), k) << "sample " << k;
    cols.insert(int(std::floor(x * 64)));
    cells.insert(int(std::floor(x * 8)) * 8 + int(std::floor(y * 8)));
  }
  EXPECT_EQ(cols.size(), 64u);
  EXPECT_EQ(cells.size(), 64u);
  ASSERT_EQ(p.bits.size(), positions.size());
  for (size_t i = 0; i < positions.size(); ++i) {
    int b = p.bits[i];
    EXPECT_EQ(p.x[size_t(b)], positions[i].x);
    EXPECT_EQ(p.y[size_t(b)], positions[i].y);
  }
}

// Exact area of {nx x + ny y < c} in the unit square by clipping it (independent of the library).
double clipped_area(double nx, double ny, double c) {
  const double sq[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
  std::vector<std::pair<double, double>> poly;
  for (int k = 0; k < 4; ++k) {
    const double* a = sq[k];
    const double* b = sq[(k + 1) % 4];
    double fa = nx * a[0] + ny * a[1] - c, fb = nx * b[0] + ny * b[1] - c;
    if (fa < 0) poly.push_back({a[0], a[1]});
    if ((fa < 0) != (fb < 0)) {
      double t = fa / (fa - fb);
      poly.push_back({a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1])});
    }
  }
  double s = 0;
  for (size_t k = 0; k < poly.size(); ++k) {
    auto [x0, y0] = poly[k];
    auto [x1, y1] = poly[(k + 1) % poly.size()];
    s += x0 * y1 - x1 * y0;
  }
  return std::fabs(s) / 2;
}

// The largest single-edge error found by brute force over many angles and offsets.
double brute_force_error(const SamplePattern& p) {
  double worst = 0;
  for (int a = 0; a < 720; ++a) {
    double th = (a + 0.37) * 3.14159265358979323846 / 720, nx = std::cos(th), ny = std::sin(th);
    std::vector<double> s;
    for (int k = 0; k < kSamples; ++k) s.push_back(nx * p.x[size_t(k)] + ny * p.y[size_t(k)]);
    std::sort(s.begin(), s.end());
    for (int i = 0; i < kSamples; ++i) {
      double A = clipped_area(nx, ny, s[size_t(i)]);
      worst = std::max({worst, std::fabs(double(i) / kSamples - A), std::fabs(double(i + 1) / kSamples - A)});
    }
  }
  return worst;
}

}  // namespace

TEST(Pattern, Standard4xIsS1sAnnealedPattern) {
  const SamplePattern& p = standard_pattern();
  expect_well_formed(p, standard_4x());
  EXPECT_EQ(p.bits, (std::vector<int>{8, 24, 40, 56}));
  EXPECT_EQ(p.x[0], 11 / 128.f);
  EXPECT_EQ(p.x[63], 39 / 128.f);
  // S1 measured 0.0441 for it; this direction set is finer than its search's.
  double e = single_edge_error(p, 1024);
  EXPECT_NEAR(e, 0.0441, 5e-4);
  EXPECT_LE(brute_force_error(p), e + 1e-3);
}

TEST(Pattern, RegeneratedFromOtherPositionsContainsThem) {
  const std::vector<std::vector<SamplePosition>> sets = {
      // standard 8x and 2x positions, one centred sample, and positions off the 1/64 grid
      {{0.5625f, 0.3125f}, {0.4375f, 0.6875f}, {0.8125f, 0.5625f}, {0.3125f, 0.1875f},
       {0.1875f, 0.8125f}, {0.0625f, 0.4375f}, {0.6875f, 0.9375f}, {0.9375f, 0.0625f}},
      {{0.75f, 0.75f}, {0.25f, 0.25f}},
      {{0.5f, 0.5f}},
      {{0.3f, 0.7f}, {0.71f, 0.2f}, {0.05f, 0.05f}},
  };
  for (const auto& pos : sets) {
    SamplePattern p = make_pattern(pos);
    expect_well_formed(p, pos);
    double e = single_edge_error(p, 1024);
    // S1's annealed pattern errs 0.044, the best pattern by minimum distance 0.080 (S1 section 4).
    EXPECT_LE(e, 0.06) << pos.size() << " positions";
    EXPECT_LE(brute_force_error(p), e + 1e-3);
  }
  SamplePattern a = make_pattern(sets[0]), b = make_pattern(sets[0]);  // a pure function of the positions
  EXPECT_EQ(a.x, b.x);
  EXPECT_EQ(a.y, b.y);
}

TEST(Pattern, RefusesPositionsNoPatternCanHold) {
  std::vector<SamplePosition> outside{{1.0f, 0.5f}};
  EXPECT_THROW(make_pattern(outside), std::invalid_argument);
  std::vector<SamplePosition> nan{{std::numeric_limits<float>::quiet_NaN(), 0.5f}};
  EXPECT_THROW(make_pattern(nan), std::invalid_argument);
  std::vector<SamplePosition> same_row{{0.1f, 0.5f}, {0.9f, 0.501f}};
  EXPECT_THROW(make_pattern(same_row), std::invalid_argument);
  std::vector<SamplePosition> same_cell{{0.01f, 0.01f}, {0.1f, 0.1f}};
  EXPECT_THROW(make_pattern(same_cell), std::invalid_argument);
}
