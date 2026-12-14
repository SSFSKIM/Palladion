#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>

#include "palladion/gpu/gpu.h"
#include "palladion/render/regions/regions.h"
#include "palladion/render/view3d/resources.h"

namespace palladion::render::view3d {

// Immutable after upload. Pin once per draw; form both shader pointers only inside the recording.
struct ResidentMesh {
  std::shared_ptr<gpu::ResidentRange> data;  // float3 position, float3 normal (stride 24), then uint32 triangles
  std::uint64_t index_offset;                // bytes from the start of data
  std::uint32_t index_count;
  regions::Box bounds;  // local float positions as packed, including any unused smooth vertices
};

// One per device, shared by workers. The device outlives the cache and every returned mesh.
class MeshCache {
 public:
  explicit MeshCache(gpu::Device& device) : device_(device) {}

  // On a miss, verify the MeshData supplied for this package hash and upload it once. Throws
  // std::runtime_error naming the mesh and the reason on invalid data or allocation refusal.
  // A staged copy rides the next submit; if none follows, the owner calls Device::flushUploads().
  std::shared_ptr<const ResidentMesh> get(const ir::Hash& hash, const ResourceFn& resources);

  // On invalidation (including a failed upload submission), drop cache ownership only. A prepared
  // frame's references still own its ranges, and a recording's pins still protect their memory.
  void clear();

  // On resident budget pressure, before the owner waits for room. Drops only
  // completed lookups with no frame owner. Live GPU pins still delay reclamation.
  void trim_unused();

 private:
  struct Entry;
  gpu::Device& device_;
  std::mutex mutex_;
  std::map<ir::Hash, std::shared_ptr<Entry>> meshes_;
};

}  // namespace palladion::render::view3d
