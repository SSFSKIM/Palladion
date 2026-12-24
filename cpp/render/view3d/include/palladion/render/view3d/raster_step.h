// The opaque raster of one step of a view, for a fused form whose first link is engine.view3d's opaque member and whose
// own kernel reads the four samples of a pixel: the member's raster pass, over the same records and meshes and through
// the same shaders, without the draw numbers and the depth that only the member's resolve reads. Clearing the colour to
// the step's background says what the draw numbers did, where nothing is drawn.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d::raster_step {

/// The form's own first slots, and the index of the raster among them: RGBA16Float at 4x, RGB the colour as halves,
/// alpha 1 where it is radiance and 0 where it is display-linear, the background included.
std::vector<graph::SlotTemplate> slots();
inline constexpr std::uint32_t kSlots = 4, kColor = 2, kDepth = 3;
/// The pass that draws it, for the first link's shape, and its pipeline.
graph::PassTemplate pass(gpu::DeviceClass, const graph::NodeShape& view);
gpu::RenderPipelineDesc pipeline(std::string label);
/// The one beside a pipeline of an opaque raster, for the draws with holes (PreparedView::cut).
gpu::RenderPipelineDesc cut(gpu::RenderPipelineDesc);
struct Pipelines {
  gpu::Pipeline *whole, *cut;
};

/// Each context is the form's own, its first node the view's.
///
/// Whether the frame is one the member takes: nothing translucent and no glyph. Recorded in `misfit` where it is not.
bool fits(const graph::FitContext&);
/// The work counts of `pass`, on a frame that fits.
std::vector<graph::Count> counts(const void* frame, std::uint32_t width, std::uint32_t height);
/// The bytes of the slots, or why this frame's view cannot be drawn. No counts.
graph::Sizes sizes(const graph::SizeContext&);
void upload(const graph::CpuContext&);
void record(graph::RecordContext&, const Pipelines&);

/// The same for a node that draws several views of a frame, each with slots like these, in passes whose first uses are
/// pass()'s: the bytes of one view's two streams, and its drawing. `step` is the view's. The depth is kept for a later pass.
struct Target {
  std::uint32_t width, height;  // of the textures; what is past the view's own corner in them is not drawn
  std::uint32_t margin;         // px that the view has on each side beyond the frame, whose place in it stays as it is
};
/// Of a node of this size that shows the frame's view: the frame itself, or one like surfaces.h's kWideSurfaces.
Target target_of(const FrameData&, std::uint32_t width, std::uint32_t height);
void upload(const void* frame, std::uint32_t step, const Target&, std::span<std::byte> uniforms, std::span<std::byte> records);
/// Its light at `light`, where a view is lit as at another step than its own.
void light_at(const void* frame, std::uint32_t light, std::span<std::byte> uniforms);
/// `more` draws after the meshes, in the same pass, with the addresses of the step and of its records.
using More = std::function<void(gpu::PassEncoder&, std::uint64_t step, std::uint64_t records)>;
void record(graph::RecordContext&, const Pipelines& pipelines, std::uint32_t step, const Target&, const More& more = {});
/// The same once more in some of its tiles, over what is there: what a pixel shows without its nearest draw. Its pass's
/// uses are the first one's, the colour ReadWrite, and these two. `nearest`: the texture of the draws' codes; `tiles`: a
/// draw's four words, four others, and the tiles of 16 px, by their place in the view's rows.
struct Under {
  gpu::Pipeline* open;
  std::uint32_t nearest, tiles;
};
gpu::RenderPipelineDesc open_pipeline(std::string label), under_pipeline(std::string label);
void record_under(graph::RecordContext&, const Pipelines& pipelines, std::uint32_t step, const Target&, const Under&, const More& more = {});

}  // namespace palladion::render::view3d::raster_step
