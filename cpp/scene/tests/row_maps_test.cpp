#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

#include "palladion/scene/row_maps.h"

namespace palladion::scene {
namespace {

using World = std::array<double, 16>;
constexpr World kFrame{2, 0, 0, 0, 1, 1, 0, 0, 0, 0, .5, 0, 5, -1, 2, 1};
constexpr World kSurface{-2, 0, 0, 0, 6, 2, 0, 0, 0, 0, .25, 0, 4.75, -1.5, 3, 1};
constexpr Vec3d kFar{0x1p39, -0x1p41, 0x1p37};

World moved(World m, const Vec3d& by) {
  for (int i = 0; i < 3; ++i) m[12 + i] += by[i];
  return m;
}

// Eye (3,-7,1) from the scene origin, looking along +Y, up +Z. One camera unit is two metres.
CameraStep camera() {
  CameraStep c;
  c.view_from_world = {.5, 0, 0, 0, 0, 0, -.5, 0, 0, .5, 0, 0, -1.5, -.5, -3.5, 1};
  c.vertical_fov = std::numbers::pi_v<float> / 2;
  c.shift = {.125, .0625};
  return c;
}

Vec4 projected(const RowEye& eye, float x, float y, float z) {
  Vec4 p;
  for (int i = 0; i < 4; ++i) {
    const auto* r = eye.projection.data() + 4 * i;
    p[i] = r[0] * x + r[1] * y + r[2] * z + r[3];
  }
  p[0] /= p[3], p[1] /= p[3];
  return p;
}

TEST(RowMaps, ReflectedShearedSurfaceInANonRigidFrame) {
  const RowMap m = row_map(kFrame, kSurface);
  EXPECT_EQ(m.to_row, (std::array<float, 12>{-1, 2, 0, .125, 0, 2, 0, -.5, 0, 0, .5, 2}));
  EXPECT_EQ(m.normal_to_row, (std::array<float, 9>{-1, 0, 0, 1, .5, 0, 0, 0, 2}));
  const RowMap later = row_map(moved(kFrame, {3, 1, 0}), kSurface);
  EXPECT_EQ(later.to_row[3], -.875f);
  EXPECT_EQ(later.to_row[7], -1.5f);
  EXPECT_EQ(later.normal_to_row, m.normal_to_row);
}

TEST(RowMaps, RemoveCommonOffsetsBeforeEvenApplyingTheInverse) {
  World f = kFrame;
  f[0] = 3;  // multiplying two far translations by 1/3 and THEN subtracting loses the small offset
  const RowMap near = row_map(f, kSurface);
  EXPECT_FLOAT_EQ(near.to_row[3], 1.f / 12);
  EXPECT_EQ(row_map(moved(f, kFar), moved(kSurface, kFar)), near);
  EXPECT_EQ(row_eye(moved(f, kFar), kFar, camera()), row_eye(f, {}, camera()));
}

TEST(RowMaps, PerspectiveLooksUpAndRightAndCountsDepthInMetres) {
  const RowEye eye = row_eye(kFrame, {}, camera());
  EXPECT_EQ(eye.from, (Vec4{2, -6, -2, 1}));
  // The point is 6 metres right, .5 up and 8 ahead of the eye.
  const Vec4 p = projected(eye, 1, 2, -1);
  EXPECT_NEAR(p[0], 1, 1e-6);
  EXPECT_NEAR(p[1], .1875, 1e-6);
  EXPECT_EQ(p[2], 8);
  EXPECT_EQ(p[3], 8);
  const RowEye later = row_eye(moved(kFrame, {3, 1, 0}), {}, camera());
  EXPECT_EQ(later.from, (Vec4{1, -7, -2, 1}));
  EXPECT_EQ(projected(later, 0, 1, -1), p);
}

TEST(RowMaps, FinalLensOfAnOffCentreCrop) {
  CameraStep part = camera();
  // Half height, centred 3/8 right and 1/8 down in whole heights (render/source part_of).
  part.vertical_fov = float(2 * std::atan(.5));
  part.shift = {-.5, .375};
  const RowEye eye = row_eye(kFrame, {}, part);
  EXPECT_EQ(eye.from, (Vec4{2, -6, -2, 1}));
  const Vec4 p = projected(eye, 1, 2, -1);
  EXPECT_NEAR(p[0], .5, 1e-6);
  EXPECT_NEAR(p[1], .875, 1e-6);
  const Vec4 q = projected(eye, 1, 0, 0);
  EXPECT_NEAR(q[0], 1. / 3, 1e-6);
  EXPECT_NEAR(q[1], 13. / 12, 1e-6);
  EXPECT_EQ(q[2], 6);
}

TEST(RowMaps, OrthoRaysAreParallelAndUnitInTheMakersFrame) {
  CameraStep c = camera();
  c.projection = schema::Projection::Orthographic;
  c.ortho_height = 4;
  c.shift = {.125, -.25};
  const RowEye eye = row_eye(kFrame, {}, c);
  EXPECT_FLOAT_EQ(eye.from[0], -1.f / std::sqrt(5.f));
  EXPECT_FLOAT_EQ(eye.from[1], 2.f / std::sqrt(5.f));
  EXPECT_EQ(eye.from[2], 0);
  EXPECT_EQ(eye.from[3], 0);
  EXPECT_EQ(projected(eye, 1, 2, -1), (Vec4{1.75, -.375, 8, 1}));
  EXPECT_EQ(projected(eye, 0, 4, -1), (Vec4{1.75, -.375, 10, 1}));
}

TEST(RowMaps, RefuseUnusableCoordinatesRatherThanPublishingBadRows) {
  World bad = kFrame;
  bad[5] = 0;
  EXPECT_THROW(row_map(bad, kSurface), std::invalid_argument);
  EXPECT_THROW(row_map(kFrame, bad), std::invalid_argument);
  EXPECT_THROW(row_eye(bad, {}, camera()), std::invalid_argument);
  bad = kFrame;
  bad[7] = .25;
  EXPECT_THROW(row_map(kFrame, bad), std::invalid_argument);
  bad = kFrame;
  bad[12] = std::numeric_limits<double>::quiet_NaN();
  EXPECT_THROW(row_map(bad, kSurface), std::invalid_argument);
  EXPECT_THROW(row_eye(kFrame, {0, 1e60, 0}, camera()), std::invalid_argument);
  EXPECT_THROW(row_map(kFrame, moved(kSurface, {0, 1e60, 0})), std::invalid_argument);
  bad = kFrame;
  bad[10] = 1e-50;  // inverse transpose out of range
  EXPECT_THROW(row_map(kFrame, bad), std::invalid_argument);
}

TEST(RowMaps, RefuseAxesThatCollapseOnlyWhenSentToTheShader) {
  const World identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  const World thin{1, 1, 0, 0, 1, 1 + 1e-9, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  EXPECT_THROW(row_map(identity, thin), std::invalid_argument);
  EXPECT_THROW(row_eye(thin, {}, camera()), std::invalid_argument);
  // A thin axis with no cancellation still carries the point and its normal.
  World small = identity;
  small[5] = 1e-9;
  EXPECT_FLOAT_EQ(row_map(identity, small).normal_to_row[4], 1e9f);
}

TEST(RowMaps, RefuseInvalidViewsAndLenses) {
  CameraStep c = camera();
  c.view_from_world[0] = 0;
  EXPECT_THROW(row_eye(kFrame, {}, c), std::invalid_argument);
  c = camera();
  c.shift[0] = std::numeric_limits<float>::infinity();
  EXPECT_THROW(row_eye(kFrame, {}, c), std::invalid_argument);
  c = camera();
  c.vertical_fov = 0;
  EXPECT_THROW(row_eye(kFrame, {}, c), std::invalid_argument);
  c.vertical_fov = 4;
  EXPECT_THROW(row_eye(kFrame, {}, c), std::invalid_argument);
  c.projection = schema::Projection::Orthographic;
  c.ortho_height = -1;
  EXPECT_THROW(row_eye(kFrame, {}, c), std::invalid_argument);
}

}  // namespace
}  // namespace palladion::scene
