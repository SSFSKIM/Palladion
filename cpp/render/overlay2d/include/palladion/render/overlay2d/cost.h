// The bound on one dispatch for the overlay resolve (C12 N4's 2D nodes, D21; the design's 4.6, N3's `Cost`,
// `Cut axis` and `dispatch_ns`, queued in N3). The cut axis is a range of each wide-tile list (simple and complex,
// each its own dispatch); the finest chunk is one workgroup's tiles (64 / wide_w, the kernel's tpw). A chunk is a
// dispatch whose step uniforms carry the range's list base and count, which the kernel already reads. Each tile is
// resolved alone into its own pixels, so no cut changes a byte.
//
// The cost is a fixed term plus a term per tile at the list's heaviest tile, from the strips' counts (its commands and
// its mask and alpha data words), so every chunk's estimate bounds its work. The coefficients are per device class
// and come from the mini's sweep; until it has run, `Coefficients::measured` is false and nothing relies on them.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "palladion/render/tier0/strips.h"

namespace palladion::render::overlay2d {

/// One wide tile's work for the resolve, in the strip buffer's own counts.
struct TileWork {
  std::uint64_t commands = 0;
  std::uint64_t data_words = 0;  // the mask and alpha words its commands read
  bool operator==(const TileWork&) const = default;
};

/// A list's size and its heaviest tile (each count the largest over its tiles, so it bounds every tile).
struct ListWork {
  std::uint32_t tiles = 0;
  TileWork heaviest;
  bool operator==(const ListWork&) const = default;
};

struct Work {
  std::uint32_t tiles_per_group = 1;  // 64 / wide_w: the finest chunk
  ListWork simple, complex;
};
Work work_of(const tier0::StripBuffer& strips);

/// Per device class, nanoseconds. Index 0 the simple kernel, 1 the complex.
struct Coefficients {
  double fixed_ns = 0;
  double per_tile_ns[2] = {0, 0};
  double per_command_ns[2] = {0, 0};
  double per_data_word_ns[2] = {0, 0};
  bool measured = false;  // false: placeholders, until the mini's sweep (D21, "Coefficients")
};

/// The estimate of one dispatch over `tiles` tiles of a list whose heaviest tile is `list.heaviest`.
double cost_ns(const Coefficients& c, const ListWork& list, std::uint32_t tiles, bool complex);

/// How a list is cut into dispatches.
enum class Cut : std::uint8_t {
  None,    // one dispatch per list (today's)
  Finest,  // one workgroup's tiles per dispatch (the harness's forced cut)
  Bound,   // as many workgroups as stay under `bound_ns` by the cost
};

struct Range {
  std::uint32_t first = 0, count = 0;  // in tiles of the list
  bool operator==(const Range&) const = default;
};

struct CutPlan {
  std::vector<Range> ranges;  // in order, covering [0, tiles) exactly, each a whole number of workgroups but the last
  std::string error;          // non-empty: the finest chunk is over the bound, by name
};

CutPlan cut(const ListWork& list, std::uint32_t tiles_per_group, Cut how, const Coefficients& c, bool complex,
            double bound_ns);

/// Today's grid for a dispatch over `tiles` tiles: (min(groups, 65535), ceil(groups / 65535)).
struct Grid {
  std::uint32_t x = 0, y = 0;
};
Grid grid(std::uint32_t tiles, std::uint32_t tiles_per_group);

}  // namespace palladion::render::overlay2d
