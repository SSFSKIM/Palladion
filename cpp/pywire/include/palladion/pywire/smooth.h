// The normals the SDK computes for a mesh that is to be shaded smooth (python/palladion/core/meshes.py, `smoothed`,
// which says what they are and does the same in NumPy where this isn't built). No Python here: the binding is module.cpp.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace palladion::pywire {

struct Smooth {
  std::vector<double> positions, normals;           // three numbers a vertex
  std::vector<std::uint32_t> triangles, source;     // three vertices a triangle; the given vertex each one came from
};

/// `positions` and `triangles` are rows of three, `triangles` naming vertices; an edge is smooth where its triangles
/// turn by at most `angle`. Nothing if no triangle has an area. Vertices, triangles and groups are meshes.py's own;
/// a normal may differ from it in its last bits, as NumPy's differ from one processor to the next.
std::optional<Smooth> smooth_normals(std::span<const double> positions, std::span<const std::uint32_t> triangles, double angle);

}  // namespace palladion::pywire
