#include "palladion/eval/divide.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace palladion::eval {
namespace {

using U = std::uint32_t;
constexpr double kForGood = std::numeric_limits<double>::infinity();

// Rows of shares while they are being made: put down in any order, of one row more than once.
struct Table {
  struct Entry {
    U row, of;
    double share;
  };
  std::vector<Entry> entries;
  U rows = 0;
  void add(U row, U of, double share) {
    if (share != 0) entries.push_back({row, of, share});
  }
};
struct Rows {
  std::vector<U> begins, of;
  std::vector<double> share;
};

Rows sorted(const Table& t) {
  Rows out;
  out.begins.assign(t.rows + 1, 0), out.of.resize(t.entries.size()), out.share.resize(t.entries.size());
  for (const auto& e : t.entries) ++out.begins[e.row + 1];
  for (U r = 0; r < t.rows; ++r) out.begins[r + 1] += out.begins[r];
  std::vector<U> at(out.begins.begin(), out.begins.end() - 1);
  for (const auto& e : t.entries) out.of[at[e.row]] = e.of, out.share[at[e.row]++] = e.share;
  return out;
}

// `b` after `a`, over `n` first points; each of a row's once.
Rows after(const Rows& a, const Table& t, U n) {
  const Rows b = sorted(t);
  Rows out;
  out.begins = {0}, out.begins.reserve(b.begins.size());
  std::vector<double> sum(n, 0);
  std::vector<U> seen, mark(n, 0);
  for (U r = 0; r < t.rows; ++r) {
    seen.clear();
    for (U k = b.begins[r]; k < b.begins[r + 1]; ++k)
      for (U j = a.begins[b.of[k]], end = a.begins[b.of[k] + 1]; j < end; ++j) {
        const U of = a.of[j];
        if (mark[of] != r + 1) mark[of] = r + 1, sum[of] = 0, seen.push_back(of);
        sum[of] += b.share[k] * a.share[j];
      }
    std::ranges::sort(seen);
    for (const U of : seen)
      if (sum[of] != 0) out.of.push_back(of), out.share.push_back(sum[of]);
    out.begins.push_back(U(out.of.size()));
  }
  return out;
}

struct Edge {
  U a, b;  // a < b
  double sharp = 0;
};
struct Mesh {
  U points = 0;
  std::vector<U> sizes, corners;
  std::vector<Edge> hard;  // edges that are sharp by the author's word
};
struct Edges {
  std::vector<Edge> list;  // by their points, ascending
  std::vector<U> of;       // of each corner, the edge to the next
};

U next(U start, U size, U c) { return start + (c - start + 1) % size; }
U before(U start, U size, U c) { return start + (c - start + size - 1) % size; }

Edges edges_of(const Mesh& m) {
  Edges out;
  struct Side {
    std::uint64_t key;
    U corner;
  };
  std::vector<Side> sides;
  sides.reserve(m.corners.size());
  const auto key = [](U a, U b) { return std::uint64_t(std::min(a, b)) << 32 | std::max(a, b); };
  U start = 0;
  for (const U size : m.sizes) {
    for (U c = start; c < start + size; ++c) sides.push_back({key(m.corners[c], m.corners[next(start, size, c)]), c});
    start += size;
  }
  std::ranges::sort(sides, {}, [](const Side& s) { return std::pair(s.key, s.corner); });
  out.of.resize(m.corners.size());
  for (std::size_t k = 0; k < sides.size();) {
    std::size_t end = k;
    for (; end < sides.size() && sides[end].key == sides[k].key; ++end) out.of[sides[end].corner] = U(out.list.size());
    out.list.push_back({U(sides[k].key >> 32), U(sides[k].key), end - k == 2 ? 0 : kForGood});
    k = end;
  }
  for (const Edge& h : m.hard) {
    const auto at = std::ranges::lower_bound(out.list, key(h.a, h.b), {}, [&](const Edge& e) { return key(e.a, e.b); });
    if (at != out.list.end() && at->a == std::min(h.a, h.b) && at->b == std::max(h.a, h.b)) at->sharp = std::max(at->sharp, h.sharp);
  }
  return out;
}

// How many hard edges meet at a point decides its rule: under 2 it is smooth, 2 a crease, more a corner.
enum Rule : std::uint8_t { Smooth, Crease, Corner };
Rule rule(U hard) { return hard < 2 ? Smooth : hard == 2 ? Crease : Corner; }

// One division: the points first, then the edges', then the faces'.
Table once(Mesh& m) {
  const Edges es = edges_of(m);
  const U n = m.points, edges = U(es.list.size()), faces = U(m.sizes.size());
  Table t;
  t.rows = n + edges + faces, t.entries.reserve(m.corners.size() * 10);
  std::vector<U> now(n, 0), then(n, 0), ends(n, 0), at_edges(n, 0), at_faces(n, 0);
  std::vector<double> sum(n, 0);
  for (const Edge& e : es.list)
    for (const U p : {e.a, e.b}) {
      ++at_edges[p];
      if (e.sharp > 0) ++now[p];
      if (e.sharp > 1) ++then[p];
      else if (e.sharp > 0) ++ends[p], sum[p] += e.sharp;
    }
  for (const U p : m.corners) ++at_faces[p];
  // A point whose rule changes with this division lies between both, by how sharp the edges were that end here.
  std::vector<double> share(n, 1);
  for (U p = 0; p < n; ++p)
    if (rule(now[p]) != rule(then[p])) share[p] = std::min(sum[p] / std::max(ends[p], 1u), 1.0);
  const auto of_rule = [&](U p, Rule r) { return (rule(now[p]) == r ? share[p] : 0) + (rule(then[p]) == r ? 1 - share[p] : 0); };
  U start = 0;
  for (U f = 0; f < faces; ++f) {
    const U size = m.sizes[f];
    const double each = 1.0 / size;
    for (U c = start; c < start + size; ++c) {
      const U p = m.corners[c];
      t.add(n + edges + f, p, each);
      const double soft = 1 - std::min(es.list[es.of[c]].sharp, 1.0), smooth = of_rule(p, Smooth) / (double(at_faces[p]) * at_edges[p]);
      for (U j = start; j < start + size; ++j) t.add(n + es.of[c], m.corners[j], soft * each / 4), t.add(p, m.corners[j], smooth * each);
    }
    start += size;
  }
  for (U k = 0; k < edges; ++k) {
    const Edge& e = es.list[k];
    const double h = std::min(e.sharp, 1.0);
    for (const auto [p, o] : {std::pair{e.a, e.b}, {e.b, e.a}}) {
      t.add(n + k, p, .25 + .25 * h);
      const double smooth = of_rule(p, Smooth) / (double(at_edges[p]) * at_edges[p]);
      t.add(p, p, smooth), t.add(p, o, smooth);
      if (e.sharp > 0 && rule(now[p]) == Crease) t.add(p, o, share[p] * .125);
      if (e.sharp > 1 && rule(then[p]) == Crease) t.add(p, o, (1 - share[p]) * .125);
    }
  }
  for (U p = 0; p < n; ++p) {
    const double val = std::max(at_edges[p], 1u);
    t.add(p, p, of_rule(p, Smooth) * (val - 3) / val + of_rule(p, Crease) * .75 + of_rule(p, Corner));
  }
  Mesh finer;
  finer.points = t.rows;
  finer.sizes.assign(m.corners.size(), 4), finer.corners.reserve(4 * m.corners.size());
  start = 0;
  for (U f = 0; f < faces; ++f) {
    for (U c = start; c < start + m.sizes[f]; ++c)
      for (const U p : {m.corners[c], n + es.of[c], n + edges + f, n + es.of[before(start, m.sizes[f], c)]}) finer.corners.push_back(p);
    start += m.sizes[f];
  }
  for (U k = 0; k < edges; ++k)
    if (es.list[k].sharp > 1)
      for (const U p : {es.list[k].a, es.list[k].b}) finer.hard.push_back({p, n + k, es.list[k].sharp - 1});
  m = std::move(finer);
  return t;
}

// Where the points of a mesh of four-cornered faces go when it is divided without end.
Table limit(const Mesh& m) {
  const Edges es = edges_of(m);
  Table t;
  t.rows = m.points, t.entries.reserve(m.corners.size() * 3);
  std::vector<U> hard(m.points, 0), val(m.points, 0);
  for (const Edge& e : es.list)
    for (const U p : {e.a, e.b}) ++val[p], hard[p] += e.sharp > 0;
  for (U p = 0; p < m.points; ++p) t.add(p, p, rule(hard[p]) == Smooth ? double(val[p]) / (val[p] + 5) : rule(hard[p]) == Crease ? 2. / 3 : 1);
  for (const Edge& e : es.list)
    for (const auto [p, o] : {std::pair{e.a, e.b}, {e.b, e.a}}) {
      if (rule(hard[p]) == Smooth) t.add(p, o, 4 / (double(val[p]) * (val[p] + 5)));
      if (rule(hard[p]) == Crease && e.sharp > 0) t.add(p, o, 1. / 6);
    }
  for (U c = 0; c < m.corners.size(); ++c)
    if (const U p = m.corners[c]; rule(hard[p]) == Smooth) t.add(p, m.corners[c ^ 2u], 1 / (double(val[p]) * (val[p] + 5)));
  return t;
}

// The corners' coordinates of one division, straight across each face.
std::vector<float> finer(const std::vector<U>& sizes, const std::vector<float>& uv) {
  std::vector<float> out;
  out.reserve(4 * uv.size());
  U start = 0;
  for (const U size : sizes) {
    float mid[2] = {0, 0};
    for (U c = start; c < start + size; ++c) mid[0] += uv[2 * c] / float(size), mid[1] += uv[2 * c + 1] / float(size);
    for (U c = start; c < start + size; ++c) {
      const U a = next(start, size, c), b = before(start, size, c);
      for (U k = 0; k < 2; ++k) out.push_back(uv[2 * c + k]);
      for (U k = 0; k < 2; ++k) out.push_back((uv[2 * c + k] + uv[2 * a + k]) / 2);
      for (U k = 0; k < 2; ++k) out.push_back(mid[k]);
      for (U k = 0; k < 2; ++k) out.push_back((uv[2 * c + k] + uv[2 * b + k]) / 2);
    }
    start += size;
  }
  return out;
}

}  // namespace

