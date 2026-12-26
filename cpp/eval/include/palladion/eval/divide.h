// Catmull and Clark's division of a mesh's faces, to the surface that it goes to, as shares of the points it begins with: what moves is only
// ever those. The plain form is python/palladion/figures/divide.py.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace palladion::eval {

/// New points, each some of the old ones by their shares.
struct Shares {
  std::vector<std::uint32_t> begins{0}, of;
  std::vector<float> share;
  std::size_t size() const { return begins.size() - 1; }
};

/// A mesh's faces, and what of them lies on them.
struct Faces {
  std::uint32_t points = 0;
  std::span<const std::uint32_t> sizes, corners;
  std::span<const std::uint32_t> edges;  // the sharp ones, two points each
  std::span<const float> sharp;          // for how many divisions; over 6 for good
  std::span<const float> uvs;            // two for each corner, or empty
};
struct Divided {
  Shares points;                       // on the surface, the points after so many divisions
  std::vector<std::uint32_t> corners;  // four a face; what a face came to follow one another, in the faces' order
  std::vector<float> uvs;              // two for each of `corners`, or empty
};
/// Faces that are divided once at least. A face with k corners comes to k * 4^(levels - 1).
Divided divide(const Faces&, std::uint32_t levels);

}  // namespace palladion::eval
