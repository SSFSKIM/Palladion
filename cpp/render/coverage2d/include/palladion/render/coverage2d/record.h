// C12 N5, X2. Values shared by the executors; no allocator layout or
// addresses in the identity. One index entry per frame tile, row-major.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "palladion/render/coverage2d/paint.h"

namespace palladion::render::coverage2d {

constexpr uint32_t kVersion = 2;
constexpr int kTile = 16;
constexpr int kGridBits = 10;
constexpr int kGrid = 1 << kGridBits;
constexpr int kFragments = 6;
constexpr uint32_t kHasComplex = 1;
constexpr uint32_t kSampled = 2;
constexpr uint32_t kEdged = 1u << 31;
constexpr uint32_t kOpaqueSolid = 1u << 30;
constexpr uint32_t kIndexMask = kOpaqueSolid - 1;
constexpr uint32_t kBorder = kEdged | kOpaqueSolid;  // no draw has both
constexpr uint32_t kBorderShift = 28;                // 0 begin, 1 mask, 2 end
constexpr uint32_t kEndMask = (1u << kBorderShift) - 1;
using Key = std::array<uint32_t, 4>;
using Record = std::span<const uint32_t>;

// The most, in px, that the chords of a curve may be off it in a frame. At half of Tier 0's number what is left of a
// frame's error is its samples'; half as much again would bring little. Cells that are finer than a pixel (layer.h,
// soft.h) take Tier 0's.
inline constexpr float kCurveTolerance = .025f;

// A tile key is for one position. Cross-position reuse needs a different
// key. Seed by version, grid, extent, position, tolerance and sample
// pattern, plus the post-cut entry count. Add one term per surviving entry
// (rank, segment count, rule, corner backdrop, edged and opaque-solid flags)
// and one per in-list segment (rank,
// directed absolute snapped ends). Never use a draw index, paint, entity,
// pointer, or the record itself: area and four bits don't imply a mask.
struct Index {
  Key key{};
  uint32_t offset = 0, length = 0;  // words; length 0 denotes an empty tile
  bool operator==(const Index&) const = default;
};

// Empty, or:
//   n (u32); flags; if bit 0, eight words of complex pixels (bit 16*y+x);
//   (bit 1: the tile is SAMPLED, see groups.h);
//   n words in paint order from the cut (kEdged, kOpaqueSolid, draw index:
//   its paint's, which where it took over a group is one after all draws'),
//   or kBorder and its kind where a level begins, turns to its mask or ends,
//   an end with its place among GroupTable::ends;
//   per edged entry, eight chunk offsets LOCAL to this record (0 absent).
// A chunk contains two successive pixel rows (low 16 covered uniformly,
// high 16 touched), then payloads in row-major touched order. Simple:
// coverage in 0..65536 | four point bits <<17. Complex: mask low then high.
// A draw is edged where its own edge or its clip's is in the tile; its
// coverage is what its clips leave of it, and no clip has an entry.
// Two or more edged entries require the complex block even if all bits
// are zero, and one does in a SAMPLED tile. No draw-count ceiling other than representability/resources.
struct Coverage {
  int width, height;
  std::span<const Index> index;
  Record words;
  Record tile(size_t i) const;
};

// Canonical comparison expands offsets, absent chunks and padding:
// header through entries, then per edged entry 16 rows followed by
// all its payloads in order. Unsupported flags and malformed records throw.
std::vector<uint32_t> canonical(Record record);

// Proof and rebasing for the same position, with the current frame's
// directory as witness. Never copy the reference's frame-local indices.
// An all-zero key is a tile written without one and never matches.
// A miss returns nullopt. The returned record owns its storage.
std::optional<std::vector<uint32_t>> rebase(Coverage reference, Coverage current, size_t tile);

// Optional sidecar per requested tile. Like the record, intrinsic to
// the child's geometry. Eight presence words and *every* locally simple
// touched pixel's mask, low/high words in row-major order.
struct Masks {
  uint32_t tile;
  Key key;
  std::vector<uint32_t> words;
};

// One shutter step. Each word holds a low, high pair of binary16 values:
// premultiplied encoded R,G; B,A; exact point alphas 0,1 and 2,3.
using Y5 = std::array<uint32_t, 4>;
struct Overlay {
  std::vector<Y5> pixels;
  std::vector<uint32_t> entity;
};
// A pixel of it: a colour, and what is let through at the four positions of its 3D samples.
Y5 pack(const C4& colour, const std::array<float, 4>& through, bool above = false);  // `above`: Paints::above
Y5 pack_units(const std::array<float, 4>& colour, const std::array<float, 4>& through);  // 0 to 1
// All 256 pixels of a tile with no edged entry or varying paint. The entries may
// hold levels.
struct FlatValue {
  Y5 y5;
  uint32_t entity;
  bool operator==(const FlatValue&) const = default;
};
static_assert(sizeof(FlatValue) == 20);
FlatValue composite_solids(Record entries, const Paints& paints);

// Coverage and paints must describe the same frame (rebase before replay).
Overlay replay(Coverage coverage, const Paints& paints);

// The same step as the cells a blur takes (soft.h). In linear light each fragment is converted before the mean, but for
// `encoded` of it (2^-16), which is the frame's own mean, of encoded values.
struct CellMean {
  bool colour = false;  // else the alpha alone
  bool linear = false;
  uint32_t encoded = 0;
  bool points = false;  // instead of a colour, the alphas at the four positions of 3D samples
  bool operator==(const CellMean&) const = default;
};
Cells cells_of(Coverage coverage, const Paints& paints, const CellMean& how);

}  // namespace palladion::render::coverage2d
