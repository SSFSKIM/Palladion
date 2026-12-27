// Each check on a scene with its defect, and beside it the nearest scenes that mean it and must
// stay silent; then the settled frames, and the layout dump's fields.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <functional>
#include <set>

#include "hand_glyphs.h"
#include "narrated.h"
#include "palladion/daemon/lint/lint.h"
#include "palladion/daemon/lint/moments.h"
#include "scene_build.h"
#include "shape_build.h"

namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace S = palladion::schema;
namespace lint = palladion::daemon::lint;

namespace {

struct Fixture {
  std::unique_ptr<et::Built> built;
  std::optional<palladion::eval::SceneEvaluator> evaluator;
};

// A square sliding in from far left over six frames (wholly outside the frame for frames 0-3),
// holding for six; and a second one always inside.
Fixture slide_in() {
  et::Package p;
  const std::uint32_t a = p.path(0, et::unit_square());
  p.pkg->composition->nodes[a]->provenance = et::at_line(77);
  p.pkg->composition->nodes[a]->key = "seeded";
  p.path(0, et::unit_square());
  const std::uint32_t slide = p.frames(6), hold = p.frames(6);
  p.t().root = p.seq({slide, hold});
  p.tween(a, S::PropertyId::Translation, slide, et::constant({-20, 0, 0}), et::constant({0, 0, 0}));
  Fixture f;
  f.built = et::build(p);
  f.evaluator = et::evaluator(*f.built);
  return f;
}

using P = S::PropertyId;
using V = S::PathVerb;
using et::constant;

constexpr int kSecond = 60;

std::vector<std::uint8_t> box(double w, double h) {
  return et::path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close},
                       {-w / 2, -h / 2, w / 2, -h / 2, w / 2, h / 2, -w / 2, h / 2});
}

void paint(et::Package& p, std::uint32_t n, double fill, double stroke) {
  p.base(n, P::FillOpacity, constant({fill}));
  p.base(n, P::StrokeOpacity, constant({stroke}));
  p.base(n, P::StrokeWidth, constant({stroke > 0 ? 0.04 : 0}));
}

// A text of `letters` square letters 0.3 wide and 0.2 apart, centred on (x, y): the ink spans
// 0.5 * letters - 0.2.
std::uint32_t text(et::Package& p, double x, double y, int letters = 4, std::uint32_t parent = 0) {
  const std::uint32_t t = p.group(parent);
  p.pkg->composition->nodes[t]->type_name = "Text";
  p.pkg->composition->nodes[t]->key = "text" + std::to_string(t);
  p.base(t, P::Translation, constant({x, y, 0}));
  for (int k = 0; k < letters; ++k) {
    const std::uint32_t g = p.path(t, box(0.3, 0.4));
    p.base(g, P::Translation, constant({0.5 * (k - (letters - 1) / 2.0), 0, 0}));
    paint(p, g, 1, 0);
  }
  return t;
}

std::uint32_t line(et::Package& p, double x0, double y0, double x1, double y1) {
  const std::uint32_t n = p.path(0, et::path_data({V::MoveTo, V::LineTo}, {x0, y0, x1, y1}));
  p.pkg->composition->nodes[n]->type_name = "Line";
  paint(p, n, 0, 1);
  return n;
}

std::uint32_t shape(et::Package& p, double x, double y, double w, double h, double fill = 1, double stroke = 0) {
  const std::uint32_t n = p.path(0, box(w, h));
  p.base(n, P::Translation, constant({x, y, 0}));
  paint(p, n, fill, stroke);
  return n;
}

// A w by h rectangle with a hole of hw by hh in its middle, wound the other way.
std::uint32_t ring(et::Package& p, std::uint32_t parent, double w, double h, double hw, double hh) {
  const std::uint32_t n = p.path(parent, et::path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close,
                                                        V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close},
                                                       {-w / 2, -h / 2, w / 2, -h / 2, w / 2, h / 2, -w / 2, h / 2,
                                                        -hw / 2, -hh / 2, -hw / 2, hh / 2, hw / 2, hh / 2, hw / 2, -hh / 2}));
  paint(p, n, 1, 0);
  return n;
}

// Something of the scene reads `node`.
std::uint32_t read(et::Package& p, std::uint32_t node, S::ReadChannel channel) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = channel;
  p.pkg->composition->reads.push_back(std::move(r));
  return std::uint32_t(p.pkg->composition->reads.size() - 1);
}

void line_of(et::Package& p, std::uint32_t node, std::uint32_t at) {
  p.pkg->composition->nodes[node]->provenance = et::at_line(at);
}

ir::Diagnostics lint_of(et::Package& p, const std::function<void(ir::PackageBuild&)>& later = {}) {
  ir::Diagnostics d;
  auto built = et::build(p, later);
  if (!built) return d;
  auto e = et::evaluator(*built);
  if (e) lint::lint(*built->container, *e, d);
  return d;
}
ir::Diagnostics held(et::Package& p, double seconds = 3) {
  p.t().root = p.seq({p.frames(std::int64_t(seconds * kSecond))});
  return lint_of(p);
}
std::string codes(const ir::Diagnostics& d) {
  std::string out;
  for (const ir::Diagnostic& x : d.items()) out += std::string(out.empty() ? "" : " ") + std::string(x.code->code);
  return out;
}

// ---------------------------------------------------------------- text on text

TEST(Lint, TwoTextsPrintedOverEachOther) {
  et::Package p;
  const std::uint32_t under = text(p, 0, 0), over = text(p, 0.6, 0.1);
  p.pkg->composition->nodes[over]->provenance = et::at_line(77);
  const ir::Diagnostics d = held(p);
  ASSERT_EQ(codes(d), "TEXT_OVERLAP") << et::messages(d);
  const ir::Diagnostic& x = d.items()[0];
  EXPECT_EQ(x.severity(), ir::Severity::Warning);
  EXPECT_EQ(x.line, 77u) << "told of the one painted later";
  EXPECT_NE(x.node_id, 0u);
  EXPECT_NE(x.message.find("text" + std::to_string(over)), std::string::npos) << x.message;
  EXPECT_NE(x.message.find("text" + std::to_string(under)), std::string::npos) << x.message;
  EXPECT_NE(x.message.find("frames 0 to 179"), std::string::npos) << x.message;
  EXPECT_TRUE(x.measured && x.threshold);
}

TEST(Lint, TextsThatTouchCrossOrHandOverAreNotPrintedOverEachOther) {
  {
    et::Package p;  // side by side, boxes a hair into each other
    text(p, 0, 0), text(p, 1.79, 0);
    EXPECT_EQ(codes(held(p)), "");
  }
  {
    et::Package p;  // one replaces the other in place: both half there for a few frames
    const std::uint32_t a = text(p, 0, 0), b = text(p, 0.1, 0);
    const std::uint32_t before = p.frames(120), swap = p.frames(30), after = p.frames(120);
    p.t().root = p.seq({before, swap, after});
    p.tween(a, P::Opacity, swap, constant({1}), constant({0}));
    p.base(b, P::Opacity, constant({0}));
    p.tween(b, P::Opacity, swap, constant({0}), constant({1}));
    EXPECT_EQ(codes(lint_of(p)), "");
  }
  {
    et::Package p;  // one passes over the other in a third of a second
    text(p, 0, 0);
    const std::uint32_t mover = text(p, -5, 0);
    const std::uint32_t go = p.frames(60);
    p.t().root = p.seq({go, p.frames(60)});
    p.tween(mover, P::Translation, go, constant({-5, 0, 0}), constant({5, 0, 0}));
    EXPECT_EQ(codes(lint_of(p)), "");
  }
  {
    et::Package p;  // the same text twice in one place reads as one
    const std::uint32_t a = text(p, 0, 0), b = text(p, 0, 0);
    p.pkg->composition->nodes[a]->key.clear();
    p.pkg->composition->nodes[b]->key.clear();
    EXPECT_EQ(codes(held(p)), "");
  }
}

TEST(Lint, TwoTextsThatSwapPlacesInTheOrderAreOneContact) {
  et::Package p;  // 1.6 s together, each on top for half of it
  const std::uint32_t a = text(p, 0, 0), b = text(p, 0.6, 0.1);
  const std::uint32_t before = p.frames(48), after = p.frames(48);
  p.t().root = p.seq({before, after});
  p.tween(a, P::ZIndex, after, constant({1}), constant({1}));
  line_of(p, b, 77);
  const ir::Diagnostics d = lint_of(p);
  ASSERT_EQ(codes(d), "TEXT_OVERLAP") << et::messages(d);
  EXPECT_EQ(d.items()[0].line, 77u) << "told of the one that came onto the other first";
}

TEST(Lint, ATextInTheCounterOfAnOTouchesNoInk) {
  et::Package p;
  const std::uint32_t o = p.group();
  p.pkg->composition->nodes[o]->type_name = "Text";
  ring(p, o, 3, 3, 2.4, 2.4);
  line(p, -0.8, -0.8, 0.8, -0.8);
  text(p, 0, 0, 1);
  EXPECT_EQ(codes(held(p)), "");
  text(p, 1.35, 0, 1);  // on the O's side
  EXPECT_EQ(codes(held(p)), "TEXT_OVERLAP");
  et::Package through;  // the counter is all of the O's middle, and the line leaves it
  const std::uint32_t round = through.group();
  through.pkg->composition->nodes[round]->type_name = "Text";
  line(through, -3, 0, 0, 0);
  ring(through, round, 3, 3, 2.4, 2.4);
  EXPECT_EQ(codes(held(through)), "TEXT_STRUCK");
}

TEST(Lint, AContactNobodySeesIsNotReported) {
  {
    et::Package p;  // they meet past the edge, which is told of by itself
    text(p, 6.4, 0), text(p, 8.1, 0);
    EXPECT_EQ(codes(held(p)), "TEXT_PAST_FRAME OFF_FRAME");
  }
  {
    et::Package p;  // a card laid over all of it later, and one over a part of it
    line(p, -3, 0, 3, 0);
    text(p, 0, 0), text(p, 0.6, 0.1);
    shape(p, 0, 0, 7, 2);
    EXPECT_EQ(codes(held(p)), "COVERED");
  }
  {
    et::Package p;  // the card is between the two texts
    text(p, 0, 0);
    shape(p, 0, 0, 7, 2);
    text(p, 0.6, 0.1);
    EXPECT_EQ(codes(held(p)), "COVERED");
  }
}

