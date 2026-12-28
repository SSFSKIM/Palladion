// The storyboard's text over hand-built scenes: which texts a picture is said to show, which rows
// the actions have, and the words beside both.
#include "palladion/daemon/lint/storyboard.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <functional>
#include <tuple>

#include "hand_glyphs.h"
#include "narrated.h"
#include "scene_build.h"

namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace S = palladion::schema;
namespace lint = palladion::daemon::lint;

namespace {

using P = S::PropertyId;
using et::constant;

constexpr int kSecond = 60;

std::string markdown(et::Package& p, const et::HandEquation* equation = nullptr) {
  auto built = equation ? et::build_typeset(p, [&](ir::PackageBuild& pb) { equation->typeset(pb); }) : et::build(p);
  if (!built) return "";
  auto e = et::evaluator(*built);
  return e ? lint::storyboard(*built->container, *e).markdown : "";
}
bool has(const std::string& text, const std::string& what) { return text.find(what) != std::string::npos; }

// A w by h rectangle about (x, y), filled.
std::uint32_t panel(et::Package& p, double x, double y, double w, double h) {
  using V = S::PathVerb;
  const std::uint32_t n = p.path(0, et::path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close},
                                                  {-w / 2, -h / 2, w / 2, -h / 2, w / 2, h / 2, -w / 2, h / 2}));
  p.base(n, P::Translation, constant({x, y, 0}));
  p.base(n, P::FillOpacity, constant({1}));
  return n;
}

using End = et::Package::End;
constexpr End kGone{palladion::eval::kNone, palladion::eval::kNone, false, true};

// The texts of the only picture of a scene that stands still for two seconds, after `lead`.
std::string only_picture(et::Package& p, const et::HandEquation& h, std::uint32_t lead) {
  p.t().root = p.seq({lead, p.frames(2 * kSecond)});
  const std::string md = markdown(p, &h);
  const std::size_t last = md.find("\n\n## Actions");
  const std::size_t row = md.rfind("\n| ", last - 1);
  const std::string line = md.substr(row + 1, last - row - 1);
  const std::size_t texts = line.find(" s | ") + 5;
  return line.substr(texts, line.find(" |", texts - 1) - texts);
}

// Three items of an equation "abc", each a letter of its own.
et::HandEquation abc(et::Package& p) {
  et::HandEquation h = et::three_items(p, true);
  p.pkg->composition->nodes[h.node]->kind.AsEquation()->source = "abc";
  return h;
}

void opacity(et::Package& p, std::uint32_t node, std::uint32_t during, double from, double to) {
  p.tween(node, P::Opacity, during, constant({from}), constant({to}));
}

TEST(Storyboard, AtAnEvenStepEveryPictureIsThatFarFromTheLast) {
  for (const auto& [every, frames] : {std::pair{1.0, std::vector<std::int64_t>{0, 29, 59, 74}},  // 29.97 a second
                                      std::pair{2.5, std::vector<std::int64_t>{0, 74}},
                                      std::pair{1e-12, std::vector<std::int64_t>{}}}) {
    et::Package p(30000, 1001);
    p.path(0, et::unit_square());
    p.t().root = p.seq({p.frames(75)});
    auto built = et::build(p);
    auto e = et::evaluator(*built);
    const lint::Storyboard board = lint::storyboard(*built->container, *e, every);
    if (frames.empty()) {  // closer than frames are: each once
      EXPECT_EQ(board.frames.size(), 75u);
    } else {
      EXPECT_EQ(board.frames, frames);
    }
    EXPECT_NE(board.markdown.find(every == 2.5 ? "one each 2.5 s" : "one each 1"), std::string::npos);
  }
}

TEST(Storyboard, NamesTheTextsThatCameAndWent) {
  et::Package p;
  const et::HandEquation h = abc(p);
  const std::uint32_t rest = p.frames(2 * kSecond), out = p.frames(6, "FadeOut"), more = p.frames(2 * kSecond);
  p.t().root = p.seq({rest, out, more});
  opacity(p, h.glyphs[2], out, 1, 0);
  const std::string md = markdown(p, &h);
  EXPECT_TRUE(has(md, "s | abc |  |\n")) << md;
  EXPECT_TRUE(has(md, "s | abc (part) | abc |\n")) << md;  // its last letter has left
}

TEST(Storyboard, SaysForHowLongAPictureStandsStill) {
  et::Package p;
  const et::HandEquation h = abc(p);
  const std::uint32_t rest = p.frames(4 * kSecond), out = p.frames(6, "FadeOut"), more = p.frames(2 * kSecond);
  p.t().root = p.seq({rest, out, more});
  opacity(p, h.glyphs[2], out, 1, 0);
  const std::string md = markdown(p, &h);
  EXPECT_TRUE(has(md, " s, still 4.0 s | abc |  |\n")) << md;
  EXPECT_TRUE(has(md, " s | abc (part) | abc |\n")) << md;  // two seconds are not worth a word
  EXPECT_TRUE(has(md, "*Still* is for how long")) << md;
}

