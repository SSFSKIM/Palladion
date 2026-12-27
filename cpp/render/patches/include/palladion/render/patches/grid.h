// Triangles by the picture (docs/doperpowers/specs/2026-12-25-triangles-by-the-picture.md, part two): how fine a surface
// given as a formula has to be at each place for one camera, and the patches of 16 x 16 cells that are as fine.
//
// A place is a pair of whole numbers, 2^24 of them to a base, which is the coarsest patch: the range has a few bases along u
// and along v, so that their sides are about as long. At level n a patch is a base divided by 2^n, and L, a number at each
// place, says which level is wanted there. A table holds it: 64 x 64 tiles over the range, each parted into four, and those
// again, where a tile is wide beside its distance from the eye or has many cells across. A tile has at its corners L, and W,
// how much of what its parts say counts instead. Between the corners both are mixed evenly, and by W the tile with its parts,
// so L changes smoothly over the surface, with the camera and with time.
//
// A patch is parted while L may be above its level anywhere in it. Its points slide: one of level n stands where the next
// coarser one stands while L is at n - 1 or below, and moves away from there as L rises to n. Where a point stands depends on
// the point alone and never on the patch that asks, so patches of different levels meet without a crack. The card works it
// out (shaders/exprnodes/patches.slang); slide() is the same here.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <unordered_map>
#include <vector>

#include "palladion/eval/grid_check.h"
#include "palladion/eval/misses.h"
#include "palladion/scene/description.h"

namespace palladion::render::patches {
using U = std::uint32_t;

inline constexpr U kTop = 20;           // the finest level: a patch is 2^(24 - n) wide, a cell a sixteenth of that
inline constexpr U kUnit = kTop + 4;    // a base is 2^24 wide
inline constexpr U kCells = 16, kSide = kCells + 1, kPoints = kSide * kSide;
inline constexpr U kMostBases = 64;     // along either way
inline constexpr float kMargin = 1e-3f;  // the card takes this from L: it mixes in 32 bits what was compared in 64

/// Where a surface's formula is asked: u and v at both ends, the bases each way (powers of two), and whether an end is the
/// other one again.
struct Range {
  std::array<double, 4> domain{0, 1, 0, 1};
  std::array<U, 2> bases{1, 1};
  std::array<bool, 2> closed{};
  bool operator==(const Range&) const = default;
};
/// How fine it should be, in pixels of the picture.
struct Rule {
  double tolerance = .25;  // how far an edge may be from the surface
  double smallest = 4;     // but no cell narrower than this
  double number = 1 / 128.;  // of a number that the surface's colour follows: how far that may be off, of its whole range
  // How the table is made. Set by the trial (docs/doperpowers/ledgers/2026-12-25-triangles-by-the-picture-trial.md).
  double tile = .25;       // a tile is parted from this share of its distance on
  double busy = 16;        // or from so many cells across
  double grade = .25;      // a cell is wider than another by at most this part of the way between them
  double outside = 4;      // out of the picture everything grows to 2^4 times, over
  double fades = .35;      // so many radians
  U deepest = 14;          // tables in each other
  U most = 28'000;         // patches of one surface, some fourteen million triangles: with more the smallest cell grows
};

/// The bounds of a formula's edges over the tiles of its range (eval/misses.h), each worked out once. For several frames where
/// they hold for them all, and then from several threads.
class Bounds {
 public:
  static constexpr int kWidths = eval::Misses::kWidths;
  /// `now`: an instant or a stretch of time. The first three outputs are the surface. A number that its colour follows comes next,
  /// and at last three that say where its point is at rest, where it is bent and somebody asks: each alone, or both, or none.
  Bounds(std::shared_ptr<const eval::Misses> m, eval::Misses::Instant now, const Range& range);
  /// Of a tile what its longest edges miss at most, over the ways and over x, y and z together, of the place at rest too, and the
  /// number's the same: of
  /// an edge of four tiles, two, and so on, as logarithms to base 2. A wider one never misses less.
  struct Tile {
    std::array<float, kWidths> off, number;
  };
  struct At {
    U a, b;
  };
  /// The tiles of the first table, in rows.
  const std::vector<Tile>& first();
  /// Those of one `j` times parted, 1 at least. `out` in their order.
  void of(U j, std::span<const At> tiles, std::vector<Tile>& out);
  const Range range;
  const U q;  // a base has 2^q tiles each way in the first table

 private:
  void make(U j, std::span<const At> tiles, Tile* out) const;
  std::shared_ptr<const eval::Misses> misses_;
  eval::Misses::Instant now_;
  std::once_flag once_;
  std::vector<Tile> first_;
  std::mutex mutex_;
  std::unordered_map<std::uint64_t, Tile> deeper_;
};

/// The table and the patches of a surface in one frame.
struct Grid {
  struct Tile {
    std::array<U, 4> corner;  // of `points`: (a, b), (a + 1, b), (a, b + 1), (a + 1, b + 1)
    U parts = 0;              // the first of its four parts among the tiles, in the same order; 0: none
  };
  struct Point {
    float level, more;        // L, and W
  };
  struct Patch {
    U level, a, b;
    bool operator==(const Patch&) const = default;
  };
  Range range;
  U across = 0, down = 0;     // tiles of the first table
  U shift = 0;                // one of them is 2^shift wide
  std::vector<Tile> tiles;    // the first table's in rows, then parts
  std::vector<Point> points;
  std::vector<Patch> patches;  // in the order of a walk that takes a patch's four parts one after another
  double smallest = 0;         // the rule's, or what it grew to
  std::array<float, 2> level_at(U i, U k) const;  // L there; and how many tables were asked
};

/// `m` and `now` (of one instant) say where the surface is; `bounds` how it bends.
Grid grid_of(const eval::Misses& m, const eval::Misses::Instant& now, Bounds& bounds, const eval::Stand& stand, std::span<const eval::Eye> eyes, const Rule& rule, double number_range = 0);

/// Whether the surface's ends meet, along u and along v: every pair of places at the two ends lies closer together than what
/// 32 bits may lose on the way round.
std::array<bool, 2> closes(const eval::Misses& m, const eval::Misses::Instant& now, const std::array<double, 4>& domain);

/// Where the point (i, k) stands, in shares of the range from 0 to 1: patches.slang's, operation for operation.
std::array<float, 2> slide(const Grid& g, U i, U k);

/// The words that the card reads (patches.slang): the head, the patches, the sides at the end of a closed range, the tiles and the
/// points.
scene::Patches packed(const Grid& g);

}  // namespace palladion::render::patches
