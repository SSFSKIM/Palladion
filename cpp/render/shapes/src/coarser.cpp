#include "palladion/render/shapes/coarser.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numeric>

namespace palladion::render::shapes {
namespace {

using U = std::uint32_t;
constexpr U none = UINT32_MAX;
using Tri = std::array<U, 3>;

struct V {
  double x, y, z;
  V operator+(V b) const { return {x + b.x, y + b.y, z + b.z}; }
  V operator-(V b) const { return {x - b.x, y - b.y, z - b.z}; }
  V operator*(double s) const { return {x * s, y * s, z * s}; }
  bool operator==(const V&) const = default;
};

V read(std::span<const double> a, U i) { return {a[3ull * i], a[3ull * i + 1], a[3ull * i + 2]}; }
double dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double sq(V v) { return dot(v, v); }
double length(V v) { return std::sqrt(sq(v)); }
V unit(V v) { return sq(v) > 0 ? v * (1 / length(v)) : V{}; }
U next(U c) { return c % 3 == 2 ? c - 2 : c + 1; }
U prev(U c) { return c % 3 == 0 ? c + 2 : c - 1; }

bool valid(const MeshView& m) {
  const auto n = m.positions.size() / 3;
  const auto fits = [n](auto a, U width) { return a.empty() || a.size() == width * n; };
  return m.indices.size() >= 54 && m.indices.size() < none / 2 && m.indices.size() % 3 == 0 &&
         n < none / 3 && m.positions.size() == n * 3 && fits(m.normals, 3) && fits(m.uvs, 2) && fits(m.uvs2, 2) &&
         fits(m.values, 1) && fits(m.tangents, 4) && (m.colors.empty() || ((m.color_width == 3 || m.color_width == 4) && fits(m.colors, m.color_width))) &&
         std::ranges::all_of(m.indices, [n](U i) { return i < n; }) &&
         std::ranges::all_of(m.positions, [](double x) { return std::abs(x) < 1e30 && (x == 0 || std::abs(x) > 1e-30); });
}

// Weld repeated vertices, not the sides of a seam. Only a pair can shorten together; fix junctions.
std::vector<U> weld(const MeshView& m, std::vector<bool>& fixed, std::vector<U>& mate) {
  const auto same = [&](U a, U b) {
    const auto equal = [a, b](auto x, U n) {
      if (x.empty()) return true;
      for (U j = 0; j < n; ++j)
        if (x[std::size_t(a) * n + j] != x[std::size_t(b) * n + j]) return false;
      return true;
    };
    return equal(m.normals, 3) && equal(m.uvs, 2) && equal(m.uvs2, 2) && equal(m.values, 1) && equal(m.colors, m.color_width) && equal(m.tangents, 4);
  };
  const auto hash = [](std::uint64_t x) { return (x ^ (x >> 29)) * 0x9e3779b97f4a7c15ull; };
  std::vector<U> table(std::bit_ceil(2 * fixed.size()), none), vertex(fixed.size());
  for (U i = 0; i < vertex.size(); ++i) {
    const V p = read(m.positions, i);
    const auto bits = [](double v) { return std::bit_cast<std::uint64_t>(v + 0.); };
    const auto key = hash(hash(hash(bits(p.x)) ^ bits(p.y)) ^ bits(p.z));
    const auto mask = table.size() - 1;
    U first = none, probes = 0;
    for (auto h = (key ^ (key >> 32)) & mask;; h = (h + 1) & mask) {
      if (++probes > 256) return {};  // many sheets through one point
      U& v = table[h];
      if (v == none) v = i;
      if (v != i && p != read(m.positions, v)) continue;
      if (v == i || same(i, v)) {
        if (v == i && first != none) {
          if (mate[first] == none) mate[first] = i, mate[i] = first;
          else fixed[i] = fixed[first] = fixed[mate[first]] = true;
        }
        vertex[i] = v;
        break;
      }
      if (first == none) first = v;
    }
  }
  return vertex;
}

// The sum of squared distances to the old planes orders contractions. It is never the reported error.
struct Quadric {
  double xx{}, yy{}, zz{}, xy{}, xz{}, yz{}, x{}, y{}, z{}, w{};
  void add(const Quadric& q) {
    xx += q.xx, yy += q.yy, zz += q.zz, xy += q.xy, xz += q.xz, yz += q.yz;
    x += q.x, y += q.y, z += q.z, w += q.w;
  }
  void plane(V p, V n) {
    const double d = -dot(p, n);
    add({n.x * n.x, n.y * n.y, n.z * n.z, n.x * n.y, n.x * n.z, n.y * n.z, n.x * d, n.y * d, n.z * d, d * d});
  }
  double at(V p) const {
    return p.x * (xx * p.x + 2 * (xy * p.y + xz * p.z + x)) +
           p.y * (yy * p.y + 2 * (yz * p.z + y)) + p.z * (zz * p.z + 2 * z) + w;
  }
};

struct Piece {
  double area = 0, now = 0;
  V lo{}, hi{};
  void include(V p) {
    lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
    hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
  }
};

// Corner numbers stay put through all contractions. A fan lists just the live corners at a vertex.
struct Net {
  std::vector<U> v;
  std::vector<std::vector<U>> fans;
  std::vector<V> normal;
  std::vector<U> opposite;
  explicit Net(U n) : fans(n) {}
  bool link() {
    opposite.assign(v.size(), none);
    for (U i = 0; i < fans.size(); ++i) {
      const auto& fan = fans[i];
      if (fan.size() > 512) return false;
      for (U c : fan) {
        const U b = v[next(c)];
        for (U d : fan) {
          if (d != c && v[next(d)] == b) return false;  // branched or inconsistent winding
          if (v[prev(d)] == b) opposite[prev(c)] = d / 3;
        }
      }
    }
    // Links can still be disconnected at a vertex shared by otherwise separate pieces.
    for (const auto& fan : fans) {
      if (fan.empty()) continue;
      U first = fan.front();
      for (U c : fan)
        if (opposite[next(c)] == none) first = c;
      U c = first, seen = 0;
      do {
        ++seen;
        const U face = opposite[prev(c)];
        if (face == none) break;
        const U a = v[c];
        c = 3 * face;
        if (v[c] != a) ++c;
        if (v[c] != a) ++c;
      } while (c != first && seen <= fan.size());
      if (seen != fan.size()) return false;
    }
    return true;
  }
};

struct Builder {
  const MeshView& m;
  std::vector<V> p;
  Net full, live;
  std::vector<Quadric> q;
  std::vector<bool> fixed, boundary;
  std::vector<V> line, outward;
  std::vector<U> parent, piece, active, mate;
  std::vector<Piece> pieces;
  U count = 0;