TEST(Storyboard, APictureWhoseLightChangesDoesNotStandStill) {
  for (const double to : {1.0, 0.5}) {
    et::Package p;
    const std::uint32_t shape = panel(p, 0, 0, 2, 2), all = p.frames(4 * kSecond);
    p.t().root = all;
    p.tween(shape, P::Brightness, all, constant({1}), constant({to}));
    EXPECT_EQ(has(markdown(p), "still 4.0 s"), to == 1) << to;
  }
}

TEST(Storyboard, APictureStandsStillBeforeAndAfterItsShaderIsToldSomethingElse) {
  et::Package p;
  panel(p, 0, 0, 2, 2);
  const std::uint32_t effect = p.shader(S::ShaderPoint::FrameEffect, "Tint", "tint");
  p.pkg->composition->effects = {effect};
  const std::uint32_t amount = p.shader_value(effect, "amount", {0});
  const std::uint32_t before = p.frames(4 * kSecond), change = p.frames(kSecond), after = p.frames(5 * kSecond);
  p.t().root = p.seq({before, change, after});
  p.tween(amount, P::ShaderElement, change, constant({0, 0, 0, 0}), constant({5, 0, 0, 0}));
  auto built = et::build(p, [](ir::PackageBuild& pb) { et::add_shaders(pb, {{"Tint", {et::shader_field("amount", S::ShaderFieldType::Float)}}}); });
  ASSERT_TRUE(built);
  const std::string md = lint::storyboard(*built->container, *et::evaluator(*built)).markdown;
  EXPECT_TRUE(has(md, "still 4.0 s")) << md;
  EXPECT_TRUE(has(md, "still 5.0 s")) << md;
}

TEST(Storyboard, ATextThatPassesBetweenTwoCellsIsNamedWithItsTime) {
  for (const int stands : {24, 90}) {  // for 0.4 s, in no cell; for 1.5 s it has one
    et::Package p;
    const et::HandEquation h = abc(p);
    const std::uint32_t before = p.frames(2 * kSecond), there = p.frames(stands), after = p.frames(2 * kSecond);
    p.t().root = p.seq({before, there, after});
    p.base(h.node, P::Visible, constant({0}));
    p.tween(h.node, P::Visible, there, constant({1}), constant({1}));
    p.tween(h.node, P::Visible, after, constant({0}), constant({0}));
    panel(p, -5, 2, 1, 1);
    const std::string md = markdown(p, &h);
    EXPECT_EQ(has(md, "|  |  | 0.4 s: abc |\n"), stands == 24) << md;
    EXPECT_EQ(has(md, "in no cell"), stands == 24) << md;
    EXPECT_EQ(has(md, "s | abc |  |\n"), stands == 90) << md;
  }
}

TEST(Storyboard, ALiveNumberIsTheDigitsItShows) {
  et::Package p;
  et::HandEquation h = abc(p);
  p.pkg->composition->nodes[h.node]->kind.AsEquation()->source = "-15";
  p.pkg->composition->nodes.pop_back();  // two slots: a sign, not shown, and a digit, the 1 or the 5
  h.glyphs.pop_back();
  S::GlyphT& digit = *p.pkg->composition->nodes[h.glyphs[1]]->kind.AsGlyph();
  digit.alternates = {S::GlyphAlt(2, 3, 0, 0xFFFFFFFF)};
  p.base(h.glyphs[1], P::Choice, constant({1}));
  p.base(h.glyphs[0], P::Opacity, constant({0}));
  p.t().root = p.seq({p.frames(2 * kSecond)});
  const std::string md = markdown(p, &h);
  EXPECT_TRUE(has(md, "s | 5 |  |\n")) << md;
}

TEST(Storyboard, ATextNobodySeesIsNotOnScreen) {
  auto shows = [](bool letters, double x, const std::function<void(et::Package&)>& over) {
    et::Package p;
    if (!letters) panel(p, 0, 0, 10, 4);  // painted before it: hides nothing
    et::HandEquation h = et::three_items(p, letters);
    p.pkg->composition->nodes[h.node]->kind.AsEquation()->source = "abc";
    p.base(h.node, P::Translation, constant({x, 0, 0}));
    over(p);
    return only_picture(p, h, p.frames(1));
  };
  auto nothing = [](et::Package&) {};
  for (const bool letters : {true, false}) {
    EXPECT_EQ(shows(letters, 0, nothing), "abc");
    EXPECT_EQ(shows(letters, 40, nothing), "");
    EXPECT_EQ(shows(letters, 0, [](et::Package& p) { panel(p, 0, 0, 10, 4); }), "");
    EXPECT_EQ(shows(letters, 0, [](et::Package& p) { p.base(panel(p, 0, 0, 10, 4), P::Opacity, constant({0.5})); }), "abc");
  }
  EXPECT_EQ(shows(true, 0, [](et::Package& p) { panel(p, 2, 0, 1.6, 4); }), "abc (part)");
  EXPECT_EQ(shows(true, 7, nothing), "abc (part)");  // its last letter past the edge, at 7.1
}

