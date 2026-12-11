// cpux: G2's function on CPU cores, fast (cpux.h). Every rule is G2's model's (g2/src/model.cpp), restated per tile
// row and per pixel row instead of per pixel; every float operation is the model's, in its order.
#ifndef CPUX_NS
#define CPUX_NS cpux
#endif
#include "tier0n/cpux_api.inc"

#include "lanes.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <atomic>
#include <thread>

#include "flat.h"
#include "model.h"  // G2's snap grid (kGridBits), when the build names none
#include "palladion/curve/flatten.h"
#include "palladion/render/tier0/fixed.h"
#include "palladion/render/tier0/pattern.h"
#include "tier0n/cpu/pool.h"
#include "tier0n/judge.h"

namespace tier0n::CPUX_NS {
namespace {

namespace curve = palladion::curve;
namespace judge = tier0n::judge;

// The snap grid, 2^-F px: G2's model's (model.h kGridBits) unless the build names another (CPUX_GRID_SHIFT: the
// cpux8 and cpux10 comparison builds). A pixel's area is 2^16 at every F: a grid unit of height across a whole pixel
// is 2^16 / 2^F. The band and the frame stay below 2^(24 - F) px (FxpBuilder's, the model's kGridLimit). The int32
// lanes take an edge whose dx and dy are below 2^(30 - F) grid units (each product of a sample offset, below 2^F, and
// dy or dx below 2^30, so G_k below 2^31); a side test F decides alone at or beyond 2^31.
#ifdef CPUX_GRID_SHIFT
constexpr int kGridShift = CPUX_GRID_SHIFT;
#else
constexpr int kGridShift = tier0n::g2::kGridBits;
#endif
static_assert(kGridShift >= 3 && kGridShift <= 10, "FxpBuilder's range, and kAreaUnit an integer");
constexpr int64_t kGridLimit = int64_t(1) << (24 - kGridShift);
constexpr int kTile = 16, kGrid = 1 << kGridShift, kTileGrid = kTile * kGrid, kFragments = 6, kMaxShortcut = 8;
constexpr int kHalf = kGrid / 2;
constexpr int64_t kAreaUnit = 65536 / kGrid;
constexpr float kInvGrid = 1.f / float(kGrid);
constexpr int64_t kLaneSpan = int64_t(1) << (30 - kGridShift), kLaneDecide = int64_t(1) << 31;
// Q2's variants (CPUX_SAMPLES, lanes.h): 32 or 16 samples a pixel (narrower masks; the complexity rule and the
// fragment resolve unchanged; masks still stored in two words), or 0: no masks, every touched pixel the clamped
// winding integral composited per draw (the conflation form). 64: G2's function.
constexpr bool kNoMask = CPUX_SAMPLES == 0;
constexpr uint64_t kFullMask = kLanes == 64 ? ~0ull : (uint64_t(1) << kLanes) - 1;
constexpr int kLaneShift = kLanes == 64 ? 6 : kLanes == 32 ? 5 : 4;
// The narrower patterns (tools/gen_small_pattern.py): N-rooks, multi-jittered, the four 3D positions exact.
// N = 32: seed 149, single-edge error 0.0824
constexpr float kPat32X[32] = {0.546875f, 0.734375f, 0.984375f, 0.296875f, 0.375f, 0.859375f, 0.203125f, 0.046875f, 0.765625f, 0.578125f, 0.171875f, 0.421875f, 0.875f, 0.359375f, 0.015625f, 0.703125f, 0.328125f, 0.953125f, 0.828125f, 0.484375f, 0.125f, 0.671875f, 0.609375f, 0.078125f, 0.515625f, 0.921875f, 0.234375f, 0.109375f, 0.625f, 0.265625f, 0.796875f, 0.453125f};
constexpr float kPat32Y[32] = {0.015625f, 0.046875f, 0.078125f, 0.109375f, 0.125f, 0.171875f, 0.203125f, 0.234375f, 0.265625f, 0.296875f, 0.328125f, 0.359375f, 0.375f, 0.421875f, 0.453125f, 0.484375f, 0.515625f, 0.546875f, 0.578125f, 0.609375f, 0.625f, 0.671875f, 0.703125f, 0.734375f, 0.765625f, 0.796875f, 0.828125f, 0.859375f, 0.875f, 0.921875f, 0.953125f, 0.984375f};
constexpr int kPat32Bits[4] = {4, 12, 20, 28};
// N = 16: seed 231, single-edge error 0.1250
constexpr float kPat16X[16] = {0.09375f, 0.59375f, 0.375f, 0.78125f, 0.03125f, 0.28125f, 0.875f, 0.53125f, 0.84375f, 0.71875f, 0.125f, 0.34375f, 0.46875f, 0.96875f, 0.625f, 0.21875f};
constexpr float kPat16Y[16] = {0.03125f, 0.09375f, 0.125f, 0.21875f, 0.28125f, 0.34375f, 0.375f, 0.46875f, 0.53125f, 0.59375f, 0.625f, 0.71875f, 0.78125f, 0.84375f, 0.875f, 0.96875f};
constexpr int kPat16Bits[4] = {2, 6, 10, 14};


// optional counters per phase (CPUX_PROF): summed over threads, in millions of ticks (x86: the TSC; arm64: the
// virtual counter, 24 MHz on Apple, whose quantisation averages out over many sections) and in core-ms
#if defined(CPUX_PROF) && defined(__x86_64__)
#include <x86intrin.h>
inline uint64_t tick() { return __rdtsc(); }
#elif defined(CPUX_PROF) && defined(__aarch64__)
inline uint64_t tick() {
  uint64_t v;
  asm volatile("mrs %0, cntvct_el0" : "=r"(v));
  return v;
}
#else
inline uint64_t tick() { return 0; }
#endif
#ifdef CPUX_PROF
double tick_hz() {  // ticks a second, against the steady clock over 50 ms (once)
  static const double hz = [] {
    const auto c0 = std::chrono::steady_clock::now();
    const uint64_t k0 = tick();
    while (std::chrono::steady_clock::now() - c0 < std::chrono::milliseconds(50)) {
    }
    const uint64_t k1 = tick();
    return double(k1 - k0) / std::chrono::duration<double>(std::chrono::steady_clock::now() - c0).count();
  }();
  return hz;
}
#endif
enum { kPGather, kPRowEdges, kPCentre, kPRecords, kPComplex, kPFlatten, kPSnap, kPBin, kPBounds, kPBinSort, kPGeomAll,
       kPMask, kPAnalytic, kPMaskPx, kPSlots };
const char* kPNames[kPSlots] = {"tile_total", "row_edges", "centre", "records", "complex", "flatten", "snap", "bin",
                                "bounds", "bin_sort", "geometry_draws", "rec_mask_kernel", "rec_analytic", "mask_pixels"};
thread_local uint64_t tl_prof[kPSlots];
// entries, -, row edges, touched px, mask records; by why the pixel took a mask: complex, over 64 edges, over
// kMaxShortcut edges (the rest failed the chain test); complex pixels
constexpr int kCnt = 9;
thread_local uint64_t tl_cnt[kCnt];
std::atomic<uint64_t> g_prof[kPSlots], g_cnt[kCnt];
#define PT(slot, t) tl_prof[slot] += tick() - (t)

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

inline int64_t fdiv(int64_t a, int64_t b) {  // floor(a / b), b > 0
  int64_t q = a / b;
  return (a % b != 0 && a < 0) ? q - 1 : q;
}
inline int64_t cdiv(int64_t a, int64_t b) { return -fdiv(-a, b); }  // ceil(a / b), b > 0
// n words from s to o, each written once in address order; the short runs a chunk's payload mostly is (1-8 words) by
// fixed-size copies the compiler inlines, longer ones by memcpy
inline uint32_t* put_words(uint32_t* o, const uint32_t* s, uint32_t n) {
  switch (n) {
    case 0: return o;
    case 1: std::memcpy(o, s, 4); return o + 1;
    case 2: std::memcpy(o, s, 8); return o + 2;
    case 3: std::memcpy(o, s, 12); return o + 3;
    case 4: std::memcpy(o, s, 16); return o + 4;
    case 5: std::memcpy(o, s, 20); return o + 5;
    case 6: std::memcpy(o, s, 24); return o + 6;
    case 7: std::memcpy(o, s, 28); return o + 7;
    case 8: std::memcpy(o, s, 32); return o + 8;
    default: std::memcpy(o, s, size_t(n) * 4); return o + n;
  }
}
// floor(a / b) for b > 0 and |a|, b < 2^52: the double quotient is within half an ulp of the true one, so its floor is
// off by at most one, which one exact product corrects
// floor(a / b) with inv = 1 / b (double), b > 0, |a| < 2^52: the estimate is within one, which one exact product fixes
inline int64_t fdivr(int64_t a, int64_t b, double inv) {
  int64_t q = int64_t(std::floor(double(a) * inv));
  const int64_t r = a - q * b;
  if (r < 0) --q;
  else if (r >= b) ++q;
  return q;
}
inline int64_t fdivq(int64_t a, int64_t b) {
  int64_t q = int64_t(std::floor(double(a) / double(b)));
  const int64_t r = a - q * b;
  if (r < 0) --q;
  else if (r >= b) ++q;
  return q;
}

// ------------------------------------------------------------------ the edge rule (G2's model, FXP's)
struct Seg {
  int32_t x0, y0, x1, y1;
};
struct Edge {  // canonical: top (xt, yt), bottom - top (dx, dy >= 0), direction; start and end in contour order
  int64_t xt, yt, dx, dy;
  int dir;
  int64_t sx, sy, ex, ey;
};
inline Edge edge_of(const Seg& s) {
  Edge e;
  e.sx = s.x0, e.sy = s.y0, e.ex = s.x1, e.ey = s.y1;
  if (s.y0 < s.y1) {
    e.xt = s.x0, e.yt = s.y0, e.dx = int64_t(s.x1) - s.x0, e.dy = int64_t(s.y1) - s.y0, e.dir = 1;
  } else if (s.y0 > s.y1) {
    e.xt = s.x1, e.yt = s.y1, e.dx = int64_t(s.x0) - s.x1, e.dy = int64_t(s.y0) - s.y1, e.dir = -1;
  } else {
    e.xt = s.x0, e.yt = s.y0, e.dx = int64_t(s.x1) - s.x0, e.dy = 0, e.dir = 0;
  }
  return e;
}
inline bool in_rows(const Edge& e, int64_t Y) { return e.yt <= Y && Y < e.yt + e.dy; }
inline bool right_of(const Edge& e, int64_t X, int64_t Y) { return (X - e.xt) * e.dy - (Y - e.yt) * e.dx > 0; }
struct XRange {
  int64_t lo, hi, den;
};
inline bool x_in_band(const Edge& e, int64_t ylo, int64_t yhi, XRange& r) {
  if (e.dy == 0) {
    if (e.yt < ylo || e.yt > yhi) return false;
    r.lo = std::min(e.xt, e.xt + e.dx), r.hi = std::max(e.xt, e.xt + e.dx), r.den = 1;
    return true;
  }
  int64_t a = std::max(ylo, e.yt), b = std::min(yhi, e.yt + e.dy);
  if (a > b) return false;
  int64_t na = e.xt * e.dy + (a - e.yt) * e.dx, nb = e.xt * e.dy + (b - e.yt) * e.dx;
  r.lo = std::min(na, nb), r.hi = std::max(na, nb), r.den = e.dy;
  return true;
}

// ------------------------------------------------------------------ FXP's grid (the model's, unchanged)
struct Grid {
  curve::Bounds o, v;
};
inline void push_snapped(float x0, float y0, float x1, float y1, std::vector<Seg>& out) {
  const double s = double(kGrid);
  const double X0 = std::nearbyint(double(x0) * s), Y0 = std::nearbyint(double(y0) * s);
  const double X1 = std::nearbyint(double(x1) * s), Y1 = std::nearbyint(double(y1) * s);
  if (X0 == X1 && Y0 == Y1) return;
  out.push_back({int32_t(X0), int32_t(Y0), int32_t(X1), int32_t(Y1)});
}
void clip(const Grid& g, float x0, float y0, float x1, float y1, int depth, std::vector<Seg>& out) {
  const curve::Bounds& o = g.o;
  const curve::Bounds& v = g.v;
  auto in_o = [&](float x, float y) { return x >= o.x0 && x <= o.x1 && y >= o.y0 && y <= o.y1; };
  if (in_o(x0, y0) && in_o(x1, y1)) return push_snapped(x0, y0, x1, y1, out);
  const float ymn = std::min(y0, y1), ymx = std::max(y0, y1), xmn = std::min(x0, x1), xmx = std::max(x0, x1);
  if (!(ymx >= v.y0) || !(ymn <= v.y1)) return;
  if (!(xmn <= v.x1)) return;
  if (!(xmx >= v.x0)) {
    auto cl = [&](float y) { return std::min(std::max(y, o.y0), o.y1); };
    return push_snapped(-2.f, cl(y0), -2.f, cl(y1), out);
  }
  if (depth >= 400) return;
  const float mx = 0.5f * x0 + 0.5f * x1, my = 0.5f * y0 + 0.5f * y1;
  clip(g, x0, y0, mx, my, depth + 1, out);
  clip(g, mx, my, x1, y1, depth + 1, out);
}

// ------------------------------------------------------------------ coverage and compositing (the model's)
float area_right(float xa, float xb, float j) {
  auto F = [](float u) { return u <= 0 ? 0.f : (u >= 1 ? u - 0.5f : (0.5f * u) * u); };
  float u0 = (j + 1) - xa, u1 = (j + 1) - xb, du = u1 - u0;
  if (std::fabs(du) < 1e-6f) {
    float u = 0.5f * (u0 + u1);
    return u <= 0 ? 0.f : (u >= 1 ? 1.f : u);
  }
  return (F(u1) - F(u0)) / du;
}
inline bool cover(int64_t w, int rule) { return rule ? (w & 1) != 0 : w != 0; }
inline uint32_t cov_of(int64_t a, int rule) {
  if (a < 0) a = -a;
  if (rule) {
    a %= 2 * 65536;
    return uint32_t(a > 65536 ? 2 * 65536 - a : a);
  }
  return uint32_t(std::min<int64_t>(a, 65536));
}
using C4 = std::array<uint32_t, 4>;
inline C4 over(const C4& dst, const C4& c) {
  C4 r;
  t0::blend_fixed(r.data(), dst.data(), c.data());
  return r;
}
inline C4 scale(const C4& c, uint32_t cov16) {
  if (cov16 >= 65536) return c;
  C4 r;
  for (int k = 0; k < 4; ++k) r[size_t(k)] = t0::mul_fixed(c[size_t(k)], cov16 << 8);
  return r;
}
struct Frags {
  uint64_t fm[kFragments];
  C4 fc[kFragments];
  void reset() {
    for (int f = 0; f < kFragments; ++f) fm[f] = 0, fc[f] = {0, 0, 0, 0};
    fm[0] = kFullMask;
  }
  void apply_mask(uint64_t M, const C4& c, bool opaque) {
    if (!M) return;
    if (opaque) {
      int same = -1, free_slot = -1;
      for (int f = 0; f < kFragments; ++f) {
        fm[f] &= ~M;
        bool nz = fm[f] != 0;
        if (nz && same < 0 && fc[f] == c) same = f;
        if (!nz && free_slot < 0) free_slot = f;
      }
      int g = same >= 0 ? same : free_slot;
      if (g < 0) {
        uint32_t best = UINT32_MAX;
        for (int f = 0; f < kFragments; ++f) {
          uint32_t d = t0::distance_fixed(fc[f].data(), c.data());
          if (d < best) best = d, g = f;
        }
        t0::mean_fixed(fc[g].data(), uint32_t(std::popcount(fm[g])), c.data(), uint32_t(std::popcount(M)));
        fm[g] |= M;
        return;
      }
      if (g == free_slot) fc[g] = c;
      fm[g] |= M;
      return;
    }
    uint32_t occupied = 0;
    for (int f = 0; f < kFragments; ++f)
      if (fm[f]) occupied |= 1u << f;
    uint32_t taken = occupied;
    for (int f = 0; f < kFragments; ++f) {
      if (!((occupied >> f) & 1)) continue;
      uint64_t in = fm[f] & M, out = fm[f] & ~M;
      if (!in) continue;
      C4 nc = over(fc[f], c);
      if (!out) {
        fc[f] = nc;
        continue;
      }
      int g = -1;
      for (int k = 0; k < kFragments; ++k)
        if (!((taken >> k) & 1)) {
          g = k;
          break;
        }
      if (g >= 0) {
        taken |= 1u << g;
        fm[g] = in, fc[g] = nc, fm[f] = out;
      } else {
        t0::mean_fixed(fc[f].data(), uint32_t(std::popcount(out)), nc.data(), uint32_t(std::popcount(in)));
      }
    }
  }
  void apply_all(const C4& c, bool opaque) {
    if (opaque) {
      for (int f = 0; f < kFragments; ++f) fm[f] = 0;
      fm[0] = kFullMask;
      fc[0] = c;
      return;
    }
    for (int f = 0; f < kFragments; ++f) fc[f] = over(fc[f], c);
  }
  C4 mean() const {
    uint64_t acc[4] = {0, 0, 0, 0};
    for (int f = 0; f < kFragments; ++f)
      for (int k = 0; k < 4; ++k) acc[k] += uint64_t(std::popcount(fm[f])) * fc[f][size_t(k)];
    C4 r;
    for (int k = 0; k < 4; ++k) r[size_t(k)] = uint32_t((acc[k] + uint64_t(kLanes / 2)) >> kLaneShift);
    return r;
  }
};

// ------------------------------------------------------------------ per frame
struct DrawW {
  bool visible = false;
  float alpha = 0;
  C4 fixed{};
  bool opaque = false;
  int rule = 0;
  int tx0 = 0, tx1 = -1, ty0 = 0, ty1 = -1, bw = 0;
  std::vector<curve::Segment> raw;
  std::vector<Seg> segs;
  std::vector<uint32_t> cnt, first;  // per path tile: in-list count and first incidence
  std::vector<Seg> pseg;              // the incidences' segments, by path tile (copies: a tile's are contiguous)
  std::vector<int32_t> backdrop;          // per path tile, after the prefix
  std::vector<std::pair<uint32_t, uint32_t>> pairs;
  struct Ent {
    uint32_t col, pt, cnt, first;  // tile column, path tile, in-list segments (0: solid), the first in pseg
    int32_t bd;                    // the backdrop at the tile's corner
  };
  std::vector<Ent> ents;           // its path tiles that make tile entries (edged, or solid where its winding covers)
  std::vector<uint32_t> ent_row;   // per tile row of its box: the first of them
};
struct DrawHead {  // what the list phase reads of a draw, dense by draw index (DrawW spans several cache lines)
  const DrawW::Ent* ents;
  const uint32_t* ent_row;
  const Seg* pseg;
  int32_t ty0;
  uint8_t rule;
  bool opaque;
};
struct Entry {  // a tile entry with what its coverage reads, so a tile's work touches no per-draw state
  uint32_t draw, cnt;
  const Seg* seg;  // its in-list segments
  int32_t K0;      // the backdrop at the tile's corner
  uint8_t rule;
  bool opaque, edged;
};
struct DrawRule {
  int rule;
};

// a tile's edged entry being computed
struct EE {
  uint32_t draw, slot;  // slot: its index in the tile's entries
  int rule;
  int64_t K;
  uint32_t e0, e1, v0, v1;  // its edges and corr vertices in the scratch
  uint32_t rowoff[16], rowend[16];  // its row edges per pixel row: [rowoff, rowend) in the scratch
  uint16_t touch[16];
};
struct CV {  // a corr vertex: left of the tile, below its top
  int64_t y;
  int sign;
};
struct RE {  // an edge in a pixel row
  uint32_t e;
  int16_t clo, chi;  // the pixels (tile-relative columns) whose closed box it meets, unclipped to [-1, 16]
  int8_t ka, kb;     // the sample rows (lanes) it spans in the pixel row
  int8_t cc;         // the first column whose centre sample is right of it (0..16), or 17: not in the centre row
  int8_t row;
};
struct Scratch {
  std::vector<std::pair<int8_t, int8_t>> rr;  // per edge of an entry: its pixel rows in the tile
  std::vector<const void*> ev, act, act_src;
  std::vector<Edge> edges;
  std::vector<CV> cv;
  std::vector<RE> re, re2;
  std::vector<EE> ee;
  std::vector<double> dummy;
  uint64_t lane_tests = 0, lane_wide = 0;  // this render's (Counts)
  uint64_t mask_calls = 0, mask_edges = 0, mask_vecs = 0;
};

}  // namespace

struct Executor::Impl {
  cpu::SpinPool pool;
  std::vector<DrawW> draws;
  std::vector<DrawHead> heads;  // per draw, written after its geometry
  // CPUX_LEFT=0: a short row's mask pixels take every wholly-left edge as an "all" lane edge, pixel by pixel (the A/B's
  // reference); otherwise acc takes each once, when the row's pixels pass it
  const bool left_inc_ = [] {
    const char* v = std::getenv("CPUX_LEFT");
    return !(v && v[0] == '0');
  }();
  // CPUX_ROWS=0: each edge's row span computed twice and the touched columns gathered in a pass of their own (the
  // A/B's reference); otherwise the span kept from the count and the columns gathered while placing
  const bool row_merge_ = [] {
    const char* v = std::getenv("CPUX_ROWS");
    return !(v && v[0] == '0');
  }();
  // CPUX_LISTS=0: the list phase reads DrawW (the A/B's reference); otherwise the dense heads
  const bool lists_heads_ = [] {
    const char* v = std::getenv("CPUX_LISTS");
    return !(v && v[0] == '0');
  }();
  std::vector<std::vector<curve::Point>> fbuf;
  std::vector<Scratch> scratch;
  std::vector<uint32_t> band_first, band_draws, band_cnt, tile_first, tile_cost;
  std::vector<std::vector<Entry>> band_ents;  // per tile row: its tiles' entries, in tile then paint order
  std::vector<uint32_t> band_total;
  std::vector<TileCoverage> tiles;
  std::vector<std::pair<uint64_t, int>> order;  // the busy tiles (an entry reaches them), heaviest first
  // per tile row: its busy columns in column order, and their count per cost bit width (34 buckets)
  std::vector<std::vector<uint32_t>> band_busy, band_at;
  std::vector<uint32_t> band_hist, band_emit;
  std::vector<uint32_t> tile_stamp, busy_prev;  // the frame a tile was last busy in; last frame's busy tiles
  uint32_t frame_no = 0;
  bool lanes_off_ = false;  // every mask side test lane by lane in int64 (the lanes' reference)
  std::vector<uint32_t> vis;  // the draws that can show
  std::map<std::string, double> stage, stage_extra;
  float tol_ = 0.05f;
  int W_ = 0, H_ = 0, TX_ = 0, TY_ = 0;
  Counts counts;
  int32_t sxq[64], syq[64];
  int pos[4];
  int8_t lane_ge[kGrid + 2];  // the first lane whose sample row offset is >= v, for v in [0, kGrid + 1]
  const Lanes* lk = nullptr;

