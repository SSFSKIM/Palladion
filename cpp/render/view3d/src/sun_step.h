// A lamp's map (shaders/view3d/sun_map.slang), for a form that shades a view itself: the passes that find where it lies and draw
// it, before the form's own. Where surfaces are that formulas give is known on the GPU alone, so a pass that draws nothing finds how
// far those reach, and a kernel lays the map over that, over what the processor knows, and over what is in sight.
#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/view3d/raster_step.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d::sun_step {

/// The form's slots that it takes, from `first` on, in this order; the step's records are the form's own slots 0 and 1.
enum Slot : std::uint32_t { Ask, Reach, Map, Depth, Found, ReachMeshes, MapMeshes, kSlots };
std::vector<graph::SlotTemplate> slots();
/// Three passes: how far surfaces reach, where the map lies, the map. A pass before them makes Reach's words 0.
enum Pass : std::uint32_t { Find, Fit, Draw, kPasses };
std::vector<graph::PassTemplate> passes(const graph::NodeShape& view, std::uint32_t first);
inline constexpr std::uint32_t kReachBytes = 12 * sizeof(std::uint32_t);
/// What the form's own pass reads of it.
std::vector<graph::UseTemplate> uses(std::uint32_t first);

/// Whether the frame has one.
bool casts(const FrameData&);
/// The slots' sizes, after those that `s` has, which are `first`; those that the frame needs none of are absent, and so are the passes that
/// write only such. And the processor's work, after raster_step::upload.
void sizes(const FrameData&, const graph::SizeContext&, std::uint32_t first, graph::Sizes& s);
void upload(const graph::CpuContext&, const FrameData&, std::uint32_t step, std::uint32_t first);
/// Pass `which`, with the pipelines for it: the module's own, of `images_step::of_draws`.
struct Pipelines {
  raster_step::Pipelines find, solid, sheer;
  gpu::Pipeline* fit;
};
void record(graph::RecordContext&, const FrameData&, std::uint32_t which, std::uint32_t first, const Pipelines&);
/// The fields of the pushed block of the form's own pass.
void push(const graph::RecordContext&, const gpu::PassEncoder&, const FrameData&, std::uint32_t first, abi::Raster&);

}  // namespace palladion::render::view3d::sun_step
