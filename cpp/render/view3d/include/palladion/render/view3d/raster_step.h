// The opaque raster of one step of a view, for a fused form whose first link is engine.view3d's opaque member and whose
// own kernel reads the four samples of a pixel: the member's raster pass, over the same records and meshes and through
// the same shaders, without the draw numbers and the depth that only the member's resolve reads. Clearing the colour to
// the step's background says what the draw numbers did, where nothing is drawn.
#pragma once
#include <span>
#include <string>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d::raster_step {

/// The form's own first slots, and the index of the raster among them: RGBA16Float at 4x, RGB the colour as halves,
/// alpha 1 where it is radiance and 0 where it is display-linear, the background included.
std::vector<graph::SlotTemplate> slots();
inline constexpr std::uint32_t kSlots = 4, kColor = 2;
/// The pass that draws it, for the first link's shape, and its pipeline.
graph::PassTemplate pass(gpu::DeviceClass, const graph::NodeShape& view);
gpu::RenderPipelineDesc pipeline(std::string label);

/// Each context is the form's own, its first node the view's.
///
/// Whether the frame is one the member takes: nothing translucent and no glyph. Recorded in `misfit` where it is not.
bool fits(const graph::FitContext&);
/// The work counts of `pass`, on a frame that fits.
std::vector<graph::Count> counts(const void* frame, std::uint32_t width, std::uint32_t height);
/// The bytes of the slots, or why this frame's view cannot be drawn. No counts.
graph::Sizes sizes(const graph::SizeContext&);
void upload(const graph::CpuContext&);
void record(graph::RecordContext&, gpu::Pipeline* pipeline);

}  // namespace palladion::render::view3d::raster_step

// The same for a view with something translucent, whose first link is engine.view3d's general member: the member's own
// passes, but that its resolve and its tail leave only the four composed samples of each pixel that has a list. The
// form's kernel reads those, and the raster's four samples of every other pixel. The pools are judged as the member's
// are, under the form's own names: a store of samples in place of the edges'.
namespace palladion::render::view3d::list_step {

/// The form's own first slots. `kHeads`: a word a pixel, one more than the record of its samples in `kSamples` (64
/// bytes each: per sample O and W, then S, as halves), or 0, or past the store. `kColor`: raster_step's.
inline constexpr std::uint32_t kSlots = 17, kColor = 9, kHeads = 13, kSamples = 16;
/// The form's first passes; the report of the pools, the last of them, may come after others of the form's.
inline constexpr std::uint32_t kPasses = 8, kReport = 7;
graph::Fragment plan(const graph::NodeShape& view, const graph::PlanContext&);
/// The modules and pipelines, first in the form's.
void kernels(graph::Executable&, gpu::DeviceClass, CountLinks);
graph::Sizes sizes(const graph::SizeContext&, gpu::DeviceClass);
void upload(const graph::CpuContext&);
/// `pass`, counted as `plan` returns them.
void record(graph::RecordContext&, std::uint32_t pass, CountLinks);
graph::Judgement judge(gpu::DeviceClass, CountLinks, std::span<const std::span<const std::byte>>);

}  // namespace palladion::render::view3d::list_step
