// Coarser versions of a mesh as lists over its own vertices: what copies of it that are small on the picture are drawn and met by rays
// with (view3d's engine.copy_rungs).
#pragma once
#include <array>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace palladion::render::shapes {

inline constexpr std::uint32_t kRungs = 3;

struct MeshView {
  std::span<const double> positions;       // 3 a vertex
  std::span<const double> normals;         // 3 a vertex; empty: faces are flat, and the lists name corners of `indices`, not vertices
  std::span<const double> uvs, uvs2;       // 2 a vertex, or empty
  std::span<const double> values;          // 1 a vertex, or empty
  std::span<const float> colors;           // color_width (3 or 4) a vertex, or empty
  std::uint32_t color_width = 0;
  std::span<const std::uint32_t> indices;  // 3 a triangle
};
/// Corners first .. first + count of Coarser::indices, and how far off, in the mesh's units, what any point of the surface shows may
/// be. One that is no use has none, and lies infinitely far off, as all after it.
struct Rung {
  std::uint32_t first = 0, count = 0;
  float far = std::numeric_limits<float>::infinity();
};
struct Coarser {
  std::vector<std::uint32_t> indices;
  std::array<Rung, kRungs> rungs;  // each about a quarter of the one before it
};
Coarser coarser_of(const MeshView&);

}  // namespace palladion::render::shapes