Divided divide(const Faces& from, std::uint32_t levels) {
  if (levels < 1) throw std::invalid_argument("divide: the surface is found from faces divided once at least");
  Mesh m;
  m.points = from.points, m.sizes.assign(from.sizes.begin(), from.sizes.end()), m.corners.assign(from.corners.begin(), from.corners.end());
  for (std::size_t k = 0; k < from.sharp.size(); ++k)
    if (from.sharp[k] > 0) m.hard.push_back({from.edges[2 * k], from.edges[2 * k + 1], from.sharp[k] > 6 ? kForGood : double(from.sharp[k])});
  Divided out;
  std::vector<float> uv(from.uvs.begin(), from.uvs.end());
  Rows all;
  for (U p = 0; p < m.points; ++p) all.begins.push_back(p), all.of.push_back(p), all.share.push_back(1);
  all.begins.push_back(m.points);
  U kept = 0;
  // What is still half sharp after the last is divided on, and only the points up to there are kept, which come first.
  for (U level = 1; level <= levels || std::ranges::any_of(m.hard, [](const Edge& e) { return e.sharp < kForGood; }); ++level) {
    const std::vector<U> sizes = m.sizes;
    all = after(all, once(m), from.points);
    if (level > levels) continue;
    if (!uv.empty()) uv = finer(sizes, uv);
    if (level == levels) out.corners = m.corners, kept = m.points;
  }
  all = after(all, limit(m), from.points);
  out.uvs = std::move(uv);
  all.begins.resize(kept + 1);
  out.points.begins = std::move(all.begins);
  all.of.resize(out.points.begins.back()), out.points.of = std::move(all.of);
  out.points.share.assign(all.share.begin(), all.share.begin() + out.points.begins.back());
  return out;
}

}  // namespace palladion::eval
