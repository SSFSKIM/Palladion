// A cell of a sampled table or grid (common.fbs SamplesBetween). Also used to write the graph that a surface reads.
#pragma once
#include <algorithm>
#include <cmath>
#include <limits>

namespace palladion::eval {

/// Five samples in order, absent ones nonfinite. Compare signs, not products: even a subnormal turn counts.
inline double sample_slope(double a, double b, double c, double d, double e) {
  if (!std::isfinite(c)) return NAN;
  if (!std::isfinite(b)) return std::isfinite(d) ? d - c : 0;
  if (!std::isfinite(d)) return c - b;
  const double l = c - b, r = d - c;
  const auto side = [](double step, double other, double far) {
    const bool turn = (far < 0 && other > 0) || (far > 0 && other < 0);
    return turn ? std::max(std::fabs(step), std::fabs(far)) : std::fabs(step);
  };
  const double limit = 3 * std::min(side(l, r, std::isfinite(a) ? b - a : 0), side(r, l, std::isfinite(e) ? e - d : 0));
  return std::max(-limit, std::min(limit, (l + r) * .5));
}

template <class T>
struct SampleCurve {
  T a, m, q, r;

  SampleCurve(T a, T b, T m, T n) : a(a), m(m), q((b - a) * 3 - m * 2 - n), r(m + n - (b - a) * 2) {}
  T value(T f) const { return a + f * (m + f * (q + f * r)); }
  T slope(T f) const { return m + f * (q * 2 + f * (r * 3)); }
};

/// A span of samples or of a curve's values. After reducing one axis of a grid the next axis takes spans as its samples.
struct SampleSpan {
  double lo = 0, hi = 0;
};

/// A cubic's Bezier controls are a, a + m/3, b - n/3, b; the derivative's are m, 3d - m - n, n.
/// Restrict the control polygon to [l,h] by de Casteljau. Unlike the four samples, the controls enclose even a bulge
/// between two equal samples; unlike a bound on the whole cell, this closes in on the value as the box shrinks.
inline SampleSpan curve_span(SampleSpan a, SampleSpan m, SampleSpan b, SampleSpan n,
                             double l, double h, bool derivative) {
  using S = SampleSpan;
  const auto minus = [](S x, S y) { return S{x.lo - y.hi, x.hi - y.lo}; };
  const auto times = [](S x, double k) { return S{x.lo * k, x.hi * k}; };
  const auto plus = [](S x, S y) { return S{x.lo + y.lo, x.hi + y.hi}; };
  const auto mix = [&](S x, S y, double f) { return plus(times(x, 1 - f), times(y, f)); };
  const auto both = [](S x, S y) { return S{std::min(x.lo, y.lo), std::max(x.hi, y.hi)}; };
  const S d = minus(b, a);
  const auto ends = [&](S x, S y) { return both(mix(x, y, l), mix(x, y, h)); };
  S span;
  if (derivative) {
    const S middle = minus(minus(times(d, 3), m), n);
    span = both(ends(mix(m, middle, l), mix(middle, n, l)), ends(mix(m, middle, h), mix(middle, n, h)));
  } else {
    const S u = plus(a, times(m, 1. / 3)), v = minus(b, times(n, 1. / 3));
    const auto side = [&](double f) {
      const S mid = mix(u, v, f);
      return ends(mix(mix(a, u, f), mid, f), mix(mid, mix(v, b, f), f));
    };
    span = both(side(l), side(h));
  }
  // The polynomial and its controls round in different orders. Charge each reduction at the size of its inputs, not
  // the (possibly cancelled) value or slope. A polynomial whose intermediates can overflow has no finite enclosure.
  const S all = both(both(a, m), both(b, n));
  const double size = std::max(std::fabs(all.lo), std::fabs(all.hi));
  if (!(size < std::numeric_limits<double>::max() / 64)) return {-INFINITY, INFINITY};
  const double pad = 256 * (std::numeric_limits<double>::epsilon() * size + std::numeric_limits<double>::denorm_min());
  return {span.lo - pad, span.hi + pad};
}

}  // namespace palladion::eval
