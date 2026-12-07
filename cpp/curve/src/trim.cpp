// The partial path by proportion of curves is a port of Manim Community 0.20.1's
// VMobject.pointwise_become_partial (MIT licence, MANIM_LICENSE beside this file).
#include "palladion/curve/trim.h"

#include <cmath>

namespace palladion::curve {

bool operator<(const CurvePos& x, const CurvePos& y) { return x.index < y.index || (x.index == y.index && x.t < y.t); }

CurvePos position(const Spline& spline, const ArcLengths* lengths, double a, TrimMode mode) {
  if (mode == TrimMode::ArcLength) return lengths->at(spline, a * lengths->total());
  return spline.at_proportion(a);
}

std::optional<Span> trim_span(const Spline& spline, const ArcLengths* lengths, double a, double b, TrimMode mode) {
  if (std::isnan(a) || std::isnan(b) || b < a) return std::nullopt;
  return Span{position(spline, lengths, a, mode), position(spline, lengths, b, mode)};
}

PathD trim(const PathD& path, double a, double b, TrimMode mode) {
  if (std::isnan(a) || std::isnan(b) || b < a) return {};
  if (a <= 0 && b >= 1) return path;
  const Spline spline = Spline::of(path);
  if (spline.size() == 0) return path;
  std::optional<ArcLengths> lengths;
  if (mode == TrimMode::ArcLength) lengths.emplace(spline);
  const auto span = trim_span(spline, lengths ? &*lengths : nullptr, a, b, mode);
  PathD out;
  spline.extract(span->from, span->to, out);
  return out;
}

}  // namespace palladion::curve
