// Meshes whose points move among themselves, and colours by one scale: against sums written out here, and against the evaluator's
// own reading of a scale, which this renderer has none of.
#include <gtest/gtest.h>

#include <cstring>
#include <limits>
#include <random>

#include "../../../../cpp/eval/tests/rig_build.h"
#include "frame.h"
#include "look.h"
#include "moving.h"
#include "package.h"
#include "palladion/eval/scales.h"
#include "palladion/ir/shape_block.h"

namespace palladion::reference::scene {
namespace {

namespace S = palladion::schema;
constexpr double kNone = std::numeric_limits<double>::quiet_NaN();

Vec colour(const Palette& p, double v) { return p.color(v, {.25, .5, .75}); }

TEST(ExactMoving, AScaleGivesTheColoursThatItGivesALabel) {
  std::mt19937 random(5);
  const auto any = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(random); };
  std::size_t asked = 0;
  for (int n = 0; n < 200; ++n) {
    using Space = Palette::Space;
    const auto space = std::array{std::pair{Space::Encoded, S::Interpolation::Encoded}, std::pair{Space::Linear, S::Interpolation::Linear}, std::pair{Space::OkLab, S::Interpolation::OkLab}}[random() % 3];
    const bool by_ratio = random() % 2, has_none = random() % 2;
    const std::size_t many = 1 + random() % 5;
    std::vector<double> places;
    for (std::size_t k = 0; k < many; ++k) places.push_back(k && random() % 3 == 0 ? places[k - 1] : random() % 5 ? any(0, 1) : double(random() % 2));
    std::ranges::sort(places);
    Palette mine{.space = space.first, .stops = {}, .low = any(-3, 3), .high = any(-3, 3), .share = 1, .scale = Palette::Scale{.by_ratio = by_ratio, .none = has_none ? std::optional(Vec{.1, .9, .3}) : std::nullopt}};
    if (n % 7 == 0) mine.high = mine.low;
    if (n % 11 == 0) mine.low = 0;
    if (n % 3 == 0) mine.low = std::round(mine.low), mine.high = std::round(mine.high);
    std::vector<eval::ColourScale::Stop> stops;
    for (const double p : places) {
      const Vec c{any(0, 1), any(0, 1), any(0, 1)};
      mine.stops.push_back({p, c}), stops.push_back({p, {c.x, c.y, c.z}});
    }
    const eval::ColourScale scale(stops, space.second, by_ratio ? S::ScaleSpacing::Ratio : S::ScaleSpacing::Even, has_none ? std::optional(std::array{.1, .9, .3}) : std::nullopt);
    std::vector<double> values{0, -0.0, mine.low, mine.high, 1e31, -1e31, 1e29, kNone, std::numeric_limits<double>::infinity()};
    for (int k = 0; k < 30; ++k) values.push_back(any(-4, 4));
    for (std::size_t k = 0; k < many; ++k)  // where a colour begins, and the numbers beside it
      if (const float e = scale.edge(k, mine.low, mine.high); std::isfinite(e)) values.insert(values.end(), {double(e), double(std::nextafter(e, -9.f)), double(std::nextafter(e, 9.f))});
    for (const double v : values) {
      const auto want = scale.colour(v, mine.low, mine.high);
      const Vec got = colour(mine, v), told = want[3] ? decode({want[0], want[1], want[2]}) : Vec{.25, .5, .75};
      // The matrices to OKLab and back have ten digits, and a colour alone goes through them there and not here.
      for (int c = 0; c < 3; ++c) ASSERT_NEAR(got[c], told[c], 1e-6) << n << " " << v << " from " << mine.low << " to " << mine.high << " ratio " << by_ratio;
      ++asked;
    }
  }
  EXPECT_GT(asked, 8000u);
}

// A number that an author puts a colour at has that colour: 5 of 0 to 40 at the place 1/8, and .3 of 0 to .9 at 1/3, whose product isn't .3.
TEST(ExactMoving, ANumberAtAnEdgeHasTheColourPutThere) {
  Palette p{.space = Palette::Space::Linear, .stops = {{0, {1, 0, 0}}, {1. / 3, {1, 0, 0}}, {1. / 3, {0, 0, 1}}, {1, {0, 0, 1}}}, .low = 0, .high = .9, .scale = Palette::Scale{}};
  EXPECT_EQ(colour(p, .3), (Vec{0, 0, 1}));
  EXPECT_EQ(colour(p, .2999), (Vec{1, 0, 0}));
  p.low = .9, p.high = 0;  // falling: the first colour is that of the greater ones
  EXPECT_EQ(colour(p, .6), (Vec{1, 0, 0}));
  EXPECT_EQ(colour(p, .5999), (Vec{0, 0, 1}));
  p.low = 0, p.high = .9, p.share = .5;
  EXPECT_EQ(colour(p, .3), (Vec{.125, .25, .875}));
  EXPECT_EQ(colour(p, kNone), (Vec{.25, .5, .75}));
  p.scale->none = Vec{1, 1, 1};
  EXPECT_EQ(colour(p, kNone), (Vec{.625, .75, .875}));
}

std::vector<std::uint8_t> packed_mesh(const eval::test::ShapeOf& of) { return eval::test::shape_mesh(of); }

TEST(ExactMoving, PointsGoByTheirSpeedsAndAGridsAreMixed) {
  // A cube's motion is its own: x = 1 + 2t - 3t² + t³, y = -t², z = 5.
  const auto at = [](double t) { return Vec{1 + 2 * t - 3 * t * t + t * t * t, -t * t, 5}; };
  const auto speed = [](double t) { return Vec{2 - 6 * t + 3 * t * t, -2 * t, 0}; };
  const double step = .4, first = .3;
  const ShapeAt a{{at(first)}, {speed(first)}, {{0, 0, 1}}, {2}}, b{{at(first + step)}, {speed(first + step)}, {{1, 0, 0}}, {6}};
  for (const double w : {0., .1, .35, .5, .9, 1.}) {
    const Posed carried = between(a, b, w, step, true), mixed = between(a, b, w, step, false);
    const Vec want = at(first + w * step), even = at(first) * (1 - w) + at(first + step) * w;
    for (int c = 0; c < 3; ++c) {
      EXPECT_NEAR(carried.places[0][c], want[c], 1e-12);
      EXPECT_NEAR(mixed.places[0][c], even[c], 1e-12);
    }
    EXPECT_NEAR(carried.values[0], 2 + 4 * w, 1e-12);
    EXPECT_LT(length(carried.normals[0] - unit({w, 0, 1 - w})), 1e-12);
  }
  const Posed on = gone_on(a, -.2);  // one that has no other to go to goes on straight
  EXPECT_LT(length(on.places[0] - (at(first) - speed(first) * .2)), 1e-12);
  EXPECT_EQ(on.normals, a.normals);
}

TEST(ExactMoving, ABlockIsReadAsItLies) {
  // Two points: places and speeds as floats, a normal in the upper half and one in the lower, two numbers of 8 bits.
  std::vector<std::uint8_t> block(256 * 5 + 4);
  ir::ShapeHead h{};
  std::memcpy(h.magic, ir::kShapeMagic, sizeof ir::kShapeMagic);
  h.points = 2, h.values = 2, h.places = ir::PlaceForm::Floats, h.speeds = ir::SpeedForm::Floats, h.normals = ir::NormalForm::Octahedral, h.value_form = ir::ValueForm::Bytes;
  h.places_at = 256, h.speeds_at = 512, h.normals_at = 768, h.values_at = 1280, h.bytes = block.size();
  h.value_low[1] = -1, h.value_high[1] = 4;
  const float places[] = {1, 2, 3, 4, 5, 6}, speeds[] = {.5f, 0, -1, 0, 7, 0};
  std::memcpy(block.data() + 256, places, sizeof places), std::memcpy(block.data() + 512, speeds, sizeof speeds);
  const Vec up = unit({.2, -.5, .6}), down = unit({-.7, .3, -.4});
  const auto of = [](const Vec& n) {
    const double s = std::fabs(n.x) + std::fabs(n.y) + std::fabs(n.z);
    double x = n.x / s, y = n.y / s;
    if (n.z < 0) {
      const double folded = (1 - std::fabs(y)) * (x < 0 ? -1 : 1);
      y = (1 - std::fabs(x)) * (y < 0 ? -1 : 1), x = folded;
    }
    return std::array{std::int16_t(std::lround(x * 32767)), std::int16_t(std::lround(y * 32767))};
  };
  const std::array normals{of(up), of(down)};
  std::memcpy(block.data() + 768, normals.data(), 8);
  const std::uint8_t values[] = {9, 255, 9, 51};
  std::memcpy(block.data() + 1280, values, 4);
  std::memcpy(block.data(), &h, sizeof h);
  const ShapeAt got = read_shape(block, 2, 2, 1);
  EXPECT_EQ(got.places, (std::vector<Vec>{{1, 2, 3}, {4, 5, 6}}));
  EXPECT_EQ(got.speeds, (std::vector<Vec>{{.5, 0, -1}, {0, 7, 0}}));
  EXPECT_NEAR(got.values[0], 4, 1e-6);
  EXPECT_NEAR(got.values[1], 0, 1e-6);
  EXPECT_LT(length(got.normals[0] - up), 1e-4);
  EXPECT_LT(length(got.normals[1] - down), 1e-4);
  EXPECT_TRUE(read_shape(block, 2, 2, 2).values.empty());
  EXPECT_THROW(read_shape(block, 2, 3, 0), std::runtime_error);
  EXPECT_THROW(read_shape(block, 3, 2, 0), std::runtime_error);
  block.resize(block.size() - 4);
  EXPECT_THROW(read_shape(block, 2, 2, 0), std::runtime_error);
}

TEST(ExactMoving, NormalsAreTheMeanByAngleOfWhatSharesThem) {
  // A roof: two faces at a right angle over the edge of points 0 and 1; the second face's corners there are vertices of their own.
  Posed p{.places = {{0, 0, 0}, {0, 1, 0}, {-1, 0, -1}, {1, 1, -1}}, .normals = {}, .values = {1, 2, 3, 4}};
  eval::test::ShapeOf of;
  of.points = 4, of.vertices = {0, 1, 2, 0, 1, 3}, of.indices = {0, 1, 2, 4, 3, 5}, of.uvs = {0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 1, 1};
  const auto shape = [&] {
    const auto bytes = packed_mesh(of);
    return shape_of(*flatbuffers::GetRoot<S::ShapeMesh>(bytes.data()), p);
  };
  const Vec left = unit(cross(p.places[1] - p.places[0], p.places[2] - p.places[0])), right = unit(cross(p.places[0] - p.places[1], p.places[3] - p.places[1]));
  auto got = shape();  // no shares: an edge
  ASSERT_EQ(got->points.size(), 6u);
  EXPECT_LT(length(unit(got->normals[0]) - left), 1e-12);
  EXPECT_LT(length(unit(got->normals[3]) - right), 1e-12);
  EXPECT_EQ(got->values, (std::vector<double>{1, 2, 3, 1, 2, 4}));
  EXPECT_EQ(got->uvs[0][5], (std::array{1., 1.}));
  of.shares = {0, 1, 2, 0, 1, 3};
  got = shape();
  // At point 0 the left face has a right angle, and the right one that between the edge and the way to point 3.
  const double other = std::acos(1 / std::sqrt(3));
  EXPECT_LT(length(got->normals[0] - unit(left * (kPi / 2) + right * other)), 1e-12);  // of length 1: no corner counts for more
  EXPECT_EQ(got->normals[0], got->normals[3]);
  EXPECT_LT(length(unit(got->normals[5]) - right), 1e-12);
  p.normals = {{0, 0, 1}, {0, 0, 1}, {1, 0, 0}, {0, 1, 0}};
  EXPECT_EQ(shape()->normals[5], (Vec{0, 1, 0}));
  p.normals[0] = {};  // none: each face there has its own, at a corner of its own
  got = shape();
  ASSERT_EQ(got->points.size(), 8u);
  EXPECT_LT(length(got->normals[got->triangles[0][0]] - left), 1e-12);
  EXPECT_LT(length(got->normals[got->triangles[1][1]] - right), 1e-12);
  EXPECT_EQ(got->points[got->triangles[1][1]], p.places[0]);
  EXPECT_EQ(got->values[got->triangles[0][0]], 1);
}

TEST(ExactMoving, ARigBendsAMeshAtEachInstant) {
  for (const bool divides : {false, true}) {
    S::SkinDataT skin = eval::test::bend_skin();
    if (divides) eval::test::divided(skin, 2);
    eval::test::BentSheet s(eval::test::bend_program(), skin, !divides);
    const auto built = eval::test::build(s);
    ASSERT_TRUE(built && built->container);
    const auto e = eval::test::evaluator(*built);
    ASSERT_TRUE(e);
    Choices choices;
    choices.width = choices.height = 64;
    Reader reader(*built->container, *e, choices);
    std::shared_ptr<const Shape> before;
    for (const std::int64_t frame : {0, 60, 200}) {
      const Reading now = reader.at(frame * s.frame);
      EXPECT_TRUE(now.undrawn.empty()) << now.undrawn.begin()->first;
      ASSERT_EQ(now.world.bodies.size(), 1u);
      const Shape& shape = *now.world.bodies[0].shape;
      const double angle = .5 * double(frame) / 60, lifted = angle;
      if (!divides) {
        const std::vector<Vec> want{{0, 0, 0}, {1, 0, 0}, {0, std::cos(angle), std::sin(angle)}, {1, std::cos(angle) - lifted * std::sin(angle), std::sin(angle) + lifted * std::cos(angle)}};
        ASSERT_EQ(shape.points.size(), 4u);
        for (std::size_t k = 0; k < 4; ++k) EXPECT_LT(length(shape.points[k] - want[k]), 1e-6) << frame << " " << k;
      } else {
        EXPECT_EQ(shape.triangles.size(), 32u);  // four faces, and each of them four
        // On the edges' curves, which none of the lifted corner's weight leaves: at rest the sheet is flat, and bent it isn't.
        double most = 0;
        for (const Vec& q : shape.points) most = std::max(most, std::fabs(q.z));
        EXPECT_EQ(frame > 0, most > .1) << most;
      }
      if (frame) EXPECT_NE(before, now.world.bodies[0].shape);
      before = now.world.bodies[0].shape;
      EXPECT_EQ(before, reader.at(frame * s.frame).world.bodies[0].shape);  // the same pose is the same shape
    }
  }
}

// An image of normals on a mesh that has u and v and no tangents leans along each triangle's own ways, mirrored or not.
TEST(ExactMoving, ANormalImageLeansAlongTheTrianglesOwnWays) {
  auto image = std::make_shared<Image>();
  image->width = image->height = 1, image->texels = {204, 178, 230, 255};
  const Vec lean = unit(Vec{204, 178, 230} / 255 * 2.0 - Vec{1, 1, 1});
  for (const bool mirrored : {false, true})
    for (const bool turned : {false, true}) {
      auto shape = std::make_shared<Shape>();
      shape->points = {{-9, -9, 0}, {9, -9, 0}, {9, 9, 0}, {-9, 9, 0}}, shape->triangles = {{0, 1, 2}, {0, 2, 3}};
      for (const Vec& p : shape->points) shape->uvs[0].push_back({turned ? p.y : 2 * p.x, turned ? p.x : p.y});  // turned: v is on u's other side
      World world;
      world.camera.place.at = {0, 0, 3}, world.camera.height = 1, world.camera.near = .1, world.camera.pixel = 1. / 4, world.camera.ev100 = -std::log2(1.2), world.surfaces = Surfaces::Matte;
      const Vec to = unit({.5, -.3, .8});
      world.lamps.push_back({.to = to, .lux = 1, .casts_shadows = false});
      Body b{.name = "sheet", .shape = shape, .color = {1, 1, 1}, .roughness = 1};
      if (mirrored) b.place.x = {-1, 0, 0};
      b.images.push_back({.kind = SurfaceImage::Kind::Normal, .wrap_u = SurfaceImage::Wrap::Repeat, .wrap_v = SurfaceImage::Wrap::Repeat, .image = image});
      world.bodies.push_back(b);
      const double across = mirrored ? -1 : 1;
      const Vec u = turned ? Vec{0, 1, 0} : Vec{across, 0, 0}, v = turned ? Vec{across, 0, 0} : Vec{0, 1, 0};
      const double want = dot(unit(u * lean.x + v * lean.y + Vec{0, 0, 1} * lean.z), to) / kPi;
      world.look = "none";
      const Picture drawn = draw(Stage(std::move(world), 2), Look("none", ""), {.width = 4, .height = 4, .threads = 2});
      EXPECT_NEAR(drawn.value[0], encode(want), 2e-3) << mirrored << turned;
    }
}

}  // namespace
}  // namespace palladion::reference::scene
