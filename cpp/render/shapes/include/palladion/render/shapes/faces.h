// What holds at every moment of a mesh whose points are data over time (resources.fbs ShapeMesh), as it lies on the device:
// one range, which the posing reads (shapes.slang), the raster and rays take the triangles from, and the images on it their u
// and v. A shader reading posed points may also ask for a separate inverse numbering range.
#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "palladion/ir/hash.h"
#include "palladion/render/loop/residency.h"
#include "palladion/render/regions/context.h"
#include "palladion/scene/description.h"

namespace palladion::render::shapes {

inline constexpr char kFacesLayout[] = "shapes.faces";
inline constexpr char kPointOrderLayout[] = "shapes.point_order";

/// Where each part lies, in words from the range's start, which the indices are at; 0: it has none.
struct Faces {
  std::uint32_t index_count = 0, points = 0, vertices = 0;
  std::uint32_t of_point = 0;       // per vertex its point
  std::uint32_t share = 0;          // per vertex which normal it has
  std::uint32_t starts = 0, corners = 0;  // per normal where its corners begin, with the end; and those, corner / 3 being the triangle
  std::uint32_t uv = 0, color = 0;  // two floats a vertex; four: linear r, g, b and opacity
  std::uint32_t words = 0;
};
Faces faces_of(const loop::ResidentLayout&);

/// What is wrong with the bytes as a ShapeMesh, or empty.
std::string faces_problem(std::span<const std::uint8_t> bytes);

/// The ShapeMeshes of a scene's shapes, each once, ascending.
std::vector<ir::Hash> faces_named(const scene::Scene3&);
loop::ResidentRequest faces_request(std::vector<ir::Hash> meshes, const regions::ResourceFn& resources);

/// For meshes with nonempty eval::point_order only, in caller order. Each range holds one uint32 posed vertex
/// index per author point, starting at number zero. Use ResidentSet::place for each input, including repeats.
loop::ResidentRequest point_order_request(std::vector<ir::Hash> meshes, const regions::ResourceFn& resources);

}  // namespace palladion::render::shapes
