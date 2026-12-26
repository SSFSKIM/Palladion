#include "tiles.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_map>

namespace palladion::sim::cloth {

namespace {
using V2 = std::array<double, 2>;
V2 operator-(const V2& a, const V2& b) { return {a[0] - b[0], a[1] - b[1]}; }
double dot(const V2& a, const V2& b) { return a[0] * b[0] + a[1] * b[1]; }
}  // namespace

double cross2(const V2& a, const V2& b) { return a[0] * b[1] - a[1] * b[0]; }
double area_of(const ClothMesh& m, std::size_t f) {
  const V2 *q = &m.pattern[3 * f];
  return std::abs(cross2(q[1] - q[0], q[2] - q[0])) / 2;
}

Edges edges_of(const std::vector<std::array<std::uint32_t, 3>>& faces) {
  struct Side {
    std::uint32_t a, b, across;
    std::size_t order;
  };
  std::vector<Side> sides;
  sides.reserve(3 * faces.size());
  for (std::size_t k = 0; k < 3; ++k)
    for (std::size_t f = 0; f < faces.size(); ++f) {
      const std::uint32_t a = faces[f][k], b = faces[f][(k + 1) % 3];
      sides.push_back({std::min(a, b), std::max(a, b), faces[f][(k + 2) % 3], sides.size()});
    }
  std::sort(sides.begin(), sides.end(), [](const Side& x, const Side& y) { return std::tie(x.a, x.b, x.order) < std::tie(y.a, y.b, y.order); });
  Edges out;
  for (std::size_t i = 0, j; i < sides.size(); i = j) {
    for (j = i; j < sides.size() && sides[j].a == sides[i].a && sides[j].b == sides[i].b; ++j) {}
    out.edges.push_back({sides[i].a, sides[i].b});
    if (j - i == 2) out.hinges.push_back({sides[i].a, sides[i].b, sides[i].across, sides[i + 1].across});
    if (j - i > 2) throw std::runtime_error("an edge of the cloth has more than two faces, between points " + std::to_string(sides[i].a) + " and " + std::to_string(sides[i].b));
  }
  return out;
}

Tiles tiles_of(std::uint32_t points, const std::vector<std::array<std::uint32_t, 3>>& faces, const Edges& edges) {
  const std::uint32_t count = (points + 63) / 64;
  // Each tile with every element that touches a point of its own, and with those whose first point is its own.
  const auto touching = [&](const auto& of) {
    std::vector<std::vector<std::uint32_t>> out(count);
    for (std::uint32_t e = 0; e < of.size(); ++e)
      for (const std::uint32_t v : of[e])
        if (auto& t = out[v / 64]; t.empty() || t.back() != e) t.push_back(e);
    return out;
  };
  const auto owned = [&](const auto& of) {
    std::vector<std::vector<std::uint32_t>> out(count);
    for (std::uint32_t e = 0; e < of.size(); ++e) out[*std::min_element(of[e].begin(), of[e].end()) / 64].push_back(e);
    return out;
  };
  const auto tf = touching(faces), th = touching(edges.hinges), of = owned(faces), oe = owned(edges.edges);
  const auto packed = [](const std::uint32_t* local, const auto& e) {
    std::uint32_t out = 0, shift = 0;
    for (const std::uint32_t v : e) out |= local[v] << shift, shift += 8;
    return out;
  };
  Tiles out;
  std::vector<std::uint32_t> local(points, 0), rim;
  for (std::uint32_t t = 0; t < count; ++t) {
    const std::uint32_t a = 64 * t, b = std::min(points, a + 64);
    rim.clear();
    const auto beyond = [&](std::uint32_t v) {
      if (v < a || v >= b) rim.push_back(v);
    };
    for (const std::uint32_t f : tf[t]) std::for_each(faces[f].begin(), faces[f].end(), beyond);
    for (const std::uint32_t h : th[t]) std::for_each(edges.hinges[h].begin(), edges.hinges[h].end(), beyond);
    std::sort(rim.begin(), rim.end()), rim.erase(std::unique(rim.begin(), rim.end()), rim.end());
    if (b - a + rim.size() > kMostPoints || tf[t].size() > kMostFaces || th[t].size() > kMostHinges || oe[t].size() > kMostTouching)
      throw std::runtime_error("a tile of the cloth has " + std::to_string(b - a + rim.size()) + " points, " + std::to_string(tf[t].size()) + " faces and " + std::to_string(th[t].size()) +
                               " hinges: its points don't lie together in the order they are given, or one has very many faces");
    for (std::uint32_t v = a; v < b; ++v) local[v] = v - a;
    for (std::uint32_t i = 0; i < rim.size(); ++i) local[rim[i]] = b - a + i;
    out.tiles.push_back({a, b - a, std::uint32_t(out.rim.size()), std::uint32_t(rim.size()), std::uint32_t(out.tri.size()), std::uint32_t(tf[t].size()), std::uint32_t(out.hin.size()),
                         std::uint32_t(th[t].size()), std::uint32_t(out.off.size()), std::uint32_t(out.gat.size()), std::uint32_t(out.otri.size()), std::uint32_t(of[t].size()),
                         std::uint32_t(out.oedge.size()), std::uint32_t(oe[t].size()), {}});
    // Of each own point: its corners of faces, then of hinges.
    std::array<std::vector<std::uint16_t>, 64> at;
    for (std::uint32_t k = 0; k < 3; ++k)
      for (std::uint32_t i = 0; i < tf[t].size(); ++i)
        if (const std::uint32_t v = faces[tf[t][i]][k]; v >= a && v < b) at[v - a].push_back(std::uint16_t(i | k << 10));
    for (std::uint32_t k = 0; k < 4; ++k)
      for (std::uint32_t i = 0; i < th[t].size(); ++i)
        if (const std::uint32_t v = edges.hinges[th[t][i]][k]; v >= a && v < b) at[v - a].push_back(std::uint16_t(i | k << 10 | 1u << 12));
    std::uint32_t sum = 0;
    for (std::uint32_t i = 0; i < 65; ++i) {
      out.off.push_back(std::uint16_t(sum));
      if (i < 64) sum += std::uint32_t(at[i].size()), out.gat.insert(out.gat.end(), at[i].begin(), at[i].end());
    }
    for (const std::uint32_t f : tf[t]) out.tri.push_back(packed(local.data(), faces[f])), out.face_of.push_back(f);
    for (const std::uint32_t h : th[t]) out.hin.push_back(packed(local.data(), edges.hinges[h])), out.hinge_of.push_back(h);
    for (const std::uint32_t f : of[t]) out.otri.push_back(packed(local.data(), faces[f]));
    for (const std::uint32_t e : oe[t]) out.oedge.push_back(std::uint16_t(packed(local.data(), edges.edges[e])));
    out.rim.insert(out.rim.end(), rim.begin(), rim.end());
    std::uint32_t n = 0, last = ~0u;
    for (const std::uint32_t v : rim)
      if (v / 64 != last && n < 16) out.near.push_back(last = v / 64), ++n;
    for (; n < 16; ++n) out.near.push_back(~0u);
  }
  return out;
}

BodyTiles body_tiles(const ClothBody& body, std::uint32_t base) {
  constexpr std::size_t kMany = 100;  // faces at a point, as at the middle of a disc: it comes last, so that the others own them
  const std::uint32_t count = std::uint32_t(body.points.size());
  std::vector<std::vector<std::uint32_t>> at(count);  // of each point its faces
  for (std::uint32_t f = 0; f < body.faces.size(); ++f)
    for (const std::uint32_t v : body.faces[f]) at[v].push_back(f);
  std::vector<std::vector<std::uint32_t>> runs, last;
  std::vector<std::uint32_t> all;
  for (std::uint32_t v = 0; v < count; ++v)
    if (at[v].size() > kMany) last.push_back({v});
    else if (!at[v].empty()) all.push_back(v);
  const auto fits = [&](std::span<const std::uint32_t> own) {  // with every face and edge at a point of its own, some of which may come to be another's
    std::vector<std::uint32_t> faces, points(own.begin(), own.end());
    std::vector<std::array<std::uint32_t, 2>> edges;
    for (const std::uint32_t v : own) faces.insert(faces.end(), at[v].begin(), at[v].end());
    std::sort(faces.begin(), faces.end()), faces.erase(std::unique(faces.begin(), faces.end()), faces.end());
    for (const std::uint32_t f : faces) points.insert(points.end(), body.faces[f].begin(), body.faces[f].end());
    std::sort(points.begin(), points.end()), points.erase(std::unique(points.begin(), points.end()), points.end());
    if (faces.size() > 160 || points.size() > 250) return false;
    const std::set<std::uint32_t> mine(own.begin(), own.end());
    for (const std::uint32_t f : faces)
      for (std::size_t k = 0; k < 3; ++k)
        if (const std::uint32_t a = body.faces[f][k], b = body.faces[f][(k + 1) % 3]; mine.contains(a) || mine.contains(b)) edges.push_back({std::min(a, b), std::max(a, b)});
    std::sort(edges.begin(), edges.end()), edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
    return edges.size() <= kMostTouching;
  };
  const auto split = [&](const auto& self, std::span<std::uint32_t> own) -> void {
    if (own.empty()) return;
    if (own.size() == 1 || (own.size() <= 64 && fits(own))) return void(runs.emplace_back(own.begin(), own.end()));
    std::array<float, 3> low = body.points[own[0]], high = low;
    for (const std::uint32_t v : own)
      for (int k = 0; k < 3; ++k) low[k] = std::min(low[k], body.points[v][k]), high[k] = std::max(high[k], body.points[v][k]);
    int axis = 0;
    for (int k = 1; k < 3; ++k)
      if (high[k] - low[k] > high[axis] - low[axis]) axis = k;
    std::sort(own.begin(), own.end(), [&](std::uint32_t a, std::uint32_t b) { return std::tie(body.points[a][axis], a) < std::tie(body.points[b][axis], b); });
    const std::size_t half = own.size() > 64 ? (own.size() / 2 + 63) / 64 * 64 : own.size() / 2;
    self(self, own.first(half)), self(self, own.subspan(half));
  };
  split(split, all);
  runs.insert(runs.end(), last.begin(), last.end());

  BodyTiles out;
  std::vector<std::uint32_t> number(count, ~0u);
  for (const auto& run : runs) {
    for (const std::uint32_t v : run) number[v] = std::uint32_t(out.points.size()), out.points.push_back(v);
    out.points.resize((out.points.size() + 63) / 64 * 64, ~0u);
  }
  std::vector<std::vector<std::array<std::uint32_t, 3>>> faces(runs.size());  // each its first point's, by the new numbers
  std::vector<std::vector<std::array<std::uint32_t, 2>>> edges(runs.size());
  for (const auto& f : body.faces) {
    const std::array<std::uint32_t, 3> n{number[f[0]], number[f[1]], number[f[2]]};
    faces[std::min({n[0], n[1], n[2]}) / 64].push_back(n);
    for (int k = 0; k < 3; ++k) {
      const std::uint32_t a = std::min(n[k], n[(k + 1) % 3]), b = std::max(n[k], n[(k + 1) % 3]);
      edges[a / 64].push_back({a, b});
    }
  }
  Tiles& o = out.tiles;
  for (std::uint32_t t = 0; t < runs.size(); ++t) {
    const std::uint32_t a = 64 * t, own = std::uint32_t(runs[t].size());
    std::sort(edges[t].begin(), edges[t].end()), edges[t].erase(std::unique(edges[t].begin(), edges[t].end()), edges[t].end());
    std::vector<std::uint32_t> rim;
    const auto beyond = [&](std::uint32_t v) { if (v / 64 != t) rim.push_back(v); };
    for (const auto& f : faces[t]) std::for_each(f.begin(), f.end(), beyond);
    for (const auto& e : edges[t]) std::for_each(e.begin(), e.end(), beyond);
    std::sort(rim.begin(), rim.end()), rim.erase(std::unique(rim.begin(), rim.end()), rim.end());
    if (own + rim.size() > kMostTouching || faces[t].size() > kMostTouching || edges[t].size() > kMostTouching) throw std::runtime_error("what the cloth touches has too many faces at one point");
    const auto local = [&](std::uint32_t v) { return v / 64 == t ? v - a : own + std::uint32_t(std::ranges::lower_bound(rim, v) - rim.begin()); };
    o.tiles.push_back({base + a, own, std::uint32_t(o.rim.size()), std::uint32_t(rim.size()), 0, 0, 0, 0, 0, 0, std::uint32_t(o.otri.size()), std::uint32_t(faces[t].size()), std::uint32_t(o.oedge.size()),
                       std::uint32_t(edges[t].size()), {}});
    for (const auto& f : faces[t]) o.otri.push_back(local(f[0]) | local(f[1]) << 8 | local(f[2]) << 16);
    for (const auto& e : edges[t]) o.oedge.push_back(std::uint16_t(local(e[0]) | local(e[1]) << 8));
    for (const std::uint32_t v : rim) o.rim.push_back(base + v);
  }
  return out;
}

namespace {

// Of a directed side a to b: which corner of which face begins it.
class Sides {
 public:
  explicit Sides(const std::vector<std::array<std::uint32_t, 3>>& faces) {
    at_.reserve(3 * faces.size());
    for (std::size_t f = 0; f < faces.size(); ++f)
      for (std::uint32_t k = 0; k < 3; ++k) at_.emplace(key(faces[f][k], faces[f][(k + 1) % 3]), 3 * f + k);
  }
  std::size_t of(std::uint32_t a, std::uint32_t b) const {
    const auto it = at_.find(key(a, b));
    if (it == at_.end()) throw std::runtime_error("the cloth's faces do not all turn one way, at points " + std::to_string(a) + " and " + std::to_string(b));
    return it->second;
  }

