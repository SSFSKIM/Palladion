// What polished things mirror of those about them, through the frame loop: where a mirror shows a thing stands the picture of
// that thing drawn there; with nothing in the way nothing changes; few rays come out as many do; and a frame is the same
// bytes whoever draws it.
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numbers>

#include "room.h"

namespace palladion::render::sky::test {
namespace {
const std::string kMany = mirror_group(kMirrorQualities[3]);

TEST(MirrorGpu, AMirrorShowsAThingAsItStandsBehindIt) {
  PLD_MIRROR_OPEN(dev);
  Room room, behind;
  room.floor(.02), room.block({-.8, -.1, 0}, {.6, .3, .3}, {0, 0, 0}, 0, 1, kGlow);
  behind.block({-.8, 2 * Room::kFloor + .1, 0}, {.6, .3, .3}, {0, 0, 0}, 0, 1, kGlow);
  const auto shown = room.open(), there = behind.open();
  ASSERT_TRUE(shown && there);
  const Picture got = picture(*dev, shown), want = picture(*dev, there);
  ASSERT_EQ(got.size(), std::size_t(kWide) * kHigh * 4);
  ASSERT_EQ(want.size(), got.size());
  const auto red = [&](std::size_t x, std::size_t y) { const auto* p = &want[4 * (y * kWide + x)]; return p[0] > p[2] + 60; };
  std::uint32_t pixels = 0;
  int worst = 0;
  double all = 0;
  for (std::size_t y = 2; y + 2 < kHigh; ++y)
    for (std::size_t x = 2; x + 2 < kWide; ++x) {
      bool inside = true;
      for (int j = -2; j <= 2; ++j)
        for (int i = -2; i <= 2; ++i) inside = inside && red(x + std::size_t(i), y + std::size_t(j));
      if (!inside) continue;
      ++pixels;
      for (std::size_t c = 0; c < 3; ++c) {
        const int off = std::abs(int(got[4 * (y * kWide + x) + c]) - int(want[4 * (y * kWide + x) + c]));
        worst = std::max(worst, off), all += off / 3.;
      }
    }
  std::printf("[mirror] %u pixels of the thing, %.2f codes apart, %d at worst\n", pixels, all / pixels, worst);
  EXPECT_GT(pixels, 300u);
  EXPECT_LE(all / pixels, 1.5);
  EXPECT_LE(worst, 25) << "a ray far out on the lobe passes the thing now and then";
  EXPECT_TRUE(tk::noErrors(*dev));
}

// How far `got` is from `want` where `want` has an edge: a pixel that differs from one of the four about it.
struct Apart {
  double codes = 0;
  int worst = 0;
  std::uint32_t pixels = 0;
};
Apart at_edges(const Picture& got, const Picture& want) {
  Apart o;
  const auto of = [](const Picture& p, std::size_t x, std::size_t y, std::size_t c) { return int(p[4 * (y * kWide + x) + c]); };
  for (std::size_t y = 1; y + 1 < kHigh; ++y)
    for (std::size_t x = 1; x + 1 < kWide; ++x) {
      int step = 0, off = 0;
      for (std::size_t c = 0; c < 3; ++c) {
        const int w = of(want, x, y, c);
        for (const int other : {of(want, x - 1, y, c), of(want, x + 1, y, c), of(want, x, y - 1, c), of(want, x, y + 1, c)}) step = std::max(step, std::abs(other - w));
        off = std::max(off, std::abs(of(got, x, y, c) - w));
      }
      if (step < 30) continue;
      ++o.pixels, o.codes += double(off) * off, o.worst = std::max(o.worst, off);
    }
  o.codes = std::sqrt(o.codes / std::max(o.pixels, 1u));
  return o;
}

constexpr std::size_t kAbove = std::size_t(kWide) * (kHigh * 3 / 5) * 4;  // what of the picture isn't floor

// Rays thrown one by one would draw it in dots.
TEST(MirrorGpu, AnEdgeInAFlatMirrorIsAsCleanAsOneSeenStraight) {
  PLD_MIRROR_OPEN(dev);
  Room room(false), behind(false);
  room.grey(), behind.grey();
  room.floor(.02), room.block({-.8, -.1, 0}, {.6, .3, .3}, {0, 0, 0}, 0, 1, kGlow);
  behind.block({-.8, 2 * Room::kFloor + .1, 0}, {.6, .3, .3}, {0, 0, 0}, 0, 1, kGlow);
  const auto shown = room.open(), there = behind.open();
  ASSERT_TRUE(shown && there);
  Picture got = picture(*dev, shown), want = picture(*dev, there);
  ASSERT_EQ(got.size(), std::size_t(kWide) * kHigh * 4);
  ASSERT_EQ(want.size(), got.size());
  for (Picture* p : {&got, &want}) std::fill_n(p->begin(), kAbove, 0);
  const Apart is = at_edges(got, want);
  std::printf("[mirror] at the edges of a thing: %u pixels, %.2f codes apart, %d at worst\n", is.pixels, is.codes, is.worst);
  EXPECT_GT(is.pixels, 60u);
  EXPECT_LE(is.codes, 12.);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A mirror shows a pane, by its own light and by what is seen through it, as the pane is seen.
TEST(MirrorGpu, AMirrorShowsAPaneAndWhatIsBehindIt) {
  PLD_MIRROR_OPEN(dev);
  Room room(false), behind(false);
  room.grey(), behind.grey();
  room.floor(.02);
  for (const auto& [to, up] : {std::pair{&room, -.1}, std::pair{&behind, 2 * Room::kFloor + .1}}) {
    const auto pane = to->block({-.6, up, .4}, {.5, .3, .02}, {0, 0, 0}, 0, 1, {.05, .3, .5});
    to->base(pane, P::Opacity, constant({.5}));
    to->block({-.3, up, -.6}, {.5, .2, .1}, {0, 0, 0}, 0, 1, kGlow);
  }
  const auto shown = room.open(), there = behind.open();
  ASSERT_TRUE(shown && there);
  Picture got = picture(*dev, shown), want = picture(*dev, there);
  ASSERT_EQ(got.size(), std::size_t(kWide) * kHigh * 4);
  ASSERT_EQ(want.size(), got.size());
  // By what shows there: the pane alone, the pane before the block, the block alone.
  struct Kind {
    std::uint32_t pixels = 0;
    std::array<double, 3> off{};
  };
  std::map<std::array<int, 3>, Kind> kinds;
  for (std::size_t k = kAbove; k < want.size(); k += 4) {
    const std::array<int, 3> w{want[k], want[k + 1], want[k + 2]};
    auto& kind = kinds[w];
    ++kind.pixels;
    for (std::size_t c = 0; c < 3; ++c) kind.off[c] += int(got[k + c]) - w[c];
  }
  std::uint32_t seen = 0;
  for (const auto& [w, kind] : kinds) {
    if (kind.pixels < 100 || w[0] == w[2]) continue;
    ++seen;
    std::printf("[mirror] %3d %3d %3d on %u pixels: off by", w[0], w[1], w[2], kind.pixels);
    for (const double off : kind.off) {
      std::printf(" %.2f", off / kind.pixels);
      EXPECT_LE(std::abs(off / kind.pixels), 2.);
    }
    std::printf("\n");
  }
  EXPECT_GE(seen, 3u);
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(MirrorGpu, EachCopyIsMirroredWithItsOwnLook) {
  PLD_MIRROR_OPEN(dev);
  Room things, copies;
  things.floor(.05), things.three(false), copies.floor(.05), copies.three(true);
  const auto as_things = things.open(), as_copies = copies.open();
  ASSERT_TRUE(as_things && as_copies);
  const Picture want = picture(*dev, as_things), got = picture(*dev, as_copies);
  ASSERT_EQ(got.size(), std::size_t(kWide) * kHigh * 4);
  ASSERT_EQ(want.size(), got.size());
  double all = 0;
  int worst = 0;
  for (std::size_t k = 0; k < got.size(); ++k) {
    const int off = std::abs(int(got[k]) - int(want[k]));
    worst = std::max(worst, off), all += off;
  }
  std::printf("[mirror] copies beside things: %.4f codes apart, %d at worst\n", all / double(got.size()), worst);
  EXPECT_LT(all / double(got.size()), .05);
  EXPECT_LE(worst, 24) << "a ray at the edge of a thing goes past it in one of the two";
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(MirrorGpu, WithNothingInTheWayTheRaysChangeNothing) {
  PLD_MIRROR_OPEN(dev);
  Room room;
  room.floor(.2);
  const auto scene = room.open();
  ASSERT_TRUE(scene);
  const Picture few = picture(*dev, scene);
  EXPECT_FALSE(few.empty());
  EXPECT_EQ(few, picture(*dev, scene, kMany));
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Where nothing stands in the way, a polished floor shows the sky's picture as it stands beneath it, turned upside down.
TEST(MirrorGpu, AMirrorShowsTheSkysPicture) {
  PLD_MIRROR_OPEN(dev);
  const auto of = [](V d) { return V{.35 + .25 * d[0], .35 + .2 * std::sin(6 * d[1] + 2 * d[0]), .35 + .25 * d[2]}; };
  Room room(false), behind(false);
  room.floor(.02), room.sky(of);
  behind.block({0, 0, 20}, {.1, .1, .1}, {1, 1, 1}, 0, 1), behind.sky([&](V d) { return of({d[0], -d[1], d[2]}); });
  const auto shown = room.open(), there = behind.open();
  ASSERT_TRUE(shown && there);
  const Picture got = picture(*dev, shown), want = picture(*dev, there);
  ASSERT_EQ(got.size(), std::size_t(kWide) * kHigh * 4);
  ASSERT_EQ(want.size(), got.size());
  double all = 0;
  int worst = 0;
  std::uint32_t pixels = 0;
  std::array<int, 2> range{255, 0};
  for (std::size_t y = kHigh * 3 / 4; y < kHigh; ++y)
    for (std::size_t x = kWide / 4; x < kWide * 3 / 4; ++x, ++pixels)
      for (std::size_t c = 0; c < 3; ++c) {
        const int g = got[4 * (y * kWide + x) + c], w = want[4 * (y * kWide + x) + c];
        worst = std::max(worst, std::abs(g - w)), all += std::abs(g - w) / 3., range = {std::min(range[0], w), std::max(range[1], w)};
      }
  std::printf("[mirror] the sky's picture: %.2f codes apart, %d at worst, of codes %d to %d\n", all / pixels, worst, range[0], range[1]);
  EXPECT_GT(range[1] - range[0], 40);
  EXPECT_LE(all / pixels, 1.);
  EXPECT_LE(worst, 4);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// And a dull one shows it blurred, by few rays as by many, though a window in it is much brighter than what is about it.
TEST(MirrorGpu, FewRaysShowASkysPictureAsManyDo) {
  PLD_MIRROR_OPEN(dev);
  for (const double rough : {.1, .3, .6}) {
    Room room(false);
    room.floor(rough), room.block({1, .1, .5}, {.4, .6, .4}, {.1, .3, .6}, 0, .3);
    room.sky([](V d) { return d[1] > .2 && std::abs(d[0]) < .3 && std::abs(d[2]) < .3 ? V{6, 5.5, 5} : V{.2, .25, .3}; });
    const auto scene = room.open();
    ASSERT_TRUE(scene);
    const Picture many = picture(*dev, scene, kMany), few = picture(*dev, scene);
    ASSERT_EQ(few.size(), std::size_t(kWide) * kHigh * 4);
    double all = 0;
    int worst = 0;
    for (std::size_t k = 0; k < few.size(); ++k) all += std::pow(double(few[k]) - many[k], 2), worst = std::max(worst, std::abs(int(few[k]) - many[k]));
    std::printf("[mirror] a sky's picture, roughness %.1f: %.2f codes, %d at worst\n", rough, std::sqrt(all / double(few.size())), worst);
    EXPECT_LE(std::sqrt(all / double(few.size())), 1.5);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A dull mirror of a bright thing and a dark one, on which a lamp's shadow lies.
TEST(MirrorGpu, FewRaysShowWhatManyDo) {
  PLD_MIRROR_OPEN(dev);
  Room room;
  room.floor(.3), room.block({-1, .1, 0}, {.5, .4, .4}, {0, 0, 0}, 0, 1, kGlow), room.block({1, .1, .5}, {.4, .6, .4}, {.1, .3, .6}, 0, .3), room.block({0, .4, -2}, {.3, .9, .3}, {.9, .7, .3}, 1, .2);
  room.base(room.light(), P::Illuminance, constant({1}));
  const auto scene = room.open();
  ASSERT_TRUE(scene);
  const Picture many = picture(*dev, scene, kMany);
  ASSERT_FALSE(many.empty());
  // Grain that is as fine as a pixel, and what is left of it over 8 x 8, where it would be a patch.
  const auto off = [&](const Picture& p) {
    double fine = 0, patch = 0, worst = 0;
    std::size_t at_x = 0, at_y = 0;
    std::uint32_t blocks = 0;
    for (std::size_t y = 0; y + 8 <= kHigh; y += 8)
      for (std::size_t x = 0; x + 8 <= kWide; x += 8) {
        double sum[3]{};
        for (std::size_t j = 0; j < 8; ++j)
          for (std::size_t i = 0; i < 8; ++i)
            for (std::size_t c = 0; c < 3; ++c) {
              const std::size_t at = 4 * ((y + j) * kWide + x + i) + c;
              const double e = double(p[at]) - many[at];
              sum[c] += e, fine += e * e;
            }
        for (const double s : sum) {
          patch += s * s / 4096;
          if (std::abs(s) / 64 > worst) worst = std::abs(s) / 64, at_x = x, at_y = y;
        }
        ++blocks;
      }
    return std::array{std::sqrt(fine / (192. * blocks)), std::sqrt(patch / (3. * blocks)), worst, double(at_x), double(at_y)};
  };
  for (const auto& [how, quality, fine, patch, worst] : {std::tuple{"a film's", 0, 1.3, .8, 10.}, {"a still picture's", 1, 1.3, .8, 10.}, {"a quick look's", 2, 1.5, 1., 12.}}) {
    const auto [f, p, w, x, y] = off(picture(*dev, scene, mirror_group(kMirrorQualities[quality])));
    std::printf("[mirror] %-18s %.2f codes by the pixel, %.2f by 8 x 8, %.2f at worst at %.0f, %.0f\n", how, f, p, w, x, y);
    EXPECT_LE(f, fine) << how;
    EXPECT_LE(p, patch) << how;
    EXPECT_LE(w, worst) << how;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Of a larger picture one place in several pixels sends rays, and those between take theirs of the places about them. Where a thing
// stands on what mirrors it, some of those have met it close by and some have met nothing: no place's own pixel stands out for that.
TEST(MirrorGpu, NoPixelStandsOutFromAllAboutIt) {
  PLD_MIRROR_OPEN(dev);
  Room room;
  room.floor(.22);
  for (int k = 0; k < 5; ++k) room.block({-2. + k, Room::kFloor + .15, .6 * (k % 2)}, {.12, .15, .12}, {.02, .02, .02}, 0, .9);
  const auto scene = room.open();
  ASSERT_TRUE(scene);
  constexpr std::uint32_t kWider = 1440, kHigher = 810;
  const Picture p = picture(*dev, scene, {}, kWider, kHigher);
  ASSERT_EQ(p.size(), std::size_t(kWider) * kHigher * 4);
  const auto grey = [&](std::size_t x, std::size_t y) { const auto* q = &p[4 * (y * kWider + x)]; return int(q[0]) + q[1] + q[2]; };
  std::uint32_t dots = 0;
  for (std::size_t y = 1; y + 1 < kHigher; ++y)
    for (std::size_t x = 1; x + 1 < kWider; ++x) {
      int least = 999, most = -999;
      for (int k = 0; k < 9; ++k)
        if (k != 4) {
          const int by = grey(x + std::size_t(k % 3) - 1, y + std::size_t(k / 3) - 1) - grey(x, y);
          least = std::min(least, by), most = std::max(most, by);
        }
      dots += least > 24 || most < -24;  // eight codes a channel
    }
  std::printf("[mirror] %u pixels stand out from all eight about them\n", dots);
  EXPECT_LE(dots, 3u);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Every pixel shows something polished, and those at an edge two or more of them, each with rays of its own: more than one surface a
// pixel. A metal; and what has nothing matte, as water has not.
TEST(MirrorGpu, AFrameFullOfPolishedThingsIsDrawn) {
  PLD_MIRROR_OPEN(dev);
  for (const bool metal : {true, false}) {
    const V colour = metal ? V{.9, .8, .6} : V{0, 0, 0};
    Room room;
    room.block({0, 0, 0}, {40, 40, .1}, colour, metal, .03);
    for (int k = 0; k < 15; ++k) room.block({-2. + k % 5, -1. + k / 5, .5 + .1 * (k % 3)}, {.3, .3, .3}, colour, metal, .03);
    const auto scene = room.open();
    ASSERT_TRUE(scene);
    EXPECT_EQ(picture(*dev, scene).size(), std::size_t(kWide) * kHigh * 4) << (metal ? "metal" : "nothing matte");
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(MirrorGpu, TheSameBytesWhoeverDraws) {
  PLD_MIRROR_OPEN(dev);
  Room room;
  room.floor(.25);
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