TEST(Storyboard, APathThatBecameOneLetterIsPartOfTheText) {
  // Of three letters, how many a path has become, and whether the others stand there themselves.
  auto shows = [](std::size_t becomes, bool others, bool covered) {
    et::Package p;
    const et::HandEquation h = abc(p);
    const std::uint32_t go = p.frames(30);
    std::vector<std::uint32_t> now;
    for (std::size_t k = 0; k < 3; ++k) {
      if (k < becomes) now.push_back(p.become(panel(p, 0, 3, 1, 1), {h.glyphs[k], 0}, go));
      if (k < becomes || !others) p.base(h.glyphs[k], P::Visible, constant({0}));
    }
    if (covered) panel(p, 0, 0, 10, 4);
    return only_picture(p, h, p.seq({p.par(now), go}));
  };
  EXPECT_EQ(shows(1, false, false), "abc (part)");
  EXPECT_EQ(shows(1, true, false), "abc");
  EXPECT_EQ(shows(3, false, false), "abc");
  EXPECT_EQ(shows(3, false, true), "");
}

TEST(Storyboard, ATextThatBecameAnotherIsThatOneAndOneThatBecameAShapeIsNone) {
  // The letters of "abc" become, each in itself, those of a hidden "xyz" and are listed as it, on their way and after; or
  // a panel, whose words are none; or a point; and back to the letters they were.
  enum Into { Text, Panel, Nothing, Back };
  const auto listed = [](Into into) {
    et::Package p;
    const et::HandEquation h = abc(p), other = et::three_items(p, true);
    p.pkg->composition->nodes[other.node]->kind.AsEquation()->source = "xyz";
    p.base(other.node, P::Visible, constant({0}));
    p.base(other.node, P::Translation, constant({0, 1, 0}));
    const std::uint32_t card = panel(p, 0, 0, 1, 1);
    p.base(card, P::Visible, constant({0}));
    const std::uint32_t go = p.frames(30, "Transform"), again = p.frames(30, "Transform"), rest = p.frames(2 * kSecond);
    p.t().intervals[go]->provenance = et::at_line(42);
    std::vector<std::uint32_t> now, then;
    for (std::size_t k = 0; k < 3; ++k) {
      now.push_back(p.become(h.glyphs[k], into == Panel ? End{card} : into == Nothing ? kGone : End{other.glyphs[k], 0}, go));
      if (into == Back) {
        p.pkg->composition->nodes[h.glyphs[k]]->kind.AsGlyph()->outlines.push_back(std::make_unique<S::PathAlternateT>());
        auto& back = *p.pkg->composition->nodes[h.glyphs[k]]->kind.AsGlyph()->outlines[1];
        const auto one = p.b.constant(1), zero = p.b.constant(0);
        back.source = p.captured({h.glyphs[k], 1}, {h.glyphs[k], 0}, again, {zero, zero, zero, zero, one, zero, zero, one});
        then.push_back(p.frames(0));
        p.tween(h.glyphs[k], P::Choice, then.back(), constant({2}), constant({2}));
      }
    }
    p.t().root = then.empty() ? p.seq({p.frames(kSecond), p.par(now), go, again, rest})
                              : p.seq({p.frames(kSecond), p.par(now), go, p.par(then), again, rest});
    auto built = et::build_typeset(p, [&](ir::PackageBuild& pb) { h.typeset(pb), other.typeset(pb); });
    if (!built) return std::string();
    const auto e = et::evaluator(*built);
    return lint::storyboard(*built->container, *e).markdown;
  };
  const std::string text = listed(Text), card = listed(Panel), point = listed(Nothing), back = listed(Back);
  EXPECT_TRUE(has(text, "s | abc |  |\n")) << text;
  EXPECT_TRUE(has(text, "s | xyz | abc |\n")) << text;
  // One row for the three letters, and none for the instants at which they turn.
  EXPECT_TRUE(has(text, "| 60 | 0:01.0 | 0.5 s | Transform | scene.py:42 | MathTex \"abc\" |  |")) << text;
  EXPECT_FALSE(has(text, "| 0.0 s |")) << text;
  for (const std::string& md : {card, point}) {
    EXPECT_TRUE(has(md, "| abc |\n")) << md;
    EXPECT_FALSE(has(md, "s | xyz")) << md;
  }
  EXPECT_TRUE(has(back, "s | abc |  |\n") && has(back, "s |  |  |\n")) << back;  // it is there again
}

TEST(Storyboard, TextsAreListedByRowsFromTheLeft) {
  // Each a tenth lower than the one before it and to its left: the third is a row of its own,
  // whichever the package has first.
  std::array<int, 3> order = {0, 1, 2};
  do {
    et::Package p;
    std::vector<et::HandEquation> all;
    for (int k : order) {
      all.push_back(et::three_items(p, false));
      p.pkg->composition->nodes[all.back().node]->kind.AsEquation()->source = std::string(1, char('a' + k));
      p.base(all.back().node, P::Translation, constant({-0.5 * k, -0.1 * k, 0}));
    }
    p.t().root = p.seq({p.frames(2 * kSecond)});
    auto built = et::build_typeset(p, [&](ir::PackageBuild& pb) {
      for (const et::HandEquation& h : all) h.typeset(pb);
    });
    auto e = et::evaluator(*built);
    const std::string md = lint::storyboard(*built->container, *e).markdown;
    EXPECT_TRUE(has(md, "s | b · a · c |  |\n")) << md;
  } while (std::next_permutation(order.begin(), order.end()));
}

