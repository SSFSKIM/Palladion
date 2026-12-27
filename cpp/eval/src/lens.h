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

}  // namespace palladion::eval
