// What the node's two members share.
#pragma once
#include <stdexcept>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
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

inline void count_stream(uint64_t bytes) {
  if (auto* counts = regions::CounterScope::current()) counts->overlay_stream_bytes += bytes;
}

// The group's forms and the overlay's layout, the same for every member.
inline graph::Implementation member(const char* id) {
  graph::Implementation i;
  i.kind = kKind;
  i.id = id;
  i.group = kGroup;
  i.forms = {regions::kOverlayTiled, graph::kIds, {}};
  i.exec.outputs = [](const graph::SizeContext& c) {
    return std::vector<std::vector<uint64_t>>{
        {regions::overlay_pixel_bytes(c.width, c.height), regions::overlay_tile_bytes(c.width, c.height)}, {}};
  };
  return i;
}

graph::Implementation front_member(const Options&);

}  // namespace palladion::render::coverage2d::parts
