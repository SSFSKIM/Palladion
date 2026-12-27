#include "ink.h"

#include <algorithm>
#include <cmath>
#include <span>

#include "palladion/eval/paint_order.h"
#include "palladion/eval/reads.h"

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

// How often the ring turns about `p`.
int turns(const std::vector<Point>& ring, const Point& p) {
  int n = 0;
  for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++)
    if ((ring[i][1] > p[1]) != (ring[j][1] > p[1]) &&
        p[0] < (ring[j][0] - ring[i][0]) * (p[1] - ring[i][1]) / (ring[j][1] - ring[i][1]) + ring[i][0])
      n += ring[i][1] > ring[j][1] ? 1 : -1;
  return n;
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

double distance(const Point& p, const Point& a, const Point& b) {
  const double dx = b[0] - a[0], dy = b[1] - a[1], length = dx * dx + dy * dy;
  const double t = length > 0 ? std::clamp(((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / length, 0.0, 1.0) : 0;
  return std::hypot(p[0] - a[0] - t * dx, p[1] - a[1] - t * dy);
}

}  // namespace

Outline outline_of(const Box& b) {
  Outline out;
  out.push_back({{{b.x0, b.y0}, {b.x1, b.y0}, {b.x1, b.y1}, {b.x0, b.y1}, {b.x0, b.y0}}, b});
  return out;
}

Outline Ink::outline(const eval::EvaluatedScene& s, std::uint32_t i, const eval::Mat4& m) {
  using K = eval::NodeGeometry::Kind;
  const eval::EvaluatedNode& node = s.nodes[i];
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
  } else if (const eval::NodeGeometry& g = node.geometry; g.kind == K::Trail && g.last > 0) {
    if (const auto bytes = evaluator_.resource(g.resource)) {  // segments first..last, then the head
      const auto& xy = *flatbuffers::GetRoot<S::PathData>(bytes->data())->points();
      Contour& c = out.emplace_back();
      for (std::uint64_t k = g.first - 1; k <= g.last && 2 * k + 1 < xy.size(); ++k)
        c.points.push_back({xy[std::uint32_t(2 * k)], xy[std::uint32_t(2 * k + 1)]});
      if (g.head) c.points.push_back(g.head_point);
    }
  }
  const S::Node& of = *nodes_[i];
  const S::PathAlternate* drawn = eval::alternate_of(of, eval::drawing_of(of, node[S::PropertyId::Choice][0]));
  if (drawn && drawn->look()) out.even_odd = drawn->look()->fill_rule() == S::FillRule::EvenOdd;
  else if (const auto* path = of.kind_as_Path2D()) out.even_odd = path->fill_rule() == S::FillRule::EvenOdd;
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

Box Ink::box(const eval::EvaluatedScene& s, std::uint32_t i) {
  const eval::EvaluatedNode& n = s.nodes[i];
  Box b;
  if (n.geometry.kind == eval::NodeGeometry::Kind::Trail) {
    for (const Contour& c : outline(s, i)) b.add(c.box);
  } else if (!n.bounds.empty()) {
    b.add(n.bounds.min[0], n.bounds.min[1]);
    b.add(n.bounds.max[0], n.bounds.max[1]);
  }
  return b;
}

bool Ink::off_frame(const eval::EvaluatedScene& s, std::uint32_t i) {
  const auto* size = composition_.frame_size();
  const Box b = box(s, i).grown(half_stroke(s.nodes[i]));
  if (!size || !(b.width() >= 0) || !(b.height() >= 0)) return false;
  return b.x0 > size->x() / 2 || b.x1 < -size->x() / 2 || b.y0 > size->y() / 2 || b.y1 < -size->y() / 2;
}

std::vector<std::uint32_t> Ink::cover(const eval::EvaluatedScene& s, std::uint32_t i,
                                      std::vector<std::pair<std::uint32_t, Box>>& under) {
  std::vector<std::uint32_t> hidden;
  const eval::EvaluatedNode& n = s.nodes[i];
  const Box b = box(s, i);
  if (!(hiding(s, i) >= 0.8 && b.width() > 0 && b.height() > 0)) return hidden;
  std::optional<Outline> shape;
  std::erase_if(under, [&](const auto& u) {
    if (!b.holds(u.second)) return false;
    if (!shape) shape = outline(s, i);
    if (!hides(*shape, outline(s, u.first))) return false;
    hidden.push_back(u.first);
    return true;
  });
  return hidden;
}

std::vector<double> faded(const eval::SceneEvaluator& evaluator, const S::Composition& c, const eval::EvaluatedScene& s) {
  const std::vector<eval::Ordered> ordered = eval::ordered_nodes(c);
  const eval::Beside beside(ordered, [&](std::uint32_t i) -> const eval::EvaluatedNode& { return s.nodes[i]; });
  const auto parent = [&](std::uint32_t i) { return c.nodes()->Get(i)->parent(); };
  const auto above = [&](std::uint32_t i) { return eval::takes_room(c.nodes()->Get(i)->part()) ? parent(i) : -1; };  // whose Opacity is in its own
  const auto own = [&](std::uint32_t i) { return std::clamp(s.nodes[i][S::PropertyId::LayerOpacity][0], 0.0, 1.0); };
  std::vector<double> layer(s.nodes.size(), 1), there(s.nodes.size(), 1);
  for (std::uint32_t i = 0; i < s.nodes.size(); ++i) {  // parents precede children
    if (beside.away(i)) {  // the fades of what it left and of what it stands in, each once
      const auto host = [&](std::uint32_t n) { return beside.host(n); };
      for (std::uint32_t a : eval::layers_over(i, parent, host)) layer[i] *= own(a);
      std::vector<std::uint32_t> known;
      for (std::int32_t a = std::int32_t(i); a >= 0; a = above(std::uint32_t(a))) known.push_back(std::uint32_t(a));
      const std::size_t mine = known.size();
      eval::opacities_around(i, parent, host, [&](std::uint32_t n) { return evaluator.fades_as_one(n); }, above, known);
      for (std::size_t k = mine; k < known.size(); ++k) there[i] *= s.nodes[known[k]][S::PropertyId::Opacity][0];
    } else if (parent(i) < 0) {
      layer[i] = own(i);
    } else {
      layer[i] = own(i) * layer[std::size_t(parent(i))];
      there[i] = there[std::size_t(parent(i))];
    }
  }
  for (std::size_t i = 0; i < layer.size(); ++i) layer[i] *= there[i];
  return layer;
}

eval::EvaluatedScene seen_at(const eval::SceneEvaluator& evaluator, const S::Composition& c, std::int64_t flicks) {
  eval::EvaluatedScene s = evaluator.evaluate(flicks);
  const std::vector<double> left = faded(evaluator, c, s);
  for (std::size_t i = 0; i < left.size(); ++i) s.nodes[i].opacity *= left[i];
  return s;
}

Ink::Ink(const eval::SceneEvaluator& evaluator, const S::Composition& c)
    : thinned_(c.nodes()->size()), evaluator_(evaluator), composition_(c), nodes_(*c.nodes()) {
  const auto layer = [](S::PropertyId id) { return id == S::PropertyId::LayerOpacity; };
  if (const auto* tracks = c.tracks())
    for (const S::Track* t : *tracks)
      if (layer(t->property()) && t->node() < thinned_.size()) thinned_[t->node()] = 1;
  for (std::uint32_t i = 0; i < thinned_.size(); ++i) {
    if (nodes_[i]->blend() != S::BlendMode::Normal) thinned_[i] = 1;
    if (const auto* props = nodes_[i]->properties())
      for (const S::Property* p : *props)
        if (layer(p->id())) thinned_[i] = 1;
    if (!eval::takes_room(nodes_[i]->part()) && nodes_[i]->parent() >= 0) thinned_[std::size_t(nodes_[i]->parent())] = 1;
  }
  const std::vector<eval::Ordered> ordered = eval::ordered_nodes(c);
  for (bool again = true; again;) {
    for (std::uint32_t i = 0; i < thinned_.size(); ++i)  // parents precede children
      if (nodes_[i]->parent() >= 0 && thinned_[std::size_t(nodes_[i]->parent())]) thinned_[i] = 1;
    again = false;
    for (const eval::Ordered& o : ordered)  // and one that may stand in such a group's picture
      for (const eval::Ordered::Entry& e : o.by)
        if (const std::int32_t up = nodes_[e.node]->parent(); up >= 0 && thinned_[std::size_t(up)] && !thinned_[o.node])
          thinned_[o.node] = 1, again = true;
  }
}

double Ink::hiding(const eval::EvaluatedScene& s, std::uint32_t i) const {
  const eval::EvaluatedNode& n = s.nodes[i];
  if (thinned_[i]) return 0;
  double thinnest = 1;
  if (n.paints && n.paints->edge) return 0;  // it may be clear about its outline, or by its stops anywhere
  if (n.paints && n.paints->fill) {
    const eval::EvaluatedPaint& fill = *n.paints->fill;
    const eval::EvaluatedPaint& g = fill.form && fill.form->base ? *fill.form->base : fill;  // light leaves the alpha of what it lies on
    if (g.kind == eval::EvaluatedPaint::Kind::None) return 0;
    if (g.kind == eval::EvaluatedPaint::Kind::Soft || g.kind == eval::EvaluatedPaint::Kind::Image || g.kind == eval::EvaluatedPaint::Kind::Field || g.kind == eval::EvaluatedPaint::Kind::Shader)
      return 0;  // it may be clear anywhere
    if (g.kind == eval::EvaluatedPaint::Kind::Solid) thinnest = g.color[3];
    for (const auto& stop : g.stops) thinnest = std::min(thinnest, stop.color[3]);
  }
  return n.opacity * n[S::PropertyId::FillOpacity][0] * thinnest;
}

bool inside(const Outline& shape, const Point& p) {
  int n = 0;
  for (const Contour& c : shape)
    if (p[0] >= c.box.x0 && p[0] <= c.box.x1 && p[1] >= c.box.y0 && p[1] <= c.box.y1) n += turns(c.points, p);
  return shape.even_odd ? n % 2 != 0 : n != 0;
}

bool hides(const Outline& cover, const Outline& under) {
  if (under.empty()) return false;
  Box all;
  for (const Contour& c : under) all.add(c.box);
  const Point mid{(all.x0 + all.x1) / 2, (all.y0 + all.y1) / 2};
  Outline ink = under;
  for (Contour& c : ink) {
    c.box = {};
    for (Point& p : c.points) {
      for (int d = 0; d < 2; ++d) p[d] += (mid[d] - p[d]) / 100;
      c.box.add(p[0], p[1]);
    }
    if (!inside(cover, c.points[0])) return false;
  }
  for (const Contour& edge : cover) {
    std::vector<Point> ring = edge.points;
    ring.push_back(ring.front());  // a fill closes what is open
    if (inside(ink, ring[0])) return false;
    for (const Contour& c : ink)
      if (crosses(ring, c.points, c.box)) return false;
  }
  return true;
}

std::vector<Point> ink_points(const Contour& letter, const Outline& text) {
  constexpr int kAcross = 8;
  std::vector<Point> out;
  for (int k = 0; k < kAcross * kAcross; ++k) {
    const Point p{letter.box.x0 + letter.box.width() * (k % kAcross + 0.5) / kAcross,
                  letter.box.y0 + letter.box.height() * (k / kAcross + 0.5) / kAcross};
    if (inside(text, p)) out.push_back(p);
  }
  return out;
}

bool ink_meets(const Contour& a, const Outline& A, const Contour& b, const Outline& B) {
  return a.box.meets(b.box) &&
         (crosses(a.points, b.points, b.box) || inside(B, a.points[0]) || inside(A, b.points[0]));
}

bool passes(const Outline& shape, const Point& p, double reach) {
  for (const Contour& c : shape)
    if (c.box.grown(reach).holds(Box{p[0], p[1], p[0], p[1]}))
      for (std::size_t i = 0; i + 1 < c.points.size(); ++i)
        if (distance(p, c.points[i], c.points[i + 1]) <= reach) return true;
  return false;
}

bool strikes(const Contour& path, double half, const Contour& letter, const Outline& text) {
  Box middle = letter.box;
  const double ix = middle.width() / 5, iy = middle.height() / 5;
  middle.x0 += ix, middle.x1 -= ix, middle.y0 += iy, middle.y1 -= iy;
  const Box reach = middle.grown(half);
  // Not Box::meets, which wants an area: a level or upright line's box has none.
  if (path.box.x1 < reach.x0 || path.box.x0 > reach.x1 || path.box.y1 < reach.y0 || path.box.y0 > reach.y1)
    return false;
  // Whether the part of a segment in `b` touches the ink, the line taken as having no width.
  auto touches = [&](const Point& a, const Point& b, const Box& in) {
    const auto part = clip(a, b, in);
    if (!part) return false;
    const auto& [p, q] = *part;
    if (inside(text, p) || inside(text, q)) return true;
    for (std::size_t j = 0; j + 1 < letter.points.size(); ++j)
      if (segments_cross(p, q, letter.points[j], letter.points[j + 1])) return true;
    return false;
  };
  bool near = false, enclosed = false;
  for (std::size_t i = 0; i + 1 < path.points.size(); ++i) {
    const Point &a = path.points[i], &b = path.points[i + 1];
    if (touches(a, b, middle)) return true;
    near = near || clip(a, b, reach);
    if (const auto part = clip(a, b, middle)) enclosed = enclosed || turns(letter.points, (*part)[0]);
  }
  // In a counter, which may be all of the middle: struck where it leaves over the ink around it.
  if (enclosed)
    for (std::size_t i = 0; i + 1 < path.points.size(); ++i)
      if (touches(path.points[i], path.points[i + 1], letter.box.grown(1e-6))) return true;  // its own edge included
  if (!near) return false;
  // Beside the ink, and wide enough to cover some.
  for (const Point& p : ink_points(letter, text))
    if (enclosed || (p[0] >= middle.x0 && p[0] <= middle.x1 && p[1] >= middle.y0 && p[1] <= middle.y1))
      for (std::size_t i = 0; i + 1 < path.points.size(); ++i)
        if (distance(p, path.points[i], path.points[i + 1]) <= half) return true;
  return false;
}

}  // namespace palladion::daemon::lint
