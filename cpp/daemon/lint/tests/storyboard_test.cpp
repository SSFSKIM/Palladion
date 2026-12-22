// The storyboard's text over hand-built scenes: which texts a picture is said to show, which rows
// the actions have, and the words beside both.
#include "palladion/daemon/lint/storyboard.h"

#include <gtest/gtest.h>

#include "hand_glyphs.h"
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

// Three items of an equation "abc", each a letter of its own.
et::HandEquation abc(et::Package& p) {
  et::HandEquation h = et::three_items(p, true);
  p.pkg->composition->nodes[h.node]->kind.AsEquation()->source = "abc";
  return h;
}

void opacity(et::Package& p, std::uint32_t node, std::uint32_t during, double from, double to) {
  p.tween(node, P::Opacity, during, constant({from}), constant({to}));
}

// 3 s of audio on `leaf`'s start: "Half, then a quarter." with "Half" at 0.5 s and "quarter" at 2 s.
void narrate(et::Package& p, std::uint32_t leaf, bool measured) {
  constexpr std::int64_t s = palladion::eval::kFlicksPerSecond;
  auto blob = std::make_unique<S::BlobT>();
  const std::array<std::uint8_t, 32> digest{0x11};
  blob->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(digest));
  blob->size = 10;
  blob->role = "narration";
  p.pkg->blobs.push_back(std::move(blob));
  auto clip = std::make_unique<S::NarrationClipT>();
  clip->interval = leaf;
  clip->duration = 3 * s;
  clip->text = "Half, then a quarter.";
  clip->words = {{0, 4, s / 2, s}, {6, 10, s, s * 5 / 4}, {11, 12, s * 3 / 2, s * 7 / 4}, {13, 20, 2 * s, s * 5 / 2}};
  clip->cue_grade = measured;
  p.pkg->composition->narrations.push_back(std::move(clip));
}

TEST(Storyboard, NamesTheTextsOfAPictureAndMarksTheNewOnes) {
  et::Package p;
  const et::HandEquation h = abc(p);
  const std::uint32_t rest = p.frames(2 * kSecond), out = p.frames(6, "FadeOut"), more = p.frames(2 * kSecond);
  p.t().root = p.seq({rest, out, more});
  opacity(p, h.glyphs[2], out, 1, 0);
  const std::string md = markdown(p, &h);
  EXPECT_TRUE(has(md, "s | **abc** |\n")) << md;
  EXPECT_TRUE(has(md, "s | **abc (part)** |\n")) << md;  // its last letter has left
}

TEST(Storyboard, ALiveNumberIsTheDigitsItShows) {
  et::Package p;
  et::HandEquation h = abc(p);
  p.pkg->composition->nodes[h.node]->kind.AsEquation()->source = "-15";
  // The slots of a sign (none), and of a digit that is the source's 1 or its 5.
  S::GlyphT& digit = *p.pkg->composition->nodes[h.glyphs[1]]->kind.AsGlyph();
  digit.alternates = {S::GlyphAlt(2, 3, 0, 0xFFFFFFFF)};
  p.base(h.glyphs[1], P::Choice, constant({1}));
  p.base(h.glyphs[0], P::Opacity, constant({0}));
  p.base(h.glyphs[2], P::Opacity, constant({0}));
  p.t().root = p.seq({p.frames(2 * kSecond)});
  const std::string md = markdown(p, &h);
  EXPECT_TRUE(has(md, "s | **5** |\n")) << md;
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
    narrate(p, voice, measured);
    const std::string md = markdown(p);
    // The square rests to 3 s, when "quarter" begins, then to the end.
    EXPECT_TRUE(has(md, "| Half, then a |")) << md;
    EXPECT_TRUE(has(md, "| quarter. |")) << md;
    EXPECT_TRUE(has(md, "| \"quarter\" |\n")) << md;
    EXPECT_EQ(has(md, "times are estimated"), !measured) << md;
    EXPECT_TRUE(has(md, "| during quarter |\n")) << md;  // `next` follows it unpinned
  }
}

}  // namespace