TEST(Storyboard, AnActionIsARowAndWhatTheSdkAddsToItIsNot) {
  et::Package p;
  const std::uint32_t a = p.path(0, et::unit_square()), b = p.path(0, et::unit_square());
  p.pkg->composition->nodes[a]->key = "left";
  p.pkg->composition->nodes[b]->key = "right";
  const std::uint32_t wait = p.frames(30), fade = p.frames(30, "FadeIn"), rest = p.frames(kSecond);
  const std::uint32_t with_fade = p.frames(0, "presence"), alone = p.frames(0, "presence"), order = p.frames(0, "placement");
  for (std::uint32_t i : {with_fade, order, fade}) p.t().intervals[i]->provenance = et::at_line(42);
  p.t().root = p.seq({wait, order, with_fade, fade, alone, rest});
  p.tween(a, P::Visible, with_fade, constant({1}), constant({1}));
  p.tween(a, P::PaintRank, order, constant({3}), constant({3}));
  opacity(p, a, fade, 0, 1);
  p.tween(b, P::Visible, alone, constant({0}), constant({0}));
  const std::string md = markdown(p);
  EXPECT_TRUE(has(md, "| 30 | 0:00.5 | 0.5 s | FadeIn |")) << md;
  EXPECT_TRUE(has(md, "| 60 | 0:01.0 | 0.0 s | hidden |")) << md;
  EXPECT_FALSE(has(md, "| shown |")) << md;
  EXPECT_FALSE(has(md, "placement")) << md;
  EXPECT_FALSE(has(md, "word |")) << md;  // nothing is said
}

TEST(Storyboard, AnActionNamesTheOneItsStartIsHeldTo) {
  using K = S::TimeAnchorKind;
  et::Package p;
  const std::uint32_t a = p.path(0, et::unit_square()), b = p.path(0, et::unit_square()), c = p.path(0, et::unit_square());
  const std::uint32_t one = p.frames(30, "one"), wait = p.frames(12), two = p.frames(30, "two"), rest = p.elastic(0);
  const std::uint32_t before = p.elastic(0), near = p.frames(6, "near"), after = p.elastic(0);
  for (const auto& [i, line] : {std::pair{one, 10}, std::pair{two, 20}, std::pair{near, 30}}) p.t().intervals[i]->provenance = et::at_line(line);
  const std::uint32_t group = p.par({p.seq({two, p.frames(kSecond)})});  // the wait before a group is one before what is in it
  p.t().root = p.par({p.seq({one, wait, group, rest}), p.seq({before, near, after})});
  p.constrain({K::IntervalEnd, two}, {K::IntervalStart, near}, -palladion::eval::kFlicksPerSecond / 10, -palladion::eval::kFlicksPerSecond / 10);
  p.tween(a, P::Translation, one, constant({0, 0, 0}), constant({1, 0, 0}));
  p.tween(b, P::Translation, two, constant({0, 0, 0}), constant({1, 0, 0}));
  p.tween(c, P::Translation, near, constant({0, 0, 0}), constant({1, 0, 0}));
  const std::string md = markdown(p);
  const std::string file = et::at_line(10)->file;
  const std::string at = file.substr(file.find_last_of('/') + 1) + ":";
  EXPECT_TRUE(has(md, "| 0.2 s after the end of one " + at + "10 |\n")) << md;
  EXPECT_TRUE(has(md, "| 0.1 s before the end of two " + at + "20 |\n")) << md;
}

TEST(Storyboard, NothingIsFollowedThroughAWaitThatIsPinnedOrStretches) {
  using K = S::TimeAnchorKind;
  constexpr std::int64_t s = palladion::eval::kFlicksPerSecond;
  for (const auto& [pinned, told] : {std::pair{0, "| 0.5 s after the end of one"}, std::pair{1, "| a time of its own |\n"},
                                     std::pair{2, "| a time of its own |\n"}, std::pair{3, "|  |\n"}}) {
    et::Package p;
    const std::uint32_t a = p.path(0, et::unit_square());
    const std::uint32_t one = p.frames(30, "one"), hold = p.elastic(0), wait = p.frames(30), two = p.frames(30, "two");
    const std::uint32_t rest = p.elastic(0);
    p.t().root = pinned == 0 ? p.seq({one, wait, two, rest}) : p.seq({one, hold, wait, two, rest});
    if (pinned == 1) p.constrain({K::SceneStart, 0}, {K::IntervalStart, wait}, 2 * s, 2 * s);
    if (pinned == 2) p.constrain({K::SceneStart, 0}, {K::IntervalEnd, hold}, 2 * s, 2 * s);
    p.tween(a, P::Translation, one, constant({0, 0, 0}), constant({1, 0, 0}));
    p.tween(a, P::Translation, two, constant({1, 0, 0}), constant({2, 0, 0}));
    const std::string md = markdown(p);
    const std::size_t row = md.find("| two |");
    ASSERT_NE(row, std::string::npos) << md;
    const std::string line = md.substr(row, md.find('\n', row) + 1 - row);
    EXPECT_TRUE(has(line, told)) << line;
  }
}

