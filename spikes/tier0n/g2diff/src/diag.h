// G2 against production, pixel by pixel: why each differing pixel differs (tool: src/main.cpp, tables.py).
//
// A diagnostic copy of G2's function (g2/src/model.cpp: the same front, the same per-pixel coverage) that also
// reads production's strip buffer, and the FXP oracle's, at every pixel, and evaluates a chain of functions from
// G2's output to production's, each changing one ingredient. The chain pivots on production's own classes (its
// 4 x 4 tile complexity and its per-draw ops), so a class the oracle alone has never enters:
//
//   V0  G2 (checked against the real model's output byte for byte)
//   V1  merge       G2's complex pixels: fragments without the KF = 6 merge (64 fragments never merge)
//   V2  complexity  production's class: its complex pixels as fragments over G2's masks (no merge), its simple
//                   ones as G2 would composite them if simple (G2's analytic/mask choice, fixed point)
//   V3  composite   simple pixels: production's float `over` (coverage still G2's 2^-16 value)
//   V4  precision   analytic coverage rounded to a byte (production's ALPHA coverage)
//   V5  rule        analytic or mask per draw as production chose (its single_arc against G2's chain rule)
//   V6  area        each draw's coverage the FXP oracle's value (production's area arithmetic and builder on FXP's
//                   snapped geometry) where the oracle's op for it equals production's; G2's value elsewhere
//   V7  edge        each draw's coverage production's value (binary64 canonical edges); complex pixels: production's
//                   masks, still without the merge
//   V8  merge       production's KF = 6 merge
//   V9  draws       production's output (the draws G2 cut or never listed)
//
// A pixel's causes are the steps whose value differs from the step before, in any channel. Each V is a function
// of the pixel alone. G2's real path (g2/src/model.cpp) and production's are not touched.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "palladion/render/tier0/display_list.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/tier0/thread_pool.h"

namespace tier0n::g2diff {

namespace t0 = palladion::render::tier0;

// The chain's steps (bit k of a pixel's cause mask: V[k] -> V[k + 1] changed it).
enum Step : int {
  kMergeG = 0,
  kComplexity = 1,
  kComposite = 2,
  kPrecision = 3,
  kRule = 4,
  kArea = 5,
  kEdge = 6,
  kMergeP = 7,
  kDraws = 8,
  kSteps = 9,
};
const char* step_name(int s);

// A strip buffer's commands at one pixel, in paint order (resolve.cpp's reading of the buffer).
struct Cmd {
  uint32_t draw = 0;   // index in the display list
  uint8_t op = 0;      // kOpFill, kOpMask, kOpAlpha
  uint8_t cov255 = 255;
  uint8_t bits = 15;
  uint64_t mask = ~0ull;
};
struct Program {
  bool complex = false;
  std::vector<Cmd> cmds;
};
// paint index -> draw index, as the builders' prepare() assigns paints
std::vector<uint32_t> paint_draws(const t0::DisplayList& dl);
void program_at(const t0::StripBuffer& sb, const std::vector<uint32_t>& paint_draw, int px, int py, Program& out);

using Background = std::array<float, 4>;
using RGBA8 = std::array<uint8_t, 4>;

// One (draw, pixel) of G2's list from the cut, as the diagnostic sees it.
struct GEntry {
  uint32_t draw = 0;
  bool edged = false, touch = false;
  int kind = 0;           // the kind G2 gives it if the pixel is simple: 1 solid, 2 uniform, 3 analytic, 4 mask
  uint32_t cov = 0;       // G2's coverage for that kind, 2^-16
  uint32_t a16 = 0;       // the winding-integral coverage (G2's analytic formula), every touched pair
  uint64_t mask = 0;      // the 64-sample mask (every pair: uniform and solid give all or none)
};
struct PixelDebug {
  int x = -1, y = -1;
  bool cg = false, cx = false, cp = false;
  bool g_over = false, x_over = false;
  std::vector<GEntry> g;
  Program xp, pp;
  std::array<RGBA8, 10> v{};  // V0..V9
  RGBA8 vx{};                 // the FXP oracle's output
  RGBA8 x64{}, p64{};         // the oracle's and production's pixel without the merge (64 fragments)
};

struct Inputs {
  const t0::StripBuffer* x = nullptr;  // the FXP oracle's strips
  const t0::StripBuffer* p = nullptr;  // production's strips
  const uint8_t* x_rgba8 = nullptr;    // the FXP oracle's RGBA8 (the mirror composited by the judge's rule)
  const uint8_t* p_rgba8 = nullptr;    // production's
};

struct Output {
  int width = 0, height = 0;
  std::vector<uint8_t> g2;       // V0, RGBA8
  std::vector<uint8_t> d;        // per pixel: the largest channel difference, G2 against production, in codes
  std::vector<uint16_t> causes;  // per pixel: bit k when step k changed it
  std::vector<uint8_t> dom;      // per pixel: the step with the largest change (first among equals); 255 none
  std::vector<uint8_t> cls;      // per pixel: bit 0 G2 complex, 1 oracle complex, 2 production complex,
                                 // 3 G2's fragments merged, 4 the oracle's merged, 5 production's merged
  std::vector<uint8_t> dx;       // per pixel: the FXP oracle against production, the largest channel difference
  std::vector<float> bs;          // b_s per pixel (four values), as G2 computes it
  std::vector<uint8_t> pre_edge, post_edge;  // V6 and V7 per pixel (RGBA8): either side of the edge step
  uint64_t lane_edges = 0, lane_long = 0;     // (edge, pixel) side tests in mask pixels, and those whose edge is too
                                              // long for the CPU executor's int32 lanes at this grid (cpux.cpp:
                                              // dy, |dx| < 2^(29 - F) grid units)
  uint64_t replica_mismatch = 0;  // pixels where the diagnostic's replica of production's resolve, run on production's
                                  // or the oracle's commands, differs from that function's RGBA8 (0: it is exact)
};

class Diag {
 public:
  explicit Diag(t0::ThreadPool& pool) : pool_(pool) {}
  void render(const t0::DisplayList& dl, const Background& bg, const Inputs& in, Output& out,
              float tolerance = 0.05f);
  void debug_pixel(int x, int y) { dbg_.x = x, dbg_.y = y; }
  // The snap grid, 2^-F px (8: G2's). Every other rule stays G2's. inputs.p == nullptr renders G2's pixels only (and
  // b_s); inputs.x == nullptr leaves the oracle out (the chain's area step is folded into its edge step).
  void grid(int f) { grid_bits_ = f; }
  const PixelDebug& debug() const { return dbg_; }

 private:
  t0::ThreadPool& pool_;
  PixelDebug dbg_;
  int grid_bits_ = 8;
};

}  // namespace tier0n::g2diff
