// N5 G: engine.overlay2d drawn by the 2D function (docs/doperpowers/ledgers/
// 2026-12-22-n5/g-dispatch.md, "G.1, as built"). Group kGroup (frame_data.h),
// beside the overlay node's `tier0`. Its overlay is motion.overlay.v2, which
// names the empty and the flat tiles, where today's is motion.overlay.v1; its
// ids are ids.v1. No preset names the group; tests prefer it.
//
// Four members, which give the same pixels and ids, and all but kStack the same records. kStack takes the steps that are
// cut into runs and kept layers (layer_view.h's LayerStack, stack.cpp), and no other: it lays what the nodes of those left.
// kFront (G.2) draws
// a step wholly on the GPU, from the draws' paths (front.cpp): one it can prove
// the size of, if the frame leaves its light steps to the GPU (LightSteps,
// frame_data.h) or the frame's steps have CostRow::front_from path points. kFrontGroups
// does so for a step with groups that clip or set draws apart or with paints that
// aren't solid and normal: with more passes, and the records member's kernels
// composite those tiles.
// kRecords (G.1), which takes every step, is described here. As the bytes are
// the same, the choice is in no key; it reads the frame's description alone,
// so a render repeats it.
//
// P draws the coverage on the CPU, and one pass composites its records on
// the GPU: a dispatch for the tiles' records and one for each
// kind of stored pixel (streams.h), and with ids one more for the tiles that
// store none. No two write one place, so there is no barrier between them. The
// pass is cut along the lists in a row, one tile at the finest.
//
// Every kernel that composites is there twice: for steps of solid, normal
// draws alone, and for the others (coverage2d_paint.slang).
//
// The frame data is regions::Producers::coverage. `sizes` builds the step,
// the CPU work fills the streams, `record` pushes one block a dispatch.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/render/coverage2d/frame_data.h"