TEST(Storyboard, AfterAGroupComesWhatEndsWithIt) {
  for (const int second : {30, 20}) {
    et::Package p;
    const std::uint32_t a = p.path(0, et::unit_square()), b = p.path(0, et::unit_square());
    const std::uint32_t one = p.frames(30, "one"), two = p.frames(second, "two"), next = p.frames(30, "next");
    p.t().root = p.seq({p.par({two, one}), next});
    p.tween(a, P::Translation, one, constant({0, 0, 0}), constant({1, 0, 0}));
    p.tween(b, P::Translation, two, constant({0, 0, 0}), constant({1, 0, 0}));
    p.tween(a, P::Translation, next, constant({1, 0, 0}), constant({2, 0, 0}));
    const std::string md = markdown(p);
    EXPECT_EQ(has(md, "| the end of two "), second == 30) << md;
    EXPECT_EQ(has(md, " and 1 more |\n"), second == 30) << md;
    EXPECT_EQ(has(md, "| the end of one "), second == 20) << md;
  }
}

TEST(Storyboard, AnActionTheScriptGaveATimeFollowsNone) {
  for (const bool cued : {true, false}) {
    et::Package p;
    const std::uint32_t a = p.path(0, et::unit_square());
    const std::uint32_t one = p.frames(30, "one"), hold = p.elastic(0), two = p.frames(30, "two"), three = p.frames(30, "three");
    const std::uint32_t pair = p.seq({two, three});
    p.t().root = p.seq({one, hold, pair});
    using K = S::TimeAnchorKind;
    const std::uint32_t cue = p.cue("scene two", 2 * palladion::eval::kFlicksPerSecond);
    if (cued) p.constrain({K::Cue, cue}, {K::IntervalStart, pair}, 0, 0);
    else p.constrain({K::SceneStart, 0}, {K::IntervalStart, pair}, 2 * palladion::eval::kFlicksPerSecond, 2 * palladion::eval::kFlicksPerSecond);
    p.tween(a, P::Translation, one, constant({0, 0, 0}), constant({1, 0, 0}));
    p.tween(a, P::Translation, two, constant({1, 0, 0}), constant({2, 0, 0}));
    p.tween(a, P::Translation, three, constant({2, 0, 0}), constant({3, 0, 0}));
    const std::string md = markdown(p);
    EXPECT_TRUE(has(md, "| a time of its own |\n")) << md;
    EXPECT_FALSE(has(md, "of one")) << md;
    EXPECT_TRUE(has(md, "| the end of two ")) << md;
  }
}

TEST(Storyboard, ASoundIsARowAtItsEvent) {
  constexpr std::int64_t s = palladion::eval::kFlicksPerSecond;
  et::Package p;
  std::array<std::uint8_t, 32> bytes{};
  auto blob = std::make_unique<S::BlobT>();
  blob->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(bytes));
  blob->size = 1000;
  p.pkg->blobs.push_back(std::move(blob));
  const std::uint32_t a = p.path(0, et::unit_square());
  const std::uint32_t grow = p.frames(kSecond, "grow"), rest = p.frames(kSecond);
  p.t().root = p.seq({grow, rest});
  p.tween(a, P::Translation, grow, constant({0, 0, 0}), constant({1, 0, 0}));
  auto sound = [&](const char* name, std::int64_t offset, std::int64_t delay) {
    auto c = std::make_unique<S::SoundClipT>();
    c->interval = grow, c->at_end = true, c->offset = offset, c->delay = delay, c->name = name;
    p.pkg->composition->sounds.push_back(std::move(c));
  };
  sound("rise.wav", 0, -s / 4), sound("tap.wav", -s / 2, 0), sound("late.wav", 5 * s, 0);
  sound("rain.wav", -s, 0), p.pkg->composition->sounds.back()->loops = true;
  sound("song.wav", -s, 0), p.pkg->composition->sounds.back()->under_speech = 12;
  sound("wind.wav", -s, 0), p.pkg->composition->sounds.back()->until = std::make_unique<S::SoundEnd>(rest, true, -s / 2);
  const std::string md = markdown(p);
  const std::size_t grows = md.find("| grow |"), tap = md.find("| 30 | 0:00.5 |  | sound |  | tap.wav |"),
                    rise = md.find("| 60 | 0:01.0 |  | sound |  | rise.wav (begins 0.2 s before) |"),
                    late = md.find("| 119 | 0:01.9 |  | sound |  | late.wav (begins after the last frame: not heard) |");
  EXPECT_TRUE(has(md, "| song.wav (stays 12.0 LU under speech) |")) << md;
  EXPECT_TRUE(has(md, "| rain.wav (round and round to the scene's end, for 2.0 s) |")) << md;
  EXPECT_TRUE(has(md, "| wind.wav (for up to 1.5 s) |")) << md;
  EXPECT_TRUE(grows < tap && tap < rise && rise < late && late != std::string::npos) << md;
}

