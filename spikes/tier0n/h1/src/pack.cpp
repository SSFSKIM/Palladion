#include "pack.h"

#include <cstring>

namespace tier0n::h1 {

void Packer::plan(const FrameGeom& g, t0::ThreadPool* pool) {
  const size_t n = g.items.size();
  item_rows.assign(n + 1, 0);
  item_far.assign(n + 1, 0);
  auto count = [&](int i, int) {
    uint32_t rows = 0, far = 0;
    int last = -1;
    for (uint32_t k = g.item_begin[size_t(i)]; k < g.item_begin[size_t(i) + 1]; ++k) {
      const Piece& p = g.pieces[k];
      if (p.y >= g.H) continue;
      if (p.y != last) {
        ++rows;
        last = p.y;
      }
      far += !p.near;
    }
    item_rows[size_t(i) + 1] = rows;
    item_far[size_t(i) + 1] = far;
  };
  if (pool) pool->parallel_for(int(n), count);
  else
    for (size_t i = 0; i < n; ++i) count(int(i), 0);
  for (size_t i = 0; i < n; ++i) {
    item_rows[i + 1] += item_rows[i];
    item_far[i + 1] += item_far[i];
  }
  tile_slot.assign(g.complex4.size(), ~0u);
  uint32_t slots = 0;
  for (size_t k = 0; k < g.complex4.size(); ++k)
    if (g.complex4[k]) tile_slot[k] = slots++;
  sizes.rows = item_rows[n];
  sizes.pieces = uint32_t(g.pieces.size());
  sizes.far = item_far[n];
  sizes.paints = uint32_t(g.paints.size());
  sizes.slots = slots;
}

namespace {
void paint_words(const FrameGeom& g, size_t i, uint32_t* pw) {
  const t0::Paint& p = g.paints[i];
  pw[0] = p.flags;
  pw[1] = p.entity;
  pw[2] = uint32_t(g.items[i].rule);
  pw[3] = g.item_planes[i];
  std::memcpy(pw + 4, p.color, 16);
  std::memcpy(pw + 8, p.fixed, 16);
}
}  // namespace

void Packer::write_paints(const FrameGeom& g, uint32_t* paints) const {
  for (size_t i = 0; i < g.paints.size(); ++i) paint_words(g, i, paints + 12 * i);
}

void Packer::write(const FrameGeom& g, uint32_t* rows, uint32_t* pieces, double* far, uint32_t* paints,
                   t0::ThreadPool* pool) const {
  const size_t n = g.items.size();
  auto one = [&](int ii, int) {
    const size_t i = size_t(ii);
    paint_words(g, i, paints + 12 * i);
    uint32_t r = item_rows[i], f = item_far[i];
    int last = -1;
    uint32_t* rr = nullptr;
    for (uint32_t k = g.item_begin[i]; k < g.item_begin[i + 1]; ++k) {
      const Piece& q = g.pieces[k];
      if (q.y >= g.H) continue;
      if (q.y != last) {
        rr = rows + 8 * size_t(r++);
        rr[0] = uint32_t(i);
        rr[1] = uint32_t(q.y);
        rr[2] = uint32_t(std::max(q.j0, 0)) | (uint32_t(g.right[k]) << 16);
        rr[3] = k;
        rr[4] = 0;
        rr[5] = rr[6] = rr[7] = 0;
        last = q.y;
      }
      uint32_t x0 = rr[2] & 0xFFFFu;
      if (uint32_t(std::max(q.j0, 0)) < x0) rr[2] = (rr[2] & 0xFFFF0000u) | uint32_t(std::max(q.j0, 0));
      ++rr[4];
      uint32_t* w = pieces + 8 * size_t(k);
      w[0] = uint32_t(q.j0 + 1) | (uint32_t(q.j1 + 1) << 16);
      w[1] = uint32_t(q.k0) | (uint32_t(q.k1) << 8) | (uint32_t(q.dir > 0) << 16) | (uint32_t(q.near) << 17);
      std::memcpy(&w[2], &q.la, 4);
      std::memcpy(&w[3], &q.x0f, 4);
      std::memcpy(&w[4], &q.slopef, 4);
      if (!q.near) {
        far[2 * size_t(f)] = q.x0;
        far[2 * size_t(f) + 1] = q.slope;
        w[5] = f++;
      } else {
        w[5] = 0;
      }
      w[6] = w[7] = 0;
    }
  };
  if (pool) pool->parallel_for(int(n), one);
  else
    for (size_t i = 0; i < n; ++i) one(int(i), 0);
}

}  // namespace tier0n::h1
