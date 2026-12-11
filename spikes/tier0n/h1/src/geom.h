// H1's CPU front end: what the rasteriser is fed. Per frame, production's flattening (curve::flatten at
// Config::tolerance, view {-1, -1, WA + 1, HA + 1}) and production's pieces (strips.cpp make_pieces: one
// segment inside one pixel row, the canonical edge evaluated as production evaluates it), plus the two
// per-frame facts H1 needs that production's sweep derives on the way: which 4 x 4 tiles hold edges of two
// or more items (the complex flags, from touched tiles exactly as process_row counts them), and per item and
// pixel row the rightmost column any of its pieces reaches (where its spans to the right may stop).
#pragma once
#include <cstdint>
#include <vector>

#include "palladion/render/tier0/strips.h"

namespace tier0n::h1 {

namespace t0 = palladion::render::tier0;

// One segment inside one pixel row, as production's Piece (strips.cpp), absolute pixel row.
struct Piece {
  uint32_t item;  // paint index (paint order)
  int y;          // pixel row
  int dir;        // +1 down, -1 up (horizontal pieces are not kept: they add no winding)
  int j0, j1;     // pixel columns the edge test covers
  int k0, k1;     // samples of the 64-pattern in [la, lb)
  float la;
  float x0f, slopef;
  bool near;
  double x0, slope;
};

struct Item {
  uint32_t paint;
  int rule;            // 1: even-odd
  t0::Paint p;
  int row0 = 0, row1 = -1;  // strip rows
};

struct FrameGeom {
  int W = 0, H = 0, WA = 0, HA = 0;
  std::vector<Item> items;
  std::vector<t0::Paint> paints;
  std::vector<Piece> pieces;          // items in paint order; within an item, by pixel row (stable)
  std::vector<uint32_t> item_begin;   // per item: its first piece (items.size() + 1 entries)
  std::vector<uint8_t> item_planes;   // per item: winding bit planes that hold its winding exactly (4, 8, 16)
  std::vector<uint8_t> complex4;      // per strip row x 4x4 tile column: edges of two or more items
  // Per piece: the last column (inclusive) its span to the right must reach: the largest j1 among its
  // item's pieces in that pixel row, clamped to WA - 1 (beyond it every sample's winding sums to zero).
  std::vector<int> right;
  uint64_t segments = 0, horizontal = 0, empty_range = 0;
  int max_row_pieces = 0;             // most pieces one item has in one pixel row (sets the winding width)
  uint32_t sample_bits = 0;
  double prepare_ms = 0, items_ms = 0, concat_ms = 0;
};

// Throws as StripBuilder::build does for invalid draws. With a pool, items are flattened and cut in parallel
// (the result is the same at every thread count: per-item outputs concatenated in paint order, the complex
// flags a set union). `flatten_ms` and `pieces_ms` report the wall time of the two parts.
void build_geom(const t0::DisplayList& list, float tolerance, int wide_w, FrameGeom& g, t0::ThreadPool* pool = nullptr);

// What H1's CPU front end depends on (the coverage key of design v3): the frame size and, per draw, its
// path, device transform (bit patterns), fill rule and whether it shows (production's own test: alpha exactly
// zero or an empty path drops the draw, shifting every later paint index). Colour is not in it.
struct GeomKey {
  int W = 0, H = 0;
  std::vector<uint64_t> words;
  friend bool operator==(const GeomKey&, const GeomKey&) = default;
};
GeomKey geom_key(const t0::DisplayList& list);
// For a list whose geom_key equals the one `g` was built from: the paints (colour, opacity, entity) of the
// new list, everything else reused. Throws std::logic_error if the visible set differs.
void refresh_paints(const t0::DisplayList& list, FrameGeom& g);

// The 64-sample mask a piece contributes at pixel column j of its row (j >= its first column):
// production's per-sample test for j in [j0, j1], the full range [k0, k1) beyond.
uint64_t piece_mask(const Piece& p, int j);

const t0::SamplePattern& pattern();

}  // namespace tier0n::h1
