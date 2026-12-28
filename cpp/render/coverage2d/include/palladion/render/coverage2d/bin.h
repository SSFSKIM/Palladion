// N5 G.2: immutable input of one step. A path's words hold no offsets into
// a frame: the paths of a step are laid one after another in one region, and
// a draw names its own by its first word there. The ordinal of a compact
// draw preserves paint order.
#pragma once
#include "palladion/render/coverage2d/bin_layout.h"
#include "palladion/render/coverage2d/cpu.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <vector>

namespace palladion::render::coverage2d::bin {
// A path as the kernels read it, and what the host's bounds take first of its
// curves. `groups`: each eight curves in one, eight such at once: the box of their
// points (middle and half its size, no smaller), the largest diagonal of one
// curve's own, how many they are, how many of those are not lines, and over these the second difference that sets a
// curve's chords (squared px of deviation for a map of scale 1, times 1/tol
// under the root): its sum, its most, and the sum of its roots. A side of a
// stroke counts as so many as it has chords, none of them bent, each no longer than `reach`, and its box is that of the side.
struct PathWords {
  static constexpr size_t kLanes = 8;
  // Eight curves: each control point's coordinate in a row, the
  // last point repeated to four, and in `lines` a mask of those with two.
  // Curves past the last are all points at infinity, which no fast path takes.
  struct alignas(32) Curves {
    float x[4][kLanes], y[4][kLanes];
    int32_t lines[kLanes], quads[kLanes];  // -1 or 0
    int32_t chords[kLanes];                // of a side (G2_SIDE), whose points are its cubic's; else 0
  };
  struct alignas(32) Groups {
    float x[kLanes], y[kLanes], w[kLanes], h[kLanes], reach[kLanes], count[kLanes], bent[kLanes], sum[kLanes], most[kLanes], roots[kLanes];
  };
  std::span<const uint32_t> words;
  std::span<const Groups> groups;
  // How far its curves can go along each axis, summed, both ways, and how many lines without a break they make: a step
  // with groups bounds its edges' pixels by it.
  float across = 0, down = 0;
  uint32_t lines = 0;
  uint32_t sides = 0, chords = 0;  // of a stroke, how many sides are cut from a cubic, and the most chords of one
  uint32_t blocks() const { return (words[0]+kLanes-1)/kLanes; }
  bool curves(size_t block, Curves&) const;  // whether they are all lines
  // How far a point of an outline lies from where it should: it was rounded to binary32 before the last map.
  float rounding() const {
    float most = 0;
    for (size_t i = 2; i < 6; ++i) most = std::max(most, std::abs(std::bit_cast<float>(words[i])));
    return 0x1p-22f*most;
  }
};

// Paths' words kept across frames, shared by every worker of a render.
// Named by content alone, so keeping one cannot change a picture. Bounded as
// OutlineStore is: once a table holds half of `bytes`, another starts and
// the one before last goes; what is still found is copied along. A step
// that was built holds the tables it read (Upload::held). A path that a scene
// generates is kept from the second time on that it is asked for: many are
// drawn in one picture only, and those would push the others out.
struct PathName;
struct PathEntry;
struct ChunkPool;
class Chunks;
class PathStore {
 public:
  explicit PathStore(size_t bytes = size_t(128) << 20);
  ~PathStore();
  size_t bytes() const;  // held now by both tables

  // For build (src/paths.h). What is kept under each name, or null; `older`
  // are those that only the table before has.
  struct Table;
  using Held = std::array<std::shared_ptr<const Table>, 2>;
  Held find(std::span<const PathName>, std::span<const PathEntry*> found, std::vector<uint32_t>& older) const;
  void keep(const Chunks& made);
  bool again(const PathName&) const;  // whether it was asked before, as far as is remembered
  const std::shared_ptr<ChunkPool>& pool() const { return pool_; }  // for those not to be kept
  struct Strokes;
  Strokes& strokes() const { return *strokes_; }  // those that a worker outlines now
  uint64_t outlined() const;                      // strokes outlined for it so far

