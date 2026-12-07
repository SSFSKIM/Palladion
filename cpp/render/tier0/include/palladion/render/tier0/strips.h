// The strip buffer: what Tier 0's CPU stage hands its resolve (C1 K5, FD9; internal to Tier 0,
// read by the CPU mirror here and by the GPU resolve in M2), and the builder that writes it.
//
// Mechanism (S1's winner, `hybrid64`): paths are flattened within 0.05 px and cut into 4-pixel
// strip rows; each row is swept in 4 x 4 tiles. A tile where edges of two or more draws meet
// gets a 64-sample coverage mask per pixel for each draw with an edge there (MASK); a tile with
// one draw's edges gets that draw's analytic area coverage plus its point coverage at the 3D
// sample positions (ALPHA), since there is nothing in the pixel to conflate with, unless the
// draw's own edges could make area wrong there (overlapping contours, a self-overlapping
// stroke: more than one of its segments reach a pixel without forming one simple arc), where it
// gets masks as well; interiors are spans (FILL). `mask64` writes masks in every edge tile, `analytic` writes ALPHA everywhere
// (the conflating preview, S1's baseline). A sample's side of an edge is decided from the
// canonical edge (top endpoint, slope) on half-open rows, so two paths that share an edge
// partition its samples exactly.
//
// Layout. The frame is cut into wide tiles of `wide_w` x 4 pixels (wide_w is 8, 16, 32 or 64),
// row-major. `tiles` holds 4 words per wide tile: index of its first command in `commands`
// (in commands), command count, the base in `data` its commands' offsets are relative to, and
// its complex 4 x 4 tiles (bit k: the k-th from the left holds edges of two or more draws).
// A command is 2 words, in paint order:
//   word 0: op (bits 0-3) | x0 (bits 4-9) | x1 inclusive (bits 10-15) | paint (bits 16-31);
//           columns x0..x1 of the wide tile, all four rows
//   word 1: FILL 0; MASK and ALPHA the offset of its data, column-major over its columns:
//     MASK  per column c and row r, 2 words at offset + (c * 4 + r) * 2: the 64-sample mask,
//           bit k (word k / 32, bit k % 32) the pattern's sample k
//     ALPHA per column 2 words: coverage bytes (row r in byte r, round(coverage * 255)), then
//           the coverage bits at the 3D sample positions (row r in bits 4r..4r+3, bit 4r+i for
//           position i)
// Ops 4 and above, and paint kinds other than solid, are left free for C2 (clips, gradients,
// images). A 4 x 4 tile that holds edges of two or more draws is complex: its pixels resolve
// with per-sample fragments. In every other 4 x 4 tile each pixel has at most one partially
// covering command, and its coverage composites as an alpha. A pixel's arithmetic depends on its
// own 4 x 4 tile only, so the wide-tile width changes no output bit (a standing test); a wide
// tile is listed in `complex` when one of its 4 x 4 tiles is, else in `simple`, so the GPU
// dispatches the single-fragment kernel where it can.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "palladion/curve/flatten.h"
#include "palladion/render/tier0/display_list.h"
#include "palladion/render/tier0/pattern.h"
#include "palladion/render/tier0/thread_pool.h"