  Builder(const MeshView& mesh, U n)
      : m(mesh), p(n), full(n), live(n), q(n), fixed(n), boundary(n), line(n), outward(n), parent(n), piece(n), mate(n, none) {}

  bool start() {
    const auto vertex = weld(m, fixed, mate);
    if (vertex.empty()) return false;
    std::iota(parent.begin(), parent.end(), 0);
    for (U i = 0; i < p.size(); ++i) p[i] = read(m.positions, i);
    full.v.resize(m.indices.size(), none);
    full.normal.resize(m.indices.size() / 3);
    for (U c = 0; c < m.indices.size(); c += 3) {
      const U a = vertex[m.indices[c]], b = vertex[m.indices[c + 1]], d = vertex[m.indices[c + 2]];
      const V n = cross(p[b] - p[a], p[d] - p[a]);
      if (sq(n) == 0) continue;
      full.normal[c / 3] = unit(n);
      for (U j = c; j < c + 3; ++j) {
        const U i = full.v[j] = vertex[m.indices[j]];
        full.fans[i].push_back(j);
        outward[i] = outward[i] + n;
        q[i].plane(p[a] - p[m.indices.front()], full.normal[c / 3]);
      }
      ++count;
    }
    if (count < 18 || !full.link()) return false;

    // Mark connected pieces, and allow a border or a hard ridge to shorten only along a straight line.
    std::ranges::fill(piece, none);
    for (U i = 0; i < p.size(); ++i) {
      if (full.fans[i].empty()) continue;
      if (piece[i] == none) {
        const U id = U(pieces.size());
        pieces.push_back({0, 0, p[i], p[i]});
        piece[i] = id;
        const auto start = active.size();
        active.push_back(i);
        for (auto j = start; j < active.size(); ++j) {
          const U a = active[j];
          pieces[id].include(p[a]);
          for (U c : full.fans[a])
            for (U b : {full.v[next(c)], full.v[prev(c)]})
              if (piece[b] == none) piece[b] = id, active.push_back(b);
        }
      }
      outward[i] = unit(outward[i]);
      U borders = 0, open = 0;
      for (U c : full.fans[i]) {
        if (c % 3 == 0) pieces[piece[i]].area += length(cross(p[full.v[c + 1]] - p[i], p[full.v[c + 2]] - p[i]));
        for (U edge : {next(c), prev(c)}) {
          const U other = full.opposite[edge];
          if (other == none) ++open;
          if (other != none && (edge == next(c) || dot(full.normal[c / 3], full.normal[other]) > .6)) continue;
          V dir = unit(p[full.v[edge == next(c) ? prev(c) : next(c)]] - p[i]);
          if (++borders == 1) line[i] = dir;
          else if (borders != 2 || dot(line[i], dir) >= 0 || sq(cross(line[i], dir)) > 1e-20) fixed[i] = true;
        }
      }
      boundary[i] = open != 0;
      if (borders == 1 || (mate[i] != none && open != 2)) fixed[i] = true;
    }
    for (auto& part : pieces) part.now = part.area;
    std::ranges::sort(active);
    live = full;
    return true;
  }

