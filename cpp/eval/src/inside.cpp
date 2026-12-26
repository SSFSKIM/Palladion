#include "palladion/eval/inside.h"

#include <cmath>

namespace palladion::eval {

using P = schema::PropertyId;

Bounds eye_box(const EvaluatedNode& camera, const Mat4& world, schema::Projection projection, const std::array<double, 2>& frame_size) {
  const double near = camera[P::NearClip][0];
  const double up = projection == schema::Projection::Perspective ? near * std::tan(camera[P::VerticalFov][0] / 2) : camera[P::OrthoHeight][0] / 2;
  const double right = frame_size[1] > 0 ? up * frame_size[0] / frame_size[1] : up;
  Bounds out;
  for (std::size_t k = 0; k < 3; ++k) {  // it looks along its own -z
    const double middle = world[12 + k] - world[8 + k] * near / 2;
    const double half = std::fabs(world[k] * right) + std::fabs(world[4 + k] * up) + std::fabs(world[8 + k] * near / 2);
    out.min[k] = middle - half, out.max[k] = middle + half;
  }
  return out;
}

bool holds_eye(const Bounds& local, const Mat4& world, const Bounds& eye) {
  if (local.empty() || !meet(world_bounds(local, world), eye)) return false;
  const double *x = &world[0], *y = &world[4], *z = &world[8];
  const auto cross = [](const double* a, const double* b) {
    return std::array<double, 3>{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
  };
  const std::array<std::array<double, 3>, 3> rows{cross(y, z), cross(z, x), cross(x, y)};  // the inverse's, times the determinant
  const double by = 1 / (x[0] * rows[0][0] + x[1] * rows[0][1] + x[2] * rows[0][2]);
  if (!std::isfinite(by)) return false;
  Bounds in;
  for (std::size_t k = 0; k < 3; ++k) {
    double middle = 0, half = 0;
    for (std::size_t j = 0; j < 3; ++j) {
      middle += rows[k][j] * ((eye.min[j] + eye.max[j]) / 2 - world[12 + j]);
      half += std::fabs(rows[k][j]) * ((eye.max[j] - eye.min[j]) / 2);
    }
    in.min[k] = middle * by - half * std::fabs(by), in.max[k] = middle * by + half * std::fabs(by);
  }
  return meet(local, in);
}

}  // namespace palladion::eval