namespace palladion::render::tier0 {

enum class Mode : uint8_t { Hybrid64 = 0, Analytic = 1, Mask64 = 2 };
const char* mode_name(Mode m);  // "hybrid64", "analytic", "mask64"

inline constexpr int kTileRows = 4;  // a wide tile and a strip row are 4 pixels tall
inline constexpr int kTileWords = 4;  // words per wide tile in StripBuffer::tiles
inline constexpr uint32_t kMaxPaints = 1u << 16;

// Tier 0's flattening tolerance, device pixels: half of FD9's bound. A chord lies on one side of
// its curve, so coverage error grows with the tolerance (on F-coverage at 4K, per-pixel maxima of
// 0.121 at 0.1 px, 0.086 at 0.075 and 0.058 at 0.05, against FD15's 0.12; strip time on that
// fixture moved within noise). See the K5 M1 report.
inline constexpr float kFlattenTolerance = 0.05f;

enum Op : uint32_t { kOpFill = 1, kOpMask = 2, kOpAlpha = 3 };
inline uint32_t command_word(uint32_t op, uint32_t x0, uint32_t x1, uint32_t paint) {
  return op | (x0 << 4) | (x1 << 10) | (paint << 16);
}

// A complex 4 x 4 tile's fragments (resolve.h) hold colour in fixed point, kFixedOne = 1.0: integer
// arithmetic, so the GPU and the mirror take every fragment decision (exact-colour reuse, the
// nearest-colour merge) on the same values, and their fragment colours are equal bit for bit.
inline constexpr uint32_t kFixedBits = 14, kFixedOne = 1u << kFixedBits;

// 32 bytes, std430-compatible.
struct Paint {
  uint32_t flags = 0;  // kind in bits 0-7 (0: solid); kPaintOpaque: every covered sample becomes `color`
  uint32_t entity = 0;
  uint32_t fixed[2] = {0, 0};  // `color` in fixed point, each channel floor(v * kFixedOne + 0.5): r | g << 16, b | a << 16
  float color[4] = {0, 0, 0, 0};  // premultiplied, sRGB-encoded; zeros are +0
  friend bool operator==(const Paint&, const Paint&) = default;
};
inline constexpr uint32_t kPaintOpaque = 1u << 8;

struct StripStats {  // not part of the buffer's identity
  uint64_t segments = 0, commands = 0, mask_px = 0, alpha_px = 0, fill_px = 0, complex_tiles = 0;
  uint64_t gap_violations = 0;  // a uniform gap between tiles that was not uniform: always 0 unless broken
  uint64_t self_mask_px = 0;    // of mask_px, those in 4 x 4 tiles with one draw's edges (hybrid64's
                                // masks for a draw's own overlapping edges)
  uint64_t complex_tiles4 = 0;  // 4 x 4 tiles where edges of two or more draws meet
  double flatten_ms = 0, rows_ms = 0, assemble_ms = 0, total_ms = 0;
};

struct StripBuffer {
  int width = 0, height = 0;   // the frame in pixels
  int wide_w = 64, tiles_x = 0, tiles_y = 0;
  Mode mode = Mode::Hybrid64;
  uint32_t sample_bits = 0;    // byte i: the mask bit of 3D sample position i
  std::vector<SamplePosition> positions;  // the 3D sample positions built for, in sample order (pattern.h)
  std::vector<uint32_t> tiles, commands, data;
  std::vector<Paint> paints;
  std::vector<uint32_t> simple, complex;  // wide-tile indices, ascending
  StripStats stats;

  bool same_content(const StripBuffer& o) const;  // every field but stats
};

struct Config {
  Mode mode = Mode::Hybrid64;
  // 8, 16, 32 or 64: an output-neutral tuning field (FD8), outside the preset key, so each backend
  // may pick its own. The strip buffer's bytes differ by width (commands are relative to their wide
  // tile); the resolved output (Y5, and the mirror's planes) is bit-identical at every width:
  // Determinism.AcrossWideTileWidths, the GPU resolve test and the gate's tier0-gpu job hold it.
  int wide_w = 64;
  const SamplePattern* pattern = nullptr;  // 4 3D sample positions; null: standard_pattern()
  float tolerance = kFlattenTolerance;  // flattening, device pixels: at most 0.1 (FD9)
};

// Builds strip buffers; keeps its scratch between frames. One build at a time.
class StripBuilder {
 public:
  explicit StripBuilder(ThreadPool& pool);
  ~StripBuilder();
  StripBuilder(const StripBuilder&) = delete;
  StripBuilder& operator=(const StripBuilder&) = delete;

  // Throws std::invalid_argument for a draw without a path, a non-finite transform or a colour
  // that is not premultiplied in [0, 1], or a config outside its range; std::length_error for
  // more than 65536 visible draws. Draws with zero alpha are left out.
  void build(const DisplayList& list, const Config& config, StripBuffer& out);

 private:
  struct Impl;
  Impl* impl_;
};

}  // namespace palladion::render::tier0
