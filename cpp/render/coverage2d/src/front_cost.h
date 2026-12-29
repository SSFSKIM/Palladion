// What the front passes (front.cpp) are priced by, and in how many dispatches each draws its list.
//
// Metal's watchdog ends a dispatch that lasts too long, and these passes' indirect dispatches have no axis that the graph
// could cut them on: what a tile takes is known on the GPU alone. So on apple_tile a list is drawn in several dispatches, by
// how much work the host's bounds let there be, and every part passes over the groups that are another's
// or is dispatched for its own alone (coverage2d_parts.slang). On vulkan_core every list is drawn at once.
#pragma once
#include <cstdint>
#include <optional>
#include <vector>

#include "node_parts.h"

namespace palladion::render::coverage2d::parts {

enum Kernel : uint32_t { BinDraws, BinPrep, BinCurves, BinCount, BinRows, BinScan, BinPlace, Records, FineOne, FineBatch, FineAny, FlatIds, kKernels,
                         // The further ones of steps that fold.
                         FoldTiles = kKernels, FoldDeep, CoverDraws, CoverPixels, CoverDeep, LayTiles, Edged, EdgedComplex, Few, FewFlat, Many, ManyComplex, DrawnPaint, DrawnComplex, Lit, Brush, Creased, CreasedComplex, MadeComplex, MakeForm, MakeBrush, MakePaint, MakeImage, JoinStart, JoinTiles, Joined_, JoinedFlat, JoinedComplex, JoinedComplexFlat, Values, PicturePlaces,
                         FoldAny, RunsDraws, RunsCount, RunsRows, RunsPlace, kAllKernels,
                         PackLayer = kAllKernels, GatherReport,  // a layer's node's and that of several pictures, their last pipelines
                         SoftAlong = kAllKernels + 1, SoftAcross, SoftFirst, SoftSecond };  // of blurred pictures, after the report's

// Counts of an upload that the prices name: groups of 64 lanes along the axis that a pass is cut on, and work.
inline constexpr char kDrawGroups[] = "draw_groups", kVerbGroups[] = "verb_groups", kChordGroups[] = "chord_groups", kRowGroups[] = "row_groups", kPlaceGroups[] = "place_groups";
inline constexpr char kPackTime[] = "pack_ns";

// The most dispatches a list is drawn in on apple_tile.
inline constexpr uint32_t kMostParts = 256;
// Of a pass that draws one upload there: in how many dispatches, and the most that one of them lasts.
struct Timed {
  uint32_t parts = 1;
  uint64_t ns = 0;
};
Timed timed(Kernel kernel, const bin::Upload& upload);
// `parts`: the most that each list is drawn in, where not the class's own (Options::front_parts).
graph::Cost price(Kernel kernel, gpu::DeviceClass device_class, std::optional<uint32_t> parts = {});
// The counts of a node that draws several uploads, each by dispatches of its own: `all` with one more's.
void join_counts(std::vector<graph::Count>& all, const std::vector<graph::Count>& of);

}  // namespace palladion::render::coverage2d::parts