  explicit Impl(int threads) : pool(threads) {
    fbuf.resize(size_t(pool.size()));
    scratch.resize(size_t(pool.size()));
    const t0::SamplePattern& pat = t0::standard_pattern();
    const float* px = pat.x.data();
    const float* py = pat.y.data();
    const int* pb = pat.bits.data();
    if constexpr (kLanes == 32) px = kPat32X, py = kPat32Y, pb = kPat32Bits;
    if constexpr (kLanes == 16) px = kPat16X, py = kPat16Y, pb = kPat16Bits;
    for (int k = 0; k < kLanes; ++k) {
      sxq[k] = int32_t(std::floor(double(px[k]) * kGrid));
      syq[k] = int32_t(std::floor(double(py[k]) * kGrid));
    }
    for (int j = 0; j < 4; ++j) pos[j] = pb[j];
    lk = &lanes(sxq, syq);
    for (int v = 0; v <= kGrid + 1; ++v) {
      int k = 0;
      while (k < kLanes && syq[k] < v) ++k;
      lane_ge[v] = int8_t(k);
    }
  }

  // ---- geometry of one draw: the model's steps 1-3
  void geometry(const t0::Draw& d, DrawW& w, const Grid& grid, const curve::Bounds& view, int TX, int TY,
                float tolerance, std::vector<curve::Point>& fb) {
    w.visible = !(d.color[3] == 0.f || d.path->empty());
    w.segs.clear();
    if (!w.visible) return;
    const uint64_t gb0 = tick();
    for (int k = 0; k < 4; ++k) w.fixed[size_t(k)] = t0::to_fixed(d.color[size_t(k)] == 0.f ? 0.f : d.color[size_t(k)]);
    w.alpha = d.color[3] == 0.f ? 0.f : d.color[3];
    w.opaque = d.color[3] == 1.f;
    w.rule = d.rule == t0::FillRule::EvenOdd ? 1 : 0;
    {
      float lx0 = 1e30f, ly0 = 1e30f, lx1 = -1e30f, ly1 = -1e30f;
      for (const auto& p0 : d.path->points()) {  // G2's rule 1: denormal inputs flushed as read
        const curve::Point p = fl::flushed(p0);
        lx0 = std::min(lx0, p.x), lx1 = std::max(lx1, p.x), ly0 = std::min(ly0, p.y), ly1 = std::max(ly1, p.y);
      }
      const curve::Affine m = fl::flushed(d.transform);
      float xs[4], ys[4];
      const curve::Point cs[4] = {{lx0, ly0}, {lx1, ly0}, {lx0, ly1}, {lx1, ly1}};
      for (int k = 0; k < 4; ++k) {
        curve::Point q = m.apply(cs[k]);
        xs[k] = q.x, ys[k] = q.y;
      }
      float x0 = std::min(std::min(xs[0], xs[1]), std::min(xs[2], xs[3]));
      float x1 = std::max(std::max(xs[0], xs[1]), std::max(xs[2], xs[3]));
      float y0 = std::min(std::min(ys[0], ys[1]), std::min(ys[2], ys[3]));
      float y1 = std::max(std::max(ys[0], ys[1]), std::max(ys[2], ys[3]));
      float mag = std::max(std::max(std::max(std::fabs(x0), std::fabs(x1)), std::max(std::fabs(y0), std::fabs(y1))),
                           std::max(std::fabs(m.e), std::fabs(m.f)));
      float margin = 1.f + mag * 0x1p-16f;
      auto tile_of = [](float v, int n) {
        float t = std::floor(v * 0.0625f);
        if (!(t >= 0.f)) return -1;
        if (t >= float(n)) return n;
        return int(t);
      };
      int a = tile_of(x0 - margin, TX), b = tile_of(x1 + margin, TX), c = tile_of(y0 - margin, TY), e = tile_of(y1 + margin, TY);
      w.tx0 = std::max(a, 0), w.tx1 = std::min(b, TX - 1), w.ty0 = std::max(c, 0), w.ty1 = std::min(e, TY - 1);
    }
    if (w.tx0 > w.tx1 || w.ty0 > w.ty1) {
      w.visible = false;
      return;
    }
    PT(kPBounds, gb0);
    w.raw.clear();
    curve::Bounds bb;
    uint64_t g0 = tick();
    fl::flatten(*d.path, d.transform, tolerance, w.raw, {&bb, &view, nullptr}, fb);
    PT(kPFlatten, g0);
    g0 = tick();
    for (const auto& s : w.raw) clip(grid, s.x0, s.y0, s.x1, s.y1, 0, w.segs);
    PT(kPSnap, g0);
    g0 = tick();
    const int bw = w.tx1 - w.tx0 + 1, bh = w.ty1 - w.ty0 + 1;
    w.bw = bw;
    const size_t npt = size_t(bw) * size_t(bh);
    w.cnt.assign(npt, 0);
    w.backdrop.assign(npt, 0);
    w.pairs.clear();
    const int64_t X0 = int64_t(w.tx0) * kTileGrid, X1 = X0 + kTileGrid;  // the one column's sides, when bw is 1
    for (uint32_t si = 0; si < w.segs.size(); ++si) {
      const Edge e = edge_of(w.segs[si]);
      const int64_t ymin = e.yt, ymax = e.yt + e.dy;
      int r0 = int(std::max<int64_t>(fdiv(ymin, kTileGrid), w.ty0)), r1 = int(std::min<int64_t>(fdiv(ymax, kTileGrid), w.ty1));
      for (int r = r0; r <= r1; ++r) {
        XRange xr;
        if (!x_in_band(e, int64_t(r) * kTileGrid, int64_t(r + 1) * kTileGrid, xr)) continue;
        if (bw == 1) {  // one column: c0 <= c1 exactly when floor(lo / (den T)) <= tx0 <= floor(hi / (den T)), by products
          if (xr.lo < X1 * xr.den && xr.hi >= X0 * xr.den) {
            const uint32_t pt = uint32_t(r - w.ty0);
            w.cnt[pt] += 1;
            w.pairs.push_back({pt, si});
          }
          continue;
        }
        int c0 = int(std::max<int64_t>(fdiv(xr.lo, xr.den * kTileGrid), w.tx0));
        int c1 = int(std::min<int64_t>(fdiv(xr.hi, xr.den * kTileGrid), w.tx1));
        for (int c = c0; c <= c1; ++c) {
          uint32_t pt = uint32_t((r - w.ty0) * bw + (c - w.tx0));
          w.cnt[pt] += 1;
          w.pairs.push_back({pt, si});
        }
      }
      if (e.dy > 0) {
        int q0 = int(std::max<int64_t>(fdiv(ymin + kTileGrid - 1, kTileGrid), w.ty0));
        int q1 = int(std::min<int64_t>(fdiv(ymax - 1, kTileGrid), w.ty1));
        for (int r = q0; r <= q1; ++r) {
          int64_t top = int64_t(r) * kTileGrid;
          int64_t Q = e.xt * e.dy + (top - e.yt) * e.dx;
          int64_t t = fdiv(Q, e.dy * kTileGrid) + 1;
          if (t < w.tx0) t = w.tx0;
          if (t > w.tx1) continue;
          w.backdrop[size_t((r - w.ty0) * bw + (int(t) - w.tx0))] += e.dir;
        }
      }
    }
    for (int r = 0; r < bh; ++r) {
      int32_t acc = 0;
      for (int c = 0; c < bw; ++c) {
        acc += w.backdrop[size_t(r * bw + c)];
        w.backdrop[size_t(r * bw + c)] = acc;
      }
    }
    PT(kPBin, g0);
    g0 = tick();
    // incidences by path tile, each tile's in segment order (a stable counting sort of the pairs)
    w.first.assign(npt + 1, 0);
    for (size_t pt = 0; pt < npt; ++pt) w.first[pt + 1] = w.first[pt] + w.cnt[pt];
    w.pseg.resize(w.pairs.size());
    if (npt == 1) {  // one path tile: the pairs are already in segment order
      for (size_t k = 0; k < w.pairs.size(); ++k) w.pseg[k] = w.segs[w.pairs[k].second];
    } else {
      std::vector<uint32_t>& at = w.cnt;  // reused as cursors, then restored
      for (size_t pt = 0; pt < npt; ++pt) at[pt] = w.first[pt];
      for (const auto& [pt, si] : w.pairs) w.pseg[at[pt]++] = w.segs[si];
      for (size_t pt = 0; pt < npt; ++pt) at[pt] -= w.first[pt];
    }
    // the path tiles that make entries, row by row
    w.ents.clear();
    w.ent_row.assign(size_t(bh) + 1, 0);
    for (int r = 0; r < bh; ++r) {
      for (int cc = 0; cc < bw; ++cc) {
        const uint32_t pt = uint32_t(r * bw + cc);
        if (w.cnt[pt] > 0 || cover(w.backdrop[pt], w.rule))
          w.ents.push_back({uint32_t(w.tx0 + cc), pt, w.cnt[pt], w.first[pt], w.backdrop[pt]});
      }
      w.ent_row[size_t(r) + 1] = uint32_t(w.ents.size());
    }
    PT(kPBinSort, g0);
  }

