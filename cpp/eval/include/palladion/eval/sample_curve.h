// A cell of a sampled table or grid (common.fbs SamplesBetween). Also used to write the graph that a surface reads.
#pragma once
#include <algorithm>
#include <cmath>
#include <limits>

namespace palladion::eval {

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
inline SampleSpan curve_span(SampleSpan prev, SampleSpan a, SampleSpan b, SampleSpan next, bool first, bool last,
                             double l, double h, bool derivative) {
  using S = SampleSpan;
  const auto minus = [](S x, S y) { return S{x.lo - y.hi, x.hi - y.lo}; };
  const auto times = [](S x, double k) { return S{x.lo * k, x.hi * k}; };
  const auto plus = [](S x, S y) { return S{x.lo + y.lo, x.hi + y.hi}; };
  const auto mix = [&](S x, S y, double f) { return plus(times(x, 1 - f), times(y, f)); };
  const auto both = [](S x, S y) { return S{std::min(x.lo, y.lo), std::max(x.hi, y.hi)}; };
  const S d = minus(b, a), m = first ? d : times(minus(b, prev), .5), n = last ? d : times(minus(next, a), .5);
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
  const S all = both(both(prev, a), both(b, next));
  const double size = std::max(std::fabs(all.lo), std::fabs(all.hi));
  if (!(size < std::numeric_limits<double>::max() / 64)) return {-INFINITY, INFINITY};
  const double pad = 256 * (std::numeric_limits<double>::epsilon() * size + std::numeric_limits<double>::denorm_min());
  return {span.lo - pad, span.hi + pad};
}

}  // namespace palladion::eval
