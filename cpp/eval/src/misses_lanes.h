// The kernels of Misses (misses.h), internal to cpp/eval: one operation's rule over kTiles tiles at once, for every way and
// width of an edge. Built as formula_lanes.h's are, once for each kind of processor; the builds may differ in the last bits.
#pragma once
#include <cstddef>
#include <cstdint>

#include "palladion/eval/misses.h"

namespace palladion::eval::misses {

inline constexpr int kTiles = 16, kWays = Misses::kWays, kWidths = Misses::kWidths;
// Ranges are taken over the tile widened by half an edge, for the longest three edges by half of the longest, and for the
// others by half of the fourth: a range for each edge would cost as much again as all the rest.
inline constexpr int kRanges = 2;
inline constexpr int range_of(int width) { return width < 3 ? 0 : 1; }
inline constexpr double widened(int range) { return range == 0 ? .5 : .5 / 8; }  // by how much of the longest edge

struct alignas(64) Row {
  double lo[kRanges][kTiles], hi[kRanges][kTiles];
  float w[kRanges][kTiles];  // hi - lo, at least; infinite where nothing is known, and never no number, as none of what follows is
  float d[kWays][kWidths][kTiles], e[kWays][kWidths][kTiles];
};
/// The tiles of a block, by the middles of their ranges and how far those reach.
struct alignas(64) Block {
  double u[kRanges][kTiles], v[kRanges][kTiles], hu[kRanges][kTiles], hv[kRanges][kTiles];
  float du[kTiles], dv[kTiles];
};
/// What a rule makes of its operands' D and E at most, for each range and tile: D = sum of s D, and E = sum of s E and the
/// lesser of sum of l D and (aa Da² + bb Db² + ab Da Db) / 8.
struct alignas(64) Bend {
  float s[3][kRanges][kTiles], l[3][kRanges][kTiles];
  float aa[kRanges][kTiles], bb[kRanges][kTiles], ab[kRanges][kTiles];
};

/// The least and the greatest of a constant. A line has three: a constant, and what comes with u and with v.
struct Both {
  double lo, hi;
};
/// Places, and an operation's numbers there.
struct alignas(64) Points {
  double at[kTiles];
};

struct Kernels {
  void (*line)(Row& o, const Both* line, const Block& tiles);
  void (*add)(Row& o, const Row& a, const Row& b);
  void (*sub)(Row& o, const Row& a, const Row& b);
  void (*shift)(Row& o, const Row& a, Both by);  // a + by
  void (*scale)(Row& o, const Row& a, Both by);  // a * by
  void (*more)(Row& o, const Row& a, const Row& b, Both by);  // a + b * by
  void (*mul)(Row& o, const Row& a, const Row& b);
  void (*square)(Row& o, const Row& a);
  void (*wave)(Row& o, const Row& a, double turned);  // sin(a + turned)
  void (*wave_of)(Row& o, const Both* line, const Block& tiles, double turned);  // the same of a line
  void (*length)(Row& o, const Row* const* a, int count, Both constant);  // the root of their squares and of `constant`
  void (*either)(Row& o, const Row& a, const Row& b, bool most);  // min, or max
  void (*bend)(Row& o, const Row* const* a, int count, const Bend& by);  // o has its range
  // The numbers themselves.
  void (*line_at)(Points& o, const Both* line, const Points& u, const Points& v);
  void (*mix_at)(Points& o, const Points& a, double x, const Points& b, double y, double z);  // x a + y b + z
  void (*mul_at)(Points& o, const Points& a, const Points& b);
  void (*wave_at)(Points& o, const Points& a, double turned);
};
const Kernels& kernels();
/// "base", "avx2" or "avx512"; null where the processor has it not.
const Kernels* kernels_named(const char* name);

}  // namespace palladion::eval::misses
