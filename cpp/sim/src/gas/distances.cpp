#include "distances.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <stdexcept>
#include <thread>

namespace palladion::sim::gas {
namespace {

using V = std::array<double, 3>;
constexpr std::size_t kMostFine = 6000;  // pieces, 729 numbers each

V sub(const V& a, const V& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V add(const V& a, const V& b, double k = 1) { return {a[0] + k * b[0], a[1] + k * b[1], a[2] + k * b[2]}; }
double dot(const V& a, const V& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V cross(const V& a, const V& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
V unit(const V& a) {
  const double n = std::sqrt(dot(a, a));
  return n > 0 ? V{a[0] / n, a[1] / n, a[2] / n} : a;
}

// Which part of the triangle is nearest: 0 its inside, 1 to 3 the edge after that corner, 4 to 6 the corner.
struct Near {
  V at;
  int part;
};
Near nearest(const V& p, const V& a, const V& b, const V& c) {
  const V ab = sub(b, a), ac = sub(c, a), ap = sub(p, a), bp = sub(p, b), cp = sub(p, c);
  const double d1 = dot(ab, ap), d2 = dot(ac, ap), d3 = dot(ab, bp), d4 = dot(ac, bp), d5 = dot(ab, cp), d6 = dot(ac, cp);
  if (d1 <= 0 && d2 <= 0) return {a, 4};
  if (d3 >= 0 && d4 <= d3) return {b, 5};
  if (d6 >= 0 && d5 <= d6) return {c, 6};
  const double vc = d1 * d4 - d3 * d2, vb = d5 * d2 - d1 * d6, va = d3 * d6 - d5 * d4;
  if (vc <= 0 && d1 >= 0 && d3 <= 0) return {add(a, ab, d1 / (d1 - d3)), 1};
  if (vb <= 0 && d2 >= 0 && d6 <= 0) return {add(a, ac, d2 / (d2 - d6)), 3};
  if (va <= 0 && d4 >= d3 && d5 >= d6) return {add(b, sub(c, b), (d4 - d3) / ((d4 - d3) + (d5 - d6))), 2};
  const double k = 1 / (va + vb + vc);
  return {add(add(a, ab, vb * k), ac, vc * k), 0};
}

struct Skin {
  std::vector<V> points;
  std::span<const std::array<std::uint32_t, 3>> faces;
  std::vector<std::array<V, 7>> out;  // of each face, outward at each part
  std::vector<std::uint8_t> thin;     // of each face, the parts where one meets that is so thin that no numbers tell which way it looks
  bool open, hollow = false;          // hollow: it looks inward
  struct Node {
    V low, high;
    std::uint32_t first, count, right;  // count 0: its children are the next one and `right`
  };
  std::vector<Node> nodes;
  std::vector<std::uint32_t> order;

  Skin(std::span<const std::array<float, 3>> p, std::span<const std::array<std::uint32_t, 3>> f, bool is_open) : faces(f), out(f.size()), thin(f.size(), 0), open(is_open), order(f.size()) {
    for (const auto& q : p) points.push_back({q[0], q[1], q[2]});
    std::vector<V> corner(points.size(), V{});
    std::map<std::pair<std::uint32_t, std::uint32_t>, V> edge;
    std::vector<char> thin_corner(points.size(), 0), thin_face(f.size(), 0);
    std::map<std::pair<std::uint32_t, std::uint32_t>, char> thin_edge;
    double far_off = 0, volume = 0;
    for (const auto& q : f)
      for (const std::uint32_t v : q)
        for (const double x : points[v]) far_off = std::max(far_off, std::abs(x));
    for (std::size_t i = 0; i < f.size(); ++i) {
      const V &a = points[f[i][0]], &b = points[f[i][1]], &c = points[f[i][2]], n = cross(sub(b, a), sub(c, a));
      const double longest = std::sqrt(std::max({dot(sub(b, a), sub(b, a)), dot(sub(c, b), sub(c, b)), dot(sub(a, c), sub(a, c))}));
      volume += dot(sub(a, points[f[0][0]]), n);
      if (std::sqrt(dot(n, n)) > longest * std::max(1e-5 * far_off, 1e-4 * longest)) continue;
      thin_face[i] = 1;
      for (std::size_t k = 0; k < 3; ++k) thin_corner[f[i][k]] = 1, thin_edge[std::minmax(f[i][k], f[i][(k + 1) % 3])] = 1;
    }
    hollow = volume < 0;
    for (std::size_t i = 0; i < f.size(); ++i) {
      thin[i] = std::uint8_t(thin_face[i]);
      for (std::size_t k = 0; k < 3; ++k) thin[i] |= std::uint8_t((thin_edge.contains(std::minmax(f[i][k], f[i][(k + 1) % 3])) ? 2 << k : 0) | (thin_corner[f[i][k]] ? 16 << k : 0));
    }
    for (std::size_t i = 0; i < f.size(); ++i) {
      const V n = unit(cross(sub(points[f[i][1]], points[f[i][0]]), sub(points[f[i][2]], points[f[i][0]])));
      out[i][0] = n, order[i] = std::uint32_t(i);
      for (std::size_t k = 0; k < 3; ++k) {
        const std::uint32_t a = f[i][k], b = f[i][(k + 1) % 3], c = f[i][(k + 2) % 3];
        const double angle = std::acos(std::clamp(dot(unit(sub(points[b], points[a])), unit(sub(points[c], points[a]))), -1., 1.));
        corner[a] = add(corner[a], n, angle);
        V& e = edge[std::minmax(a, b)];
        e = add(e, n);
      }
    }
    for (std::size_t i = 0; i < f.size(); ++i)
      for (std::size_t k = 0; k < 3; ++k) out[i][1 + k] = edge[std::minmax(f[i][k], f[i][(k + 1) % 3])], out[i][4 + k] = corner[f[i][k]];
    split(0, std::uint32_t(f.size()));
  }
  void split(std::uint32_t first, std::uint32_t count) {
    const std::size_t me = nodes.size();
    Node n{{1e300, 1e300, 1e300}, {-1e300, -1e300, -1e300}, first, count, 0};
    for (std::uint32_t i = first; i < first + count; ++i)
      for (const std::uint32_t v : faces[order[i]])
        for (std::size_t a = 0; a < 3; ++a) n.low[a] = std::min(n.low[a], points[v][a]), n.high[a] = std::max(n.high[a], points[v][a]);
    nodes.push_back(n);
    if (count <= 4) return;
    const V wide = sub(n.high, n.low);
    const std::size_t a = std::size_t(std::ranges::max_element(wide) - wide.begin());
    const auto middle = [&](std::uint32_t f) { return points[faces[f][0]][a] + points[faces[f][1]][a] + points[faces[f][2]][a]; };
    const std::uint32_t half = count / 2;
    std::nth_element(order.begin() + first, order.begin() + first + half, order.begin() + first + count, [&](std::uint32_t p, std::uint32_t q) { return std::pair(middle(p), p) < std::pair(middle(q), q); });
    nodes[me].count = 0;
    split(first, half);
    nodes[me].right = std::uint32_t(nodes.size());
    split(first + half, count - half);
  }
  /// Whether a place is in what the skin goes round, by how much of all that is seen from there it covers.
  bool within(const V& p) const {
    double sum = 0;
    for (const auto& f : faces) {
      const V a = sub(points[f[0]], p), b = sub(points[f[1]], p), c = sub(points[f[2]], p);
      const double la = std::sqrt(dot(a, a)), lb = std::sqrt(dot(b, b)), lc = std::sqrt(dot(c, c));
      sum += std::atan2(dot(a, cross(b, c)), la * lb * lc + dot(a, b) * lc + dot(b, c) * la + dot(c, a) * lb);
    }
    return sum / (2 * 3.14159265358979323846) + (hollow ? 1 : 0) > .5;
  }
  double far(const V& p) const {
    double best = std::numeric_limits<double>::infinity(), sign = 1;
    bool unsure = false;
    const auto box = [&](const Node& n) {
      double d = 0;
      for (std::size_t a = 0; a < 3; ++a) {
        const double x = std::max({n.low[a] - p[a], 0., p[a] - n.high[a]});
        d += x * x;
      }
      return d;
    };
    std::array<std::uint32_t, 64> todo;
    std::size_t n = 1;
    todo[0] = 0;
    while (n > 0) {
      const std::uint32_t i = todo[--n];
      const Node& q = nodes[i];
      if (box(q) >= best) continue;
      if (q.count == 0) {
        const bool left = box(nodes[i + 1]) < box(nodes[q.right]);
        todo[n++] = left ? q.right : i + 1, todo[n++] = left ? i + 1 : q.right;
        continue;
      }
      for (std::uint32_t k = q.first; k < q.first + q.count; ++k) {
        const auto& f = faces[order[k]];
        const Near w = nearest(p, points[f[0]], points[f[1]], points[f[2]]);
        const V d = sub(p, w.at);
        if (const double dd = dot(d, d); dd < best) best = dd, unsure = thin[order[k]] >> w.part & 1, sign = dot(d, out[order[k]][std::size_t(w.part)]) < 0 ? -1 : 1;
      }
    }
    if (unsure && !open) sign = within(p) ? -1 : 1;
    return std::sqrt(best) * (open ? 1 : sign);
  }
};

void all_of(std::size_t n, const std::function<void(std::size_t)>& f) {
  std::atomic<std::size_t> next = 0;
  const auto work = [&] {
    for (std::size_t i; (i = next++) < n;) f(i);
  };
  std::vector<std::thread> more;
  for (unsigned k = 1; k < std::min(std::thread::hardware_concurrency(), 8u); ++k) more.emplace_back(work);
  work();
  for (std::thread& t : more) t.join();
}

}  // namespace

struct SkinFar::Skin_ : Skin {
  using Skin::Skin;
};
SkinFar::SkinFar(std::span<const std::array<float, 3>> points, std::span<const std::array<std::uint32_t, 3>> faces, bool open) : skin_(std::make_unique<Skin_>(points, faces, open)) {}
SkinFar::~SkinFar() = default;
double SkinFar::operator()(const std::array<double, 3>& place) const { return skin_->far(place); }

Distances distances_of(const std::function<double(const V&)>& far, const V& low, const V& high, float cell) {
  const double longest = std::max({high[0] - low[0], high[1] - low[1], high[2] - low[2]});
  if (!(longest > 0) || !std::isfinite(longest)) throw std::runtime_error("what the smoke comes out of or goes round has no extent");
  if (!(cell > 0)) cell = float(longest / 64);
  cell = std::max(cell, float(longest / 512));
  for (;; cell *= 1.5f) {
    Distances out;
    out.cell = cell;
    for (std::size_t a = 0; a < 3; ++a) {
      const double wide = high[a] - low[a] + 4 * cell;
      out.across[a] = std::uint32_t(std::ceil(wide / (8 * cell)));
      out.low[a] = float((low[a] + high[a]) / 2 - 4 * cell * out.across[a]);
    }
    const auto &n = out.across;
    const auto place = [&](double x, double y, double z) { return V{out.low[0] + x * cell, out.low[1] + y * cell, out.low[2] + z * cell}; };
    out.table.resize(std::size_t(n[0]) * n[1] * n[2]);
    std::vector<char> near(out.table.size());
    all_of(out.table.size(), [&](std::size_t i) {
      const std::size_t x = i % n[0], y = i / n[0] % n[1], z = i / n[0] / n[1];
      near[i] = std::abs(far(place(8. * double(x) + 4, 8. * double(y) + 4, 8. * double(z) + 4))) < (4 * 1.7321 + 2) * cell;
    });
    std::vector<std::size_t> which;
    for (std::size_t i = 0; i < near.size(); ++i) {
      out.table[i] = near[i] ? std::uint32_t(which.size()) : ~0u;
      if (near[i]) which.push_back(i);
    }
    if (which.size() > kMostFine) continue;
    const std::array<std::size_t, 3> c{n[0] + 1u, n[1] + 1u, n[2] + 1u};
    out.coarse.resize(c[0] * c[1] * c[2]), out.fine.resize(729 * which.size());
    all_of(out.coarse.size(), [&](std::size_t i) { out.coarse[i] = float(far(place(8. * double(i % c[0]), 8. * double(i / c[0] % c[1]), 8. * double(i / c[0] / c[1])))); });
    all_of(which.size(), [&](std::size_t k) {
      const std::size_t i = which[k], x = 8 * (i % n[0]), y = 8 * (i / n[0] % n[1]), z = 8 * (i / n[0] / n[1]);
      for (std::size_t j = 0; j < 729; ++j) out.fine[729 * k + j] = float(far(place(double(x + j % 9), double(y + j / 9 % 9), double(z + j / 81))));
    });
    return out;
  }
}

Distances distances_of(std::span<const std::array<float, 3>> points, std::span<const std::array<std::uint32_t, 3>> faces, bool open, float cell) {
  if (points.empty() || faces.empty()) throw std::runtime_error("what the smoke comes out of or goes round has no faces");
  for (const auto& f : faces)
    for (const std::uint32_t v : f)
      if (v >= points.size()) throw std::runtime_error("a face of what the smoke comes out of or goes round names a point that there is not");
  const Skin skin(points, faces, open);
  return distances_of([&](const V& p) { return skin.far(p); }, skin.nodes[0].low, skin.nodes[0].high, cell);
}

}  // namespace palladion::sim::gas
