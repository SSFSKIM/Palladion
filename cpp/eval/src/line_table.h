// The tables a line reads (cpp/eval, internal; expr_line.h): one component of a SampledTable, or a sum of
// components read at one place, each times a number of the instant. Between two samples each of them is a
// line, so their sum is one too: it is the table of the sums, made once an instant by a multiplication and
// an addition a sample and term, and read as one table wherever the curve is asked. A solved field, the sum
// over its frequencies of a table times a rotation of the time, is one read of a point in place of eighty.
//
// The rules are Sampled's (expr_ops.h): of one component they give its bits. A sum's samples are rounded
// once more than the sum of its terms would be, and in another order.
#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/eval/expr_ops.h"

namespace palladion::eval {

/// Where samples lie: `count` of them, evenly over [min, max].
struct TableGrid {
  double min = 0, max = 1;
  std::uint32_t count = 0;
  static TableGrid of(const SampledTable& t) { return {t.domain_min, t.domain_max, t.count()}; }
  bool operator==(const TableGrid&) const = default;
  /// The segment (0 .. count - 2) that a place lies in, that of the nearest end outside.
  std::uint32_t segment(double x) const;
};

/// A number of the instant that multiplies a component: at the instant's reads, and over all reads about them.
struct TableTerm {
  const SampledTable* table = nullptr;
  std::uint32_t component = 0;
  double at = 1, lo = 1, hi = 1;
};

/// The samples [first, first + size) of one table, with its segments' slopes. `lo` and `hi` enclose a sample
/// over the reads, and are `at` where the terms are numbers.
class LineTable {
 public:
  /// The sum of `terms`, all of one grid, and of a number between `offset`'s ends, over the samples that `first` and `size` name.
  LineTable(const TableGrid& grid, std::uint32_t first, std::uint32_t size, std::span<const TableTerm> terms, bool around,
            double offset = 0, double offset_lo = 0, double offset_hi = 0);

  /// Whether its numbers are finite, and far enough from the largest double to be added to others.
  bool usable() const { return usable_; }

  double value(double x) const;
  double slope(double x) const;
  /// i_sampled and di_sampled of it.
  Interval enclose(const Interval& x) const;
  Interval slopes(const IntervalDual& x) const;

  TableGrid grid;
  std::uint32_t first, size;
  bool around;
  // The samples, then `size` - 1 slopes; with `around`, their lower and upper ends behind them.
  const double* at() const { return numbers_.data(); }
  const double* rise() const { return at() + size; }
  const double* lo() const { return around ? at() + 2 * size : at(); }
  const double* hi() const { return around ? at() + 3 * size : at(); }
  const double* rise_lo() const { return around ? at() + 4 * size : rise(); }
  const double* rise_hi() const { return around ? at() + 5 * size : rise(); }

 private:
  double between(const double* samples, double x) const;
  std::vector<double> numbers_;
  bool usable_ = true;
};

}  // namespace palladion::eval