TEST(Lint, ACrossingThatComesBackCountsAllItsPasses) {
  et::Package p;  // a label swept over another four times, 0.4 s or so each: judged unreadable by eye
  text(p, 0, 0, 2);
  const std::uint32_t mover = text(p, -2, 0, 2);
  std::vector<std::uint32_t> beats;
  for (int k = 0; k < 6; ++k) beats.push_back(p.frames(60));
  p.t().root = p.seq(beats);
  for (int k = 0; k < 6; ++k) {
    const double from = k % 2 ? 2 : -2;
    p.tween(mover, P::Translation, beats[std::size_t(k)], constant({from, 0, 0}), constant({-from, 0, 0}));
  }
  EXPECT_EQ(codes(lint_of(p)), "TEXT_OVERLAP");
}

// ---------------------------------------------------------------- lines and shapes on text

TEST(Lint, WhatBecomesATextIsThatTextOnceItIsThere) {
  // Four squares away from a text become the letters of another, which is hidden and lies over it: on their way letters of
  // nothing, and then a text printed over it. Letters that become squares over it are shapes that cover it.
  for (const bool letters : {false, true}) {
    SCOPED_TRACE(letters);
    et::Package p;
    text(p, 0, 0);
    const std::uint32_t over = text(p, 0.1, 0.1);
    const std::uint32_t go = p.frames(30), rest = p.frames(3 * kSecond);
    std::vector<std::uint32_t> now;
    if (!letters) p.base(over, P::Visible, constant({0}));
    for (std::uint32_t k = 1; k <= 4; ++k) {
      const std::uint32_t square = shape(p, 0.5 * k - 1.25, letters ? 0 : 4, 0.5, 0.5);
      if (letters) p.base(square, P::Visible, constant({0}));
      now.push_back(p.become(letters ? over + k : square, {letters ? square : over + k}, go));
    }
    p.t().root = p.seq({p.par(now), go, rest});
    const ir::Diagnostics d = lint_of(p);
    const std::string found = codes(d);
    EXPECT_NE(found.find(letters ? "TEXT_STRUCK" : "TEXT_OVERLAP"), std::string::npos) << et::messages(d);
    EXPECT_EQ(found.find(letters ? "TEXT_OVERLAP" : "TEXT_STRUCK"), std::string::npos) << et::messages(d);
    for (const ir::Diagnostic& x : d.items())
      if (std::string(x.code->code) == "TEXT_OVERLAP") {
        EXPECT_NE(x.message.find("text" + std::to_string(over)), std::string::npos) << x.message;
        EXPECT_NE(x.message.find("frames 30 to "), std::string::npos) << x.message;
      }
  }
}

TEST(Lint, ALineThroughAText) {
  et::Package p;
  line(p, -3, -1, 3, 1);
  text(p, 0, 0);
  const ir::Diagnostics d = held(p);
  ASSERT_EQ(codes(d), "TEXT_STRUCK") << et::messages(d);
  EXPECT_NE(d.items()[0].message.find("Line"), std::string::npos) << d.items()[0].message;
}

TEST(Lint, TwoLinesOfOneSourceLineAreTwoFindings) {
  et::Package p;  // a helper draws both: accepting one must leave the other
  line_of(p, line(p, -3, -1, 3, 1), 77), line_of(p, line(p, -3, 1, 3, -1), 77);
  text(p, 0, 0);
  EXPECT_EQ(codes(held(p)), "TEXT_STRUCK TEXT_STRUCK");
}

TEST(Lint, ABackingWithAHoleHidesNothingInIt) {
  et::Package p;
  line(p, -3, 0, 3, 0);
  ring(p, 0, 5, 3, 4, 2);
  text(p, 0, 0);
  EXPECT_EQ(codes(held(p)), "TEXT_STRUCK");
}

TEST(Lint, AThickLineBesideTheLettersMiddleStillCoversThem) {
  auto drawn = [](double width) {
    et::Package p;
    text(p, 0, 0);
    const std::uint32_t l = p.path(0, et::path_data({V::MoveTo, V::LineTo}, {-3, 0.3, 3, 0.3}));
    p.base(l, P::FillOpacity, constant({0}));
    p.base(l, P::StrokeOpacity, constant({1}));
    p.base(l, P::StrokeWidth, constant({width}));
    return codes(held(p));
  };
  EXPECT_EQ(drawn(0.6), "TEXT_STRUCK");
  EXPECT_EQ(drawn(0.1), "");  // a rule above the text
}

// A dot stepped along y = 0 from x = -3, 0.05 a frame, and the trail it leaves.
std::uint32_t trail(et::Package& p, std::uint32_t over) {
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  const std::uint32_t dot = p.add(std::move(k), 0, "Tracker");
  p.base(dot, P::Value, constant({-3, 0}));
  p.step(dot, P::Value, over, {(p.b.param(1) + p.b.constant(0.05)).id, (p.b.param(2) * 1.0).id});
  S::StepTrailT st;
  st.track = std::uint32_t(p.pkg->composition->tracks.size() - 1);
  S::Path2DT path;
  path.source.Set(std::move(st));
  S::NodeKindUnion t;
  t.Set(std::move(path));
  const std::uint32_t n = p.add(std::move(t), 0, "TracedPath");
  paint(p, n, 0, 1);
  return n;
}

TEST(Lint, ATrailStrikesWhatItHasReached) {
  for (const auto& [length, says] : {std::pair{180, "TEXT_STRUCK"}, std::pair{75, ""}}) {
    et::Package p;  // at the text's first letter after 42 frames
    const std::uint32_t go = p.frames(length);
    p.t().root = p.seq({go});
    trail(p, go);
    text(p, 0, 0);
    EXPECT_EQ(codes(lint_of(p)), says) << length << " frames";
  }
}

TEST(Lint, AStrikeOutABackingAndAFrameAreMeant) {
  {
    et::Package p;  // drawn over the text and no longer than it: crossing it out
    text(p, 0, 0);
    line(p, -1, -0.2, 1, 0.2);
    EXPECT_EQ(codes(held(p)), "");
  }
  {
    et::Package p;  // an opaque card between the line and the text
    line(p, -3, 0, 3, 0);
    shape(p, 0, 0, 2.4, 0.8);
    text(p, 0, 0);
    EXPECT_EQ(codes(held(p)), "");
  }
  {
    et::Package p;  // a box around it
    text(p, 0, 0);
    shape(p, 0, 0, 2.4, 0.8, 0, 1);
    EXPECT_EQ(codes(held(p)), "");
  }
  {
    et::Package p;  // half gone, as it leaves
    const std::uint32_t l = line(p, -3, 0, 3, 0);
    p.base(l, P::Opacity, constant({0.4}));
    text(p, 0, 0);
    EXPECT_EQ(codes(held(p)), "");
  }
}

TEST(Lint, ATextsOwnBackingIsNoLetterOfIt) {
  for (const double opacity : {1.0, 0.75, 0.4}) {
    et::Package p;
    line(p, -3, 0.35, 3, 0.35);  // clear of the letters, behind the backing's upper part
    line(p, -3, 0, 3, 0);
    const std::uint32_t t = p.group();
    p.pkg->composition->nodes[t]->type_name = "Text";
    const std::uint32_t backing = p.path(t, box(2.4, 0.9));
    p.pkg->composition->nodes[backing]->type_name = "BackgroundRectangle";
    paint(p, backing, opacity, 0);
    for (int k = 0; k < 4; ++k) {
      const std::uint32_t g = p.path(t, box(0.3, 0.4));
      p.base(g, P::Translation, constant({0.5 * (k - 1.5), 0, 0}));
      paint(p, g, 1, 0);
    }
    EXPECT_EQ(codes(held(p)), opacity > 0.5 ? "" : "TEXT_STRUCK") << opacity;
  }
}

TEST(Lint, ARingOrAThickLineOnSomeLettersIsNoStrikeOut) {
  et::Package ring;  // round one letter and through the next
  text(ring, 0, 0);
  shape(ring, -0.3, 0, 1.1, 0.36, 0, 1);
  EXPECT_EQ(codes(held(ring)), "TEXT_STRUCK");
  et::Package thick;  // as wide as the letters are tall: nothing left to read
  text(thick, 0, 0);
  const std::uint32_t l = line(thick, -1, 0, 1, 0);
  thick.pkg->composition->nodes[l]->properties.clear();
  thick.base(l, P::FillOpacity, constant({0}));
  thick.base(l, P::StrokeOpacity, constant({1}));
  thick.base(l, P::StrokeWidth, constant({0.3}));
  EXPECT_EQ(codes(held(thick)), "TEXT_STRUCK");
}

TEST(Lint, AStrokeUnderACardThatIsUnderTheLineStillStrikes) {
  et::Package p;  // the card is painted first: it hides nothing
  shape(p, 0, 0, 2.4, 0.8);
  line(p, -3, 0, 3, 0);
  text(p, 0, 0);
  EXPECT_EQ(codes(held(p)), "TEXT_STRUCK");
}

TEST(Lint, AShapePaintedOverSomeLetters) {
  et::Package p;
  text(p, 0, 0);
  shape(p, 1.75, 0, 2.6, 1);  // over the last letter, and beyond
  EXPECT_EQ(codes(held(p)), "TEXT_STRUCK");
  et::Package under;
  shape(under, 1.75, 0, 2.6, 1);
  text(under, 0, 0);  // the same shape beneath: a label on a region
  EXPECT_EQ(codes(held(under)), "");
}

TEST(Lint, AShapeDrawnBesideAnotherCoversWhatItIsDrawnOver) {
  for (const bool behind : {false, true}) {
    et::Package p;
    const std::uint32_t over = shape(p, 1.75, 0, 2.6, 1);  // before the text, so under it, but for its order
    const std::uint32_t words = text(p, 0, 0);
    p.pkg->composition->nodes[over]->order_by.emplace_back(words, behind ? S::OrderSide::Behind : S::OrderSide::InFront);
    p.base(over, P::Order, constant({1}));
    EXPECT_EQ(codes(held(p)), behind ? "" : "TEXT_STRUCK");
  }
}

TEST(Lint, AShapePaintedOverPartOfOneLetter) {
  for (const auto& [x, says] : {std::pair{0.55, "TEXT_STRUCK"}, std::pair{0.45, "TEXT_STRUCK"}, std::pair{0.0, "COVERED"}, std::pair{0.63, ""}}) {
    et::Package p;  // the letter is 0.3 wide, the shape 1: over less than half of it, more, all, a graze
    text(p, 0, 0, 1);
    shape(p, x, 0, 1, 1);
    EXPECT_EQ(codes(held(p)), says) << x;
  }
}

