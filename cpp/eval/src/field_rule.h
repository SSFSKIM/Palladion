// The value of a field (fields.h GridField) as one rule over numbers of any sort: plain ones, ones with tangents, and series
// of ranges (expr_jets.cpp). internal to cpp/eval. T has + - * with T and double, / by double, and:
//   static T of(double);
//   std::optional<double> cell(const T&);      the whole number of the cell that all of it lies in, or none where it is in several
//   T held(const T&)                           within kFar of 0, where a cell has a whole number
//   std::optional<T> over(const T&, const T&)  the quotient, or none where the divisor may be 0 and is not
#pragma once
#include <array>
#include <optional>

#include "palladion/eval/fields.h"

namespace palladion::eval {

constexpr double kFar = 1e15;  // steps from the first place: still a whole number and its neighbour

template <class T>
struct FieldRule {
  using Place = std::array<T, 3>;  // in steps from the first place of each axis
  using Values = std::array<T, 4>;
  const GridField& f;

  /// x to y, a share w of the way.
  static T between(const T& x, const T& y, const T& w) { return x + (y - x) * w; }

  std::optional<Values> mixed(std::uint32_t column, std::uint32_t k, const Place& q) const {
    const std::uint32_t axes = f.axes(), width = f.width(column);
    const bool whole = f.kind(column) == schema::ColumnKind::Whole;
    std::array<double, 3> low{};
    Place way{T::of(0), T::of(0), T::of(0)};
    for (std::uint32_t a = 0; a < axes; ++a) {
      const auto at = cell(whole ? q[a] + 0.5 : q[a]);
      if (!at) return {};
      low[a] = *at;
      if (!whole) way[a] = q[a] - low[a];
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
      const auto was = mixed(f.flow(), k, q), is = mixed(f.flow(), k + 1, q);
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
        const auto a = mixed(f.rate(column), k, q), b = mixed(f.rate(column), k + 1, q);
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
