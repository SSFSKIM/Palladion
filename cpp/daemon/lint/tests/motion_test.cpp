// MOTION: how fast the picture moves, on scenes whose speed is known by hand.
#include <gtest/gtest.h>

#include <algorithm>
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

lint::Motion moves(et::Package& p, std::int64_t first = 0, std::int64_t last = 1 << 20) {
  auto built = et::build(p);
  auto e = built ? et::evaluator(*built) : std::nullopt;
  EXPECT_TRUE(e);
  return e ? lint::motion(*built->container->package()->composition(), *e, first, last) : lint::Motion{};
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

double rate(const et::Package& p) { return double(p.pkg->frame_rate->num()) / double(p.pkg->frame_rate->den()); }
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
    EXPECT_NEAR(s.picture, 0, 1e-9);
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
  for (const auto& s : m.steps) {
    EXPECT_TRUE(std::isnan(s.picture));
    EXPECT_EQ(s.which, -1);
  }
}

// A wall 20 ahead of the camera, where the frame's units are true, and a leaf before a corner of it at half that way.
struct Room : et::Package {
  std::uint32_t eye = camera(), wall = mesh(0), leaf = mesh(0);
  explicit Room(double z = 10) {
    base(eye, P::VerticalFov, constant({2 * std::atan(4. / 20)}));
    base(eye, P::Translation, constant({0, 0, 20}));
    base(wall, P::Scale, constant({80, 80, 1}));  // a triangle with a right angle at its origin
    base(wall, P::Translation, constant({-20, -20, 0}));
    base(leaf, P::Scale, constant({.6, .6, 1}));
    base(leaf, P::Translation, constant({1, 1, z}));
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
  Room p(-5);
  const std::uint32_t s = p.frames(12);
  p.tween(p.leaf, P::Translation, s, constant({1, 1, -5}), constant({2, 1, -5}));
  p.t().root = s;
  for (const auto& x : moves(p).steps) {
    EXPECT_EQ(x.which, -1);
    EXPECT_NEAR(x.picture, 0, 1e-9);
  }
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

TEST(Motion, AShortRunOfALongSceneHasEachOfItsFrames) {
  et::Package p;
  const std::uint32_t dot = square(p, 60, "Field"), a = p.frames(700), b = p.frames(1), c = p.frames(700);
  p.tween(dot, P::Translation, b, constant({0, 0, 0}), constant({2, 0, 0}));  // in one frame
  p.t().root = p.seq({a, b, c});
  EXPECT_EQ(moves(p).steps.size(), 600u);
  const lint::Motion m = moves(p, 695, 705);
  ASSERT_EQ(m.steps.size(), 10u);
  double most = 0;
  for (std::size_t k = 0; k < 10; ++k) {
    EXPECT_EQ(m.steps[k].frame, std::int64_t(695 + k));
    most = std::max(most, double(m.steps[k].picture));
  }
  EXPECT_NEAR(most, 2 * rate(p) / width(p), 1e-4);
  ASSERT_EQ(moves(p, 700, 700).steps.size(), 1u);
  EXPECT_EQ(moves(p, 1400, 1400).steps[0].frame, 1399);  // the scene's last frame: the way to it
}

TEST(Motion, WhatDrawsNothingIsNoPart) {
  for (const P id : {P::FillOpacity, P::Opacity, P::LayerOpacity}) {
    et::Package p;
    const std::uint32_t group = p.group(), ghost = p.path(group, et::unit_square());
    p.base(ghost, P::FillOpacity, constant({id == P::FillOpacity ? 0. : 1.}));
    if (id == P::FillOpacity) p.base(ghost, P::StrokeOpacity, constant({0}));
    if (id != P::FillOpacity) p.base(group, id, constant({.1}));
    go(p, ghost, -3, 3, 10);
    for (const auto& x : moves(p).steps) {
      EXPECT_TRUE(std::isnan(x.picture));
      EXPECT_EQ(x.which, -1);
    }
  }
}

TEST(Motion, ACardInTheWorldIsSeenAndGoesByTheCamera) {
  et::Package p;
  const std::uint32_t eye = p.camera(), card = p.group(0, S::Embedding::PlanarInWorld), sheet = p.path(card, et::unit_square());
  p.base(eye, P::VerticalFov, constant({2 * std::atan(4. / 20)}));
  p.base(eye, P::Translation, constant({0, 0, 20}));
  p.base(card, P::Translation, constant({0, 0, 10}));
  p.base(card, P::Scale, constant({30, 30, 1}));
  p.base(sheet, P::FillOpacity, constant({1}));
  const std::uint32_t s = p.frames(20);
  p.tween(eye, P::Translation, s, constant({0, 0, 20}), constant({.6, 0, 20}));
  p.t().root = s;
  const lint::Motion m = moves(p);
  ASSERT_EQ(m.steps.size(), 19u);
  for (const auto& x : m.steps) {
    EXPECT_NEAR(x.picture, 2 * .6 / 20 * rate(p) / width(p), 1e-4);  // at half the way to the frame's own plane
    EXPECT_GE(x.which, 0);
  }
}

}  // namespace
