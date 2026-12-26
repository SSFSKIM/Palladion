#include "tiles.h"

#include <algorithm>
#include <cmath>
#include <numeric>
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
    if (b - a + rim.size() > kMostPoints || tf[t].size() > kMostFaces || th[t].size() > kMostHinges)
      throw std::runtime_error("a tile of the cloth has " + std::to_string(b - a + rim.size()) + " points, " + std::to_string(tf[t].size()) + " faces and " + std::to_string(th[t].size()) +
                               " hinges: its points don't lie together in the order they are given, or one has very many faces");
    for (std::uint32_t v = a; v < b; ++v) local[v] = v - a;
    for (std::uint32_t i = 0; i < rim.size(); ++i) local[rim[i]] = b - a + i;
    out.tiles.push_back({a, b - a, std::uint32_t(out.rim.size()), std::uint32_t(rim.size()), std::uint32_t(out.tri.size()), std::uint32_t(tf[t].size()), std::uint32_t(out.hin.size()),
                         std::uint32_t(th[t].size()), std::uint32_t(out.off.size()), std::uint32_t(out.gat.size()), std::uint32_t(out.otri.size()), std::uint32_t(of[t].size()),
                         std::uint32_t(out.oedge.size()), std::uint32_t(oe[t].size()), 0, 0});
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
  for (std::size_t h = 0; h < count; ++h) {
    const Hinge& q = edges.hinges[h];
    for (int side = 0; side < 2; ++side) {
      const std::size_t i = side == 0 ? sides.of(q[0], q[1]) : sides.of(q[1], q[0]), f = i / 3, k = i % 3;
      const V2 a = m.pattern[3 * f + k], b = m.pattern[3 * f + (k + 1) % 3], o = m.pattern[3 * f + (k + 2) % 3];
      const auto cot = [](const V2& at, const V2& p, const V2& r) { return dot(p - at, r - at) / std::abs(cross2(p - at, r - at)); };
      const double ca = cot(a, b, o), cb = cot(b, a, o), k0 = side == 0 ? ca : cb, k1 = side == 0 ? cb : ca;  // at the hinge's first point and at its second
      area[h] += std::abs(cross2(b - a, o - a)) / 2;
      c[h][0] += k1, c[h][1] += k0, c[h][m.faces[f][(k + 2) % 3] == q[2] ? 2 : 3] -= k0 + k1;
      if (side == 0) {
        way[h] = b - a;
        const double l = std::hypot(way[h][0], way[h][1]);
        way[h] = {way[h][0] / l, way[h][1] / l};
      }
    }
  }
  // How much a hinge shows of a bend hangs on the mesh, so it is asked: a sheet bent evenly along the warp, then along the weft.
  std::vector<V2> at(m.points);
  for (std::size_t f = 0; f < m.faces.size(); ++f)
    for (std::size_t k = 0; k < 3; ++k) at[m.faces[f][k]] = m.pattern[3 * f + k];
  double k[2][2] = {{0, 0}, {0, 0}}, whole = 0;
  std::size_t flat = 0;
  for (std::size_t h = 0; h < count; ++h) {
    const Hinge& q = edges.hinges[h];
    double wide = 0;
    for (const std::uint32_t i : q)
      for (const std::uint32_t j : q) wide = std::max({wide, std::abs(at[i][0] - at[j][0]), std::abs(at[i][1] - at[j][1])});
    if (!(wide < 6 * std::sqrt(area[h]))) continue;  // across a seam
    ++flat;
    V2 e = at[q[1]] - at[q[0]];
    const double l = std::hypot(e[0], e[1]);
    const double share[2] = {e[1] / l * (e[1] / l), e[0] / l * (e[0] / l)};
    for (int axis = 0; axis < 2; ++axis) {
      double bend = 0;
      for (int i = 0; i < 4; ++i) bend += c[h][i] * at[q[i]][axis] * at[q[i]][axis] / 2;
      for (int i = 0; i < 2; ++i) k[axis][i] += bend * bend / area[h] * share[i];
    }
  }
  for (std::size_t f = 0; f < m.faces.size(); ++f) whole += area_of(m, f);
  whole *= double(flat) / double(std::max<std::size_t>(count, 1));
  const double det = k[0][0] * k[1][1] - k[0][1] * k[1][0], least = .15 * std::min(warp, weft);
  const double d0 = std::max((warp * whole * k[1][1] - weft * whole * k[0][1]) / det, least), d1 = std::max((weft * whole * k[0][0] - warp * whole * k[1][0]) / det, least);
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
    const double det = cross2(a, b), r = std::sqrt(std::abs(det) / 2);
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