  double cost(U a, U b) const {
    const V e = p[b] - p[a];
    if (sq(line[a]) && sq(cross(line[a], e)) > 1e-20 * sq(e)) return INFINITY;
    double penalty = 1e-4;  // break ties on flat patches in favour of short edges
    if (!m.normals.empty()) penalty += .02 * sq(read(m.normals, a) - read(m.normals, b));
    if (!m.tangents.empty())
      for (U j = 0; j < 4; ++j) {
        const double d = m.tangents[4 * std::size_t(a) + j] - m.tangents[4 * std::size_t(b) + j];
        penalty += .02 * d * d;
      }
    if (!m.values.empty()) {
      const double d = m.values[a] - m.values[b];
      penalty += d * d;
    }
    if (!m.colors.empty())
      for (U j = 0; j < m.color_width; ++j) {
        const double d = m.colors[std::size_t(a) * m.color_width + j] - m.colors[std::size_t(b) * m.color_width + j];
        penalty += d * d;
      }
    return std::max(0., q[a].at(p[b] - p[m.indices.front()])) + penalty * sq(e);
  }

  bool collapse(U a, U b, bool probe = false) {
    auto& from = live.fans[a];
    auto& to = live.fans[b];
    auto& v = live.v;
    if (from.size() + to.size() > 512) return false;
    Tri across{none, none, none};
    U removed = 0;
    double change = 0;
    for (U c : from) {
      const U j = v[next(c)], k = v[prev(c)];
      const V was = cross(p[j] - p[a], p[k] - p[a]);
      change -= length(was);
      if (j == b || k == b) {
        if (removed == 2 || live.fans[j == b ? k : j].size() <= 1) return false;
        across[removed++] = j == b ? k : j;
      } else {
        const V now = cross(p[j] - p[b], p[k] - p[b]);
        if (dot(now, was) <= 0 || dot(now, full.normal[c / 3]) <= 0) return false;
        const double area = length(now);
        if (std::min({dot(now, outward[b]), dot(now, outward[j]), dot(now, outward[k])}) < .15 * area) return false;
        change += area;
      }
    }
    if (!removed || (boundary[a] && removed != 1) || from.size() + to.size() <= 2 * removed) return false;
    // The links must meet in precisely the opposite vertices. Otherwise the edge would pinch
    // the surface together. A tetrahedron would leave a doubled triangle.
    if (removed == 2 && (across[0] == across[1] || (from.size() == 3 && to.size() == 3))) return false;
    for (U c : from)
      for (U j : {v[next(c)], v[prev(c)]}) {
        if (j == b || j == across[0] || j == across[1]) continue;
        for (U d : to)
          if (v[next(d)] == j || v[prev(d)] == j) return false;
      }
    Piece& part = pieces[piece[a]];
    if (part.now + change < part.area * .25) return false;
    if (probe) return true;
    part.now += change;
    for (U c : from) {
      if (v[next(c)] == b || v[prev(c)] == b) {
        for (U d : {next(c), prev(c)}) std::erase(live.fans[v[d]], d);
        v[c] = v[next(c)] = v[prev(c)] = none;
      } else {
        v[c] = b;
        to.push_back(c);
      }
    }
    from.clear();
    q[b].add(q[a]);
    parent[a] = b;
    count -= removed;
    return true;
  }

