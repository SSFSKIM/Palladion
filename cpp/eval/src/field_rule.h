// The value of a field (fields.h GridField) as one rule over numbers of any sort: plain ones, ones with tangents, and series
// of ranges (expr_jets.cpp). internal to cpp/eval. T has + - * with T and double, / by double, and:
//   static T of(double);
//   bool at_start(const T&)                 only the left sample and its own slope are asked
//   std::optional<double> cell(const T&);      the whole number of the cell that all of it lies in, or none where it is in several
//   T held(const T&)                           within kFar of 0, where a cell has a whole number
//   std::optional<T> over(const T&, const T&)  the quotient, or none where the divisor may be 0 and is not
#pragma once
#include <algorithm>
#include <array>
#include <optional>

#include "palladion/eval/fields.h"

namespace palladion::eval {

constexpr double kFar = 1e15;  // steps from the first place: still a whole number and its neighbour

/// Read the tensor product in first-axis-first order. Four along each axis, except past a held edge: one sample
/// there, and at the edge itself one-sided differences. The same stencil for numbers, jets, boxes and graph nodes.
template <class T, class Sample, class Mix>
T across_axes(std::uint32_t axes, const Sample& sample, const Mix& mix) {
  std::array<std::uint32_t, 3> at{};
  const auto read = [&](auto&& self, std::uint32_t axis) -> T {
    if (!axis) return sample(at);
    std::array<T, 4> v;
    for (auto& x : v) {
      x = self(self, axis - 1);
      ++at[axis - 1];
    }
    at[axis - 1] = 0;
    return mix(axis - 1, v);
  };
  return read(read, axes);
}

/// The four entries on an axis are a, m, b, n: the two corners and their slopes in the direction of travel.
/// Reflect reverses every derivative that includes the reflected axis. Repeat never reverses one.
struct CurveAxis {
  std::array<std::uint32_t, 2> index{};
  bool reverse = false, held = false, upper = false;
  void set(const GridField::Axis& x, double low) {
    index = {x.within(low), x.within(low + 1)};
    reverse = x.past == schema::Spread::Reflect && index[1] < index[0];
    held = index[0] == index[1];
    upper = x.past == schema::Spread::Pad && low == x.count - 1;
  }
};

struct CurveCell {
  const GridField& field;
  std::shared_ptr<const GridField::Curve> plane;
  std::uint32_t width;
  RowTable::Numbers original;
  std::array<CurveAxis, 3> axis{};
  // Per corner, the offsets of the five neighbours in each axis. Missing steps past a held edge have no offset.
  static constexpr std::size_t absent = SIZE_MAX;
  std::size_t offsets[3][2][5];
  CurveCell(const GridField& f, std::uint32_t column, std::uint32_t k, const std::array<double, 3>& low)
      : field(f), plane(f.curve(column, k, GridField::Use::Cell)), width(f.width(column)) {
    if (!plane) original = f.rows().sample(column, k);
    std::size_t stride = width;
    for (std::uint32_t a = 0; a < f.axes(); ++a) {
      const auto& x = f.axis(a);
      axis[a].set(x, low[a]);
      if (!plane)
        for (int k = 0; k < 2; ++k)
          for (int i = 0; i < 5; ++i) {
            const double p = double(axis[a].index[k]) + i - 2;
            offsets[a][k][i] = x.past == schema::Spread::Pad && (p < 0 || p >= x.count) ? absent : x.within(p) * stride;
          }
      stride *= x.count;
    }
  }
  // One corner's derivative, in the exact operation order of the plane passes. Only the requested axes
  // vary, so even in a volume there are at most 5 x 5 x 5 different source values for this corner.
  double local(const std::array<std::uint32_t, 3>& at, std::uint32_t mask, std::size_t j) const {
    std::array<std::uint32_t, 3> order{};
    int count = 0;
    for (std::uint32_t a = 0; a < field.axes(); ++a) {
      if (mask & (1u << a)) order[count++] = a;
      else j += offsets[a][at[a] >> 1][2];
    }
    const auto apply = [&](auto&& self, int n, std::size_t i) -> double {
      if (!n) return original[i];
      const auto a = order[n - 1];
      const auto one = [&](int k) {
        const auto delta = offsets[a][at[a] >> 1][k];
        return delta == absent ? double(NAN) : self(self, n - 1, i + delta);
      };
      return sample_slope(one(0), one(1), one(2), one(3), one(4));
    };
    double sum = apply(apply, count, j);
    if (count < 2) return sum;
    while (std::next_permutation(order.begin(), order.begin() + count)) sum += apply(apply, count, j);
    return sum / (count == 2 ? 2 : 6);
  }
  double get(const std::array<std::uint32_t, 3>& at, std::uint32_t j) const {
    std::size_t row = 0;
    std::uint32_t mask = 0;
    bool reverse = false;
    for (std::uint32_t a = field.axes(); a-- > 0;) {
      row = row * field.axis(a).count + axis[a].index[at[a] >> 1];
      if (at[a] & 1) mask |= 1u << a, reverse ^= axis[a].reverse;
    }
    const double v = plane ? plane->at(mask, row * width + j) : local(at, mask, j);
    return reverse ? -v : v;
  }
};

template <class T>
struct FieldRule {
  using Place = std::array<T, 3>;  // in steps from the first place of each axis
  using Values = std::array<T, 4>;
  const GridField& f;

