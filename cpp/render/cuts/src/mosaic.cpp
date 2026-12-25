#include "mosaic.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <map>

namespace palladion::render::cuts {
namespace {

using I = std::int64_t;
using Wide = __int128;

int sign(I v) { return (v > 0) - (v < 0); }
/// Above 0 where a, b, c turn left. Coordinates stay under 2^27, so the products do under 2^57.
I turn(Point a, Point b, Point c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }

/// Whether d lies inside the circle through a, b, c, which turn left.
bool in_circle(Point a, Point b, Point c, Point d) {
  const I ax = a.x - d.x, ay = a.y - d.y, bx = b.x - d.x, by = b.y - d.y, cx = c.x - d.x, cy = c.y - d.y;
  const I aa = ax * ax + ay * ay, bb = bx * bx + by * by, cc = cx * cx + cy * cy;
  const I bc = bx * cy - by * cx, ca = cx * ay - cy * ax, ab = ax * by - ay * bx;
  const double rough = double(aa) * double(bc) + double(bb) * double(ca) + double(cc) * double(ab);
  const double most = double(aa) * std::fabs(double(bc)) + double(bb) * std::fabs(double(ca)) + double(cc) * std::fabs(double(ab));
  if (std::fabs(rough) > most * 1e-14) return rough > 0;
  return Wide(aa) * bc + Wide(bb) * ca + Wide(cc) * ab > 0;
}

std::uint64_t name(Point p) { return std::uint64_t(std::uint32_t(std::int32_t(p.x))) << 32 | std::uint32_t(std::int32_t(p.y)); }
constexpr std::uint32_t next(std::uint32_t k) { return k == 2 ? 0 : k + 1; }

/// Neighbours in the plane come near one another in this order.
std::uint64_t curve_place(Point p) {
  std::uint64_t out = 0;
  auto x = std::uint64_t(p.x + 2 * Mosaic::kReach), y = std::uint64_t(p.y + 2 * Mosaic::kReach);
  for (std::uint64_t s = std::uint64_t{1} << 26; s; s >>= 1) {
    const std::uint64_t rx = (x & s) != 0, ry = (y & s) != 0;
    out = out << 2 | ((3 * rx) ^ ry);
    if (!ry) {
      if (rx) x = 2 * s - 1 - (x & (2 * s - 1)), y = 2 * s - 1 - (y & (2 * s - 1));
      std::swap(x, y);
    }
  }
  return out;
}

}  // namespace

Mosaic::Mosaic() {
  constexpr I far = 2 * kReach;
  points_ = {{-far, -far}, {far, -far}, {far, far}, {-far, far}};
  at_ = {0, 0, 0, 1};
  tiles_ = {{{0, 1, 2}, {kNone, kNone, 1}, {0, 0, 0}, 0}, {{0, 2, 3}, {0, kNone, kNone}, {0, 0, 0}, 0}};
  for (std::uint32_t k = 0; k < 4; ++k) known_.emplace(name(points_[k]), k);
}

std::vector<std::uint32_t> Mosaic::add(std::span<const Point> points) {
  std::vector<std::pair<std::uint64_t, std::uint32_t>> order(points.size());
  for (std::uint32_t i = 0; i < points.size(); ++i) order[i] = {curve_place(points[i]), i};
  std::ranges::sort(order);
  known_.reserve(known_.size() + points.size()), points_.reserve(points_.size() + points.size());
  tiles_.reserve(tiles_.size() + 2 * points.size());
  std::vector<std::uint32_t> out(points.size());
  for (const auto& [_, i] : order) out[i] = add(points[i]);
  return out;
}

std::uint32_t Mosaic::add(Point p) {
  p.x = std::clamp(p.x, -kReach, kReach), p.y = std::clamp(p.y, -kReach, kReach);
  const auto [it, fresh] = known_.try_emplace(name(p), std::uint32_t(points_.size()));
  return fresh ? put(p) : it->second;
}

std::uint32_t Mosaic::put(Point p) {
  const auto v = std::uint32_t(points_.size());
  points_.push_back(p), at_.push_back(0);
  // A walk towards it. In a triangulation that is not everywhere Delaunay's it could go round in circles, so the side it
  // looks at first changes from step to step.
  std::uint32_t t = last_, step = 0;
  for (;;) {
    const Tile& tile = tiles_[t];
    std::uint32_t on = 3, out = 3;
    for (std::uint32_t j = 0; j < 3; ++j) {
      const std::uint32_t k = (j + step) % 3;
      const I s = turn(points_[tile.v[k]], points_[tile.v[next(k)]], p);
      if (s < 0) {
        out = k;
        break;
      }
      if (s == 0) on = k;
    }
    if (out < 3) {
      t = tile.next[out], ++step;
      if (step % 7 == 0) ++step;
      continue;
    }
    if (on < 3) insert_on({t, on}, v);
    else insert_in(t, v);
    break;
  }
  last_ = at_[v];
  return v;
}

/// Tile n lies across side `side` of t. Of n's sides the one that begins at `from`, a corner of both, is that one.
void Mosaic::join(std::uint32_t t, std::uint32_t side, std::uint32_t n, std::uint32_t from) {
  tiles_[t].next[side] = n;
  if (n == kNone) return;
  Tile& o = tiles_[n];
  for (std::uint32_t k = 0; k < 3; ++k)
    if (o.v[k] == from) o.next[k] = t;
}

std::uint32_t Mosaic::insert_in(std::uint32_t t, std::uint32_t v) {
  const Tile old = tiles_[t];
  const auto b = std::uint32_t(tiles_.size()), c = b + 1;
  tiles_[t] = {{old.v[0], old.v[1], v}, {old.next[0], b, c}, {old.cut[0], 0, 0}, old.state};
  tiles_.push_back({{old.v[1], old.v[2], v}, {kNone, c, t}, {old.cut[1], 0, 0}, old.state});
  tiles_.push_back({{old.v[2], old.v[0], v}, {kNone, t, b}, {old.cut[2], 0, 0}, old.state});
  join(b, 0, old.next[1], old.v[2]), join(c, 0, old.next[2], old.v[0]);
  at_[v] = t, at_[old.v[0]] = t, at_[old.v[1]] = t, at_[old.v[2]] = b;
  todo_.assign({{t, 0}, {b, 0}, {c, 0}});
  settle(todo_, v);
  return t;
}

void Mosaic::insert_on(Edge e, std::uint32_t v) {
  // The tile is (a, b, c) with v on a b, and the one across (b, a, d).
  const auto turned = [&](std::uint32_t t, std::uint32_t k) {
    const Tile& o = tiles_[t];
    const std::uint32_t l = next(k), m = next(l);
    return Tile{{o.v[k], o.v[l], o.v[m]}, {o.next[k], o.next[l], o.next[m]}, {o.cut[k], o.cut[l], o.cut[m]}, o.state};
  };
  const std::uint32_t t = e.tile;
  const Tile p = turned(t, e.side);
  const std::uint32_t a = p.v[0], b = p.v[1], c = p.v[2], n = p.next[0];
  const auto t2 = std::uint32_t(tiles_.size());
  tiles_[t] = {{a, v, c}, {kNone, t2, kNone}, {p.cut[0], 0, p.cut[2]}, p.state};
  tiles_.push_back({{v, b, c}, {kNone, kNone, t}, {p.cut[0], p.cut[1], 0}, p.state});
  join(t2, 1, p.next[1], c), join(t, 2, p.next[2], a);
  at_[a] = t, at_[b] = t2, at_[c] = t, at_[v] = t;
  todo_.assign({{t, 2}, {t2, 1}});
  if (n != kNone) {
    std::uint32_t k = 0;
    while (tiles_[n].v[k] != b) ++k;
    const Tile q = turned(n, k);
    const std::uint32_t d = q.v[2], n2 = t2 + 1;
    tiles_[n] = {{b, v, d}, {t2, n2, kNone}, {q.cut[0], 0, q.cut[2]}, q.state};
    tiles_.push_back({{v, a, d}, {t, kNone, n}, {q.cut[0], q.cut[1], 0}, q.state});
    join(n2, 1, q.next[1], d), join(n, 2, q.next[2], b);
    tiles_[t].next[0] = n2, tiles_[t2].next[0] = n;
    at_[d] = n;
    todo_.push_back({n, 2}), todo_.push_back({n2, 1});
  }
  settle(todo_, v);
}

/// The edges across from the new point v, until all are Delaunay's.
void Mosaic::settle(std::vector<Edge>& todo, std::uint32_t v) {
  while (!todo.empty()) {
    const Edge e = todo.back();
    todo.pop_back();
    const Tile t = tiles_[e.tile];
    std::uint32_t side = 3;  // it may have moved by a flip
    for (std::uint32_t k = 0; k < 3; ++k)
      if (t.v[next(next(k))] == v) side = k;
    if (side == 3 || t.cut[side] || t.next[side] == kNone) continue;
    const Tile& o = tiles_[t.next[side]];
    std::uint32_t far = 0;
    while (o.v[far] == t.v[side] || o.v[far] == t.v[next(side)]) ++far;
    if (!in_circle(points_[t.v[side]], points_[t.v[next(side)]], points_[v], points_[o.v[far]])) continue;
    const std::uint32_t n = t.next[side];
    flip({e.tile, side});
    todo.push_back({e.tile, 0}), todo.push_back({n, 0});
  }
}

/// The edge a b of (a, b, c) and (b, a, d) becomes c d: the tiles (c, d, b) across and (d, c, a) here.
void Mosaic::flip(Edge e) {
  const std::uint32_t t = e.tile, k = e.side, n = tiles_[t].next[k];
  const Tile p = tiles_[t], q = tiles_[n];
  std::uint32_t j = 0;
  while (q.v[j] != p.v[next(k)]) ++j;
  const std::uint32_t a = p.v[k], b = p.v[next(k)], c = p.v[next(next(k))], d = q.v[next(next(j))];
  tiles_[t] = {{d, c, a}, {n, kNone, kNone}, {0, p.cut[next(next(k))], q.cut[next(j)]}, p.state};
  tiles_[n] = {{c, d, b}, {t, kNone, kNone}, {0, q.cut[next(next(j))], p.cut[next(k)]}, q.state};
  join(t, 1, p.next[next(next(k))], a), join(t, 2, q.next[next(j)], d);
  join(n, 1, q.next[next(next(j))], b), join(n, 2, p.next[next(k)], c);
  at_[a] = t, at_[b] = n, at_[c] = t, at_[d] = n;
}

/// f(tile, corner) of each tile at v until it says so.
template <class F>
bool Mosaic::around(std::uint32_t v, F&& f) const {
  const std::uint32_t first = at_[v];
  std::uint32_t t = first;
  do {
    const Tile& o = tiles_[t];
    std::uint32_t k = 0;
    while (o.v[k] != v) ++k;
    if (f(t, k)) return true;
    t = o.next[next(next(k))];
  } while (t != first && t != kNone);
  if (t != kNone) return false;
  for (t = first;;) {  // one of the four outermost corners: the tiles on the other side of the first
    const Tile& o = tiles_[t];
    std::uint32_t k = 0;
    while (o.v[k] != v) ++k;
    t = o.next[k];
    if (t == kNone) return false;
    k = 0;
    while (tiles_[t].v[k] != v) ++k;
    if (f(t, k)) return true;
  }
}

bool Mosaic::find(std::uint32_t from, std::uint32_t to, Edge& out) const {
  return around(from, [&](std::uint32_t t, std::uint32_t k) {
    if (tiles_[t].v[next(k)] != to) return false;
    out = {t, k};
    return true;
  });
}

std::int32_t Mosaic::set_of(const State& s) {
  sets_.push_back(s);
  return std::int32_t(sets_.size());
}

std::int32_t Mosaic::sum(std::int32_t a, std::int32_t b) {
  std::map<std::uint32_t, std::int32_t> all;
  for (const std::int32_t set : {a, b})
    if (set)
      for (const auto& [label, by] : sets_[std::size_t(std::abs(set)) - 1]) all[label] += set > 0 ? by : -by;
  std::erase_if(all, [](const auto& x) { return x.second == 0; });
  // An edge whose changes cancel stays one, so that nothing flips it under the edges that go through its ends.
  return set_of({all.begin(), all.end()});
}

void Mosaic::constrain(Edge e, std::int32_t set) {
  Tile& t = tiles_[e.tile];
  if (t.cut[e.side]) set = sum(t.cut[e.side], set);
  t.cut[e.side] = set;
  if (t.next[e.side] == kNone) return;
  Tile& o = tiles_[t.next[e.side]];
  for (std::uint32_t k = 0; k < 3; ++k)
    if (o.v[k] == t.v[next(e.side)]) o.cut[k] = -set;
}

void Mosaic::edge(std::uint32_t from, std::uint32_t to, Change change) {
  if (from == to || !change.second) return;
  route(from, to, set_of({change}), 0);
}

void Mosaic::route(std::uint32_t from, std::uint32_t to, std::int32_t set, int depth) {
  constexpr int kDeepest = 200;
  while (from != to) {
    if (Edge e; find(from, to, e)) return constrain(e, set);
    const Point a = points_[from], b = points_[to];
    // The tile at `from` that the way goes through, or a point that lies on it.
    std::uint32_t through = kNone, tile = kNone, side = 0;
    around(from, [&](std::uint32_t t, std::uint32_t k) {
      const std::uint32_t p = tiles_[t].v[next(k)], q = tiles_[t].v[next(next(k))];
      const I l = turn(a, b, points_[p]), r = turn(a, b, points_[q]);
      const auto ahead = [&](std::uint32_t v) { return (points_[v].x - a.x) * (b.x - a.x) + (points_[v].y - a.y) * (b.y - a.y) > 0; };
      if (l == 0 && ahead(p)) return through = p, true;
      if (r == 0 && ahead(q)) return through = q, true;
      if (l < 0 && r > 0) return tile = t, side = next(k), true;
      return false;
    });
    if (through != kNone) {
      Edge e;
      find(from, through, e);
      constrain(e, set);
      from = through;
      continue;
    }
    if (tile == kNone) return;  // cannot be
    // The edges it crosses, up to the next point on it.
    std::vector<std::pair<std::uint32_t, std::uint32_t>> crossed;
    std::uint32_t end = to;
    bool met = false;  // another constraint, through which the way goes on
    for (;;) {
      const Tile& t = tiles_[tile];
      const std::uint32_t p = t.v[side], q = t.v[next(side)];  // p to the right of the way, q to its left
      if (const std::int32_t other = t.cut[side]) {
        // Two constraints cross: both go through the place.
        if (depth >= kDeepest) return;
        const Point u = points_[p], w = points_[q];
        const double s = double(turn(a, b, u)), r = double(turn(a, b, w)), by = s / (s - r);
        const Point at{u.x + std::llround(double(w.x - u.x) * by), u.y + std::llround(double(w.y - u.y) * by)};
        if (at == u || at == w) {
          const std::uint32_t v = at == u ? p : q;
          if (v == from || v == to) return;
          route(from, v, set, depth + 1);
          from = v, met = true;
          break;
        }
        const Edge e{tile, side};
        tiles_[e.tile].cut[e.side] = 0;
        const std::uint32_t n = tiles_[e.tile].next[e.side];
        for (std::uint32_t k = 0; k < 3; ++k)
          if (tiles_[n].v[k] == q) tiles_[n].cut[k] = 0;
        last_ = tile;
        const std::uint32_t v = add(at);
        route(p, v, other, depth + 1), route(v, q, other, depth + 1);
        if (v != from && v != to) route(from, v, set, depth + 1);
        else if (v == to) {
          // The way ends on the other: what is left of it is as short as rounding.
          route(from, v, set, depth + 1);
          return;
        }
        from = v, met = true;
        break;
      }
      crossed.push_back({p, q});
      const std::uint32_t n = t.next[side];
      const Tile& o = tiles_[n];
      std::uint32_t k = 0;
      while (o.v[k] != q) ++k;
      const std::uint32_t far = o.v[next(next(k))];
      if (far == to) break;
      const I s = turn(a, b, points_[far]);
      if (s == 0) {
        end = far;
        break;
      }
      // Of (q, p, far): the way leaves by p far where that point is to its left, else by far q.
      tile = n, side = s > 0 ? next(k) : next(next(k));
    }
    if (met) continue;
    {  // flips until the edge from here to `end` is there
      std::deque<std::pair<std::uint32_t, std::uint32_t>> todo(crossed.begin(), crossed.end());
      const Point z = points_[end];
      while (!todo.empty()) {
        const auto [p, q] = todo.front();
        todo.pop_front();
        Edge e;
        if (!find(p, q, e)) continue;
        const Tile& t = tiles_[e.tile];
        const std::uint32_t c = t.v[next(next(e.side))];
        const Tile& o = tiles_[t.next[e.side]];
        std::uint32_t d = 0;
        while (o.v[d] == p || o.v[d] == q) ++d;
        d = o.v[d];
        // Only two tiles that make a convex figure can turn their edge.
        if (sign(turn(points_[c], points_[d], points_[p])) * sign(turn(points_[c], points_[d], points_[q])) >= 0) {
          todo.push_back({p, q});
          continue;
        }
        flip(e);
        if (c == from || c == end || d == from || d == end) continue;
        const int cs = sign(turn(a, z, points_[c])), ds = sign(turn(a, z, points_[d]));
        if (cs * ds < 0) todo.push_back(cs < 0 ? std::pair{c, d} : std::pair{d, c});
      }
      if (Edge e; find(from, end, e)) constrain(e, set);
      from = end;
    }
  }
}

void Mosaic::label(const State& outside) {
  states_ = {outside};
  std::map<State, std::uint32_t> known{{outside, 0}};
  std::map<std::pair<std::uint32_t, std::int32_t>, std::uint32_t> across;
  std::vector<bool> seen(tiles_.size(), false);
  std::vector<std::uint32_t> todo{at_[0]};
  seen[at_[0]] = true, tiles_[at_[0]].state = 0;
  while (!todo.empty()) {
    const std::uint32_t t = todo.back();
    todo.pop_back();
    for (std::uint32_t k = 0; k < 3; ++k) {
      const std::uint32_t n = tiles_[t].next[k];
      if (n == kNone || seen[n]) continue;
      seen[n] = true;
      std::uint32_t state = tiles_[t].state;
      if (const std::int32_t cut = tiles_[t].cut[k]) {  // from its left to its right, or the other way about
        const auto [it, fresh] = across.try_emplace({state, cut}, 0);
        if (fresh) {
          std::map<std::uint32_t, std::int32_t> now;
          for (const auto& [label, by] : states_[state]) now[label] += by;
          for (const auto& [label, by] : sets_[std::size_t(std::abs(cut)) - 1]) now[label] -= cut > 0 ? by : -by;
          std::erase_if(now, [](const auto& x) { return x.second == 0; });
          State s(now.begin(), now.end());
          const auto [at, made] = known.try_emplace(s, std::uint32_t(states_.size()));
          if (made) states_.push_back(std::move(s));
          it->second = at->second;
        }
        state = it->second;
      }
      tiles_[n].state = state;
      todo.push_back(n);
    }
  }
}

}  // namespace palladion::render::cuts