  void reduce(U goal) {
    struct Candidate { U a, b; double cost; };
    std::vector<Candidate> order;
    std::vector<U> taken(p.size());
    // Disjoint pairs per round: no stale scores and no long chains of contractions into a single vertex.
    bool alternatives = false;
    for (U round = 1; round <= 32 && count > goal; ++round) {
      order.clear();
      for (U a : active) {
        if (fixed[a] || a > mate[a]) continue;
        Candidate best{a, none, INFINITY};
        const auto consider = [&](U b) {
          const double score = cost(a, b);
          if (alternatives && std::isfinite(score)) order.push_back({a, b, score});
          else if (score < best.cost || (score == best.cost && b < best.b)) best = {a, b, score};
        };
        for (U c : live.fans[a]) {
          consider(live.v[next(c)]);
          if (boundary[a]) consider(live.v[prev(c)]);  // no opposite face on the rim
        }
        if (std::isfinite(best.cost)) order.push_back(best);
      }
      std::ranges::sort(order, [](const Candidate& a, const Candidate& b) {
        if (a.cost != b.cost) return a.cost < b.cost;
        return a.a != b.a ? a.a < b.a : a.b < b.b;
      });
      const U before = count;
      // Reprice the neighbours before taking expensive outliers.
      const double limit = order.empty() ? 0 : 3 * order[order.size() / 2].cost;
      for (auto [a, b, score] : order) {
        if (score > limit && count < before) break;
        if (taken[a] == round || taken[b] == round) continue;
        const U other = mate[a];
        if (other != none) {
          // Distinct charts: validate both before changing either. On a seam that runs back
          // into the same chart (e.g. the wrap on a cylinder), leave the two chains as is.
          if (fixed[other] || taken[other] == round || piece[other] == piece[a]) continue;
          U end = none;
          for (U c : live.fans[other])
            for (U d : {live.v[next(c)], live.v[prev(c)]})
              if (p[d] == p[b]) end = d;
          if (end == none || taken[end] == round || !collapse(a, b, true) || !collapse(other, end)) continue;
          taken[other] = taken[end] = round;
        }
        if (collapse(a, b)) taken[a] = taken[b] = round;
        if (count <= goal) break;
      }
      std::erase_if(active, [&](U i) { return live.fans[i].empty(); });
      if (before == count && alternatives) break;
      alternatives = before == count;
    }
    for (U& i : parent)
      while (i != parent[i]) i = parent[i];
  }

  // The vertex buffer holds an original normal per corner on flat meshes. Pick independently
  // at each new corner, staying on this side of every attribute seam.
  U corner(U vertex, V n) const {
    U best = none;
    double high = -INFINITY;
    for (U c : full.fans[vertex]) {
      const double d = dot(full.normal[c / 3], n);
      if (d > high) best = c, high = d;
    }
    return best;
  }

  struct Face {
    V a, ab, ac, u, v;
    double width2;
    Tri vertices;
    std::array<V, 3> normals;

    V at(V w) const { return a + ab * w.y + ac * w.z; }
    V normal(V w) const { return normals[0] * w.x + normals[1] * w.y + normals[2] * w.z; }
    V weights(V point) const {
      const double y = dot(point - a, u), z = dot(point - a, v);
      return {1 - y - z, y, z};
    }
    double field(auto data, U stride, U offset, V w) const {
      const auto get = [&](U i) { return data[std::size_t(vertices[i]) * stride + offset]; };
      return get(0) * w.x + get(1) * w.y + get(2) * w.z;
    }
    // How far along the triangle the texture has moved. In a rank-one chart use the
    // non-constant direction; a constant chart has no scale so charge a patch per UV unit.
    double shift(std::span<const double> uv, double du, double dv) const {
      const auto get = [&](U i, U j) { return uv[2 * vertices[i] + j] - uv[2 * vertices[0] + j]; };
      const double x = get(1, 0), y = get(1, 1), z = get(2, 0), w = get(2, 1);
      const double det = x * w - y * z, scale = x * x + y * y + z * z + w * w;
      if (std::abs(det) > 1e-12 * scale)
        return sq((ab * (w * du - z * dv) + ac * (x * dv - y * du)) * (1 / det));
      return width2 * (du * du + dv * dv) / (scale > 0 ? scale : 1);
    }
  };

