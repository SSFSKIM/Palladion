// What straight edges miss of a formula: how far the middle of an edge between two places of a formula's domain can be from
// the formula there, bounded over a whole tile of the domain (docs/doperpowers/specs/2026-12-25-triangles-by-the-picture.md,
// "What a cell misses, bounded"). From it follows how fine a surface's triangles have to be for a picture, and whether a grid
// that somebody stated is.
//
// Every expression of the formula carries three things for an edge: its range over the tile; D, the most that it changes from
// one end of the edge to the other; and E, how far its middle is from the mean of its two ends. Each operation has a rule for
// them, as it has for its range (expr_ops.h):
//
//   x + y    D = Dx + Dy                     E = Ex + Ey; what is linear in the parameters has E = 0
//   x * y    D = |x| Dy + |y| Dx             E = |x| Ey + |y| Ex + Dx Dy / 4
//   f(x)     D = |f'| Dx                     E = |f'| Ex + the lesser of |f''| Dx² / 8 and (f' most - f' least) Dx / 4
//   any      never more than the width of its own range
//
// where |x| is the most over the tile, widened by half of the edge. The last line does the work: a wave shorter than the edge
// counts with its height, a longer one with its bend, each by itself. A corner (abs, min, max, a table's samples) has no f''
// and takes the other bound; a jump (floor, a choice that isn't decided in the tile, a pole) is as wide as its range. The
// length of a vector and sin(x) / x are one operation each, found in the formula as it is written: taken apart, their bounds
// near nought are many times too wide.
//
// The numbers are bounds of the real-valued formula and not of its roundings.
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/expr_program.h"

namespace palladion::eval {

/// Part of a formula's domain, u from u0 to u1 and v from v0 to v1, and the longest edges that are asked about there: `du`
/// along u, `dv` along v, and both at once along the diagonal. Their middles lie in the tile, so their ends may lie outside.
/// A bound holds for all of an edge and not for its middle alone. No edge leaves `inside`, u and then v from the least to the
/// greatest: a formula need not be good past the end of its range.
struct MissTile {
  double u0 = 0, u1 = 0, v0 = 0, v1 = 0;
  double du = 0, dv = 0;
  std::array<double, 4> inside{-INFINITY, INFINITY, -INFINITY, INFINITY};
};

class Misses {
 public:
  static constexpr int kWidths = 8;  // edges asked about at once: the longest, half of it, and so on
  static constexpr int kWays = 3;    // along u, along v, along both
  static constexpr std::size_t kMostSteps = 1u << 16;  // of a formula, its loops written out

  /// Of a formula of two parameters, or of several where each one's parameters are the outputs of the one before it (a
  /// surface that is bent by maps): what comes out of the last. They share their time and their reads. Nothing, and why,
  /// where it is too long.
  static std::optional<Misses> compile(std::span<const Program* const> chain, std::string& error);

  Misses(Misses&&) noexcept;
  Misses& operator=(Misses&&) noexcept;
  ~Misses();

  std::size_t outputs() const;
  /// What has to be worked out for each tile: the operations that are neither the same everywhere nor linear.
  std::size_t steps() const;

  /// What of the formula is the same for all tiles at an instant, or what it lies between over a stretch of time: two numbers
  /// each, the least and the greatest.
  struct Instant {
    std::vector<double> constants;
    std::vector<double> lines;  // three times two: a constant, and what comes with u and with v
  };
  void at(double time, std::span<const double> reads, Instant& out) const;
  /// A bound over a stretch holds at each of its instants. `reads`: what each lies between meanwhile.
  void over(const Interval& time, std::span<const Interval> reads, Instant& out) const;

  /// Of tile t, output o, way w and an edge 2^-k of the tile's longest, E is out[((t * outputs() + o) * kWays + w) * kWidths + k],
  /// infinity where nothing bounds it (a pole). May be called from several threads. `ranges`, where given: of tile t and output
  /// o, at t * outputs() + o, what the formula lies between over the tile, and a sixteenth of the longest edge round it.
  void bound(const Instant& at, std::span<const MissTile> tiles, std::span<float> out, std::span<Interval> ranges = {}) const;
  /// The formula itself at places u0, v0, u1, v1, and so on, at the instant of at(): outputs() numbers for each place. Good to
  /// some 1e-11 of the numbers in it.
  void places(const Instant& at, std::span<const double> uv, std::span<double> out) const;
  static std::size_t place(std::size_t outputs, std::size_t tile, std::size_t output, int way, int width) {
    return ((tile * outputs + output) * kWays + std::size_t(way)) * kWidths + std::size_t(width);
  }

 private:
  struct Steps;
  template <class T, class Leaf, class Apply, class Plus, class Minus, class Times, class Over>
  void fold(std::vector<T>& c, std::vector<T>& l, Leaf leaf, Apply apply, Plus plus, Minus minus, Times times, Over over) const;
  explicit Misses(std::unique_ptr<const Steps> s);
  std::unique_ptr<const Steps> steps_;
};

}  // namespace palladion::eval
