// A small flag for the tests: a sheet whose left edge is held, in a wind that turns by itself.
#pragma once
#include <cmath>

#include "palladion/sim/cloth.h"

namespace palladion::sim::testing {

/// `wide` by `high` squares of tiles of 8 x 8 points, `spacing` metres apart.
inline ClothMesh sheet(std::uint32_t wide, std::uint32_t high, double spacing) {
  ClothMesh m;
  const std::uint32_t nx = 8 * wide, ny = 8 * high;
  const auto number = [&](std::uint32_t x, std::uint32_t y) { return 64 * (y / 8 * wide + x / 8) + 8 * (y % 8) + x % 8; };
  m.points = nx * ny, m.start.resize(m.points);
  std::vector<std::array<double, 2>> at(m.points);
  for (std::uint32_t y = 0; y < ny; ++y)
    for (std::uint32_t x = 0; x < nx; ++x) at[number(x, y)] = {x * spacing, y * spacing};
  for (std::uint32_t v = 0; v < m.points; ++v) m.start[v] = {float(at[v][0]), float(.02 * std::sin(9 * at[v][0])), float(at[v][1])};
  for (std::uint32_t y = 0; y + 1 < ny; ++y)
    for (std::uint32_t x = 0; x + 1 < nx; ++x) {
      const std::uint32_t a = number(x, y), b = number(x + 1, y), c = number(x + 1, y + 1), d = number(x, y + 1);
      if ((x + y) % 2) m.faces.push_back({a, b, d}), m.faces.push_back({b, c, d});
      else m.faces.push_back({a, b, c}), m.faces.push_back({a, c, d});
    }
  for (const auto& f : m.faces)
    for (const std::uint32_t v : f) m.pattern.push_back(at[v]);
  return m;
}

inline std::array<float, 12> still() { return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}; }

inline Cloth flag(std::uint32_t wide, std::uint32_t high, double spacing, std::uint32_t steps) {
  Cloth c;
  c.mesh = sheet(wide, high, spacing);
  c.fabric = {.065, 2500, 2500, 120, 5e-6, 5e-6, .35, .003};  // nylon
  c.steps = steps, c.step = 1. / 60;
  ClothPin p;
  for (std::uint32_t v = 0; v < c.mesh.points; ++v)
    if (c.mesh.start[v][0] < 1e-6) p.points.push_back(v), p.at.push_back(c.mesh.start[v]);
  c.pins = {p};
  return c;
}
inline ClothGiven windy(std::uint32_t n, float speed = 7, float strength = 1) {
  const float h = 1.f / 60, s = speed;
  ClothGiven g;
  g.winds = {{{s, 0, 0}, {s, 0, 0}, {s * h * float(n - 1), 0, 0}, {s * h * float(n), 0, 0}, s * .3f * h * float(n - 1), s * .3f * h * float(n), .3f, .3f, 1.5f}};
  g.holds = {{still(), {}, still(), {}, strength}};
  return g;
}

}  // namespace palladion::sim::testing
