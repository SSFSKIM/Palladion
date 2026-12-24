// What the nodes' members share.
#pragma once
#include "palladion/graph/graph.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/world2d/world.h"

namespace palladion::render::world2d::parts {

const FrameWorld& world_of(const void* frame);
/// The addresses of the pass's uses from `first` on, in its table (graph::PassTemplate::table); where that is.
std::uint64_t write_products(const graph::RecordContext&, const gpu::PassEncoder&, std::size_t first);

}  // namespace palladion::render::world2d::parts
