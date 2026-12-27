// The lens of a frame's camera as a step of the shutter has it (snapshot.fbs CameraStep; scene/description.h): from the
// Camera node's properties, for the snapshot's Realizer and for C12 N1's writer alike.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>

#include "scene_impl.h"

namespace palladion::eval {

struct Lens {
  std::array<float, 2> shift{};
  float aperture = 0, focus = 0;
};
/// `height`: the frame's. A number that isn't finite is handed on, for the frame's check to name.
inline Lens lens_of(schema::Projection projection, const EvaluatedNode& camera, double height) {
  using P = schema::PropertyId;
  Lens out;
  for (std::size_t k = 0; k < 2; ++k) out.shift[k] = float(camera[P::LensShift][k] / height) + 0.f;  // no negative zero
  const double open = camera[P::Aperture][0], focus = camera[P::FocusDistance][0], near = camera[P::NearClip][0];
  if (projection != schema::Projection::Perspective || open <= 0) return out;
  out.aperture = float(open);
  if (out.aperture != 0) out.focus = float(std::isfinite(focus) ? std::max(focus, near) : focus);
  return out;
}

/// How high the picture is where the camera sees nearest: what is nearer than that is in none.
inline double nearest_height(schema::Projection projection, double fov, double near, double height) {
  return projection == schema::Projection::Perspective ? 2 * near * std::tan(fov / 2) : height;
}
inline double nearest_height(schema::Projection projection, const EvaluatedNode& camera) {
  using P = schema::PropertyId;
  return nearest_height(projection, camera[P::VerticalFov][0], camera[P::NearClip][0], camera[P::OrthoHeight][0]);
}
/// What a frame's places in 32 bits are counted from: not the camera's own place but the whole number of cells next to it, a
/// cell being a power of two, up to 64 of its nearest pictures (nearest_height). While the camera goes through one cell, what
/// stands has the same numbers in every frame, and so has what is made of them, the structure that rays go through first of
/// all. A place is off by at most 1 / 250 of a pixel of 1080 rows there, and by less the farther it is. The camera's own place
/// where its picture has no size.
inline std::array<double, 3> counted_from(const Mat4& camera, double nearest) {
  std::array<double, 3> out{camera[12], camera[13], camera[14]};
  if (!(nearest > 0) || !std::isfinite(64 * nearest)) return out;
  int over = 0;
  std::frexp(64 * nearest, &over);
  const double cell = std::ldexp(1.0, over - 1);
  for (double& x : out) x = cell * std::nearbyint(x / cell);
  return out;
}

}  // namespace palladion::eval
