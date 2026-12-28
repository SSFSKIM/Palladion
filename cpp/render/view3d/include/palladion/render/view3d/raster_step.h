// The opaque raster of one step of a view, for a fused form whose first link is engine.view3d's opaque member and whose
// own kernel reads the four samples of a pixel: the member's raster pass, over the same records and meshes and through
// the same shaders, without the draw numbers and the depth that only the member's resolve reads. Clearing the colour to
// the step's background says what the draw numbers did, where nothing is drawn.
#pragma once
#include <string>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d::raster_step {

/// The form's own first slots, and the index of the raster among them: RGBA16Float at 4x, RGB the colour as halves,
/// alpha 1 where it is radiance and 0 where it is display-linear, the background included. `kMeshes` is its table
/// (graph::PassTemplate::table): where the frame's meshes are.
std::vector<graph::SlotTemplate> slots();
inline constexpr std::uint32_t kColor = 2, kDepth = 3, kMeshes = 4, kSlots = 5;
/// The pass that draws it, for the first link's shape, and its pipeline.
graph::PassTemplate pass(gpu::DeviceClass, const graph::NodeShape& view);
gpu::RenderPipelineDesc pipeline(std::string label);
/// The one beside a pipeline of an opaque raster, for the draws with holes (PreparedView::cut).
gpu::RenderPipelineDesc cut(gpu::RenderPipelineDesc);
/// Of pipeline()'s: the same for draws whose faces the pass leaves out (Pipelines::facing).
gpu::RenderPipelineDesc facing(gpu::RenderPipelineDesc);
/// Of see-through surfaces over an opaque raster whose depth is attached and kept: what lies clearly behind it is not shaded.
gpu::RenderPipelineDesc over_opaque(gpu::RenderPipelineDesc);
/// That depth as the attachment of a build of see-through surfaces, on Vulkan: of each such pass, glass_step's too, the same use,
/// which its shader reads as well.
inline constexpr gpu::Attachment kOverOpaque{.use = 5, .load = true, .store = false};
/// For the draws without images, those with holes and the others with images (images_step.h, of_draws).
struct Faces {
  gpu::Pipeline *whole = nullptr, *cut = nullptr, *images = nullptr;
  // Of draws whose faces the pass leaves out (PassEncoder::cull), so that no fragment asks which it is of: a GPU that finds
  // the nearest surface before it shades can do so only where no fragment is discarded. Null: the fragments ask.
  gpu::Pipeline *facing = nullptr, *facing_images = nullptr;
};
/// And touching() of them, or none: where several things are drawn, all is drawn once more with them.
struct Pipelines : Faces {
  Faces again{};
};
/// The same over what it has drawn itself: of surfaces that touch (tier1_depth.slang), the last that is drawn stays. The
/// depth is that of the nearest still, so that what touches is told from there and no row of things that each touch the next
/// comes to more. The GPU does it, and no search for faces in one plane before the frame, since a formula, a skin, a flow and
/// copies put their surfaces there on the GPU, and the raster itself rounds. Copies are drawn after what stands once, whichever
/// of them was added first.
gpu::RenderPipelineDesc touching(gpu::RenderPipelineDesc);

/// Each context is the form's own, its first node the view's.
///
/// Whether the frame is one the member takes: nothing translucent and no glyph. Recorded in `misfit` where it is not.
bool fits(const graph::FitContext&);
/// The work counts of `pass`, on a frame that fits.
std::vector<graph::Count> counts(const void* frame, std::uint32_t width, std::uint32_t height);
/// The bytes of the slots, or why this frame's view cannot be drawn. No counts. `shades`: whether the raster's own fragments
/// light the surfaces (pipeline()'s, and not id_step.h's), which then are given lamps that addLight does not know.
graph::Sizes sizes(const graph::SizeContext&, bool shades);
void upload(const graph::CpuContext&, bool shades);
void record(graph::RecordContext&, const Pipelines&);

/// The same for a node that draws several views of a frame, each with slots like these, in passes whose first uses are
/// pass()'s: one view's two streams, of sizeof(StepUniforms) and records_bytes, the table, of addresses_bytes, which all
/// may share, and its drawing. `step` is the view's. The depth is kept for a later pass.
struct Target {
  std::uint32_t width, height;  // of the textures; what is past the view's own corner in them is not drawn
  std::uint32_t margin;         // px that the view has on each side beyond the frame, whose place in it stays as it is
};
/// Of a node of this size that shows the frame's view: the frame itself, or one like surfaces.h's kWideSurfaces.
Target target_of(const FrameData&, std::uint32_t width, std::uint32_t height);
std::uint64_t records_bytes(const FrameData&), addresses_bytes(const FrameData&, std::uint32_t step = 0);
void upload(const void* frame, std::uint32_t step, const Target&, std::span<std::byte> uniforms, std::span<std::byte> records, std::span<const std::uint64_t> maps);
/// Its light at `light`, where a view is lit as at another step than its own.
void light_at(const void* frame, std::uint32_t light, std::span<std::byte> uniforms);
void record(graph::RecordContext&, const Pipelines&, std::uint32_t step, const Target&);
/// The same once more in some of its tiles, over what is there: what a pixel shows without its nearest draw. Its pass's
/// uses are the first one's, the colour ReadWrite, and these two. With kAll it is that view itself in those tiles, and nothing
/// that can be read in the others, whose depth is the nearest there is; the colour is then a Write. `nearest`: the texture of the draws' codes; `tiles`: a
/// draw's four words, four others, and the tiles of 16 px, by their place in the view's rows.
struct Under {
  gpu::Pipeline* open;
  std::uint32_t nearest, tiles;
};
inline constexpr std::uint32_t kAll = ~0u;  // for `nearest`, with a pipeline of the opaque raster: nothing is left out
gpu::RenderPipelineDesc open_pipeline(std::string label), under_pipeline(std::string label);
void record_under(graph::RecordContext&, const Pipelines&, std::uint32_t step, const Target&, const Under&);

}  // namespace palladion::render::view3d::raster_step
