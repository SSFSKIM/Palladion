// What the SDK does with the normals an author gives a mesh (python/palladion/core/meshes.py, author_normals), in one
// pass over the vertices and one over the triangles. No Python here: the binding is module.cpp.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

namespace palladion::pywire {

struct NormalsFound {
  static constexpr std::size_t kNone = std::size_t(-1);
  std::size_t zero = kNone;     // the first vertex without a normal that a triangle with an area names
  double agree = 0, whole = 0;  // the sum over the triangles of how far each agrees with its vertices' normals, and of its size
};

/// Brings each row of `normals` to length 1, a zero row staying zero, with meshes.py's own operations in its order: the
/// same bits. Every row is three numbers; `triangles` names vertices, each below the number of rows.
NormalsFound unit_normals(std::span<double> normals, std::span<const double> positions, std::span<const std::uint32_t> triangles);

}  // namespace palladion::pywire
