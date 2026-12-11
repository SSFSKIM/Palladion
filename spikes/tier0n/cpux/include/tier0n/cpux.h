// cpux: a CPU executor of G2's function (spikes/tier0n/g2/src/model.h), built for speed, whose final frames equal G2's
// model byte for byte (RGBA8 and b_s). Structure (notes/cpux.md):
//   geometry   per draw, in parallel: production's flatten, FXP's cut and snap, the draw's edges binned into its
//              path tiles (G2's in-list rule) with the backdrop deltas; per tile row the draws reaching it
//   coverage   per 16 x 16 tile, in parallel: the entries in paint order, the opaque cut, per edged entry its touch
//              bitmap, the tile's complex pixels, then per entry the uniform pixels it covers (one winding per pixel
//              row, swept along the row) and, per touched pixel, an analytic coverage or a 64-sample mask (the
//              winding per sample row from the edges' sides, a row at a time): the join, TileCoverage
//   composite  per tile, from TileCoverage alone: G2's arithmetic (fixed point, production's fragments), the final
//              RGBA8 over the background and b_s
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "palladion/render/tier0/display_list.h"

namespace tier0n::cpux {

namespace t0 = palladion::render::tier0;
using Background = std::array<float, 4>;

// The coverage of one 16 x 16 tile: what a composite needs, and nothing it can compute itself.
//   complex[16]   per pixel row, bit x: the pixel is complex (two edged entries touch it): fragments
//   entries       in paint order, from the cut up
// An entry: its draw (index into the display list), whether it is solid (covers every pixel of the tile; no record),
// and for an edged entry per pixel row the pixels a uniform winding covers and the pixels its edges touch. Each
// touched pixel, in row-major order, has one record: a simple pixel's coverage in 2^-16 (bits 0-16) with its b_s bits
// at the four 3D positions (bits 17-20), or a complex pixel's 64-sample mask (two words, low first).
struct TileCoverage {
  struct Entry {
    uint32_t draw;
    bool solid;
    uint16_t covered[16], touched[16];
    uint32_t rec;  // first record word
  };
  uint16_t complex[16];
  std::vector<Entry> entries;
  std::vector<uint32_t> records;
};

struct Frame {
  int width = 0, height = 0;
  std::vector<uint8_t> rgba8;
  std::vector<float> bs;
};

struct Counts {  // per frame, for the notes
  uint64_t segments = 0, incidences = 0, entries = 0, culled = 0, edged = 0;
  uint64_t touched = 0, complex_px = 0, analytic = 0, masked = 0, record_words = 0;
};

class Executor {
 public:
  explicit Executor(int threads = 0);
  ~Executor();
  int threads() const;
  // G2's function for one frame. The coverage of every tile is kept (tiles()); with `out`, every tile is composited
  // into the final frame as G2's model does it.
  void render(const t0::DisplayList& dl, const Background& bg, Frame* out, float tolerance = 0.05f);
  const std::vector<TileCoverage>& tiles() const;
  // wall ms of the last render's phases: geometry, lists, coverage, composite
  const std::map<std::string, double>& stage_ms() const;
  const Counts& counts() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace tier0n::cpux
