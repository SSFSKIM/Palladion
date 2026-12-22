#include "ink.h"

#include <cmath>
#include <span>

namespace palladion::daemon::lint {

namespace S = palladion::schema;
namespace {

constexpr int kChords = 8;

Outline flatten(std::span<const std::uint8_t> verbs, std::span<const double> xy) {
  Outline out;
  Point pen{};
  std::size_t at = 0;
  auto take = [&] {
    Point p{};
    if (at + 1 < xy.size()) p = {xy[at], xy[at + 1]};
    at += 2;
    return p;
  };
  auto curve = [&]<std::size_t N>(std::array<Point, N> control) {
    for (int k = 1; k <= kChords; ++k) {
      const double t = double(k) / kChords;
      std::array<Point, N> w = control;
      for (std::size_t n = N - 1; n > 0; --n)
        for (std::size_t i = 0; i < n; ++i)
          for (int d = 0; d < 2; ++d) w[i][d] += (w[i + 1][d] - w[i][d]) * t;
      out.back().points.push_back(w[0]);
    }
    pen = control[N - 1];
  };
  for (std::uint8_t v : verbs) {
    const auto verb = S::PathVerb(v);
    if (verb == S::PathVerb::MoveTo) {
      pen = take();
      out.push_back({{pen}, {}});
      continue;
    }
    if (out.empty()) out.push_back({{pen}, {}});
    if (verb == S::PathVerb::LineTo) {
      out.back().points.push_back(pen = take());
    } else if (verb == S::PathVerb::QuadTo) {
      const Point a = take(), b = take();
      curve(std::array{pen, a, b});
    } else if (verb == S::PathVerb::CubicTo) {
      const Point a = take(), b = take(), c = take();
      curve(std::array{pen, a, b, c});
    } else {  // Close: back to the subpath's start, where the next one begins unless it moves
      const Point start = out.back().points.front();
      out.back().points.push_back(start);
      pen = start;
    }
  }
  return out;
}

double cross(const Point& o, const Point& a, const Point& b) {
  return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0]);
}
bool segments_cross(const Point& a, const Point& b, const Point& c, const Point& d) {
  return (cross(a, b, c) > 0) != (cross(a, b, d) > 0) && (cross(c, d, a) > 0) != (cross(c, d, b) > 0);
}

bool crosses(const std::vector<Point>& a, const std::vector<Point>& b, const Box& near) {
  auto outside = [&](const Point& p, const Point& q) {
    return std::max(p[0], q[0]) < near.x0 || std::min(p[0], q[0]) > near.x1 || std::max(p[1], q[1]) < near.y0 ||
           std::min(p[1], q[1]) > near.y1;
  };
  for (std::size_t i = 0; i + 1 < a.size(); ++i) {
    if (outside(a[i], a[i + 1])) continue;
    for (std::size_t j = 0; j + 1 < b.size(); ++j)
      if (segments_cross(a[i], a[i + 1], b[j], b[j + 1])) return true;
  }
  return false;
}

bool inside_one(const std::vector<Point>& ring, const Point& p) {
  bool in = false;
  for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++)
    if ((ring[i][1] > p[1]) != (ring[j][1] > p[1]) &&
        p[0] < (ring[j][0] - ring[i][0]) * (p[1] - ring[i][1]) / (ring[j][1] - ring[i][1]) + ring[i][0])
      in = !in;
  return in;
}

// The part of segment pq inside `b`, or nothing.
std::optional<std::array<Point, 2>> clip(const Point& p, const Point& q, const Box& b) {
  double t0 = 0, t1 = 1;
  const double lo[2] = {b.x0, b.y0}, hi[2] = {b.x1, b.y1};
  for (int d = 0; d < 2; ++d) {
    const double v = q[d] - p[d];
    if (v == 0) {
      if (p[d] < lo[d] || p[d] > hi[d]) return std::nullopt;
      continue;
    }
    double a = (lo[d] - p[d]) / v, c = (hi[d] - p[d]) / v;
    if (a > c) std::swap(a, c);
    t0 = std::max(t0, a), t1 = std::min(t1, c);
  }
  if (t0 > t1) return std::nullopt;
  auto at = [&](double t) { return Point{p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t}; };
  return std::array{at(t0), at(t1)};
}

}  // namespace

Outline Ink::outline(const eval::EvaluatedNode& node) {
  using K = eval::NodeGeometry::Kind;
  Outline out;
  if (node.geometry.kind == K::Path && node.geometry.path) {
    out = flatten(node.geometry.path->verbs, node.geometry.path->points);
  } else if (node.geometry.kind == K::PathResource) {
    auto [it, fresh] = local_.try_emplace(node.geometry.resource);
    if (fresh)
      if (const auto bytes = evaluator_.resource(node.geometry.resource)) {
        const auto* data = flatbuffers::GetRoot<S::PathData>(bytes->data());
        if (data->verbs() && data->points())
          it->second = flatten({data->verbs()->data(), data->verbs()->size()}, {data->points()->data(), data->points()->size()});
      }
    out = it->second;
  }
  const eval::Mat4& m = node.world;
  std::erase_if(out, [&](Contour& c) {
    for (Point& p : c.points) {
      p = {m[0] * p[0] + m[4] * p[1] + m[12], m[1] * p[0] + m[5] * p[1] + m[13]};
      if (!std::isfinite(p[0]) || !std::isfinite(p[1])) return true;  // a pole: no line to speak of
      c.box.add(p[0], p[1]);
    }
    return c.points.size() < 2;
  });
  return out;
}

bool inside(const Outline& shape, const Point& p) {
  bool in = false;
  for (const Contour& c : shape) in ^= inside_one(c.points, p);
  return in;
}

bool ink_meets(const Contour& a, const Contour& b) {
  return a.box.meets(b.box) && (crosses(a.points, b.points, b.box) || inside_one(b.points, a.points[0]) ||
                                inside_one(a.points, b.points[0]));
}

bool strikes(const Contour& path, const Contour& glyph) {
  Box middle = glyph.box;
  const double ix = middle.width() / 5, iy = middle.height() / 5;
  middle.x0 += ix, middle.x1 -= ix, middle.y0 += iy, middle.y1 -= iy;
  // Not Box::meets, which wants an area: a level or upright line's box has none.
  if (path.box.x1 < middle.x0 || path.box.x0 > middle.x1 || path.box.y1 < middle.y0 || path.box.y0 > middle.y1)
    return false;
  for (std::size_t i = 0; i + 1 < path.points.size(); ++i)
    if (const auto part = clip(path.points[i], path.points[i + 1], middle)) {
      const Point& p = (*part)[0];
      const Point& q = (*part)[1];
      if (inside_one(glyph.points, p) || inside_one(glyph.points, q)) return true;
      for (std::size_t j = 0; j + 1 < glyph.points.size(); ++j)
        if (segments_cross(p, q, glyph.points[j], glyph.points[j + 1])) return true;
    }
  return false;
}

}  // namespace palladion::daemon::lint
