// N5 G.2: immutable input of one step. A path's words hold no offsets into
// a frame: the paths of a step are laid one after another in one region, and
// a draw names its own by its first word there. The ordinal of a compact
// draw preserves paint order.
#pragma once
#include "palladion/render/coverage2d/bin_layout.h"
#include "palladion/render/coverage2d/cpu.h"

#include <memory>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace palladion::render::coverage2d::bin {
// What a path's words depend on: a fill's geometry, or a stroke's outline.
struct PathKey {
  scene::GeometryRef::Kind kind = scene::GeometryRef::Kind::Resource;
  ir::Hash hash;
  std::optional<OutlineKey> outline;
  bool operator==(const PathKey&) const = default;
};
struct PathKeyHash {
  size_t operator()(const PathKey& k) const;
};
// A path as the kernels read it, and its curves again as the host's bounds
// take them, eight at once: each control point's coordinate in a row, the
// last point repeated to four, and in `lines` a mask of those with two.
// Curves past the last are all points at infinity, which no fast path takes.
// `groups`: each eight curves in one, eight such at once: the box of their
// points (middle and half its size, no smaller), the largest diagonal of one
// curve's own, how many they are, how many of those are not lines, and over these the second difference that sets a
// curve's chords (squared px of deviation for a map of scale 1, times 1/tol
// under the root): its sum, its most, and the sum of its roots.
struct PathWords {
  static constexpr size_t kLanes = 8;
  struct alignas(32) Curves {
    float x[4][kLanes], y[4][kLanes];
    int32_t lines[kLanes], quads[kLanes];  // -1 or 0
  };
  std::vector<uint32_t> words;
  struct alignas(32) Groups {
    float x[kLanes], y[kLanes], w[kLanes], h[kLanes], reach[kLanes], count[kLanes], bent[kLanes], sum[kLanes], most[kLanes], roots[kLanes];
  };
  std::vector<Curves> curves;
  std::vector<Groups> groups;
  size_t bytes() const { return sizeof *this + 4*words.size() + sizeof(Curves)*curves.size() + sizeof(Groups)*groups.size(); }
};
using PathRef = std::shared_ptr<const PathWords>;

// Paths' words kept across frames, shared by every worker of a render.
// Named by content alone, so keeping one cannot change a picture. Bounded as
// OutlineStore is: once a table holds half of `bytes`, another starts and
// the one before last goes; what is still found moves along.
class PathStore {
 public:
  explicit PathStore(size_t bytes = size_t(128) << 20) : half_(bytes/2) {}
  struct Item {
    PathKey key;
    PathRef words;  // null: not found, or not made yet
  };
  void find(std::span<Item> items);
  void keep(std::span<const Item> made);
  size_t bytes() const;

 private:
  struct Table {
    std::unordered_map<PathKey, PathRef, PathKeyHash> words;
    size_t bytes = 0;
  };
  void insert(const Item& item);
  const size_t half_;
  mutable std::shared_mutex m_;
  Table now_, before_;
};

struct Path {
  PathKey key;
  PathRef words;
  uint32_t offset = 0;  // its first word in the region
};
struct Draw {
  uint32_t original, path;  // its path's first word
  LastMap map;
  uint32_t flags;
  // A solid's colour, premultiplied; or the bits of a gradient's words.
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
};
struct Upload {
  std::vector<Draw> draws;
  std::vector<uint32_t> gradients;  // the paint table after them
  bool plain = true;                // Paints::plain
  std::vector<Path> paths;  // those a draw names, by offset
  uint32_t path_words = 0;
  Bounds bounds;
  std::array<uint32_t,C_WORDS> constants{};
  std::string refusal;  // nonempty: no dispatch, including fused forms
  explicit operator bool() const { return refusal.empty(); }
};
// `lanes`: off, every curve is bounded by itself, so more closely.
Upload build(const scene::FrameDescription&, size_t step, int width, int height, OutlineStore&,
             const CpuResources& = {}, float tolerance = .05f, PathStore* kept = nullptr, bool lanes = true);
// The points of the step's drawn paths, a path once a draw: what drawing it
// costs the CPU grows with them. Read from the description alone, so that a
// frame gives one figure whatever was drawn before it. An unreadable path has none.
uint64_t drawn_points(const scene::FrameDescription&, size_t step, const CpuResources& = {});
// The region of the paths, path_words long.
void write_paths(const Upload&, std::span<std::byte>);
}  // namespace palladion::render::coverage2d::bin
