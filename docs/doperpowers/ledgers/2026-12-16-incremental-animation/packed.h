#pragma once
#include "palladion/render/tier0/resolve.h"

namespace packed {
using namespace palladion::render::tier0;

// Similar to the finished_tiles CPU experiment (ed68bad50), except the
// commands are resident and shared. Resolve complete original wide tiles
// in a single column. No resampling; padding outside ragged edges ignored.
inline void pack(StripBuffer& s, const std::vector<unsigned>& ids, ThreadPool& pool, Overlay& out) {
  StripBuffer batch;
  batch.width = batch.wide_w = s.wide_w;
  batch.height = kTileRows * int(ids.size());
  batch.tiles_x = 1;
  batch.tiles_y = int(ids.size());
  batch.sample_bits = s.sample_bits;
  batch.tiles.reserve(ids.size() * kTileWords);
  for (auto i : ids) {
    auto h = s.tiles.data() + kTileWords * i;
    batch.tiles.insert(batch.tiles.end(), h, h + kTileWords);
  }
  batch.commands.swap(s.commands);
  batch.data.swap(s.data);
  batch.paints.swap(s.paints);
  resolve(batch, pool, out);
  batch.commands.swap(s.commands);
  batch.data.swap(s.data);
  batch.paints.swap(s.paints);
}

inline std::vector<unsigned> occupied(const StripBuffer& s) {
  std::vector<unsigned> ids;
  for (unsigned i = 0; i < s.tiles.size() / kTileWords; ++i)
    if (s.tiles[i * kTileWords + 1]) ids.push_back(i);
  return ids;
}
}  // namespace packed
