// Never called by admission. Compare every resolve input modulo only
// packing offsets and paint slot numbers. A key hold has no ID claim.
#pragma once
#include "plan.h"

namespace palladion::pq {
inline bool equal_tile(const StripBuffer& a, unsigned i, const StripBuffer& b, unsigned k, bool ids) {
  auto h = a.tiles.data() + 4*i;
  auto g = b.tiles.data() + 4*k;
  if (h[1] != g[1] || h[3] != g[3]) return false;
  for (unsigned j = 0; j < h[1]; ++j) {
    auto x = a.commands.data() + 2*(h[0]+j);
    auto y = b.commands.data() + 2*(g[0]+j);
    if (uint16_t(*x) != uint16_t(*y)) return false;
    auto p = a.paints.at(*x >> 16), q = b.paints.at(*y >> 16);
    if (!ids) p.entity = q.entity;
    if (p != q) return false;
    unsigned op = *x & 15;
    if (op == kOpFill) continue;
    unsigned words = (op == kOpAlpha ? 2 : 8) * (1 + ((*x >> 10)&63) - ((*x >> 4)&63));
    size_t v = h[2] + x[1], w = g[2] + y[1];
    require(v+words <= a.data.size() && w+words <= b.data.size(), "short payload");
    if (std::memcmp(a.data.data()+v, b.data.data()+w, 4*words)) return false;
  }
  return true;
}

inline void verify(const StripBuffer& fresh, const StripBuffer& base, const StripBuffer& patch,
                   const Rank* rank, bool ids, ThreadPool& pool, bool pixels) {
  require(fresh.width == base.width && fresh.height == base.height && fresh.wide_w == 64 &&
          base.wide_w == 64 && fresh.tiles.size() == base.tiles.size(), "bad grid");
  auto config = [&](const StripBuffer& s) {
    require(s.mode == fresh.mode && s.sample_bits == fresh.sample_bits &&
            s.positions == fresh.positions && s.wide_w == 64, "resolve config");
  };
  config(base);
  if (rank) config(patch);
  Overlay f, b, p;
  if (pixels) {
    resolve(fresh, pool, f);
    resolve(base, pool, b);
    if (rank) resolve(patch, pool, p);
  }
  for (unsigned i = 0; i < fresh.tiles.size()/4; ++i) {
    int k = rank ? rank->find(i) : -1;
    if (!equal_tile(fresh, i, k < 0 ? base : patch, k < 0 ? i : unsigned(k), ids))
      throw std::runtime_error("fresh command mismatch at tile " + std::to_string(i));
    if (!pixels) continue;
    const auto& o = k < 0 ? b : p;
    for (int r = 0; r < 4; ++r) {
      size_t u = (4*(i/fresh.tiles_x)+r)*fresh.width + 64*(i%fresh.tiles_x);
      size_t v = k < 0 ? u : 64*(4*k+r);
      if (std::memcmp(f.rgba.data()+4*u, o.rgba.data()+4*v, 64*16) ||
          std::memcmp(f.alpha_at.data()+4*u, o.alpha_at.data()+4*v, 64*16) ||
          (ids && std::memcmp(f.entity.data()+u, o.entity.data()+v, 64*4)))
        throw std::runtime_error("fresh pixel mismatch at tile " + std::to_string(i));
    }
  }
}
}  // namespace palladion::pq
