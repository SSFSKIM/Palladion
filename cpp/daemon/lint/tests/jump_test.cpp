// JUMPS: an element that stands somewhere else from one frame to the next, and beside it the motions,
// cuts and exchanges that are not one.
#include <gtest/gtest.h>

#include <string>
#include <tuple>
#include <vector>

#include "palladion/daemon/lint/lint.h"
#include "scene_build.h"

namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace S = palladion::schema;
namespace lint = palladion::daemon::lint;

namespace {

using P = S::PropertyId;
using et::constant;

std::string said(et::Package& p) {
  ir::Diagnostics d;
  auto built = et::build(p);
  auto e = built ? et::evaluator(*built) : std::nullopt;
  if (!e) return "does not build";
  lint::lint(*built->container, *e, d);
  std::string out;
  for (const ir::Diagnostic& x : d.items()) out += std::string(x.code->code) + ": " + x.message + "\n";
  return out;
}

// A filled square `size` wide.
std::uint32_t square(et::Package& p, double size = 0.5, std::uint32_t parent = 0) {
  const std::uint32_t n = p.path(parent, et::unit_square());
  p.base(n, P::Scale, constant({size / 2, size / 2, 1}));  // the unit square is 2 wide
  p.base(n, P::FillOpacity, constant({1}));
  p.pkg->composition->nodes[n]->type_name = "Square";
  p.pkg->composition->nodes[n]->provenance = et::at_line(40);
  return n;
}

// `node` goes through `places` (x), each a tween of `frames[k]` frames from places[k] to
// places[k + 1]; 0 frames is a cut.
void go(et::Package& p, std::uint32_t node, const std::vector<double>& places, const std::vector<int>& frames) {
  std::vector<std::uint32_t> all;
  for (std::size_t k = 0; k < frames.size(); ++k) {
    all.push_back(p.frames(frames[k]));
    p.tween(node, P::Translation, all.back(), constant({places[k], 0, 0}), constant({places[k + 1], 0, 0}));
  }
  all.push_back(p.frames(30));
  p.t().root = p.seq(all);
}

TEST(Jumps, AtRestOnBothSides) {
  et::Package p;
  go(p, square(p), {0, 0, 1, 1}, {30, 0, 30});
  EXPECT_EQ(said(p), "JUMPS: Square jumps 1.00 units from frame 29 to the next, with no motion between\n");
}

TEST(Jumps, WhereItsMotionEndsAndWhereTheNextBegins) {
  et::Package p;
  go(p, square(p), {-2, 0, 0.8, 0.8, 1.4, 3}, {60, 0, 20, 0, 60});
  EXPECT_EQ(said(p), "JUMPS: Square jumps 0.83 units from frame 59 to the next, with no motion between; so at 2 frames, 59 to 79\n");
}

TEST(Jumps, OneFrameSomewhereElseAndBack) {
  et::Package p;
  go(p, square(p), {0, 0, 2, 2, 0, 0}, {31, 0, 1, 0, 30});
  EXPECT_EQ(said(p), "JUMPS: Square jumps 2.00 units from frame 30 to the next, with no motion between\n");
}

TEST(Jumps, ThePartsOfOneThingAreOneFinding) {
  et::Package p;
  const std::uint32_t cart = p.group(0);
  square(p, 0.5, cart), square(p, 0.2, cart), square(p, 0.2, cart);
  go(p, cart, {0, 0, 1, 1}, {30, 0, 30});
  EXPECT_EQ(said(p), "JUMPS: Square and 2 more jump 1.00 units from frame 29 to the next, with no motion between\n");
}

TEST(Jumps, HowFarIsMeasuredByTheFrame) {
  for (const double far : {20., 25.}) {  // a fortieth of 900 is 22.5
    et::Package p;
    p.pkg->composition->frame_size = std::make_unique<S::Vec2>(1600, 900);
    go(p, square(p, 50), {0, 0, far, far}, {30, 0, 30});
    EXPECT_EQ(said(p), far < 22.5 ? "" : "JUMPS: Square jumps 25.00 units from frame 29 to the next, with no motion between\n");
  }
}

TEST(Jumps, MotionIsNone) {
  for (const auto& [places, frames] : {std::pair{std::vector<double>{0, 0, 3, 3}, std::vector<int>{30, 4, 30}},  // 3 units in 4 frames
                                       std::pair{std::vector<double>{0, 0, 0.15, 0.15}, std::vector<int>{30, 0, 30}},  // a nudge
                                       std::pair{std::vector<double>{0, 0, 0.15, 0.85, 1, 1}, std::vector<int>{30, 1, 1, 1, 30}},  // eased, in 3 frames
                                       std::pair{std::vector<double>{0, 3, 3}, std::vector<int>{6, 30}}}) {
    et::Package p;
    go(p, square(p), places, frames);
    EXPECT_EQ(said(p), "");
  }
}

TEST(Jumps, ACamerasCutIsNone) {
  et::Package p;
  const std::uint32_t view = p.group(0);
  p.pkg->composition->view_group = view;
  square(p, 0.5, view);
  go(p, view, {0, 0, 1, 1}, {30, 0, 30});
  EXPECT_EQ(said(p), "");
}

TEST(Jumps, WhatFliesInFromOutsideTheFrameIsNone) {
  et::Package p;
  const std::uint32_t a = square(p);
  const double edge = p.pkg->composition->frame_size->x() / 2;
  go(p, a, {edge + 9, edge, edge - 1}, {9, 1});  // a unit a frame, at rest as soon as it is seen
  EXPECT_EQ(said(p), "");
}

TEST(Jumps, WhatAPanBringsIntoViewIsNoneAndAJumpUnderACameraIsOne) {
  for (const bool jumps : {false, true}) {
    et::Package p;
    const std::uint32_t view = p.group(0);
    p.pkg->composition->view_group = view;
    const std::uint32_t a = square(p, 0.5, view);  // comes past the right edge as the pan ends
    const double edge = p.pkg->composition->frame_size->x() / 2;
    p.base(a, P::Translation, constant({edge, 0, 0}));
    go(p, view, {3.3, -0.3}, {12});
    if (jumps) {
      const std::uint32_t cut = p.frames(0);
      p.t().root = p.par({p.t().root, p.seq({p.frames(8), cut, p.frames(30)})});
      const std::uint32_t other = square(p, 0.5, view);
      p.tween(other, P::Translation, cut, constant({1, 0, 0}), constant({1, 0, 0}));
    }
    EXPECT_EQ(said(p), jumps ? "JUMPS: Square jumps 1.00 units from frame 7 to the next, with no motion between\n" : "");
  }
}

TEST(Jumps, AParticleThatWrapsRoundItsBoxIsNone) {
  et::Package p;
  go(p, square(p, 0.1), {-2, 2, -2, 2}, {80, 0, 80});
  EXPECT_EQ(said(p), "");
}

TEST(Jumps, WhatIsNotThereOnBothSidesDoesNotJump) {
  et::Package p;  // faded out, moved and faded in
  const std::uint32_t a = square(p);
  const std::uint32_t before = p.frames(30), out = p.frames(10), cut = p.frames(0), in = p.frames(10), after = p.frames(30);
  p.t().root = p.seq({before, out, cut, in, after});
  p.tween(a, P::Opacity, out, constant({1}), constant({0}));
  p.tween(a, P::Translation, cut, constant({2, 0, 0}), constant({2, 0, 0}));
  p.tween(a, P::Opacity, in, constant({0}), constant({1}));
  EXPECT_EQ(said(p), "");
}

TEST(Jumps, WhatIsThereForTwoFramesHasNoPlaceToLeave) {
  for (const int frames : {1, 2}) {  // each side of the step
    et::Package p;
    const std::uint32_t a = square(p);
    const std::uint32_t before = p.frames(30), one = p.frames(frames), other = p.frames(frames), after = p.frames(30);
    p.t().root = p.seq({before, one, other, after});
    p.base(a, P::Opacity, constant({0}));
    for (const std::uint32_t on : {one, other}) p.tween(a, P::Opacity, on, constant({1}), constant({1}));
    p.tween(a, P::Opacity, after, constant({0}), constant({0}));
    p.tween(a, P::Translation, other, constant({1, 0, 0}), constant({1, 0, 0}));
    EXPECT_EQ(said(p).empty(), frames == 1) << said(p);
  }
}

TEST(Jumps, TheWordsAfterANumberThatGainsADigitMoveUp) {
  for (const auto& [step, y, type] : {std::tuple{0.4, 0.0, "DecimalNumber"}, std::tuple{1.5, 0.0, "DecimalNumber"},  // the digit's room, and much more
                                      std::tuple{0.4, 2.0, "DecimalNumber"}, std::tuple{0.4, 0.0, "Text"}}) {  // elsewhere; a word typed out
    et::Package p;
    const std::uint32_t number = p.group(0);
    p.pkg->composition->nodes[number]->type_name = type;
    square(p, 0.3, number);
    const std::uint32_t ones = square(p, 0.3, number), unit = square(p, 0.3);
    p.base(ones, P::Translation, constant({0.4, 0, 0}));
    p.base(ones, P::Opacity, constant({0}));
    p.base(unit, P::Translation, constant({0.5, y, 0}));
    const std::uint32_t before = p.frames(30), cut = p.frames(0), after = p.frames(30);
    p.t().root = p.seq({before, cut, after});
    p.tween(ones, P::Opacity, cut, constant({1}), constant({1}));
    p.tween(unit, P::Translation, cut, constant({0.5 + step, y, 0}), constant({0.5 + step, y, 0}));
    EXPECT_EQ(said(p).empty(), step < 1 && y == 0 && type == std::string("DecimalNumber")) << said(p);
  }
}

TEST(Jumps, ANumberThatGainsADigitMakesRoom) {
  for (const bool gains : {true, false}) {
    et::Package p;
    const std::uint32_t number = p.group(0);
    p.pkg->composition->nodes[number]->type_name = "DecimalNumber";
    const std::uint32_t tens = square(p, 0.3, number), ones = square(p, 0.3, number);
    p.base(tens, P::Translation, constant({-0.2, 0, 0}));
    const std::uint32_t before = p.frames(30), cut = p.frames(0), after = p.frames(30);
    p.t().root = p.seq({before, cut, after});
    if (gains) {
      p.base(tens, P::Opacity, constant({0}));
      p.tween(tens, P::Opacity, cut, constant({1}), constant({1}));
    }
    p.tween(ones, P::Translation, cut, constant({0.4, 0, 0}), constant({0.4, 0, 0}));
    EXPECT_EQ(said(p).empty(), gains) << said(p);
  }
}

}  // namespace