namespace palladion::render::coverage2d {

inline constexpr char kKind[] = "engine.overlay2d";
inline constexpr char kFront[] = "coverage2d.front";
inline constexpr char kFrontGroups[] = "coverage2d.front.groups";
inline constexpr char kStack[] = "coverage2d.stack";
inline constexpr char kRecords[] = "coverage2d.records";

inline constexpr char kComposePass[] = "coverage2d.compose";
inline constexpr char kStackPass[] = "coverage2d.stack";
inline constexpr char kPlacesPass[] = "coverage2d.places";  // before it, the pictures' places (coverage2d_places.slang)

// The work counts of `sizes`: the pass's axis, then what its loops do.
inline constexpr char kTiles[] = "tiles";  // every tile's record, then the edged tiles, then the complex, each of
                                           // these by their levels: none, a few, many
inline constexpr char kEdgedTiles[] = "edged_tiles";
inline constexpr char kEdgedEntries[] = "edged_entries";    // walked by all of a tile's pixels at once
inline constexpr char kEdgedPayload[] = "edged_payload";
inline constexpr char kEdgedDepth[] = "edged_depth";        // the longest walk, once a dispatch
inline constexpr char kComplexTiles[] = "complex_tiles";
inline constexpr char kComplexEntries[] = "complex_entries";  // batches x entries
inline constexpr char kComplexMasks[] = "complex_masks";
inline constexpr char kComplexDepth[] = "complex_depth";
inline constexpr char kLevelEntries[] = "level_entries";  // TileLists::level_entries

struct ComposePush {
  uint64_t tiles = 0, words = 0, paints = 0, pixels = 0, records = 0, places = 0, found = 0;
  uint32_t width = 0, height = 0;
  uint32_t begin = 0, count = 0;
  uint32_t list = 0, values = 0, empties = 0, flats = 0, edged = 0;
  uint32_t points = 0, columns = 0, base = 0;
  uint32_t ends = 0, one = 0;
  uint64_t products = 0;  // where the step's kept layers are
  uint64_t ids = 0;
};
static_assert(sizeof(ComposePush) == 128);

struct PrefillPush {  // overlay2d's test-only prefill of the ids
  uint32_t width = 0, height = 0, pattern = 0, pad = 0;
  uint64_t ids = 0;
};
static_assert(sizeof(PrefillPush) == 24);

// The most dispatches of one chunk of the composite: the records, the flat tiles' ids, and each kind of tile (V_KINDS) with
// its complex pixels, and the whole forms.
inline constexpr uint32_t kComposeDispatches = 12;

struct CostRow {
  gpu::DeviceClass device_class;
  graph::Cost compose;  // without ids
  graph::Cost::Fs ids;  // more a tile with them
  uint64_t front_from = 0;  // the least points (bin::drawn_points) of a frame's steps for the front passes to draw them under LightSteps::Cpu
};
// Provisional on both classes (node_cost.cpp says from what).
std::span<const CostRow> cost_rows();

// Production takes the defaults.
struct Options {
  // Both: the front passes for the steps that fit them, else the CPU's records. kStack is there with any.
  enum class Members { Both, Front, Records };
  Members members = Members::Both;
  // Test-only: in place of the row's; 0: whatever they can prove. A Front
  // alone has no other to leave a step to.
  std::optional<uint64_t> front_from;
  // Tests, and whoever asks for the front passes by name (kFront, source::Parts::overlay): they draw steps on apple_tile too,
  // where the records member has them all.
  bool steps_everywhere = false;
  // Test-only: in how many dispatches each of their lists is drawn, on any class (front_cost.h).
  std::optional<uint32_t> front_parts;
  // Each paint is asked for at each pixel, so that the kernels' pictures are the CPU's to the bit. Else one that is even in a
  // tile is asked for at 25 of its points, and quadratics between them say the rest, to about 2^-11 (coverage2d_lean.slang);
  // and a draw is picked from a few pixels before or after where such a paint of it begins to show.
  bool exact = false;
  uint32_t front_fault = 0;  // test-only: P6's bounded faults (coverage2d_fine_common.slang)
  std::vector<CostRow> costs;  // test-only: in place of cost_rows(), and of every front pass's price

  // Test-only: a faulty or checking build of the kernels. `found`: the module
  // is the check build, and every tile's own counts are left in a Readback
  // slot, kFoundWords a tile.
  std::shared_ptr<const gpu::ShaderModule> module;
  std::shared_ptr<const gpu::ShaderModule> paint_module;  // the same of coverage2d_compose_paint
  bool found = false;
  // Test-only: fills the ids with a pattern in a pass of its own first.
  std::shared_ptr<const gpu::ShaderModule> prefill;
  uint32_t prefill_pattern = 0;
  struct Dispatched {
    std::string_view list;  // "records", "flat ids", "edged", "few", "many", "drawn", "lit", "brush"; "complex", "few complex", "many complex" or "drawn complex"
    uint32_t each = 1;      // tiles a group
    uint32_t index = 0;     // of the pass in the graph
    graph::Chunk chunk;
    ComposePush push;
    uint32_t x = 0, y = 0, z = 1;
  };
  std::function<void(const Dispatched&)> observe;
};

// Of a tile, as the edged kernel went over it: the most trips of a lane
// through the loop over the entries, the payload words read, the most of
// them for one pixel, 0. Then the same of the complex kernel, with the
// batches last. A flat tile's are 0, as is the second half of a tile in no
// complex list.
inline constexpr uint32_t kFoundWords = 8;

// The kept layers that a step reads are its node's inputs (port `layers`), in the order of StepLayers::names; and those of
// one that is cut are the layers that are laid (port `layers`) and its runs, from the lowest (port `runs`).
// On a registry that has the kind, ids.v1 and the composite's forms. Adds no preset line.
void register_coverage2d(graph::Registry& r, const Options& options = {});

}  // namespace palladion::render::coverage2d