  // ---- the coverage of one tile
  void coverage(int ti, int TX, int W, int H, Scratch& s, TileCoverage& out) {
#ifdef CPUX_PROF
    const uint64_t tt0 = tick();
    for (auto& x : tl_prof) x = 0;
    for (auto& x : tl_cnt) x = 0;
#endif
    coverage_(ti, TX, W, H, s, out);
#ifdef CPUX_PROF
    tl_prof[kPGather] = tick() - tt0;
    for (int k = 0; k < kPSlots; ++k) g_prof[k] += tl_prof[k];
    for (int k = 0; k < kCnt; ++k) g_cnt[k] += tl_cnt[k];
#endif
  }
  void coverage_(int ti, int TX, int W, int H, Scratch& s, TileCoverage& out) {
    const int tx = ti % TX, ty = ti / TX;
    const int64_t L = int64_t(tx) * kTileGrid, top = int64_t(ty) * kTileGrid;
    const Entry* all = band_ents[size_t(ty)].data() + tile_first[size_t(ti)];
    const size_t n = (tx + 1 < TX ? tile_first[size_t(ti) + 1] : band_total[size_t(ty)]) - tile_first[size_t(ti)];
    out.entries.clear();
    out.records.clear();
    std::memset(out.complex, 0, sizeof out.complex);
    size_t cut = 0;
    for (size_t i = n; i-- > 0;)
      if (!all[i].edged && all[i].opaque) {
        cut = i;
        break;
      }
    // the in-frame pixels of the tile, per row
    const int wcols = std::min(kTile, W - tx * kTile), hrows = std::min(kTile, H - ty * kTile);
    const uint16_t colmask = uint16_t((1u << wcols) - 1);
    tl_cnt[0] += n - cut;
    // gather the edged entries: their edges, K, corr vertices, row edges, touch bitmaps
    s.edges.clear();
    s.cv.clear();
    s.re.clear();
    s.ee.clear();
    for (size_t i = cut; i < n; ++i) {
      TileCoverage::Entry oe{};
      oe.draw = all[i].draw;
      oe.solid = !all[i].edged;
      oe.opaque = all[i].opaque;
      out.entries.push_back(oe);
      if (!all[i].edged) continue;
      EE ee{};
      ee.draw = all[i].draw;
      ee.rule = all[i].rule;
      ee.slot = uint32_t(out.entries.size() - 1);
      ee.e0 = uint32_t(s.edges.size());
      ee.v0 = uint32_t(s.cv.size());
      int64_t K = all[i].K0;
      for (uint32_t k = 0; k < all[i].cnt; ++k) {
        const Edge e = edge_of(all[i].seg[k]);
        if (in_rows(e, top) && right_of(e, L, top)) K -= e.dir;
        if (e.sx < L && e.sy > top) s.cv.push_back({e.sy, -1});
        if (e.ex < L && e.ey > top) s.cv.push_back({e.ey, +1});
        s.edges.push_back(e);
      }
      ee.K = K;
      ee.e1 = uint32_t(s.edges.size());
      ee.v1 = uint32_t(s.cv.size());
      uint64_t tr = tick();
      // row edges, placed by row directly: per row a capacity from the edges' row spans, then the edges in order
      uint32_t cap[16] = {};
      if (row_merge_) {
        s.rr.resize(ee.e1 - ee.e0);
        for (uint32_t ei = ee.e0; ei < ee.e1; ++ei) {
          const Edge& e = s.edges[ei];
          const int rlo = int(std::max<int64_t>(cdiv(e.yt - top, kGrid) - 1, 0));
          const int rhi = int(std::min<int64_t>(fdiv(e.yt + e.dy - top, kGrid), 15));
          s.rr[ei - ee.e0] = {int8_t(rlo), int8_t(rhi)};
          for (int r = rlo; r <= rhi; ++r) ++cap[r];
        }
      } else {
        for (uint32_t ei = ee.e0; ei < ee.e1; ++ei) {
          const Edge& e = s.edges[ei];
          const int rlo = int(std::max<int64_t>(cdiv(e.yt - top, kGrid) - 1, 0));
          const int rhi = int(std::min<int64_t>(fdiv(e.yt + e.dy - top, kGrid), 15));
          for (int r = rlo; r <= rhi; ++r) ++cap[r];
        }
      }
      uint32_t tb[16] = {};  // per row, the touched columns (row_merge_: gathered while placing)
      {
        uint32_t a = uint32_t(s.re.size());
        for (int r = 0; r < 16; ++r) ee.rowoff[r] = ee.rowend[r] = a, a += cap[r];
        s.re.resize(a);
      }
      size_t nre = 0;
      for (uint32_t ei = ee.e0; ei < ee.e1; ++ei) {
        const Edge& e = s.edges[ei];
        const int64_t ymin = e.yt, ymax = e.yt + e.dy;
        const int64_t Dq = int64_t(kGrid) * (e.dy == 0 ? 1 : e.dy);
        const double inv = 1.0 / double(Dq);
        int rlo, rhi;
        if (row_merge_) {
          rlo = s.rr[ei - ee.e0].first, rhi = s.rr[ei - ee.e0].second;
        } else {
          rlo = int(std::max<int64_t>(cdiv(ymin - top, kGrid) - 1, 0));
          rhi = int(std::min<int64_t>(fdiv(ymax - top, kGrid), 15));
        }
        for (int r = rlo; r <= rhi; ++r) {
          const int64_t Yp0 = top + int64_t(r) * kGrid, Yp1 = Yp0 + kGrid;
          XRange xr;
          if (!x_in_band(e, Yp0, Yp1, xr)) continue;
          const int64_t D = int64_t(kGrid) * xr.den;
          const int64_t lo = xr.lo - L * xr.den, hi = xr.hi - L * xr.den;
          RE& re = s.re[ee.rowend[r]++];
          re.e = ei;
          re.clo = int16_t(std::clamp<int64_t>(-fdivr(-lo, D, inv) - 1, -1, 16));
          re.chi = int16_t(std::clamp<int64_t>(fdivr(hi, D, inv), -1, 16));
          re.row = int8_t(r);
          if (row_merge_) {
            const int ca = std::max<int>(re.clo, 0), cb = std::min<int>(re.chi, 15);
            if (ca <= cb) tb[r] |= ((1u << (cb - ca + 1)) - 1) << ca;
          }
          re.ka = 0, re.kb = -1, re.cc = 17;
          if (e.dir != 0) {
            const int64_t a = e.yt - Yp0, b = e.yt + e.dy - Yp0;
            re.ka = lane_ge[std::clamp<int64_t>(a, 0, kGrid + 1)];
            re.kb = int8_t(lane_ge[std::clamp<int64_t>(b, 0, kGrid + 1)] - 1);
            const int64_t Y = Yp0 + kHalf;
            if (in_rows(e, Y)) {
              const int64_t P = (Y - e.yt) * e.dx - (L + kHalf - e.xt) * e.dy;
              re.cc = int8_t(std::clamp<int64_t>(fdivr(P, Dq, inv) + 1, 0, 16));
            }
          }
          ++nre;
        }
      }
      for (int r = 0; r < 16; ++r) {
        uint32_t t = tb[r];
        if (!row_merge_)
          for (uint32_t k = ee.rowoff[r]; k < ee.rowend[r]; ++k) {
            const RE& re = s.re[k];
            const int a = std::max<int>(re.clo, 0), b = std::min<int>(re.chi, 15);
            if (a <= b) t |= ((1u << (b - a + 1)) - 1) << a;
          }
        ee.touch[r] = uint16_t(r < hrows ? (t & colmask) : 0);
      }
      PT(kPRowEdges, tr);
      tl_cnt[2] += nre;
      s.ee.push_back(ee);
    }
    // complex pixels: two or more edged entries touch them
    {
      uint16_t once[16] = {}, twice[16] = {};
      for (const EE& ee : s.ee)
        for (int r = 0; r < 16; ++r) {
          twice[r] |= once[r] & ee.touch[r];
          once[r] |= ee.touch[r];
        }
      if constexpr (kNoMask) std::memset(twice, 0, sizeof twice);  // no complex pixels: every one composites per draw
#ifdef CPUX_PROF
      for (int r = 0; r < 16; ++r) tl_cnt[8] += uint64_t(std::popcount(twice[r]));
#endif
      std::memcpy(out.complex, twice, sizeof twice);
    }
    // per edged entry: the uniform pixels it covers, and a record per touched pixel
    for (EE& ee : s.ee) {
      const DrawRule w{ee.rule};
      TileCoverage::Entry& oe = out.entries[ee.slot];
      oe.rec = uint32_t(out.records.size());
      std::memcpy(oe.touched, ee.touch, sizeof ee.touch);
      // the winding at each row's centre line left of the tile: K and the corr vertices at or above it, by prefix
      int64_t base_r[17];
      {
        int32_t dk[17] = {};
        for (uint32_t v = ee.v0; v < ee.v1; ++v)
          dk[std::clamp<int64_t>(cdiv(s.cv[v].y - top - kHalf, kGrid), 0, 16)] += s.cv[v].sign;
        int64_t a = ee.K;
        for (int r = 0; r < 17; ++r) a += dk[r], base_r[r] = a;
      }
      for (int r = 0; r < 16; ++r) {
        oe.covered[r] = 0;
        if (r >= hrows) continue;
        const int64_t Yp0 = top + int64_t(r) * kGrid, Yp1 = Yp0 + kGrid;
        const RE* rb = s.re.data() + ee.rowoff[r];
        const RE* rendp = s.re.data() + ee.rowend[r];
        const uint64_t tc0 = tick();
        // centre windings: constant between the columns where an edge crosses the centre line
        const uint16_t untouched = uint16_t(~ee.touch[r] & colmask);
        if (untouched) {
          int32_t delta[18];
          uint32_t dm = 0;
          for (const RE* p = rb; p < rendp; ++p)
            if (p->cc <= 16) {
              const int c = p->cc;
              if (!((dm >> c) & 1)) delta[c] = 0, dm |= 1u << c;
              delta[c] += s.edges[p->e].dir;
            }
          int64_t wv = base_r[r];
          uint32_t covered = 0;
          int c0 = 0;
          while (true) {
            const int c1 = dm ? std::countr_zero(dm) : 16;
            if (c1 > c0 && cover(wv, w.rule)) covered |= ((1u << std::min(c1, 16)) - 1) & ~((1u << c0) - 1);
            if (!dm || c1 >= 16) break;
            wv += delta[c1];
            dm &= dm - 1;
            c0 = c1;
          }
          oe.covered[r] = uint16_t(covered & untouched);
        }
        PT(kPCentre, tc0);
        const uint64_t tr0 = tick();
        if (ee.touch[r]) row_records(ee, w, r, L, Yp0, Yp1, rb, rendp, out.complex[r], s, out.records);
        PT(kPRecords, tr0);
        tl_cnt[3] += std::popcount(ee.touch[r]);
      }
    }
  }

