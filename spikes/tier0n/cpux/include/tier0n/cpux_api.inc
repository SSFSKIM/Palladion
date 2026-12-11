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
// The executor's API, declared in namespace tier0n::CPUX_NS (cpux.h: cpux, the build's grid; cpux8.h, cpux10.h: the
// 2^-8 and 2^-10 px grids, for comparisons). No include guard: each header includes it once under its own name.
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "palladion/render/tier0/display_list.h"

namespace tier0n::CPUX_NS {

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
    bool solid, opaque;  // opaque: the paint's (the record's opaque-solid flag; not coverage)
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

// The kept coverage as G2 stores it (spikes/tier0n/g2/src/model.h, Output::kc_off and kc): per tile the word offset of
// its record (0: none), and the records joined in tile order after a pad word, chunk offsets absolute. `kc` holds
// exactly the frame's words (`used`); its capacity is kept from frame to frame.
struct Kept {
  std::vector<uint32_t> off, kc;
  size_t used = 0;
};

struct Counts {  // per frame, for the notes
  uint64_t segments = 0, incidences = 0, entries = 0, culled = 0, edged = 0;
  // the mask pixels' side tests (an edge meeting a pixel, its samples tested), and those whose edge is too long for
  // the int32 lanes at this grid (dx or dy at 2^(30 - F) grid units or more: tested lane by lane in int64)
  uint64_t lane_tests = 0, lane_wide = 0;
  uint64_t mask_calls = 0, mask_edges = 0, mask_vecs = 0;  // mask calls; their edges; the 4-lane vectors those cover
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
  int tiles_x() const;
  // One tile's record in the canonical serialisation (notes/g2.md, "Kept coverage"; the G1 worker's form): empty when
  // no entry reaches the tile. Words: n | (1 << 16 when two or more edged); then, with that flag, 8 words of complex
  // pixels (word k bit b: pixel 32 k + b, pixel 16 y + x); n entry words in paint order from the cut (draw | 1 << 31
  // edged | 1 << 30 a solid with an opaque paint); per edged entry 16 row words (bits 0-15 covered and met by no
  // segment, 16-31 met), then its payloads row-major (simple: cov | b_s bits << 17; complex: the mask, low first).
  void canonical(int tile, std::vector<uint32_t>& out) const;
  // The tile's coverage key as the kernel builds it (four murmur3 lanes, order-free sums; the G1 worker's statement):
  // a header term over (the grid F, W, H, tolerance bits, the pattern's 64 sx, 64 sy and 4 positions); per entry from the cut, seeded by its rank, the steps (rule, backdrop
  // at the tile's corner before the in-list segments are subtracted, edged); per in-list segment of an edged entry,
  // seeded by rank | 1 << 31, the steps (x0, y0, x1, y1) on the grid, absolute (relative: minus the tile's corner).
  std::array<uint32_t, 4> coverage_key(int tile, bool relative = false) const;
  // The key's input in canonical order (for distinctness): the header words, then per entry (rank, rule, backdrop,
  // edged, segment count) and its segments sorted; with relative, the tile's in-frame width and height as well.
  void key_input(int tile, bool relative, std::vector<uint32_t>& out) const;
  // The last render's coverage in G2's stored kept form, written in parallel (stage_ms()["emit"]).
  void emit(Kept& k);
  // Every mask side test lane by lane in int64, none in the int32 lanes: the lanes' reference (check: lanecheck).
  void lanes_off(bool off);
  // The same in two steps, for a buffer someone else owns (G2's map_records): prepare_kept() sizes the records and
  // returns the words they take (word 0 the pad); write_kept() writes them into words[0, that) in parallel, with every
  // record and chunk offset as `base` + its index there, and per tile (tile_count() of them) its record's offset in
  // `tile_offsets` (0: no entries).
  size_t prepare_kept();
  void write_kept(uint32_t* words, uint32_t base, uint32_t* tile_offsets);
  size_t tile_count() const;
  // The snap grid the executor computes on and its records are of, 2^-F px (G2's upload_mapped takes it).
  static int grid_bits();
  // The floating-point mode on every pool thread: bit 0 set when any thread flushes denormal results to zero (x86
  // MXCSR.FZ, arm64 FPCR.FZ), bit 1 when any treats denormal inputs as zero (MXCSR.DAZ). 0: IEEE, as the model's.
  // `threads_read`: how many of the pool's threads took part (threads inherit the mode of the one that made them).
  int fp_mode(int* threads_read = nullptr);
  // wall ms of the last render's phases: geometry, lists, coverage, composite
  const std::map<std::string, double>& stage_ms() const;
  const Counts& counts() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace tier0n::CPUX_NS