TEST(Lint, AnAxisAndItsOwnNumeralsAndAPlanesGridAreMeant) {
  et::Package p;
  const std::uint32_t axes = p.group();
  p.pkg->composition->nodes[axes]->type_name = "Axes";
  const std::uint32_t axis = p.path(axes, et::path_data({V::MoveTo, V::LineTo}, {-9, 0, 9, 0}));
  p.pkg->composition->nodes[axis]->type_name = "NumberLine";
  paint(p, axis, 0, 1);
  text(p, 0, 0, 1, axis);
  text(p, 7.1, 0, 1, axis);  // its last numeral, half past the edge
  EXPECT_EQ(codes(held(p)), "");
  text(p, -3, 0);  // a caption set on the axis is not
  EXPECT_EQ(codes(held(p)), "TEXT_STRUCK");
}

// ---------------------------------------------------------------- the frame's edge

TEST(Lint, TextPastTheFramesEdge) {
  et::Package p;  // the frame's half width is 7.11; the ink ends at 6.4 + 0.9
  text(p, 6.4, 0);
  const ir::Diagnostics d = held(p);
  ASSERT_EQ(codes(d), "TEXT_PAST_FRAME") << et::messages(d);
  EXPECT_NEAR(*d.items()[0].measured, 0.19, 0.01);
  et::Package between;  // the edge falls in the gap before the last letter, which is lost whole
  text(between, 6.51, 0);
  EXPECT_EQ(codes(held(between)), "TEXT_PAST_FRAME");
  et::Package clear;  // 0.04 inside, five pixels: near, not cut
  text(clear, 6.17, 0);
  EXPECT_EQ(codes(held(clear)), "");
  et::Package masked;  // a cover as large as the frame: nothing of the text is left to be cut
  text(masked, 6.6, 0);
  shape(masked, 0, 0, 14.3, 8.1);
  EXPECT_EQ(codes(held(masked)), "COVERED");
}

TEST(Lint, ANumeralPastTheEdgeIsMeantOnlyWhereItsAxisGoesOn) {
  for (const double end : {7.0, 7.2}) {
    et::Package p;
    const std::uint32_t axis = p.group();
    p.pkg->composition->nodes[axis]->type_name = "NumberLine";
    paint(p, p.path(axis, et::path_data({V::MoveTo, V::LineTo}, {0, 0, end, 0})), 0, 1);
    text(p, 7.0, -0.5, 1, axis);
    EXPECT_EQ(codes(held(p)), end < 7.1 ? "TEXT_PAST_FRAME" : "");
  }
}

TEST(Lint, AnAxissNamePastTheEdgeIsNoNumeral) {
  et::Package p;
  const std::uint32_t axes = p.group();
  p.pkg->composition->nodes[axes]->type_name = "Axes";
  const std::uint32_t axis = p.path(axes, et::path_data({V::MoveTo, V::LineTo}, {-7.2, 0, 7.2, 0}));
  p.pkg->composition->nodes[axis]->type_name = "NumberLine";
  paint(p, axis, 0, 1);
  text(p, 7.0, 0.5, 1, axes);
  EXPECT_EQ(codes(held(p)), "TEXT_PAST_FRAME");
}

TEST(Lint, ALabelThatDipsPastTheEdgeAndComesBackIsCut) {
  // From inside to `far`, and back or gone; the ink is 1.8 wide and the frame ends at 7.11.
  auto dips = [](double far, bool back, int going = 30) {
    et::Package p;
    const std::uint32_t t = text(p, 5, 0), out = p.frames(going), home = p.frames(going), after = p.frames(60);
    p.t().root = p.seq({p.frames(30), out, home, after});
    p.tween(t, P::Translation, out, constant({5, 0, 0}), constant({far, 0, 0}));
    p.tween(t, P::Translation, home, constant({far, 0, 0}), constant({back ? 5.0 : 2 * far - 5, 0, 0}));
    return codes(lint_of(p));
  };
  EXPECT_EQ(dips(7, true), "TEXT_PAST_FRAME");
  EXPECT_EQ(dips(7, false), "");
  EXPECT_EQ(dips(6.2, true), "");
  EXPECT_EQ(dips(6.35, true, 100), "");                 // under half of its last letter
  EXPECT_EQ(dips(6.45, true, 100), "TEXT_PAST_FRAME");  // most of it, and little of the text
}

TEST(Lint, NumbersAlongALineThatRunsOutOfTheFrameAreNoLoss) {
  const auto labels = [](const std::vector<double>& places, const std::string& says, bool grouped = true, double end = 40,
                         const char* in = "VGroup") {
    et::Package p;
    p.t().root = p.seq({p.frames(60)});
    line(p, -5, -0.5, end, -0.5);
    const std::uint32_t row = p.group(), other = p.group();
    p.pkg->composition->nodes[row]->type_name = in;
    std::vector<et::HandEquation> all;
    for (const double x : places) {
      all.push_back(et::three_items(p, false));
      S::NodeT& n = *p.pkg->composition->nodes[all.back().node];
      n.kind.AsEquation()->source = says;
      n.parent = std::int32_t(grouped || x < 7 ? row : other);
      n.provenance = et::at_line(77);
      p.base(all.back().node, P::Translation, constant({x, 0, 0}));
      p.base(all.back().node, P::Scale, constant({0.2, 0.2, 1}));
    }
    auto built = et::build_typeset(p, [&](ir::PackageBuild& pb) { for (const auto& h : all) h.typeset(pb); });
    if (!built) return std::string("does not build");
    auto e = et::evaluator(*built);
    ir::Diagnostics d;
    lint::lint(*built->container, *e, d);
    return codes(d);
  };
  EXPECT_EQ(labels({-4, 0, 4, 20, 30}, "123"), "");
  EXPECT_EQ(labels({0, 4, 20}, "123"), "OFF_FRAME");           // two are no row
  EXPECT_EQ(labels({-4, 0, 4, 20}, "abc"), "OFF_FRAME");       // a word is lost
  EXPECT_EQ(labels({-4, 0, 4, 20}, "123", false), "OFF_FRAME");  // another group's
  EXPECT_EQ(labels({-4, 0, 4, 20}, "123", true, 5), "OFF_FRAME");  // the line ends in the frame
  EXPECT_EQ(labels({-4, 0, 4, 20}, "123", true, 40, "Table"), "OFF_FRAME");
}

TEST(Lint, ATextThatFadesOrGrowsAsItGoesIsNotCut) {
  for (const bool grows : {false, true}) {
    et::Package p;
    const std::uint32_t t = text(p, grows ? 0 : 5, 0), out = p.frames(50);
    p.t().root = grows ? p.seq({p.frames(60), out}) : p.seq({p.frames(60), out, p.frames(60)});
    if (grows) {
      p.tween(t, P::Scale, out, constant({1, 1, 1}), constant({16, 16, 1}));  // to the cut, never all outside
    } else {
      p.tween(t, P::Translation, out, constant({5, 0, 0}), constant({7.4, 0, 0}));
      p.tween(t, P::Opacity, out, constant({1}), constant({0}));
      p.tween(t, P::Visible, p.t().intervals[p.t().root]->children.back(), constant({0}), constant({0}));
    }
    EXPECT_EQ(codes(lint_of(p)), "") << grows;
  }
}

TEST(Lint, AHiddenTextsBackingIsHiddenWithIt) {
  et::Package p;  // read by its value: a place kept
  const std::uint32_t t = text(p, 0, 0), backing = p.path(t, box(2.4, 0.9));
  p.pkg->composition->nodes[backing]->type_name = "BackgroundRectangle";
  paint(p, backing, 1, 0);
  p.base(t, P::Opacity, constant({0}));
  EXPECT_EQ(codes(held(p)), "NEVER_SHOWN");
  read(p, t, S::ReadChannel::World);
  EXPECT_EQ(codes(held(p)), "");
}

TEST(Lint, APointOfLightInSpaceIsNoDrawingThatNobodySees) {
  for (const bool deep : {true, false}) {
    et::Package p;
    if (deep) p.base(p.camera(), P::Translation, constant({0, 0, 9}));
    const std::uint32_t star = p.density(S::DensityKind::Point);
    if (!deep) p.base(star, P::Translation, constant({30, 0, 0}));
    paint(p, p.path(star, box(.1, .1)), 1, 0);
    EXPECT_EQ(codes(held(p)), deep ? "" : "OFF_FRAME");
  }
}

TEST(Lint, ALettersStrokeCountsAtTheEdge) {
  for (const auto& [opacity, says] : {std::pair{1.0, "TEXT_PAST_FRAME"}, std::pair{0.0, ""}}) {
    et::Package p;  // the outline ends 0.04 inside, its stroke 0.06 past the edge
    const std::uint32_t t = p.group();
    p.pkg->composition->nodes[t]->type_name = "Text";
    p.base(t, P::Translation, constant({6.57, 0, 0}));
    const std::uint32_t g = p.path(t, box(1, 1));
    p.base(g, P::FillOpacity, constant({1}));
    p.base(g, P::StrokeOpacity, constant({opacity}));
    p.base(g, P::StrokeWidth, constant({0.2}));
    EXPECT_EQ(codes(held(p)), says) << opacity;
  }
}

TEST(Lint, TextThatSlidesInIsNotPastTheEdge) {
  et::Package p;
  const std::uint32_t t = text(p, 0, 0);
  const std::uint32_t in = p.frames(45);
  p.t().root = p.seq({in, p.frames(120)});
  p.tween(t, P::Translation, in, constant({-10, 0, 0}), constant({0, 0, 0}));
  EXPECT_EQ(codes(lint_of(p)), "");
}

// ---------------------------------------------------------------- never seen