  // The chain test (the model's): the draw's edges meeting the pixel form one open chain, linked end to start, joints
  // in the closed pixel, no fold back, monotone in x or in y; at most kMaxShortcut of them.
  static bool chain(const Edge* const* in, int nn, int64_t Xp0, int64_t Xp1, int64_t Yp0, int64_t Yp1) {
    if (nn < 2) return true;
    bool analytic = true;
    int next[kMaxShortcut], prevc[kMaxShortcut] = {};
    for (int a = 0; a < nn && analytic; ++a) {
      next[a] = -1;
      for (int b = 0; b < nn; ++b)
        if (b != a && in[b]->sx == in[a]->ex && in[b]->sy == in[a]->ey) {
          if (next[a] >= 0) analytic = false;
          next[a] = b;
        }
      if (next[a] >= 0) ++prevc[next[a]];
    }
    int heads = 0, head = 0;
    for (int a = 0; a < nn && analytic; ++a) {
      if (prevc[a] > 1) analytic = false;
      if (prevc[a] == 0) ++heads, head = a;
    }
    if (analytic && heads > 1) analytic = false;
    int order[kMaxShortcut], len = 0;
    if (analytic) {
      int a = heads == 1 ? head : 0;
      for (int k = 0; k < nn && a >= 0; ++k) {
        order[len++] = a;
        a = next[a];
        if (a == order[0]) break;
      }
      if (len != nn) analytic = false;
    }
    const bool closed = analytic && heads == 0;
    for (int k = 0; analytic && k + (closed ? 0 : 1) < nn; ++k) {
      const Edge& a = *in[size_t(order[k])];
      const Edge& b = *in[size_t(order[(k + 1) % nn])];
      if (a.ex < Xp0 || a.ex > Xp1 || a.ey < Yp0 || a.ey > Yp1) analytic = false;
      int64_t ux = a.ex - a.sx, uy = a.ey - a.sy, vx = b.ex - b.sx, vy = b.ey - b.sy;
      if (ux * vy - uy * vx == 0 && ux * vx + uy * vy < 0) analytic = false;
    }
    if (analytic && closed) analytic = false;
    bool xp = true, xn = true, yp = true, yn = true;
    for (int k = 0; analytic && k < nn; ++k) {
      const Edge& a = *in[size_t(k)];
      xp = xp && a.ex >= a.sx, xn = xn && a.ex <= a.sx, yp = yp && a.ey >= a.sy, yn = yn && a.ey <= a.sy;
    }
    if (analytic && !(xp || xn || yp || yn)) analytic = false;
    return analytic;
  }

