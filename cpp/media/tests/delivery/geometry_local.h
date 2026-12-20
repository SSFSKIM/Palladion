// Private 64x4 delivery adapter. Only bounds and append_tile from
// 49a29556d:perf/c11/pq_incremental/plan.h, and selected-list assembly
// from rows.cpp there. Reuse the existing SHA-guarded Tier 0 sweep slice
// (motion.cmake). Optional motion ownership/contact spans remain empty.
// No paint, path, header, or strip pointer persists across requests.
#pragma once
#include <chrono>
#include <span>
#include "coverage.h"
#include "palladion/render/tier0/resolve.h"

namespace palladion::render::tier0::lift {
#include "motion-sweep.inc"

inline void require(bool ok, const std::string& message) {
  if (!ok) throw std::runtime_error(message);
}

struct Box {
  int l, t, r, b;  // half open, in wide tiles
  bool hits(Box o) const {
    return std::max(l, o.l) < std::min(r, o.r) && std::max(t, o.t) < std::min(b, o.b);
  }
};

inline Box bounds(const Draw& d, Box limit, int width) {
  if (!d.color[3] || d.path->empty()) return {};
  curve::Bounds b;
  for (auto q : d.path->points()) {
    auto p = d.transform.apply(q);
    if (!(std::abs(p.x) <= 16384 && std::abs(p.y) <= 16384)) return limit;
    b.add(p.x, p.y);
  }
  // Bucket y range is the builder's own control bounds. In x, allow a
  // full pixel for rounded vertices, piece interpolation and j0/j1 guards.
  // See 2c38c9eb6 geometry.md for the range restriction and the closed-winding argument.
  auto edge = [](float v, int n, int last) {
    return std::clamp(int(std::floor(v / n)), 0, last);
  };
  return {edge(b.x0 - 1, width, limit.r), edge(b.y0, 4, limit.b),
          edge(b.x1 + 1 + width, width, limit.r), edge(b.y1 + 4, 4, limit.b)};
}

inline void append_tile(StripBuffer& b, std::vector<unsigned>& slots, const uint32_t* h,
                        const std::vector<uint32_t>& commands, const std::vector<uint32_t>& data,
                        const std::vector<Paint>& paints) {
  unsigned i = unsigned(b.tiles.size()/4);
  b.tiles.insert(b.tiles.end(), {unsigned(b.commands.size() / 2), h[1], 0, h[3]});
  (h[3] ? b.complex : b.simple).push_back(i);
  for (unsigned j = h[0]; j < h[0] + h[1]; ++j) {
    unsigned c = commands[2*j], p = c >> 16, op = c & 15u;
    auto& local = slots.at(p);
    if (local == ~0u) {
      local = unsigned(b.paints.size());
      b.paints.push_back(paints.at(p));
    }
    b.commands.push_back((local << 16) | (c & 65535u));
    b.commands.push_back(op == kOpFill ? 0 : unsigned(b.data.size()));
    if (op != kOpFill) {
      require(op == kOpAlpha || op == kOpMask, "unknown op");
      unsigned n = (1 + ((c >> 10) & 63u) - ((c >> 4) & 63u)) * (op == kOpMask ? 8 : 2);
      size_t off = h[2] + commands[2*j+1];
      require(off + n <= data.size(), "command data");
      b.data.insert(b.data.end(), data.begin() + off, data.begin() + off + n);
    }
  }
}


struct Rows {
  size_t grid=0, strips=0, sweeps=0, total_sweeps=0, emitted=0, temp=0;
  size_t clears=0, emitted_bytes=0;
};

struct LocalRows {
  MotionEngine engine;
  explicit LocalRows(ThreadPool& p) : engine(p) {}
  size_t workspace() const;
  StripBuffer assemble(const DisplayList&, const std::vector<unsigned>& dirty, Rows&);
};

size_t LocalRows::workspace() const {
  auto bytes = [](const auto& v) { return v.capacity()*sizeof(v.front()); };
  const auto& z = engine;
  size_t n = sizeof(z)+bytes(z.items)+bytes(z.row_items)+bytes(z.scratch);
  for (auto& item : z.items)
    n += bytes(item.segs)+bytes(item.contours)+bytes(item.bucket_off)+bytes(item.bucket);
  for (auto& row : z.row_items) n += bytes(row);
  for (auto& s : z.scratch) {
    n += bytes(s.pieces)+bytes(s.ranges)+bytes(s.deltas)+bytes(s.pt)+bytes(s.tiles)+
         bytes(s.spans)+bytes(s.counts)+bytes(s.wt_cmds);
    for (auto& v : s.wt_cmds) n += bytes(v);
  }
  return n;
}

StripBuffer LocalRows::assemble(const DisplayList& list, const std::vector<unsigned>& dirty, Rows& stats) {
  auto& z = engine;
  require(!dirty.empty() && list.width % 64 == 0 &&
          list.height % 4 == 0 && list.width <= 3840, "local survey domain");
  auto& pattern = standard_pattern();
  z.set_pattern(pattern);
  z.cfg = {};
  z.ww = 64;
  z.WA = z.W = list.width;
  z.HA = z.H = list.height;
  StripBuffer palette, patch;
  z.prepare(list, palette);
  z.flatten_all();
  // A selected list can contain inactive records. Derive masks in the
  // builder's actual active order from the control bounds flatten already
  // computed. No extra path walk, correspondence or retained geometry.
  std::vector<uint64_t> columns;
  columns.reserve(z.n_items);
  for (size_t i=0; i<z.n_items; ++i) {
    const auto& b = z.items[i].bb;
    uint64_t mask = ~uint64_t(0);
    if (!b.empty() && b.x0 >= -16384 && b.x1 <= 16384 && b.y0 >= -16384 && b.y1 <= 16384) {
      auto column = [&](float x) { return std::clamp(int(std::floor(x/64)),0,list.width/64); };
      mask = (uint64_t(1)<<column(b.x1+1+64)) - (uint64_t(1)<<column(b.x0-1));
    }
    columns.push_back(mask);
  }
  require(palette.paints.size() == columns.size(), "active slots");
  z.bucket_all();
  for (size_t i=0; i<z.n_items; ++i) patch.stats.segments += z.items[i].segs.size();
  for (auto& row : z.row_items) stats.total_sweeps += row.size();

  // Only the CPU origin map knows where these cells came from.
  patch.width = 64;
  patch.height = 4*int(dirty.size());
  patch.tiles_x = 1;
  patch.tiles_y = int(dirty.size());
  patch.positions = pattern.positions;
  for (int j=0; j<4; ++j) patch.sample_bits |= uint32_t(pattern.bits[j]) << (8*j);
  patch.tiles.reserve(4*dirty.size());
  std::vector<unsigned> slots(palette.paints.size(), ~0u);
  if (z.scratch.empty()) z.scratch.resize(1);
  RowOut row;
  unsigned nx = list.width/64;
  for (size_t k=0; k<dirty.size();) {
    unsigned r = dirty[k]/nx;
    uint64_t mask = 0;
    size_t end = k;
    while (end < dirty.size() && dirty[end]/nx == r)
      mask |= uint64_t(1) << (dirty[end++]%nx);

    // Remove only whole draw-rows, never pieces. Keep all lateral winding
    // contributors of any draw whose box can reach a requested cell.
    auto& active = z.row_items.at(r);
    std::erase_if(active, [&](int i) { return !(columns[i] & mask); });
    ++stats.strips;
    stats.sweeps += active.size();
    z.process_row(int(r), z.scratch.front(), row);
    require(!row.gap_violations,"gap violation");
    stats.emitted_bytes += 4*(row.cmds.size()+row.data.size());
    stats.emitted += row.cmds.size()/2;
    auto entry = row.entries.begin();
    for (; k<end; ++k) {
      int col = int(dirty[k]%nx);
      while (entry != row.entries.end() && entry->wt < col) ++entry;
      uint32_t h[4]{};  // explicit clear
      if (entry != row.entries.end() && entry->wt == col) {
        h[0] = entry->start;
        h[1] = entry->count;
        h[3] = entry->complex;
      }
      stats.clears += !h[1];
      append_tile(patch, slots, h, row.cmds, row.data, palette.paints);
    }
  }
  stats.grid = patch.tiles.size()/4;
  stats.temp = 4*(row.cmds.capacity()+row.data.capacity()+slots.capacity()) +
               sizeof(RowOut::Entry)*row.entries.capacity() + sizeof(Paint)*palette.paints.capacity() +
               sizeof(uint64_t)*columns.capacity();
  return patch;
}

} // namespace palladion::render::tier0::lift