TEST(Lint, WhatNeverReachesTheFrameIsReportedOnceForItsLine) {
  et::Package p;
  std::vector<std::uint32_t> made;
  for (int k = 0; k < 5; ++k) made.push_back(shape(p, -20 - 3 * k, 0, 1, 1));
  for (std::uint32_t n : made) p.pkg->composition->nodes[n]->provenance = et::at_line(77);
  const ir::Diagnostics d = held(p);
  ASSERT_EQ(codes(d), "OFF_FRAME") << et::messages(d);
  EXPECT_EQ(d.items()[0].line, 77u);
  EXPECT_NE(d.items()[0].message.find("4 more"), std::string::npos) << d.items()[0].message;

  // One of them in the frame, and the others are a pattern's outer parts.
  p.base(made[0], P::Rotation, constant({0, 0, 0, 1}));
  p.pkg->composition->nodes[shape(p, 0, 0, 1, 1)]->provenance = et::at_line(77);
  EXPECT_EQ(codes(held(p)), "");

  const std::uint32_t t = text(p, 30, 0);  // a text answers for itself
  p.pkg->composition->nodes[t]->provenance = et::at_line(77);
  EXPECT_EQ(codes(held(p)), "OFF_FRAME");
}

TEST(Lint, WhatPassesThroughTheFrameBetweenTwoSamplesIsSeen) {
  et::Package p;  // on screen for three frames only, 61 to 63: none a multiple of 6
  const std::uint32_t n = shape(p, 0, 0, 1, 1);
  const std::uint32_t before = p.frames(61), shown = p.frames(3), after = p.frames(56);
  p.t().root = p.seq({before, shown, after});
  p.base(n, P::Visible, constant({0}));
  p.tween(n, P::Visible, shown, constant({1}), constant({1}));
  p.tween(n, P::Visible, after, constant({0}), constant({0}));
  EXPECT_EQ(codes(lint_of(p)), "");
}

TEST(Lint, HiddenThroughoutIsNeverShown) {
  et::Package p;
  const std::uint32_t n = shape(p, 0, 0, 1, 1);
  p.base(n, P::Opacity, constant({0}));
  EXPECT_EQ(codes(held(p)), "NEVER_SHOWN");
  et::Package anchor;  // no paint of its own: a place kept, not a thing to show
  shape(anchor, 0, 0, 1, 1, 0, 0);
  EXPECT_EQ(codes(held(anchor)), "");
}

TEST(Lint, ASheetOverTheWholePictureIsToldOfOnce) {
  auto street = [](double z, double opacity = 1, double width = 14.3) {
    et::Package p;
    const std::uint32_t sky = shape(p, 0, 0, width, 8.1, opacity);
    p.pkg->composition->nodes[sky]->type_name = "Rectangle";
    line_of(p, sky, 12);
    p.base(sky, P::ZIndex, constant({z}));
    for (int k = 0; k < 4; ++k) line_of(p, shape(p, 2 * k, 0, 1, 1), 20);
    line_of(p, shape(p, 0, -3, 80, 1), 30);  // on past both edges
    line_of(p, text(p, 0, 2), 40);
    return held(p);
  };
  const ir::Diagnostics d = street(1);
  ASSERT_EQ(codes(d), "COVERED") << et::messages(d);
  EXPECT_EQ(d.items()[0].line, 12u);
  EXPECT_NE(d.items()[0].message.find("and 3 more in every frame"), std::string::npos) << d.items()[0].message;
  EXPECT_EQ(codes(street(-1)), "");
  EXPECT_EQ(codes(street(1, 0.9)), "");       // a dark glass
  EXPECT_EQ(codes(street(1, 1, 5)), "COVERED");  // only the text is all under it
  et::Package tint;  // it darkens what it lies on
  shape(tint, 0, 0, 1, 1);
  tint.pkg->composition->nodes[shape(tint, 0, 0, 14.3, 8.1)]->blend = S::BlendMode::Multiply;
  EXPECT_EQ(codes(held(tint)), "");
}

TEST(Lint, AGroupsClipOrMaskIsNoThingHidden) {
  for (const auto part : {S::Part::Clip, S::Part::Mask, S::Part::Content})
    for (const bool card : {false, true}) {
      et::Package p;
      const std::uint32_t g = p.group(), clip = p.path(g, box(1, 1));
      paint(p, clip, 1, 0);
      p.pkg->composition->nodes[clip]->part = part;
      if (card) shape(p, 0, 0, 3, 3);
      EXPECT_EQ(codes(held(p)), card && part == S::Part::Content ? "COVERED" : "") << int(part);
    }
}

TEST(Lint, WhatIsSeenForAFrameOrBesideItsCoverIsNotCovered) {
  for (const int late : {0, 1}) {  // the sheet comes on a frame after the square, or with it
    et::Package p;
    shape(p, 0, 0, 1, 1);
    const std::uint32_t sheet = shape(p, 0, 0, 14.3, 8.1);
    const std::uint32_t before = p.frames(late), after = p.frames(60);
    p.t().root = p.seq({before, after});
    p.base(sheet, P::Visible, constant({0}));
    p.tween(sheet, P::Visible, after, constant({1}), constant({1}));
    EXPECT_EQ(codes(lint_of(p)), late ? "" : "COVERED") << late;
  }
  et::Package p;  // its outline shows round a fill of its own size
  shape(p, 0, 0, 1, 1, 1, 1);
  shape(p, 0, 0, 1, 1);
  EXPECT_EQ(codes(held(p)), "");
  et::Package some;  // one line's parts, and one of them beside the card
  for (const double x : {0., 0.5, 4.}) line_of(some, shape(some, x, 0, 0.3, 0.3), 20);
  shape(some, 0, 0, 3, 3);
  EXPECT_EQ(codes(held(some)), "");
}

TEST(Lint, ATextNeverShownWhoseWordsAnotherShowsKeepsAPlace) {
  for (const bool shown : {true, false}) {
    et::Package p;
    p.t().root = p.seq({p.frames(60)});
    const et::HandEquation one = et::three_items(p, false), spare = et::three_items(p, false);
    p.base(spare.node, P::Opacity, constant({0}));
    if (!shown) p.base(one.node, P::Opacity, constant({0}));
    auto built = et::build_typeset(p, [&](ir::PackageBuild& pb) { one.typeset(pb), spare.typeset(pb); });
    ASSERT_TRUE(built);
    auto e = et::evaluator(*built);
    ASSERT_TRUE(e);
    ir::Diagnostics d;
    lint::lint(*built->container, *e, d);
    EXPECT_EQ(codes(d).empty(), shown) << et::messages(d);
  }
}

TEST(Lint, OnlyAStrokeThatShowsReachesTheFrame) {
  for (const auto& [opacity, says] : {std::pair{1.0, ""}, std::pair{0.0, "OFF_FRAME"}}) {
    et::Package p;  // 0.39 outside, with a stroke 0.5 wide on each side of its outline
    const std::uint32_t n = p.path(0, box(1, 1));
    p.base(n, P::Translation, constant({-8, 0, 0}));
    p.base(n, P::FillOpacity, constant({1}));
    p.base(n, P::StrokeOpacity, constant({opacity}));
    p.base(n, P::StrokeWidth, constant({1}));
    EXPECT_EQ(codes(held(p)), says) << opacity;
  }
}

TEST(Lint, WhatIsReadIsExcusedWhenHiddenAndNotWhenDrawnOffTheFrame) {
  et::Package off;
  read(off, text(off, 30, 0), S::ReadChannel::Property);
  EXPECT_EQ(codes(held(off)), "OFF_FRAME");
  // A box is made of all that is in the node; a value or a place is the node's alone.
  for (const auto& [channel, says] : {std::pair{S::ReadChannel::Property, "NEVER_SHOWN"}, std::pair{S::ReadChannel::World, "NEVER_SHOWN"},
                                      std::pair{S::ReadChannel::AnchorBox, ""}, std::pair{S::ReadChannel::PointsBox, ""}}) {
    et::Package p;
    const std::uint32_t group = p.group();
    p.base(group, P::Opacity, constant({0}));
    paint(p, p.path(group, box(1, 1)), 1, 0);
    read(p, group, channel);
    EXPECT_EQ(codes(held(p)), says) << int(channel);
  }
  et::Package number;  // a live number is a group of digits, read by the group
  const std::uint32_t n = text(number, 0, 0);
  number.base(n, P::Opacity, constant({0}));
  read(number, n, S::ReadChannel::World);
  EXPECT_EQ(codes(held(number)), "");
}

// ---------------------------------------------------------------- the settled frames

std::vector<std::int64_t> settled(et::Package& p) {
  auto built = et::build(p);
  auto e = et::evaluator(*built);
  return lint::settled_frames(*built->container, *e);
}

// Every frame is the last sample of a rest: samples are six frames apart at 60 fps.
// A square that moves for half a second, a narration from 1 s (its last word ends at 3.5 s), a
// second move `next` seconds in, and five seconds of nothing at the end.
ir::Diagnostics quiet(double next, const std::function<void(et::Package&)>& change = {}, bool narrated = true,
                      const std::function<void(ir::PackageBuild&)>& later = {}) {
  et::Package p;
  const std::uint32_t a = shape(p, 0, 0, 1, 1);
  const std::uint32_t first = p.frames(kSecond / 2), hold = p.frames(std::llround((next - 0.5) * kSecond)),
                      second = p.frames(kSecond / 2), close = p.frames(5 * kSecond);
  p.t().intervals[first]->provenance = et::at_line(40);
  const std::uint32_t lead = p.frames(kSecond), voice = p.frames(3 * kSecond, "voice");
  p.t().root = p.par({p.seq({first, hold, second, close}), p.seq({lead, voice})});
  p.tween(a, P::Translation, first, constant({0, 0, 0}), constant({1, 0, 0}));
  p.tween(a, P::Translation, second, constant({1, 0, 0}), constant({2, 0, 0}));
  if (narrated) lint::test::narrate(p, voice, true);
  if (change) change(p);
  return lint_of(p, later);
}

TEST(Lint, NothingMovesAndNobodySpeaks) {
  const ir::Diagnostics d = quiet(9);
  ASSERT_EQ(d.items().size(), 1u) << et::messages(d);  // the hold the film closes on is meant
  EXPECT_EQ(d.items()[0].code->code, "DEAD_AIR");
  // The second move starts on frame 540, where the square still stands as it stood.
  EXPECT_NE(d.items()[0].message.find("for 5.5 s (frames 210 to 540)"), std::string::npos) << d.items()[0].message;
  EXPECT_EQ(d.items()[0].line, 40u);  // the move before it
}