  // The records of one edged entry's touched pixels in one pixel row, in column order.
  // The winding at a sample is K, the corr vertices at or above its row, the edges wholly left of its pixel over its
  // row (column > chi), and the side tests of the edges meeting its pixel (clo <= column <= chi); an edge right of
  // the pixel (column < clo) adds nothing. The winding integral over the pixel likewise: K, the corr vertices' areas,
  // the wholly-left edges' integer parts and the meeting edges' float parts, each rounded alone; integer sums, so the
  // order is free. The wholly-left parts are swept along the row as events at column chi + 1.
  // The side test f = (X - xt) dy - (Y - yt) dx splits as F (per edge and pixel, int64) + G_k (per sample:
  // sx_k dy - sy_k dx, |G_k| < 2^30 when |dx|, |dy| < 2^21), so a sample's test is an int32 comparison unless |F|
  // decides it alone.
  void row_records(const EE& ee, const DrawRule& w, int r, int64_t L, int64_t Yp0, int64_t Yp1, const RE* rb,
                   const RE* rend, uint16_t cxrow, Scratch& s, std::vector<uint32_t>& rec) const {
    const uint16_t T = ee.touch[r];
    const int lastc = 31 - std::countl_zero(uint32_t(T));
    // per row: the four 3D lanes' bases and the area base (K and the corr vertices)
    int32_t w4[4];
    int64_t Abase = ee.K * 65536;
    for (int j = 0; j < 4; ++j) w4[j] = int32_t(ee.K);
    for (uint32_t q = ee.v0; q < ee.v1; ++q) {
      const CV& v = s.cv[q];
      Abase += v.sign * std::clamp<int64_t>(Yp1 - v.y, 0, kGrid) * kAreaUnit;
      for (int j = 0; j < 4; ++j)
        if (v.y <= Yp0 + syq[pos[j]]) w4[j] += v.sign;
    }
    if (rend - rb <= 12) return row_direct(ee, w, T, cxrow, L, Yp0, Yp1, rb, rend, s, rec, w4, Abase);
    // events: the edges (dir != 0) that become wholly left at column chi + 1 (0..15)
    std::vector<const void*>& ev = s.ev;
    uint32_t start[18] = {};
    for (const RE* p = rb; p < rend; ++p)
      if (s.edges[p->e].dir != 0 && p->chi + 1 <= lastc) ++start[std::max(p->chi + 1, 0) + 1];
    for (int b = 0; b < 17; ++b) start[b + 1] += start[b];
    ev.resize(start[17]);
    {
      uint32_t at[17];
      for (int b = 0; b < 17; ++b) at[b] = start[b];
      for (const RE* p = rb; p < rend; ++p)
        if (s.edges[p->e].dir != 0 && p->chi + 1 <= lastc) ev[at[std::max(p->chi + 1, 0)]++] = p;
    }
    alignas(64) int32_t acc[64];
    int done_col = 0;
    const bool any_mask = (T & cxrow) != 0 || true;  // a simple pixel can need a mask too (not a chain)
    bool have_acc = false;
    auto make_acc = [&] {
      init_acc(acc, ee, Yp0, s);
      // the events of the columns already passed
      for (uint32_t k = 0; k < start[done_col]; ++k)
        { const RE* q = static_cast<const RE*>(ev[k]); lk->add_range(acc, q->ka, q->kb, int32_t(s.edges[q->e].dir)); }
      have_acc = true;
    };
    (void)any_mask;
    int64_t Aleft = 0;
    // the edges meeting some pixel of the row, by first column (clo clamped to 0), for the active list
    uint32_t astart[18] = {};
    for (const RE* p = rb; p < rend; ++p)
      if (p->chi >= 0 && p->clo <= lastc) ++astart[std::max<int>(p->clo, 0) + 1];
    for (int b = 0; b < 17; ++b) astart[b + 1] += astart[b];
    s.act_src.resize(astart[17]);
    {
      uint32_t at[17];
      for (int b = 0; b < 17; ++b) at[b] = astart[b];
      for (const RE* p = rb; p < rend; ++p)
        if (p->chi >= 0 && p->clo <= lastc) s.act_src[at[std::max<int>(p->clo, 0)]++] = p;
    }
    std::vector<const void*>& act = s.act;
    act.clear();
    const RE* touching[64];
    for (int c = 0; c <= lastc; ++c) {
      // the events at column c
      for (uint32_t k = start[c]; k < start[c + 1]; ++k) {
        const RE& p = *static_cast<const RE*>(ev[k]);
        const Edge& e = s.edges[p.e];
        const int64_t ya = std::max(e.yt, Yp0), yb = std::min(e.yt + e.dy, Yp1);
        if (ya < yb) Aleft += e.dir * (yb - ya) * kAreaUnit;
        for (int j = 0; j < 4; ++j)
          if (pos[j] >= p.ka && pos[j] <= p.kb) w4[j] += e.dir;
        if (have_acc) lk->add_range(acc, p.ka, p.kb, int32_t(e.dir));
      }
      done_col = c + 1;
      if (!((T >> c) & 1)) continue;
      const int64_t Xp0 = L + int64_t(c) * kGrid, Xp1 = Xp0 + kGrid;
      // the edges meeting the pixel: the active list, kept along the row (added at clo, dropped after chi)
      for (uint32_t k = astart[c]; k < astart[c + 1]; ++k) act.push_back(s.act_src[k]);
      {
        size_t m = 0;
        for (size_t k = 0; k < act.size(); ++k)
          if (static_cast<const RE*>(act[k])->chi >= c) act[m++] = act[k];
        act.resize(m);
      }
      const int nt = int(std::min<size_t>(act.size(), 64));
      const bool over64 = act.size() > 64;
      for (int k = 0; k < nt; ++k) touching[k] = static_cast<const RE*>(act[size_t(k)]);
      const bool cx = (cxrow >> c) & 1;
      bool an = kNoMask;
      if (!kNoMask && !cx && !over64 && nt <= kMaxShortcut) {
        const Edge* in[kMaxShortcut];
        for (int k = 0; k < nt; ++k) in[k] = &s.edges[touching[k]->e];
        an = chain(in, nt, Xp0, Xp1, Yp0, Yp1);
      }
      if (an) {
        const uint64_t ta0 = tick();
        int64_t A = Abase + Aleft;
        int32_t wj[4] = {w4[0], w4[1], w4[2], w4[3]};
        const int na = kNoMask ? int(act.size()) : nt;  // no masks: every edge meeting the pixel, beyond 64 too
        for (int k = 0; k < na; ++k) {
          const RE& p = kNoMask ? *static_cast<const RE*>(act[size_t(k)]) : *touching[k];
          const Edge& e = s.edges[p.e];
          if (e.dir == 0) continue;
          for (int j = 0; j < 4; ++j)
            if (pos[j] >= p.ka && pos[j] <= p.kb && right_of(e, Xp0 + sxq[pos[j]], Yp0 + syq[pos[j]])) wj[j] += e.dir;
          A += e.dir * area_part(e, Xp0, Xp1, Yp0, Yp1);
        }
        unsigned bits = 0;
        for (int j = 0; j < 4; ++j)
          if (cover(wj[j], w.rule)) bits |= 1u << j;
        rec.push_back(cov_of(A, w.rule) | (bits << 17));
        PT(kPAnalytic, ta0);
        continue;
      }
      // a mask: the lanes
      const uint64_t tmp0 = tick();
      if (!have_acc) make_acc();
      LaneEdge le[96];
      int nle = 0;
      alignas(64) int32_t wl[64];
      const int32_t* basep = acc;
      bool copied = false;
      auto test = [&](const RE& p) {
        const Edge& e = s.edges[p.e];
        if (e.dir == 0 || p.ka > p.kb) return;
        const int64_t F = (Xp0 - e.xt) * e.dy - (Yp0 - e.yt) * e.dx;
        const bool small = !lanes_off_ && e.dy < kLaneSpan && e.dx < kLaneSpan && e.dx > -kLaneSpan;
        ++s.lane_tests, s.lane_wide += small ? 0 : 1;
        if (small && F <= -kLaneDecide) return;  // every sample left of it
        if (!small || nle == 96) {                        // the int64 test, lane by lane
          if (!copied) std::memcpy(wl, basep, sizeof wl), basep = wl, copied = true;
          for (int k = p.ka; k <= p.kb; ++k)
            if (right_of(e, Xp0 + sxq[k], Yp0 + syq[k])) wl[k] += e.dir;
          return;
        }
        const bool all = F >= kLaneDecide;
        le[nle++] = {int32_t(all ? 0 : -F), int32_t(e.dy), int32_t(e.dx), int32_t(e.dir), p.ka, p.kb, all ? 1 : 0};
      };
      if (over64) {
        for (const RE* p = rb; p < rend; ++p)
          if (c >= p->clo && c <= p->chi) test(*p);
      } else {
        for (int k = 0; k < nt; ++k) test(*touching[k]);
      }
#ifdef CPUX_PROF
      {  // what the mask call works on: edges, and the 4-lane vectors their ranges cover
        uint32_t dv = 0;
        for (int q = 0; q < nle; ++q) dv |= ((2u << (le[q].kb >> 2)) - 1) & ~((1u << (le[q].ka >> 2)) - 1);
        ++s.mask_calls, s.mask_edges += uint64_t(nle), s.mask_vecs += uint64_t(std::popcount(dv));
      }
#endif
      const uint64_t tm0 = tick();
      const uint64_t M = lk->mask(basep, le, nle, w.rule);
      PT(kPMask, tm0);
      if (cx) {
        rec.push_back(uint32_t(M));
        rec.push_back(uint32_t(M >> 32));
      } else {
        unsigned bits = 0;
        for (int j = 0; j < 4; ++j) bits |= unsigned((M >> pos[j]) & 1) << j;
        rec.push_back((uint32_t(std::popcount(M)) * uint32_t(65536 / kLanes)) | (bits << 17));
      }
      PT(kPMaskPx, tmp0);
      ++tl_cnt[4];
#ifdef CPUX_PROF
      if (cx) ++tl_cnt[5];
      else if (over64) ++tl_cnt[6];
      else if (nt > kMaxShortcut) ++tl_cnt[7];
#endif
    }
  }

  // The 64 lanes' windings before the row's edges: K, and each corner vertex's sign on the lanes from its first sample
  // row on (the vertex's lane_ge; 64: none). The same integers as the prefix sum of per-lane deltas, without it.
  void init_acc(int32_t* acc, const EE& ee, int64_t Yp0, const Scratch& s) const {
    std::fill(acc, acc + kLanes, int32_t(ee.K));
    for (uint32_t v = ee.v0; v < ee.v1; ++v) {
      const int k = lane_ge[std::clamp<int64_t>(s.cv[v].y - Yp0, 0, kGrid + 1)];
      if (k < kLanes) lk->add_range(acc, k, kLanes - 1, s.cv[v].sign);
    }
  }

