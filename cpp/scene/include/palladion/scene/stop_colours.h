// A list of stops read as a table, and where a surface's value lies along one.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <vector>

#include "palladion/eval/scales.h"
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

/// `scale` where its range is from `low` to `high`, as a surface wears it; what it has no colour for is black. `stops`, its own
/// list as floats, become the one colour of a range that has no width.
inline ValueColor::Scale scale_of(const eval::ColourScale& scale, double low, double high, std::vector<GradientStop>& stops) {
  ValueColor::Scale out;
  if (const auto& none = scale.none())
    for (std::size_t k = 0; k < 3; ++k) out.none[k] = float(StopColours::decoded((*none)[k]));
  if (!scale.spans(low, high)) return out;
  if (low == high) {
    const auto c = scale.at(.5);
    stops = {{0, {float(c[0]), float(c[1]), float(c[2]), 1}}}, out.edges = {0};
    return out;
  }
  out.ratio = scale.spacing() == schema::ScaleSpacing::Ratio, out.falls = high < low;
  for (std::size_t i = 0; i < stops.size(); ++i) out.edges.push_back(scale.edge(i, low, high));
  return out;
}

/// A scale's list as the shaders work its colours out (view3d/images.slang ScaleColours): how many stops follow and in which
/// space, whether they lie by ratio (1) and whether two lie at one place (2), and by what the numbers are multiplied so that
/// they rise with the list; what has no number, in linear light; what `share` of the scale's colour is mixed with; and per
/// stop the first number that has reached it, so multiplied, and its colour in the space. No stop where no number has a colour.
inline std::vector<std::array<float, 4>> scale_list(const ValueColor& c, const Vec4& base) {
  const auto& stops = c.stops->stops;
  const auto& at = c.scale->edges;
  const float share = c.share, way = c.scale->falls ? -1.f : 1.f;
  bool edges = false;
  for (std::size_t i = 1; i < stops.size(); ++i) edges |= stops[i].place == stops[i - 1].place;
  std::vector<std::array<float, 4>> out;
  out.push_back({float(at.size()), float(int(c.stops->interpolation)), float((c.scale->ratio ? 1 : 0) + (edges ? 2 : 0)), way});
  const auto mixed = [&](std::size_t k) { return share == 1 ? c.scale->none[k] : base[k] + (c.scale->none[k] - base[k]) * share; };
  out.push_back({mixed(0), mixed(1), mixed(2), 0});
  out.push_back({base[0], base[1], base[2], share});
  for (std::size_t i = 0; i < at.size(); ++i) {
    const auto v = StopColours::into(stops[i].color, c.stops->interpolation, false);
    const float number = c.scale->falls ? std::nextafter(-at[i], INFINITY) : at[i];  // where they fall, one there belongs to the stop before
    out.push_back({number, float(v[0]), float(v[1]), float(v[2])});
  }
  return out;
}

}  // namespace palladion::scene
