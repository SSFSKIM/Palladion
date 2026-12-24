// The cells and parts that a view asks for of a drawing on a plane (plane_view.h): every pixel finds those that it reads by.
#include <gtest/gtest.h>

#include <cmath>
#include <random>

#include "palladion/render/coverage2d/layer_layout.h"
#include "palladion/render/view3d/plane_view.h"
#include "palladion/render/view3d/prepare.h"

namespace palladion::render::view3d {
namespace {
constexpr std::uint32_t kWide = 1920, kHigh = 1080;
constexpr double kPart = double(LAYER_TILE) * LAYER_PART;

std::shared_ptr<const scene::FrameDescription> frame_of(double yaw, double pitch, double x, double y, double z, std::array<double, 2> tilt = {0, 0}) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {16, 9};
  v.steps = {{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, schema::Projection::Perspective, .9f, 9.f, .1f, 200.f}};
  b.view(v);
  const double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
  const std::array<double, 3> u{cy, 0, -sy}, w{sy * sp, cp, cy * sp}, at{x, y, z};
  scene::Mat4 m{};
  for (std::size_t r = 0; r < 3; ++r) m[r] = float(u[r] + tilt[0] * at[r]), m[4 + r] = float(w[r] + tilt[1] * at[r]), m[12 + r] = float(at[r]);
  m[3] = float(tilt[0]), m[7] = float(tilt[1]), m[10] = 1, m[15] = 1;
  b.card({m}, schema::RadiometricDomain::DisplayReferred, {}, 1);
  return b.finish();
}

struct Found { std::size_t pixels = 0, places = 0; };
// Every pixel's places: that the drawing is there in the cells they ask for.
void all_found(const PlaneView& view, const std::array<double, 4>& box, Found& found) {
  const PlanePlace& p = view.moments.front();
  for (std::uint32_t y = 0; y < kHigh; y += 3)
    for (std::uint32_t x = 0; x < kWide; x += 3) {
      const PlaneSpot middle = plane_spot(p, x + .5, y + .5);
      if (!middle.shows) continue;
      const PlaneRead read = plane_read(middle.slopes);
      bool any = false;
      for (std::uint32_t k = 0; k < read.places; ++k) {
        const double off = (k + .5) / read.places - .5;
        PlaneSpot s = plane_spot(p, x + .5 + (read.along_x ? off : 0), y + .5 + (read.along_x ? 0 : off));
        if (!s.shows || s.x < box[0] || s.x > box[2] || s.y < box[1] || s.y > box[3]) continue;
        any = true, ++found.places;
        std::array<double, 2> cells;
        for (std::size_t a = 0; a < 2; ++a) {
          const std::size_t along = read.along_x ? a : 2 + a;
          s.slopes[along] /= read.places;
          cells[a] = 1 - std::log2(std::hypot(s.slopes[a], s.slopes[2 + a]));
        }
        const auto& level = view.level(cells);
        ASSERT_LT(x / 8, view.reach[2]); ASSERT_LT(y / 8, view.reach[3]);
        ASSERT_GE(x / 8, view.reach[0]); ASSERT_GE(y / 8, view.reach[1]);
        for (std::size_t a = 0; a < 2; ++a) {
          const double size = box[2 + a] - box[a];
          // Of what is smaller than a cell the pixel takes the coarsest that there are.
          if (std::ldexp(size, int(std::ceil(cells[a]))) > 1) ASSERT_EQ(level.cells[a], int(std::ceil(cells[a]))) << x << " " << y;
        }
        const double u = s.x * std::ldexp(1., level.cells[0]) / kPart - level.first[0], v = -s.y * std::ldexp(1., level.cells[1]) / kPart - level.first[1];
        ASSERT_TRUE(u >= 0 && v >= 0 && u < level.across && v < level.down) << x << " " << y;
        ASSERT_GT(level.parts[std::size_t(v) * level.across + std::size_t(u)].at.across, 0u) << x << " " << y;
      }
      found.pixels += any;
    }
}

TEST(PlaneView, EveryPixelFindsTheCellsItAsksFor) {
  std::mt19937 random(3);
  std::uniform_real_distribution<double> any(-1, 1);
  const auto drawing = *ir::Hash::from_hex(std::string(64, 'a'));
  Found found;
  std::size_t most_levels = 0, most_parts = 0;
  for (int k = 0; k < 60; ++k) {
    SCOPED_TRACE(k);
    const auto d = frame_of(3.1 * any(random), 1.55 * any(random), 3 * any(random), 2 * any(random), -9 + 7 * any(random), k % 3 ? std::array{0., 0.} : std::array{.1 * any(random), .1 * any(random)});
    const double size = k % 4 == 0 ? .05 : k % 4 == 1 ? 60 : 4;
    const std::array<double, 4> box{-size * (1 + .2 * any(random)), -size, size, size * (.5 + .4 * any(random))};
    std::vector<coverage2d::LayerName> names;
    const auto view = plane_view(drawing, box, {plane_place(*d, 0, kWide, kHigh, 0)}, kWide, kHigh, names);
    ASSERT_TRUE(view);
    if (!view->levels.empty()) ASSERT_NO_FATAL_FAILURE(all_found(*view, box, found));
    most_levels = std::max(most_levels, view->levels.size()), most_parts = std::max(most_parts, names.size());
  }
  EXPECT_GT(found.pixels, 500'000u);
  RecordProperty("levels", int(most_levels)), RecordProperty("parts", int(most_parts));
  std::printf("%zu pixels, %zu places; at most %zu levels and %zu parts\n", found.pixels, found.places, most_levels, most_parts);
}

// A floor to the horizon, 200 long.
TEST(PlaneView, AFloorTakesFewParts) {
  const auto d = frame_of(.3, -1.5707963, 0, -1.6, -4);
  const std::array<double, 4> box{-100, -100, 100, 100};
  std::vector<coverage2d::LayerName> names;
  const auto view = plane_view(*ir::Hash::from_hex(std::string(64, 'b')), box, {plane_place(*d, 0, kWide, kHigh, 0)}, kWide, kHigh, names);
  ASSERT_TRUE(view && !view->levels.empty());
  Found found;
  ASSERT_NO_FATAL_FAILURE(all_found(*view, box, found));
  EXPECT_LT(names.size(), 120u);
  std::printf("%zu levels, %zu parts\n", view->levels.size(), names.size());
  const auto words = view->words();
  EXPECT_EQ(words[0], 1u); EXPECT_EQ(words.size() % 4, 0u);
}
}  // namespace
}  // namespace palladion::render::view3d
