// The glass of one step of a view, for a node that draws its own views (raster_step.h's record with a Target) and moves
// what they show: the translucent draws' and the cards' surfaces in front of the view's opaque raster, composed among
// themselves only. The lists, their queues and their order are the stored view's; what a pixel keeps is not a picture but
//
//   Light    RGBA16Float: the radiance that the glass adds, and its coverage: over anything behind it, a pixel is
//            Light.rgb + (1 - Light.a) x what is there. The mean of the pixel's four samples, each in front of the
//            opaque surface that the sample has.
//   Display  RGBA16Float: the display-linear colour that it adds, and its coverage by radiance (Light.a less that by
//            display-linear surfaces). Written, and larger than 1x1, only where display() holds.
//   Draw     R32Uint: one more than the draw of the surface nearest to the camera at any of the four samples, by its
//            place among the frame's draws and then its cards; 0 where the pixel has no glass.
//   Near     R32Float: that surface's depth there, reversed as the raster's; 0 where there is none.
//
// The node gives its passes in its plan, its pipelines, and in each callback calls the one here of that name. A view takes
// kPasses passes in a row, after its opaque raster and before the next view's: the pools and the large scratch serve one
// view after another, so a node with two views has one of each. A view that overflows a pool is judged with the node's
// others, and the graph runs the node again with room for it, as it does for the stored view.
#pragma once
#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/graph/registry.h"
#include "palladion/render/view3d/raster_step.h"

namespace palladion::render::view3d::glass_step {

/// The node's slots that the views share, in this order: three streams of the cards', the pools' header as it opens, the
/// heads with the queues, the nodes, the pages' arguments.
enum Shared : std::uint32_t { Glyphs, Curves, Words, Opening, Heads, Nodes, Arguments, kShared };
/// And those that each view has: the pools' header, what the judge reads of it, the fill's raster extent (which Apple
/// keeps in tile memory, so no two passes may have the same), and the four textures.
enum Own : std::uint32_t { Counters, Judged, Extent, Light, Display, Draw, Near, kOwn };
std::vector<graph::SlotTemplate> shared_slots(), own_slots(gpu::DeviceClass);

/// Where a view's things are among the node's slots. `step` and `records` are filled by raster_step::upload with the
/// view's target; `color` and `depth` are its raster, by the pipeline raster_step::coded_pipeline, both sampled later.
struct Slots {
  std::uint32_t step, records, color, depth;
  std::uint32_t shared, own;  // the first of each
};

inline constexpr std::uint32_t kPasses = 7;
/// `view`: the shape of the node, whose first port has the view's surfaces given as a formula, as engine.view3d's. They
/// are cut by the count "rows", and priced by "pixels", which the node counts of its views (raster_step::counts).
std::vector<graph::PassTemplate> passes(gpu::DeviceClass, const graph::NodeShape& view, const Slots&);
/// The point where every view is judged, after the last one's report.
graph::JudgedPoint judged(std::span<const Slots> views);
/// The capacities, in a row among the node's own.
std::vector<std::string> capacities();

/// What the views' raster and their kernels need of a device, and the pipelines, in a row among the node's.
std::vector<graph::Need> needs();
std::vector<std::shared_ptr<const gpu::ShaderModule>> modules(gpu::DeviceClass);
std::vector<std::variant<gpu::ComputePipelineDesc, gpu::RenderPipelineDesc>> pipelines(gpu::DeviceClass);

/// Whether the frame has glass at all, and whether some of it is display-linear.
bool any(const void* frame), display(const void* frame);

/// Each context is the node's; `capacities` and `pipelines`: where its first of them is.
///
/// The slots' bytes and extents, the counts and the bands, for `views` of one target, in a Sizes that has room for every
/// slot; its error where they cannot be drawn.
void sizes(const graph::SizeContext&, gpu::DeviceClass, std::span<const Slots> views, const raster_step::Target&, std::uint32_t capacities,
           graph::Sizes&);
/// The shared streams, once for all views.
void upload(const graph::CpuContext&, const Slots&);
/// Pass `pass` of a view's kPasses.
void record(graph::RecordContext&, std::uint32_t pass, std::uint32_t pipelines, std::uint32_t step, const raster_step::Target&, const Slots&);
/// Of what `judged` hands over.
void judge(graph::Judgement&, gpu::DeviceClass, std::uint32_t capacities, std::span<const std::span<const std::byte>> words);

}  // namespace palladion::render::view3d::glass_step