TEST(Lint, AShadersPaintWhoseValuesMoveIsMotion) {
  const auto hatched = [](double gap, bool lit) {
    return quiet(9, [&](et::Package& p) {
      const auto ink = p.shader(S::ShaderPoint::Paint, "Hatch"), value = p.shader_value(ink, "gap", {1});
      const auto n = shape(p, -3, 0, 1, 1);
      if (lit) {
        const std::uint32_t zero = p.b.constant(0).id, one = p.b.constant(1).id;
        const auto paint = p.form_paint(p.form({zero, zero, zero, one}, {S::FormPieceT{}}), {0, 0, 0});
        p.form_light(paint, p.form_lamp({1, 1, 1}), p.stop_list({{0, {1, 1, 1}}, {1, {1, 1, 1}, 0}}));
        auto& base = p.pkg->composition->nodes[paint]->kind.AsFormPaint()->base;
        base = std::make_unique<S::PaintUseT>(), base->node = ink;
        p.paint_with(n, true, paint);
      } else {
        p.paint_with(n, true, ink);
      }
      const std::uint32_t all = p.frames(10 * kSecond), rest = p.elastic(0);
      p.t().intervals[p.t().root]->children.push_back(p.seq({all, rest}));
      p.tween(value, P::ShaderElement, all, constant({1, 0, 0, 0}), constant({gap, 0, 0, 0}));
    }, true, [](ir::PackageBuild& pb) { et::add_shaders(pb, {{"Hatch", {et::shader_field("gap", S::ShaderFieldType::Float)}}}); });
  };
  for (const bool lit : {false, true}) {
    EXPECT_EQ(codes(hatched(5, lit)), "") << lit;
    EXPECT_EQ(codes(hatched(1, lit)), "DEAD_AIR") << lit;
  }
}

TEST(Lint, AGradientThatMovesIsMotion) {
  const auto sky = [](bool moves) {
    return quiet(9, [&](et::Package& p) {
      const auto g = p.gradient<S::LinearGradientT>(p.stop_list({{0, {1, 0, 0}}, {1, {0, 0, 1}}}), {0, 0, 0}, {1, 0, 0});
      p.paint_with(shape(p, -3, 0, 1, 1), true, g);
      const std::uint32_t all = p.frames(10 * kSecond), rest = p.elastic(0);
      p.t().intervals[p.t().root]->children.push_back(p.seq({all, rest}));
      p.tween(g, P::GradientTo, all, constant({1, 0, 0}), constant({moves ? 5.0 : 1.0, 0, 0}));
    });
  };
  EXPECT_EQ(codes(sky(true)), "");
  EXPECT_EQ(codes(sky(false)), "DEAD_AIR");
}

TEST(Lint, AnImageThatSlidesOnASurfaceIsMotion) {
  const auto belt = [](bool moves) {
    return quiet(9, [&](et::Package& p) {
      p.camera();
      const std::uint32_t mesh = p.surface(0, p.b.param(0), p.b.param(1), p.b.param(0)), image = p.image_paint(et::image_data(2, 1, std::vector<std::uint8_t>(8, 200)));
      auto map = std::make_unique<S::SurfaceMapT>();
      map->paint = std::make_unique<S::PaintUseT>();
      map->paint->node = image;
      p.pkg->composition->nodes[mesh]->kind.AsSurface()->maps.push_back(std::move(map));
      const std::uint32_t all = p.frames(10 * kSecond), rest = p.elastic(0);
      p.t().intervals[p.t().root]->children.push_back(p.seq({all, rest}));
      p.tween(image, P::Translation, all, constant({0, 0, 0}), constant({moves ? 5.0 : 0.0, 0, 0}));
    });
  };
  EXPECT_EQ(codes(belt(true)), "");
  EXPECT_EQ(codes(belt(false)), "DEAD_AIR");
}

// A shader over the whole frame with one number, for build(): what lint knows of what it draws.
std::uint32_t tint(et::Package& p) {
  const std::uint32_t effect = p.shader(S::ShaderPoint::FrameEffect, "Tint", "tint");
  p.pkg->composition->effects = {effect};
  return p.shader_value(effect, "amount", {0});
}
void compiled(ir::PackageBuild& pb) { et::add_shaders(pb, {{"Tint", {et::shader_field("amount", S::ShaderFieldType::Float)}}}); }

TEST(Lint, ASilenceIsToldWhereOnlyAShaderMovesAndSaysSo) {
  for (const bool moves : {true, false}) {
    const ir::Diagnostics d = quiet(9, [&](et::Package& p) {
      const std::uint32_t amount = tint(p), all = p.frames(10 * kSecond), rest = p.elastic(0);
      p.t().intervals[p.t().root]->children.push_back(p.seq({all, rest}));
      p.tween(amount, P::ShaderElement, all, constant({0, 0, 0, 0}), constant({moves ? 5.0 : 0.0, 0, 0, 0}));
    }, true, compiled);
    ASSERT_EQ(codes(d), "DEAD_AIR");
    const std::string& m = d.items()[0].message;
    EXPECT_EQ(m.find("nothing changes but what a shader draws for 5.5 s") != std::string::npos, moves) << m;
    EXPECT_NE(m.find(", after \"then a quarter\""), std::string::npos) << m;  // where to find it in the script
  }
}

TEST(Lint, CopiesThatGoTheirWayAreMotionAndStandNowhereElse) {
  // A mark copied for the rows of a table, itself far outside the frame, whose place along the way is a formula of the time.
  const auto flow = [](bool moves) {
    return quiet(9, [&](et::Package& p) {
      S::TableT t;
      t.rows = 5;
      auto at = std::make_unique<S::ColumnT>();
      at->name = "at", at->kind = S::ColumnKind::Place, at->width = 2, at->source = S::ColumnSource::Formula;
      at->formula = std::make_unique<S::ExprRefT>();
      at->formula->outputs = {(p.b.param(0) - 30. + (moves ? p.b.time() * .1 : p.b.constant(0))).id, p.b.constant(-3).id};
      t.columns.push_back(std::move(at));
      S::NodeKindUnion k, u;
      k.Set(std::move(t));
      S::CopiesT c;
      c.table = p.add(std::move(k), 0, "Table"), c.place = 0;
      u.Set(std::move(c));
      const std::uint32_t copies = p.add(std::move(u), 0, "Copies");
      const std::uint32_t mark = p.path(copies, box(0.2, 0.2));
      paint(p, mark, 1, 0);
      p.base(mark, P::Translation, constant({30, 0, 0}));
    });
  };
  EXPECT_EQ(codes(flow(true)), "");
  EXPECT_EQ(codes(flow(false)), "DEAD_AIR");
}

TEST(Lint, ACutThatGoesThroughABodyIsMotion) {
  const auto cut = [](double to, bool recoloured) {
    return quiet(9, [&](et::Package& p) {
      p.camera();
      const std::uint32_t mesh = p.surface(0, p.b.param(0), p.b.param(1), p.b.param(0));
      S::NodeKindUnion k;
      k.Set(S::CutterT{});
      const std::uint32_t cutter = p.add(std::move(k), 0, "HalfSpace");
      p.pkg->composition->nodes[mesh]->cut_by = {cutter}, p.pkg->composition->nodes[mesh]->kind.AsSurface()->body = true;
      p.base(mesh, P::CutColor, constant({1, 0, 0}));
      const std::uint32_t all = p.frames(10 * kSecond), rest = p.elastic(0);
      p.t().intervals[p.t().root]->children.push_back(p.seq({all, rest}));
      p.tween(cutter, P::Translation, all, constant({0, 0, 0}), constant({0, 0, to}));
      p.tween(mesh, P::CutColor, all, constant({1, 0, 0}), constant({1, recoloured ? 1.0 : 0.0, 0}));
    });
  };
  EXPECT_EQ(codes(cut(1, false)), "");
  EXPECT_EQ(codes(cut(0, true)), "");
  EXPECT_EQ(codes(cut(0, false)), "DEAD_AIR");
}

TEST(Lint, ATextInAGroupFadedAsOneTouchesNothing) {
  const auto under = [](double outer, double inner) {
    et::Package p;
    text(p, 0, 0);
    const auto g = p.group(), h = p.group(g);
    p.base(g, P::LayerOpacity, constant({outer}));
    p.base(h, P::LayerOpacity, constant({inner}));
    text(p, 0.6, 0.1, 4, h);
    return codes(held(p)).find("TEXT_OVERLAP") != std::string::npos;
  };
  EXPECT_TRUE(under(1, 1));
  EXPECT_FALSE(under(0, 1));
  EXPECT_FALSE(under(0.6, 0.6));  // 0.36 of it shows
}

TEST(Lint, ATextIsAsFaintAsTheLayersItStandsInAndThoseItLeft) {
  // Two texts on each other, one of them drawn beside a shape: which layer holds it, and which the shape. Each layer
  // fades by its LayerOpacity, or as one picture by its Opacity.
  P fade = P::LayerOpacity;
  const auto under = [&](double texts, double shapes, bool nested = false) {
    et::Package p;
    text(p, 0, 0);
    const auto g = p.group(), h = p.group(nested ? g : 0);
    p.base(g, fade, constant({texts}));
    p.base(h, fade, constant({shapes}));
    if (fade == P::Opacity) p.pkg->composition->nodes[g]->isolate = p.pkg->composition->nodes[h]->isolate = true;
    const auto other = shape(p, 5, 3, 1, 1);
    p.pkg->composition->nodes[other]->parent = std::int32_t(h);
    const auto words = text(p, 0.6, 0.1, 4, g);
    p.pkg->composition->nodes[words]->order_by.emplace_back(other, S::OrderSide::InFront);
    p.base(words, P::Order, constant({1}));
    return codes(held(p)).find("TEXT_OVERLAP") != std::string::npos;
  };
  for (const P by : {P::LayerOpacity, P::Opacity}) {
    fade = by;
    EXPECT_TRUE(under(1, 1));
    EXPECT_FALSE(under(0, 1));
    EXPECT_FALSE(under(1, 0));
    EXPECT_FALSE(under(0.6, 0.6));     // 0.36 of it shows
    EXPECT_TRUE(under(0.6, 1, true));  // one fade over both is not taken twice
  }
}