TEST(Storyboard, WhatTheFilmClaimsIsListedByWhatShowsItTheOpenFirst) {
  et::Package p;
  const std::uint32_t oval = panel(p, 0, 0, 2, 1), late = panel(p, 3, 0, 1, 1), away = panel(p, 30, 0, 1, 1);
  const char* names[] = {"oval", "late", "away"};
  for (const std::uint32_t n : {oval, late, away}) p.pkg->composition->nodes[n]->key = names[n - oval];
  const std::uint32_t rest = p.frames(2 * kSecond), more = p.frames(2 * kSecond);
  p.t().root = p.seq({rest, more});
  p.base(late, P::Visible, constant({0}));
  p.tween(late, P::Visible, more, constant({1}), constant({1}));
  p.tween(oval, P::Visible, more, constant({0}), constant({0}));
  auto claim = [&](const char* says, S::Grounds grounds, std::vector<std::uint32_t> about) -> S::ClaimT& {
    auto c = std::make_unique<S::ClaimT>();
    c->says = says, c->grounds = grounds;
    for (const std::uint32_t n : about) c->about.push_back(std::make_unique<S::ClaimSubjectT>()), c->about.back()->node = n;
    p.pkg->composition->claims.push_back(std::move(c));
    return *p.pkg->composition->claims.back();
  };
  const std::string without = markdown(p);
  EXPECT_FALSE(has(without, "## Claims"));
  S::ClaimT& place = claim("Its place\nis tonight's.", S::Grounds::Computed, {oval, 999});
  place.model = "T96", place.holds = ".5 to 10 nPa", place.leaves = "below .5", place.changed = {"height x 2.5", "slowed"};
  place.about[0]->name = "tonight";
  claim("Its look.", S::Grounds::Staged, {oval, late});
  claim("Water.", S::Grounds::LeftOut, {});
  claim("It weighs so much.", S::Grounds::Measured, {late}).value = "3";
  p.pkg->composition->claims.back()->unit = "kg";
  S::ClaimT& data = claim("", S::Grounds::NotSaid, {away});
  data.unit = "K", data.sources.push_back(std::make_unique<S::ClaimSourceT>());
  data.sources[0]->name = "ERA5", data.sources[0]->licence = "CC BY 4.0";
  const std::string md = markdown(p), listed = md.substr(md.find("## Claims"), md.find("## Findings") - md.find("## Claims"));
  EXPECT_TRUE(has(listed, "5 claims: 1 open, 1 outside the range of its model, 1 changed on purpose, 1 staged.")) << listed;
  // The late panel first, for its open claim; what is said of two things is written once.
  EXPECT_TRUE(has(listed, "\"late\", scene.py:")) << listed;
  EXPECT_TRUE(has(listed, "Cells: 2.\n\n1. **Open.** Measured: \"It weighs so much.\", 3 kg\n2. Staged: \"Its look.\"\n")) << listed;
  EXPECT_TRUE(has(listed, "### `tonight` (Path \"oval\", scene.py:")) << listed;
  EXPECT_TRUE(has(listed, "Cells: 1.\n\n3. Computed: \"Its place is tonight's.\"\n   - Model: T96\n   - Valid for: .5 to 10 nPa\n"
                          "   - Outside that here: below .5\n   - Changed on purpose: height x 2.5\n   - Changed on purpose: slowed\n"
                          "- See 2: \"Its look.\"\n")) << listed;
  EXPECT_TRUE(has(listed, "### Of nothing named on screen\n\n5. Left out: \"Water.\"\n")) << listed;
  EXPECT_TRUE(has(listed, "No cell shows it.\n\n4. In K\n   - Source: ERA5; CC BY 4.0\n")) << listed;
  // Nothing else of the storyboard says otherwise for them.
  EXPECT_EQ(md.substr(0, md.find("\n## Claims")), without.substr(0, without.find("\n## Findings")));
}

TEST(Storyboard, WhatBecameSomethingElseIsStillSeenAndFiguresSaidWithoutAClaimAreListed) {
  et::Package p;
  const std::uint32_t to = panel(p, 0, 0, 1, 1), grow = p.frames(kSecond), voice = p.fixed(3 * palladion::eval::kFlicksPerSecond, "voice");
  p.base(to, P::Visible, constant({0}));
  p.t().root = p.seq({p.become(panel(p, 0, 0, 2, 1), {to}, grow), grow, voice});
  auto one = std::make_unique<S::ClaimT>();
  one->says = "It becomes this.", one->grounds = S::Grounds::Staged;
  one->about.push_back(std::make_unique<S::ClaimSubjectT>()), one->about.back()->node = to;
  p.pkg->composition->claims.push_back(std::move(one));
  lint::test::narrate(p, voice, true);
  const std::string md = markdown(p);
  EXPECT_FALSE(has(md, "No cell shows it.")) << md;
  EXPECT_TRUE(has(md, "### Said and shown without a claim\n")) << md;
  EXPECT_TRUE(has(md, "\n- Said at 0:01.5: \"Half, then a quarter.\"\n")) << md;
}

