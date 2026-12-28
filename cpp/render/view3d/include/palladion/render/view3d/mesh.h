#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/ir/blobs.h"
#include "palladion/render/loop/residency.h"
#include "palladion/render/regions/regions.h"
#include "palladion/render/shapes/coarser.h"
#include "palladion/render/view3d/resources.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

// What the range of a packed mesh holds: its vertices, then its indices from `index_offset` on, and after them those of its coarser
// versions where it was asked for with them, then what images on it lie
// by, its colours and its numbers, for each of its vertices.
struct PackedMesh {
  struct Skin {
    std::uint32_t uv = 0, uv2 = 0;  // two floats a vertex, in words from the range's start; 0 for none
    std::uint32_t tangent = 0;      // four
    std::uint32_t color = 0;        // four: linear r, g, b and opacity
    std::uint32_t value = 0;        // one
    std::uint32_t words = 0;        // of the whole range
  };
  std::uint64_t index_offset;
  std::uint32_t index_count;
  regions::Box bounds;
  Skin skin;
  std::array<shapes::Rung, shapes::kRungs> rungs{};  // corners from the mesh's own first one on; none where it was asked for without
};
PackedMesh packed_mesh(const loop::ResidentLayout&);
/// How far an opaque mesh reaches where it stands, over the frame's space: `reach` is how far its corners are from its own origin
/// along any axis. 0 for any other draw. From kFarReaching on the floats of its corners' places are worth a length that is seen, as
/// of land to the horizon: a ray that leaves it passes over its own triangles (rays/past.slang), known by whose a hit is, so that
/// it is in a structure by itself (rays::Casters, which asks for a little less).
inline constexpr double kFarReaching = 256;
double reaches(const scene::Draw3&, double reach);

// The packed meshes of these resources, each named once. `resources` is kept while anything may load them again, so it
// owns what it reads. A resource that is no mesh is refused by its name: here when it is first named, by
// std::runtime_error.
loop::ResidentRequest mesh_request(std::vector<ir::Hash>, const ResourceFn& resources);
/// The same with their coarser versions (shapes/coarser.h).
loop::ResidentRequest rung_request(std::vector<ir::Hash>, const ResourceFn& resources);
/// The meshes, and after them what else the frame reads (`also`): a frame reads one set.
std::shared_ptr<const loop::ResidentSet> resident_meshes(loop::ResidentStore&, std::vector<ir::Hash>, const ResourceFn& resources,
                                                         std::vector<loop::ResidentRequest> also = {});

/// Which triangle lies on the other side of each side of each triangle, for a pass that wants a triangle's neighbours
/// (edge_step.h): three 32-bit numbers a triangle, by the sides from corner to corner in their order; the triangle's own
/// where the surface ends. By the places of the corners, since those of a hard edge are apart. Kept beside the mesh of the
/// same name, and only for frames that ask.
inline constexpr char kRingLayout[] = "view3d.mesh.ring", kRungRingLayout[] = "view3d.mesh.ring.rungs";  // the second goes on through the lists of rung_request
loop::ResidentRequest mesh_rings(std::vector<ir::Hash> meshes, const ResourceFn& resources, bool rungs = false);
std::vector<std::uint32_t> rings_of(std::span<const double> positions, std::span<const std::uint32_t> indices);
/// And those of the triangles that a posed mesh keeps (schema::ShapeMesh), which says itself which corners share a place. Those of samples with faces of their
/// own lie among the `blobs`.
inline constexpr char kShapeRingLayout[] = "view3d.shape.ring";
loop::ResidentRequest shape_rings(std::vector<ir::Hash> meshes, const ResourceFn& resources, std::shared_ptr<const ir::Blobs> blobs = nullptr);

}  // namespace palladion::render::view3d
