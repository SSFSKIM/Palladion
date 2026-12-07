#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

#include "palladion/curve/path.h"

using namespace palladion::curve;

TEST(Path, BuilderRecordsVerbsAndPoints) {
  Path p;
  p.move_to({0, 0}).line_to({1, 0}).quad_to({2, 0}, {2, 1}).cubic_to({2, 2}, {1, 3}, {0, 3}).close();
  EXPECT_EQ(p.verbs(), (std::vector<Verb>{Verb::Move, Verb::Line, Verb::Quad, Verb::Cubic, Verb::Close}));
  EXPECT_EQ(p.points().size(), 7u);
  EXPECT_THROW(Path().line_to({1, 1}), std::logic_error);
  EXPECT_THROW(Path().close(), std::logic_error);
}

TEST(Path, FromValidatesItsInput) {
  std::vector<Verb> v{Verb::Move, Verb::Line, Verb::Close};
  std::vector<Point> pts{{0, 0}, {1, 1}};
  EXPECT_EQ(Path::from(v, pts).verbs().size(), 3u);
  std::vector<Verb> no_move{Verb::Line};
  EXPECT_THROW(Path::from(no_move, std::vector<Point>{{1, 1}}), std::invalid_argument);
  EXPECT_THROW(Path::from(v, std::vector<Point>{{0, 0}}), std::invalid_argument);
  EXPECT_THROW(Path::from(v, std::vector<Point>{{0, 0}, {1, 1}, {2, 2}}), std::invalid_argument);
  std::vector<Point> nan{{0, 0}, {std::numeric_limits<float>::quiet_NaN(), 1}};
  EXPECT_THROW(Path::from(v, nan), std::invalid_argument);
  std::vector<Verb> bad{Verb::Move, Verb(9)};
  EXPECT_THROW(Path::from(bad, std::vector<Point>{{0, 0}}), std::invalid_argument);
}

TEST(Affine, ComposesInSvgOrder) {
  Affine s = Affine::scale(2), t = Affine::translate(3, 4);
  Point p = (s * t).apply({1, 1});  // translate first, then scale
  EXPECT_EQ(p, (Point{8, 10}));
  EXPECT_EQ((t * s).apply({1, 1}), (Point{5, 6}));
}

TEST(Affine, MaxScaleIsTheLargestSingularValue) {
  EXPECT_DOUBLE_EQ(max_scale(Affine::scale(3)), 3);
  EXPECT_NEAR(max_scale(Affine{2, 0, 0, 5, 7, 7}), 5, 1e-12);
  float c = std::cos(0.3f), s = std::sin(0.3f);
  Affine rot{c, s, -s, c, 0, 0};
  EXPECT_NEAR(max_scale(rot * Affine{4, 0, 0, 0.5f, 0, 0}), 4, 1e-6);
  EXPECT_NEAR(max_scale(Affine{1, 0, 1, 1, 0, 0}), (1 + std::sqrt(5.0)) / 2, 1e-12);  // a shear
}
