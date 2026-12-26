// What a meter's reading becomes (src/exposure.h), from readings made here: no device.
#include <gtest/gtest.h>

#include <cmath>
#include <vector>

#include "exposure.h"
#include "palladion/render/source/package.h"
#include "palladion/render/view3d/meter.h"
#include "palladion/scene/frame_program.h"
#include "scene_build.h"

namespace palladion::daemon::jobs::detail {
namespace {

using Of = Metering::Of;
using None = Metering::None;
constexpr std::uint32_t kWide = 160, kHigh = 90;

// A frame of 160 x 90 looked at from the origin along -z, a pixel being 1/100 aside at a metre.
struct Frame {
  std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(4 * kWide * kHigh);
  MeterAsk ask{.width = kWide, .height = kHigh, .has_3d = true};
  Frame() {
    auto& e = ask.eye;
    e.perspective = 1, e.width = kWide, e.height = kHigh;
    e.ahead[0] = -.80f, e.ahead[1] = .45f, e.ahead[2] = -1;
    e.across[0] = .01f, e.down[1] = -.01f;
  }
  // Pixels x0 to x1 and y0 to y1 show `light` from `away`.
  Frame& show(std::uint32_t x0, std::uint32_t y0, std::uint32_t x1, std::uint32_t y1, double light, double away) {
    const auto code = [](double v, double from, double steps) { return v > 0 ? 1 + std::uint32_t(std::lround((std::log2(v) + from) * steps)) : 0; };
    const std::uint32_t l = code(light, 16, 128), d = code(away, 8, 170);
    for (std::uint32_t y = y0; y < y1; ++y)
      for (std::uint32_t x = x0; x < x1; ++x) {
        std::uint8_t* p = &bytes[4 * (y * kWide + x)];
        p[0] = std::uint8_t(l >> 4), p[1] = std::uint8_t((l & 15) << 4 | d >> 8), p[2] = std::uint8_t(d);
      }
    return *this;
  }
  Metering meter(Ends ends = {}) {
    ask.numbers = bytes;
    return detail::meter(ask, ends);
  }
};
// The box, between two depths, that pixels x0 to x1 and y0 to y1 see at the nearer one.
WorldBox box(double x0, double y0, double x1, double y1, double nearer, double farther) {
  return {{(x0 / 100 - .8) * nearer, (.45 - y1 / 100) * nearer, -farther}, {(x1 / 100 - .8) * nearer, (.45 - y0 / 100) * nearer, -nearer}};
}

TEST(Exposure, ANumberComesBackAsItWasGiven) {
  for (const double light : {1e-4, .01, .18, 1., 700.}) {
    Frame f;
    f.show(0, 0, kWide, kHigh, light, 3.7);
    const auto m = render::view3d::unpack(f.bytes.data());
    EXPECT_NEAR(m.light / light, 1, .003) << light;
    EXPECT_NEAR(m.distance / 3.7, 1, .003);
  }
}

TEST(Exposure, IsTheNumberThatBringsWhatIsNamedToAMiddleGrey) {
  Frame f;
  f.show(0, 0, kWide, kHigh, 3, 8).show(40, 30, 80, 60, .045, 4);  // a dark thing before a bright wall
  f.ask.named = true;
  f.ask.solid = {box(40, 30, 80, 60, 4, 4.5)};
  const Metering m = f.meter({7.5, .004});
  EXPECT_EQ(m.of, Of::Named);
  EXPECT_EQ(m.none, None::No);
  EXPECT_EQ(m.stops, 2);
  EXPECT_NEAR(m.share, 40. * 30 / (kWide * kHigh), 1e-3);
  EXPECT_NEAR(m.nearest, 4, .02);
  EXPECT_NEAR(m.farthest, 4, .02);
  EXPECT_NEAR(m.above, 1 - m.share, 1e-3) << "the wall is 12 then, over 7.5";
  EXPECT_EQ(m.below, 0);
}

TEST(Exposure, OfAThingIsNotThatOfWhatStandsBeforeOrBehindIt) {
  Frame f;
  f.show(0, 0, kWide, kHigh, 3, 8).show(40, 30, 80, 60, .09, 4).show(40, 30, 60, 60, 2, 2);  // half of it is hidden by a lamp
  f.ask.named = true;
  f.ask.solid = {box(30, 20, 90, 70, 4, 4.5)};
  EXPECT_EQ(f.meter().stops, 1);
  EXPECT_NEAR(f.meter().share, 20. * 30 / (kWide * kHigh), 1e-3);
}

// The distances are of what is solid: a flame, or glass, is what is seen through its box.
TEST(Exposure, OfWhatIsSeenThroughIsMeasuredThroughItsBox) {
  Frame f;
  f.show(0, 0, kWide, kHigh, 3, 8).show(40, 30, 80, 60, .36, 8).show(60, 30, 80, 60, 5, 2);
  f.ask.named = true;
  f.ask.solid = {box(40, 30, 80, 60, 4, 4.2)};
  const Metering m = f.meter();
  EXPECT_EQ(m.stops, -1);
  EXPECT_NEAR(m.share, 20. * 30 / (kWide * kHigh), 3e-3) << "not where something stands before it";
}

TEST(Exposure, ThereIsNoneOfWhatIsNotSeenOrHasNoLight) {
  Frame f;
  f.show(0, 0, kWide, kHigh, 1, 8);
  f.ask.named = true;
  EXPECT_EQ(f.meter().none, None::Hidden) << "nothing is drawn of it";
  f.ask.solid = {box(40, 30, 80, 60, 9, 10)};
  EXPECT_EQ(f.meter().none, None::Hidden) << "the wall is before it";
  f.ask.solid = {box(300, 30, 340, 60, 4, 4.5)};
  EXPECT_EQ(f.meter().none, None::Hidden) << "it is outside the frame";
  f.ask.solid = {};
  f.ask.flat = {{{40, 30}, {80, 60}}};
  EXPECT_EQ(f.meter().none, None::Flat);
  f.show(40, 30, 80, 60, 0, 4);
  f.ask.solid = {box(40, 30, 80, 60, 4, 4.5)};
  f.ask.flat = {};
  EXPECT_EQ(f.meter().none, None::Dark);
  EXPECT_EQ(Frame().meter().none, None::Empty);
}

TEST(Exposure, WithoutANameIsOfWhatIsInFocusOrElseOfTheMiddle) {
  Frame f;
  f.show(0, 0, kWide, kHigh, 5, 8).show(20, 10, 70, 80, .045, 4);
  f.ask.lens = .1, f.ask.focus = 4;
  Metering m = f.meter();
  EXPECT_EQ(m.of, Of::Focus);
  EXPECT_EQ(m.stops, 2);
  EXPECT_NEAR(m.share, 50. * 70 / (kWide * kHigh), 1e-3);
  f.ask.focus = 6;  // where nothing stands
  EXPECT_EQ(f.meter().of, Of::Middle);
  f.ask.lens = 0;
  EXPECT_EQ(f.meter().of, Of::Middle);
}

TEST(Exposure, OfTheMiddleIsMostlyThatOfItsCentreAndOfNoEmptyPart) {
  Frame f;
  f.show(0, 0, kWide, kHigh, 1.44, 8).show(40, 22, 120, 68, .09, 4);
  const Metering m = f.meter();
  EXPECT_LT(m.light, .5) << "a quarter of the frame, by which the plain mean would be 1.1";
  f.show(0, 0, kWide, kHigh, 0, 0).show(40, 22, 120, 68, .09, 4);
  EXPECT_EQ(f.meter().stops, 1) << "black where nothing stands says nothing of the light";
}

// A lamp, a screen, a flame before a wall: they are no measure of the light on the wall. A white thing is.
TEST(Exposure, WhatShinesByItselfCountsWhereItIsNamed) {
  Frame f;
  f.show(0, 0, kWide, kHigh, .045, 8).show(60, 25, 100, 65, 30, 4);
  EXPECT_LT(f.meter().stops, 1) << "a bright thing that is lit";
  f.ask.shining = {{box(60, 25, 100, 65, 4, 4.5), 30, false}};
  EXPECT_EQ(f.meter().stops, 2);
  f.show(60, 25, 80, 65, .045, 4);
  EXPECT_NEAR(f.meter().share, 1 - 20. * 40 / (kWide * kHigh), 1e-3) << "of a glowing thing its dark parts count";
  f.show(80, 25, 100, 65, 30, 8);
  EXPECT_LT(f.meter().stops, 1) << "what stands behind it is another";
  f.ask.shining[0].through = true;
  EXPECT_EQ(f.meter().stops, 2) << "a flame is seen through";
  Frame lit;
  lit.show(0, 0, kWide, kHigh, .72, 4);
  lit.ask.shining = {{box(0, 0, kWide, kHigh, 4, 4.5), .72, false}};
  EXPECT_EQ(lit.meter().stops, -2) << "where nothing else is seen";
  f.ask.solid = {box(60, 25, 100, 65, 8, 8.5)}, f.ask.named = true;
  EXPECT_LT(f.meter().stops, -4) << "named";
}

// Light stones with dark cracks between them, seen through something in the air that is .08 bright. A beam is the light that they
// are seen in, and counts with them; a lamp's glow stays out, and takes with it what is brighter than half of it.
TEST(Exposure, ABeamIsLightThatThingsAreSeenInAndAGlowIsALamp) {
  using P = schema::PropertyId;
  using eval::test::constant;
  const auto seen_through = [](schema::DensityKind kind, bool shines) {
    eval::test::Package p;
    p.t().root = p.frames(2);
    const std::uint32_t camera = p.camera();
    p.base(camera, P::Translation, constant({0, 0, 10}));
    p.base(camera, P::ExposureEv100, constant({-std::log2(1.2)}));
    const std::uint32_t wall = p.mesh(0);
    if (shines) p.base(wall, P::Emission, constant({5, 5, 5}));
    const std::uint32_t air = p.density(kind);
    p.pkg->composition->nodes[air]->kind.AsDensity()->core = .5f;
    p.base(air, P::Translation, constant({0, 0, -10}));
    p.base(air, P::Scale, constant({30, 30, 30}));
    p.base(air, P::LightColor, constant({1, 1, 1}));
    p.base(air, P::Strength, constant({.08}));
    const auto package = eval::test::build(p);
    ir::Diagnostics diag;
    const auto scene = package ? scene::OpenedScene::open(package->file, diag) : nullptr;
    const auto d = scene ? render::source::Describer(scene).describe(0, {}, diag) : nullptr;
    EXPECT_TRUE(d) << eval::test::messages(diag);
    Frame f;
    if (!d) return f;
    f.show(0, 0, kWide, kHigh, .17, 10);
    for (std::uint32_t x = 4; x < kWide; x += 9) f.show(x, 0, x + 1, kHigh, .024, 10);
    const auto built = ir::parse_container(package->file, ir::Verify::Full, diag);
    see_by(f.ask, {}, *built->package()->composition(), scene->evaluator(), scene->evaluator().evaluate(0), *d);
    return f;
  };
  for (const auto beam : {schema::DensityKind::Cone, schema::DensityKind::Shaft}) {
    Frame f = seen_through(beam, false);
    EXPECT_TRUE(f.ask.shining.empty());
    EXPECT_EQ(f.meter().stops, .3);
    EXPECT_EQ(f.meter().share, 1);
    EXPECT_EQ(seen_through(beam, true).ask.shining.size(), 1u) << "the wall, which shines";
  }
  Frame lamp = seen_through(schema::DensityKind::Halo, false);
  ASSERT_EQ(lamp.ask.shining.size(), 1u);
  EXPECT_NEAR(lamp.ask.shining[0].light, .08, 1e-6);
  EXPECT_EQ(lamp.meter().stops, 2.9);
  EXPECT_NEAR(lamp.meter().share, 1. / 9, .01);
}

// Polished metal is black and white bands: its plain mean is that of its highlights, its logarithm's that of what it reflects
// of the dark.
TEST(Exposure, OfPolishedMetalIsNeitherItsHighlightsNorItsBlacks) {
  Frame f;
  f.show(0, 0, kWide, kHigh, .002, 4);
  for (std::uint32_t x = 0; x < kWide; x += 4) f.show(x, 0, x + 1, kHigh, 3, 4), f.show(x + 1, 0, x + 2, kHigh, .15, 4);
  const Metering m = f.meter();
  EXPECT_LT(m.light, .4) << "the plain mean is .79";
  EXPECT_GT(m.light, .1) << "the logarithm's is .023";
}

TEST(Exposure, OfAFrameWithout3DIsOfItsBoxesOnTheFrame) {
  Frame f;
  f.ask.has_3d = false;
  f.show(0, 0, kWide, kHigh, .72, 0).show(100, 10, 140, 50, .36, 0);
  EXPECT_NEAR(f.meter().stops, -2, .11) << "nearly all of the middle is .72";
  f.ask.named = true;
  f.ask.flat = {{{100, 10}, {140, 50}}};
  EXPECT_EQ(f.meter().stops, -1);
  EXPECT_EQ(f.meter().farthest, 0);
  f.ask.flat = {{{-50, -20}, {-5, 40}}};
  EXPECT_EQ(f.meter().none, None::Hidden);
}

}  // namespace
}  // namespace palladion::daemon::jobs::detail
