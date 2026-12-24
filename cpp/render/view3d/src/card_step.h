// The pictures of a frame's cards (card_pictures.h) in the passes of a node that draws views: the records that the kernels
// find them by (shaders/view3d/card_picture.slang), and the sorting of their tiles into runs, which the raster draws, and
// bins, which the resolve reads. engine.view3d has them among its other records, engine.shutter by themselves.
#pragma once
#include <cstdint>
#include <span>

#include "palladion/graph/exec.h"
#include "palladion/render/view3d/card_pictures.h"

namespace palladion::render::view3d::card_step {
using U = std::uint32_t;
using Bytes = std::uint64_t;

inline constexpr U kMostSorts = 4096;  // dispatches of the pass that sorts: one for each part in view

/// A record a card and the words of their places. `draws`: the scene's before its cards; `margin`: the view's own, which is
/// not above the pictures'; `ids`: by draw, the number that its opaque tiles are drawn with, or none; `products`: of the
/// addresses after abi::Shaded, those before the pictures'.
Bytes record_bytes(const CardPictures::View&);
void put_records(const CardPictures&, U view, U draws, U margin, std::span<const U> ids, U products, std::byte* to);

/// A slot of a view of this size on the GPU: the bins and, from runs_offset on, the runs.
Bytes bin_bytes(const CardPictures::View&, U width, U height), runs_offset(const CardPictures::View&, U width, U height);
Bytes run_bytes(const CardPictures::View&, U width, U height);
void record_sort(gpu::PassEncoder&, gpu::Pipeline*, const CardPictures::View&, Bytes shaded, Bytes bins, U width, U height);

/// What follows the pictures' addresses: the indirect draw of the runs, and what the walk of the bins needs.
inline constexpr U kDrawBytes = 32;
std::array<Bytes, 4> draw_words(const CardPictures&, U view);

/// Draws a view's opaque tiles into raster_step's raster of light and draws' codes, or under its nearest draws. `draw_use`:
/// the pass's use, for the indirect draw, of the slot with abi::Shaded, in which the draw begins `at` bytes in.
void draw_tiles(gpu::PassEncoder&, gpu::Pipeline*, Bytes step, Bytes records, Bytes shaded, Bytes runs, Bytes cards, Bytes nearest, U draw_use, Bytes at);

/// Writes addresses into a slot (addresses.slang), a dispatch for every few.
class Addresses {
 public:
  Addresses(gpu::PassEncoder& e, gpu::Pipeline* p, Bytes to) : e_(e), p_(p), to_(to) {}
  void put(Bytes address);
  void send();  // the last
 private:
  gpu::PassEncoder& e_;
  gpu::Pipeline* p_;
  Bytes to_, at_[14];
  U first_ = 0, count_ = 0;
};

}  // namespace palladion::render::view3d::card_step