TEST(Storyboard, AFigureIsHeardInDigitsAndInWords) {
  et::Package p;
  panel(p, 0, 0, 1, 1);
  const std::uint32_t voice = p.fixed(3 * palladion::eval::kFlicksPerSecond, "voice");
  p.t().root = p.seq({voice});
  lint::test::narrate(p, voice, true);
  auto& clip = *p.pkg->composition->narrations.back();
  clip.text = "It is \u221240 \u00B0C. H2O freezes in the third hour. A quarter of it melts! Nine remain. Thirteen of 1.5 million\u2014no more";
  clip.words.clear();
  p.pkg->composition->claims.push_back(std::make_unique<S::ClaimT>());
  p.pkg->composition->claims.back()->says = "It freezes.";
  const std::string md = markdown(p);
  EXPECT_TRUE(has(md, "- Said at 0:00.0: \"It is \u221240 \u00B0C.\"\n- Said after 0:00.0: \"A quarter of it melts!\"\n"
                      "- Said after 0:00.0: \"Thirteen of 1.5 million\u2014no more\"\n")) << md;
}

// The cells of each heading of the claims that begins so.
std::vector<std::string> cells_under(const std::string& md, const std::string& heading) {
  std::vector<std::string> out;
  for (std::size_t at = md.find("\n### " + heading); at != md.npos; at = md.find("\n### " + heading, at + 1)) {
    const std::size_t from = md.find("\n\n", at) + 2;
    out.push_back(md.substr(from, md.find('\n', from) - from));
  }
  return out;
}

TEST(Storyboard, AThingTransformedTwiceIsStillSeenAndItsClaimsAreItsOwn) {
  et::Package p;
  const std::uint32_t dot = panel(p, 0, 0, 1, 1), square = panel(p, 0, 0, 2, 2), circle = panel(p, 0, 0, 3, 3), other = panel(p, 5, 0, 1, 1);
  const std::uint32_t rest = p.frames(2 * kSecond), first = p.frames(kSecond), still = p.frames(2 * kSecond), second = p.frames(kSecond), end = p.frames(2 * kSecond);
  for (const std::uint32_t n : {square, circle}) p.base(n, P::Visible, constant({0}));
  const std::uint32_t now = p.become(dot, {square}, first), later = p.become(dot, {circle}, second);
  p.t().root = p.seq({rest, now, first, still, later, second, end});
  for (const std::uint32_t n : {dot, other}) {  // two of one name, as a loop makes them
    p.pkg->composition->nodes[n]->provenance->line = 7;
    auto c = std::make_unique<S::ClaimT>();
    c->says = "It weighs " + std::to_string(n) + " kg.", c->grounds = S::Grounds::Staged;
    c->about.push_back(std::make_unique<S::ClaimSubjectT>()), c->about.back()->node = n, c->about.back()->name = "dot";
    p.pkg->composition->claims.push_back(std::move(c));
  }
  const std::string md = markdown(p);
  EXPECT_EQ(cells_under(md, "`dot` (Path, scene.py:7)"), (std::vector<std::string>{"Cells: 1-3.", "Cells: 1-3."})) << md;
}

TEST(Storyboard, ThingsOfWhichTheSameIsClaimedAreListedTogether) {
  et::Package p;
  auto one = std::make_unique<S::ClaimT>();
  one->says = "They lie here.", one->grounds = S::Grounds::Staged;
  for (int k = 0; k < 5; ++k) {
    const std::uint32_t n = panel(p, k - 2, 0, .5, .5);
    p.pkg->composition->nodes[n]->key = "p" + std::to_string(k);
    one->about.push_back(std::make_unique<S::ClaimSubjectT>()), one->about.back()->node = n;
  }
  p.pkg->composition->claims.push_back(std::move(one));
  p.t().root = p.frames(2 * kSecond);
  const std::string md = markdown(p);
  EXPECT_TRUE(has(md, " and 2 more\n\nCells: 1.\n\n1. Staged: \"They lie here.\"\n\n## Findings")) << md;
  EXPECT_TRUE(has(md, "\"p2\"") && !has(md.substr(md.find("## Claims")), "\"p3\"")) << md;
}

TEST(Storyboard, TheWordsBesideThePicturesAndTheWordAnActionIsPinnedTo) {
  for (const bool measured : {true, false}) {
    et::Package p;
    const std::uint32_t a = p.path(0, et::unit_square());
    constexpr std::int64_t s = palladion::eval::kFlicksPerSecond;
    const std::uint32_t lead = p.frames(kSecond), voice = p.fixed(3 * s, "voice"), tail = p.frames(kSecond);
    const std::uint32_t before = p.elastic(0), grow = p.frames(6, "grow"), next = p.frames(6, "next"), after = p.elastic(0);
    const std::uint32_t pair = p.seq({grow, next});
    p.t().root = p.par({p.seq({lead, voice, tail}), p.seq({before, pair, after})});
    using K = S::TimeAnchorKind;
    p.constrain({K::IntervalStart, voice}, {K::IntervalStart, pair}, 2 * s, 2 * s);  // on "quarter"
    p.tween(a, P::Translation, grow, constant({0, 0, 0}), constant({1, 0, 0}));
    p.tween(a, P::Translation, next, constant({1, 0, 0}), constant({2, 0, 0}));
    lint::test::narrate(p, voice, measured);
    const std::string md = markdown(p);
    // The square rests to 3 s, when "quarter" begins, then to the end.
    EXPECT_TRUE(has(md, "s | Half, then a |")) << md;
    EXPECT_TRUE(has(md, "s | quarter. |")) << md;
    EXPECT_TRUE(has(md, "| \"quarter\" |  |\n")) << md;
    EXPECT_EQ(has(md, "times are estimated"), !measured) << md;
    EXPECT_TRUE(has(md, "| during quarter | the end of grow scene.py:")) << md;  // `next` follows it unpinned
  }
}