 private:
  static std::uint64_t key(std::uint32_t a, std::uint32_t b) { return std::uint64_t(a) << 32 | b; }
  std::unordered_map<std::uint64_t, std::size_t> at_;
};

}  // namespace

std::vector<std::array<double, 4>> folds_of(const ClothMesh& m, const Edges& edges, double warp, double weft) {
  const Sides sides(m.faces);
  const std::size_t count = edges.hinges.size();
  std::vector<std::array<double, 4>> c(count);
  std::vector<double> area(count);
  std::vector<V2> way(count);  // of the edge, in one of its faces
  std::vector<std::array<V2, 4>> laid(count);  // its points there, the other face laid beside that one, for the two may lie apart in the pattern
  for (std::size_t h = 0; h < count; ++h) {
    const Hinge& q = edges.hinges[h];
    for (int side = 0; side < 2; ++side) {
      const std::size_t i = side == 0 ? sides.of(q[0], q[1]) : sides.of(q[1], q[0]), f = i / 3, k = i % 3;
      const V2 a = m.pattern[3 * f + k], b = m.pattern[3 * f + (k + 1) % 3], o = m.pattern[3 * f + (k + 2) % 3];
      const auto cot = [](const V2& at, const V2& p, const V2& r) { return dot(p - at, r - at) / std::abs(cross2(p - at, r - at)); };
      const double ca = cot(a, b, o), cb = cot(b, a, o), k0 = side == 0 ? ca : cb, k1 = side == 0 ? cb : ca;  // at the hinge's first point and at its second
      area[h] += std::abs(cross2(b - a, o - a)) / 2;
      c[h][0] += k1, c[h][1] += k0, c[h][m.faces[f][(k + 2) % 3] == q[2] ? 2 : 3] -= k0 + k1;
      const int top = m.faces[f][(k + 2) % 3] == q[2] ? 2 : 3;
      if (side == 0) {
        laid[h][0] = a, laid[h][1] = b, laid[h][std::size_t(top)] = o;
        way[h] = b - a;
        const double l = std::hypot(way[h][0], way[h][1]);
        way[h] = {way[h][0] / l, way[h][1] / l};
      } else {  // here the edge goes from b to a
        const V2 e = a - b, r = o - b, to = laid[h][1] - laid[h][0];
        const double cosine = dot(e, to), sine = cross2(e, to), l = std::hypot(cosine, sine);
        laid[h][std::size_t(top)] = {laid[h][0][0] + (cosine * r[0] - sine * r[1]) / l, laid[h][0][1] + (sine * r[0] + cosine * r[1]) / l};
      }
    }
  }
  // How much a hinge shows of a bend hangs on the mesh, so it is asked: a sheet bent evenly along the warp, then along the weft.
  double k[2][2] = {{0, 0}, {0, 0}}, whole = 0;
  for (std::size_t h = 0; h < count; ++h) {
    const auto& at = laid[h];
    V2 e = at[1] - at[0];
    const double l = std::hypot(e[0], e[1]);
    const double share[2] = {e[1] / l * (e[1] / l), e[0] / l * (e[0] / l)};
    for (int axis = 0; axis < 2; ++axis) {
      double bend = 0;
      for (int i = 0; i < 4; ++i) bend += c[h][i] * at[std::size_t(i)][std::size_t(axis)] * at[std::size_t(i)][std::size_t(axis)] / 2;
      for (int i = 0; i < 2; ++i) k[axis][i] += bend * bend / area[h] * share[i];
    }
  }
  for (std::size_t f = 0; f < m.faces.size(); ++f) whole += area_of(m, f);
  const double det = k[0][0] * k[1][1] - k[0][1] * k[1][0], least = .15 * std::min(warp, weft);
  double d0 = (warp * whole * k[1][1] - weft * whole * k[0][1]) / det, d1 = (weft * whole * k[0][0] - warp * whole * k[1][0]) / det;
  if (!(std::abs(det) > 1e-9 * (k[0][0] + k[0][1]) * (k[1][0] + k[1][1]))) {
    // Hinges of one direction alone, as two triangles have, don't tell the two apart: they stay to each other as the fabric's do.
    const double a = k[0][0] * warp + k[0][1] * weft, c = k[1][0] * warp + k[1][1] * weft, s = a * a + c * c > 0 ? whole * (warp * a + weft * c) / (a * a + c * c) : 0;
    d0 = s * warp, d1 = s * weft;
  }
  d0 = std::max(d0, least), d1 = std::max(d1, least);
  for (std::size_t h = 0; h < count; ++h) {
    double r = std::sqrt((d0 * way[h][1] * way[h][1] + d1 * way[h][0] * way[h][0]) / area[h]);
    if (!m.layers.empty()) {
      const Hinge& q = edges.hinges[h];
      r *= std::sqrt((double(m.layers[sides.of(q[0], q[1]) / 3][1]) + double(m.layers[sides.of(q[1], q[0]) / 3][1])) / 2);
    }
    for (double& w : c[h]) w *= r;
  }
  return c;
}

Wobble fastest_of(const ClothMesh& m, const Edges& edges, const std::vector<std::array<double, 4>>& folds, const std::vector<double>& mass, const std::array<double, 3>& stretch) {
  std::vector<double> light(mass.size());
  for (std::size_t v = 0; v < mass.size(); ++v) light[v] = 1 / std::sqrt(mass[v]);
  struct Slopes {
    double u[3], v[3];  // of each corner's share along the warp and the weft, times the root of the face's area
  };
  std::vector<Slopes> slopes(m.faces.size());
  for (std::size_t f = 0; f < m.faces.size(); ++f) {
    const V2 a = m.pattern[3 * f + 1] - m.pattern[3 * f], b = m.pattern[3 * f + 2] - m.pattern[3 * f];
    const double det = cross2(a, b), r = std::sqrt(std::abs(det) / 2 * (m.layers.empty() ? 1. : double(m.layers[f][0])));  // layers pull as they weigh
    Slopes& s = slopes[f];
    s.u[1] = b[1] / det * r, s.u[2] = -a[1] / det * r, s.v[1] = -b[0] / det * r, s.v[2] = a[0] / det * r;
    s.u[0] = -s.u[1] - s.u[2], s.v[0] = -s.v[1] - s.v[2];
  }
  std::uint64_t seed = 1;
  const auto any = [&] {  // splitmix64, from -1 to 1
    std::uint64_t z = seed += 0x9E3779B97F4A7C15ull;
    z = (z ^ z >> 30) * 0xBF58476D1CE4E5B9ull, z = (z ^ z >> 27) * 0x94D049BB133111EBull;
    return double((z ^ z >> 31) >> 11) * 0x1p-52 - 1;
  };
  const auto greatest = [&](std::size_t width, const auto& apply) {  // of a map that never turns anything back: by doing it again and again
    std::vector<double> x(width), y(width);
    for (double& a : x) a = any();
    double l = 0;
    for (int i = 0; i < 60; ++i) {
      std::fill(y.begin(), y.end(), 0.);
      apply(x, y);
      l = std::sqrt(std::inner_product(y.begin(), y.end(), y.begin(), 0.));
      for (std::size_t v = 0; v < width; ++v) x[v] = y[v] / l;
    }
    return std::sqrt(l);
  };
  const auto along = [&](const std::vector<double>& x, std::vector<double>& y) {
    for (std::size_t f = 0; f < m.faces.size(); ++f) {
      const auto& q = m.faces[f];
      const Slopes& s = slopes[f];
      double e = 0, g = 0, h = 0;
      for (int k = 0; k < 3; ++k) {
        const double a = x[2 * q[k]] * light[q[k]], b = x[2 * q[k] + 1] * light[q[k]];
        e += s.u[k] * a, g += s.v[k] * b, h += s.v[k] * a + s.u[k] * b;
      }
      e *= stretch[0], g *= stretch[1], h *= stretch[2];
      for (int k = 0; k < 3; ++k) y[2 * q[k]] += (s.u[k] * e + s.v[k] * h) * light[q[k]], y[2 * q[k] + 1] += (s.v[k] * g + s.u[k] * h) * light[q[k]];
    }
  };
  const auto across = [&](const std::vector<double>& x, std::vector<double>& y) {
    for (std::size_t h = 0; h < edges.hinges.size(); ++h) {
      const Hinge& q = edges.hinges[h];
      double e = 0;
      for (int k = 0; k < 4; ++k) e += folds[h][k] * x[q[k]] * light[q[k]];
      for (int k = 0; k < 4; ++k) y[q[k]] += folds[h][k] * e * light[q[k]];
    }
  };
  return {greatest(2 * mass.size(), along), edges.hinges.empty() ? 0 : greatest(mass.size(), across)};
}

}  // namespace palladion::sim::cloth
