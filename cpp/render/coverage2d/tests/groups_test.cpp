// Groups, clips, masks and blend modes (groups.h) in the reference, against a
// judge that knows none of its rules: each of a pixel's 64 samples walks the
// groups by itself, in binary64.
#include <gtest/gtest.h>

#include <string>

#include "groups_fixture.h"

namespace palladion::render::coverage2d {
namespace {
using namespace testing;

TEST(Coverage2dGroups, ATableNamesEveryDrawsGroups) {
  Group outer{.first = 1, .last = 8, .opacity = .5f}, clip{.first = 2, .last = 5, .clipped = true};
  Group masked{.first = 5, .last = 8, .mask_first = 6, .mask = MaskKind::Alpha}, inner{.first = 6, .last = 8, .isolate = true};
  const auto t = group_table(std::array{outer, clip, masked, inner}, 9);
  const uint32_t n = kNoGroup;
  EXPECT_EQ(t.parent, (std::vector<uint32_t>{n, 0, 0, 2}));
  EXPECT_EQ(t.up, (std::vector<uint32_t>{n, 0, 0, 2}));
  EXPECT_EQ(t.of_draw, (std::vector<uint32_t>{n, 0, 1, 1, 1, 2, 3, 3, n}));
  EXPECT_EQ(t.paint, (std::vector<uint32_t>{9, 9, 10, 10, 11, 12, 13, 13, 13}));  // for the outer group, but not the clip's or the mask's
  EXPECT_EQ(t.paints, 13u);
  EXPECT_EQ(t.end, (std::vector<uint32_t>{0, 1, 2, 4}));  // the masked one's, then it with the outer one
  EXPECT_EQ(t.ends[3].opacity, .5f);
  EXPECT_TRUE(t.is_clip(2));
  EXPECT_FALSE(t.is_clip(1));
}

TEST(Coverage2dGroups, GroupsThatDoNotNestAreRefused) {
  const Group a{.first = 0, .last = 4}, mask{.first = 0, .last = 6, .mask_first = 3, .mask = MaskKind::Alpha};
  EXPECT_THROW(group_table(std::array{a, Group{.first = 2, .last = 6}}, 8), std::invalid_argument);   // cross
  EXPECT_THROW(group_table(std::array{Group{.first = 2, .last = 3}, a}, 8), std::invalid_argument);   // out of order
  EXPECT_THROW(group_table(std::array{mask, Group{.first = 2, .last = 4}}, 8), std::invalid_argument);  // over the mask's border
  EXPECT_THROW(group_table(std::array{Group{.first = 0, .last = 9}}, 8), std::invalid_argument);
  EXPECT_THROW(group_table(std::array{Group{.first = 0, .last = 0, .clipped = true}}, 8), std::invalid_argument);
  EXPECT_THROW(group_table(std::array{Group{.first = 0, .last = 2, .opacity = 1.5f}}, 8), std::invalid_argument);
  Group clipped{.first = 0, .last = 4, .clipped = true};
  EXPECT_THROW(group_table(std::array{clipped, Group{.first = 0, .last = 2}}, 8), std::invalid_argument);  // the clip in a group
}

// Cells of the alpha alone leave out the draws that can't change it: they are the alphas of the cells with colours, at any
// pixel of any groups, clips, masks and blends.
TEST(Coverage2dGroups, CellsOfAnAlphaAreThoseOfTheColours) {
  size_t whole = 0, part = 0;
  for (uint32_t seed = 0; seed < 400; ++seed) {
    Scene s = random_scene(seed);
    const Paints p = s.painted();
    const Output out = s.render();
    const Cells alpha = cells_of(out.view(), p, {}), colour = cells_of(out.view(), p, {.colour = true});
    for (uint32_t y = 0; y < alpha.height; ++y)
      for (uint32_t x = 0; x < alpha.width; ++x) {
        const uint32_t a = alpha.words[size_t(y) * alpha.pitch() + x / 2] >> (16 * (x & 1)) & 0xffff;
        ASSERT_EQ(a, colour.words[size_t(y) * colour.pitch() + 2 * x + 1] >> 16) << seed << ": " << x << ", " << y;
        ++(a == 65535 ? whole : part);
      }
  }
  EXPECT_GT(whole, 100000u);
  EXPECT_GT(part, 10000u);
}

// Two shapes that share a slanted edge, inside a faded group over a dark
// ground: the ground must not show along the edge.
TEST(Coverage2dGroups, NoSeamInAFadedGroup) {
  Scene s(48, 48);
  s.draw(box(-9, -9, 60, 60), {0, 0, 0, 1});
  s.open({.opacity = .5f});
  s.draw(poly({{-5, -5}, {31, -5}, {12, 55}, {-5, 55}}), {1, 1, 1, 1});
  s.draw(poly({{31, -5}, {60, -5}, {60, 55}, {12, 55}}), {1, 1, 1, 1});
  s.close();
  const auto out = s.render();
  for (const auto& p : out.pixels) ASSERT_EQ(p, out.pixels[0]);
  EXPECT_NEAR(value(out.pixels[0])[0], .5, 1e-3);
}

// Content under a clip whose edge runs along another shape's: the two together
// cover every sample once.
TEST(Coverage2dGroups, NoSeamAlongAClip) {
  const auto left = poly({{-5, -5}, {31.3f, -5}, {12.7f, 55}, {-5, 55}});
  const auto right = poly({{31.3f, -5}, {60, -5}, {60, 55}, {12.7f, 55}});
  for (const bool isolate : {false, true}) {
    Scene s(48, 48);
    s.draw(box(-9, -9, 60, 60), {0, 0, 0, 1});
    s.draw(left, {1, 1, 1, 1});
    s.open({.clipped = true, .isolate = isolate}, right);
    s.draw(box(-9, -9, 60, 60), {1, 0, 0, 1});  // hidden, but for a seam
    s.draw(box(-9, -9, 60, 60), {1, 1, 1, 1});
    s.close();
    const auto out = s.render();
    for (const auto& p : out.pixels) ASSERT_EQ(p, out.pixels[0]);
  }
}

// A shade multiplied over a body and clipped to it darkens the body wherever
// tile borders fall.
TEST(Coverage2dGroups, AMultipliedShadeUnderAClipAcrossTiles) {
  const auto body = poly({{3.2f, 20.1f}, {25.4f, 2.3f}, {60.7f, 25.2f}, {40.1f, 59.8f}, {9.9f, 50.5f}});
  for (const bool isolate : {false, true})
    for (const float opacity : {1.f, .625f}) {
      Scene s(64, 64);
      s.draw(box(-9, -9, 80, 80), {.9f, .8f, .1f, 1});
      s.open({.clipped = true, .isolate = isolate, .opacity = opacity}, body);
      s.draw(box(-9, -9, 80, 80), {.8f, .2f, .3f, 1});
      s.draw(poly({{30, -9}, {80, -9}, {80, 80}, {22.6f, 80}}), {.5f, .5f, .9f, 1}, BLEND_MULTIPLY);
      s.close();
      s.check();
      EXPECT_GT(s.complex, 40u);
    }
}

TEST(Coverage2dGroups, OneDrawUnderAClipKeepsItsArea) {
  // The edge crosses each pixel of a column at a fifth of its width.
  Scene s(16, 16), plain(16, 16);
  s.open({.clipped = true}, box(-9, -9, 7.2001f, 30));
  s.draw(box(-9, -9, 30, 30), {.5f, .25f, .75f, 1});
  s.close();
  plain.draw(box(-9, -9, 7.2001f, 30), {.5f, .25f, .75f, 1});
  const auto a = s.render(), b = plain.render();
  EXPECT_EQ(a.pixels, b.pixels);
  EXPECT_NE(a.index[0].key, b.index[0].key);
}

TEST(Coverage2dGroups, AClipOnPixelBordersOnlyTrims) {
  Scene s(32, 32);
  s.open({.clipped = true}, box(3, 5, 21, 30));
  s.draw(box(-9, -9, 40, 40), {.5f, .25f, .75f, 1});
  s.draw(poly({{0, 0}, {29, 3}, {7, 31}}), {.1f, .9f, .2f, .5f});
  s.close();
  s.check();
  EXPECT_EQ(s.complex, 0u);
}

TEST(Coverage2dGroups, FoldedRecords) {
  const Colour half{.5f, .25f, .75f, .5f}, full{.5f, .25f, .75f, 1};
  const auto all = box(-9, -9, 40, 40), some = poly({{1, 1}, {14, 3}, {5, 13}});
  const auto kinds = [](Scene& s, Folding folding = Folding::On) {
    const auto out = s.render(folding);
    const auto r = out.view().tile(0);
    std::string text;
    if (r.empty()) return text;
    const size_t at = r[1] & kHasComplex ? 10 : 2;
    for (size_t j = 0; j < r[0]; ++j) {
      const uint32_t e = r[at + j], kind = (e & ~kBorder) >> kBorderShift, paint = e & kIndexMask;
      if (e >= kBorder) {
        text += "bme"[kind];
        if (kind == 2 && !std::ranges::count(s.table.end, e & kEndMask)) text += '<';  // it took over a group
      } else if (paint < s.paints.size()) {
        text += std::to_string(paint) + (e & kEdged ? "~" : "");
      } else {
        const auto& first = s.table.paint;
        const size_t draw = size_t(std::ranges::upper_bound(first, paint) - first.begin()) - 1;
        text += std::to_string(draw) + (e & kEdged ? "~" : "") + std::string(paint - first[draw] + 1, '<');
      }
      text += ' ';
    }
    return text;
  };
  {
    Scene s(16, 16);  // opaque solids in a plain group reach out of it
    s.draw(some, half), s.open({.isolate = true}), s.draw(some, half), s.draw(all, full), s.draw(some, half), s.close();
    EXPECT_EQ(kinds(s), "2 3~ ");
    EXPECT_EQ(kinds(s, Folding::Off), "0~ b 1~ 2 3~ e ");
    s.check();
  }
  {
    Scene s(16, 16);  // but not out of a faded one
    s.draw(some, half), s.open({.opacity = .5f}), s.draw(some, half), s.draw(all, full), s.draw(some, half), s.close();
    EXPECT_EQ(kinds(s), "0~ b 2 3~ e ");
    s.check();
  }
  {
    Scene s(16, 16);  // one entry takes over the groups around it, three deep
    s.draw(all, half);
    s.open({.opacity = .5f}), s.open({.isolate = true}), s.open({.opacity = .25f}), s.draw(some, half), s.close(), s.close(), s.close();
    EXPECT_EQ(kinds(s), "0 1~<< ");  // the one between only isolates
    s.check();
  }
  {
    Scene s(16, 16);  // a level takes over the group around it
    s.draw(all, half);
    s.open({.opacity = .5f}), s.open({.opacity = .25f}), s.draw(some, half), s.draw(all, half), s.close(), s.close();
    EXPECT_EQ(kinds(s), "0 b 1~ 2 e< ");
    s.check();
  }
  {
    Scene s(16, 16);  // what blends inside keeps its level, unless an opaque solid lies below it there
    s.draw(all, half);
    s.open({.isolate = true}), s.draw(some, half), s.draw(all, half, BLEND_MULTIPLY), s.close();
    s.open({.isolate = true}), s.draw(all, full), s.draw(all, half, BLEND_MULTIPLY), s.close();
    EXPECT_EQ(kinds(s), "3 4 ");
    s.check();
    Scene t(16, 16);
    t.draw(all, half);
    t.open({.isolate = true}), t.draw(some, half), t.draw(all, half, BLEND_MULTIPLY), t.close();
    EXPECT_EQ(kinds(t), "0 b 1~ 2 e ");
    t.check();
  }
  {
    Scene s(32, 16);  // clips: over the tile, beside it, and across it
    s.open({.clipped = true}, all), s.draw(some, half), s.close();
    s.open({.clipped = true}, box(20, 0, 30, 9)), s.draw(all, full), s.close();
    s.open({.clipped = true}, some), s.draw(all, full), s.close();
    EXPECT_EQ(kinds(s), "1~ 5~ ");
    s.check();
  }
  {
    Scene s(16, 16);  // masks: opaque over the tile, white for luminance, and none there
    s.open({.mask = MaskKind::Alpha}), s.draw(some, half), s.draw(all, half), s.masks(), s.draw(all, full), s.close();
    s.open({.mask = MaskKind::Luminance}), s.draw(some, half), s.draw(all, half), s.masks(), s.draw(all, {1, 1, 1, 1}), s.close();
    s.open({.mask = MaskKind::Luminance}), s.draw(some, half), s.draw(all, half), s.masks(), s.draw(all, full), s.close();
    s.open({.mask = MaskKind::Alpha}), s.draw(all, half), s.masks(), s.draw(box(30, 0, 40, 9), full), s.close();
    EXPECT_EQ(kinds(s), "0~ 1 3~ 4 b 6~ 7 m 8 e ");
    s.check();
  }
  {
    Scene s(16, 16);  // a mask that is taken off a level that stays
    s.open({.mask = MaskKind::Alpha}), s.draw(some, half), s.draw(all, half, BLEND_MULTIPLY), s.masks(), s.draw(all, full), s.close();
    EXPECT_EQ(kinds(s), "b 0~ 1 e ");
    s.check();
  }
  {
    Scene s(16, 16);  // a group of opacity 0 is not there
    s.open({.opacity = 0}), s.draw(all, full), s.close();
    EXPECT_EQ(kinds(s), "");
    s.check();
  }
}

TEST(Coverage2dGroups, OneEdgeTakesSamplesUnderALuminanceMask) {
  Scene s(16, 16);
  s.open({.mask = MaskKind::Luminance});
  s.draw(box(-9, -9, 30, 30), {.5f, .25f, .75f, 1});
  s.masks();
  s.draw(poly({{1, 1}, {14, 3}, {5, 13}}), {1, .5f, .25f, .75f});
  s.close();
  s.check();
  EXPECT_GT(s.complex, 10u);  // no pixel has two edges
}

// Light in a group within has no alpha: over a bright ground the outer group's sum saturates once, not part by part.
TEST(Coverage2dGroups, AGroupWithLightInItStays) {
  for (const bool solid : {false, true}) {
    Scene s(16, 16);
    s.base = C4{15099494, 15099494, 15099494, t0::kFixedOne};
    s.open({.isolate = true});
    if (solid) s.draw(box(-9, -9, 30, 30), {.1f, .1f, .1f, 1});
    s.open({.isolate = true});
    s.draw(box(-9, -9, 30, 30), {.81f, .5f, .2f, 1}, BLEND_PLUS);
    s.close();
    s.draw(box(-9, -9, 30, 30), {.4f, .4f, .4f, .5f});
    s.close();
    s.check();
    EXPECT_EQ(s.deepest, solid ? 2u : 3u);
  }
}

// Darken of a mean is no mean of darkens: one edge under it needs samples.
TEST(Coverage2dGroups, OneEdgeTakesSamplesUnderABlendThatIsNotLinear) {
  for (const uint32_t mode : {BLEND_PLUS, BLEND_DARKEN, BLEND_LIGHTEN, BLEND_OVERLAY, BLEND_SOFT_LIGHT, BLEND_COLOR_DODGE, BLEND_COLOR_BURN, BLEND_HARD_LIGHT,
                              BLEND_DIFFERENCE, BLEND_HUE, BLEND_SATURATION, BLEND_COLOR, BLEND_LUMINOSITY, BLEND_PLUS_LIGHTER}) {
    Scene s(16, 16);
    s.draw(box(-9, -9, 30, 30), {1, 1, 1, 1});
    s.draw(poly({{1, 1}, {14, 3}, {5, 13}}), {0, 0, 0, 1});
    s.draw(box(-9, -9, 30, 30), {.5f, .5f, .5f, 1}, mode);
    s.check();
    EXPECT_GT(s.complex, 10u) << mode;
  }
  Scene s(16, 16);
  s.draw(poly({{1, 1}, {14, 3}, {5, 13}}), {0, 0, 0, 1});
  s.draw(box(-9, -9, 30, 30), {.5f, .5f, .5f, 1}, BLEND_MULTIPLY);
  s.check();
  EXPECT_EQ(s.complex, 0u);
}

// The alphas of a sum add up, over nothing, over a part and past one, for draws and for groups, in whole tiles and at edges.
TEST(Coverage2dGroups, PlusLighterAddsTheAlphas) {
  for (const bool whole : {true, false}) {
    Scene s(20, 18);
    const auto shape = [&](float at) { return whole ? box(-9, -9, 30, 30) : poly({{at, 1}, {19, 3 + at}, {5, 17}}); };
    s.draw(shape(1), {.9f, .2f, .1f, .25f}, BLEND_PLUS_LIGHTER);
    s.open({.blend = BLEND_PLUS_LIGHTER, .opacity = .5f});
    s.draw(shape(2), {.3f, .8f, .5f, .5f});
    s.draw(shape(3), {.7f, .1f, .2f, .5f}, BLEND_PLUS_LIGHTER);
    s.close();
    s.check();
    const auto v = value(s.render().pixels[9 * 20 + 9]);
    if (whole) {
      for (size_t k = 3; k < 8; ++k) EXPECT_NEAR(v[k], .75, 1e-3) << k;
    }
    s.draw(shape(4), {.2f, .4f, .9f, .5f}, BLEND_PLUS_LIGHTER);
    s.check();
    const auto full = value(s.render().pixels[9 * 20 + 9]);
    if (whole) {
      for (size_t k = 3; k < 8; ++k) EXPECT_EQ(full[k], 1) << k;
    }
  }
}

// Six levels, all of which stay.
TEST(Coverage2dGroups, DeepNesting) {
  Scene s(40, 40);
  s.draw(box(-9, -9, 60, 60), {.2f, .4f, .9f, 1});
  for (int k = 0; k < 6; ++k) {
    const float a = float(k);
    s.open({.blend = k == 3 ? BLEND_MULTIPLY : BLEND_NORMAL, .opacity = .9f});
    s.draw(poly({{2 + a, 3}, {38, 5 + a}, {21 - a, 37}}), {.9f, .1f * a, .3f, .8f});
  }
  for (int k = 0; k < 6; ++k) {
    s.draw(poly({{4, 30 - float(k)}, {36, 26}, {30, 38}}), {.1f, .9f, .1f * float(k), .5f});
    s.close();
  }
  s.check();
  EXPECT_EQ(s.deepest, 7u);
}

TEST(Coverage2dGroups, RandomScenes) {
  size_t complex = 0, judged = 0, levels = 0;
  for (uint32_t seed = 0; seed < 400; ++seed) {
    SCOPED_TRACE(seed);
    Scene s = random_scene(seed);
    s.check();
    complex += s.complex, judged += s.judged, levels = std::max<size_t>(levels, s.deepest);
    if (HasFailure()) break;
  }
  EXPECT_GT(judged, complex / 2);
  EXPECT_GE(levels, 5u);
}

// A tile's record under the groups of another frame.
TEST(Coverage2dGroups, RebaseTakesTheFramesOwnGroups) {
  const auto scene = [](bool before, float opacity) {
    Scene s(16, 16);
    if (before) s.open({.isolate = true}), s.draw(box(40, 40, 50, 50), {1, 1, 1, 1}), s.close();
    s.open({.opacity = opacity}), s.draw(poly({{1, 1}, {14, 3}, {5, 13}}), {1, .5f, .25f, .75f});
    s.draw(box(-9, -9, 30, 30), {.5f, .25f, .75f, .5f}), s.close();
    s.open({.opacity = opacity}), s.draw(poly({{1, 1}, {14, 3}, {5, 13}}), {1, .5f, .25f, .75f}), s.close();
    return s;
  };
  auto a = scene(false, .5f), b = scene(true, .25f), folded = scene(false, 1);
  const auto x = a.render(), y = b.render(), z = folded.render();
  const auto copy = rebase(x.view(), y.view(), 0);
  ASSERT_TRUE(copy);
  EXPECT_EQ(*copy, y.words);
  EXPECT_NE(*copy, x.words);
  EXPECT_FALSE(rebase(x.view(), z.view(), 0));
}

}  // namespace
}  // namespace palladion::render::coverage2d
