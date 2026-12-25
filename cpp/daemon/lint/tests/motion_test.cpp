// MOTION: how fast the picture moves, on scenes whose speed is known by hand.
#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

#include "palladion/daemon/lint/motion.h"
#include "scene_build.h"

namespace et = palladion::eval::test;
namespace S = palladion::schema;
namespace lint = palladion::daemon::lint;

namespace {

using P = S::PropertyId;
using et::constant;

lint::Motion moves(et::Package& p) {
  auto built = et::build(p);
  auto e = built ? et::evaluator(*built) : std::nullopt;
  EXPECT_TRUE(e);
  return e ? lint::motion(*built->container->package()->composition(), *e) : lint::Motion{};
}

std::uint32_t square(et::Package& p, double size, const char* name, std::uint32_t parent = 0) {
  const std::uint32_t n = p.path(parent, et::unit_square());
  p.base(n, P::Scale, constant({size / 2, size / 2, 1}));  // the unit square is 2 wide
  p.base(n, P::FillOpacity, constant({1}));
  p.pkg->composition->nodes[n]->type_name = name;
  p.pkg->composition->nodes[n]->provenance = et::at_line(40);
  return n;
}

// Over `frames` frames `node` goes from x0 to x1, at one speed.
void go(et::Package& p, std::uint32_t node, double x0, double x1, int frames) {
  const std::uint32_t s = p.frames(frames);
  p.tween(node, P::Translation, s, constant({x0, 0, 0}), constant({x1, 0, 0}));
  p.t().root = s;
}

double rate(const et::Package& p) { return double(p.pkg->composition->frame_rate->num()) / double(p.pkg->composition->frame_rate->den()); }
double width(const et::Package& p) { return p.pkg->composition->frame_size->x(); }

TEST(Motion, AFieldThatFillsThePictureIsItsSpeedAndASmallPartIsNot) {
  et::Package p;
  const std::uint32_t field = square(p, 60, "Field"), dot = square(p, .5, "Dot");
  (void)field;
  go(p, dot, -3, 3, 30);
  const lint::Motion m = moves(p);
  ASSERT_EQ(m.steps.size(), 29u);
  const double a_step = 6. / 30 * rate(p) / width(p);
  for (const auto& s : m.steps) {
    EXPECT_FLOAT_EQ(s.picture, 0);
    EXPECT_NEAR(s.part, a_step, 1e-5);
    ASSERT_GE(s.which, 0);
    EXPECT_EQ(m.parts[std::size_t(s.which)].name, "Dot");
  }
  et::Package q;
  go(q, square(q, 60, "Field"), -3, 3, 30);
  for (const auto& s : moves(q).steps) EXPECT_NEAR(s.picture, a_step, 1e-5);
}

TEST(Motion, NothingToSeeHasNoSpeed) {
  et::Package p;
  go(p, square(p, .02, "Speck"), 1, 2, 10);
  const lint::Motion m = moves(p);
  ASSERT_EQ(m.steps.size(), 9u);
  for (const auto& s : m.steps) EXPECT_TRUE(std::isnan(s.picture)), EXPECT_EQ(s.which, -1);
}

// A wall 20 ahead of the camera, where the frame's units are true, and a leaf before a corner of it at half that way.
struct Room : et::Package {
  std::uint32_t eye = camera(), wall = mesh(0), leaf = mesh(0);
  Room() {
    base(eye, P::VerticalFov, constant({2 * std::atan(4. / 20)}));
    base(eye, P::Translation, constant({0, 0, 20}));
    base(wall, P::Scale, constant({80, 80, 1}));  // a triangle with a right angle at its origin
    base(wall, P::Translation, constant({-20, -20, 0}));
    base(leaf, P::Scale, constant({.6, .6, 1}));
    base(leaf, P::Translation, constant({1, 1, 10}));
    pkg->composition->nodes[leaf]->type_name = "Leaf";
  }
};

TEST(Motion, WhatIsNearGoesByFasterThanWhatIsFar) {
  Room p;
  const std::uint32_t s = p.frames(30);
  p.tween(p.eye, P::Translation, s, constant({0, 0, 20}), constant({.6, 0, 20}));
  p.t().root = s;
  const lint::Motion m = moves(p);
  ASSERT_EQ(m.steps.size(), 29u);
  const double a_step = .6 / 30 * rate(p) / width(p);
  for (const auto& x : m.steps) {
    EXPECT_NEAR(x.picture, a_step, 1e-4);
    EXPECT_NEAR(x.part, 2 * a_step, 1e-4);
    EXPECT_EQ(m.parts[std::size_t(x.which)].name, "Leaf");
  }
}

TEST(Motion, APartBehindAWallIsNotTheFastest) {
  Room p;
  p.base(p.leaf, P::Translation, constant({1, 1, -5}));
  const std::uint32_t s = p.frames(12);
  p.tween(p.leaf, P::Translation, s, constant({1, 1, -5}), constant({2, 1, -5}));
  p.t().root = s;
  for (const auto& x : moves(p).steps) EXPECT_EQ(x.which, -1), EXPECT_FLOAT_EQ(x.picture, 0);
}

TEST(Motion, ACameraThatComesNearerOpensThePictureAboutItsMiddle) {
  Room p;
  const std::uint32_t s = p.frames(10);
  p.tween(p.eye, P::Translation, s, constant({0, 0, 20}), constant({0, 0, 15}));
  p.t().root = s;
  const lint::Motion m = moves(p);
  ASSERT_EQ(m.steps.size(), 9u);
  // The middle of 15 places' ways: at (.2, .35) of the picture from its middle.
  const double w = width(p), grows = 20. / 19.5 - 1;
  EXPECT_NEAR(m.steps[0].picture, std::hypot(.2 * w, .35 * 8) * grows * rate(p) / w, 2e-3);
}

}  // namespace
