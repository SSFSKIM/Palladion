// A step of a view in one pass over Apple's tile memory (tile.cpp), and what of view.cpp it is made with.
#pragma once
#include <span>
#include <string>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/render/view3d/raster_step.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d {

namespace tile_step {
/// The member of `like`'s group that draws the views with layers so, for AppleTile. `like`: the group's list member, whose
/// kind, forms and further needs it has.
graph::Implementation member(const graph::Implementation& like, ViewStorage storage);
/// The fewest nodes that hold what the tiles of each part asked for, and let few of them ask twice: the counter that all
/// share is the one every core waits for. At most four times what was asked for, however uneven.
std::uint64_t nodes_needed(std::span<const std::uint64_t> asked);
/// In how many bands a frame is drawn that wants room for `wanted` nodes over all of them, and the room of one of them,
/// which holds at most `most_bytes` (0: no limit of the device's) and at most a gigabyte. A fourth more of them than would do
/// if all rows had as many layers; at most kMostBands, and where those run out the frame is refused.
struct Bands {
  std::uint32_t count;
  std::uint64_t nodes;
};
inline constexpr std::uint32_t kMostBands = 64;
Bands bands_of(std::uint64_t wanted, std::uint64_t most_bytes);
}  // namespace tile_step

namespace parts {
const FrameData& frame(const void* context);  // the graph's; throws std::invalid_argument
std::string mismatch(const graph::SizeContext&, const FrameData&);
graph::Cost raster_cost(bool apple, const char* triangles);
std::uint64_t edge_records(const graph::SizeContext&, std::uint32_t capacity);  // the fragment's
std::uint64_t triangles(const FrameData&, ChunkRange);
// The size of its records where its shaders draw the lamps' whole light, and what writes that, after raster_step::upload.
std::uint64_t whole_records(const FrameData&, std::uint32_t step);
void put_whole(const FrameData&, std::uint32_t step, std::uint32_t light, std::uint32_t width, std::span<std::byte> uniforms, std::span<std::byte> records);
void use_surfaces(graph::PassTemplate&, const graph::NodeShape& view, std::uint32_t stage);
// Once a pass, before its draws; false where something cannot be pinned: the recording is refused.
bool push_table(graph::RecordContext&, gpu::PassEncoder&, abi::Raster&, const FrameData&, std::uint32_t first, std::uint32_t step);
void draw_ranges(gpu::PassEncoder&, const raster_step::Faces&, const abi::Raster&, const FrameData&, ChunkRange);
// After draw_ranges, of the copies of things (copies.h) those that are solid or the others. `first`: as push_table's.
void draw_copies(const graph::RecordContext&, gpu::PassEncoder&, const raster_step::Faces&, const abi::Raster&, const FrameData&, bool solid, std::uint32_t first);
bool draws_twice(const FrameData&);  // whether its solids are drawn once more, with touching()
std::uint64_t most_copied_triangles(const FrameData&);  // if the picture showed every one, as triangles() counts them
void count_draw(std::uint32_t vertices);
bool addressable(std::uint64_t count, std::uint32_t words);
std::uint32_t light_of(const graph::Node& view);
bool has_air(const graph::FitContext&);  // the list member says of such a frame that it can't be drawn
}  // namespace parts

}  // namespace palladion::render::view3d
