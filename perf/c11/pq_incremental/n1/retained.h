// Private CPU interface. Fixed 1920x1080, Hybrid64, width 64, standard samples.
#pragma once
#include <bit>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/scene/description.h"

namespace palladion::pq::retained {

// Pass by value. A compact raster changes only tiles and dimensions on its
// own view. Use paint(rank), NOT program.paints. columns is unpruned: bit j
// covers the jth eight columns of the original 64x4 tile, independent of role.
struct View {
  const render::tier0::StripBuffer& program;
  const std::vector<uint32_t>& commands;
  const std::vector<uint32_t>& data;
  std::span<const render::tier0::Paint> paints;
  std::span<const uint8_t> columns;
  std::span<const uint32_t> tiles;
  int width, height, wide_w, tiles_x, tiles_y;
  uint32_t sample_bits;
  std::shared_ptr<const void> temporary; // owns only a bypass result
  // Optional tight 8x4 atlas, one source per output row of tiles:
  // eight times the original 64-wide tile ID plus its column group.
  std::span<const uint32_t> pages{};
  // Optional row-major pixel masks, one per selected 8x4 page.
  std::span<const uint32_t> lanes{};
  // Only gathered later poses override the base palette. Global edit
  // ordinals fill the Producer's recycled palette before spilling.
  struct Block { uint32_t first, bits; };
  std::span<const Block> blocks{};
  std::span<const render::tier0::Paint> recycled{}, spill{};
  // Alternative direct path. Offsets are one-based within this pose's
  // rebased edit stream. Zero inherits the opening, even for rank zero.
  std::span<const uint16_t> offsets{};
  // Nonzero slot, from this view's offsets row. Views of this exposure
  // sharing that row share slot numbers but not payload addresses.
  const render::tier0::Paint& paint_by_slot(uint16_t slot) const {
    const size_t i=slot-1;
    return i<recycled.size() ? recycled[i] : spill[i-recycled.size()];
  }
  const render::tier0::Paint& paint(uint32_t rank) const {
    if (!offsets.empty()) {
      const auto slot=offsets[rank];
      if (slot) return paint_by_slot(slot);
    } else if (!blocks.empty()) {
      const auto [first,bits]=blocks[rank/32];
      const auto bit=1u<<(rank%32);
      if (bits&bit) {
        const size_t i=first+std::popcount(bits&(bit-1));
        return i<recycled.size() ? recycled[i] : spill[i-recycled.size()];
      }
    }
    return paints[rank];
  }
};

// Same CPU resolve body as Tier0. For a compact view, substitute a subset
// of the original headers, width=64, tiles_x=1, height=4*tiles_y.
void resolve(const View&, render::tier0::ThreadPool&, render::tier0::Overlay&);

enum class Result { Installed, Hit, Shorter, Oversize, Failed };
struct Cost {
  // A failed attempt still reports its actual fetches and the intact donor.
  Result result=Result::Failed;
  size_t fetches=0, retained_bytes=0, output_bytes=0, temporary_bytes=0;
};

class Producer {
 public:
  static constexpr size_t default_limit=8u<<20;

  // One serial owner with one immutable package resolver. The pool outlives
  // this instance. No cached description, Draw2, borrowed path or buckets.
  Producer(render::tier0::ThreadPool&, render::tier0::PathResource, size_t limit=default_limit);
  ~Producer();

  // Validated Direct Resource fills only. Consume before the next build
  // (even if that build throws) or producer destruction. No async borrowing.
  View build(const scene::FrameDescription&, size_t step);
  const Cost& last() const { return cost; }

  // Serial handoff after consuming an installed/hit palette. Its old
  // contents expire; the program and positive-list indices remain pinned
  // until the next build, which must rebind every rank on a hit.
  struct Slots {
    std::span<const uint32_t> sources;
    std::span<render::tier0::Paint> storage;
  };
  Slots recycle();

 private:
  struct Entry;
  bool bind(const scene::OverlayStep&);
  render::tier0::ThreadPool& pool;
  render::tier0::PathResource fetch;
  const size_t limit;
  std::unique_ptr<const Entry> resident;
  std::vector<render::tier0::Paint> palette;
  Cost cost;
};
}  // namespace palladion::pq::retained
