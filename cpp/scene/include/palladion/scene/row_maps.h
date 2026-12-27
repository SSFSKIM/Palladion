#pragma once
#include <array>

#include "palladion/scene/description.h"

namespace palladion::scene {

/// Surface coordinates to the maker's frame. Rows, unlike the engine's column-major world transforms.
struct RowMap {
  std::array<float, 12> to_row{};        // point (x, y, z, 1)
  std::array<float, 9> normal_to_row{};  // inverse transpose; normalize after applying
  bool operator==(const RowMap&) const = default;
};

/// Rows take a point in the maker's frame to (X, Y, depth in metres, w). X/w and Y/w are right and up
/// from the picture's middle in half-heights. w is depth in perspective and 1 in orthographic.
struct RowEye {
  std::array<float, 16> projection{};
  std::array<float, 4> from{};  // eye position (w=1), or unit direction into the scene (w=0), in that frame
  bool operator==(const RowEye&) const = default;
};

/// World transforms are absolute; only the final (possibly cropped) camera counts from the scene's origin.
/// Both functions throw std::invalid_argument for unusable transforms or projection.
RowMap row_map(const std::array<double, 16>& frame, const std::array<double, 16>& surface);
RowEye row_eye(const std::array<double, 16>& frame, const Vec3d& origin, const CameraStep& camera);

}  // namespace palladion::scene
