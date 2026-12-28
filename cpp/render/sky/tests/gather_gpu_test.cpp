// All the light but the lamps' that comes to a view's places, by a few rays each, through the frame loop: where nothing is in the way it
// is the sky's closed form; what stands near sends its colour; few rays come out as many do; and a frame is the same bytes whoever draws it.
#include "room.h"

namespace palladion::render::sky::test {
namespace {

struct Off {
  double codes = 0, mean = 0;  // RMS, and how much brighter
  int worst = 0;
};
Off off(const Picture& got, const Picture& want) {
  Off o;
  for (std::size_t k = 0; k < got.size(); ++k) {
    const int d = int(got[k]) - want[k];
    o.codes += d * d, o.mean += d, o.worst = std::max(o.worst, std::abs(d));
  }
  o.codes = std::sqrt(o.codes / double(got.size())), o.mean /= double(got.size());
  return o;
}

TEST(GatherGpu, WithNothingInTheWayItIsTheSkysClosedForm) {
  PLD_MIRROR_OPEN(dev);
  Room room;
  for (const double rough : {.55, .8, 1.}) room.block({(rough - .8) * 14, .2, 0}, {.4, .4, .4}, {.6, .5, .4}, rough == 1. ? 0 : .5, rough);
  const auto scene = room.open();
  ASSERT_TRUE(scene);
  const Off o = off(picture(*dev, scene, {}, kWide, kHigh, "1024.alone"), picture(*dev, scene));
  std::printf("[gather] beside the closed form: %.2f codes, %.2f brighter, %d at worst\n", o.codes, o.mean, o.worst);
  EXPECT_LE(o.codes, 1.5);
  EXPECT_LE(std::abs(o.mean), .5);
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(GatherGpu, FewRaysShowWhatManyDo) {
  PLD_MIRROR_OPEN(dev);
  Room room;
  room.block({0, Room::kFloor - .5, 0}, {6, .5, 6}, {.8, .8, .8}, 0, .9), room.three(false);
  const auto scene = room.open();
  ASSERT_TRUE(scene);
  const Picture many = picture(*dev, scene, {}, kWide, kHigh, "1024.alone"), closed = picture(*dev, scene);
  for (const GatherQuality& q : kGatherQualities) {
    if (q.first >= 1024) continue;
    const Off o = off(picture(*dev, scene, {}, kWide, kHigh, gather_group(q)), many);
    std::printf("[gather] %s rays beside 1024: %.2f codes, %.2f brighter, %d at worst\n", gather_group(q).c_str(), o.codes, o.mean, o.worst);
    EXPECT_LE(std::abs(o.mean), .4) << gather_group(q);
    if (q.joins && q.first >= 64) EXPECT_LE(o.codes, .9) << gather_group(q);  // 1.1 where all share with those two cells away
  }
  // Under the red block, which glows, the floor is red; without rays it isn't.
  const auto red = [](const Picture& p, std::uint32_t x, std::uint32_t y) {
    double sum = 0;
    for (std::uint32_t k = 0; k < 64; ++k) {
      const std::size_t at = 4 * (std::size_t(y + k / 8) * kWide + x + k % 8);
      sum += p[at] - p[at + 2];
    }
    return sum / 64;
  };
  double most = 0;
  for (std::uint32_t y = kHigh / 2; y + 8 <= kHigh; y += 8)
    for (std::uint32_t x = 0; x + 8 <= kWide; x += 8) most = std::max(most, red(many, x, y) - red(closed, x, y));
  std::printf("[gather] the reddest floor: %.1f codes more than without\n", most);
  EXPECT_GT(most, 8);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A bare wall in a frame: across it the light hardly changes, along the frame it doesn't, and towards the frame it does. Shared so, few rays
// show it as smooth as many do; among all two cells about, 18 of these cells were off by over 6.
TEST(GatherGpu, AFramedWallIsSmooth) {
  PLD_MIRROR_OPEN(dev);
  Room room;
  room.block({0, .4, -1}, {2.6, 1.6, .1}, {.8, .8, .8}, 0, .9);
  for (const double side : {-1., 1.}) room.block({0, .4 + side * 1.4, -.86}, {2.4, .05, .05}, {.1, .06, .04}, 0, .8), room.block({side * 2.4, .4, -.86}, {.05, 1.4, .05}, {.1, .06, .04}, 0, .8);
  room.block({1.6, -.3, .6}, {.4, .3, .4}, {.8, .3, .1}, 0, 1);
  const auto scene = room.open();
  ASSERT_TRUE(scene);
  const Picture many = picture(*dev, scene, {}, kWide, kHigh, "1024.alone");
  for (const char* group : {"16", "64"}) {
    const Picture few = picture(*dev, scene, {}, kWide, kHigh, group);
    const Off o = off(few, many);
    std::size_t torn = 0;  // cells that stand out
    for (std::uint32_t y = 0; y + 4 <= kHigh; y += 4)
      for (std::uint32_t x = 0; x + 4 <= kWide; x += 4) {
        double sum = 0;
        for (std::uint32_t k = 0; k < 16; ++k) sum += few[4 * (std::size_t(y + k / 4) * kWide + x + k % 4) + 1] - many[4 * (std::size_t(y + k / 4) * kWide + x + k % 4) + 1];
        torn += std::abs(sum / 16) > 6;
      }
    std::printf("[gather] a framed wall by %s rays: %.2f codes, %d at worst, %zu cells of %u off by over 6\n", group, o.codes, o.worst, torn, kWide * kHigh / 16);
    EXPECT_LE(o.codes, .7) << group;
    EXPECT_LE(torn, 2u) << group;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// What is thinner than a cell has pixels that no place stands for. They have light of places that nearly do, or what the build measured,
// and no speck that the picture without rays hasn't.
TEST(GatherGpu, ThinThingsHaveNoSpecks) {
  PLD_MIRROR_OPEN(dev);
  Room room;
  room.block({0, Room::kFloor - .5, 0}, {6, .5, 6}, {.8, .8, .8}, 0, .9);
  room.block({0, 1.2, 2.6}, {.12, .12, .12}, {0, 0, 0}, 0, 1, {60, 40, 20});  // small and bright: of a few rays one meets it or none
  for (int k = 0; k < 24; ++k) room.rod({-2.3 + .2 * k, .1, 1.5 + .13 * (k % 3)}, .008, .7, {.7, .7, .7}, 0, .7, 8);
  const auto scene = room.open();
  ASSERT_TRUE(scene);
  const auto specks = [](const Picture& p) {
    std::size_t n = 0;
    for (std::uint32_t y = 1; y + 1 < kHigh; ++y)
      for (std::uint32_t x = 1; x + 1 < kWide; ++x) {
        int most = 0, least = 255;
        for (int k = 0; k < 9; ++k)
          if (const int v = p[4 * (std::size_t(y + k / 3 - 1) * kWide + x + k % 3 - 1) + 1]; k != 4) most = std::max(most, v), least = std::min(least, v);
        const int mine = p[4 * (std::size_t(y) * kWide + x) + 1];
        n += mine > most + 12 || mine < least - 12;
      }
    return n;
  };
  const std::size_t without = specks(picture(*dev, scene)), few = specks(picture(*dev, scene, {}, kWide, kHigh, "16")), many = specks(picture(*dev, scene, {}, kWide, kHigh, "1024.alone"));
  std::printf("[gather] specks on thin rods: %zu without rays, %zu by 16, %zu by 1024\n", without, few, many);
  EXPECT_LE(few, without + 2);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Nor do the rays that matte ground to the horizon sends to all sides find that ground.
TEST(GatherGpu, WideLandDoesNotShadeItself) {
  PLD_MIRROR_OPEN(dev);
  const OnWideLand o = on_wide_land(0, 1, {.8, .8, .8}, [&](const auto& scene) { return picture(*dev, scene, {}, kWide, kHigh, "64"); }, 8);
  std::printf("[gather] 120 km of ground: of %u pixels %u show a slab or its light, %u are another colour than on a yard\n", o.all, o.red, o.other);
  EXPECT_GT(o.red, 500u);
  EXPECT_LE(o.other, o.all / 50);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A sky that casts nothing comes to a matte floor whole, whatever stands over it; one that casts doesn't.
TEST(GatherGpu, ASkyThatCastsNothingArrivesWhole) {
  PLD_MIRROR_OPEN(dev);
  const auto floor_under = [&](bool block, bool casts) {
    Room room(false);
    const auto sky = room.light(0, S::LightKind::Sky);
    for (const P p : {P::LightColor, P::HorizonColor, P::GroundColor}) room.base(sky, p, constant({.5, .5, .5}));
    room.base(sky, P::Illuminance, constant({1})), room.pkg->composition->nodes[sky]->kind.AsLight()->casts_shadows = casts;
    room.block({0, Room::kFloor - .5, 0}, {6, .5, 6}, {.8, .8, .8}, 0, 1);
    room.block({4, 0, -3}, {.2, .2, .2}, {.9, .9, .9}, 1, .1);  // polished, so that the light from all round is asked for
    if (block) room.block({0, .3, 1}, {2, .3, 1.5}, {0, 0, 0}, 0, 1);
    const auto scene = room.open();
    if (!scene) return 0.;
    const Picture p = picture(*dev, scene, {}, kWide, kHigh, "256.alone");
    double sum = 0;
    std::uint32_t n = 0;
    for (std::size_t y = kHigh * 7 / 8; y < kHigh; ++y)
      for (std::size_t x = kWide * 3 / 8; x < kWide * 5 / 8; ++x, ++n) sum += p.at(4 * (y * kWide + x) + 1);
    return sum / n;
  };
  const double whole = floor_under(false, false), under = floor_under(true, false), shut = floor_under(true, true);
  std::printf("[gather] the floor: %.1f, with a block over it %.1f, and in its shadow %.1f\n", whole, under, shut);
  EXPECT_NEAR(under, whole, 3);
  EXPECT_LT(shut, whole - 8);
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(GatherGpu, TheSameBytesWhoeverDraws) {
  PLD_MIRROR_OPEN(dev);
  Room room;
  room.block({0, Room::kFloor - .5, 0}, {6, .5, 6}, {.8, .8, .8}, 0, .6);
  const auto mover = room.block({-1.2, .1, 0}, {.6, .5, .5}, {.7, .2, .1}, 0, .4), pane = room.block({1, .2, 1}, {.5, .6, .1}, {.3, .5, .8}, 0, .3);
  room.base(pane, P::Opacity, constant({.5}));
  const auto slide = room.frames(16);
  room.t().root = slide;
  room.tween(mover, P::Translation, slide, constant({-1.2, .1, 0}), constant({.4, .3, 1}));
  const auto scene = room.open();
  ASSERT_TRUE(scene);
  auto workers = std::make_shared<source::SceneWorkers>(scene);
  for (const bool film : {false, true}) {
    FramesAsk ask{.width = 320, .height = 180, .steps = film ? 8u : 1u, .film = film};
    ask.gather = "16";
    const std::vector<std::int64_t> frames{0, 1, 2, 3, 4, 5, 6, 7}, back(frames.rbegin(), frames.rend());
    const FramesMade all = make_frames(*dev, workers, frames, ask);
    ASSERT_EQ(all.failure, "");
    EXPECT_NE(all.bytes[0], all.bytes[7]);
    ask.workers = 1, ask.window = 1;
    const FramesMade turned = make_frames(*dev, workers, back, ask), one = make_frames(*dev, workers, {5}, ask);
    ASSERT_EQ(turned.failure + one.failure, "");
    for (std::size_t k = 0; k < frames.size(); ++k) EXPECT_EQ(turned.bytes[7 - k], all.bytes[k]) << k << (film ? " of a film" : "");
    EXPECT_EQ(one.bytes[0], all.bytes[5]);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::sky::test
