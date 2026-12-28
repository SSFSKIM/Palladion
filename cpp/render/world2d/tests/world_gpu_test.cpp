// Layers in the world on a GPU, against what they are by hand and against the CPU's reference (the design's "What shows that
// it is right"): small frames of plain shapes, whose numbers a reader can check. Drawings, clips and times: pld-world2d.
#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

#include "world_judge.h"

namespace palladion::render::world2d::test {
namespace {

constexpr double kPi = std::numbers::pi;
constexpr int kWide = 320, kHigh = 180;
constexpr double kPx = 8. / kHigh;  // a pixel, units
const Affine2d kHome{1, 0, 0, 1, 0, 0};
const Vec4 kNight{.05f, .06f, .1f, 1};

struct World2dGpu : ::testing::Test {
  static inline std::unique_ptr<Stage> stage;
  void SetUp() override {
    if (!stage) {
      try {
        stage = std::make_unique<Stage>(32);
      } catch (const std::exception& e) {
        if (gpu::testkit::required()) FAIL() << e.what();
        GTEST_SKIP() << e.what();
      }
    }
    PLD_GPU_COMPARES_KERNEL_BYTES(*stage->device);
    stage->forget();
  }
  static void TearDownTestSuite() { stage.reset(); }
  void TearDown() override {
    if (stage) EXPECT_TRUE(gpu::testkit::noErrors(*stage->device));
  }
  static Picture drawn(const Frame& f) { return stage->draw(f, kWide, kHigh); }
  /// Within so many codes of the reference: the mean, and the 99.9th percentile.
  static void near(const std::string& what, const Frame& f, double mean, double high) {
    const Off o = apart(drawn(f), reference(*stage, *f, kWide, kHigh));
    std::printf("%-44s mean %6.3f  99.9%% %6.2f  most %6.1f  contrast %.3f\n", what.c_str(), o.mean, o.high, o.most, o.contrast);
    EXPECT_LE(o.mean, mean) << what;
    EXPECT_LE(o.high, high) << what;
  }
};
Content one(Draw2 d) { return scene::make_picture_content({std::move(d)}); }
std::vector<Affine2d> pan(double x, double y = 0) {  // px over the shutter
  std::vector<Affine2d> m;
  for (const double t : {-.5, 0., .5}) m.push_back({1, 0, 0, 1, x * t * kPx, y * t * kPx});
  return m;
}
Draw2 adds(Draw2 d) {
  d.blend = schema::BlendMode::Plus;
  return d;
}

TEST_F(World2dGpu, ALampSeventyTimesWhiteKeepsItsLightAndGetsItsRadius) {
  const double r = 1.5;  // px
  for (const double across : {6., 13., 40.}) {
    auto lamp = standing(one(round(0, 0, float(r * kPx), {1, 1, 1, 1})), {kHome}, 12, float(across * kPx));
    lamp.brightness = 70;
    const Picture p = drawn(world({lamp}));
    double sum = 0, within = 0, spread = 0;
    for (int y = 0; y < kHigh; ++y)
      for (int x = 0; x < kWide; ++x) {
        const double v = double(p(x, y)[1]), at = std::hypot(x + .5 - kWide / 2., y + .5 - kHigh / 2.);
        sum += v, spread += v * at * at;
        if (at < across / 2 + r + 2) within += v;
      }
    const double light = 70 * 24 * r * r * std::sin(2 * kPi / 48);  // a polygon of 48 corners
    EXPECT_NEAR(sum, light, .02 * light) << across;
    EXPECT_NEAR(within, sum, .01 * sum) << "next to nothing outside a disc of " << across;
    // A disc's mean square is half its radius's, and that of the lamp's own adds to it.
    EXPECT_NEAR(std::sqrt(2 * spread / sum), std::hypot(across / 2, r), .02 * across / 2 + .1) << across;
    // Flat within, where neither the lamp's size nor the copy's cells reach the edge.
    const double flat = light / (kPi * across * across / 4);
    if (across > 10)
      for (const double at : {0., .5}) EXPECT_NEAR(double(p(int(kWide / 2. + at * across / 2), kHigh / 2)[1]), flat, .07 * flat) << across << ", " << at << " of the way out";
  }
}

// What lies behind a copy's cells (world_layout.h, COPY_WORD_ROWS) reaches no pixel.
TEST_F(World2dGpu, AFlatColourThroughTheLensIsThatColourInEveryPixel) {
  for (const auto& [color, bright] : {std::pair{Vec4{.004f, .003f, .005f, 1}, 1.f}, {Vec4{.31f, .57f, .73f, 1}, 1.f}, {Vec4{1, .9f, .8f, 1}, 12.f}, {Vec4{.2f, .7f, .4f, .37f}, 1.f}})
    for (const bool moves : {false, true}) {
      auto l = standing(one(box(-19, -12, 19, 12, color)), moves ? pan(14, 3) : std::vector<Affine2d>{kHome}, 20, float(20 * kPx));
      const auto lit = [&](float blur) {
        l.blur = blur, l.brightness = bright;
        return drawn(world({l}, {.3f, .3f, .3f}));
      };
      const Picture soft = lit(float(20 * kPx)), sharp = lit(0);
      const auto want = sharp(kWide / 2, kHigh / 2);
      double off = 0;
      for (int y = 0; y < kHigh; ++y)
        for (int x = 0; x < kWide; ++x)
          for (std::size_t k = 0; k < 3; ++k) off = std::max(off, std::fabs(double(soft(x, y)[k]) / double(want[k]) - 1));
      EXPECT_LE(off, 2.01 / 1024) << color[1] << " times " << bright << (moves ? ", moving" : "") << ": two of a half's last places at most";
    }
}

TEST_F(World2dGpu, AStraightEdgeOutOfFocusIsTheDiscsPartBeyondIt) {
  for (const double across : {3., 10., 48.}) {
    const Picture p = drawn(world({standing(one(box(-9, -6, 0, 6, {1, 1, 1, 1})), {kHome}, 20, float(across * kPx))}));
    for (int x = kWide / 2 - int(across / 2) - 3; x < kWide / 2 + int(across / 2) + 3; ++x) {
      const double t = std::clamp((x + .5 - kWide / 2.) / (across / 2), -1., 1.);
      const double lit = (std::acos(t) - t * std::sqrt(1 - t * t)) / kPi;
      EXPECT_NEAR(double(p(x, kHigh / 2)[0]), lit, across < 5 ? .03 : .012) << across << " px, at " << x - kWide / 2;
    }
  }
}

TEST_F(World2dGpu, WhatLetsHalfThroughIsTheMeanOfLight) {
  const auto whole = one(box(-9, -6, 9, 6, {1, 1, 1, .5f}));
  const double behind = double(decoded(.4f));
  for (const float blur : {0.f, float(20 * kPx)}) {
    auto l = standing(whole, {kHome}, 20, blur);
    l.opacity = .5f, l.brightness = 3;
    const Picture p = drawn(world({l}, {.4f, .4f, .4f}));
    EXPECT_NEAR(double(p(kWide / 2, kHigh / 2)[1]), .25 * 3 + .75 * behind, 2e-3) << blur;
  }
}

TEST_F(World2dGpu, WhatADrawAddsIsLight) {
  // Alone, and on half a cover of red.
  const auto alone = one(adds(box(-3, -2, 3, 2, {.5f, .2f, 0, 1})));
  const auto on = scene::make_picture_content({box(-3, -2, 3, 2, {.6f, 0, 0, .5f}), adds(box(-3, -2, 3, 2, {.4f, .4f, 0, 1}))});
  const double grey = double(decoded(.3f));
  for (const bool kept : {true, false}) {
    for (const float blur : {0.f, float(10 * kPx)}) {
      const auto at = [&](const Content& c) {
        const Picture p = drawn(world({kept ? standing(c, {kHome}, 20, blur) : changing(c, {kHome}, blur)}, {.3f, .3f, .3f}));
        return std::array<double, 3>{double(p(kWide / 2, kHigh / 2)[0]), double(p(kWide / 2, kHigh / 2)[1]), double(p(kWide / 2, kHigh / 2)[2])};
      };
      const auto a = at(alone), b = at(on);
      EXPECT_NEAR(a[0], double(decoded(.5f)) + grey, 2e-3) << kept << blur;
      EXPECT_NEAR(a[2], grey, 1e-3);
      EXPECT_NEAR(b[0], .5 + double(decoded(.7f)) - double(decoded(.5f)) + .5 * grey, 2e-3) << kept << blur;
      EXPECT_NEAR(b[1], .5 * double(decoded(.8f)) + .5 * grey, 2e-3) << kept << blur;
    }
  }
  near("a glow, sharp", world({changing(alone, {kHome})}, {.3f, .3f, .3f}), .2, 1);
  near("a glow of 9 px, 14 px", world({standing(on, pan(14, 3), 20, float(9 * kPx))}, {.3f, .3f, .3f}), 1, 6);
}

// Such a layer is drawn for the frame, never kept (scene::may_pass_white).
TEST_F(World2dGpu, WhatShinesInsideALayerGoesAboveWhite) {
  const auto on = [](float brightness) {
    auto glow = adds(box(-3, -2, 3, 2, {.6f, .4f, .1f, 1}));
    glow.brightness = brightness;
    return scene::make_picture_content({box(-3, -2, 3, 2, {.8f, .7f, .3f, 1}), glow});
  };
  auto lamp = box(-3, -2, 3, 2, {1, .5f, 0, .5f});
  lamp.brightness = 40;
  auto screens = lamp;
  screens.blend = schema::BlendMode::Screen, screens.color[3] = 1;
  const auto coded = [](double light) { return light <= .0031308 ? 12.92 * light : 1.055 * std::pow(light, 1 / 2.4) - .055; };
  const double f = coded(40), over = f - 1;  // what the lamp's red has beyond white, encoded
  const auto lit = [](double c) { return double(decoded(float(c))); };
  for (const float blur : {0.f, float(10 * kPx)}) {
    const auto at = [&](const Content& c, const char* what, const std::array<double, 3>& want) {
      const Picture p = drawn(world({changing(c, {kHome}, blur)}, {.3f, .3f, .3f}));
      for (std::size_t k = 0; k < 3; ++k) EXPECT_NEAR(double(p(kWide / 2, kHigh / 2)[k]), want[k], 5e-3 * std::max(1., want[k])) << what << ", " << blur << ", channel " << k;
    };
    // On a whole cover both parts of the rule for what adds come to one: the sum's light.
    at(on(1), "a glow", {lit(1.4), lit(1.1), lit(.4)});
    // Its brightness is a factor on its encoded colour.
    at(on(.25f), "a glow at a quarter", {lit(.8 + .6 * coded(.25)), lit(.7 + .4 * coded(.25)), lit(.3 + .1 * coded(.25))});
    at(one(lamp), "a lamp, half through", {.5 * 40 + .5 * lit(.3), .5 * lit(.5 * f) + .5 * lit(.3), .5 * lit(.3)});
    // Two of them, one by Screen: up to white the mode's own, and beyond it both.
    auto whole = lamp;
    whole.color[3] = 1;
    at(scene::make_picture_content({whole, screens}), "two lamps by Screen", {lit(1 + 2 * over), lit(1 + 2 * (.5 * f - 1)), 0});
  }
}

TEST_F(World2dGpu, LayersLieOnOneAnotherAsTheReferenceHasIt) {
  const float px = float(kPx);
  const auto ground = drawing(3, 9, 6, px, true, 40), marks = drawing(4, 7, 4, px, false, 40);
  const auto shade = one(round(.4f, .2f, 2.6f, {.3f, .5f, .9f, .8f})), glow = one(round(-1.5f, -.5f, 1.4f, {1, .7f, .2f, 1}));
  // Still and drawn for the frame: within a code.
  near("drawn, still", world({changing(ground, {kHome}), changing(marks, {kHome})}, {1, 1, 1}), .2, 1);
  for (const bool moves : {false, true})
    for (const float blur : {0.f, 6 * px}) {
      auto a = standing(ground, {kHome}), b = standing(shade, moves ? pan(12, 4) : pan(0), 16, blur), c = standing(glow, moves ? pan(-22, 0) : pan(0), 12, blur);
      auto d = standing(marks, moves ? pan(25, 2) : pan(0), 9, blur);
      b.blend = schema::BlendMode::Multiply, b.opacity = .8f;
      c.blend = schema::BlendMode::Plus, c.brightness = 2.5f;
      d.opacity = .9f;
      near(std::string("normal, times, plus") + (moves ? ", moving" : "") + (blur > 0 ? ", out of focus" : ""), world({a, b, c, d}, {1, 1, 1}), 2, 12);
    }
}

// A camera that travels towards a layer shows it many times as large as it was laid out: what the lens blurs of it is as
// fine there as the sharp picture is. What is left is a code's worth of light at the hard edges of ink on ink, a pixel wide:
// a kept picture's cell on one is their mean as codes and not as light, there as at rest, where it comes to as much
// (`pld-world2d check 270 disc`). With cells as coarse as at rest it would be steps five pixels wide.
TEST_F(World2dGpu, ALayerComesNearAndIsBlurredFromFinerCells) {
  const auto marks = drawing(4, 7, 4, float(kPx), false, 40);
  for (const double w : {1.6, 3., 7.}) near("5 times as large, " + std::to_string(w).substr(0, 3) + " px", world({standing(marks, {{5, 0, 0, 5, .3, .2}}, 20, float(w * kPx))}, {1, 1, 1}), .2, 13);
}

TEST_F(World2dGpu, AWayLongerThanTheFrameIsItsMean) {
  const auto ground = drawing(7, 24, 6, float(kPx), true, 400);
  const Frame f = world({standing(ground, pan(300))});
  const Picture p = drawn(f), by_hand = reference(*stage, *f, kWide, kHigh, {.instants = 600});
  const Off o = apart(p, by_hand);
  std::printf("a way of 300 px: mean %.3f  99.9%% %.2f  most %.1f\n", o.mean, o.high, o.most);
  EXPECT_LE(o.mean, 1.5);
  // No tile differs from the next: across their borders the picture goes on as it does within them.
  double border = 0, within = 0;
  for (int y = 0; y < kHigh; ++y)
    for (int x = 1; x < kWide; ++x) (x % 16 ? within : border) += std::fabs(double(encoded(p(x, y)[1]) - encoded(p(x - 1, y)[1])) - double(encoded(by_hand(x, y)[1]) - encoded(by_hand(x - 1, y)[1])));
  EXPECT_LE(border * 15, 1.5 * within + .02 * kHigh * 15);
}

TEST_F(World2dGpu, PiecesThatMeetAndMoveTogetherLetNoMoreThroughThanAtRest) {
  // On white. Where they meet inside a pixel each covers a part of it by itself, as edges in any overlay: that shows, and
  // spreads over the way as at each instant. Averaged each alone, up to a quarter of the white would show on all of the way.
  const auto left = one(box(-9, -6, .31f, 6, kNight)), right = one(box(.31f, -6, 9, 6, kNight));
  for (const double v : {2., 12., 40.}) {
    const Frame f = world({standing(left, pan(v)), standing(right, pan(v))}, {1, 1, 1});
    const Picture p = drawn(f), by_hand = reference(*stage, *f, kWide, kHigh);
    double through = 0, there = 0;  // of white's light, along a row
    for (int x = 60; x < kWide - 60; ++x) {
      const double got = double(p(x, kHigh / 2)[1]), want = double(by_hand(x, kHigh / 2)[1]), night = double(decoded(kNight[1]));
      EXPECT_LE(got, want + .025) << v << " px, at " << x;
      through += got - night, there += want - night;
    }
    EXPECT_LE(through, 1.2 * there + .01) << v << " px";
  }
}

TEST_F(World2dGpu, AnEdgeInASlowPanStandsInItsPlaceAndStaysAsSharp) {
  for (int f = 0; f < 10; f += 3) {
    const EdgeOff kept = edge_off(*stage, kWide, kHigh, .07, f, true), drawn = edge_off(*stage, kWide, kHigh, .07, f, false);
    EXPECT_LE(std::fabs(kept.place), .01) << f;
    EXPECT_LE(kept.most, .1) << f;
    EXPECT_LE(std::fabs(drawn.place), .001) << f;
    EXPECT_LE(drawn.most, .004) << f;
  }
}

// Where layers go otherwise from one another a pixel holds what each part of the shutter lets through: more than white behind
// one that multiplies brightly, and all of it where five of those show nothing.
TEST_F(World2dGpu, WhatMultipliesBrightlyKeepsWhatIsBehindItWhereItIsnt) {
  std::vector<scene::SeenLayer> stack;
  for (int i = 0; i < 5; ++i) {
    const float x = float((3 * i - 6) * kPx);
    stack.push_back(standing(one(box(x, -.5f, x + float(kPx), .5f, {1, 1, 1, 1})), pan(.7 + .2 * i, .4 - .2 * i), 20 - float(i)));
    stack.back().blend = schema::BlendMode::Multiply, stack.back().brightness = 16;
  }
  auto half = standing(one(box(-2, -2, 2, 2, {1, 1, 1, 1})), pan(9), 12), mark = standing(one(box(-.2f, -2, .2f, 2, kNight)), pan(-7, 2), 9);
  half.blend = schema::BlendMode::Multiply, half.opacity = .5f, half.brightness = 4;
  for (const auto& [what, f] : {std::pair{"five of 16 times", world(stack, {.4f, .4f, .4f})}, {"half of 4 times", world({half, mark}, {.4f, .4f, .4f})}}) {
    const Picture p = drawn(f), by_hand = reference(*stage, *f, kWide, kHigh, {.instants = 256});
    const double behind = double(decoded(.4f));
    double least = 1, sum = 0, there = 0;  // of what is behind, where nothing lies before it
    for (int y = 0; y < kHigh; ++y)
      for (int x = 0; x < kWide; ++x) {
        const double got = double(p(x, y)[1]), want = double(by_hand(x, y)[1]);
        sum += got, there += want;
        if (std::fabs(want / behind - 1) < 1e-3) least = std::min(least, got / behind);
      }
    std::printf("%s: %.4f of all light, at least %.3f of what is behind\n", what, sum / there, least);
    EXPECT_NEAR(sum, there, .003 * there) << what;
    EXPECT_GE(least, .97) << what;
  }
}

// The pixels of a tile about which a layer turns go far though its middle stands still.
TEST_F(World2dGpu, AboutAPivotEachPixelIsReadAsFarAsItGoes) {
  const double x = (168 - kWide / 2.) * kPx, y = (kHigh / 2. - 88) * kPx;  // the middle of a tile
  std::vector<Affine2d> turn;
  for (const double t : {-.45, 0., .45}) turn.push_back({std::cos(t), std::sin(t), -std::sin(t), std::cos(t), x - std::cos(t) * x + std::sin(t) * y, y - std::sin(t) * x - std::cos(t) * y});
  std::vector<Draw2> rays;
  for (int i = 0; i < 4; ++i) rays.push_back(line(float(x), float(y), float(x + 40 * kPx * std::cos(1.6 * i + .7)), float(y + 40 * kPx * std::sin(1.6 * i + .7)), float(1.2 * kPx), kNight));
  const Frame f = world({standing(scene::make_picture_content(std::move(rays)), turn)}, {1, 1, 1});
  const Picture p = drawn(f), by_hand = stage->draw(f, kWide, kHigh, true);  // every pixel by itself, at 32 instants
  double most = 0;
  for (int v = 80; v < 96; ++v)
    for (int u = 160; u < 176; ++u) most = std::max(most, std::fabs(double(encoded(p(u, v)[1]) - encoded(by_hand(u, v)[1]))));
  std::printf("about a pivot: at most %.1f codes off\n", 255 * most);
  EXPECT_LE(255 * most, 12);
}

// Two layers that go the same way are read together, the front one's place the group's: a line out of focus behind it is
// read as densely as its own copy asks, where the front one shows nothing too.
TEST_F(World2dGpu, ANarrowLineIsWholeWhereItsNeighbourInFrontShowsNothing) {
  const auto front = one(box(-6.8f, -3.8f, -6.4f, -3.4f, kNight)), slit = one(box(-.06f, -1, .06f, 1, kNight));
  const Frame f = world({standing(slit, pan(150), 20, float(2 * kPx)), standing(front, pan(150), 20)}, {1, 1, 1});
  const Picture p = drawn(f), by_hand = reference(*stage, *f, kWide, kHigh, {.instants = 600});
  double most = 0;
  for (int u = 40; u < kWide - 40; ++u) most = std::max(most, std::fabs(double(encoded(p(u, kHigh / 2)[1]) - encoded(by_hand(u, kHigh / 2)[1]))));
  std::printf("a slit of 2.7 px over 150: at most %.1f codes off\n", 255 * most);
  EXPECT_LE(255 * most, 4);
}

TEST_F(World2dGpu, AFrameAloneIsTheFrameInSequence) {
  for (const char* name : {"smears", "leaf", "lamp"}) {
    const auto scene = scene_named(name, *stage, float(kPx));
    std::vector<std::vector<std::byte>> run;
    for (int f = 3; f < 6; ++f) run.push_back(drawn(scene(f)).raw);
    for (int f = 5; f >= 3; --f) {
      stage->forget();
      EXPECT_TRUE(drawn(scene(f)).raw == run[std::size_t(f - 3)]) << name << ", frame " << f;
    }
  }
}

TEST_F(World2dGpu, WhatIsFlatLiesOnThePictureByTheOverlaysRule) {
  // Half a cover of white and of black over a lamp nine times white and over grey: `overlay_over.slang` by hand.
  auto lamp = standing(one(box(-9, -6, 0, 6, {1, 1, 1, 1})), {kHome});
  lamp.brightness = 9;
  const Picture bare = drawn(world({lamp}, {.4f, .4f, .4f}));
  const Picture p = drawn(world({lamp}, {.4f, .4f, .4f}, {box(-9, -1, 9, 0, {1, 1, 1, .5f}), box(-9, 0, 9, 1, {0, 0, 0, .5f})}));
  for (const int x : {60, 260}) {
    const double b = double(encoded(bare(x, 20)[1]));
    EXPECT_EQ(p(x, 20)[1], bare(x, 20)[1]) << "where nothing flat lies";
    EXPECT_NEAR(double(encoded(p(x, kHigh / 2 + 9)[1])), .5 + .5 * b, 3e-3) << x;
    EXPECT_NEAR(double(encoded(p(x, kHigh / 2 - 9)[1])), .5 * b, 3e-3) << x;
  }
}

}  // namespace
}  // namespace palladion::render::world2d::test
