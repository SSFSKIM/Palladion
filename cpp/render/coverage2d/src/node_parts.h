// What the node's two members share.
#pragma once
#include <optional>
#include <stdexcept>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/counters.h"

namespace palladion::render::coverage2d::parts {

inline ir::Hash step_of(std::span<const graph::Node* const> nodes) { return nodes.front()->params[0].hash; }

inline const FrameData& frame_data(const regions::FrameContext& ctx) {
  if (!ctx.producers.coverage)
    throw std::invalid_argument("the frame context holds no coverage data (coverage2d::FrameData::make)");
  return *ctx.producers.coverage;
}

// The four 3D positions among a pixel's samples, a byte each.
uint32_t point_samples();
// coverage2d_compose_paint, whose kernels composite records with gradients, blends and levels.
std::shared_ptr<const gpu::ShaderModule> paint_kernels(const Options&);

inline void count_stream(uint64_t bytes) {
  if (auto* counts = regions::CounterScope::current()) counts->overlay_stream_bytes += bytes;
}

// The group's forms and the overlay's layout, the same for every member.
inline graph::Implementation member(const char* id) {
  graph::Implementation i;
  i.kind = kKind;
  i.id = id;
  i.group = kGroup;
  i.forms = {regions::kOverlayTiled, graph::kIds, {{kLayerForm}}};
  i.exec.outputs = [](const graph::SizeContext& c) {
    return std::vector<std::vector<uint64_t>>{
        {regions::overlay_pixel_bytes(c.width, c.height), regions::overlay_tile_bytes(c.width, c.height)}, {}};
  };
  return i;
}

// A step that reads kept layers has a slot of its own more, the last, and a pass before the others that writes into it
// where they are; the pass that composites reads that and them.
constexpr char kProductsPass[] = "coverage2d.products";
uint32_t layers_of(const graph::NodeShape&);
void plan_products(graph::Fragment&, uint32_t layers);
void read_products(graph::PassTemplate&, uint32_t slot, uint32_t layers);
uint64_t products_bytes(size_t layers);
gpu::ComputePipelineDesc products_pipeline();  // the implementation's last
void record_products(graph::RecordContext&);
// Which graph use of a pass is a slot of the fragment's own; none: it uses no such slot.
std::optional<uint32_t> own_use(const graph::RecordContext&, uint32_t slot);

// `folds`: the one for steps with groups or paints, else for steps of solid draws.
graph::Implementation front_member(const Options&, bool folds);
// What their passes work on.
std::vector<graph::Count> front_counts(const bin::Upload&);
// The same of engine.layer2d.
graph::Implementation layer_member(const Options&, bool folds);

}  // namespace palladion::render::coverage2d::parts
