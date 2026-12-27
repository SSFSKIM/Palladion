#include "palladion/scene/row_maps.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

#include "scene_impl.h"

namespace palladion::scene {
namespace {

void check_affine(const eval::Mat4& m) {
  if (m[3] != 0 || m[7] != 0 || m[11] != 0 || m[15] != 1 ||
      !std::ranges::all_of(m, [](double v) { return std::isfinite(v); }))
    throw std::invalid_argument("row transforms must be finite and affine");
}

eval::Mat4 checked_inverse(const eval::Mat4& m, const char* error) {
  // eval::inverse gives non-finite entries on a singular transform.
  const eval::Mat4 back = eval::inverse(m);
  if (!std::ranges::all_of(back, [](double v) { return std::isfinite(v); })) throw std::invalid_argument(error);
  return back;
}

float narrow(double x) {
  if (!(std::abs(x) <= std::numeric_limits<float>::max())) throw std::invalid_argument("row transform out of float range");
  return float(x) + 0.f;  // one encoding of zero in the work's hash
}

// A finite inverse in double doesn't guarantee independent axes after rounding. Check the
// actual rows, not a minimum scale: a small but distinct axis is fine.
void check_axes(const auto& rows, int stride) {
  const double a = rows[0], b = rows[1], c = rows[2];
  const double d = rows[stride], e = rows[stride + 1], f = rows[stride + 2];
  const double g = rows[2 * stride], h = rows[2 * stride + 1], i = rows[2 * stride + 2];
  if (a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g) == 0)
    throw std::invalid_argument("row transform loses an axis in float");
}

}  // namespace

RowMap row_map(const eval::Mat4& frame, const eval::Mat4& surface) {
  check_affine(frame);
  check_affine(surface);
  // Cancel the common translation before even multiplying by the inverse basis.
  eval::Mat4 basis = frame, relative = surface;
  for (int i = 12; i < 15; ++i) {
    relative[i] -= basis[i];
    basis[i] = 0;
  }
  const auto map = eval::multiply(checked_inverse(basis, "singular row frame"), relative);
  const auto back = checked_inverse(map, "singular row surface");
  RowMap out;
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 4; ++c) out.to_row[4 * r + c] = narrow(map[4 * c + r]);
    for (int c = 0; c < 3; ++c) out.normal_to_row[3 * r + c] = narrow(back[4 * r + c]);  // transpose
  }
  check_axes(out.to_row, 4);
  check_axes(out.normal_to_row, 3);
  return out;
}

RowEye row_eye(const eval::Mat4& frame, const Vec3d& origin, const CameraStep& camera) {
  const bool perspective = camera.projection == schema::Projection::Perspective;
  if (perspective ? !(camera.vertical_fov > 0 && camera.vertical_fov < std::numbers::pi)
                  : camera.projection != schema::Projection::Orthographic || !(camera.ortho_height > 0 && std::isfinite(camera.ortho_height)))
    throw std::invalid_argument("invalid row eye projection");

  eval::Mat4 view, relative = frame;
  std::ranges::copy(camera.view_from_world, view.begin());
  for (int i = 0; i < 3; ++i) relative[12 + i] -= origin[i];
  check_affine(view);
  check_affine(relative);
  const auto world = checked_inverse(view, "singular row camera");
  const auto seen = eval::multiply(view, relative);
  const auto back = checked_inverse(seen, "singular row frame");

  // Like view3d Lines, measure depth along camera -Z in scene metres. Unlike pixels, Y runs up.
  const double unit = std::hypot(world[8], world[9], world[10]);
  const double focal = perspective ? unit / std::tan(double(camera.vertical_fov) / 2) : 2. / camera.ortho_height;
  RowEye out;
  for (int c = 0; c < 4; ++c) {
    const double depth = -unit * seen[4 * c + 2];
    const double w = perspective ? depth : double(c == 3);
    for (int r = 0; r < 2; ++r) out.projection[4 * r + c] = narrow(focal * seen[4 * c + r] + 2. * camera.shift[r] * w);
    out.projection[8 + c] = narrow(depth);
    out.projection[12 + c] = narrow(w);
  }

  check_axes(out.projection, 4);
  const double length = std::hypot(back[8], back[9], back[10]);
  for (int r = 0; r < 3; ++r) out.from[r] = narrow(perspective ? back[12 + r] : -back[8 + r] / length);
  out.from[3] = perspective ? 1 : 0;
  return out;
}

}  // namespace palladion::scene
