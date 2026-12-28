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
/// How long in the world what is one long to the camera is at least, along each axis it sees by: 1 for a camera that is only
/// turned (to the last bit, hence a float), 0 for one of no size.
inline double least_scale(const Mat4& camera) {
  const auto column = [&](int k) { return std::array<double, 3>{camera[4 * k], camera[4 * k + 1], camera[4 * k + 2]}; };
  const std::array<std::array<double, 3>, 3> c{column(0), column(1), column(2)};
  double most = 0, det = 0;  // of the rows of the inverse, times the determinant
  for (int k = 0; k < 3; ++k) {
    const auto &a = c[(k + 1) % 3], &b = c[(k + 2) % 3];
    const std::array<double, 3> row{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    most = std::max(most, std::hypot(row[0], row[1], row[2]));
    if (k == 0) det = std::fabs(row[0] * c[0][0] + row[1] * c[0][1] + row[2] * c[0][2]);
  }
  return most > 0 ? double(float(det / most)) : 0;
}
/// What a frame's places in 32 bits are counted from: not the camera's own place but the whole number of cells next to it, a
/// cell being a power of two, up to 64 of its nearest pictures (nearest_height) as large as they are in the world. While the
/// camera goes through one cell, what stands has the same numbers in every frame, and so has what is made of them, the
/// structure that rays go through first of all. A place is off by at most 1 / 250 of a pixel of 1080 rows there, and by less
/// the farther it is. The camera's own place where its picture has no size.
inline std::array<double, 3> counted_from(const Mat4& camera, double nearest) {
  std::array<double, 3> out{camera[12], camera[13], camera[14]};
  const double most = 64 * nearest * least_scale(camera);
  if (!(most > 0) || !std::isfinite(most)) return out;
  int over = 0;
  std::frexp(most, &over);
  const double cell = std::ldexp(1.0, over - 1);
  for (double& x : out) x = cell * std::nearbyint(x / cell) + 0.0;  // no negative zero
  return out;
}
/// The same of a scene's camera. `several`: other cameras see the same things in the same frame (SceneEvaluator::Impl::
/// seen_by_several). Then the cells of a Perspective camera are 16 times as large, so that all the cameras in a room count from
/// one place, and one structure for rays serves them all. What stands right before the lens is off by at most 1 / 16 of a pixel,
/// and what is ten times as far by 1 / 160. An Orthographic one keeps its cells: all of its picture is as near as the nearest.
inline std::array<double, 3> counted_from(const Mat4& camera, schema::Projection projection, double nearest, bool several) {
  return counted_from(camera, several && projection == schema::Projection::Perspective ? 16 * nearest : nearest);
}

}  // namespace palladion::eval