TEST(Lint, AFillThatBlendsOrThinsOutHidesNothing) {
  const auto under = [](const std::function<void(et::Package&, std::uint32_t)>& change) {
    et::Package p;  // two texts on each other, and a square over both
    text(p, 0, 0), text(p, 0.6, 0.1);
    const auto over = shape(p, 0, 0, 8, 8);
    change(p, over);
    return codes(held(p));
  };
  const auto graded = [](double alpha) {
    return [=](et::Package& p, std::uint32_t n) {
      p.paint_with(n, true, p.gradient<S::LinearGradientT>(p.stop_list({{0, {1, 0, 0}}, {1, {0, 0, 1}, alpha}}), {-4, 0, 0}, {4, 0, 0}));
    };
  };
  EXPECT_EQ(under([](et::Package&, std::uint32_t) {}).find("TEXT_OVERLAP"), std::string::npos);
  EXPECT_EQ(under(graded(1)).find("TEXT_OVERLAP"), std::string::npos);
  EXPECT_NE(under(graded(0)).find("TEXT_OVERLAP"), std::string::npos);
  EXPECT_NE(under([](et::Package& p, std::uint32_t n) { p.pkg->composition->nodes[n]->blend = S::BlendMode::Plus; }).find("TEXT_OVERLAP"),
            std::string::npos);
}

TEST(Lint, AShortPauseASceneWithoutSpeechAndAMovingOneAreNotDeadAir) {
  EXPECT_EQ(et::messages(quiet(7)), "");
  EXPECT_EQ(et::messages(quiet(9, {}, false)), "");
  EXPECT_EQ(et::messages(quiet(9, [](et::Package& p) {
    const std::uint32_t dot = shape(p, -3, 0, 0.2, 0.2), wait = p.frames(6 * kSecond), blink = p.frames(12), rest = p.elastic(0);
    p.t().intervals[p.t().root]->children.push_back(p.seq({wait, blink, rest}));
    p.tween(dot, P::Opacity, blink, constant({1}), constant({0.5}));
  })), "");
  // A clip that came without its words: it may speak to its end, at 4 s.
  auto wordless = [](et::Package& p) { p.pkg->composition->narrations[0]->words.clear(); };
  EXPECT_EQ(et::messages(quiet(7.8, wordless)), "");
  EXPECT_NE(et::messages(quiet(7.8)), "");
}

// Water that a data file moves is no rest, though its record stays the same; once it is held it is one.
TEST(Lint, AMeshWhosePointsAreDataOverTimeMovesAsItsSamplesDo) {
  const auto still = [](const auto& seconds) {
    et::Sheet s;
    s.along(et::expr({seconds(s.b).id}));
    const auto built = et::build(s);
    EXPECT_TRUE(built && built->container);
    const auto e = et::evaluator(*built);
    std::int64_t frames = 0;
    for (const lint::Stretch& r : lint::stills(*built->container, *e, {0, 170}, 1)) frames += r.last - r.first + 1;
    return frames;
  };
  EXPECT_EQ(still([](auto& b) { return b.time(); }), 0);
  EXPECT_EQ(still([](auto& b) { return b.constant(1.5); }), 171);
}

// A square, and a dot shown only in the frames [from, from + length) of ten seconds, in which "Half" is
// said in the first and nothing after.
ir::Diagnostics blink(std::int64_t from, std::int64_t length) {
  et::Package p;
  shape(p, 0, 0, 1, 1);
  const std::uint32_t dot = shape(p, -3, 0, 0.2, 0.2);
  const std::uint32_t before = p.frames(from), on = p.frames(length), after = p.frames(10 * kSecond - from - length);
  const std::uint32_t voice = p.frames(3 * kSecond, "voice");
  p.t().root = p.par({p.seq({before, on, after}), p.seq({voice, p.frames(7 * kSecond)})});
  p.base(dot, P::Visible, constant({0}));
  p.tween(dot, P::Visible, on, constant({1}), constant({1}));
  p.tween(dot, P::Visible, after, constant({0}), constant({0}));
  lint::test::narrate(p, voice, true);
  p.pkg->composition->narrations[0]->words.resize(1);  // to 1 s
  return lint_of(p);
}

TEST(Lint, DeadAirIsMeasuredToTheFrame) {
  // Four seconds to the frame, wherever it lies between two instants looked at; and one frame less.
  for (std::int64_t from = 61; from < 67; ++from) {
    const ir::Diagnostics d = blink(from, 240);
    ASSERT_EQ(codes(d), "DEAD_AIR") << from;
    EXPECT_NE(d.items()[0].message.find("for 4.0 s (frames " + std::to_string(from) + " to " + std::to_string(from + 239) + ")"),
              std::string::npos) << d.items()[0].message;
    EXPECT_EQ(codes(blink(from, 239)), "");
  }
}

TEST(Lint, AFlashBetweenTwoInstantsBreaksDeadAir) {
  EXPECT_EQ(codes(blink(361, 3)), "DEAD_AIR");  // five seconds before it, and what follows is the close
  EXPECT_EQ(codes(quiet(9, [](et::Package& p) {  // 2.7 s on either side
    const std::uint32_t dot = shape(p, -3, 0, 0.2, 0.2), wait = p.frames(373), flash = p.frames(3), rest = p.elastic(0);
    p.t().intervals[p.t().root]->children.push_back(p.seq({wait, flash, rest}));
    p.tween(dot, P::Opacity, flash, constant({0.5}), constant({0.5}));
    p.tween(dot, P::Opacity, rest, constant({1}), constant({1}));
  })), "");
}

TEST(Lint, WhatChangesOutsideTheFrameDoesNotBreakDeadAir) {
  // A dot 0.2 wide at 7.3 begins at 7.2, and the frame ends at 7.11; its stroke may reach in.
  auto beside = [](double stroke) {
    return codes(quiet(9, [&](et::Package& p) {
      const std::uint32_t dot = p.path(0, box(0.2, 0.2)), wait = p.frames(6 * kSecond), blink = p.frames(12), rest = p.elastic(0);
      p.base(dot, P::Translation, constant({7.3, 0, 0}));
      p.base(dot, P::FillOpacity, constant({1}));
      p.base(dot, P::StrokeWidth, constant({stroke}));
      p.base(dot, P::StrokeOpacity, constant({1}));
      p.t().intervals[p.t().root]->children.push_back(p.seq({wait, blink, rest}));
      p.tween(dot, P::Opacity, blink, constant({1}), constant({0.5}));
    }));
  };
  EXPECT_EQ(beside(0), "DEAD_AIR OFF_FRAME");
  EXPECT_EQ(beside(0.3), "");
}

TEST(Lint, DeadAirIsToldOfTheActionBeforeItNotOfTheOneThatEndsIt) {
  const ir::Diagnostics d = quiet(9, [](et::Package& p) {  // a dot fades in from frame 540: shown there, first seen at 541
    const std::uint32_t dot = shape(p, -3, 0, 0.2, 0.2), wait = p.frames(540), presence = p.frames(0, "presence");
    p.t().intervals[p.t().root]->children.push_back(p.seq({wait, presence, p.elastic(0)}));
    p.t().intervals[presence]->provenance = et::at_line(50);
    p.base(dot, P::Opacity, constant({0}));
    p.tween(dot, P::Visible, presence, constant({1}), constant({1}));
  });
  ASSERT_EQ(codes(d).find("DEAD_AIR"), 0u) << et::messages(d);
  EXPECT_EQ(d.items()[0].line, 40u);
}

TEST(Moments, EveryRestOnceAndABuildUpOnlyWhenComplete) {
  et::Package p;  // a, then b beside it, then both leave as c comes: two pictures
  const std::uint32_t a = shape(p, -2, 0, 1, 1), b = shape(p, 0, 0, 1, 1), c = shape(p, 2, 0, 1, 1);
  std::vector<std::uint32_t> t;
  for (int k = 0; k < 6; ++k) t.push_back(p.frames(k % 2 ? 90 : 30));  // in, hold, in, hold, change, hold
  p.t().root = p.seq(t);
  for (std::uint32_t n : {a, b, c}) p.base(n, P::Opacity, constant({0}));
  p.tween(a, P::Opacity, t[0], constant({0}), constant({1}));
  p.tween(b, P::Opacity, t[2], constant({0}), constant({1}));
  for (std::uint32_t n : {a, b}) p.tween(n, P::Opacity, t[4], constant({1}), constant({0}));
  p.tween(c, P::Opacity, t[4], constant({0}), constant({1}));
  EXPECT_EQ(settled(p), (std::vector<std::int64_t>{240, 359}));  // 240: the change starts, still whole
}

TEST(Moments, WhatAShaderIsToldRestsAndMovesAsAnElementDoes) {
  // A drawing's number: the first for 3 s, three more within a second, the last for 4 s. Or a number that never stands.
  const auto seen = [](bool sheet) {
    et::Package p;
    shape(p, 0, 0, 1, 1);
    const std::uint32_t amount = tint(p);
    std::vector<std::uint32_t> t;
    for (const int frames : sheet ? std::vector<int>{180, 20, 20, 20, 240} : std::vector<int>{960}) t.push_back(p.frames(frames));
    p.t().root = p.seq(t);
    for (std::size_t k = 0; k < t.size(); ++k)
      p.tween(amount, P::ShaderElement, t[k], constant({double(k), 0, 0, 0}), constant({sheet ? double(k) : 9.0, 0, 0, 0}));
    auto built = et::build(p, compiled);
    auto e = et::evaluator(*built);
    return lint::settled_frames(*built->container, *e);
  };
  EXPECT_EQ(seen(true), (std::vector<std::int64_t>{174, 479}));
  EXPECT_EQ(seen(false).size(), 4u);  // 16 s of change: a picture for each five, and the last
}

TEST(Moments, WhatAShaderIsToldCountsOnlyWhileItDraws) {
  // Ten seconds in which an effect's number never stands, the effect on or off; or a filter's reach.
  const auto seen = [](bool on, bool reach) {
    et::Package p;
    shape(p, 0, 0, 1, 1);
    const std::uint32_t amount = tint(p), effect = p.pkg->composition->effects[0], all = p.frames(10 * kSecond);
    p.t().root = p.seq({all});
    if (reach) p.shader_of(effect).point = S::ShaderPoint::FrameFilter;
    p.base(effect, P::Visible, constant({on ? 1.0 : 0.0}));
    if (reach) p.tween(effect, P::ShaderReach, all, constant({0}), constant({1}));
    else p.tween(amount, P::ShaderElement, all, constant({0, 0, 0, 0}), constant({9, 0, 0, 0}));
    auto built = et::build(p, compiled);
    auto e = et::evaluator(*built);
    return lint::settled_frames(*built->container, *e).size();
  };
  EXPECT_EQ(seen(false, false), 1u);
  EXPECT_GT(seen(true, false), 2u);
  EXPECT_GT(seen(true, true), 2u);
}

