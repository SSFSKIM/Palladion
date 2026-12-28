// Test helper: the self-intersection check of the topology-aware morph's property (C3 V2's
// report, "Stated before the first run"). A path is flattened in float64 and its contours, which
// are its subpaths as its verbs state them, are tested: each is simple, and no two meet.
// Touching counts as crossing.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/curve/morph.h"

namespace morph_check {

// The aligned points at progress t along Manim's straight path: (1 - t) * source + t * target for each coordinate,
// which is the source at 0 and the target at 1 exactly.
inline std::vector<double> morph_points(const palladion::curve::Aligned& aligned, double t) {
  std::vector<double> out(aligned.source.size());
  for (std::size_t i = 0; i < out.size(); ++i) out[i] = (1 - t) * aligned.source[i] + t * aligned.target[i];
  return out;
}

struct Polygon {
  std::vector<std::array<double, 2>> v;
  bool closed = false;
  double perimeter = 0, signed_area = 0;
};

struct Meeting {
  std::size_t contour_a = 0, contour_b = 0;  // equal when one contour meets itself
  std::array<double, 2> near{};
  bool self() const { return contour_a == contour_b; }
  std::string text() const {
    return (self() ? "contour " + std::to_string(contour_a) + " meets itself"
                   : "contours " + std::to_string(contour_a) + " and " + std::to_string(contour_b) + " meet") +
           " near (" + std::to_string(near[0]) + ", " + std::to_string(near[1]) + ")";
  }
};

// The contours of a path of moves, cubics and closes, flattened within `tolerance` of its
// curves: its subpaths, each cubic in equal parameter steps, consecutive vertices within 1e-12
// merged, and contours of no length (perimeter <= 1e-9) or no area (the triangles about the
// first vertex sum to <= 1e-12 in absolute value) left out.
inline std::vector<Polygon> contours_of(const palladion::curve::PathD& path, double tolerance = 1e-4) {
  using palladion::curve::Verb;
  std::vector<Polygon> raw;
  std::size_t k = 0;
  auto same = [](const std::array<double, 2>& a, const std::array<double, 2>& b) {
    return std::fabs(a[0] - b[0]) <= 1e-12 && std::fabs(a[1] - b[1]) <= 1e-12;
  };
  auto push = [&](std::array<double, 2> q) {
    if (raw.back().v.empty() || !same(raw.back().v.back(), q)) raw.back().v.push_back(q);
  };
  for (std::uint8_t verb : path.verbs) {
    if (Verb(verb) == Verb::Move) {
      raw.emplace_back();
      push({path.points[k], path.points[k + 1]});
      k += 2;
    } else if (Verb(verb) == Verb::Cubic) {
      const std::array<double, 2> p0 = {path.points[k - 2], path.points[k - 1]};  // the pen
      const double* c = &path.points[k];
      const double ax = p0[0] - 2 * c[0] + c[2], ay = p0[1] - 2 * c[1] + c[3];
      const double bx = c[0] - 2 * c[2] + c[4], by = c[1] - 2 * c[3] + c[5];
      const double d = std::max(std::sqrt(ax * ax + ay * ay), std::sqrt(bx * bx + by * by));
      const int n = std::max(1, int(std::ceil(std::sqrt(0.75 * d / tolerance))));
      for (int i = 1; i < n; ++i) {
        const double t = double(i) / n, s = 1 - t;
        push({s * s * s * p0[0] + 3 * s * s * t * c[0] + 3 * s * t * t * c[2] + t * t * t * c[4],
              s * s * s * p0[1] + 3 * s * s * t * c[1] + 3 * s * t * t * c[3] + t * t * t * c[5]});
      }
      push({c[4], c[5]});
      k += 6;
    } else {
      raw.back().closed = true;
    }
  }
  std::vector<Polygon> out;
  for (Polygon& p : raw) {
    while (p.closed && p.v.size() > 1 && same(p.v.front(), p.v.back())) p.v.pop_back();
    const std::size_t n = p.v.size(), segments = p.closed ? n : n - 1;
    double fan = 0;
    for (std::size_t i = 0; i < segments; ++i) {
      const auto& a = p.v[i];
      const auto& b = p.v[(i + 1) % n];
      p.perimeter += std::hypot(b[0] - a[0], b[1] - a[1]);
      const double w = (a[0] - p.v[0][0]) * (b[1] - p.v[0][1]) - (b[0] - p.v[0][0]) * (a[1] - p.v[0][1]);
      fan += 0.5 * std::fabs(w);
      p.signed_area += 0.5 * w;
    }
    if (!p.closed) p.signed_area = 0;
    if (p.perimeter <= 1e-9 || fan <= 1e-12) continue;
    out.push_back(std::move(p));
  }
  return out;
}

// Whether the closed segments ab and cd share a point. The turns are exact
// (palladion::curve::orientation, itself checked against integer arithmetic in morph_test.cpp),
// so a contact is found whatever the rounding of a cross product would make of it.
inline bool segments_meet(const std::array<double, 2>& a, const std::array<double, 2>& b,
                          const std::array<double, 2>& c, const std::array<double, 2>& d) {
  using palladion::curve::orientation;
  auto within = [](const std::array<double, 2>& p, const std::array<double, 2>& q, const std::array<double, 2>& r) {
    return std::min(p[0], q[0]) <= r[0] && r[0] <= std::max(p[0], q[0]) && std::min(p[1], q[1]) <= r[1] &&
           r[1] <= std::max(p[1], q[1]);
  };
  const int d1 = orientation(c.data(), d.data(), a.data()), d2 = orientation(c.data(), d.data(), b.data());
  const int d3 = orientation(a.data(), b.data(), c.data()), d4 = orientation(a.data(), b.data(), d.data());
  if (d1 * d2 < 0 && d3 * d4 < 0) return true;
  return (d1 == 0 && within(c, d, a)) || (d2 == 0 && within(c, d, b)) || (d3 == 0 && within(a, b, c)) ||
         (d4 == 0 && within(a, b, d));
}

// The first meeting found: two segments of one contour that are not neighbours, or two
// segments of different contours.
inline std::optional<Meeting> meeting(const std::vector<Polygon>& contours) {
  struct Segment {
    std::array<double, 2> a, b;
    double min_x, max_x, min_y, max_y;
    std::size_t contour, index, count;
    bool closed;
  };
  std::vector<Segment> segments;
  for (std::size_t c = 0; c < contours.size(); ++c) {
    const Polygon& p = contours[c];
    const std::size_t n = p.v.size(), count = p.closed ? n : n - 1;
    for (std::size_t i = 0; i < count; ++i) {
      const auto& a = p.v[i];
      const auto& b = p.v[(i + 1) % n];
      segments.push_back({a, b, std::min(a[0], b[0]), std::max(a[0], b[0]), std::min(a[1], b[1]), std::max(a[1], b[1]),
                          c, i, count, p.closed});
    }
  }
  std::sort(segments.begin(), segments.end(), [](const Segment& x, const Segment& y) { return x.min_x < y.min_x; });
  for (std::size_t i = 0; i < segments.size(); ++i) {
    const Segment& s = segments[i];
    for (std::size_t j = i + 1; j < segments.size() && segments[j].min_x <= s.max_x; ++j) {
      const Segment& o = segments[j];
      if (o.min_y > s.max_y || s.min_y > o.max_y) continue;
      if (s.contour == o.contour) {
        const std::size_t lo = std::min(s.index, o.index), hi = std::max(s.index, o.index);
        if (hi - lo == 1 || (s.closed && lo == 0 && hi == s.count - 1)) continue;  // neighbours share their joint
      }
      if (segments_meet(s.a, s.b, o.a, o.b))
        return Meeting{std::min(s.contour, o.contour),
                       std::max(s.contour, o.contour),
                       {0.5 * (s.a[0] + s.b[0]), 0.5 * (s.a[1] + s.b[1])}};
    }
  }
  return std::nullopt;
}

inline std::optional<Meeting> meeting(const palladion::curve::PathD& path) { return meeting(contours_of(path)); }

}  // namespace morph_check
