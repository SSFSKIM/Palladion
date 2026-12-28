// What holds at every moment of a mesh whose points are data over time (resources.fbs ShapeMesh), as it lies on the device:
// one range, which the posing reads (shapes.slang), the raster and rays take the triangles from, and the images on it their u
// and v. Its request alone, for who asks for it with what else a frame reads.
#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/ir/blobs.h"
#include "palladion/ir/hash.h"
#include "palladion/render/loop/residency.h"
#include "palladion/render/regions/context.h"
#include "palladion/scene/description.h"

namespace palladion::render::shapes {

inline constexpr char kFacesLayout[] = "shapes.faces";

/// Where each part lies, in words from the range's start, which the indices are at; 0: it has none.
struct Faces {
  std::uint32_t index_count = 0, points = 0, vertices = 0;
  std::uint32_t of_point = 0;       // per vertex its point
  std::uint32_t share = 0;          // per vertex which normal it has
  std::uint32_t starts = 0, corners = 0;  // per normal where its corners begin, with the end; and those, corner / 3 being the triangle
  std::uint32_t uv = 0, color = 0;  // two floats a vertex; four: linear r, g, b and opacity
  std::uint32_t own = 0;            // three: where the pattern on it lies
  std::uint32_t words = 0;
};
Faces faces_of(const loop::ResidentLayout&);

/// What is wrong with the bytes as a ShapeMesh, or empty.
std::string faces_problem(std::span<const std::uint8_t> bytes);

/// The ShapeMeshes of a scene's shapes, each once, ascending: of all, or of those whose samples have faces of their own, which lie among
/// the blobs, or of the others.
enum class Named : std::uint8_t { All, Own, Lasting };
std::vector<ir::Hash> faces_named(const scene::Scene3&, Named which = Named::All);
loop::ResidentRequest faces_request(std::vector<ir::Hash> meshes, const regions::ResourceFn& resources, std::shared_ptr<const ir::Blobs> blobs);

}  // namespace palladion::render::shapes