  /// x to y, a share w of the way.
  static T between(const T& x, const T& y, const T& w) { return x + (y - x) * w; }

  std::optional<Values> mixed(std::uint32_t column, std::uint32_t k, const Place& q, bool inward = false) const {
    const std::uint32_t axes = f.axes(), width = f.width(column);
    const bool whole = f.kind(column) == schema::ColumnKind::Whole;
    std::array<double, 3> low{};
    Place way{T::of(0), T::of(0), T::of(0)};
    for (std::uint32_t a = 0; a < axes; ++a) {
      const auto at = cell(whole ? q[a] + 0.5 : q[a]);
      if (!at) return {};
      low[a] = *at;
      // A straight auxiliary of a curved column has the inward slope at a held endpoint too.
      if (inward && !f.curved(column) && f.axis(a).past == schema::Spread::Pad && f.axis(a).count > 1 &&
          low[a] == f.axis(a).count - 1 && at_start(q[a] - low[a])) --low[a];
      if (!whole) way[a] = q[a] - low[a];
    }
    if (f.curved(column)) {
      CurveCell patch(f, column, k, low);
      for (std::uint32_t a = 0; a < axes; ++a)
        if (at_start(way[a])) {
          patch.axis[a].index[1] = patch.axis[a].index[0];
          if (!patch.plane) std::copy_n(patch.offsets[a][0], 5, patch.offsets[a][1]);
        }
      Values result{};
      for (std::uint32_t j = 0; j < width; ++j) {
        const auto sample = [&](const auto& at) { return T::of(patch.get(at, j)); };
        const auto mix = [&](std::uint32_t a, const std::array<T, 4>& v) {
          const auto& s = patch.axis[a];
          if (s.held && !s.upper) return v[0];
          if (at_start(way[a])) return v[0] + way[a] * v[1];
          if (s.held) return v[0];
          return SampleCurve<T>(v[0], v[2], v[1], v[3]).value(way[a]);
        };
        result[j] = across_axes<T>(axes, sample, mix);
      }
      return result;
    }
    std::array<GridField::Four, 8> corner;
    f.corners(column, k, low, corner);
    Values v{T::of(0), T::of(0), T::of(0), T::of(0)};
    for (std::uint32_t j = 0; j < width; ++j) {
      if (whole) {
        v[j] = T::of(corner[0][j]);
        continue;
      }
      std::array<T, 4> r{T::of(0), T::of(0), T::of(0), T::of(0)};
      const std::uint32_t n = 1u << (axes - 1);
      for (std::uint32_t c = 0; c < n; ++c) r[c] = way[0] * (corner[2 * c + 1][j] - corner[2 * c][j]) + corner[2 * c][j];
      for (std::uint32_t a = 1; a < axes; ++a)
        for (std::uint32_t c = 0; c < n >> a; ++c) r[c] = between(r[2 * c], r[2 * c + 1], way[a]);
      v[j] = r[0];
    }
    return v;
  }

  /// At sample k, or with `w` a share w of the way from it to the next.
  std::optional<Values> at(std::uint32_t column, const Place& q, std::uint32_t k, const T* w) const {
    std::optional<Values> v;
    const std::uint32_t width = f.width(column);
    if (!w) {
      v = mixed(column, k, q);
      if (!v) return v;
    } else if (f.flow() != kNone) {
      const auto was = mixed(f.flow(), k, q, f.curved(column)), is = mixed(f.flow(), k + 1, q, f.curved(column));
      if (!was || !is) return {};
      Place x = q, y = q;
      const T left = T::of(1) - *w;
      for (std::uint32_t a = 0; a < f.axes(); ++a) {
        x[a] = held(x[a] - (*was)[a] * *w * f.rows().seconds() / f.axis(a).step);
        y[a] = held(y[a] + (*is)[a] * left * f.rows().seconds() / f.axis(a).step);
      }
      v = mixed(column, k, x);
      const auto to = mixed(column, k + 1, y);
      if (!v || !to) return {};
      for (std::uint32_t j = 0; j < width; ++j) (*v)[j] = between((*v)[j], (*to)[j], *w);
    } else {
      v = mixed(column, k, q);
      const auto to = mixed(column, k + 1, q);
      if (!v || !to) return {};
      if (f.rate(column) == kNone) {
        for (std::uint32_t j = 0; j < width; ++j) (*v)[j] = between((*v)[j], (*to)[j], *w);
      } else {
        const auto a = mixed(f.rate(column), k, q, f.curved(column)), b = mixed(f.rate(column), k + 1, q, f.curved(column));
        if (!a || !b) return {};
        const T left = T::of(1) - *w, ease = *w * *w * (T::of(3) - *w * 2);
        for (std::uint32_t j = 0; j < width; ++j)
          (*v)[j] = (*v)[j] + (((*to)[j] - (*v)[j]) * ease + *w * left * f.rows().seconds() * ((*a)[j] * left - (*b)[j] * *w));
      }
    }
    if (f.kind(column) == schema::ColumnKind::Light && width == 4)
      for (std::uint32_t j = 0; j < 3; ++j) {
        const auto c = over((*v)[j], (*v)[3]);
        if (!c) return {};
        (*v)[j] = *c;
      }
    return v;
  }
};

}  // namespace palladion::eval
