// Coarser triangle lists over the same vertex buffer. With no normals the buffer is unrolled for flat
// shading: the lists then name corners of the full list, not positions.
#pragma once
#include <array>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace palladion::render::shapes {

inline constexpr std::uint32_t kRungs = 3;

struct MeshView {
  std::span<const double> positions, normals;  // three a vertex; normals optional
  std::span<const double> uvs, uvs2;           // two a vertex, or empty
  std::span<const double> values;              // one a vertex, or empty
  std::span<const float> colors;
  std::uint32_t color_width = 0;              // three or four when present
  std::span<const std::uint32_t> indices;
  std::span<const double> tangents = {};       // four a vertex, the last their side; or empty
};

struct Rung {
  std::uint32_t first = 0, count = 0;  // corners in Coarser::indices; zero count ends the ladder
  float far = std::numeric_limits<float>::infinity();  // error in mesh units, shading included: the largest of many samples, not a proof
};

struct Coarser {
  std::vector<std::uint32_t> indices;
  std::array<Rung, kRungs> rungs;
};

Coarser coarser_of(const MeshView&);

}  // namespace palladion::render::shapes
