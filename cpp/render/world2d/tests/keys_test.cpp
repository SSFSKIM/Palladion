// The places from which still drawings on planes are kept (keys.h, planes.h KeptPart), without a GPU.
#include <gtest/gtest.h>

#include <random>
#include <set>

#include "palladion/render/world2d/keys.h"
#include "palladion/render/world2d/node.h"
#include "planes_scenes.h"

namespace palladion::render::world2d::test {
namespace {

using Three = std::array<double, 3>;
constexpr int kWide = 1920, kHigh = 1080;
const Rgb kStone{.75, .7, .6}, kDark{.25, .22, .3}, kRed{.8, .15, .1}, kInk{.05, .05, .08};

PlaneEye eye_at(const Three& at, const Three& toward, double roll = 0) {
  const auto dot = [](const Three& a, const Three& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
  const auto cross = [](const Three& a, const Three& b) { return Three{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; };
  const auto unit = [&](Three a) {
    const double l = std::sqrt(dot(a, a));
    for (double& v : a) v /= l;
    return a;
  };
  const Three ahead = unit(toward), right = unit(cross(ahead, std::fabs(ahead[2]) > .9 ? Three{0, 1, 0} : Three{0, 0, 1})), up = cross(right, ahead);
  PlaneEye out;
  out.at = at;
  for (std::size_t k = 0; k < 3; ++k)
    out.axes[0][k] = std::cos(roll) * right[k] + std::sin(roll) * up[k], out.axes[1][k] = std::cos(roll) * up[k] - std::sin(roll) * right[k], out.axes[2][k] = ahead[k];
  return out;
}
KeyAsk seen_from(const PlaneEye& eye, double focal, const std::array<double, 4>& box) {
  KeyAsk ask;
  for (std::size_t c = 0; c < 3; ++c) {
    const auto by = [&](std::size_t r) { return c < 2 ? eye.axes[r][c] : -(eye.axes[r][0] * eye.at[0] + eye.axes[r][1] * eye.at[1] + eye.axes[r][2] * eye.at[2]); };
    ask.to_pixels[c] = focal * by(0) + .5 * (kWide - 1) * by(2), ask.to_pixels[3 + c] = -focal * by(1) + .5 * (kHigh - 1) * by(2), ask.to_pixels[6 + c] = by(2);
  }
  ask.window = {0, 0, kWide - 1, kHigh - 1}, ask.box = box, ask.nearest = .1;
  ask.middle = ask.opens = ask.closes = eye;
  ask.focal = focal, ask.widest = std::hypot(.5 * kWide, .5 * kHigh) / focal, ask.stagger = {.3, .6, .1, 0};
  return ask;
}
Three through(const std::array<double, 9>& m, double x, double y) { return {m[0] * x + m[1] * y + m[2], m[3] * x + m[4] * y + m[5], m[6] * x + m[7] * y + m[8]}; }

// Wherever the eye stands and looks, the cells are as fine as was asked, a pixel finds its place among them, and what the frame
// sees of the drawing lies in parts that it names.
TEST(PlaneKey, EveryPixelFindsItsCells) {
  std::mt19937 random(5);
  const auto any = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(random); };
  int served = 0, asked = 0;
  for (int n = 0; n < 4000; ++n) {
    const Three at{any(-3, 3), any(-3, 3), (n % 2 ? 1 : -1) * std::exp(any(-1.5, 1.5))};
    const Three to{any(-6, 6) - at[0], any(-6, 6) - at[1], -at[2] * any(0, 1.5)};
    const KeyAsk ask = seen_from(eye_at(at, to, any(-.4, .4)), any(900, 2600), {-5, -5, 5, 5});
    const auto key = plane_key(ask);
    ++asked;
    if (!key) continue;
    ++served;
    EXPECT_GE(key->least, .9 * ask.cells);
    for (int k = 0; k < 40; ++k) {
      const double x = any(-5, 5), y = any(-5, 5);
      const Three p = through(ask.to_pixels, x, y);
      if (!(p[2] > ask.nearest)) continue;
      const double px = p[0] / p[2], py = p[1] / p[2];
      if (px < 0 || py < 0 || px > kWide - 1 || py > kHigh - 1) continue;
      const Three c = through(key->to_cells, x, y), r = through(key->read, px, py);
      ASSERT_NEAR(c[0] / c[2], r[0] / r[2], 1e-3);
      ASSERT_NEAR(c[1] / c[2], r[1] / r[2], 1e-3);
      const std::array<std::int32_t, 2> part{std::int32_t(std::floor(c[0] / c[2] / (16 * kKeyPart))), std::int32_t(std::floor(c[1] / c[2] / (16 * kKeyPart)))};
      ASSERT_TRUE(std::ranges::find(key->parts, part) != key->parts.end()) << n;
      ASSERT_TRUE(px >= key->seen[0] - 1e-6 && px <= key->seen[2] + 1e-6 && py >= key->seen[1] - 1e-6 && py <= key->seen[3] + 1e-6);
    }
  }
  EXPECT_GT(served, asked / 2);
}

// An eye that goes about a place has a few keys, and comes back to them; one that goes past it fast has none.
TEST(PlaneKey, AHoveringEyeHasFewKeysAndAFastOneNone) {
  std::set<std::array<double, 9>> keys;
  for (int k = 0; k < 240; ++k) {
    const double t = k / 24.;
    const auto key = plane_key(seen_from(eye_at({.05 * std::sin(2.1 * t), .04 * std::sin(1.7 * t), 1.5 + .05 * std::sin(1.3 * t)}, {.02 * std::sin(t), 1, -.4}), 1500, {-5, -5, 5, 9}));
    ASSERT_TRUE(key);
    keys.insert(key->to_cells);
  }
  EXPECT_LE(keys.size(), 8u);
  KeyAsk ask = seen_from(eye_at({0, 0, 1.5}, {0, 1, -.4}), 1500, {-5, -5, 5, 9});
  ASSERT_TRUE(plane_key(ask));
  ask.closes.at[0] += .1;
  EXPECT_FALSE(plane_key(ask));
}

struct Film {
  std::unique_ptr<Filmed> film;
  explicit Film(std::function<void(Town&)> make, std::uint32_t steps = 1) : film(std::make_unique<Filmed>(Scenery{"", std::move(make), 0, steps})) {}
  std::shared_ptr<const FrameWorld> at(std::int64_t frame, std::uint64_t most = std::uint64_t{1} << 30) const {
    const Frame d = kit::described(film->scene, frame, film->steps, true);
    coverage2d::LayerCells cells;
    return frame_world(*d, kWide, kHigh, film->resources(), std::shared_ptr<LayerCells>(&cells, [](auto*) {}), {}, most);
  }
};
std::set<ir::Hash> names(const FrameWorld& w) {
  std::set<ir::Hash> out;
  for (const auto& k : w.planes.kept) out.insert(k->name());
  return out;
}
void travels(Town& t, const Three& from, const Three& to) { t.s.tween(t.camera, P::Translation, t.span(0, 20), kit::constant({from[0], from[1], from[2]}), kit::constant({to[0], to[1], to[2]})); }
std::uint32_t paved(Town& t) {
  const auto floor = t.floor();
  t.flags(floor, -10, -6, 10, 34, 2, kStone, kDark);
  return floor;
}

// The frames of a travel read the same pictures, which are of the floor and of what lies still on it together.
TEST(KeptPlanes, ATravelReadsWhatWasMadeOnce) {
  const Film film([](Town& t) {
    const auto floor = paved(t), stain = t.lies(floor);
    t.box(stain, 1, 3, 4, 4, {.9, .6, .5});
    t.s.pkg->composition->nodes[stain]->blend = S::BlendMode::Multiply;
    travels(t, {0, 0, 20}, {.6, .1, 19.5});
  });
  std::set<ir::Hash> all;
  std::size_t read = 0;
  for (int f = 0; f <= 20; ++f) {
    const auto w = film.at(f);
    ASSERT_EQ(w->planes.pictures.size(), 1u);
    EXPECT_FALSE(w->planes.cards) << "nothing changes in frame " << f;
    EXPECT_EQ(w->planes.pictures[0].count(), 1u);
    EXPECT_TRUE(w->planes.pictures[0].coloured);
    const auto now = names(*w);
    EXPECT_FALSE(now.empty());
    all.insert(now.begin(), now.end()), read += now.size();
  }
  EXPECT_LT(4 * all.size(), read);
}

// A shadow that slides over a floor is no part of its picture, and is drawn; one on a floor that goes with it is, by itself.
TEST(KeptPlanes, WhatMovesIsNoPartOfWhatStandsStill) {
  const auto slides = [](bool floor_too) {
    return Film([floor_too](Town& t) {
      const auto floor = paved(t), shadow = t.lies(floor);
      t.box(shadow, 0, 4, 6, 6, kInk, .5, .4);
      const auto by = [&](std::uint32_t l) { t.s.tween(l, P::Translation, t.span(0, 20), kit::constant({0, 0, 0}), kit::constant({.4, 0, 0})); };
      by(shadow);
      if (floor_too) by(floor);
    });
  };
  const Film one = slides(false), both = slides(true);
  const auto first = one.at(2), last = one.at(18);
  const std::size_t floor = first->planes.kept.size();
  ASSERT_GT(floor, 0u);
  EXPECT_EQ(first->planes.pictures[0].count(), 2u);
  const auto a = names(*first), b = names(*last);
  EXPECT_FALSE(a == b) << "the shadow's own place on the grid has changed, or it is drawn";
  std::size_t same = 0;
  for (const auto& n : a) same += b.contains(n);
  EXPECT_GT(same, 0u) << "the floor's is the same";
  EXPECT_EQ(both.at(2)->planes.pictures[0].count(), 2u);
}

// A drawing that changes is drawn for the frame, between what is kept below it and above.
TEST(KeptPlanes, WhatChangesIsDrawnBetweenTheOthers) {
  const Film film([](Town& t) {
    const auto floor = paved(t), glow = t.lies(floor), patch = t.lies(floor);
    const auto lamp = t.box(glow, 0, 4, 3, 3, kRed);
    t.box(patch, 2, 4, 3, 3, kInk);
    t.s.tween(lamp, P::Opacity, t.span(0, 20), kit::constant({1}), kit::constant({.2}));
  });
  const auto w = film.at(10);
  const PlanePicture& p = w->planes.pictures.at(0);
  ASSERT_EQ(p.count(), 3u);
  for (std::size_t k = 0; k < 3; ++k) EXPECT_EQ((p.sheets[SHEET_WORDS * k + SHEET_FLAGS] & SHEET_IS_KEPT) != 0, k != 1) << k;
  EXPECT_TRUE(p.cards && w->planes.cards && w->planes.cards->cards().size() == 1);
}

// Past what they may take the largest are drawn, the same ones whoever asks; and the graph reads what the frame does.
TEST(KeptPlanes, TheyTakeNoMoreThanTheyMay) {
  const Film film([](Town& t) {
    paved(t);
    t.flags(t.plane(12, {-3, 0}, turned(1, 1.2)), -8, -4, 6, 4, 1, kRed, kStone);
    travels(t, {0, 0, 20}, {.3, 0, 19.8});
  });
  const auto all = film.at(10);
  ASSERT_GT(all->planes.bytes, 0u);
  EXPECT_FALSE(all->planes.cards);
  std::uint64_t before = all->planes.bytes;
  for (std::uint64_t most = 2 * all->planes.bytes; most > 1024; most = most * 3 / 4) {
    const auto got = film.at(10, most), again = film.at(10, most);
    EXPECT_LE(got->planes.bytes, most / 2);
    EXPECT_LE(got->planes.bytes, before);
    EXPECT_EQ(names(*got), names(*again));
    before = got->planes.bytes;
    std::set<ir::Hash> read;
    for (const auto& plane : world_inputs(*got).planes)
      for (const auto& k : plane.kept) read.insert(k.params.at(0).hash);
    EXPECT_EQ(read, names(*got));
  }
  EXPECT_EQ(before, 0u);
}

// Nothing of a part is laid out until it is asked for, and then as it is named.
TEST(KeptPlanes, APartIsLaidOutWhereItIsMade) {
  const Film film([](Town& t) { paved(t); });
  const auto w = film.at(5);
  for (const auto& part : w->planes.kept) {
    const auto& cards = part->cards(film.film->resources());
    ASSERT_EQ(cards.makers().size(), 1u);
    const PlanePicture& p = part->picture(film.film->resources());
    EXPECT_EQ(p.words(), part->shape().words());
    EXPECT_EQ(p.count(), cards.cards().size());
    EXPECT_LE(cards.makers()[0].drawings, part->params().at(1).u);
  }
}

}  // namespace
}  // namespace palladion::render::world2d::test
