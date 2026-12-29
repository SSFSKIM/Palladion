// raster_step.h's raster of triangle numbers in the place of colours, for a node or a form whose own kernel shades them
// (shaders/view3d/shade.slang): the same draws, depths and records. A pass before all others writes down the addresses
// that such a kernel reads, which are known only while the frame is recorded.
#pragma once
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/view3d/raster_step.h"

namespace palladion::render::view3d {
/// Of left_over.slang's list, for a view of this size: the words before its pixels, which a pass sets to 0, and all of it.
inline constexpr std::uint32_t kLeftHead = 4 * sizeof(std::uint32_t);
constexpr std::uint64_t left_bytes(std::uint32_t width, std::uint32_t height) { return kLeftHead + std::uint64_t(width) * height * sizeof(std::uint32_t); }
}  // namespace palladion::render::view3d

namespace palladion::render::view3d::id_step {

/// Whether the ordinary opaque raster holds triangle numbers and kernels shade from them. On Apple only the lit
/// view and the one reading card pictures do; the other views keep colours.
constexpr bool shades(gpu::DeviceClass c) { return c == gpu::DeviceClass::VulkanCore; }

/// raster_step's slots, with the numbers (R32Uint at 4x, 0 where nothing is drawn) where the colour was, and the
/// addresses, abi::Shaded, after them.
std::vector<graph::SlotTemplate> slots();
inline constexpr std::uint32_t kIds = raster_step::kColor, kAddresses = raster_step::kSlots, kSlots = kAddresses + 1;

/// The pass that writes the addresses, into the own slot of that name, for a step in `step` and its records in `records`,
/// from its row of the table `meshes`, which has as many bytes.
struct Own {
  std::uint32_t step = 0, records = 1, addresses = kAddresses, meshes = raster_step::kMeshes;
  std::optional<std::uint32_t> pictures = {};  // of cards, a list of the view's own at this port (view.cpp), whose addresses and draws' arguments follow
};
graph::PassTemplate addresses_pass(const graph::NodeShape& view, const Own& = {});
/// Of what is made for the frame, a formula's surfaces and meshes whose points are data over time, the addresses are those at the view's step. A kernel
/// that needs them at other moments too has them as more meshes after the table: the first of these moments' from number `first` on, `each` of them.
struct Later {
  std::uint32_t still = 0, first = 0, each = 0;  // `still`: how many meshes the frame isn't made for, which come before those in the table
};
Later later(const FrameData&);
std::uint64_t later_bytes(const FrameData&, std::size_t moments);  // that the addresses' slot and the table need beside `sizes`
gpu::ComputePipelineDesc addresses_pipeline();
/// `lit`: lit_step's head comes first, for a pass that has its uses and a step's lamps after its records. `moments`: the steps of those above.
void record_addresses(graph::RecordContext&, gpu::Pipeline*, bool lit = false, bool pictures = false, std::span<const std::uint32_t> moments = {});

/// Behind a step's abi::Shaded, in bytes of the same table: where its bodies' products stand (air.slang's BodyAt), in a frame with some in its air; and in words,
/// as put_air wants it.
std::uint64_t bodies_at(const FrameData&);
std::uint32_t bodies_word(const FrameData&);

/// The pass that draws, and its pipeline.
graph::PassTemplate pass(gpu::DeviceClass, const graph::NodeShape& view);
gpu::RenderPipelineDesc pipeline(std::string label);
/// What a pass that shades reads beside the numbers; its kernel gets the address of the first use, kAddresses' slot.
std::vector<graph::UseTemplate> uses(const graph::NodeShape& view);

/// As raster_step's, whose `fits` and `counts` hold here too. The context's first node is the view's.
graph::Sizes sizes(const graph::SizeContext&);
void upload(const graph::CpuContext&);
/// `front`: the nearest of a view's class of transparent surfaces are drawn over the opaque draws (FrameData::front). `keep_depth`: for a later pass, the slot's usage permitting. `open`:
/// open_pipeline's, where the view is drawn in some tiles alone; the pass's last use is then surfaces.h's OpenTiles (at the
/// indirect and the vertex stage), and elsewhere the depth is the nearest there is.
void record(graph::RecordContext&, const raster_step::Pipelines&, std::optional<std::uint32_t> front = {}, bool keep_depth = false, gpu::Pipeline* open = nullptr);
/// The same of what a pixel shows without its nearest draw, in some tiles alone: `pipelines` and `open` are these two, and
/// after the pass's own uses come OpenTiles, as above, and OpenNear.
gpu::RenderPipelineDesc under_pipeline(std::string label), open_pipeline(std::string label);
void record_under(graph::RecordContext&, const raster_step::Pipelines& pipelines, gpu::Pipeline* open);
/// The front things of a class alone, as `record` has them, before the opaque things of a view whose depth the pass's last
/// use is; `pipelines` are this one's.
gpu::RenderPipelineDesc over_pipeline(std::string label);
void record_over(graph::RecordContext&, const raster_step::Pipelines& pipelines, std::uint32_t front);

}  // namespace palladion::render::view3d::id_step
