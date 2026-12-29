// Where a liquid is as it begins: in the hollow of what it is to fill, by its level or its litres, wherever the grid happens to lie in it.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

#include "../src/liquid/start.h"
#include "vessel.h"

namespace palladion::sim::liquid {
namespace {

using namespace testing;

double litres(const Start& s, double cell) { return double(s.particles.size()) / 8 * std::pow(cell, 3) * 1e3; }

TEST(LiquidStart, AVesselIsFilledWhereverTheGridLiesInIt) {
  Liquid l;
  l.shapes = {cup(.048, .15, .0035)}, l.bodies = {0};
  const gas::Shapes shapes = gas::shapes_of(l.shapes, "a cup");
  for (const double cell : {.003, .0045, .006, .008, .012})
    for (const double up : {.19, .1931, .1967}) {
      GasPose p;
      p.at0 = p.at1 = tipped(0, -.03, .001, up);
      const std::vector<gas::Where> at = {gas::where(p, 0, 1)};
      l.cell = cell, l.fills = {{.vessel = {0}, .level = .6}};
      const double full = std::numbers::pi * .048 * .048 * .15 * 1e3;
      const Start half = start_of(l, shapes, at, .3 * cell);
      EXPECT_NEAR(litres(half, cell), .6 * full, .12 * full) << cell << " " << up;
      for (const auto& x : half.particles) ASSERT_GT(x[2], up - .001) << cell << " " << up;
      l.fills = {{.vessel = {0}, .litres = .4}};
      EXPECT_NEAR(litres(start_of(l, shapes, at, .3 * cell), cell), .4, .05) << cell << " " << up;
    }
}

}  // namespace
}  // namespace palladion::sim::liquid
