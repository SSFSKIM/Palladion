// Layers in the world (world.h): against points drawn at random, and what can be worked out by hand.
#include "world_cases.h"

namespace palladion::reference {
namespace {

using namespace testing;

// Up to four layers of 24 by 16 pixels: turned, scaled, some leaning, moving by up to a third of the frame.
World random_world(std::uint64_t seed, bool moves) {
  Random r{seed * 6007 + 5};
  World w;
  w.width = 24;
  w.height = 16;
  w.background = {r.unit(), r.unit(), r.unit()};
  const int n = 1 + int(4 * r.unit());
  for (int k = 0; k < n; ++k) {
    WorldLayer l;
    const bool lit = seed > 12000, images = r.one_in(3) || lit;
    Picture p = testing::random_picture(seed * 31 + std::uint64_t(k), {.groups = r.one_in(2), .images = images, .lit = lit, .edges = seed > 9000 && !lit, .based = lit, .cast = lit});
    p.above_white = true;
    for (Draw& d : p.draws)
      if (r.one_in(3)) d.paint.bright = std::exp(r.in(-1, 1.5));
    for (std::size_t g = 1; g < p.groups.size(); ++g)
      if (r.one_in(4)) p.groups[g].bright = std::exp(r.in(-1, 1));
    l.picture = std::make_shared<const Picture>(std::move(p));
    const double turn = r.one_in(2) ? 0 : r.in(-3, 3), size = std::exp(r.in(-0.7, 0.7)), lean = !images && r.one_in(3) ? r.in(-0.5, 0.5) : 0;
    const std::array<double, 2> at{r.in(-6, 6), r.in(-4, 4)}, by{r.in(-8, 8), r.in(-5, 5)}, bend{r.in(-1, 1), r.in(-1, 1)};
    const double turns = r.one_in(2) ? 0 : r.in(-0.3, 0.3), grows = r.one_in(2) ? 0 : r.in(-0.3, 0.3);
    const bool still = !moves || (k > 0 && r.one_in(3));
    for (int m = 0; m < 3; ++m) {
      const double s = still ? 0 : 0.5 * m - 0.5, z = size * std::exp(grows * s), a = turn + turns * s;
      l.seen[std::size_t(m)] = {z * std::cos(a), z * std::sin(a), z * (lean * std::cos(a) - std::sin(a)), z * (lean * std::sin(a) + std::cos(a)),
                                at[0] + by[0] * s + (s == 0 ? bend[0] : 0), at[1] + by[1] * s + (s == 0 ? bend[1] : 0)};
    }
    l.blur = r.one_in(3) ? 0 : r.one_in(4) ? r.in(0.2, 1.6) : std::exp(r.in(0, 2.5));
    l.opacity = r.one_in(2) ? 1 : r.unit();
    l.brightness = r.one_in(2) ? 1 : std::exp(r.in(-1, 1.5));
    l.blend = r.one_in(4) ? Blend::Plus : r.one_in(5) ? Blend::Multiply : Blend::Normal;
    w.layers.push_back(std::move(l));
  }
  return w;
}

TEST(World, Still) { agree(random_world, 1, 12, false, 4); }
TEST(World, Moving) { agree(random_world, 5001, 8, true, 3); }
TEST(World, SoftEdges) { agree(random_world, 9001, 6, false, 3, true); }
TEST(World, Lit) { agree(random_world, 12005, 4, false, 3, true); }
TEST(World, GivenStill) { agree_on_given(random_world, 1, 0, false, 4, 2, 10, 8, false, {239, 247, 250, 248, 249, 244, 223}); }
TEST(World, GivenMoving) { agree_on_given(random_world, 1, 0, true, 3, 1, 14, 7, false, {5213, 5203, 5204, 5201, 5208, 5206}); }

// ---- by hand ---------------------------------------------------------------------------------------------------

TEST(World, WhatEachPlaceGives) {
  // Nine by nine pixels; `gives` takes light twice, from 0.6 on, and what is above 1.
  World w;
  w.width = w.height = 9;
  const Picture none = [] {
    Picture p;
    p.width = p.height = 9;
    return p;
  }();
  const auto given = [&](const Picture& over) { return give_layers(w, over, {{gives, 0.3}}, 2, std::vector<double>(81, 1e-4), 2).of.front(); };
  // White covers three tenths of a pixel and gives there what white does, not what the pixel's grey would.
  w.layers = {still(picture({box(-20, -20, 4.3, 20)}))};
  auto of = given(none);
  EXPECT_NEAR(of.mean[(4 * 9 + 4) * 4], 0.3 * 1.4, 1e-6);
  EXPECT_NEAR(of.mean[(4 * 9 + 4) * 4 + 3], 0.3, 1e-6);
  EXPECT_NEAR(of.parts[(4 * 9 + 4) * 16], 0.15 * 1.4, 1e-6);
  EXPECT_NEAR(of.parts[(4 * 9 + 4) * 16 + 4], 0, 1e-6);
  // Under a flat glass that takes half of the encoded value there is less than 0.6 left: nothing.
  Picture glass = *picture({box(-20, -20, 20, 20)}, 1, 0.5);
  glass.width = glass.height = 9;
  glass.draws[0].paint.color = {0, 0, 0, 1};
  EXPECT_NEAR(given(glass).mean[(4 * 9 + 2) * 4], 0, 1e-9);
  // A lamp of 4 on a pixel, whose disc of six across keeps 8 / (9 pi) of twice that, a little above 0.28: it gives nothing, though all of its light is there.
  w.layers = {still(picture({box(4, 4, 5, 5)}, encoded(4)), 6)};
  of = given(none);
  for (const double v : of.mean) EXPECT_EQ(v, 0);
  // Three times as bright it gives, for each place that sees all of it, what is above 0.6 of 24 / (9 pi).
  w.layers = {still(picture({box(4, 4, 5, 5)}, encoded(12)), 6)};
  of = given(none);
  EXPECT_NEAR(of.mean[(4 * 9 + 4) * 4], 24 / (9 * 3.14159265) - 0.6, 2e-4 + of.off[(4 * 9 + 4) * 4]);
  EXPECT_LT(of.off[(4 * 9 + 4) * 4], 1e-3);
}

TEST(World, WhatEachPlaceGivesBesideAnEdgeOutOfFocus) {
  // White ends where pixel 4 begins, under a disc of two pixels: the light inside falls from 1/2 to nothing, and is above 0.3 for the first 0.3 of it.
  World w;
  w.width = w.height = 9;
  w.layers = {still(picture({box(-20, -20, 4, 20)}), 2)};
  Picture none;
  none.width = none.height = 9;
  std::vector<std::uint8_t> only(81, 0);
  only[4 * 9 + 4] = 1;
  const auto of = give_layers(w, none, {{gives, 0.3}}, 1, std::vector<double>(81, 1e-3), 2, {}, only.data()).of.front();
  double sum = 0;
  for (int k = 0; k < 10000; ++k) {
    const double z = -(k + 0.5) / 10000;
    sum += std::max(0.0, 2 * (0.5 + (z * std::sqrt(1 - z * z) + std::asin(z)) / M_PI) - 0.6) / 10000;
  }
  EXPECT_NEAR(of.mean[(4 * 9 + 4) * 4], sum, of.off[(4 * 9 + 4) * 4] + 5e-4);
  EXPECT_LT(of.off[(4 * 9 + 4) * 4], 2e-3);
}

TEST(World, WhereInAPixelLightWas) {
  // A strip a tenth of a pixel wide goes evenly from 0.25 to 0.85 of pixel 4: 5/12 of the time it is in the left half.
  World w;
  w.width = w.height = 9;
  WorldLayer strip = still(picture({box(4.5, -20, 4.6, 20)}));
  for (std::size_t k = 0; k < 3; ++k) strip.seen[k][4] = -0.3 + 0.3 * double(k);
  w.layers = {strip};
  Picture none;
  none.width = none.height = 9;
  const auto of = give_layers(w, none, {{gives, 0.3}}, 2, std::vector<double>(81, 1e-3), 2).of.front();
  const std::size_t at = (4 * 9 + 4) * 16;
  EXPECT_NEAR(of.mean[(4 * 9 + 4) * 4], 0.14, 1e-4);
  EXPECT_NEAR(of.parts[at] + of.parts[at + 8], 0.14 * 5 / 12, 5e-3);
  EXPECT_NEAR(of.parts[at + 4] + of.parts[at + 12], 0.14 * 7 / 12, 5e-3);
  EXPECT_GT(of.off[(4 * 9 + 4) * 4], 1e-6);
}

TEST(World, APointOfLightOutOfFocus) {
  // A lamp of 2 by 2 pixels, 70 times as bright as white in light, whose light falls on a disc of 20 pixels.
  World w{48, 48, {0, 0, 0}, {still(picture({box(23, 23, 25, 25)}, encoded(70)), 20)}};
  const WorldImage image = draw_layers(w);
  double all = 0;
  for (std::size_t p = 0; p < 48 * 48; ++p) all += image.light[p * 3];
  EXPECT_NEAR(all, 4 * 70, 0.05);
  near(image, 24, 24, 4 * 70 / (M_PI * 100), "the middle");
  near(image, 30, 28, 4 * 70 / (M_PI * 100), "the disc");
  near(image, 35, 24, 0, "past its edge");
  near(image, 24, 12, 0, "past its edge");
}

TEST(World, AStraightEdgeOutOfFocus) {
  World w{40, 6, {0, 0, 0}, {still(picture({box(-100, -100, 20.3, 100)}), 11)}};
  const WorldImage image = draw_layers(w);
  for (int i = 8; i < 32; ++i) {
    // The part of a disc to the left of the edge, over the pixel.
    double want = 0;
    for (int k = 0; k < 2000; ++k) {
      const double z = std::clamp((20.3 - (i + (k + 0.5) / 2000)) / 5.5, -1.0, 1.0);
      want += (0.5 + (z * std::sqrt(1 - z * z) + std::asin(z)) / M_PI) / 2000;
    }
    near(image, i, 3, want, "an edge");
  }
}

TEST(World, HalfTransparentIsHalfTheLight) {
  auto glass = still(picture({box(0, 0, 4, 4)}, 1, 0.5));
  for (double blur : {0.0, 1.0, 3.0}) {
    glass.blur = blur;
    World w{4, 4, {0, 0, 0}, {glass}};
    w.layers[0].picture = picture({box(-9, -9, 19, 19)}, 1, 0.5);
    near(draw_layers(w), 1, 2, 0.5, "white glass over black");
    w.background = {1, 1, 1};
    w.layers[0].blend = Blend::Multiply;
    near(draw_layers(w), 1, 2, 1, "white glass that multiplies");
    w.layers[0].blend = Blend::Plus;
    w.layers[0].brightness = 4;
    w.layers[0].opacity = 0.25;
    near(draw_layers(w), 1, 2, 1.5, "a light on white");
  }
}

TEST(World, TwoThatMeetAtAnEdgeUnderAPan) {
  // Each pixel that the edge passes lies half under one and half under the other for a moment, where a sharp cover lets a
  // quarter of the ground through; over the shutter that is a sixth of a pixel's time.
  for (double by : {8.0, 30.0}) {
    World w{64, 4, {0, 0, 0}, {panned(picture({box(-200, -9, 32, 13)}), by), panned(picture({box(32, -9, 300, 13)}), by)}};
    const WorldImage image = draw_layers(w);
    near(image, 32, 2, 1 - 1 / (6 * by), "where the edge passes");
    near(image, 60, 2, 1, "where it doesn't");
  }
}

TEST(World, AnEdgeSmearedIsARamp) {
  World w{40, 4, {0, 0, 0}, {panned(picture({box(-200, -9, 20, 13)}), 16)}};
  const WorldImage image = draw_layers(w);
  for (int i = 13; i < 27; ++i) near(image, i, 1, (28 - (i + 0.5)) / 16, "a ramp");
}

TEST(World, LightAddedInALayer) {
  auto p = picture({box(-9, -9, 9, 9), box(-9, -9, 9, 9)});
  p->draws[0].paint.color = {0.5, 0, 0, 1};
  p->draws[0].alpha = 0.5;
  p->draws[1].paint.color = {0.4, 0.4, 0.4, 1};
  Group plus;
  plus.blend = Blend::Plus;
  p->groups.push_back(plus);
  p->draws[1].group = 1;
  // c = (0.65, 0.4, 0.4) over an alpha of 0.5.
  const double red = 0.5 * 1 + decoded(0.65) - decoded(0.5), green = 0.5 * decoded(0.8);
  for (double blur : {0.0, 5.0}) {
    World w{4, 4, {0, 0, 0}, {still(p, blur)}};
    const WorldImage image = draw_layers(w);
    near(image, 1, 1, red, "red");
    EXPECT_NEAR(image.light[4 * 3 * 1 + 3 + 1], green, 1e-6);
  }
}

}  // namespace
}  // namespace palladion::reference