TEST(Storyboard, APinNamesEveryWordItMayBeAndTheNarrationsStart) {
  // Offsets into the narration, from "Half" at its start and "a" two thousandths before "quarter" at 2 s.
  constexpr std::int64_t s = palladion::eval::kFlicksPerSecond;
  for (const auto& [offset, half, cue] : {std::tuple{2 * s, std::int64_t(0), "| \"a\" or \"quarter\" |  |\n"},
                                          std::tuple{std::int64_t(0), std::int64_t(0), "| the narration's start (\"Half\") |  |\n"},
                                          std::tuple{std::int64_t(0), s / 2, "| the narration's start |  |\n"}}) {
    et::Package p;
    const std::uint32_t a = p.path(0, et::unit_square());
    const std::uint32_t lead = p.frames(kSecond), voice = p.fixed(3 * s, "voice"), tail = p.frames(kSecond);
    const std::uint32_t before = p.elastic(0), grow = p.frames(6, "grow"), after = p.elastic(0);
    p.t().root = p.par({p.seq({lead, voice, tail}), p.seq({before, grow, after})});
    p.constrain({S::TimeAnchorKind::IntervalStart, voice}, {S::TimeAnchorKind::IntervalStart, grow}, offset, offset);
    p.tween(a, P::Translation, grow, constant({0, 0, 0}), constant({1, 0, 0}));
    lint::test::narrate(p, voice, true);
    auto& words = p.pkg->composition->narrations[0]->words;
    words[0] = {0, 4, half, s};
    words[2] = {11, 12, 2 * s - s / 500, 2 * s};
    const std::string md = markdown(p);
    EXPECT_TRUE(has(md, cue)) << md;
  }
}

TEST(Storyboard, WhatIsShownAtACueIsPinnedToIt) {
  constexpr std::int64_t s = palladion::eval::kFlicksPerSecond;
  using K = S::TimeAnchorKind;
  for (const bool at_end : {false, true}) {  // Add(label).at(cue), and an item whose end is held to the cue
    et::Package p;
    const std::uint32_t a = p.path(0, et::unit_square());
    const std::uint32_t lead = p.frames(kSecond), voice = p.fixed(3 * s, "voice"), tail = p.frames(kSecond);
    const std::uint32_t before = p.elastic(0), add = p.frames(at_end ? 30 : 0, "Add"), after = p.elastic(0);
    const std::uint32_t wait = p.elastic(0), presence = p.frames(0, "presence"), rest = p.elastic(0);
    p.t().root = p.par({p.seq({lead, voice, tail}), p.seq({before, add, after}), p.seq({wait, presence, rest})});
    const K edge = at_end ? K::IntervalEnd : K::IntervalStart;
    p.constrain({K::IntervalStart, voice}, {edge, add}, 2 * s, 2 * s);  // on "quarter"
    p.constrain({edge, add}, {K::IntervalStart, presence}, 0, 0, "presence");
    p.base(a, P::Visible, constant({0}));
    p.tween(a, P::Visible, presence, constant({1}), constant({1}));
    lint::test::narrate(p, voice, true);
    const std::string md = markdown(p);
    EXPECT_TRUE(has(md, "| 180 | 0:03.0 | 0.0 s | shown |")) << md;
    EXPECT_TRUE(has(md, "| \"quarter\" |  |\n")) << md;
  }
}

TEST(Storyboard, WordsWhoseTimesDoNotAscendAreEachSaidOnceWhereTheyBegin) {
  constexpr std::int64_t s = palladion::eval::kFlicksPerSecond;
  et::Package p;
  const std::uint32_t a = p.path(0, et::unit_square());
  const std::uint32_t voice = p.fixed(3 * s, "voice"), go = p.frames(6, "go"), rest = p.frames(kSecond), hold = p.frames(75);
  p.t().root = p.par({p.seq({voice, p.frames(kSecond)}), p.seq({hold, go, rest})});  // it moves at 1.25 s
  p.tween(a, P::Translation, go, constant({0, 0, 0}), constant({1, 0, 0}));
  lint::test::narrate(p, voice, true);
  auto& words = p.pkg->composition->narrations[0]->words;  // "then" is said last, and "a" as the square moves
  words[1] = {6, 10, 5 * s / 2, 3 * s};
  words[2] = {11, 12, s, 3 * s / 2};
  const std::string md = markdown(p);
  EXPECT_TRUE(has(md, "s | Half, a |")) << md;
  EXPECT_TRUE(has(md, "s | then quarter. |")) << md;
  EXPECT_TRUE(has(md, "| during a |")) << md;
}

}  // namespace
