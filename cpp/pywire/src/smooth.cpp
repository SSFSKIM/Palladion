#include "palladion/pywire/smooth.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <utility>

namespace palladion::pywire {
namespace {

using Vec = std::array<double, 3>;
using Id = std::uint32_t;  // a vertex, a corner (a triangle's three are together) or a directed edge, named by its first corner
constexpr Id kNone = std::numeric_limits<Id>::max();

Vec operator-(const Vec& a, const Vec& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
double dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec cross(const Vec& a, const Vec& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double length(const Vec& v) { return std::sqrt(dot(v, v)); }
double widest(const Vec& v) { return std::max({std::abs(v[0]), std::abs(v[1]), std::abs(v[2])}); }
bool any(const Vec& v) { return v[0] != 0 || v[1] != 0 || v[2] != 0; }

/// At length 1; zero stays zero. Scaled first, so that no square overflows or vanishes.
Vec unit(Vec v) {
  const double top = widest(v);
  if (!(top > 0)) return {};
  for (double& x : v) x /= top;
  const double l = length(v);
  for (double& x : v) x /= l;
  return v;
}

Id next(Id corner) { return corner % 3 == 2 ? corner - 2 : corner + 1; }

/// Groups of things, each named by its least member.
struct Groups {
  std::vector<Id> up;
  explicit Groups(std::size_t count) : up(count) { std::iota(up.begin(), up.end(), Id(0)); }
  Id of(Id i) {
    while (up[i] != i) i = up[i] = up[up[i]];
    return i;
  }
  void join(Id a, Id b) {
    a = of(a), b = of(b);
    if (a != b) up[std::max(a, b)] = std::min(a, b);
  }
};

/// The first value given for each key.
struct Table {
  static constexpr std::uint64_t kFree = std::numeric_limits<std::uint64_t>::max();
  std::vector<std::pair<std::uint64_t, Id>> at;
  int shift;
  explicit Table(std::size_t keys) : at(std::bit_ceil(2 * keys + 2), {kFree, 0}), shift(64 - std::countr_zero(at.size())) {}
  void clear() { std::ranges::fill(at, std::pair{kFree, Id(0)}); }
  std::pair<Id, bool> put(std::uint64_t key, Id value) {
    std::uint64_t mixed = (key ^ (key >> 32)) * 0x9E3779B97F4A7C15u;
    for (std::size_t i = std::size_t((mixed ^ (mixed >> 29)) * 0xBF58476D1CE4E5B9u >> shift);; i = (i + 1) & (at.size() - 1)) {
      if (at[i].first == key) return {at[i].second, false};
      if (at[i].first == kFree) {
        at[i] = {key, value};
        return {value, true};
      }
    }
  }
};

/// For each directed edge the one that runs back along it, or kNone, by meshes.py's rule (`_partners`): the ends are
/// numbers below `points`, `face(e)` the normal of the edge's triangle.
template <class Face>
std::vector<Id> partners(std::span<const Id> start, std::span<const Id> end, std::size_t points, const Face& face) {
  const std::size_t count = start.size();
  std::vector<Id> out(count, kNone);
  std::vector<std::size_t> from(points + 1, 0);  // the edges by the lower end, then by the other, then by the way
  for (std::size_t e = 0; e < count; ++e) ++from[std::min(start[e], end[e]) + 1];
  std::partial_sum(from.begin(), from.end(), from.begin());
  struct Edge {
    Id high;
    bool back;
    Id edge;
    auto operator<=>(const Edge&) const = default;
  };
  std::vector<Edge> edges(count);
  {
    std::vector<std::size_t> to(from.begin(), from.end() - 1);
    for (std::size_t e = 0; e < count; ++e)
      edges[to[std::min(start[e], end[e])]++] = {std::max(start[e], end[e]), start[e] > end[e], Id(e)};
  }
  const auto join = [&](const Edge& a, const Edge& b) { out[a.edge] = b.edge, out[b.edge] = a.edge; };
  const auto agree = [&](const Edge& a, const Edge& b) { return dot(face(a.edge), face(b.edge)); };
  for (std::size_t p = 0; p < points; ++p) {
    std::sort(edges.begin() + std::ptrdiff_t(from[p]), edges.begin() + std::ptrdiff_t(from[p + 1]));
    for (std::size_t i = from[p], j = i; i < from[p + 1]; i = j) {
      std::size_t back = 0;
      while (j < from[p + 1] && edges[j].high == edges[i].high) back += edges[j++].back;
      const Edge* const e = &edges[i];
      if (j - i == 2 && back == 1) join(e[0], e[1]);
      if (j - i == 4 && back == 2) {
        const bool crossed = agree(e[0], e[3]) + agree(e[1], e[2]) > agree(e[0], e[2]) + agree(e[1], e[3]) + 1e-9;
        join(e[0], e[crossed ? 3 : 2]);
        join(e[1], e[crossed ? 2 : 3]);
      }
    }
  }
  return out;
}

/// A number for the place of each point, one for those no further than `near` apart, by meshes.py's rule (`_places`).
std::vector<Id> places(const std::vector<Vec>& points, double near) {
  std::vector<Id> order(points.size()), given(points.size());
  std::iota(order.begin(), order.end(), Id(0));
  std::sort(order.begin(), order.end(), [&](Id a, Id b) { return points[a] < points[b]; });
  std::vector<Vec> own;
  for (const Id i : order) {
    if (own.empty() || own.back() != points[i]) own.push_back(points[i]);  // -0 and 0 are one place
    given[i] = Id(own.size() - 1);
  }
  if (!(near > 0) || own.size() < 2) return given;
  Vec low = own[0];
  for (const Vec& p : own)
    for (int k = 0; k < 3; ++k) low[k] = std::min(low[k], p[k]);
  Groups groups(own.size());
  Table cells(own.size());
  for (int move = 0; move < 8; ++move) {
    cells.clear();
    for (std::size_t i = 0; i < own.size(); ++i) {
      std::uint64_t cell = 0;  // each axis below 2^21, as `near` has it
      for (int k = 0; k < 3; ++k)
        cell = cell << 21 | std::uint64_t(std::floor((own[i][k] - low[k]) / (4 * near) + (move >> k & 1) * 0.5));
      if (const auto [first, fresh] = cells.put(cell, Id(i)); !fresh) groups.join(first, Id(i));
    }
  }
  for (Id& g : given) g = groups.of(g);
  return given;
}

}  // namespace

std::optional<Smooth> smooth_normals(std::span<const double> positions, std::span<const std::uint32_t> triangles, double angle) {
  const std::size_t vertices = positions.size() / 3;
  if (positions.size() % 3 != 0 || triangles.size() % 3 != 0) throw std::invalid_argument("smooth_normals takes rows of three");
  if (vertices >= kNone || triangles.size() >= kNone) throw std::invalid_argument("smooth_normals: a mesh of 2^32 corners or more");
  const auto point = [&](Id v) { return Vec{positions[3 * std::size_t(v)], positions[3 * std::size_t(v) + 1], positions[3 * std::size_t(v) + 2]}; };

  double near = 0;  // how far apart two points are at one place all the same (`_near`)
  if (vertices) {
    Vec low = point(0), high = low;
    double top = 0;
    for (std::size_t v = 0; v < vertices; ++v) {
      const Vec p = point(Id(v));
      top = std::max(top, widest(p));
      for (int k = 0; k < 3; ++k) low[k] = std::min(low[k], p[k]), high[k] = std::max(high[k], p[k]);
    }
    const Vec wide = high - low;
    near = 0x1p-22 * std::max({wide[0], wide[1], wide[2], top});
  }

  std::vector<Id> start;  // the vertex at each corner; a triangle with two corners in one place is an edge and goes
  start.reserve(triangles.size());
  for (std::size_t t = 0; t < triangles.size(); t += 3) {
    const Id v[3] = {triangles[t], triangles[t + 1], triangles[t + 2]};
    if (std::max({v[0], v[1], v[2]}) >= vertices) throw std::invalid_argument("smooth_normals was given a triangle of a vertex past the last");
    const Vec a = point(v[0]), b = point(v[1]), c = point(v[2]);
    if (widest(b - a) > near && widest(c - b) > near && widest(a - c) > near) start.insert(start.end(), v, v + 3);
  }
  const Id count = Id(start.size());
  std::vector<Vec> face(count / 3), flat(count / 3);
  bool area = false;
  for (std::size_t t = 0; t < face.size(); ++t) {
    const Vec a = point(start[3 * t]);
    face[t] = cross(point(start[3 * t + 1]) - a, point(start[3 * t + 2]) - a);
    flat[t] = unit(face[t]);
    area = area || any(face[t]);
  }
  if (!area) return std::nullopt;

  std::vector<Id> end(count);
  for (Id e = 0; e < count; ++e) end[e] = start[next(e)];
  std::vector<Id> partner = partners(start, end, vertices, [&](Id e) -> const Vec& { return flat[e / 3]; });
  std::vector<Id> left;
  for (Id e = 0; e < count; ++e)
    if (partner[e] == kNone) left.push_back(e);
  if (!left.empty()) {
    std::vector<Vec> ends;
    ends.reserve(2 * left.size());
    for (const Id e : left) ends.push_back(point(start[e]));
    for (const Id e : left) ends.push_back(point(end[e]));
    const std::vector<Id> at = places(ends, near);
    const std::span<const Id> both(at);
    const std::vector<Id> seam =
        partners(both.first(left.size()), both.subspan(left.size()), at.size(), [&](Id e) -> const Vec& { return flat[left[e] / 3]; });
    for (std::size_t k = 0; k < left.size(); ++k)
      if (seam[k] != kNone) partner[left[k]] = left[seam[k]];
  }

  // A sliver takes the normal of the triangle across its longest edge, and no part in any mean.
  std::vector<char> sliver(face.size());
  std::vector<std::pair<Id, Id>> todo;  // a sliver, and the triangle across
  for (std::size_t t = 0; t < face.size(); ++t) {
    double longest = -1;
    Id edge = 0;
    for (Id k = 0; k < 3; ++k) {
      const Id e = Id(3 * t) + k;
      if (const double l = length(point(end[e]) - point(start[e])); l > longest) longest = l, edge = e;
    }
    sliver[t] = length(face[t]) / longest <= std::max(1e-6 * longest, near);
    face[t] = sliver[t] ? Vec{} : flat[t];
    if (sliver[t] && partner[edge] != kNone) todo.emplace_back(Id(t), partner[edge] / 3);
  }
  std::vector<Vec> taken;
  while (!todo.empty()) {  // one of a run of them in its turn
    taken.clear();
    for (const auto& [t, across] : todo) taken.push_back(face[across]);
    for (std::size_t k = 0; k < todo.size(); ++k) face[todo[k].first] = taken[k];
    if (!std::erase_if(todo, [&](const auto& s) { return any(face[s.first]); })) break;
  }

  Groups corners(count);  // those that smooth edges join
  const double least = std::cos(angle) - 1e-12;
  for (Id e = 0; e < count; ++e) {
    const Id f = partner[e];
    if (f == kNone || f < e || !(dot(face[e / 3], face[f / 3]) >= least)) continue;
    corners.join(e, next(f));
    corners.join(next(e), f);
  }
  std::vector<Vec> total(count);  // by the group's name: its faces' normals by the corners' angles, and those angles
  std::vector<double> angles(count);
  for (Id c = 0; c < count; ++c) {
    if (sliver[c / 3]) continue;
    const Vec p = point(start[c]), out = unit(point(end[c]) - p), into = unit(point(start[next(next(c))]) - p);
    const double wide = std::atan2(length(cross(out, into)), dot(out, into));
    const Id group = corners.of(c);
    angles[group] += wide;
    Vec& sum = total[group];
    for (int k = 0; k < 3; ++k) sum[k] += face[c / 3][k] * wide;
  }

  // A new vertex for each group and vertex given, in the order the triangles first name them.
  Smooth made;
  made.triangles.resize(count);
  Table named(count);
  for (Id c = 0; c < count; ++c) {
    const Id group = corners.of(c);
    const auto [vertex, fresh] = named.put(std::uint64_t(group) << 32 | start[c], Id(made.source.size()));
    made.triangles[c] = vertex;
    if (!fresh) continue;
    made.source.push_back(start[c]);
    // Faces that fold back on each other can cancel, and a sliver may stand alone; there the corner keeps its face's.
    Vec n = widest(total[group]) <= 1e-9 * angles[group] ? Vec{} : unit(total[group]);  // cancelled but for rounding
    if (!any(n)) n = face[c / 3];
    if (!any(n)) n = {0, 0, 1};  // of a sliver with nothing beside it, which shows nothing
    const Vec p = point(start[c]);
    made.positions.insert(made.positions.end(), p.begin(), p.end());
    made.normals.insert(made.normals.end(), n.begin(), n.end());
  }
  return made;
}

}  // namespace palladion::pywire
