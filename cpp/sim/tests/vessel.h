// Vessels for a liquid's tests and its tool: closed meshes, metres.
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "palladion/sim/liquid.h"

namespace palladion::sim::testing {

/// Something turned about z from a line of (radius, height) that begins and ends on the axis, its outside to the right as it goes up. `lip`:
/// drawn out so far towards x in the topmost part above `from`.
inline GasShape turned(const std::vector<std::array<double, 2>>& line, std::uint32_t round, float cell, double lip = 0, double from = 0, double top = 1) {
  GasShape s;
  s.kind = GasShape::Kind::Mesh, s.cell = cell;
  const std::uint32_t rings = std::uint32_t(line.size()) - 2;
  s.points.push_back({0, 0, float(line.front()[1])});
  for (std::uint32_t i = 1; i <= rings; ++i)
    for (std::uint32_t j = 0; j < round; ++j) {
      const double a = 2 * M_PI * j / round, out = lip * std::pow(std::max(0., std::cos(a)), 8) * std::clamp((line[i][1] - from) / (top - from), 0., 1.), r = line[i][0] + out;
      s.points.push_back({float(r * std::cos(a)), float(r * std::sin(a)), float(line[i][1])});
    }
  s.points.push_back({0, 0, float(line.back()[1])});
  const std::uint32_t last = std::uint32_t(s.points.size()) - 1;
  const auto at = [&](std::uint32_t i, std::uint32_t j) { return 1 + i * round + j % round; };
  for (std::uint32_t j = 0; j < round; ++j) {
    s.faces.push_back({0, at(0, j + 1), at(0, j)});
    for (std::uint32_t i = 0; i + 1 < rings; ++i) s.faces.push_back({at(i, j), at(i, j + 1), at(i + 1, j + 1)}), s.faces.push_back({at(i, j), at(i + 1, j + 1), at(i + 1, j)});
    s.faces.push_back({last, at(rings - 1, j), at(rings - 1, j + 1)});
  }
  return s;
}
/// The same of a line that nowhere meets the axis and comes back to where it began: a ring, a funnel.
inline GasShape ringed(const std::vector<std::array<double, 2>>& line, std::uint32_t round, float cell) {
  GasShape s;
  s.kind = GasShape::Kind::Mesh, s.cell = cell;
  const std::uint32_t rings = std::uint32_t(line.size());
  for (const auto& [r, z] : line)
    for (std::uint32_t j = 0; j < round; ++j) s.points.push_back({float(r * std::cos(2 * M_PI * j / round)), float(r * std::sin(2 * M_PI * j / round)), float(z)});
  const auto at = [&](std::uint32_t i, std::uint32_t j) { return i % rings * round + j % round; };
  for (std::uint32_t j = 0; j < round; ++j)
    for (std::uint32_t i = 0; i < rings; ++i) s.faces.push_back({at(i, j), at(i, j + 1), at(i + 1, j + 1)}), s.faces.push_back({at(i, j), at(i + 1, j + 1), at(i + 1, j)});
  return s;
}
/// A cup whose inside is `r` wide and `H` high, its floor's upper side at z = 0.
inline GasShape cup(double r, double H, double wall, double lip = 0) {
  std::vector<std::array<double, 2>> line{{0, -wall}, {r * .5, -wall}, {r + wall, -wall}};
  for (int i = 1; i <= 24; ++i) line.push_back({r + wall, -wall + (H + wall) * i / 24});
  for (int i = 0; i <= 24; ++i) line.push_back({r, H - H * i / 24.});
  line.push_back({r * .5, 0}), line.push_back({0, 0});
  return turned(line, 96, float(std::max(wall / 3, r / 100)), lip, .7 * H, H);
}
/// Half a pipe along x, open above.
inline GasShape gutter(double r, double half, double wall) {
  GasShape s;
  s.kind = GasShape::Kind::Mesh, s.cell = float(wall / 3);
  constexpr std::uint32_t kRound = 24;
  const auto ring = [&](double x) {
    for (std::uint32_t k = 0; k < 2; ++k)
      for (std::uint32_t j = 0; j <= kRound; ++j) {
        const double a = M_PI + M_PI * j / kRound, q = k == 0 ? r + wall : r;
        s.points.push_back({float(x), float(q * std::cos(a)), float(q * std::sin(a))});
      }
  };
  ring(-half), ring(half);
  constexpr std::uint32_t n = kRound + 1;
  const auto quad = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) { s.faces.push_back({a, b, c}), s.faces.push_back({a, c, d}); };
  for (std::uint32_t j = 0; j < kRound; ++j) {
    quad(j, 2 * n + j, 2 * n + j + 1, j + 1);                       // outside
    quad(n + j, n + j + 1, 3 * n + j + 1, 3 * n + j);               // inside
    quad(j, j + 1, n + j + 1, n + j);                               // the end at -x
    quad(2 * n + j, 3 * n + j, 3 * n + j + 1, 2 * n + j + 1);       // and at x
  }
  quad(0, n, 3 * n, 2 * n);                                          // the two rims
  quad(kRound, 2 * n + kRound, 3 * n + kRound, n + kRound);
  return s;
}
/// Turned by `tip` about y, then moved.
inline std::array<float, 12> tipped(double tip, double x, double y, double z) {
  const float c = float(std::cos(tip)), s = float(std::sin(tip));
  return {c, 0, s, float(x), 0, 1, 0, float(y), -s, 0, c, float(z)};
}

}  // namespace palladion::sim::testing
