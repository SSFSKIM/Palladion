#include "line_table.h"

#include <algorithm>
#include <cmath>
#include <optional>

#include "line_lanes.h"

namespace palladion::eval {

namespace {

/// expr_ops.cpp's: the sample that a place's rounded position lies on, or within a few ulps above (`up`) or below.
std::optional<std::uint32_t> sample_near(const TableGrid& t, double x, bool up) {
  if (!(x > t.min && x < t.max)) return std::nullopt;
  const double s = (x - t.min) / (t.max - t.min) * double(t.count - 1);
  const double k = up ? std::floor(s) : std::ceil(s);
  if (std::fabs(s - k) > 8 * std::numeric_limits<double>::epsilon() * std::max(1.0, s)) return std::nullopt;
  return static_cast<std::uint32_t>(k);
}

/// The slope of a rise over one segment: the order that overflows only where the slope does, if the other one did.
double slope_of(double rise, double segments, double width) {
  const double r = rise * segments / width;
  return std::isfinite(r) ? r : rise / width * segments;
}

}  // namespace

std::uint32_t TableGrid::segment(double x) const {
  const double last = double(count - 1);
  if (!(x > min)) return 0;
  if (x >= max) return count - 2;
  return static_cast<std::uint32_t>(std::min(std::floor((x - min) / (max - min) * last), last - 1));
}

LineTable::LineTable(const TableGrid& grid, std::uint32_t first, std::uint32_t size, std::span<const TableTerm> terms, bool around,
                     double offset, double offset_lo, double offset_hi)
    : grid(grid), first(first), size(size), around(around), numbers_((around ? 6 : 2) * std::size_t(size)) {
  double *at = numbers_.data(), *lo = around ? at + 2 * size : nullptr, *hi = around ? at + 3 * size : nullptr;
  double *rise = at + size, *rise_lo = around ? at + 4 * size : nullptr, *rise_hi = around ? at + 5 * size : nullptr;
  const double segments = double(grid.count - 1), width = grid.max - grid.min;
  std::vector<double> by, sums;
  for (std::size_t from = 0, to; from < terms.size(); from = to) {
    // The terms of one table. Of most of its components, a product with each row of it; of a few, each by itself.
    const SampledTable& table = *terms[from].table;
    const std::size_t dims = table.dims;
    for (to = from + 1; to < terms.size() && terms[to].table == terms[from].table;) ++to;
    if (terms.size() == 1 && terms[0].at == 1) {
      for (std::uint32_t k = 0; k < size; ++k) at[k] = table.values[std::size_t(first + k) * dims + terms[0].component];
    } else if (4 * (to - from) >= dims) {
      by.assign(dims, 0), sums.resize(size);
      for (std::size_t j = from; j < to; ++j) by[terms[j].component] += terms[j].at;
      line::kernels().weigh(sums.data(), table.values.data() + std::size_t(first) * dims, size, dims, by.data());
      for (std::uint32_t k = 0; k < size; ++k) at[k] += sums[k];
    } else {
      for (std::size_t j = from; j < to; ++j)
        for (std::uint32_t k = 0; k < size; ++k) at[k] += table.values[std::size_t(first + k) * dims + terms[j].component] * terms[j].at;
    }
    if (!around) continue;
    for (std::size_t j = from; j < to; ++j) {
      const TableTerm& term = terms[j];
      const double* v = table.values.data() + std::size_t(first) * dims + term.component;
      for (std::uint32_t k = 0; k < size; ++k) {
        const double p = v[k * dims] * term.lo, q = v[k * dims] * term.hi;
        lo[k] += std::min(p, q), hi[k] += std::max(p, q);
      }
      for (std::uint32_t k = 0; k + 1 < size; ++k) {
        const double r = slope_of(v[(k + 1) * dims] - v[k * dims], segments, width), p = r * term.lo, q = r * term.hi;
        rise_lo[k] += std::min(p, q), rise_hi[k] += std::max(p, q);
      }
    }
  }
  if (offset != 0)
    for (std::uint32_t k = 0; k < size; ++k) at[k] += offset;
  if (around)
    for (std::uint32_t k = 0; k < size; ++k) lo[k] += offset_lo, hi[k] += offset_hi;
  for (std::uint32_t k = 0; k + 1 < size; ++k) rise[k] = slope_of(at[k + 1] - at[k], segments, width);
  for (const double v : numbers_) usable_ = usable_ && std::abs(v) < 0x1p1000;
}

double LineTable::between(const double* samples, double x) const {
  if (!std::isfinite(x)) return Interval::kNaN;
  if (x <= grid.min) return samples[0];
  if (x >= grid.max) return samples[size - 1];
  const double last = double(grid.count - 1), s = (x - grid.min) / (grid.max - grid.min) * last;
  const double k = std::min(std::floor(s), last - 1), share = s - k;
  const std::ptrdiff_t i = std::clamp<std::ptrdiff_t>(std::ptrdiff_t(k) - std::ptrdiff_t(first), 0, std::ptrdiff_t(size) - 2);
  const double a = samples[i], b = samples[i + 1], r = a + share * (b - a);
  return std::min(std::max(r, std::min(a, b)), std::max(a, b));
}
double LineTable::value(double x) const { return between(at(), x); }
double LineTable::slope(double x) const { return x >= grid.min && x < grid.max ? rise()[grid.segment(x) - first] : 0.0; }

Interval LineTable::enclose(const Interval& a) const {
  if (a.empty() || (a.is_point() && std::isinf(a.lo))) return {Interval::kNaN, Interval::kNaN, a.may_jump, true};
  const double from = std::max(a.lo, grid.min), to = std::min(a.hi, grid.max);
  Interval r{std::min(between(lo(), from), between(lo(), to)), std::max(between(hi(), from), between(hi(), to)), a.may_jump,
             a.may_be_nan || std::isinf(a.lo) || std::isinf(a.hi)};
  const auto add = [&](std::uint32_t k, std::uint32_t count) {
    double least, greatest;
    line::kernels().extent(lo() + (k - first), hi() + (k - first), count, least, greatest);
    r.lo = std::min(r.lo, least), r.hi = std::max(r.hi, greatest);
  };
  if (const std::uint32_t k0 = grid.segment(a.lo), k1 = grid.segment(a.hi); k0 < k1) add(k0 + 1, k1 - k0);
  if (const auto k = sample_near(grid, a.lo, true)) add(*k, 1);
  if (const auto k = sample_near(grid, a.hi, false)) add(*k, 1);
  return r;
}

Interval LineTable::slopes(const IntervalDual& a) const {
  if (a.d.lo == 0 && a.d.hi == 0 && !a.d.may_be_nan) return Interval::point(0.0);
  if (a.v.empty()) return Interval::nan();
  double least = std::numeric_limits<double>::infinity(), greatest = -least;
  const auto add = [&](std::uint32_t k, std::uint32_t count) {
    double low, high;
    line::kernels().extent(rise_lo() + (k - first), rise_hi() + (k - first), count, low, high);
    least = std::min(least, low), greatest = std::max(greatest, high);
  };
  if (a.v.lo <= grid.min || a.v.hi >= grid.max) least = greatest = 0;  // outside, or a corner at an end
  if (a.v.hi >= grid.min && a.v.lo <= grid.max) {
    const std::uint32_t k0 = grid.segment(a.v.lo), k1 = grid.segment(a.v.hi);
    add(k0, k1 - k0 + 1);
    // A sample at an end of the box is a corner whichever segment the rounded place takes.
    if (const auto k = sample_near(grid, a.v.lo, true); k && *k > 0) add(*k - 1, 1);
    if (const auto k = sample_near(grid, a.v.hi, false); k && *k + 1 < grid.count) add(*k, 1);
  }
  const Interval factor[2] = {Interval::of(least, greatest), a.d};
  Interval r = op_row(ExprOp::Mul).interval(factor, {});
  if (std::isfinite(a.d.lo) && std::isfinite(a.d.hi)) {  // an overflow is rounded outward
    if (r.lo == std::numeric_limits<double>::infinity()) r.lo = std::numeric_limits<double>::max();
    if (r.hi == -std::numeric_limits<double>::infinity()) r.hi = -std::numeric_limits<double>::max();
  }
  return r;
}

}  // namespace palladion::eval
