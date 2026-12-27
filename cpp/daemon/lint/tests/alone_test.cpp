#include "palladion/daemon/lint/alone.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

#include "palladion/daemon/lint/lint.h"
#include "scene_build.h"

namespace {

namespace lint = palladion::daemon::lint;
namespace ir = palladion::ir;
namespace S = palladion::schema;
namespace et = palladion::eval::test;
using et::constant;
using P = S::PropertyId;

constexpr std::uint32_t kAcross = 15, kDown = 68;  // of 1920x1080

/// A film whose luma is `at(frame, x, y)`, and chroma none.
struct Film {
  std::vector<std::vector<std::uint8_t>> frames;
  Film(std::int64_t n, const std::function<double(std::int64_t, std::uint32_t, std::uint32_t)>& at) {
    for (std::int64_t f = 0; f < n; ++f) {
      std::vector<std::uint8_t>& p = frames.emplace_back(3 * kAcross * kDown, 128);
      for (std::uint32_t y = 0; y < kDown; ++y)
        for (std::uint32_t x = 0; x < kAcross; ++x) p[y * kAcross + x] = std::uint8_t(std::clamp(at(f, x, y), 0., 255.));
    }
  }
  /// Changes `plane` of a frame there by `by`.
  void add(std::int64_t frame, std::uint32_t x0, std::uint32_t y0, std::uint32_t across, std::uint32_t down, int by, std::uint32_t plane = 0) {
    for (std::uint32_t y = y0; y < y0 + down; ++y)
      for (std::uint32_t x = x0; x < x0 + across; ++x) frames[std::size_t(frame)][(plane * kDown + y) * kAcross + x] += std::uint8_t(by);
  }
  std::vector<lint::Alone> found() const {
    return lint::frames_alone({.across = kAcross, .down = kDown, .width = 1920, .height = 1080, .frame = [&](std::int64_t n) { return std::span<const std::uint8_t>(frames[std::size_t(n)]); },
                               .frames = std::int64_t(frames.size())});
  }
};
double still(std::int64_t, std::uint32_t x, std::uint32_t y) { return 40 + x + y; }

TEST(Alone, AFlashOfTheWholePictureIsSaidOnceWithItsFrame) {
  Film f(60, still);
  f.add(30, 0, 0, kAcross, kDown, 50);
  const auto found = f.found();
  ASSERT_EQ(found.size(), 1u);
  EXPECT_EQ(found[0].frame, 30);
  EXPECT_EQ(found[0].left, 0);
  EXPECT_EQ(found[0].top, 0);
  EXPECT_EQ(found[0].right, 1);
  EXPECT_EQ(found[0].bottom, 1);
  EXPECT_DOUBLE_EQ(found[0].by, 50);
}

TEST(Alone, AWrongTileIsSaidWithItsPlaceInLumaOrInColour) {
  for (const std::uint32_t plane : {0u, 1u, 2u}) {
    Film f(60, still);
    f.add(1, 4, 20, 2, 16, 12, plane);  // the first frame that has two beside it
    const auto found = f.found();
    ASSERT_EQ(found.size(), 1u) << plane;
    EXPECT_EQ(found[0].frame, 1);
    EXPECT_DOUBLE_EQ(found[0].left, 4. / 15);
    EXPECT_DOUBLE_EQ(found[0].right, 6. / 15);
    EXPECT_DOUBLE_EQ(found[0].top, 20. * 16 / 1080);
    EXPECT_DOUBLE_EQ(found[0].bottom, 36. * 16 / 1080);
  }
}

TEST(Alone, WhatStaysOrComesOrMovesIsNot) {
  Film stays(60, still);
  for (std::int64_t n = 30; n < 32; ++n) stays.add(n, 0, 0, kAcross, kDown, 50);  // two frames
  EXPECT_TRUE(stays.found().empty());
  Film cut(60, [](std::int64_t n, std::uint32_t x, std::uint32_t y) { return n < 30 ? still(n, x, y) : 200. - x - y; });
  EXPECT_TRUE(cut.found().empty());
  // A wide bar that goes by puts each place out of line for a frame, one place after another.
  Film bar(60, [](std::int64_t n, std::uint32_t x, std::uint32_t y) { return std::int64_t(x) / 2 == n % 8 ? 200. : still(n, x, y); });
  EXPECT_TRUE(bar.found().empty());
  Film flicker(60, [](std::int64_t n, std::uint32_t x, std::uint32_t y) { return still(n, x, y) + (n % 2 ? 40 : 0); });
  EXPECT_TRUE(flicker.found().empty());
}

TEST(Alone, AThinLineThatLiesAlongAnotherForAFrameIsNot) {
  Film f(60, still);
  f.add(30, 7, 10, 1, 40, 12);
  EXPECT_TRUE(f.found().empty());
}

TEST(Alone, AFrameThatIsNotKnownIsNotJudgedNorAreThoseBesideIt) {
  Film f(60, still);
  f.add(30, 0, 0, kAcross, kDown, 50), f.add(50, 0, 0, kAcross, kDown, 50);
  f.frames[31].clear();
  const auto found = f.found();
  ASSERT_EQ(found.size(), 1u);
  EXPECT_EQ(found[0].frame, 50);
  EXPECT_TRUE(lint::frames_alone({}).empty());
}

std::uint32_t square(et::Package& p, double size) {
  const std::uint32_t n = p.path(0, et::unit_square());
  p.base(n, P::Scale, constant({size / 2, size / 2, 1}));  // the unit square is 2 wide
  p.base(n, P::FillOpacity, constant({1}));
  p.pkg->composition->nodes[n]->type_name = "Square";
  p.pkg->composition->nodes[n]->provenance = et::at_line(40);
  return n;
}
/// Two squares for a second, and `then` what else.
std::vector<ir::Diagnostic> whose(const std::function<void(et::Package&, std::uint32_t, std::uint32_t)>& then, const lint::AloneFrame& f) {
  et::Package p;
  const std::uint32_t a = square(p, 4), b = square(p, 1);
  then(p, a, b);
  ir::Diagnostics d;
  auto built = et::build(p);
  EXPECT_TRUE(built);
  auto e = et::evaluator(*built);
  lint::whose(*built->container, *e, std::vector{f}, d);
  return {d.items().begin(), d.items().end()};
}
/// `node`'s opacity is `other` in the 20th frame alone, and 1 else.
void blink(et::Package& p, std::uint32_t node, double other, double else_) {
  const std::uint32_t before = p.frames(20), it = p.frames(1), after = p.frames(39);
  p.t().root = p.seq({before, it, after});
  p.tween(node, P::Opacity, before, constant({else_}), constant({else_}));
  p.tween(node, P::Opacity, it, constant({other}), constant({other}));
  p.tween(node, P::Opacity, after, constant({else_}), constant({else_}));
}

TEST(Whose, WhatIsThereForTheFrameAloneIsTheScripts) {
  const auto there = whose([](et::Package& p, std::uint32_t, std::uint32_t b) { blink(p, b, 1, 0); }, {.frame = 20, .beside = "", .called = "frame 20"});
  ASSERT_EQ(there.size(), 1u);
  EXPECT_EQ(there[0].code->code, "FRAME_ALONE");
  EXPECT_NE(there[0].message.find("is there in that frame alone"), std::string::npos) << there[0].message;
  EXPECT_EQ(there[0].line, 40u);
  EXPECT_NE(there[0].message.find("frame 20: nearly the whole picture"), std::string::npos) << there[0].message;
  const auto gone = whose([](et::Package& p, std::uint32_t a, std::uint32_t) { blink(p, a, 0, 1); }, {.frame = 20, .beside = "", .called = "frame 20"});
  EXPECT_NE(gone.at(0).message.find("is gone in that frame alone"), std::string::npos) << gone[0].message;
  const auto dim = whose([](et::Package& p, std::uint32_t a, std::uint32_t) { blink(p, a, .5, 1); }, {.frame = 20, .beside = "", .called = "frame 20"});
  EXPECT_NE(dim.at(0).message.find("looks otherwise in that frame alone"), std::string::npos) << dim[0].message;
}

TEST(Whose, WhereNothingOfTheSceneIsOtherwiseItIsTheEngines) {
  const auto rest = whose([](et::Package& p, std::uint32_t, std::uint32_t) { p.t().root = p.frames(60); }, {.frame = 20, .beside = "", .left = .2, .top = .5, .right = .4, .bottom = .75, .called = "frame 20"});
  ASSERT_EQ(rest.size(), 1u);
  EXPECT_NE(rest[0].message.find("the picture from 20 % to 40 % across and 50 % to 75 % down"), std::string::npos) << rest[0].message;
  EXPECT_NE(rest[0].message.find("nothing that the scene says is otherwise"), std::string::npos) << rest[0].message;
  // One that moves evenly is not otherwise there.
  const auto moves = whose([](et::Package& p, std::uint32_t a, std::uint32_t) {
    const std::uint32_t all = p.frames(60);
    p.t().root = all;
    p.tween(a, P::Translation, all, constant({0, 0, 0}), constant({6, 0, 0}));
  }, {.frame = 20, .beside = "", .called = "frame 20"});
  EXPECT_NE(moves.at(0).message.find("nothing that the scene says"), std::string::npos) << moves[0].message;
}

TEST(Whose, WhatIsSetAsTheFrameEndsIsNamed) {
  // One comes slowly and is there at the 20th frame; the other goes at the 21st, where the first ends.
  const auto seam = whose([](et::Package& p, std::uint32_t a, std::uint32_t b) {
    const std::uint32_t before = p.frames(21), after = p.frames(39);
    p.t().root = p.seq({before, after});
    p.tween(b, P::Opacity, before, constant({0}), constant({1}));
    p.tween(a, P::Opacity, before, constant({1}), constant({1}));
    p.tween(a, P::Opacity, after, constant({0}), constant({0}));
  }, {.frame = 20, .beside = "", .called = "frame 20"});
  EXPECT_NE(seam.at(0).message.find("Square (scene.py:201) changes at once as it ends"), std::string::npos) << seam[0].message;
}

TEST(Whose, AtACutNobodyIsBlamed) {
  const auto cut = whose([](et::Package& p, std::uint32_t, std::uint32_t) { p.t().root = p.frames(60); }, {.frame = 20, .beside = "a cut", .called = "frame 20"});
  EXPECT_NE(cut.at(0).message.find("; a cut is there, so look at that"), std::string::npos) << cut[0].message;
}

}  // namespace