  // A short row: per pixel, every edge of the row once (wholly left: its integer area and its lanes; meeting the
  // pixel: tested; right of it: nothing).
  void row_direct(const EE& ee, const DrawRule& w, uint16_t T, uint16_t cxrow, int64_t L, int64_t Yp0, int64_t Yp1,
                  const RE* rb, const RE* rend, Scratch& s, std::vector<uint32_t>& rec, const int32_t* w4,
                  int64_t Abase) const {
    alignas(64) int32_t acc[64];
    bool have_acc = false;
    uint16_t left_in = 0;  // left_inc_: the row edges (bit i: rb[i]) acc already holds as wholly left
    // per column, the row edges meeting it (bit i: rb[i]), so a pixel gathers them in row order without a scan
    uint16_t cm[16] = {};
    for (int i = 0; i < int(rend - rb); ++i)
      for (int c = std::max<int>(rb[i].clo, 0), ce = std::min<int>(rb[i].chi, 15); c <= ce; ++c) cm[c] |= uint16_t(1u << i);
    uint16_t t = T;
    while (t) {
      const int c = std::countr_zero(t);
      t &= uint16_t(t - 1);
      const int64_t Xp0 = L + int64_t(c) * kGrid, Xp1 = Xp0 + kGrid;
      const RE* touching[12];
      int nt = 0;
      for (uint32_t m = cm[c]; m; m &= m - 1) touching[nt++] = rb + std::countr_zero(m);
      const bool cx = (cxrow >> c) & 1;
      bool an = kNoMask;
      if (!kNoMask && !cx && nt <= kMaxShortcut) {
        const Edge* in[kMaxShortcut];
        for (int k = 0; k < nt; ++k) in[k] = &s.edges[touching[k]->e];
        an = chain(in, nt, Xp0, Xp1, Yp0, Yp1);
      }
      if (an) {
        const uint64_t ta0 = tick();
        int64_t A = Abase;
        int32_t wj[4] = {w4[0], w4[1], w4[2], w4[3]};
        for (const RE* p = rb; p < rend; ++p) {
          const Edge& e = s.edges[p->e];
          if (e.dir == 0 || c < p->clo) continue;
          if (c > p->chi) {
            const int64_t ya = std::max(e.yt, Yp0), yb = std::min(e.yt + e.dy, Yp1);
            if (ya < yb) A += e.dir * (yb - ya) * kAreaUnit;
            for (int j = 0; j < 4; ++j)
              if (pos[j] >= p->ka && pos[j] <= p->kb) wj[j] += e.dir;
            continue;
          }
          for (int j = 0; j < 4; ++j)
            if (pos[j] >= p->ka && pos[j] <= p->kb && right_of(e, Xp0 + sxq[pos[j]], Yp0 + syq[pos[j]])) wj[j] += e.dir;
          A += e.dir * area_part(e, Xp0, Xp1, Yp0, Yp1);
        }
        unsigned bits = 0;
        for (int j = 0; j < 4; ++j)
          if (cover(wj[j], w.rule)) bits |= 1u << j;
        rec.push_back(cov_of(A, w.rule) | (bits << 17));
        PT(kPAnalytic, ta0);
        continue;
      }
      const uint64_t tmp0 = tick();
      if (!have_acc) {
        init_acc(acc, ee, Yp0, s);
        have_acc = true;
      }
      if (left_inc_)  // the edges wholly left of this pixel (c >= clo, c > chi) into acc, each once along the row
        for (int i = 0; i < int(rend - rb); ++i) {
          const RE& p = rb[i];
          if (((left_in >> i) & 1) || c < p.clo || c <= p.chi) continue;
          const Edge& e = s.edges[p.e];
          if (e.dir == 0 || p.ka > p.kb) continue;
          lk->add_range(acc, p.ka, p.kb, int32_t(e.dir));
          left_in |= uint16_t(1u << i);
        }
      LaneEdge le[12];
      int nle = 0;
      alignas(64) int32_t wl[64];
      const int32_t* basep = acc;
      bool copied = false;
      for (const RE* p = rb; p < rend; ++p) {
        const Edge& e = s.edges[p->e];
        if (e.dir == 0 || p->ka > p->kb || c < p->clo) continue;
        if (c > p->chi) {
          if (!left_inc_) le[nle++] = {0, 0, 0, int32_t(e.dir), p->ka, p->kb, 1};
          continue;
        }
        const int64_t F = (Xp0 - e.xt) * e.dy - (Yp0 - e.yt) * e.dx;
        const bool small = !lanes_off_ && e.dy < kLaneSpan && e.dx < kLaneSpan && e.dx > -kLaneSpan;
        ++s.lane_tests, s.lane_wide += small ? 0 : 1;
        if (small && F <= -kLaneDecide) continue;
        if (!small) {
          if (!copied) std::memcpy(wl, basep, sizeof wl), basep = wl, copied = true;
          for (int k = p->ka; k <= p->kb; ++k)
            if (right_of(e, Xp0 + sxq[k], Yp0 + syq[k])) wl[k] += e.dir;
          continue;
        }
        const bool all = F >= kLaneDecide;
        le[nle++] = {int32_t(all ? 0 : -F), int32_t(e.dy), int32_t(e.dx), int32_t(e.dir), p->ka, p->kb, all ? 1 : 0};
      }
#ifdef CPUX_PROF
      {  // what the mask call works on: edges, and the 4-lane vectors their ranges cover
        uint32_t dv = 0;
        for (int q = 0; q < nle; ++q) dv |= ((2u << (le[q].kb >> 2)) - 1) & ~((1u << (le[q].ka >> 2)) - 1);
        ++s.mask_calls, s.mask_edges += uint64_t(nle), s.mask_vecs += uint64_t(std::popcount(dv));
      }
#endif
      const uint64_t tm0 = tick();
      const uint64_t M = lk->mask(basep, le, nle, w.rule);
      PT(kPMask, tm0);
      if (cx) {
        rec.push_back(uint32_t(M));
        rec.push_back(uint32_t(M >> 32));
      } else {
        unsigned bits = 0;
        for (int j = 0; j < 4; ++j) bits |= unsigned((M >> pos[j]) & 1) << j;
        rec.push_back((uint32_t(std::popcount(M)) * uint32_t(65536 / kLanes)) | (bits << 17));
      }
      PT(kPMaskPx, tmp0);
      ++tl_cnt[4];
#ifdef CPUX_PROF
      if (cx) ++tl_cnt[5];
      else if (nt > kMaxShortcut) ++tl_cnt[7];
#endif
    }
  }

  // One edge's part of a pixel's winding integral (2^16 a pixel; the model's, for an edge meeting the pixel row).
  static int64_t area_part(const Edge& e, int64_t Xp0, int64_t Xp1, int64_t Yp0, int64_t Yp1) {
    const int64_t ya = std::max(e.yt, Yp0), yb = std::min(e.yt + e.dy, Yp1);
    if (ya >= yb) return 0;
    const int64_t na = e.xt * e.dy + (ya - e.yt) * e.dx, nb = e.xt * e.dy + (yb - e.yt) * e.dx;
    const int64_t lo = std::min(na, nb), hi = std::max(na, nb);
    if (hi <= Xp0 * e.dy) return (yb - ya) * kAreaUnit;
    if (lo >= Xp1 * e.dy) return 0;
    const float sl = float(e.dx) / float(e.dy);
    float xa, xb;
    if (ya - e.yt <= e.yt + e.dy - yb) {
      const float x0 = float(e.xt - Xp0);
      xa = x0 + float(ya - e.yt) * sl;
      xb = x0 + float(yb - e.yt) * sl;
    } else {
      const float x1 = float(e.xt + e.dx - Xp0);
      xa = x1 - float(e.yt + e.dy - ya) * sl;
      xb = x1 - float(e.yt + e.dy - yb) * sl;
    }
    const float h = float(yb - ya) * kInvGrid;
    const float v = h * area_right(xa * kInvGrid, xb * kInvGrid, 0.f);
    return int64_t(std::floor(v * 65536.f + 0.5f));
  }

  // ---- the kept form and the coverage key (post-render, from the retained lists)
  static uint32_t hash_lane(uint32_t lane, uint32_t x) { return (0x9E3779B9u * (lane + 1u)) ^ (x * 0x85EBCA6Bu); }
  static uint32_t hash_step(uint32_t h, uint32_t w) {
    uint32_t k = w * 0xCC9E2D51u;
    k = (k << 15) | (k >> 17);
    h ^= k * 0x1B873593u;
    h = (h << 13) | (h >> 19);
    return h * 5u + 0xE6546B64u;
  }
  static uint32_t hash_final(uint32_t h) {
    h ^= h >> 16;
    h *= 0x85EBCA6Bu;
    h ^= h >> 13;
    h *= 0xC2B2AE35u;
    return h ^ (h >> 16);
  }
  // the tile's entries from the cut
  std::pair<const Entry*, size_t> cut_entries(int ti) const {
    const int tx = ti % TX_, ty = ti / TX_;
    const Entry* all = band_ents[size_t(ty)].data() + tile_first[size_t(ti)];
    const size_t n = (tx + 1 < TX_ ? tile_first[size_t(ti) + 1] : band_total[size_t(ty)]) - tile_first[size_t(ti)];
    size_t cut = 0;
    for (size_t i = n; i-- > 0;)
      if (!all[i].edged && all[i].opaque) {
        cut = i;
        break;
      }
    return {all + cut, n - cut};
  }
  // the stored kept form: sizes per busy tile, offsets in tile order, then the records, in parallel
  std::vector<uint32_t> emit_size;
  size_t kept_words_ = 0;
  size_t prepare_kept() {
    const double t0 = now_ms();
    const size_t NT = tiles.size();
    emit_size.resize(NT);
    band_emit.resize(size_t(TY_) + 1);
    pool.run(TY_, [&](int r, int) {  // sizes of the busy tiles, summed per tile row
      uint32_t sum = 0;
      for (uint32_t cc : band_busy[size_t(r)]) {
        const size_t t = size_t(r) * size_t(TX_) + cc;
        const TileCoverage& tc = tiles[t];
        size_t ne = 0, chunks = 0;
        for (const auto& e : tc.entries) {
          if (e.solid) continue;
          ++ne;
          for (int c = 0; c < 8; ++c) chunks += ((e.covered[2 * c] | e.touched[2 * c] | e.covered[2 * c + 1] | e.touched[2 * c + 1]) != 0);
        }
        emit_size[t] = uint32_t(1 + (ne >= 2 ? 8 : 0) + tc.entries.size() + 8 * ne + 2 * chunks + tc.records.size());
        sum += emit_size[t];
      }
      band_emit[size_t(r)] = sum;
    }, 4);
    uint32_t at = 1;  // word 0 is the pad
    for (int r = 0; r < TY_; ++r) {
      const uint32_t v = band_emit[size_t(r)];
      band_emit[size_t(r)] = at;
      at += v;
    }
    kept_words_ = at;
    stage["emit_sizes"] = now_ms() - t0;
    return at;
  }
  // the records into dst[0, kept_words_) (dst[0] the pad), every offset written as base + its index in dst; off: one
  // word a tile (base + record index, 0: none)
  // Write-only and in address order (G2's staging on Vulkan is write-combined: no reads, no patching): each
  // record's chunk table is computed first, from the row words, then the record goes out word after word.
  void write_kept(uint32_t* const kc, uint32_t base, uint32_t* const off) {
    const double t0 = now_ms();
    const size_t NT = tiles.size();
    std::memset(off, 0, NT * sizeof(uint32_t));
    kc[0] = 0;
    pool.run(TY_, [&](int r, int) {
      std::vector<uint32_t> tab, cw;
      uint32_t at = band_emit[size_t(r)];
      for (uint32_t cc : band_busy[size_t(r)]) {
        const size_t t = size_t(r) * size_t(TX_) + cc;
        off[t] = base + at;
        const TileCoverage& tc = tiles[t];
        size_t ne = 0;
        for (const auto& e : tc.entries) ne += e.solid ? 0 : 1;
        const size_t n = tc.entries.size();
        const bool cxf = ne >= 2;
        // the chunk table: each edged entry's chunks follow the table, in entry then row-pair order; cw: each chunk's
        // payload words (a touched pixel one, a complex one two), 0 for an empty row pair
        tab.assign(8 * ne, 0);
        cw.assign(8 * ne, 0);
        uint32_t w = uint32_t(1 + (cxf ? 8 : 0) + n + 8 * ne);
        {
          size_t ei = 0;
          for (const auto& e : tc.entries) {
            if (e.solid) continue;
            for (int c = 0; c < 8; ++c) {
              if ((e.covered[2 * c] | e.touched[2 * c] | e.covered[2 * c + 1] | e.touched[2 * c + 1]) == 0) continue;
              const uint32_t t0 = e.touched[2 * c], t1 = e.touched[2 * c + 1];
              const uint32_t pw = uint32_t(std::popcount(t0 | (t1 << 16)) +
                                           std::popcount((t0 & tc.complex[2 * c]) | ((t1 & tc.complex[2 * c + 1]) << 16)));
              tab[8 * ei + size_t(c)] = base + at + w;
              cw[8 * ei + size_t(c)] = pw;
              w += 2 + pw;
            }
            ++ei;
          }
        }
        uint32_t* o = kc + at;
        *o++ = uint32_t(n) | (cxf ? 1u << 16 : 0u);
        if (cxf)
          for (int q = 0; q < 8; ++q) *o++ = uint32_t(tc.complex[2 * q]) | (uint32_t(tc.complex[2 * q + 1]) << 16);
        for (const auto& e : tc.entries) *o++ = e.draw | (e.solid ? 0u : 1u << 31) | (e.solid && e.opaque ? 1u << 30 : 0u);
        if (ne) std::memcpy(o, tab.data(), 8 * ne * 4), o += 8 * ne;
        {
          size_t ei = 0;
          for (const auto& e : tc.entries) {
            if (e.solid) continue;
            const uint32_t* src = tc.records.data() + e.rec;
            for (int c = 0; c < 8; ++c) {
              const uint32_t rw0 = uint32_t(e.covered[2 * c]) | (uint32_t(e.touched[2 * c]) << 16);
              const uint32_t rw1 = uint32_t(e.covered[2 * c + 1]) | (uint32_t(e.touched[2 * c + 1]) << 16);
              if ((rw0 | rw1) == 0) continue;
              *o++ = rw0, *o++ = rw1;
              const uint32_t words = cw[8 * ei + size_t(c)];
              o = put_words(o, src, words);
              src += words;
            }
            ++ei;
          }
        }
        at += emit_size[t];
      }
    }, 2);
    stage["emit_write"] = now_ms() - t0;
  }
  void emit(Kept& k) {
    const double t0 = now_ms();
    const size_t n = prepare_kept();
    k.kc.resize(n);  // exactly the frame's words (capacity kept; growth zero-fills only the new words)
    k.off.resize(tiles.size());
    k.used = n;
    write_kept(k.kc.data(), 0, k.off.data());
    stage["emit"] = now_ms() - t0;
  }

