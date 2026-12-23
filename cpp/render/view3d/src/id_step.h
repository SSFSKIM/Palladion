// raster_step.h's raster of triangle numbers in the place of colours, for a node or a form whose own kernel shades them
// (shaders/view3d/shade.slang): the same draws, depths and records. A pass before all others writes down the addresses
// that such a kernel reads, which are known only while the frame is recorded.
#pragma once
#include <cstdlib>
#include <string>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/view3d/raster_step.h"

namespace palladion::render::view3d::id_step {

/// Whether a class's opaque raster holds triangle numbers and kernels shade from them. On Apple, where that has not been
/// timed, fragments shade.
inline bool shades(gpu::DeviceClass c) {
  static const bool fragments = std::getenv("PQ_FRAGMENTS") != nullptr;
  return c == gpu::DeviceClass::VulkanCore && !fragments;
}

/// raster_step's slots, with the numbers (R32Uint at 4x, 0 where nothing is drawn) where the colour was, and the
/// addresses, abi::Shaded, after them.
std::vector<graph::SlotTemplate> slots();
inline constexpr std::uint32_t kIds = raster_step::kColor, kAddresses = raster_step::kSlots, kSlots = kAddresses + 1;

/// The pass that writes the addresses, into the own slot of that name, for a step in `step` and its records in `records`.
struct Own {
  std::uint32_t step = 0, records = 1, addresses = kAddresses;
};
graph::PassTemplate addresses_pass(const graph::NodeShape& view, const Own& = {});
gpu::ComputePipelineDesc addresses_pipeline();
void record_addresses(graph::RecordContext&, gpu::Pipeline*);

/// The pass that draws, and its pipeline.
graph::PassTemplate pass(gpu::DeviceClass, const graph::NodeShape& view);
gpu::RenderPipelineDesc pipeline(std::string label);
/// What a pass that shades reads beside the numbers; its kernel gets the address of the first use, kAddresses' slot.
std::vector<graph::UseTemplate> uses(const graph::NodeShape& view);

/// As raster_step's, whose `fits` and `counts` hold here too. The context's first node is the view's.
graph::Sizes sizes(const graph::SizeContext&);
void upload(const graph::CpuContext&);
void record(graph::RecordContext&, gpu::Pipeline*);

}  // namespace palladion::render::view3d::id_step