 private:
  static constexpr size_t kSeen = size_t(1) << 16;
  const size_t half_, slots_;
  mutable std::mutex m_;  // of the two pointers and what a table holds; never held for a lookup
  std::shared_ptr<Table> now_;
  std::shared_ptr<const Table> before_;
  std::shared_ptr<ChunkPool> pool_;
  std::unique_ptr<std::atomic<uint32_t>[]> seen_;  // a mark of the last name that fell on each place
  std::unique_ptr<Strokes> strokes_;
};

struct Path {
  const PathWords* words;
  uint32_t offset;  // its first word in the region
};
struct Draw {
  uint32_t original, path;  // its path's first word
  LastMap map;
  uint32_t flags;
  // Paint::color, which is read of a solid.
  struct {
    std::array<float, 4> color;
    uint32_t entity;
  } paint;
};
static_assert(sizeof(Draw) == 4 * G2_DRAW_WORDS && offsetof(Draw, flags) == 40);
struct Push {
  uint64_t constants, draws, paths, work, report;
  uint32_t first = 0, count = UINT32_MAX;  // logical range for a cut
};

// How many times as long as a solid or a gradient a picture or a paint with PAINT_RARE is composited (Bounds::steps_weight), and
// one of PAINT_DRAWN; and what one counts for more in a tile that it is creased in (CREASES_*).
inline constexpr uint32_t kRareWeight = 2, kDrawnWeight = 4, kCreasedWeight = 16;

// All units of work are before the opaque cut. The groups, padding included,
// are of P0, P1, P2's two halves (a lane a verb, then a chord), P3, P4 and P5
// (rows, then chords). Steps charge chord emission, clip visits and replay of
// midpoint splits. Row visits include the backdrop walk in P2. The most of
// steps, rows and incidences are of one chord, the unit of P2 and P5.
struct Bounds {
  uint32_t path_tiles{}, verbs{}, rows{}, rank_pairs{}, incidences{}, max_tile_segments{}, work_words{}, report_words{};
  uint32_t max_entries{}, max_width{}, max_path_segments{}, steps{}, max_steps{};
  uint32_t row_visits{}, max_row_visits{}, max_incidences{}, scan_blocks[2]{};
  uint32_t chords{}, max_chords{};
  std::array<uint32_t,7> groups{};
  // For a kept layer (layer.h): the tiles that a segment or a picture can lie in, or beside; and of the others those that a
  // gradient can. All the rest are one value, their neighbours' cells next to them too.
  uint32_t edge_tiles{}, shaded_tiles{};
  uint32_t window_edges{}, window_shaded{};  // the same among the tiles that are drawn
  uint64_t edged{}, edge_pixels{};  // over the draws, the tiles that an edge of one lies in, and the pixels that it touches
  // Of a step that folds: what its folded lists take, and by path tile the
  // edges whose coverage is taken by itself, their pixels, and the records
  // made of them (bin_layout.h).
  uint32_t step_words{}, held{}, covers{}, pixels{}, heads{}, chunk_words{}, cover_words{};
  // The steps of the tiles that can be held, each counted as often as compositing it takes longer than a solid's or a
  // gradient's, of all of them and of the one with the most.
  uint64_t steps_weight{}, max_steps_weight{};
  // By tile, the paints that a pass can make before it (paint_layout.h, MADE_BY), and for how many of them there is room: a step
  // with more has none of them made, whose tiles are drawn by the kernels that know all paints.
  uint32_t dear{}, made{};
  uint32_t deep_tiles{}, room_words{};  // the tiles that `foldAny` folds, and what it lays them out in
};
using TileWindow = std::array<uint32_t, 4>;  // C_WINDOW
struct Upload {
  std::vector<Draw> draws;
  // Of a step that folds, after them: the rows of further paints, of all paints again as record.h's readers take them,
  // and the base's; what the painted ones' rows name; the groups' ends, and what folding reads (bin_layout.h).
  std::vector<uint32_t> tables;
  PaintTable paints;  // whose words are in `tables`, and whose pictures follow them
  size_t table_words() const { return tables.size() + paints.picture_words(); }
  size_t places_at() const { return draws.size() * sizeof(Draw) + 4 * tables.size(); }  // the byte of the pictures' places
  bool rough = false;  // the cover slot has room for less than the step can take (Bounds::pixels, chunk_words), and P6's passes say what it took
  bool folds = false;  // groups that clip or set draws apart, a draw that isn't solid and normal, or a base
  uint32_t lit = 0;  // which DIRECT_FORM kinds can cover a tile by themselves
  bool further = false;  // a blend that only the kernels of drawn paints know (BLEND_FURTHER)
  bool creased = false;  // a bent draw may show more than one place at rest in a pixel (CREASES_*)
  uint32_t rows = 0;   // paints, the further ones included
  std::vector<Path> paths;  // those a draw names, by offset
  std::vector<std::shared_ptr<const void>> held;  // what the paths lie in
  uint32_t path_words = 0;
  Bounds bounds;
  std::array<uint32_t,C_WORDS> constants{};
  std::string refusal;  // nonempty: no dispatch, including fused forms
  explicit operator bool() const { return refusal.empty(); }
};
// `lanes`: off, every curve is bounded by itself, so more closely. `layers`: the step's, where kept ones are read. `fold`:
// it is laid out for the passes of steps that fold, whether or not it needs them. `window`: only these tiles are drawn.
// `above`: as CpuFrame's; with `fold`.
// `look`: whether the draws are bounded by what can be seen of them (src/seen.h), and hidden ones left out. Such a step is
// laid out for folding. Auto: where it is deep, or else refused.
enum class See { Auto, Never, Always };
// `rough`: its reader learns from frames how much of the cover slot they need, and asks for that (Upload::rough).
inline std::atomic<See> see_as{See::Auto};  // test-only: what Auto is
inline std::atomic<bool> rough_always{false};  // test-only: `rough` steps have next to no room at first
Upload build(const scene::FrameDescription&, size_t step, int width, int height, const CpuResources& = {},
             float tolerance = kCurveTolerance, PathStore* kept = nullptr, bool lanes = true, SoftStore* soft = nullptr,
             const ResidentPlaces* resident = nullptr, const StepLayers* layers = nullptr, bool fold = false,
             const TileWindow& window = {}, bool above = false, See look = See::Auto, bool rough = false);
// Lays out the cover slot in a step's constants with room for so many pixels and words of chunks. Its words, saturated.
uint32_t lay_cover(std::span<uint32_t> constants, const Bounds&, uint32_t pixels, uint32_t chunk_words);
// The points of the step's drawn paths, a path once a draw: what drawing it
// costs the CPU grows with them. Read from the description alone, so that a
// frame gives one figure whatever was drawn before it. An unreadable path has none.
uint64_t drawn_points(const scene::FrameDescription&, size_t step, const CpuResources& = {});
// The region of the paths, path_words long.
void write_paths(const Upload&, std::span<std::byte>);
}  // namespace palladion::render::coverage2d::bin
