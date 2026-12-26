// A surface that shuts a space in (package.fbs Surface.closed) is drawn from both sides while the camera is in it.
#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <limits>

#include "palladion/eval/inside.h"
#include "palladion/ir/snapshot.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;

Bounds box(std::array<double, 3> min, std::array<double, 3> max) {
  Bounds b;
  b.min = min, b.max = max;
  return b;
}
Bounds point(double x, double y, double z) { return box({x, y, z}, {x, y, z}); }

TEST(Inside, ABoxHoldsWhatIsInItInItsOwnSpace) {
  const Bounds unit = box({-1, -1, -1}, {1, 1, 1});
  const double c = std::sqrt(0.5);
  // Turned an eighth about z, stretched to 10 along its own x, and set down at (5, 0, 0).
  const Mat4 rod{10 * c, 10 * c, 0, 0, -c, c, 0, 0, 0, 0, 1, 0, 5, 0, 0, 1};
  EXPECT_TRUE(holds_eye(unit, rod, point(5, 0, 0)));
  EXPECT_TRUE(holds_eye(unit, rod, point(5 + 9 * c, 9 * c, 0.5)));
  EXPECT_FALSE(holds_eye(unit, rod, point(5 + 5, -5, 0))) << "in the box about it along the scene's axes, and not in its own";
  EXPECT_FALSE(holds_eye(unit, rod, point(5, 0, 1.01)));
  EXPECT_FALSE(holds_eye(unit, rod, box({5, 0, 1.01}, {5, 0, 1.01 + 1})));
  EXPECT_TRUE(holds_eye(unit, rod, box({5, 0, 0.99}, {5, 0, 2})));
  Mat4 mirrored = rod;
  for (int k = 0; k < 3; ++k) mirrored[k] = -mirrored[k];
  EXPECT_TRUE(holds_eye(unit, mirrored, point(5 + 9 * c, 9 * c, 0.5)));
  Mat4 flat = rod;
  flat[8] = flat[9] = flat[10] = 0;
  EXPECT_FALSE(holds_eye(unit, flat, point(5, 0, 0)));
  Mat4 lost = rod;
  lost[12] = std::numeric_limits<double>::quiet_NaN();
  EXPECT_FALSE(holds_eye(unit, lost, point(5, 0, 0)));
  EXPECT_FALSE(holds_eye(Bounds{}, rod, point(5, 0, 0)));
}

/// A closed cube of side 2 about the origin.
std::uint32_t room(Package& s) {
  const auto n = s.mesh(0);
  S::SurfaceT& surface = *s.pkg->composition->nodes[n]->kind.AsSurface();
  surface.source.AsMeshResource()->data = std::make_unique<S::ResourceRef>(s.ref(mesh_data(
      {-1, -1, -1, 1, -1, -1, -1, 1, -1, 1, 1, -1, -1, -1, 1, 1, -1, 1, -1, 1, 1, 1, 1, 1},
      {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5})));
  surface.double_sided = false, surface.closed = true;
  return n;
}

bool both_sides(const std::function<void(Package&, std::uint32_t camera, std::uint32_t room)>& set, std::uint32_t steps = 1,
                S::Projection projection = S::Projection::Perspective) {
  Package s;
  const auto camera = s.camera(0, projection);
  const auto n = room(s);
  s.t().root = s.frames(4);
  set(s, camera, n);
  const auto b = build(s);
  if (!b) return ADD_FAILURE(), false;
  const auto bytes = snapshot_of(*evaluator(*b), 0, steps);
  return root(bytes).tier1()->draws()->Get(0)->double_sided();
}
const auto at = [](double z) { return [z](Package& s, std::uint32_t camera, std::uint32_t) { s.base(camera, P::Translation, constant({0, 0, z})); }; };

TEST(Inside, AFrameWithTheCameraInItDrawsBothSides) {
  EXPECT_TRUE(both_sides(at(0)));
  EXPECT_TRUE(both_sides(at(0.99)));
  EXPECT_FALSE(both_sides(at(5)));
  // The near plane is 0.1 ahead: through the wall, or not yet.
  EXPECT_TRUE(both_sides(at(1.09)));
  EXPECT_FALSE(both_sides(at(1.11)));
  EXPECT_FALSE(both_sides(at(-1.01))) << "it looks the other way";
}

TEST(Inside, WhatTheAuthorStatesWins) {
  const auto states = [](bool both) {
    return [both](Package& s, std::uint32_t camera, std::uint32_t room) {
      s.base(camera, P::Translation, constant({0, 0, both ? 5.0 : 0.0}));
      S::SurfaceT& surface = *s.pkg->composition->nodes[room]->kind.AsSurface();
      surface.closed = both, surface.double_sided = both;
    };
  };
  EXPECT_FALSE(both_sides(states(false)));
  EXPECT_TRUE(both_sides(states(true)));
}

TEST(Inside, ASideOfSomethingAsksOfTheWhole) {
  const auto a_side = [](std::vector<double> whole) {
    return [whole](Package& s, std::uint32_t camera, std::uint32_t room) {
      s.base(camera, P::Translation, constant({0, 0, 5}));
      s.pkg->composition->nodes[room]->kind.AsSurface()->closed_box = whole;
    };
  };
  EXPECT_TRUE(both_sides(a_side({-1, -1, -1, 1, 1, 9})));
  EXPECT_FALSE(both_sides(a_side({-1, -1, -1, 1, 1, 4})));
  Package s;
  s.camera();
  a_side({1, 0, 0, -1, 0, 0})(s, 1, room(s));
  s.t().root = s.frames(4);
  const auto b = build(s);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  EXPECT_FALSE(SceneEvaluator::create(*b->container, d));
  EXPECT_NE(messages(d).find("closed_box is no box"), std::string::npos) << messages(d);
}

TEST(Inside, AWallCrossedWhileTheShutterIsOpenIsSeenFromBothSides) {
  const auto comes_in = [](Package& s, std::uint32_t camera, std::uint32_t) {
    const E t = s.b.time() * 60;  // frames: from 3 through the room and out within the first half of one
    s.base(camera, P::Translation, expr({s.b.constant(0.0).id, s.b.constant(0.0).id, (3.0 - 12.0 * t).id}));
  };
  EXPECT_FALSE(both_sides(comes_in));
  EXPECT_TRUE(both_sides(comes_in, 8));
}

TEST(Inside, AnOrthographicCameraSeesFromAllOfItsNearPlane) {
  const auto beside = [](double x) {
    return [x](Package& s, std::uint32_t camera, std::uint32_t) {
      s.base(camera, P::Translation, constant({x, 0, 0}));
      s.base(camera, P::OrthoHeight, constant({2}));
    };
  };
  const double half = 16.0 / 9;  // of the frame's width, at a height of 2
  EXPECT_TRUE(both_sides(beside(1 + half - .01), 1, S::Projection::Orthographic));
  EXPECT_FALSE(both_sides(beside(1 + half + .01), 1, S::Projection::Orthographic));
}

}  // namespace
}  // namespace palladion::eval::test
