// The curves in a box on which a function has a value, as chords between the sides of small squares.
#pragma once
#include <array>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

#include "palladion/reference/picture.h"

namespace palladion::reference {

/// `value` at a point of the box less what it has on the curves; `grid`: that at the (n + 1)^2 corners of n by n squares, row by
/// row. What lies all within one square, or crosses a side twice, isn't seen. Where the value jumps the jump is found.
template <class Value>
void trace(P2 low, P2 high, std::size_t n, const std::vector<double>& grid, Value&& value, std::vector<std::pair<P2, P2>>& chords) {
  const double step = 1.0 / double(n);
  const auto place = [&](double u, double v) { return P2{low.x + u * (high.x - low.x), low.y + v * (high.y - low.y)}; };
  // Where the curve crosses the side from corner (x, y) to the next along x, or along y.
  const auto crossing = [&](std::size_t x, std::size_t y, bool down) -> std::optional<P2> {
    const std::size_t k = y * (n + 1) + x;
    double f0 = grid[k], f1 = grid[k + (down ? n + 1 : 1)], a = 0, c = 1;
    if ((f0 < 0) == (f1 < 0)) return std::nullopt;
    const auto at = [&](double t) { return down ? place(double(x) * step, (double(y) + t) * step) : place((double(x) + t) * step, double(y) * step); };
    double t = f0 / (f0 - f1);
    for (int i = 0; i < 40; ++i) {
      const double f = value(at(t));
      if (f == 0) break;
      const bool left = (f < 0) == (f0 < 0);
      (left ? a : c) = t;
      (left ? f0 : f1) = f;
      double next = a + (c - a) * (f0 / (f0 - f1));
      if (i % 3 == 2) next = 0.5 * (a + c);  // where it jumps the other goes nowhere
      if (std::fabs(next - t) < 1e-7 || c - a < 1e-7) break;
      t = next;
    }
    return at(t);
  };
  std::vector<std::optional<P2>> across(n * (n + 1)), down((n + 1) * n);
  for (std::size_t y = 0; y <= n; ++y)
    for (std::size_t x = 0; x < n; ++x) across[y * n + x] = crossing(x, y, false), down[x * (n + 1) + y] = crossing(y, x, true);
  for (std::size_t y = 0; y < n; ++y)
    for (std::size_t x = 0; x < n; ++x) {
      std::array<P2, 4> found;
      std::size_t count = 0;
      for (const auto& s : {across[y * n + x], down[y * (n + 1) + x + 1], across[(y + 1) * n + x], down[y * (n + 1) + x]})
        if (s) found[count++] = *s;
      for (std::size_t q = 0; q + 1 < count; q += 2) chords.emplace_back(found[q], found[q + 1]);
    }
}

/// `value` at the corners of n by n squares of a box.
template <class Value>
std::vector<double> grid_of(P2 low, P2 high, std::size_t n, Value&& value) {
  std::vector<double> grid((n + 1) * (n + 1));
  for (std::size_t k = 0; k < grid.size(); ++k)
    grid[k] = value(P2{low.x + double(k % (n + 1)) / double(n) * (high.x - low.x), low.y + double(k / (n + 1)) / double(n) * (high.y - low.y)});
  return grid;
}

}  // namespace palladion::reference
