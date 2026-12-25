// The computed normals of a mesh, for the sanitizer builds. That they are the SDK's own is
// python/palladion/core/tests/test_mesh_surface.py, where both are at hand.
#include "palladion/pywire/smooth.h"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <stdexcept>

namespace palladion::pywire {
namespace {

constexpr double kPi = std::numbers::pi;

TEST(SmoothNormals, ACubeKeepsItsEdgesOrRoundsThem) {
  std::vector<double> at;
  for (int i = 0; i < 8; ++i) at.insert(at.end(), {double(i >> 2), double(i >> 1 & 1), double(i & 1)});
  const std::vector<std::uint32_t> faces{0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1,
                                         2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3};
  const auto sharp = smooth_normals(at, faces, kPi / 6), round = smooth_normals(at, faces, kPi);
  ASSERT_TRUE(sharp && round);
  EXPECT_EQ(sharp->source.size(), 24u);
  EXPECT_EQ(round->source.size(), 8u);
  for (std::size_t i = 0; i < round->normals.size(); ++i)  // the corner's diagonal
    EXPECT_NEAR(round->normals[i], (round->positions[i] - 0.5) * 2 / std::sqrt(3.0), 1e-12);

  std::vector<double> apart;  // every corner its own vertex: found by its place
  std::vector<std::uint32_t> own;
  for (const std::uint32_t v : faces) {
    apart.insert(apart.end(), at.begin() + 3 * v, at.begin() + 3 * v + 3);
    own.push_back(std::uint32_t(own.size()));
  }
  const auto seams = smooth_normals(apart, own, kPi);
  ASSERT_TRUE(seams);
  EXPECT_EQ(seams->source.size(), 36u);
  for (std::size_t c = 0; c < own.size(); ++c)
    for (int k = 0; k < 3; ++k) EXPECT_NEAR(seams->normals[3 * seams->triangles[c] + k], round->normals[3 * round->triangles[c] + k], 1e-12);
}

TEST(SmoothNormals, NothingWithoutAnAreaAndRefusals) {
  const std::vector<double> line{0, 0, 0, 1, 0, 0, 2, 0, 0};
  EXPECT_FALSE(smooth_normals(line, std::vector<std::uint32_t>{0, 1, 2}, 1));
  EXPECT_FALSE(smooth_normals(line, std::vector<std::uint32_t>{0, 1, 1}, 1));
  EXPECT_FALSE(smooth_normals({}, {}, 1));
  EXPECT_THROW((void)smooth_normals(line, std::vector<std::uint32_t>{0, 1, 3}, 1), std::invalid_argument);
  EXPECT_THROW((void)smooth_normals(line, std::vector<std::uint32_t>{0, 1}, 1), std::invalid_argument);
}

}  // namespace
}  // namespace palladion::pywire
