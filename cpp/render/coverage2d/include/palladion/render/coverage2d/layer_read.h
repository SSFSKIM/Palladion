// A kept layer as a paint reads it (layer_view.h says how).
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

#include "palladion/render/coverage2d/layer_layout.h"

namespace palladion::render::coverage2d {

using LayerWords = std::vector<uint32_t>;  // of a part: a word a tile, and what those name (layer_layout.h)

// A cell of a tile that has a value a cell (LAYER_FULL, LAYER_PAIRS), a byte a channel: `w`: the tile's words; `col` and
// `row` count from the first of the border.
uint32_t layer_cell(uint32_t word, const uint32_t* w, uint32_t col, uint32_t row);
// The words that a tile names.
uint32_t layer_tile_words(uint32_t word, const uint32_t* w);

// Where a part shows anything: its tiles, by the layer's grid, and those drawn for them, one more beside each that is
// cut off there.
struct LayerPlace {
  int32_t x = 0, y = 0;
  uint32_t across = 0, down = 0;
  uint32_t skip_x = 0, skip_y = 0;
  uint32_t drawn_across = 0, drawn_down = 0;
  uint32_t tiles() const { return across * down; }
  uint32_t first() const { return (tiles() + 3) & ~3u; }  // the word that the tiles' own words start at
};

// Where a layer lies in a frame.
struct LayerView {
  struct Part {
    LayerPlace at;         // of no tiles: it shows nothing
    int32_t x = 0, y = 0;  // its first tile, from the first part's corner
    uint32_t product = 0;  // which of the layers that the step reads (layer_view.h)
  };
  std::array<uint32_t, LAYER_PLACE_WORDS> place{};
  std::vector<Part> parts;          // that the frame can see, row after row
  std::array<int, 4> reach{};       // the pixels it can show in: from, up to
  std::array<float, 2> cells{};     // to a unit
  std::array<int32_t, 2> first{};   // the first part, whose corner the places count from
  std::function<std::shared_ptr<const LayerWords>(uint32_t part)> words;  // drawn by the CPU, asked once
  bool shows() const { return !parts.empty() && reach[0] < reach[2] && reach[1] < reach[3]; }  // anything in the frame
  std::vector<uint32_t> table() const;                                    // its place in the paint table
  std::array<float, 4> at(int x, int y) const;                            // at a pixel, premultiplied, 0 to 1

  explicit LayerView(size_t parts_) : parts(parts_), held(std::make_unique<Held[]>(parts_)) {}
  struct Held {
    std::once_flag once;
    std::shared_ptr<const LayerWords> words;
  };
  std::unique_ptr<Held[]> held;
};

}  // namespace palladion::render::coverage2d
