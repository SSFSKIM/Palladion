// What a paint does all over a tile: a picture of a table with nothing around it, or a pool of light in the dark, paints
// nothing in most tiles of the frame, and the picture hides all that lies below where it is opaque. Each tile is told so
// before anything is drawn, so that it is drawn without what doesn't show. A tile is named only where every pixel's colour is
// exactly that. What is left out takes its edges with it: a pixel where another draw's edge is then the only one has that
// one's exact area and not its samples (record.h). So what a tile is told depends on the paint and the tile alone, and never
// on what a store happens to hold.
#pragma once
#include <array>
#include <memory>
#include <optional>
#include <vector>

#include "palladion/render/coverage2d/paint.h"

namespace palladion::render::coverage2d {

enum class InTile : uint32_t {  // two bits, which the fold reads (bin_layout.h, G2_TILED)
  Some,
  Nothing,  // no pixel has a colour
  Whole,    // it blends normally, and every pixel's alpha is one
};

// How the alphas of a picture lie: by blocks of its pixels, each 8 wide and high, then of twice as many, up to one block.
class AlphaMap {
 public:
  // An alpha in the block isn't 0; isn't one; and the same of each block 8 wide and high in it.
  enum : uint8_t { kSeen = 1, kClear = 2, kAllSeen = 4, kAllClear = 8 };
  // What `in` says beside: all of it is one block of the smallest, so any part of it says the same.
  static constexpr uint8_t kOneBlock = 16;
  // `row`: gives a row's alphas, `one` being an alpha of one.
  template <class Alpha>
  AlphaMap(uint32_t width, uint32_t height, Alpha&& alpha, uint32_t one) : width_(width), height_(height) {
    start();
    for (uint32_t y = 0; y < height; ++y)
      for (uint32_t x = 0; x < width; ++x) {
        const uint32_t a = alpha(x, y);
        levels_[0].blocks[size_t(y >> 3) * levels_[0].columns + (x >> 3)] |= uint8_t((a != 0) * kSeen | (a != one) * kClear);
      }
    finish();
  }
  // Of which it is known only that nothing lies outside `boxes`, x0, y0, x1, y1: a block that one of them meets counts as one
  // that holds something, as none smaller in it is known not to.
  AlphaMap(uint32_t width, uint32_t height, std::span<const std::array<double, 4>> boxes);
  // What lies in the blocks of its pixels from (x0, y0) to (x1, y1); past its edges are the outermost.
  uint8_t in(double x0, double y0, double x1, double y1) const;
  size_t bytes() const {
    size_t n = sizeof(AlphaMap);
    for (const Level& l : levels_) n += sizeof(Level) + l.blocks.capacity();
    return n;
  }
  uint32_t width() const { return width_; }
  uint32_t height() const { return height_; }

 private:
  struct Level {
    uint32_t columns, rows;
    std::vector<uint8_t> blocks;
  };
  void start();
  void finish();
  uint32_t width_, height_;
  std::vector<Level> levels_;
};

struct PaintTiles {
  std::array<int, 4> box{};  // the tiles from x, y and up to x, y; Some outside
  std::vector<uint32_t> words;  // sixteen tiles a word, by rows, each of which begins one
  uint32_t pitch() const { return uint32_t(box[2] - box[0] + 15) / 16; }
  InTile at(int x, int y) const {
    if (x < box[0] || y < box[1] || x >= box[2] || y >= box[3]) return InTile::Some;
    x -= box[0], y -= box[1];
    return InTile(words[size_t(y) * pitch() + size_t(x) / 16] >> 2 * (x & 15) & 3);
  }
};
// The tiles of `box` (from, up to); nullopt where it is told of none of them.
std::optional<PaintTiles> paint_tiles(const Paint& paint, const Paints& of, std::array<int, 4> box);

}  // namespace palladion::render::coverage2d
