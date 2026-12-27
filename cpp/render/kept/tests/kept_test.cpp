// Where a thing of one picture is at another instant, as the kernels are told it: no device.
#include <gtest/gtest.h>

#include <array>
#include <cmath>

#include "palladion/render/kept/there.h"
#include "palladion/scene/description.h"

namespace palladion::render::kept::test {
namespace {

using U = std::uint32_t;
ir::Hash named(int n) {
  ir::Hash h;
  h.bytes[0] = std::uint8_t(n), h.bytes[31] = 1;
  return h;
}
scene::Draw3 mesh(U entity, int name, const scene::Pose& pose = scene::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}) {
  scene::Draw3 d;
  d.entity = entity, d.kind = scene::Draw3::Kind::Mesh, d.mesh = named(name), d.model = {pose};
  return d;
}
scene::Draw3 formula(U entity, std::vector<float> leaves, U samples = 9) {
  scene::Draw3 d;
  d.entity = entity, d.kind = scene::Draw3::Kind::Kernel, d.model = {scene::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
  d.kernel.kernel = named(9), d.kernel.outputs = {0, 1, 2}, d.kernel.u_samples = d.kernel.v_samples = samples, d.kernel.domain = {0, 1, 0, 1};
  d.kernel.leaf_count = 2, d.kernel.params = std::move(leaves);
  return d;
}
Seen seen(std::vector<scene::Draw3> draws) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {16, 9};
  scene::CameraStep c;
  c.view_from_world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -20, 1};
  c.projection = schema::Projection::Orthographic;
  c.ortho_height = 2, c.near = .1f, c.far = 100;
  v.steps = {c};
  b.view(v);
  for (auto& d : draws) b.draw3(std::move(d));
  return {b.finish(), 160, 90, nullptr};
}
std::array<double, 3> through(const float (&m)[3][4], const std::array<double, 3>& p) {
  std::array<double, 3> out{};
  for (int r = 0; r < 3; ++r) out[std::size_t(r)] = m[r][0] * p[0] + m[r][1] * p[1] + m[r][2] * p[2] + m[r][3];
  return out;
}
std::array<double, 3> placed(const scene::Pose& p, const scene::Vec3d& origin, const std::array<double, 3>& at) {
  std::array<double, 3> out{};
  for (std::size_t r = 0; r < 3; ++r) out[r] = p.turn[r] * at[0] + p.turn[4 + r] * at[1] + p.turn[8 + r] * at[2] + p.at[r] - origin[r];
  return out;
}

TEST(LightKept, AThingIsKnownByItsNodeAndItsPlaceAmongTheNodesDraws) {
  const Seen here = seen({mesh(1, 1), mesh(2, 2), mesh(2, 3), mesh(4, 4)}), same = seen({mesh(1, 1), mesh(2, 2), mesh(2, 3), mesh(4, 4)}), other = seen({mesh(2, 2), mesh(2, 3), mesh(5, 5), mesh(1, 1)});
  EXPECT_EQ(draws_there(*here.seen->scene3, *same.seen->scene3), (std::vector<U>{0, 1, 2, 3}));
  EXPECT_EQ(draws_there(*here.seen->scene3, *other.seen->scene3), (std::vector<U>{3, 0, 1, kNotThere}));
}

// A point of a thing that turns, grows and is mirrored goes where the thing takes it.
TEST(LightKept, APointGoesWithItsThing) {
  const float a = .7f;
  const scene::Pose now = scene::Mat4{2 * std::cos(a), 2 * std::sin(a), 0, 0, -std::sin(a), std::cos(a), 0, 0, 0, 0, 1, 0, 5, -3, 100, 1};
  const scene::Pose then = scene::Mat4{0, 0, 1, 0, 1.5f, 0, 0, 0, 0, -1, 0, 0, -2, 7, 101, 1};  // mirrored
  const Seen here = seen({mesh(1, 1, now), mesh(2, 2), mesh(3, 3)}), key = seen({mesh(1, 1, then), mesh(2, 7), mesh(4, 3)});
  const Places p = places_there(*here.seen, 0, std::array{key});
  ASSERT_EQ(p.carried.size(), 3u);
  EXPECT_TRUE(p.elsewhere.empty());
  EXPECT_EQ(p.carried[0].there, 1u);
  EXPECT_EQ(p.carried[1].there, 0u);  // of another mesh
  EXPECT_EQ(p.carried[2].there, 0u);  // gone
  for (const std::array<double, 3> at : {std::array{.3, -.2, .9}, std::array{-1., 0., 0.}}) {
    const auto want = placed(then, key.seen->scene3->origin, at), got = through(p.carried[0].row, placed(now, here.seen->scene3->origin, at));
    for (std::size_t k = 0; k < 3; ++k) EXPECT_NEAR(got[k], want[k], 2e-5) << k;
  }
}

// What a formula makes anew has the same triangles with other corners; of another grid it is another thing.
TEST(LightKept, WhatChangesItsShapeIsFoundByItsCorners) {
  const Seen here = seen({formula(1, {0, .5f}), formula(2, {1, 1}), formula(3, {1, 1}), mesh(4, 4)});
  const Seen key = seen({formula(1, {0, .6f}), formula(2, {1, 1}), formula(3, {1, 1}, 17), mesh(4, 4)});
  const Places p = places_there(*here.seen, 0, std::array{here, key});
  ASSERT_EQ(p.carried.size(), 8u);
  std::vector<U> ways;
  for (const Carried& c : p.carried) ways.push_back(c.there);
  EXPECT_EQ(ways, (std::vector<U>{1, 1, 1, 1, 3, 1, 0, 1}));
  ASSERT_EQ(p.elsewhere.size(), 1u);
  EXPECT_EQ(p.elsewhere[0].key, 1u);
  EXPECT_EQ(p.elsewhere[0].draw, 0u);
  EXPECT_EQ(p.elsewhere[0].other, 0u);
  EXPECT_EQ(p.carried[4].number, 0u);
  EXPECT_EQ(reshaped_in(p.elsewhere), (std::vector<U>{1}));
  EXPECT_TRUE(works_there(p.elsewhere).empty());
}

// A blurred frame's views stand at steps of their own.
TEST(LightKept, AStepOfAFrameIsWhatItIsFoundFrom) {
  const Seen here = seen({formula(1, {0, .5f, 0, .7f})}), key = seen({formula(1, {0, .7f})});
  EXPECT_EQ(places_there(*here.seen, 0, std::array{key}).carried[0].there, 3u);
  EXPECT_EQ(places_there(*here.seen, 1, std::array{key}).carried[0].there, 1u);
}

// What several nodes of a frame ask is found once.
TEST(LightKept, AFramesPlacesAreFoundOnce) {
  FrameData keys;
  keys.keys = {seen({mesh(1, 1)})};
  const Seen here = seen({mesh(1, 1)});
  EXPECT_EQ(keys.places(*here.seen, 0), keys.places(*here.seen, 0));
  EXPECT_NE(keys.places(*here.seen, 0), keys.places(*here.seen, 1));
}

}  // namespace
}  // namespace palladion::render::kept::test