  void canonical(int ti, std::vector<uint32_t>& out) const {
    out.clear();
    const TileCoverage& tc = tiles[size_t(ti)];
    const size_t n = tc.entries.size();
    if (n == 0) return;
    size_t ne = 0;
    for (const auto& e : tc.entries) ne += e.solid ? 0 : 1;
    const bool flag = ne >= 2;
    out.push_back(uint32_t(n) | (flag ? 1u << 16 : 0u));
    if (flag)
      for (int k = 0; k < 8; ++k) out.push_back(uint32_t(tc.complex[2 * k]) | (uint32_t(tc.complex[2 * k + 1]) << 16));
    for (const auto& e : tc.entries)
      out.push_back(e.draw | (e.solid ? 0u : 1u << 31) | (e.solid && e.opaque ? 1u << 30 : 0u));
    for (const auto& e : tc.entries) {
      if (e.solid) continue;
      size_t words = 0;
      for (int y = 0; y < 16; ++y) {
        out.push_back(uint32_t(e.covered[y]) | (uint32_t(e.touched[y]) << 16));
        words += size_t(std::popcount(uint32_t(e.touched[y] & ~tc.complex[y]))) +
                 2 * size_t(std::popcount(uint32_t(e.touched[y] & tc.complex[y])));
      }
      out.insert(out.end(), tc.records.begin() + e.rec, tc.records.begin() + e.rec + long(words));
    }
  }
  std::array<uint32_t, 4> coverage_key(int ti, bool relative) const {
    const auto [ent, n] = cut_entries(ti);
    const int64_t L = relative ? int64_t(ti % TX_) * kTileGrid : 0, T = relative ? int64_t(ti / TX_) * kTileGrid : 0;
    uint32_t tol;
    std::memcpy(&tol, &tol_, 4);
    std::array<uint32_t, 4> k{};
    for (uint32_t l = 0; l < 4; ++l) {
      uint32_t h = hash_lane(l, 0xFFFFFFFEu);
      h = hash_step(hash_step(hash_step(hash_step(h, uint32_t(kGridShift)), uint32_t(W_)), uint32_t(H_)), tol);
      for (int q = 0; q < kLanes; ++q) h = hash_step(h, uint32_t(sxq[q]));
      for (int q = 0; q < kLanes; ++q) h = hash_step(h, uint32_t(syq[q]));
      for (int q = 0; q < 4; ++q) h = hash_step(h, uint32_t(pos[q]));
      if (relative) {  // the tile's extent in the frame (what "outside the frame" makes zero)
        h = hash_step(h, uint32_t(std::min(kTile, W_ - (ti % TX_) * kTile)));
        h = hash_step(h, uint32_t(std::min(kTile, H_ - (ti / TX_) * kTile)));
      }
      k[l] = hash_final(h);
    }
    for (size_t i = 0; i < n; ++i) {
      const uint32_t bd = uint32_t(ent[i].K0);
      for (uint32_t l = 0; l < 4; ++l)
        k[l] += hash_final(hash_step(hash_step(hash_step(hash_lane(l, uint32_t(i)), uint32_t(ent[i].rule)), bd), ent[i].edged ? 1u : 0u));
      if (!ent[i].edged) continue;
      for (uint32_t q = 0; q < ent[i].cnt; ++q) {
        const Seg& g = ent[i].seg[q];
        const uint32_t v[4] = {uint32_t(int32_t(g.x0 - L)), uint32_t(int32_t(g.y0 - T)), uint32_t(int32_t(g.x1 - L)),
                               uint32_t(int32_t(g.y1 - T))};
        for (uint32_t l = 0; l < 4; ++l) {
          uint32_t h = hash_lane(l, uint32_t(i) | 0x80000000u);
          for (uint32_t x : v) h = hash_step(h, x);
          k[l] += hash_final(h);
        }
      }
    }
    return k;
  }
  void key_input(int ti, bool relative, std::vector<uint32_t>& out) const {
    out.clear();
    const auto [ent, n] = cut_entries(ti);
    const int64_t L = relative ? int64_t(ti % TX_) * kTileGrid : 0, T = relative ? int64_t(ti / TX_) * kTileGrid : 0;
    uint32_t tol;
    std::memcpy(&tol, &tol_, 4);
    out.insert(out.end(), {uint32_t(kGridShift), uint32_t(W_), uint32_t(H_), tol});
    for (int q = 0; q < kLanes; ++q) out.push_back(uint32_t(sxq[q]));
    for (int q = 0; q < kLanes; ++q) out.push_back(uint32_t(syq[q]));
    for (int q = 0; q < 4; ++q) out.push_back(uint32_t(pos[q]));
    if (relative)
      out.insert(out.end(), {uint32_t(std::min(kTile, W_ - (ti % TX_) * kTile)), uint32_t(std::min(kTile, H_ - (ti / TX_) * kTile))});
    std::vector<std::array<uint32_t, 4>> sg;
    for (size_t i = 0; i < n; ++i) {
      sg.clear();
      if (ent[i].edged)
        for (uint32_t q = 0; q < ent[i].cnt; ++q) {
          const Seg& g = ent[i].seg[q];
          sg.push_back({uint32_t(int32_t(g.x0 - L)), uint32_t(int32_t(g.y0 - T)), uint32_t(int32_t(g.x1 - L)),
                        uint32_t(int32_t(g.y1 - T))});
        }
      std::sort(sg.begin(), sg.end());
      out.insert(out.end(), {uint32_t(i), uint32_t(ent[i].rule), uint32_t(ent[i].K0), ent[i].edged ? 1u : 0u,
                             uint32_t(sg.size())});
      for (const auto& s4 : sg) out.insert(out.end(), s4.begin(), s4.end());
    }
  }

  // ---- composite one tile from its coverage (G2's model's arithmetic)
  void composite(int ti, int TX, int W, int H, const Background& bg, const TileCoverage& tc, Frame& out) {
    const int tx = ti % TX, ty = ti / TX;
    const size_t ne = tc.entries.size();
    uint32_t cursor[256];
    for (size_t i = 0; i < ne && i < 256; ++i) cursor[i] = tc.entries[i].rec;
    std::vector<uint32_t> big;
    uint32_t* cur = cursor;
    if (ne > 256) {
      big.resize(ne);
      for (size_t i = 0; i < ne; ++i) big[i] = tc.entries[i].rec;
      cur = big.data();
    }
    for (int ly = 0; ly < kTile; ++ly)
      for (int lx = 0; lx < kTile; ++lx) {
        const int px = tx * kTile + lx, py = ty * kTile + ly;
        if (px >= W || py >= H) continue;
        const bool complex = (tc.complex[ly] >> lx) & 1;
        C4 sc{0, 0, 0, 0};
        Frags fr;
        if (complex) fr.reset();
        float t[4] = {1, 1, 1, 1};
        for (size_t i = 0; i < ne; ++i) {
          const TileCoverage::Entry& e = tc.entries[i];
          const DrawW& w = draws[e.draw];
          uint32_t cov = 0, bits = 0;
          uint64_t M = 0;
          bool mask = false;
          if (e.solid || ((e.covered[ly] >> lx) & 1)) {
            cov = 65536, bits = 15, M = ~0ull;
          } else if ((e.touched[ly] >> lx) & 1) {
            if (complex) {
              M = uint64_t(tc.records[cur[i]]) | (uint64_t(tc.records[cur[i] + 1]) << 32);
              cur[i] += 2;
              mask = true;
              bits = 0;
              for (int j = 0; j < 4; ++j) bits |= unsigned((M >> pos[j]) & 1) << j;
            } else {
              const uint32_t r = tc.records[cur[i]++];
              cov = r & 0x1ffffu;
              bits = r >> 17;
            }
          }
          if (complex) {
            if (mask) fr.apply_mask(M, w.fixed, w.opaque);
            else if (cov) fr.apply_all(w.fixed, w.opaque);
          } else if (cov) {
            C4 cc = scale(w.fixed, cov);
            sc = (w.opaque && cov >= 65536) ? cc : over(sc, cc);
          }
          for (int j = 0; j < 4; ++j)
            if ((bits >> j) & 1) t[j] = t[j] * (1.f - w.alpha);
        }
        C4 c = complex ? fr.mean() : sc;
        const float k = 1.f - float(c[3]) * 0x1p-24f;
        uint8_t* o = &out.rgba8[(size_t(py) * size_t(W) + size_t(px)) * 4];
        for (int i = 0; i < 4; ++i) o[i] = judge::q(float(c[size_t(i)]) * 0x1p-24f + k * bg[size_t(i)]);
        float* b = &out.bs[(size_t(py) * size_t(W) + size_t(px)) * 4];
        for (int j = 0; j < 4; ++j) b[j] = 1.f - t[j];
      }
  }

