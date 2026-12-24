// A step of a view in one pass over Apple's tile memory (tile.cpp), and what of view.cpp it is made with.
#pragma once
#include <span>
#include <string>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d {

namespace tile_step {
/// The member of `like`'s group that draws the views with layers so, for AppleTile. `like`: the group's list member, whose
/// kind, forms and further needs it has.
graph::Implementation member(const graph::Implementation& like, ViewStorage storage);
}  // namespace tile_step

namespace parts {
const FrameData& frame(const void* context);  // the graph's; throws std::invalid_argument
std::string mismatch(const graph::SizeContext&, const FrameData&);
graph::Cost raster_cost(bool apple, const char* triangles);
std::uint64_t edge_records(const graph::SizeContext&, std::uint32_t capacity);  // the fragment's
std::uint64_t triangles(const FrameData&, std::span<const std::uint32_t> draws);
void use_surfaces(graph::PassTemplate&, const graph::NodeShape& view, std::uint32_t stage);
bool draw_meshes(graph::RecordContext&, gpu::PassEncoder&, gpu::Pipeline*, gpu::Pipeline* cut, const abi::Raster&, const FrameData&,
                 std::span<const std::uint32_t> draws, std::uint32_t first, std::uint32_t step);
void count_draw(std::uint32_t vertices);
bool addressable(std::uint64_t count, std::uint32_t words);
std::uint32_t light_of(const graph::Node& view);
}  // namespace parts

}  // namespace palladion::render::view3d
