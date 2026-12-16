// Direct, serial row-to-override assembly in the offline replay.
#include <chrono>
#include "coverage.h"
#include "rows.h"

namespace palladion::direct_rows {
// Exact source slice through prepare(), extracted in the build tree.
// No production object, dependency or target sees this internal type.
#include "pq-rows.inc"

LocalRows::LocalRows(ThreadPool& p) : impl(new Impl(p)) {}
LocalRows::~LocalRows() { delete impl; }

size_t LocalRows::workspace() const {
  auto bytes = [](const auto& v) { return v.capacity()*sizeof(v.front()); };
  const auto& z = *impl;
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

StripBuffer LocalRows::assemble(const Plan& plan, Rows& stats) {
  require(plan.route == Route::Local, "not a local plan");
  return assemble(plan.selected,plan.dirty,stats,&plan.columns);
}

StripBuffer LocalRows::assemble(const DisplayList& list, const std::vector<unsigned>& dirty, Rows& stats,
                                const std::vector<uint64_t>* columns) {
  auto& z = *impl;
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
  // A Worker subset can contain inactive records. Derive masks in the
  // builder's actual active order from the control bounds flatten already
  // computed. No extra path walk, correspondence or retained geometry.
  std::vector<uint64_t> derived;
  if (!columns) {
    derived.reserve(z.n_items);
    for (size_t i=0; i<z.n_items; ++i) {
      const auto& b = z.items[i].bb;
      uint64_t mask = ~uint64_t(0);
      if (!b.empty() && b.x0 >= -16384 && b.x1 <= 16384 && b.y0 >= -16384 && b.y1 <= 16384) {
        auto column = [&](float x) { return std::clamp(int(std::floor(x/64)),0,list.width/64); };
        mask = Outline::mask(column(b.x0-1),column(b.x1+1+64));
      }
      derived.push_back(mask);
    }
    columns = &derived;
  }
  require(palette.paints.size() == columns->size(), "active slots");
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
    std::erase_if(active, [&](int i) { return !((*columns)[i] & mask); });
    ++stats.strips;
    stats.sweeps += active.size();
    z.process_row(int(r), z.scratch.front(), row);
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
      append_tile(patch, slots, h, row.cmds, row.data, palette.paints);
    }
  }
  stats.grid = patch.tiles.size()/4;
  stats.temp = 4*(row.cmds.capacity()+row.data.capacity()+slots.capacity()) +
               sizeof(RowOut::Entry)*row.entries.capacity() + sizeof(Paint)*palette.paints.capacity() +
               sizeof(uint64_t)*derived.capacity();
  return patch;
}
}  // namespace palladion::direct_rows
