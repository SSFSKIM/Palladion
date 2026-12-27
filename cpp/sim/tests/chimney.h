// A small smoke for the tests: a round mouth in a wind that turns by itself, a ball in the way.
#pragma once
#include <cmath>

#include "palladion/sim/gas.h"

namespace palladion::sim::testing {

inline Gas chimney(std::uint32_t steps, double cell = .2) {
  Gas g;
  g.cell = cell, g.steps = steps, g.ground = true;
  g.shapes.resize(2);
  g.shapes[0].kind = GasShape::Kind::Disc, g.shapes[0].size = {.55f, .15f, 0};
  g.shapes[1].size = {.6f, 0, 0};
  g.sources = {{0, 0, .55f, .25f}}, g.bodies = {1};
  return g;
}
inline GasPose stands(float x, float y, float z) {
  GasPose p;
  p.at0[3] = p.at1[3] = x, p.at0[7] = p.at1[7] = y, p.at0[11] = p.at1[11] = z;
  return p;
}
/// The ball swings through the plume; from step `stops` on nothing comes out.
inline GasGiven blown(std::uint32_t n, std::uint32_t stops = ~0u) {
  const double h = 1. / 24, a = h * (n - 1), b = h * n;
  GasGiven g;
  GasWind w;
  w.v0 = w.v1 = {3, 0, 0}, w.way0 = {float(3 * a), 0, 0}, w.way1 = {float(3 * b), 0, 0}, w.gust0 = w.gust1 = .3f, w.stir0 = float(a), w.stir1 = float(b), w.size = 1.5f;
  g.winds = {w};
  GasPose swings = stands(1.8f, float(2 * std::sin(3 * a)), 3);
  swings.at1[7] = float(2 * std::sin(3 * b)), swings.rate0[7] = float(6 * std::cos(3 * a)), swings.rate1[7] = float(6 * std::cos(3 * b));
  g.poses = {stands(0, 0, 2), swings};
  GasFlow f;
  f.v0 = f.v1 = {0, 0, 2.5f}, f.amount0 = f.amount1 = n < stops ? 1.f : 0.f, f.heat0 = f.heat1 = 70, f.way0 = float(2.5 * a), f.way1 = float(2.5 * b);
  g.flows = {f};
  return g;
}

}  // namespace palladion::sim::testing