TEST(Moments, WhatRestsWhileSomethingElseMovesIsSeen) {
  et::Package p;  // a dot moves for ten seconds; an equation is there from 1 s to 3 s
  const std::uint32_t dot = shape(p, -5, -2, 0.2, 0.2), eq = text(p, 0, 1);
  const std::uint32_t go = p.frames(600), before = p.frames(60), shown = p.frames(120), after = p.frames(420);
  p.t().root = p.par({go, p.seq({before, shown, after})});
  p.tween(dot, P::Translation, go, constant({-5, -2, 0}), constant({5, -2, 0}));
  p.base(eq, P::Visible, constant({0}));
  p.tween(eq, P::Visible, shown, constant({1}), constant({1}));
  p.tween(eq, P::Visible, after, constant({0}), constant({0}));
  const std::vector<std::int64_t> f = settled(p);
  EXPECT_TRUE(std::any_of(f.begin(), f.end(), [](std::int64_t x) { return x >= 60 && x < 180; }));
}

TEST(Moments, APictureStandingStillIsLookedAtOnce) {
  et::Package p;
  shape(p, 0, 0, 1, 1);
  p.t().root = p.seq({p.frames(480 * kSecond)});
  EXPECT_EQ(settled(p), (std::vector<std::int64_t>{480 * kSecond - 1}));
}

TEST(Moments, AnEmptyPictureIsLookedAtWhereItLasts) {
  for (const int length : {30, 120}) {
    et::Package p;  // one leaves, and the next comes after a while of nothing
    const std::uint32_t a = shape(p, 0, 0, 1, 1), b = shape(p, 0, 0, 2, 2);
    const std::uint32_t first = p.frames(120), none = p.frames(length), second = p.frames(120);
    p.t().root = p.seq({first, none, second});
    p.tween(a, P::Visible, none, constant({0}), constant({0}));
    p.tween(a, P::Visible, second, constant({0}), constant({0}));
    p.base(b, P::Visible, constant({0}));
    p.tween(b, P::Visible, second, constant({1}), constant({1}));
    EXPECT_EQ(settled(p), length < 60 ? (std::vector<std::int64_t>{114, 269}) : (std::vector<std::int64_t>{114, 234, 359}));
  }
}

TEST(Moments, WhatAPanelCoversIsSeenBeforeIt) {
  et::Package p;
  text(p, 0, 0);
  const std::uint32_t panel = shape(p, 0, 0, 6, 4);
  const std::uint32_t before = p.frames(120), after = p.frames(120);
  p.t().root = p.seq({before, after});
  p.base(panel, P::Visible, constant({0}));
  p.tween(panel, P::Visible, after, constant({1}), constant({1}));
  EXPECT_EQ(settled(p), (std::vector<std::int64_t>{114, 239}));
}

TEST(Moments, WhatAPanelsHoleShowsIsNotCovered) {
  et::Package p;
  text(p, 0, 0);
  const std::uint32_t panel = ring(p, 0, 6, 4, 3, 2);
  const std::uint32_t before = p.frames(120), after = p.frames(120);
  p.t().root = p.seq({before, after});
  p.base(panel, P::Visible, constant({0}));
  p.tween(panel, P::Visible, after, constant({1}), constant({1}));
  EXPECT_EQ(settled(p), (std::vector<std::int64_t>{239}));
}

TEST(Moments, ASecondIsASecondAtAnyRate) {
  for (const auto& [num, den, second] : {std::tuple{25, 1, 25}, std::tuple{24, 1, 24}, std::tuple{30000, 1001, 30}, std::tuple{8, 1, 8}})
    for (int from = 0; from < 5; ++from) {
      et::Package p(num, den);
      const std::uint32_t n = shape(p, 0, 0, 1, 1);
      const std::uint32_t before = p.frames(1 + from), shown = p.frames(second), after = p.frames(100);
      p.t().root = p.seq({before, shown, after});
      p.base(n, P::Visible, constant({0}));
      p.tween(n, P::Visible, shown, constant({1}), constant({1}));
      p.tween(n, P::Visible, after, constant({0}), constant({0}));
      const std::vector<std::int64_t> f = settled(p);
      EXPECT_TRUE(!f.empty() && f[0] >= 1 + from && f[0] < 1 + from + second) << num << "/" << den << " from " << from;
    }
}

TEST(Moments, WhatLeavesJustBeforeTheEndIsSeen) {
  et::Package p;  // gone for the last three frames, after the last tenth looked at
  const std::uint32_t n = shape(p, 0, 0, 1, 1);
  const std::uint32_t shown = p.frames(237), gone = p.frames(3);
  p.t().root = p.seq({shown, gone});
  p.tween(n, P::Visible, gone, constant({0}), constant({0}));
  EXPECT_EQ(settled(p), (std::vector<std::int64_t>{234, 239}));
}

TEST(Moments, ASurfaceMovesWithWhatItsPointsAreComputedFrom) {
  for (const bool timed : {true, false}) {
    et::Package p;
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    const std::uint32_t tracker = p.add(std::move(k), 0, "Tracker");
    p.base(tracker, P::Value, constant({0, 0}));
    auto z = timed ? p.b.time() : p.b.read(read(p, tracker, S::ReadChannel::Property));
    if (!timed) p.pkg->composition->reads[0]->property = P::Value;
    p.camera();
    p.surface(0, p.b.param(0), p.b.param(1), z);
    const std::uint32_t go = p.frames(10 * kSecond);
    p.t().root = p.seq({go});
    p.tween(tracker, P::Value, go, constant({0, 0}), constant({5, 0}));
    EXPECT_EQ(settled(p).size(), 3u) << timed;
  }
}

TEST(Moments, SurfacesOfOneFunctionMoveEachWithItsOwnReads) {
  for (const int moving : {0, 1})
    for (const int hidden : {-1, 0, 1}) {
      et::Package p;
      p.camera();
      std::array<std::uint32_t, 2> trackers;
      std::array<palladion::eval::E, 2> values;
      for (std::size_t k : {0, 1}) {
        S::NodeKindUnion tracker;
        tracker.Set(S::TrackerT{});
        trackers[k] = p.add(std::move(tracker), 0, "Tracker");
        p.base(trackers[k], P::Value, constant({0, 0}));
        values[k] = p.b.read(read(p, trackers[k], S::ReadChannel::Property));
        p.pkg->composition->reads.back()->property = P::Value;
      }
      for (int k : {0, 1}) {
        const std::uint32_t n = p.surface(0, p.b.param(0), p.b.param(1), values[std::size_t(k)]);
        if (k == hidden) p.base(n, P::Visible, constant({0}));
      }
      const std::uint32_t go = p.frames(10 * kSecond);
      p.t().root = p.seq({go});
      p.tween(trackers[std::size_t(moving)], P::Value, go, constant({0, 0}), constant({5, 0}));
      EXPECT_EQ(settled(p).size(), hidden == moving ? 1u : 3u) << "tracker " << moving << " moves, hidden: " << hidden;
    }
}

TEST(Moments, ALampThatGoesOutChangesWhatItLights) {
  et::Package p;
  p.camera();
  p.surface(0, p.b.param(0), p.b.param(1), p.b.param(0));
  const std::uint32_t lamp = p.light();
  const std::uint32_t lit = p.frames(120), dark = p.frames(120);
  p.t().root = p.seq({lit, dark});
  p.tween(lamp, P::Visible, dark, constant({0}), constant({0}));
  EXPECT_EQ(settled(p), (std::vector<std::int64_t>{114, 239}));
}

TEST(Moments, LongMotionIsLookedAtOnTheWay) {
  et::Package p;
  const std::uint32_t a = shape(p, -2, 0, 1, 1);
  const std::uint32_t go = p.frames(20 * kSecond);
  p.t().root = p.seq({go});
  p.tween(a, P::Translation, go, constant({-2, 0, 0}), constant({2, 0, 0}));
  const std::vector<std::int64_t> f = settled(p);
  ASSERT_GE(f.size(), 3u);
  EXPECT_LE(f.size(), 5u);
  EXPECT_EQ(f.back(), 20 * kSecond - 1);
}

// ---------------------------------------------------------------- curves no sampling resolves

palladion::eval::E waves(et::Package& p) { return sin(p.b.param(0) * 0x1p21); }

TEST(Lint, ACurveNotResolvedIsOneFindingWithItsRunsOfFrames) {
  // Drawn, hidden, and drawn again: as the film says it when it is rendered, before it is.
  et::Package p;
  const std::uint32_t a = p.frames(30), b = p.frames(12), c = p.frames(30);
  p.t().root = p.seq({a, b, c});
  const std::uint32_t plot = p.curve(0, p.b.param(0), waves(p), 0, 1);
  paint(p, plot, 0, 1);
  line_of(p, plot, 41);
  p.tween(plot, P::Opacity, b, constant({0}), constant({0}));
  p.tween(plot, P::Opacity, c, constant({1}), constant({1}));
  const ir::Diagnostics d = lint_of(p);
  ASSERT_EQ(codes(d), "PLOT_APPROXIMATE") << et::messages(d);
  EXPECT_NE(d.items()[0].message.find("frames 0 to 29, 42 to 71"), std::string::npos) << et::messages(d);
  EXPECT_EQ(d.items()[0].line, 41u);
  EXPECT_FALSE(d.has_errors());
}

TEST(Lint, ACurveThatOnlyLendsItsBoxIsNamedToo) {
  // The curve is never drawn; a square stands at the right side of its box.
  for (const bool reads : {true, false}) {
    et::Package p;
    const std::uint32_t plot = p.curve(0, p.b.param(0), waves(p), 0, 1);
    paint(p, plot, 0, 1);
    p.base(plot, P::Opacity, constant({0}));
    const std::uint32_t beside = shape(p, 0, 0, 1, 1);
    if (reads) {
      const auto side = p.b.read(read(p, plot, S::ReadChannel::PointsBox));
      p.tween(beside, P::Translation, p.frames(1), et::expr({side.id, side.id, p.b.constant(0).id}),
              et::expr({side.id, side.id, p.b.constant(0).id}));
    }
    const ir::Diagnostics d = held(p);
    EXPECT_EQ(codes(d).find("PLOT_APPROXIMATE") != std::string::npos, reads) << et::messages(d);
    if (reads) EXPECT_NE(et::messages(d).find("its box is read"), std::string::npos) << et::messages(d);
  }
}

