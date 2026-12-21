// G2's function on the CPU: the oracle G2's GPU kernels must equal byte for byte, and the place its rules are stated.
//
// G2 is a GPU-shaped Tier 0 for the round in which byte identity with production is lifted (notes/g2.md). It meets
// the visual properties with FXP's edge rule (segments snapped to 2^-10 px, an exact integer side test) and draws the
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

namespace palladion::render::coverage2d {

namespace t0 = palladion::render::tier0;

inline constexpr int kTile = 16;           // pixels per tile side
// The snap grid: 2^-F px (FXP's F; ruled 2026-12-11, from 8). Every grid-dependent constant of the function derives
// from kGridBits here, and the kernels' from G2_GRID_BITS (shaders/g2_layout.h; g2.cpp asserts they agree):
//   kGrid       grid units a pixel (2^F); the 64-sample pattern is floor(sample * kGrid)
//   kTileGrid   grid units a tile (2^(F + 4)): binning, the backdrop's crossing column floor(Q / (dy kTileGrid))
//   kAreaUnit   the winding integral's unit (2^16 a pixel) per grid unit of a pixel-wide row: 2^(16 - F)
//   kInvGrid    2^-F, the analytic area's float conversion from grid units to pixels (exact)
//   kGridLimit  frames and the band O stay below 2^(24 - F) px, so every snapped coordinate is an exact float and an
//               int32 (|x| 2^F < 2^24), and every side-test product stays below 2^51
inline constexpr int kGridBits = 10;
inline constexpr int kGrid = 1 << kGridBits;
inline constexpr int kTileGrid = kTile * kGrid;
inline constexpr int kAreaUnit = 65536 / kGrid;
inline constexpr float kInvGrid = 1.f / float(kGrid);
inline constexpr int kGridLimit = 1 << (24 - kGridBits);
static_assert(kGridBits >= 3 && kGridBits <= 10, "FxpBuilder's range, and kAreaUnit an integer");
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
  // with Model::keep(true): the kept-coverage form (notes/g2.md "Kept coverage"). Per tile its coverage key (what the
  // coverage of its entries from the cut is a function of: ranks, rules, backdrops, snapped segments; no paint) and
  // the word offset of its record in `kc` (0: none, the tile has no entries; kc[0] is a pad word). A record:
  //   word 0: n (entries from the cut) | 1 << 16 when two or more of them are edged (a pixel can be complex)
  //   then, with that flag, 8 words: the complex pixels (bit 16 y + x of the tile)
  //   then n words, per entry in paint order: its draw | 1 << 31 when edged | 1 << 30 when a solid with an opaque
  //     paint (the cut holds while these stay so)
  //   then per edged entry, in paint order, 8 words: the offsets in kc of its chunks (0: none), one per two pixel rows
  //   a chunk: its two row words (pixels fully covered by the winding, no segment meeting them: bits 0-15; pixels
  //     its segments meet: bits 16-31), then per met pixel in row-major order: in a complex pixel its 64-sample mask
  //     (2 words, low first), in a simple one cov (2^-16, 17 bits) | its b_s bits << 17 (1 word)
  //   (a chunk whose rows hold nothing is not written)
  std::vector<uint64_t> ckey;
  std::vector<uint32_t> kc_off, kc;
  uint64_t gkey = 0;  // with keep: the frame's geometry key (draw count; per draw its shows bit, path, transform, rule)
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
  void keep(bool on) { keep_ = on; }
  // The two denormal rules (denorm.h), on by default: part of the function. Off only to show a test reaches them.
  void denorm_rules(bool on) { denorm_rules_ = on; }
  // The frame's pixels from kept coverage (kept: a render's output with keep(true); dl gives the paints): the
  // composite-only entry's function. Writes out.rgba8 and out.bs and returns true; false (nothing written) when
  // kept's geometry key is not dl's, or a record's draw is not drawn or a solid's opacity is not as recorded. With
  // `ranks` (this frame's own render with keep, as when its front passes ran) each tile's draws come from it at the
  // same rank, not from kept's stored indices, and only tiles whose coverage key equals kept's are composited
  // (the others: `ranks`' pixels); the geometry key is then not required.
  // (`unguarded`: skip the geometry key, for the test that shows what the guard catches.)
  static bool composite_kept(const Output& kept, const t0::DisplayList& dl, const Background& bg, Output& out,
                             const Output* ranks = nullptr, bool unguarded = false);
  static uint64_t geometry_key(const t0::DisplayList& dl);

 private:
  t0::ThreadPool& pool_;
  int dbg_x_ = -1, dbg_y_ = -1;
  bool keys_ = false;
  bool keep_ = false;
  bool denorm_rules_ = true;
};

}  // namespace palladion::render::coverage2d
