// A mesh for tests of stiff bodies.
#pragma once
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

#include "palladion/sim/stiff.h"

namespace palladion::sim::testing {

/// A closed line in (r, z), counterclockwise, turned round z.
inline StiffShape turned(const std::vector<std::array<double, 2>>& line, int sides, std::array<double, 3> at = {}) {
  StiffShape s;
  s.kind = StiffShape::Kind::Mesh;
  std::vector<std::vector<std::uint32_t>> ring;
  for (const auto& [r, z] : line) {
    ring.emplace_back();
    for (int j = 0; j < sides; ++j) {
      if (r == 0 && j) {
        ring.back().push_back(ring.back()[0]);
        continue;
      }
      const double a = 2 * std::numbers::pi * j / sides;
      ring.back().push_back(std::uint32_t(s.points.size()));
      s.points.push_back({float(at[0] + r * std::cos(a)), float(at[1] + r * std::sin(a)), float(at[2] + z)});
    }
  }
  for (std::size_t k = 0; k < line.size(); ++k) {
    const auto &p = ring[k], &q = ring[(k + 1) % line.size()];
    for (int j = 0; j < sides; ++j) {
      const int i = (j + 1) % sides;
      if (p[j] != p[i]) s.faces.push_back({p[j], p[i], q[j]});
      if (q[j] != q[i]) s.faces.push_back({p[i], q[i], q[j]});
    }
  }
  return s;
}
}  // namespace palladion::sim::testing