TEST(Lint, ACurveWithNoPointIsNamedWhereItIsShown) {
  et::Package p;
  const std::uint32_t before = p.frames(20), after = p.frames(20);
  p.t().root = p.seq({before, after});
  const std::uint32_t plot = p.curve(0, p.b.param(0), et::no_finite_point(p.b.param(0)), 0, 1);
  paint(p, plot, 0, 1);
  line_of(p, plot, 41);
  p.base(plot, P::Opacity, constant({0}));
  p.tween(plot, P::Opacity, after, constant({1}), constant({1}));
  const ir::Diagnostics d = lint_of(p);
  ASSERT_EQ(codes(d), "PLOT_EMPTY") << et::messages(d);
  EXPECT_NE(d.items()[0].message.find("frames 20 to 39"), std::string::npos) << et::messages(d);
  EXPECT_EQ(d.items()[0].line, 41u);
  EXPECT_FALSE(d.has_errors());
}

TEST(Lint, ACurveThatCannotBeDrawnIsAnErrorAtItsFirstFrame) {
  et::Package p;
  const std::uint32_t before = p.frames(20), after = p.frames(20);
  p.t().root = p.seq({before, after});
  const std::uint32_t plot = p.curve(0, p.b.param(0), p.b.param(0), 0, 1);
  p.overdash(plot);
  paint(p, plot, 0, 1);
  p.base(plot, P::Opacity, constant({0}));
  p.tween(plot, P::Opacity, after, constant({1}), constant({1}));
  const ir::Diagnostics d = lint_of(p);
  ASSERT_NE(codes(d).find("PLOT_UNRESOLVED"), std::string::npos) << et::messages(d);
  EXPECT_EQ(codes(d).find("PLOT_UNRESOLVED"), codes(d).rfind("PLOT_UNRESOLVED")) << et::messages(d);
  EXPECT_NE(et::messages(d).find("frame 20, node " + std::to_string(plot)), std::string::npos) << et::messages(d);
  EXPECT_TRUE(d.has_errors());
}

TEST(Lint, LayoutDumpNamesEntitiesAndBounds) {
  Fixture f = slide_in();
  const std::int64_t frames[] = {0, 8};
  const std::string dump = lint::layout_dump(*f.built->container, *f.evaluator, frames);
  EXPECT_NE(dump.find("\"format\": \"palladion.layout/1\""), std::string::npos);
  EXPECT_NE(dump.find("\"key\": \"seeded\""), std::string::npos);
  EXPECT_NE(dump.find("\"line\": 77"), std::string::npos);
  EXPECT_NE(dump.find("\"entity\": 2"), std::string::npos);  // node 1, the seeded square
  EXPECT_NE(dump.find("[-21, -1, 0, -19, 1, 0]"), std::string::npos) << dump;  // frame 0's bounds
  EXPECT_NE(dump.find("[-1, -1, 0, 1, 1, 0]"), std::string::npos);
}

TEST(Lint, LayoutDumpSaysTheWordsAndThePaint) {
  et::Package p;
  p.t().root = p.seq({p.frames(2)});
  const et::HandEquation h = et::three_items(p, true);  // its slot may draw another item of the source
  const std::uint32_t box = p.path(0, et::unit_square());
  p.base(box, S::PropertyId::FillOpacity, et::constant({0}));
  p.base(box, S::PropertyId::StrokeColor, et::constant({0.25, 0.5, 1}));
  p.base(box, S::PropertyId::StrokeOpacity, et::constant({0.75}));
  p.base(box, S::PropertyId::StrokeWidth, et::constant({0.04}));
  auto built = et::build_typeset(p, [&](ir::PackageBuild& pb) { h.typeset(pb); });
  ASSERT_TRUE(built);
  auto e = et::evaluator(*built);
  ASSERT_TRUE(e);
  const std::int64_t frames[] = {0};
  const std::string dump = lint::layout_dump(*built->container, *e, frames);
  EXPECT_NE(dump.find("\"fill\": null, \"stroke\": [0.25, 0.5, 1, 0.75], \"stroke_width\": 0.04}"), std::string::npos) << dump;
  const std::string source = built->container->package()->composition()->nodes()->Get(h.node)->kind_as_Equation()->source()->str();
  EXPECT_NE(dump.find("\"text\": \"" + source + "\", \"font_size\": "), std::string::npos) << dump;
  for (const S::Node* n : *built->container->package()->composition()->nodes())
    if (const auto* g = n->kind_as_Glyph())
      EXPECT_NE(dump.find("\"text\": \"" + source.substr(g->source_start(), g->source_end() - g->source_start()) + "\", \"fill\""),
                std::string::npos) << dump;
}

TEST(Lint, LayoutDumpNamesAGradientWhereOnePaints) {
  et::Package p;
  p.t().root = p.frames(1);
  const std::uint32_t a = p.path(0, et::unit_square());
  p.base(a, S::PropertyId::FillOpacity, et::constant({0.5}));
  p.base(a, S::PropertyId::StrokeWidth, et::constant({0.25}));
  p.paint_with(a, true, p.gradient<S::RadialGradientT>(p.stop_list({{0, {1, 0, 0}}, {1, {0, 0, 1}}}), {0, 0, 0}, {0, 0, 1}));
  p.paint_with(a, false, p.gradient<S::LinearGradientT>(p.stop_list({{0, {1, 0.5, 0}}}), {0, 0, 0}, {1, 0, 0}));
  const auto built = et::build(p);
  ASSERT_TRUE(built);
  const auto e = et::evaluator(*built);
  ASSERT_TRUE(e);
  const std::int64_t frames[] = {0};
  const std::string dump = lint::layout_dump(*built->container, *e, frames);
  EXPECT_NE(dump.find("\"fill\": {\"gradient\": \"radial\", \"opacity\": 0.5}, \"stroke\": [1, 0.5, 0, 1]"), std::string::npos) << dump;
}

TEST(Lint, LayoutDumpNamesTheEntityAFramesEntityBufferHoldsForEachNode) {
  // Glyph nodes' entity entries carry their item (C3 AD9): the dump names, for every node, the
  // entity its draws carry in a frame, a glyph's included, and every other node keeps entry i + 1.
  et::Package p;
  p.t().root = p.seq({p.frames(2)});
  const et::HandEquation h = et::three_items(p, true);
  auto built = et::build_typeset(p, [&](ir::PackageBuild& pb) { h.typeset(pb); });
  ASSERT_TRUE(built);
  auto e = et::evaluator(*built);
  ASSERT_TRUE(e);
  const std::int64_t frames[] = {0};
  const std::string dump = lint::layout_dump(*built->container, *e, frames);
  std::vector<std::uint32_t> dumped;  // node order
  for (std::size_t at = dump.find("{\"entity\": "); at != std::string::npos; at = dump.find("{\"entity\": ", at + 1))
    dumped.push_back(std::uint32_t(std::stoul(dump.substr(at + 11))));
  const auto* nodes = built->container->package()->composition()->nodes();
  ASSERT_EQ(dumped.size(), nodes->size()) << dump;
  std::set<std::uint32_t> drawn;
  for (const S::OverlayStep* st : *et::root(et::snapshot_of(*e, 0)).overlay()->steps())
    if (st->draws())
      for (const S::Draw2D* d : *st->draws()) drawn.insert(d->entity());
  for (std::uint32_t i = 0; i < nodes->size(); ++i) {
    EXPECT_EQ(dumped[i], e->entity(i)) << "node " << i;
    if (nodes->Get(i)->kind_type() == S::NodeKind::Glyph) {
      EXPECT_NE(dumped[i], 0u) << "glyph node " << i;
      EXPECT_TRUE(drawn.count(dumped[i])) << "glyph node " << i << " dumps entity " << dumped[i];
    } else {
      EXPECT_EQ(dumped[i], i + 1) << "node " << i;
    }
  }
  EXPECT_EQ(h.glyphs.size(), 3u);
}

TEST(Lint, LayoutDumpNamesEachNodesZIndexAndPaintRank) {
  // Paint order among siblings is (z_index, paint_rank), then node order: the dump states both.
  et::Package p;
  const std::uint32_t a = p.path(0, et::unit_square());
  const std::uint32_t b = p.path(0, et::unit_square());
  p.base(a, S::PropertyId::ZIndex, et::constant({1.5}));
  p.base(a, S::PropertyId::PaintRank, et::constant({7}));
  p.base(b, S::PropertyId::PaintRank, et::constant({-2.25}));
  p.t().root = p.seq({p.frames(2)});
  auto built = et::build(p);
  ASSERT_TRUE(built);
  auto e = et::evaluator(*built);
  ASSERT_TRUE(e);
  const std::int64_t frames[] = {0};
  const std::string dump = lint::layout_dump(*built->container, *e, frames);
  EXPECT_NE(dump.find("\"z_index\": 1.5, \"paint_rank\": 7, \"opacity\""), std::string::npos) << dump;
  EXPECT_NE(dump.find("\"z_index\": 0, \"paint_rank\": -2.25, \"opacity\""), std::string::npos) << dump;
}

TEST(Lint, LayoutDumpNamesTheNodeOneIsDrawnBesideWhileItIs) {
  et::Package p;
  const std::uint32_t a = p.path(0, et::unit_square()), b = p.path(0, et::unit_square());
  auto& by = p.pkg->composition->nodes[a]->order_by;
  by.emplace_back(b, S::OrderSide::InFront);
  by.emplace_back(b, S::OrderSide::Behind);
  const std::uint32_t front = p.fixed(0), behind = p.fixed(0);
  p.t().root = p.seq({p.frames(2), front, p.frames(2), behind, p.frames(2)});
  p.tween(a, P::Order, front, constant({1}), constant({1}));
  p.tween(a, P::Order, behind, constant({2}), constant({2}));
  auto built = et::build(p);
  ASSERT_TRUE(built);
  auto e = et::evaluator(*built);
  ASSERT_TRUE(e);
  const char* says[] = {"\"paint_rank\": 0, \"opacity\"", "\"paint_rank\": 0, \"in_front_of\": 2, \"opacity\"",
                        "\"paint_rank\": 0, \"behind\": 2, \"opacity\""};
  for (std::int64_t k = 0; k < 3; ++k) {
    const std::int64_t frames[] = {2 * k};
    const std::string dump = lint::layout_dump(*built->container, *e, frames);
    EXPECT_NE(dump.find(says[k]), std::string::npos) << dump;
    EXPECT_EQ(dump.find("in_front_of") != std::string::npos, k == 1) << dump;
    EXPECT_EQ(dump.find("behind") != std::string::npos, k == 2) << dump;
  }
}

}  // namespace
