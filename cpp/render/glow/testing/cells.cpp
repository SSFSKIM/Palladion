#include "cells.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <numeric>
#include <stdexcept>

#include "palladion/ir/glow.h"
#include "rays.h"

namespace palladion::render::glow::testing {
namespace {

using cells::abi::Key;
using U = std::uint32_t;

V operator+(V a, const V& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V operator-(V a, const V& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V operator*(V a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }
float dot(const V& a, const V& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V cross(const V& a, const V& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
float length(const V& a) { return std::sqrt(dot(a, a)); }
V unit(const V& a) { return a * (1 / std::max(length(a), 1e-20f)); }

U hash(U a) { return a ^= a >> 16, a *= 0x7feb352du, a ^= a >> 15, a *= 0x846ca68bu, a ^ a >> 16; }
U reversed(U v) {
  U out = 0;
  for (int k = 0; k < 32; ++k) out = out << 1 | (v >> k & 1);
  return out;
}
float radical(U i) { return float(reversed(i)) * (1.f / 4294967296.f); }
float rest(float v) { return v - std::floor(v); }

std::uint64_t whole(Key k) { return std::uint64_t(k.high) << 32 | k.low; }

V corner(const abi::Piece& p, std::size_t k) { return {p.corner[k][0], p.corner[k][1], p.corner[k][2]}; }
V light(const abi::Piece& p) { return {p.light[0], p.light[1], p.light[2]}; }
V facing(const abi::Piece& p) { return cross(corner(p, 1) - corner(p, 0), corner(p, 2) - corner(p, 0)); }  // twice its area long
V middle(const abi::Piece& p) { return (corner(p, 0) + corner(p, 1) + corner(p, 2)) * (1 / 3.f); }

abi::Sum of_piece(const abi::Piece& p, float times) {
  abi::Sum o{};
  const V n = facing(p), a = unit(n), m = middle(p), e = light(p);
  o.area = length(n) / 2 * times;
  for (std::size_t k = 0; k < 3; ++k) o.light[k] = e[k] * o.area, o.mid[k] = m[k], o.normal[k] = a[k], o.low[k] = 1e30f, o.high[k] = -1e30f;
  o.weight = weight_of({o.light[0], o.light[1], o.light[2]});
  constexpr std::array<std::array<std::size_t, 2>, 6> kAxes{{{0, 0}, {1, 1}, {2, 2}, {0, 1}, {0, 2}, {1, 2}}};
  for (std::size_t c = 0; c < 3; ++c) {
    const V q = corner(p, c), d = q - m;
    for (std::size_t k = 0; k < 3; ++k) o.low[k] = std::min(o.low[k], q[k]), o.high[k] = std::max(o.high[k], q[k]);
    for (std::size_t k = 0; k < 6; ++k) o.spread[k] += d[kAxes[k][0]] * d[kAxes[k][1]] / 12;
  }
  for (std::size_t k = 0; k < 6; ++k) o.normals[k] = a[kAxes[k][0]] * a[kAxes[k][1]];
  return o;
}
abi::Sum join(const abi::Sum& a, const abi::Sum& b) {
  if (!(a.weight > 0)) return b;
  if (!(b.weight > 0)) return a;
  abi::Sum o{};
  o.weight = a.weight + b.weight, o.area = a.area + b.area;
  const float p = a.weight / o.weight, q = b.weight / o.weight;
  V d;
  for (std::size_t k = 0; k < 3; ++k) {
    o.light[k] = a.light[k] + b.light[k], d[k] = b.mid[k] - a.mid[k], o.mid[k] = a.mid[k] + d[k] * q, o.normal[k] = a.normal[k] * p + b.normal[k] * q;
    o.low[k] = std::min(a.low[k], b.low[k]), o.high[k] = std::max(a.high[k], b.high[k]);
  }
  const std::array<float, 6> dd{d[0] * d[0], d[1] * d[1], d[2] * d[2], d[0] * d[1], d[0] * d[2], d[1] * d[2]};
  for (std::size_t k = 0; k < 6; ++k) o.spread[k] = a.spread[k] * p + b.spread[k] * q + dd[k] * (p * q), o.normals[k] = a.normals[k] * p + b.normals[k] * q;
  return o;
}

/// Of a stretch of so many, evenly spread ones no more than `most`: which, and for how many each stands.
struct Even {
  U first, count, looked;
  Even(U f, U n, U most) : first(f), count(n), looked(std::min(n, most)) {}
  U at(U k) const { return first + (looked == count ? k : U(std::uint64_t(k) * count / looked)); }
  float times() const { return float(count) / float(looked); }
};

struct Rays {
  eval::rays::Shape shape;
  Rays() = default;
  template <class Of>
  void add(const std::array<V, 3>& t, Of&&) {
    const U k = U(shape.points.size());
    for (const V& p : t) shape.points.push_back({p[0], p[1], p[2]});
    shape.triangles.push_back({k, k + 1, k + 2});
  }
  void ready() { shape.ready(1); }
  /// How far on the nearest one lies, of those `take` says yes to.
  template <class Take>
  float meets(const V& from, const V& way, float near, float far, Take&& take) const {
    const eval::rays::V3 o{from[0], from[1], from[2]}, d{way[0], way[1], way[2]};
    float best = 1e30f;
    eval::rays::walk(shape.tree, o, d, far, [&](U first, U count, float left) {
      for (U k = first; k < first + count; ++k) {
        const auto& s = shape.sides[k];
        if (!take(s.triangle)) continue;
        const auto p = eval::rays::cross(d, s.ac);
        const float f = 1 / eval::rays::dot(s.ab, p);
        const auto to = o - s.a;
        const float u = f * eval::rays::dot(to, p);
        if (!(u >= 0 && u <= 1)) continue;
        const auto q = eval::rays::cross(to, s.ab);
        const float v = f * eval::rays::dot(d, q), t = f * eval::rays::dot(s.ac, q);
        if (v >= 0 && u + v <= 1 && t > near && t < left) best = left = t;
      }
      return left;
    });
    return best;
  }
};

}  // namespace

float weight_of(const V& l) { return float(ir::kGlowWeights[0]) * l[0] + float(ir::kGlowWeights[1]) * l[1] + float(ir::kGlowWeights[2]) * l[2]; }

V way_of(U direction, float u, float v) {
  const float x = 2 * (float(direction % kWays) + u) / kWays - 1, y = 2 * (float(direction / kWays) + v) / kWays - 1;
  V o{x, y, 1 - std::fabs(x) - std::fabs(y)};
  if (o[2] < 0) o[0] = (1 - std::fabs(y)) * (x < 0 ? -1.f : 1.f), o[1] = (1 - std::fabs(x)) * (y < 0 ? -1.f : 1.f);
  return unit(o);
}

abi::Body resting(float side, U bits, V low, U mask) { return {{1, 0, 0, low[0], 0, 1, 0, low[1], 0, 0, 1, low[2]}, 2 / side, side, bits, mask}; }

Tree tree_of(std::span<const Key> keys, U bits, const Room& room) {
  Tree out;
  out.order.resize(keys.size());
  std::iota(out.order.begin(), out.order.end(), 0u);
  std::ranges::stable_sort(out.order, {}, [&](U k) { return whole(keys[k]); });
  for (const U k : out.order) out.keys.push_back(keys[k]);
  auto& h = out.head;
  h.room = room.cells, h.leaf_room = room.leaves, h.root = ~0u;
  while (h.items < out.keys.size() && whole(out.keys[h.items]) != ~std::uint64_t(0)) ++h.items;
  if (!h.items) return out;
  const auto runs = [&](U shift) {
    U n = 1;
    for (U k = 1; k < h.items; ++k) n += whole(out.keys[k]) >> shift != whole(out.keys[k - 1]) >> shift;
    return n;
  };
  while (h.growth + 1 < cells::kGrowths && (runs(3 * h.growth) > room.leaves || runs(3 * h.growth + 3) > room.cells)) ++h.growth;
  const U leaf = 3 * h.growth, cell = leaf + 3;
  for (U k = 0; k < h.items; ++k) {
    const std::uint64_t now = whole(out.keys[k]);
    if (!k || now >> cell != whole(out.keys[k - 1]) >> cell) {
      const std::uint64_t name = now >> cell;
      out.cells.push_back({U(out.leaves.size()), 0, 3 * bits < 64 ? U(now >> 3 * bits) : 0, hash(U(name) ^ hash(U(name >> 32) + 32 * cell))});
    }
    if (!k || now >> leaf != whole(out.keys[k - 1]) >> leaf) out.leaves.push_back({k, 0, U(out.cells.size() - 1)}), ++out.cells.back().count;
    ++out.leaves.back().count;
  }
  h.leaves = U(out.leaves.size()), h.cells = U(out.cells.size()), h.pairs = h.cells - 1;
  if (h.cells > room.cells || h.leaves > room.leaves) throw std::invalid_argument("glow: more cells than there is room for at any size");
  // The pairs, as the kernels number them: pair k begins or ends at cell k, and splits where the keys' first difference lies.
  const auto of = [&](U k) { return whole(out.keys[out.leaves[out.cells[k].first].first]) >> cell; };
  const auto shared = [&](std::int64_t a, std::int64_t b) { return b < 0 || b >= std::int64_t(h.cells) ? -1 : std::countl_zero(of(U(a)) ^ of(U(b))); };
  for (std::int64_t k = 0; k < std::int64_t(h.pairs); ++k) {
    const int way = shared(k, k + 1) > shared(k, k - 1) ? 1 : -1, least = shared(k, k - way);
    std::int64_t reach = 2;
    while (shared(k, k + reach * way) > least) reach *= 2;
    std::int64_t l = 0;
    for (std::int64_t t = reach / 2; t > 0; t /= 2)
      if (shared(k, k + (l + t) * way) > least) l += t;
    const std::int64_t end = k + l * way, first = std::min(k, end), last = std::max(k, end);
    const int all = shared(first, last);
    std::int64_t split = first, step = last - first;
    do {
      step = (step + 1) / 2;
      if (split + step < last && shared(first, split + step) > all) split += step;
    } while (step > 1);
    out.pairs.push_back({split == first ? out.number_of_cell(U(split)) : U(split), split + 1 == last ? out.number_of_cell(U(last)) : U(split + 1), U(first), U(last)});
  }
  h.root = h.pairs ? 0 : out.number_of_cell(0);
  return out;
}

std::vector<Key> keys_of(std::span<const Triangle> triangles, std::span<const abi::Body> bodies, Glowing& out) {
  U bits = 8;  // shining.cpp's
  for (const abi::Body& b : bodies) bits = std::max(bits, b.bits);
  std::vector<Key> keys;
  for (const Triangle& t : triangles) {
    const abi::Body& b = bodies[t.body];
    const ir::GlowCut cut(t.corner[0], t.corner[1], t.corner[2], b.side);
    for (U row = 0; row < cut.rows; ++row)
      for (U k = 0; k < cut.pieces(row); ++k)
        for (int side = 0; side < (t.both ? 2 : 1); ++side) {
          auto q = cut.piece(row, k);
          if (side) std::swap(q[1], q[2]);
          abi::Piece p{};
          std::uint64_t where = 0;
          std::array<U, 3> at;
          for (std::size_t c = 0; c < 3; ++c) at[c] = ir::glow_step((q[0][c] + q[1][c] + q[2][c]) * (1 / 3.f) * b.per_half, b.bits);
          for (U bit = b.bits; bit-- > 0;)
            for (std::size_t c = 3; c-- > 0;) where = where << 1 | (at[c] >> bit & 1);
          where |= std::uint64_t(t.body) << 3 * bits;
          for (std::size_t c = 0; c < 3; ++c)
            for (std::size_t r = 0; r < 3; ++r) p.corner[c][r] = b.place[4 * r] * q[c][0] + b.place[4 * r + 1] * q[c][1] + b.place[4 * r + 2] * q[c][2] + b.place[4 * r + 3];
          std::copy(t.light.begin(), t.light.end(), p.light);
          if (!(weight_of(t.light) > 0) || !(length(facing(p)) > 0)) where = ~std::uint64_t(0);
          out.pieces.push_back(p), out.body.push_back(t.body), keys.push_back({U(where), U(where >> 32)});
        }
  }
  return keys;
}

Glowing glowing(std::span<const Triangle> triangles, std::span<const abi::Body> bodies, std::span<const std::array<V, 3>> others, const Room& room, U rays) {
  Glowing out;
  U bits = 8;  // shining.cpp's
  for (const abi::Body& b : bodies) bits = std::max(bits, b.bits);
  out.tree = tree_of(keys_of(triangles, bodies, out), bits, room);
  const Tree& tree = out.tree;
  const auto& h = tree.head;
  const auto piece = [&](U k) -> const abi::Piece& { return out.pieces[tree.order[k]]; };

  out.sums.resize(2 * std::size_t(room.cells) + h.leaves);
  for (U k = 0; k < h.leaves; ++k) {
    const Even of(tree.leaves[k].first, tree.leaves[k].count, kMostSummed);
    abi::Sum sum{};
    for (U j = 0; j < of.looked; ++j) sum = join(sum, of_piece(piece(of.at(j)), of.times()));
    out.sums[tree.number_of_leaf(k)] = sum;
  }
  for (U k = 0; k < h.cells; ++k) {
    abi::Sum sum{};
    for (U j = 0; j < tree.cells[k].count; ++j) sum = join(sum, out.sums[tree.number_of_leaf(tree.cells[k].first + j)]);
    out.sums[tree.number_of_cell(k)] = sum;
  }
  const std::function<const abi::Sum&(U)> up = [&](U k) -> const abi::Sum& {
    if (k < room.cells) out.sums[k] = join(up(tree.pairs[k].left), up(tree.pairs[k].right));
    return out.sums[k];
  };
  if (h.items) up(h.root);

  // The maps. What a body's own bit names is in the way however far off it is, all else only close by.
  Rays world;
  std::vector<U> mask;
  for (std::size_t k = 0; k < out.pieces.size(); ++k) {
    const abi::Piece& p = out.pieces[k];
    world.add({corner(p, 0), corner(p, 1), corner(p, 2)}, 0), mask.push_back(bodies[out.body[k]].mask);
  }
  for (const auto& t : others) world.add(t, 0), mask.push_back(1);
  world.ready();
  Maps& m = out.maps;
  const std::size_t all = std::size_t(h.cells + h.pairs) * kDirections;
  m.sends.resize(all), m.hidden.resize(all), m.running.resize((std::size_t(h.cells) + 1) * kDirections);
  m.kept.resize(std::size_t(h.cells) * kDirections), m.many.resize(std::size_t(h.cells) * kDirections);
  for (U c = 0; c < h.cells; ++c) {
    const auto& cell = tree.cells[c];
    const U first = tree.leaves[cell.first].first, last = tree.leaves[cell.first + cell.count - 1].first + tree.leaves[cell.first + cell.count - 1].count;
    const Even of(first, last - first, kMostPicked);
    const abi::Body& body = bodies[cell.body];
    const float lift = body.side / 400, near = body.side / 2;
    for (U d = 0; d < kDirections; ++d) {
      const std::size_t at = std::size_t(c) * kDirections + d;
      const V mid = way_of(d);
      const auto shows = [&](const abi::Piece& p) { return light(p) * (std::max(dot(facing(p), mid), 0.f) / 2 * of.times()); };
      V sum{};
      for (U j = 0; j < of.looked; ++j) sum = sum + shows(piece(of.at(j)));
      const float whole_ = weight_of(sum);
      if (!(whole_ > 0)) continue;
      const float turn = radical(hash(d) ^ 0x55u);
      float open = 0, back = 0, far = 0, up_to = weight_of(shows(piece(of.at(0))));
      std::vector<V> out_there, behind;
      for (U r = 0, j = 0; r < rays; ++r) {
        const float want = (float(r) + turn) / float(rays) * whole_;
        while (up_to <= want && j + 1 < of.looked) up_to += weight_of(shows(piece(of.at(++j))));
        const abi::Piece& p = piece(of.at(j));
        const V n = unit(facing(p));
        V to = way_of(d, rest(float(r) * .7548777f + radical(d)), rest(float(r) * .5698403f + radical(hash(d))));
        if (dot(n, to) < .02f) to = mid;
        const V from = middle(p) + n * lift;
        if (world.meets(from, to, lift, near, [&](U t) { return (mask[t] & body.mask) == 0; }) < 1e29f) continue;
        const float hit = world.meets(from, to, lift, 4 * body.side, [&](U t) { return (mask[t] & body.mask) != 0; });
        if (hit < 1e29f) back += 1, far += hit, behind.push_back(from); else open += 1, out_there.push_back(from);
      }
      const auto& from = out_there.empty() ? behind : out_there;
      const U keep = std::min<U>(U(from.size()), kKept);
      for (U k = 0; k < keep; ++k) m.kept[at][k] = from[std::size_t(k) * from.size() / keep];
      m.many[at] = std::uint8_t(keep);
      const float each = whole_ / float(rays);
      m.sends[at] = {sum[0] * open / float(rays), sum[1] * open / float(rays), sum[2] * open / float(rays), back * each}, m.hidden[at] = far * each;
    }
  }
  for (U d = 0; d < kDirections; ++d) {
    float sum = 0;
    for (U c = 0; c < h.cells; ++c) {
      const std::size_t at = std::size_t(c) * kDirections + d;
      const auto& s = m.sends[at];
      sum += m.many[at] ? weight_of({s[0], s[1], s[2]}) + 1e-3f * s[3] : 0;
      m.running[std::size_t(d) * (h.cells + 1) + c + 1] = sum;
    }
  }
  for (U k = 0; k < h.pairs; ++k)
    for (U d = 0; d < kDirections; ++d) {
      const std::size_t to = std::size_t(h.cells + k) * kDirections + d;
      for (U c = tree.pairs[k].first; c <= tree.pairs[k].last; ++c) {
        const std::size_t from = std::size_t(c) * kDirections + d;
        for (std::size_t j = 0; j < 4; ++j) m.sends[to][j] += m.sends[from][j];
        m.hidden[to] += m.hidden[from];
      }
    }
  return out;
}

}  // namespace palladion::render::glow::testing