  // Compact for the small side of the comparison. The other side's face numbers are the
  // original triangle numbers, even when some of them are degenerate.
  struct Surface {
    std::vector<Face> faces;
    std::vector<U> id;
    std::vector<Tri> across;
    std::vector<bool> first;
  };

  Surface surface(const Net& net, std::vector<U>* out) const {
    Surface s;
    s.id.resize(net.v.size() / 3, none);
    s.faces.reserve(out ? count : net.v.size() / 3);
    for (U c = 0; c < net.v.size(); c += 3) {
      if (net.v[c] == none) continue;
      s.id[c / 3] = U(s.faces.size());
      for (U j = c; j < c + 3; ++j) s.first.push_back(net.fans[net.v[j]].front() == j);
      Face& f = s.faces.emplace_back();
      f.a = p[net.v[c]];
      f.ab = p[net.v[c + 1]] - f.a;
      f.ac = p[net.v[c + 2]] - f.a;
      const V n = cross(f.ab, f.ac);
      if (!(sq(n) > 0) || dot(n, full.normal[c / 3]) <= 0) return {};  // ill-conditioned at the original corner order
      f.u = cross(f.ac, n) * (1 / sq(n));
      f.v = cross(n, f.ab) * (1 / sq(n));
      f.width2 = length(n);  // width of an equal-area right isosceles patch, rather than a sliver's long edge
      for (U j = 0; j < 3; ++j) {
        const U vertex = f.vertices[j] = net.v[c + j];
        U index = vertex;
        if (m.normals.empty()) {
          index = out ? corner(vertex, n) : c + j;
          f.normals[j] = full.normal[index / 3];
        } else {
          f.normals[j] = read(m.normals, vertex);
        }
        if (out) out->push_back(index);
      }
    }
    s.across.reserve(s.faces.size());
    for (U c = 0; c < net.v.size(); c += 3) {
      if (net.v[c] == none) continue;
      Tri t;
      for (U j = 0; j < 3; ++j) {
        U d = net.opposite[c + j];
        t[j] = d == none ? none : s.id[d];
      }
      s.across.push_back(t);
    }
    return s;
  }

  double shade(const Face& a, V x, const Face& b, V y) const {
    const double width2 = std::max(a.width2, b.width2);
    const V na = unit(a.normal(x)), nb = unit(b.normal(y));
    // Half the angle is asin(h) for half-chord h. Its positive series beyond h
    // fits below (pi/2 - 1) h^3; avoid a platform-dependent inverse trig function.
    const double h2 = sq(na - nb) * .25, arc = 1 + .571 * h2;
    double worst = width2 * h2 * arc * arc;
    for (auto uv : {m.uvs, m.uvs2}) {
      if (uv.empty()) continue;
      const double du = a.field(uv, 2, 0, x) - b.field(uv, 2, 0, y);
      const double dv = a.field(uv, 2, 1, x) - b.field(uv, 2, 1, y);
      worst = std::max({worst, a.shift(uv, du, dv), b.shift(uv, du, dv)});
    }
    const auto compare = [&](auto data, U n) {
      if (data.empty()) return;
      for (U j = 0; j < n; ++j) {
        const double d = a.field(data, n, j, x) - b.field(data, n, j, y);
        worst = std::max(worst, width2 * d * d);
      }
    };
    compare(m.values, 1);
    compare(m.colors, m.color_width);
    compare(m.tangents, 4);
    return worst;
  }

