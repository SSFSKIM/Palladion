// N5 G: engine.overlay2d drawn by the 2D function (docs/doperpowers/ledgers/
// 2026-12-22-n5/g-dispatch.md, "G.1, as it will be built"). Group kGroup
// (frame_data.h), beside the overlay node's `tier0`, writing the same forms:
// motion.overlay.v1 and ids.v1. No preset names the group; tests prefer it.
//
// Two members so far, equal byte for byte:
//
//   kRecords  P draws the coverage, the GPU composites its records. Three
//             passes, each cut along its own list of tiles (streams.h), one
//             tile at the finest; together they write every pixel once, so
//             they are one complementary set over the outputs.
//   kFinished P finishes the pixels and the GPU stores them. It fits any
//             frame, and sends 20 bytes a pixel.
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
inline constexpr char kRecords[] = "coverage2d.records";
inline constexpr char kFinished[] = "coverage2d.cpu";

inline constexpr char kFlatPass[] = "coverage2d.flat";
inline constexpr char kEdgedPass[] = "coverage2d.edged";
inline constexpr char kComplexPass[] = "coverage2d.complex";
inline constexpr char kStorePass[] = "coverage2d.store";
inline constexpr char kIdsPass[] = "coverage2d.ids";

// The work counts of `sizes`: the passes' axes, then what their loops do.
inline constexpr char kFlatTiles[] = "flat_tiles";          // empty ones first
inline constexpr char kEdgedTiles[] = "edged_tiles";
inline constexpr char kEdgedEntries[] = "edged_entries";    // walked by all of a tile's pixels at once
inline constexpr char kEdgedPayload[] = "edged_payload";
inline constexpr char kEdgedDepth[] = "edged_depth";        // the longest walk, once a dispatch
inline constexpr char kComplexTiles[] = "complex_tiles";
inline constexpr char kComplexEntries[] = "complex_entries";  // batches x entries
inline constexpr char kComplexMasks[] = "complex_masks";
inline constexpr char kComplexDepth[] = "complex_depth";
inline constexpr char kIdRows[] = "id_rows";                // of tiles

struct ComposePush {
  uint64_t tiles = 0, words = 0, paints = 0, overlay = 0, found = 0;
  uint32_t width = 0, height = 0;
  uint32_t begin = 0, count = 0;
  uint32_t list = 0, empties = 0, values = 0;
  uint32_t points = 0, columns = 0, pad = 0;
  uint64_t ids = 0;
};
static_assert(sizeof(ComposePush) == 88);

struct PrefillPush {  // overlay2d's test-only prefill of the ids
  uint32_t width = 0, height = 0, pattern = 0, pad = 0;
  uint64_t ids = 0;
};
static_assert(sizeof(PrefillPush) == 24);

struct CostRow {
  gpu::DeviceClass device_class;
  std::optional<graph::Cost> flat, edged, complex, ids;
};
// Provisional on both classes.
std::span<const CostRow> cost_rows();

// Production takes the defaults.
struct Options {
  std::vector<CostRow> costs;  // test-only: in place of cost_rows()

  // Timed arms. One pass for the three dispatches, uncut: what the barriers
  // between them cost. The streams copied to device memory first: what
  // reading them in place costs.
  bool one_pass = false;
  bool copied = false;

  // Test-only: a faulty or checking build of the kernels. `found`: the module
  // is the check build, and every tile's own counts are left in a Readback
  // slot, kFoundWords a tile.
  std::shared_ptr<const gpu::ShaderModule> module;
  bool found = false;
  // Test-only: fills the ids with a pattern in a pass of its own first.
  std::shared_ptr<const gpu::ShaderModule> prefill;
  uint32_t prefill_pattern = 0;
  struct Dispatched {
    std::string_view pass;
    uint32_t index = 0;  // of the pass in the graph
    graph::Chunk chunk;
    ComposePush push;
    uint32_t x = 0, y = 0;
  };
  std::function<void(const Dispatched&)> observe;
};

// Of a tile, as the edged pass went over it: the most trips of a lane
// through the loop over the entries, the payload words read, the most of
// them for one pixel, 0. Then the same of the complex pass, with the
// batches last. A flat tile's are 0, as is the second half of a tile in no
// complex list.
inline constexpr uint32_t kFoundWords = 8;

// On a registry that has the kind and both forms. Adds no preset line.
void register_coverage2d(graph::Registry& r, const Options& options = {});

}  // namespace palladion::render::coverage2d
