// G2's function on the CPU: the oracle G2's GPU kernels must equal byte for byte, and the place its rules are stated.
//
// G2 is a GPU-shaped Tier 0 for the round in which byte identity with production is lifted (notes/g2.md). It meets
// the visual properties with FXP's edge rule (segments snapped to 2^-8 px, an exact integer side test) and draws the
// final colour directly: no strip buffer. Per frame:
//   1. flatten (production's flatten, its view and tolerance) and FXP's grid (the far-segment cut and the snap);
//   2. bin: every segment into the 16 x 16 tiles whose closed box it meets ("in-list"), and a backdrop delta at
//      every tile row's top line it crosses;
//   3. per draw and tile ("path tile"): the backdrop by a prefix along the tile row; edged (it has segments
//      there), solid (none, and its winding there covers) or empty;
//   4. per tile: its draws in paint order, cut below the topmost opaque solid; per pixel the coverage of each
//      draw and the composite, written for every pixel over the background.
// Every sum whose order a GPU could vary is an integer sum, so the output does not depend on the order segments
// or entries are produced in.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "palladion/render/tier0/display_list.h"
#include "palladion/render/tier0/thread_pool.h"

namespace tier0n::g2 {

namespace t0 = palladion::render::tier0;

inline constexpr int kTile = 16;           // pixels per tile side
inline constexpr int kGrid = 256;          // grid units per pixel (FXP's F = 8)
inline constexpr int kTileGrid = kTile * kGrid;
inline constexpr int kFragments = 6;       // fragments of a complex pixel (production's KF)
inline constexpr int kMaxShortcut = 8;     // segments of one draw in a pixel beyond which analytic area is not tried

// A segment on the grid, in its contour's direction (start x0, y0; end x1, y1).
struct Seg {
  int32_t x0, y0, x1, y1;
};

struct Stats {
  uint64_t draws = 0, visible = 0, segments = 0;
  uint64_t incidences = 0;         // (segment, tile) pairs in-list
  uint64_t crossings = 0;          // backdrop deltas (segment, tile row top line)
  uint64_t path_tiles = 0;         // tiles of the draws' bounding boxes
  uint64_t edged = 0, solid = 0;   // non-empty path tiles
  uint64_t entries = 0, culled = 0;  // tile entries, and those below an opaque solid
  uint64_t tiles = 0, empty_tiles = 0;
  uint64_t complex_px = 0;          // pixels with two or more edged draws touching them
  uint64_t analytic = 0, masked = 0, uniform = 0, solid_px = 0;  // (draw, pixel) coverage kinds
  uint64_t edge_evals = 0;          // (edge, draw, pixel) evaluations
  uint64_t max_entries = 0;         // the most entries in a tile (after the cut)
  uint64_t max_all_entries = 0;     // the most entries in a tile (before the cut)
  uint64_t max_edged = 0;           // the most edged entries in a tile (after the cut)
  uint64_t edged_hist[12] = {};     // tiles by edged entries after the cut: 0, 1, 2-3, 4-7, ... (log2 buckets)
  uint64_t frag_overflows = 0;
  // the fine stage's cost shape: masked (draw, pixel) pairs by the segments meeting the pixel
  uint64_t mask_touch = 0, mask_cnt = 0;          // sums over masked pairs: segments meeting the pixel, in the tile
  uint64_t many = 0, many_touch = 0, many_cnt = 0;  // masked pairs with more than 8 meeting the pixel, and their sums
  uint64_t max_cnt = 0;                           // the most segments of one draw in one tile
  uint64_t open_vertices = 0;       // contour vertices inside the frame left unmatched (the corrections need 0)
};

struct Output {
  int width = 0, height = 0;
  std::vector<uint8_t> rgba8;  // the final colour over the background, every pixel
  std::vector<float> bs;       // b_s: 1 - prod(1 - a) at the four 3D positions, in their order
  // with Model::keys(true): per 16 x 16 tile, three candidate reuse keys (64-bit mixes; equal keys stand for equal
  // inputs): "all" the kernels' key (every entry: its visible-draw index and its record); "cut" the same over the
  // entries from the opaque cut; "local" the entries from the cut by rank in the tile, paint, and for an edged entry
  // its K and the set of its in-list snapped segments (what the tile's pixels are a function of)
  std::vector<uint64_t> key_all, key_cut, key_local;
  std::vector<uint32_t> tile_entries;  // with keys(true): entries per tile (0: the kernels write the background at once)
};

// The frame's opaque background in [0, 1] (pdl::background), sRGB-encoded.
using Background = std::array<float, 4>;

class Model {
 public:
  explicit Model(t0::ThreadPool& pool) : pool_(pool) {}
  void render(const t0::DisplayList& dl, const Background& bg, Output& out, Stats* stats = nullptr,
              float tolerance = 0.05f);
  // Prints the per-entry coverage of one pixel to stderr during render() (debugging a mismatch; -1: none).
  void debug_pixel(int x, int y) { dbg_x_ = x, dbg_y_ = y; }
  void keys(bool on) { keys_ = on; }

 private:
  t0::ThreadPool& pool_;
  int dbg_x_ = -1, dbg_y_ = -1;
  bool keys_ = false;
};

}  // namespace tier0n::g2