  void render(const t0::DisplayList& dl, const Background& bg, Frame* out, float tolerance) {
    const int W = dl.width, H = dl.height;
    if (W <= 0 || H <= 0) throw std::invalid_argument("cpux: empty frame");
    const double t0 = now_ms();
    const int TX = (W + kTile - 1) / kTile, TY = (H + kTile - 1) / kTile;
    tol_ = tolerance, W_ = W, H_ = H, TX_ = TX, TY_ = TY;
    const int WA = (W + 63) / 64 * 64, HA = (H + 3) / 4 * 4;
    const curve::Bounds view{-1.f, -1.f, float(WA + 1), float(HA + 1)};
    Grid grid;
    {
      const float lim = float(kGridLimit - 1);  // FxpBuilder's band: 2^(24 - F) - 1 px
      const float b = std::min(1024.f, lim - float(std::max(WA, HA)));
      if (!(b >= 4.f)) throw std::invalid_argument("cpux: frame too large for the grid");
      grid.o = curve::Bounds{-b, -b, float(WA) + b, float(HA) + b};
      grid.v = curve::Bounds{-1.f, -1.f, float(WA + 1), float(HA + 1)};
    }
    const size_t ND = dl.draws.size();
    if (draws.size() < ND) draws.resize(ND);
    if (heads.size() < ND) heads.resize(ND);
    // the draws that can show (alpha above 0, a path) in parallel, a draw or 8 at a time; the others marked here
    vis.clear();
    for (size_t i = 0; i < ND; ++i)
      if (dl.draws[i].color[3] == 0.f || dl.draws[i].path->empty()) draws[i].visible = false, draws[i].segs.clear();
      else vis.push_back(uint32_t(i));
    const int kChunk = vis.size() >= size_t(pool.size()) * 64 ? 8 : 1;
    pool.run(int((vis.size() + size_t(kChunk) - 1) / size_t(kChunk)), [&](int ch, int tid) {
      const size_t b = size_t(ch) * size_t(kChunk), e = std::min(vis.size(), b + size_t(kChunk));
#ifdef CPUX_PROF
      for (auto& x : tl_prof) x = 0;
      const uint64_t ga = tick();
#endif
      for (size_t k = b; k < e; ++k) {
        DrawW& w = draws[vis[k]];
        geometry(dl.draws[vis[k]], w, grid, view, TX, TY, tolerance, fbuf[size_t(tid)]);
        heads[vis[k]] = {w.ents.data(), w.ent_row.data(), w.pseg.data(), w.ty0, uint8_t(w.rule), w.opaque};
      }
#ifdef CPUX_PROF
      tl_prof[kPGeomAll] = tick() - ga;
      for (int k = kPFlatten; k <= kPGeomAll; ++k) g_prof[k] += tl_prof[k];
#endif
    });
    const double t1 = now_ms();
    // per tile row the draws reaching it, in paint order (chunks of draws counted and scattered in parallel); per
    // tile its entries in paint order and its cost (in-list segments), built in parallel by tile row
    const int nch = std::max(1, std::min(int((ND + 255) / 256), pool.size() * 4));
    band_cnt.assign(size_t(nch) * size_t(TY), 0);
    pool.run(nch, [&](int ch, int) {
      const size_t b = ND * size_t(ch) / size_t(nch), e = ND * size_t(ch + 1) / size_t(nch);
      uint32_t* cnt = band_cnt.data() + size_t(ch) * size_t(TY);
      for (size_t i = b; i < e; ++i)
        if (draws[i].visible)
          for (int r = draws[i].ty0; r <= draws[i].ty1; ++r) ++cnt[r];
    });
    band_first.assign(size_t(TY) + 1, 0);
    {
      uint32_t a = 0;
      for (int r = 0; r < TY; ++r) {
        band_first[size_t(r)] = a;
        for (int ch = 0; ch < nch; ++ch) {
          uint32_t& x = band_cnt[size_t(ch) * size_t(TY) + size_t(r)];
          const uint32_t v = x;
          x = a;  // the chunk's cursor in band r
          a += v;
        }
      }
      band_first[size_t(TY)] = a;
      band_draws.resize(a);
    }
    pool.run(nch, [&](int ch, int) {
      const size_t b = ND * size_t(ch) / size_t(nch), e = ND * size_t(ch + 1) / size_t(nch);
      uint32_t* at = band_cnt.data() + size_t(ch) * size_t(TY);
      for (size_t i = b; i < e; ++i)
        if (draws[i].visible)
          for (int r = draws[i].ty0; r <= draws[i].ty1; ++r) band_draws[at[r]++] = uint32_t(i);
    });
    const size_t NT = size_t(TX) * size_t(TY);
    // per tile row, in one pass of its own: its tiles' entries counted, placed (band-local offsets) and costed
    tile_first.resize(NT + 1);
    tile_cost.assign(NT, 0);
    band_total.assign(size_t(TY), 0);
    if (band_ents.size() < size_t(TY)) band_ents.resize(size_t(TY));
    if (band_busy.size() < size_t(TY)) band_busy.resize(size_t(TY)), band_at.resize(size_t(TY));
    band_hist.resize(size_t(TY) * 34);
    pool.run(TY, [&](int r, int) {
      uint32_t* first = tile_first.data() + size_t(r) * size_t(TX);
      std::fill(first, first + TX, 0u);
      if (lists_heads_) {
        for (uint32_t k = band_first[size_t(r)]; k < band_first[size_t(r) + 1]; ++k) {
          const DrawHead& h = heads[band_draws[k]];
          const uint32_t* er = h.ent_row + (r - h.ty0);
          for (uint32_t q = er[0]; q < er[1]; ++q) ++first[h.ents[q].col];
        }
      } else {
        for (uint32_t k = band_first[size_t(r)]; k < band_first[size_t(r) + 1]; ++k) {
          const DrawW& w = draws[band_draws[k]];
          for (uint32_t q = w.ent_row[size_t(r - w.ty0)]; q < w.ent_row[size_t(r - w.ty0) + 1]; ++q) ++first[w.ents[q].col];
        }
      }
      uint32_t a = 0;
      for (int cc = 0; cc < TX; ++cc) {
        const uint32_t v = first[cc];
        first[cc] = a;
        a += v;
      }
      std::vector<Entry>& be = band_ents[size_t(r)];
      be.resize(a + 1);
      be[a] = Entry{};
      std::vector<uint32_t>& at = band_at[size_t(r)];
      at.assign(first, first + TX);
      uint32_t* cost = tile_cost.data() + size_t(r) * size_t(TX);
      if (lists_heads_) {
        for (uint32_t k = band_first[size_t(r)]; k < band_first[size_t(r) + 1]; ++k) {
          const uint32_t di = band_draws[k];
          const DrawHead& h = heads[di];
          const uint32_t* er = h.ent_row + (r - h.ty0);
          for (uint32_t q = er[0]; q < er[1]; ++q) {
            const DrawW::Ent& en = h.ents[q];
            be[at[en.col]++] = {di, en.cnt, h.pseg + en.first, en.bd, h.rule, h.opaque, en.cnt > 0};
            cost[en.col] += 4 + en.cnt;
          }
        }
      } else {
        for (uint32_t k = band_first[size_t(r)]; k < band_first[size_t(r) + 1]; ++k) {
          const uint32_t di = band_draws[k];
          const DrawW& w = draws[di];
          for (uint32_t q = w.ent_row[size_t(r - w.ty0)]; q < w.ent_row[size_t(r - w.ty0) + 1]; ++q) {
            const DrawW::Ent& en = w.ents[q];
            be[at[en.col]++] = {di, en.cnt, w.pseg.data() + en.first, en.bd, uint8_t(w.rule), w.opaque, en.cnt > 0};
            cost[en.col] += 4 + en.cnt;
          }
        }
      }
      band_total[size_t(r)] = a;
      std::vector<uint32_t>& bb = band_busy[size_t(r)];
      bb.clear();
      uint32_t* hist = band_hist.data() + size_t(r) * 34;
      std::fill(hist, hist + 34, 0u);
      for (int cc = 0; cc < TX; ++cc)
        if (cost[cc]) bb.push_back(uint32_t(cc)), ++hist[33 - std::bit_width(cost[cc])];
    }, 1);
    // the busy tiles, heaviest first: a counting sort on the cost's bit width, descending, stable in tile order
    // (bucket, then tile row, then column); bucket offsets per row by one small serial prefix, placed per row
    size_t busy = 0;
    for (int k = 0; k < 34; ++k)
      for (int r = 0; r < TY; ++r) {
        uint32_t& h = band_hist[size_t(r) * 34 + size_t(k)];
        const uint32_t v = h;
        h = uint32_t(busy);
        busy += v;
      }
    order.resize(busy);
    if (tiles.size() != NT) tiles.assign(NT, TileCoverage{}), tile_stamp.assign(NT, 0), busy_prev.clear();
    ++frame_no;
    pool.run(TY, [&](int r, int) {
      uint32_t* hist = band_hist.data() + size_t(r) * 34;
      const uint32_t* cost = tile_cost.data() + size_t(r) * size_t(TX);
      for (uint32_t cc : band_busy[size_t(r)]) {
        const int t = r * TX + int(cc);
        order[hist[33 - std::bit_width(cost[cc])]++] = {cost[cc], t};
        tile_stamp[size_t(t)] = frame_no;
      }
    }, 4);
    const double t2 = now_ms();
    // tiles busy last frame and not now are emptied (the others are empty already, or about to be computed)
    for (uint32_t t : busy_prev)
      if (tile_stamp[t] != frame_no) {
        TileCoverage& tc = tiles[t];
        tc.entries.clear();
        tc.records.clear();
        std::memset(tc.complex, 0, sizeof tc.complex);
      }
    busy_prev.resize(busy);
    for (size_t k = 0; k < busy; ++k) busy_prev[k] = uint32_t(order[k].second);
    for (Scratch& sc : scratch) sc.lane_tests = sc.lane_wide = sc.mask_calls = sc.mask_edges = sc.mask_vecs = 0;
    pool.run(int(busy), [&](int k, int tid) {
      const int ti = order[size_t(k)].second;
      coverage(ti, TX, W, H, scratch[size_t(tid)], tiles[size_t(ti)]);
    });
    counts.lane_tests = counts.lane_wide = 0;
    counts.mask_calls = counts.mask_edges = counts.mask_vecs = 0;
    for (const Scratch& sc : scratch)
      counts.lane_tests += sc.lane_tests, counts.lane_wide += sc.lane_wide, counts.mask_calls += sc.mask_calls,
          counts.mask_edges += sc.mask_edges, counts.mask_vecs += sc.mask_vecs;
    const double t3 = now_ms();
#ifdef CPUX_PROF
    for (int k = 0; k < kPSlots; ++k) {
      const double t = double(g_prof[k].exchange(0));
      stage_extra[std::string("Mcyc_") + kPNames[k]] = t * 1e-6;
      stage_extra[std::string("core_ms_") + kPNames[k]] = t / tick_hz() * 1e3;
    }
    const char* cn[kCnt] = {"n_entries", "n_unused", "n_row_edges", "n_touched", "n_mask_px",
                            "n_mask_complex", "n_mask_over64", "n_mask_long", "n_complex_px"};
    for (int k = 0; k < kCnt; ++k) stage_extra[cn[k]] = double(g_cnt[k].exchange(0));
#endif
    if (out) {
      out->width = W, out->height = H;
      out->rgba8.resize(size_t(W) * size_t(H) * 4);
      out->bs.resize(size_t(W) * size_t(H) * 4);
      pool.run(int(NT), [&](int ti, int) { composite(ti, TX, W, H, bg, tiles[size_t(ti)], *out); }, 16);
    }
    const double t4 = now_ms();
    stage = {{"geometry", t1 - t0}, {"lists", t2 - t1}, {"coverage", t3 - t2}, {"composite", t4 - t3}, {"total_cov", t3 - t0}};
    for (auto& [k, v] : stage_extra) stage[k] = v;
  }
};

Executor::Executor(int threads) : impl_(new Impl(threads)) {}
Executor::~Executor() = default;
int Executor::threads() const { return impl_->pool.size(); }
void Executor::render(const t0::DisplayList& dl, const Background& bg, Frame* out, float tolerance) {
  impl_->render(dl, bg, out, tolerance);
}
const std::vector<TileCoverage>& Executor::tiles() const { return impl_->tiles; }
int Executor::tiles_x() const { return impl_->TX_; }
void Executor::canonical(int tile, std::vector<uint32_t>& out) const { impl_->canonical(tile, out); }
std::array<uint32_t, 4> Executor::coverage_key(int tile, bool relative) const { return impl_->coverage_key(tile, relative); }
void Executor::key_input(int tile, bool relative, std::vector<uint32_t>& out) const { impl_->key_input(tile, relative, out); }
void Executor::emit(Kept& k) { impl_->emit(k); }
void Executor::lanes_off(bool off) { impl_->lanes_off_ = off; }
size_t Executor::prepare_kept() { return impl_->prepare_kept(); }
void Executor::write_kept(uint32_t* words, uint32_t base, uint32_t* tile_offsets) { impl_->write_kept(words, base, tile_offsets); }
size_t Executor::tile_count() const { return impl_->tiles.size(); }
int Executor::grid_bits() { return kGridShift; }
int Executor::fp_mode(int* threads_read) {
  std::atomic<int> m{0};
  std::vector<std::atomic<int>> seen(size_t(impl_->pool.size()));
  std::this_thread::sleep_for(std::chrono::milliseconds(20));  // the workers started
  impl_->pool.run(impl_->pool.size() * 16, [&](int, int tid) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::microseconds(200);  // every thread takes some
    while (std::chrono::steady_clock::now() < until) {
    }
    int b = 0;
#if defined(__x86_64__)
    const unsigned csr = __builtin_ia32_stmxcsr();
    b = ((csr >> 15) & 1) | (((csr >> 6) & 1) << 1);
#elif defined(__aarch64__)
    uint64_t fpcr;
    __asm__ volatile("mrs %0, fpcr" : "=r"(fpcr));
    b = int((fpcr >> 24) & 1);
#endif
    m |= b;
    seen[size_t(tid)] = 1;
  });
  if (threads_read) {
    *threads_read = 0;
    for (auto& s : seen) *threads_read += s.load();
  }
  return m.load();
}
const std::map<std::string, double>& Executor::stage_ms() const { return impl_->stage; }
const Counts& Executor::counts() const { return impl_->counts; }

}  // namespace tier0n::CPUX_NS