  // A point on the other surface suffices: it need not be the nearest. Walk from the triangle's
  // surviving corner across the most negative barycentric coordinate. At a fold, on a border
  // or after a bounded number of steps, clamp to this triangle; this can only overstate distance.
  double measure(const Surface& from, const Surface& to, const Net& target, bool forward) const {
    double worst = 0;
    for (U i = 0; i < from.faces.size(); ++i) {
      const Face& a = from.faces[i];
      const U start = forward ? parent[a.vertices[0]] : a.vertices[0];
      U j = to.id[target.fans[start].front() / 3];
      const auto sample = [&](V x) {
        const V point = a.at(x);
        V y;
        U last = none;
        for (U step = 0;; ++step) {
          y = to.faces[j].weights(point);
          U side = y.x < y.y ? 0 : 1;
          if (y.z < std::min(y.x, y.y)) side = 2;
          if (std::min({y.x, y.y, y.z}) >= -1e-12) break;
          const U k = to.across[j][side];
          if (step >= 32 || k == none || k == last) {
            y = {std::max(0., y.x), std::max(0., y.y), std::max(0., y.z)};
            y = y * (1 / (y.x + y.y + y.z));
            break;
          }
          last = j;
          j = k;
        }
        double distance = sq(point - to.faces[j].at(y));
        double best = std::max(distance, shade(a, x, to.faces[j], y));
        // On a sharply bent patch the walk can escape to the far side. Before raising the
        // maximum, try the faces still touching our three corners, on this same chart.
        if (best > worst) {
          for (U v : a.vertices) {
            for (U c : target.fans[forward ? parent[v] : v]) {
              const U f = to.id[c / 3];
              V w = to.faces[f].weights(point);
              w = {std::max(0., w.x), std::max(0., w.y), std::max(0., w.z)};
              w = w * (1 / (w.x + w.y + w.z));
              const double d = sq(point - to.faces[f].at(w));
              if (d > distance) continue;  // never trade shading error for a more distant match
              const double other = std::max(d, shade(a, x, to.faces[f], w));
              if (d < distance || other < best) distance = d, best = other, j = f;
              if (best <= worst) break;
            }
            if (best <= worst) break;
          }
          worst = std::max(worst, best);
        }
      };
      sample({1. / 3, 1. / 3, 1. / 3});
      // On smooth meshes adjacent faces agree at a shared vertex or midpoint.
      const bool flat = m.normals.empty();
      const auto edge = [&](U side) { return flat || i < from.across[i][side]; };
      if (flat || from.first[3 * i]) sample({1, 0, 0});
      if (edge(2)) sample({.5, .5, 0});
      if (flat || from.first[3 * i + 1]) sample({0, 1, 0});
      if (edge(0)) sample({0, .5, .5});
      if (flat || from.first[3 * i + 2]) sample({0, 0, 1});
      if (edge(1)) sample({.5, 0, .5});
    }
    return std::sqrt(worst);
  }

  Coarser build() {
    Coarser result;
    if (!start()) return result;
    const Surface original = surface(full, nullptr);
    if (original.faces.size() != count) return result;
    double far = 0;
    for (Rung& rung : result.rungs) {
      const U before = count;
      if (before < 18) break;
      reduce(std::max(12u, before / 4));
      if (count * 3 > before * 2 || !live.link()) break;
      const U first = U(result.indices.size());
      const Surface reduced = surface(live, &result.indices);
      if (reduced.faces.size() != count) {
        result.indices.resize(first);
        break;
      }
      far = std::max({far, measure(original, reduced, live, true), measure(reduced, original, full, false)});
      // Losing (or gaining) area looks like a change in linear size, even for many tiny pieces.
      for (const auto& part : pieces) {
        const double ratio = part.now / part.area;
        if (std::abs(ratio - 1) > .03)
          far = std::max(far, length(part.hi - part.lo) * .5 * std::abs(1 - std::sqrt(ratio)));
      }
      if (!(far < std::numeric_limits<float>::max() / 2)) {
        result.indices.resize(first);
        break;
      }
      rung = {first, count * 3, float(far * 1.05)};  // allow for peaks between samples
    }
    return result;
  }
};

}  // namespace

Coarser coarser_of(const MeshView& m) {
  if (!valid(m)) return {};
  return Builder(m, U(m.positions.size() / 3)).build();
}

}  // namespace palladion::render::shapes
