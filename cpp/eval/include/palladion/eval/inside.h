#pragma once
// Whether the camera is in a surface that shuts a space in (package.fbs Surface.closed), which is then drawn from both
// sides. The snapshot, the frame description and the exact renderer all ask here, so that their answers are the same.
#include <array>

#include "palladion/eval/scene.h"

namespace palladion::eval {

/// What a picture is taken from at an instant: the box along the scene's axes round the camera's place and the part of its
/// near plane that it sees. A camera just outside a wall that its near plane cuts through looks in too.
Bounds eye_box(const EvaluatedNode& camera, const Mat4& world, schema::Projection projection, const std::array<double, 2>& frame_size);

/// Whether two boxes along the same axes have a point in common. False with an empty one, and with one that is not a number.
inline bool meet(const Bounds& a, const Bounds& b) {
  return (a.min[0] <= b.max[0]) & (b.min[0] <= a.max[0]) & (a.min[1] <= b.max[1]) & (b.min[1] <= a.max[1]) & (a.min[2] <= b.max[2]) &
         (b.min[2] <= a.max[2]);
}

/// Whether some of `eye`, a box in the scene, is in the box `local` of the space that `world` takes to the scene's. Then
/// world_bounds(local, world) and `eye` meet. False for a `world` without an inverse: what is flat holds nothing.
bool holds_eye(const Bounds& local, const Mat4& world, const Bounds& eye);

}  // namespace palladion::eval
