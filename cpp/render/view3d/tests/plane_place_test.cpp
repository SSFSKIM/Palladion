// The place of a pixel on a card's drawing (plane_place.h), against the drawing's own points projected.
#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <random>

#include "palladion/render/view3d/plane_place.h"
#include "palladion/render/view3d/prepare.h"

namespace palladion::render::view3d {
namespace {
constexpr std::uint32_t kWide = 1920, kHigh = 1080;

struct Pose { double yaw = 0, pitch = 0, x = 0, y = 0, z = 0; };
// The pose times a map from the drawing to the plane, whose third row is (tilt[0], tilt[1], 1).
scene::Mat4 plane_of(const Pose& p, std::array<double, 2> tilt = {0, 0}, double scale = 1) {
  const double cy = std::cos(p.yaw), sy = std::sin(p.yaw), cp = std::cos(p.pitch), sp = std::sin(p.pitch);
  const std::array<double, 3> u{cy, 0, -sy}, v{sy * sp, cp, cy * sp}, at{p.x, p.y, p.z};
  scene::Mat4 m{};
  for (std::size_t r = 0; r < 3; ++r) {
    m[r] = float(scale * u[r] + tilt[0] * at[r]), m[4 + r] = float(scale * v[r] + tilt[1] * at[r]), m[12 + r] = float(at[r]);
    m[8 + r] = 0;
  }
  m[3] = float(tilt[0]), m[7] = float(tilt[1]), m[10] = 1, m[15] = 1;
  return m;
}
std::shared_ptr<const scene::FrameDescription> frame_of(std::vector<scene::Mat4> plane, bool ortho = false) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {16, 9};
  v.steps = {{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, ortho ? schema::Projection::Orthographic : schema::Projection::Perspective, .9f, 9.f, .1f, 200.f}};
  b.view(v);
  b.card(std::move(plane), schema::RadiometricDomain::DisplayReferred, {}, 1);
  return b.finish();
}
// A place of the drawing, projected; its last number is not above 0 where it can't be seen.
struct Seen { double px, py, away, depth, w; };
Seen project(const scene::FrameDescription& d, double x, double y, std::uint32_t step = 0) {
  const auto m = card_clip(d, 0, kWide, kHigh, step);
  const auto& plane = d.scene3->cards[0].plane[step];
  const auto row = [&](std::size_t r) { return m[r] * x + m[4 + r] * y + m[12 + r]; };
  const double own = plane[3] * x + plane[7] * y + plane[15], w = row(3);
  return {(row(0) / w * .5 + .5) * kWide, (.5 - row(1) / w * .5) * kHigh, own / w, row(2) / w, own > 0 ? w : -1};
}

TEST(PlanePlace, APixelFindsThePlaceThatIsDrawnThere) {
  std::mt19937 random(7);
  std::uniform_real_distribution<double> any(-1, 1);
  int fronts = 0, backs = 0;
  for (int k = 0; k < 400; ++k) {
    const bool ortho = k % 5 == 4;
    const Pose pose{3.1 * any(random), 1.5 * any(random), 3 * any(random), 2 * any(random), -12 + 6 * any(random)};
    const auto d = frame_of({plane_of(pose, k % 2 ? std::array{.08 * any(random), .08 * any(random)} : std::array{0., 0.}, k % 3 ? 1 : 1e-3)}, ortho);
    const PlanePlace at = plane_place(*d, 0, kWide, kHigh, 0);
    if (std::fabs(at.det) < 1e-6) continue;
    for (int i = 0; i < 20; ++i) {
      const double size = k % 3 ? 4 : 4000, x = size * any(random), y = size * any(random);
      const Seen seen = project(*d, x, y);
      if (seen.w < .05) continue;
      const PlaneSpot s = plane_spot(at, seen.px, seen.py);
      ASSERT_TRUE(s.shows);
      const double near = 1e-6 * size * std::max(1., std::hypot(seen.px, seen.py) / kWide) * std::max(1., std::fabs(s.slopes[0]) + std::fabs(s.slopes[1]) + std::fabs(s.slopes[2]) + std::fabs(s.slopes[3]));
      EXPECT_NEAR(s.x, x, near); EXPECT_NEAR(s.y, y, near);
      EXPECT_NEAR(s.away, seen.away, 1e-7 * (1 + seen.away));
      EXPECT_NEAR(s.depth, seen.depth, 1e-7 * (1 + seen.depth));
      const double step = 1e-3;
      const PlaneSpot right = plane_spot(at, seen.px + step, seen.py), down = plane_spot(at, seen.px, seen.py + step);
      const double loose = 1e-2 * (std::fabs(s.slopes[0]) + std::fabs(s.slopes[1]) + std::fabs(s.slopes[2]) + std::fabs(s.slopes[3])) + 1e-9;
      if (seen.w > 2 && loose < 10 * step * size) {  // where they say something of the slopes
        EXPECT_NEAR(s.slopes[0], (right.x - s.x) / step, loose); EXPECT_NEAR(s.slopes[1], (right.y - s.y) / step, loose);
        EXPECT_NEAR(s.slopes[2], (down.x - s.x) / step, loose); EXPECT_NEAR(s.slopes[3], (down.y - s.y) / step, loose);
      }
      ++(s.back ? backs : fronts);
    }
  }
  EXPECT_GT(fronts, 500); EXPECT_GT(backs, 500);
}

// A level floor 1.6 below the eye: 1/z falls to nothing at the horizon, and goes on below it.
TEST(PlanePlace, AFloorEndsAtItsHorizon) {
  const auto d = frame_of({plane_of({0, -std::numbers::pi / 2, 0, -1.6, 0})});
  const PlanePlace at = plane_place(*d, 0, kWide, kHigh, 0);
  const PlaneSpot below = plane_spot(at, 960, 900), above = plane_spot(at, 960, 300);
  EXPECT_TRUE(below.shows); EXPECT_FALSE(above.shows);
  EXPECT_GT(below.away, 0); EXPECT_LT(above.away, 0);
  EXPECT_NEAR(plane_spot(at, 100, 540).away, 0, 1e-6);
  EXPECT_NEAR(1 / below.away, std::fabs(below.y), 1e-4);
}

// A door that swings through its edge-on place between two moments: the numbers go through it, and either side of it the
// door is seen from its own side, where its hinge is.
TEST(PlanePlace, ADoorTurnsThroughItsEdge) {
  const double edge = std::atan2(8., 1.);  // the hinge is 1 to the right and 8 ahead, so there its plane goes through the eye
  const auto d = frame_of({plane_of({edge - .04, 0, 1, 0, -8}), plane_of({edge + .04, 0, 1, 0, -8})});
  const PlanePlace a = plane_place(*d, 0, kWide, kHigh, 0), b = plane_place(*d, 0, kWide, kHigh, 1);
  EXPECT_LT(a.det * b.det, 0);
  const Seen hinge = project(*d, 0, .5);
  for (int k = 0; k <= 20; ++k) {
    if (k == 10) continue;
    const PlaneSpot s = plane_spot(between(a, b, k / 20.), hinge.px, hinge.py);
    EXPECT_TRUE(s.shows) << k;
    EXPECT_NEAR(s.x, 0, .02) << k;
    EXPECT_NEAR(s.y, .5, .02) << k;
    EXPECT_NEAR(1 / s.away, 8, .05) << k;
    EXPECT_EQ(s.back, (k < 10 ? a : b).det < 0) << k;
  }
}

}  // namespace
}  // namespace palladion::render::view3d
