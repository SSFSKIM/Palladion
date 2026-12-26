// A list of stops read as a table, and where a surface's value lies along one.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <vector>

#include "palladion/eval/stop_colours.h"
#include "palladion/scene/description.h"

namespace palladion::scene {

using eval::StopColours;

/// An opaque list at `n` even places from 0 to 1, in linear light, mixed with `base` by `share`: what a surface's shading
/// reads, straight between two entries. A hard stop is as wide as one step of the table.
inline std::vector<std::array<float, 4>> linear_table(const StopList& list, float share, const Vec4& base, std::size_t n) {
  std::vector<std::array<float, 4>> out(n);
  const auto& s = list.stops;
  std::size_t next = 0;  // the first stop beyond the place
  for (std::size_t i = 0; i < n; ++i) {
    const double t = double(i) / double(n - 1);
    while (next < s.size() && double(s[next].place) <= t) ++next;
    const GradientStop &lo = s[next ? next - 1 : 0], &hi = s[std::min(next, s.size() - 1)];
    const double from = lo.place, to = hi.place;
    const StopColours between{list.interpolation, list.premultiplied, StopColours::into(lo.color, list.interpolation, list.premultiplied),
                              StopColours::into(hi.color, list.interpolation, list.premultiplied)};
    const auto c = between.at(to > from ? std::clamp((t - from) / (to - from), 0., 1.) : 0);
    for (std::size_t k = 0; k < 3; ++k) out[i][k] = share == 1 ? float(StopColours::decoded(c[k])) : float(base[k] + (StopColours::decoded(c[k]) - base[k]) * share);
    out[i][3] = 1;
  }
  return out;
}

/// The place, from 0 to 1 between the ends of `c`, of the value at a point of the surface before its model, as the form
/// f · (x, y, z, 1); of Formula and Vertex, of the point's own number in the place of x. A range of no width puts every value in the middle.
inline std::array<float, 4> value_place(const ValueColor& c) {
  const double width = double(c.high) - double(c.low);
  std::array<float, 4> f{0, 0, 0, .5f};
  if (!(std::fabs(width) > 0)) return f;
  f[c.value > schema::SurfaceValue::Z ? 0 : std::size_t(c.value)] = float(1 / width);
  f[3] = float(-double(c.low) / width);
  return f;
}

/// The same of a scale's (ValueColor::Scale): the number n lies at n · scale + shift, or with `log` not 0 at
/// log(n · scale) · log, held between 0 and 1. Nothing where no number has a place.
struct ScalePlace {
  float scale = 0, shift = .5f, log = 0;
};
inline std::optional<ScalePlace> scale_place(const ValueColor& c) {
  const double low = c.low, high = c.high;
  if (low == high) return ScalePlace{};
  ScalePlace p;
  if (c.scale->ratio) p = {float(1 / low), 0, float(1 / std::log(high / low))};
  else p = {float(1 / (high - low)), float(-low / (high - low)), 0};
  if (!std::isfinite(p.scale) || !std::isfinite(p.shift) || !std::isfinite(p.log)) return std::nullopt;
  return p;
}

/// A scale's list as the shaders work its colours out (view3d/images.slang ScaleColours): how many stops follow and in which
/// space, the logarithm's factor and whether two stops lie at one place; what has no number, in linear light; what `share` of
/// the scale's colour is mixed with; and per stop its place and its colour in the space. No stop where no number has a place.
inline std::vector<std::array<float, 4>> scale_list(const ValueColor& c, const Vec4& base) {
  const auto place = scale_place(c);
  const auto& stops = c.stops->stops;
  const float count = place ? float(stops.size()) : 0, share = c.share;
  bool edges = false;
  for (std::size_t i = 1; i < stops.size(); ++i) edges |= stops[i].place == stops[i - 1].place;
  std::vector<std::array<float, 4>> out;
  out.push_back({count, float(int(c.stops->interpolation)), place ? place->log : 0, edges ? 1.f : 0.f});
  const auto mixed = [&](std::size_t k) { return share == 1 ? c.scale->none[k] : base[k] + (c.scale->none[k] - base[k]) * share; };
  out.push_back({mixed(0), mixed(1), mixed(2), 0});
  out.push_back({base[0], base[1], base[2], share});
  for (const GradientStop& s : stops) {
    const auto v = StopColours::into(s.color, c.stops->interpolation, false);
    out.push_back({s.place, float(v[0]), float(v[1]), float(v[2])});
  }
  return out;
}

}  // namespace palladion::scene
