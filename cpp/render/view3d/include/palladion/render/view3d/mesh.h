#pragma once
#include <cstdint>
#include <memory>

#include "palladion/render/loop/residency.h"
#include "palladion/render/regions/regions.h"
#include "palladion/render/view3d/resources.h"

namespace palladion::render::view3d {

// One entry per packed mesh. The two addresses come only from a pin during recording.
struct ResidentMesh {
  std::shared_ptr<const loop::ResidentEntry> entry;
  std::uint64_t index_offset;
  std::uint32_t index_count;
  regions::Box bounds;
  std::uint32_t layers;  // mesh-local estimate for dispatch sizing only
};

// Synchronous owner-side request. Resource bytes are borrowed only on a miss.
// An invalid resource or a refused entry fails by name; no client-side retry.
ResidentMesh acquire_mesh(loop::ResidentStore&, const ir::Hash&, const ResourceFn&);

}  // namespace palladion::render::view3d
