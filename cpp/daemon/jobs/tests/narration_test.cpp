// Narration clips (package.fbs NarrationClip; C1 K9): the validator's rules, the overlap
// refusal after the solve, the lowering of a pin at a word to a whole-frame constraint from the
// clip's leaf, and that rendering does not read a narration (its bytes move no frame key).
#include <gtest/gtest.h>

#include <array>
#include <limits>

#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "scene_build.h"

namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace S = palladion::schema;
using palladion::eval::kFlicksPerSecond;

namespace {

constexpr std::int64_t kF = kFlicksPerSecond / 30;  // Flicks per frame at 30 fps

void name_blob(et::Package& p, std::uint8_t fill, std::uint64_t size, std::string role) {
  std::array<std::uint8_t, 32> bytes;
  bytes.fill(fill);
  auto b = std::make_unique<S::BlobT>();
  b->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(bytes));
  b->size = size;
  b->role = std::move(role);
  p.pkg->blobs.push_back(std::move(b));
}

void clip(et::Package& p, std::uint32_t blob, std::uint32_t interval, std::int64_t duration, std::string key) {
  auto c = std::make_unique<S::NarrationClipT>();
  c->blob = blob;
  c->interval = interval;
  c->duration = duration;
  c->key = std::move(key);
  p.pkg->composition->narrations.push_back(std::move(c));
}

std::int64_t up(std::int64_t flicks) { return (flicks + kF - 1) / kF * kF; }

// A disc that slides for 20 frames beside a narration of 2.5 s (75 frames, exactly).
et::Package scene(std::uint8_t audio = 0x11, std::int64_t duration = kFlicksPerSecond * 5 / 2) {
  et::Package p(30);
  name_blob(p, audio, 1000, "narration");
  const std::uint32_t n = p.fixed(up(duration), "narration");
  const std::uint32_t slide = p.frames(20, "slide");
  p.t().root = p.par({n, slide});
  clip(p, 0, n, duration, "voice");
  const std::uint32_t disc = p.path(0, et::unit_square());
  S::TweenT tw;
  tw.from = et::constant({-2, 0, 0});
  tw.to = et::constant({2, 0, 0});
  S::ClipContentUnion content;
  content.Set(std::move(tw));
  p.clip(disc, S::PropertyId::Translation, slide, std::move(content));
  return p;
}

std::string build_messages(et::Package& p) {
  ir::Diagnostics d;
  ir::build_package(p.wire(), d);
  return et::messages(d);
}

TEST(NarrationClip, AValidClipBuilds) {
  et::Package p = scene();
  ir::Diagnostics d;
  EXPECT_TRUE(ir::build_package(p.wire(), d)) << et::messages(d);
}

TEST(NarrationClip, WordsLieInTheTextAndTheAudio) {
  const auto with = [](std::string text, std::vector<S::SpokenWord> words) {
    et::Package p = scene();
    p.pkg->composition->narrations[0]->text = std::move(text);
    p.pkg->composition->narrations[0]->words = std::move(words);
    return p;
  };
  constexpr std::int64_t kEnd = kFlicksPerSecond * 5 / 2;
  et::Package good = with("\xCF\x80 r\xC2\xB2.", {{0, 1, 0, 10}, {2, 5, 10, kEnd}});  // π r².
  EXPECT_EQ(build_messages(good), "");
  const std::vector<std::pair<std::vector<S::SpokenWord>, std::string>> refused = {
      {{{2, 6, 0, 1}}, "is not the text's next"},                  // past the text's five code points
      {{{2, 3, 0, 1}, {2, 5, 1, 2}}, "word 1 is not the text's"},  // over the word before
      {{{1, 1, 0, 1}}, "is not the text's next"},                  // empty
      {{{0, 1, 0, kEnd + 1}}, "not a span within the audio's"},
      {{{0, 1, 5, 4}}, "not a span within the audio's"},
      {{{0, 1, -1, 4}}, "not a span within the audio's"},
  };
  for (const auto& [words, why] : refused) {
    et::Package p = with("\xCF\x80 r\xC2\xB2.", words);
    EXPECT_NE(build_messages(p).find(why), std::string::npos) << why;
  }
}

TEST(NarrationClip, TheValidatorsRules) {
  {
    et::Package p = scene();
    p.pkg->composition->narrations[0]->blob = 3;
    EXPECT_NE(build_messages(p).find("not in the package's blob table"), std::string::npos);
  }
  {
    et::Package p = scene();
    p.pkg->blobs[0]->role = "music";
    EXPECT_NE(build_messages(p).find("role is not \"narration\""), std::string::npos);
  }
  {
    et::Package p = scene();
    p.pkg->composition->narrations[0]->duration = 0;
    EXPECT_NE(build_messages(p).find("duration is not positive"), std::string::npos);
  }
  {
    et::Package p = scene();
    p.pkg->composition->narrations[0]->duration += 1;  // now rounds up to 76 frames
    EXPECT_NE(build_messages(p).find("rounded up to the frame grid"), std::string::npos);
  }
  {
    et::Package p = scene();
    p.pkg->composition->narrations[0]->duration = std::numeric_limits<std::int64_t>::max();
    EXPECT_NE(build_messages(p).find("not representable"), std::string::npos);
  }
  {
    et::Package p = scene();
    const std::uint32_t stray = p.frames(75, "not under the root");
    p.pkg->composition->narrations[0]->interval = stray;
    EXPECT_NE(build_messages(p).find("not an interval under the timing's root"), std::string::npos);
  }
  {
    et::Package p = scene();
    p.pkg->composition->narrations[0]->interval = p.t().root;  // the Parallel group
    EXPECT_NE(build_messages(p).find("not a leaf"), std::string::npos);
  }
}

TEST(NarrationClip, OverlappingNarrationsAreRefused) {
  et::Package p(30);
  name_blob(p, 0x11, 10, "narration");
  name_blob(p, 0x22, 10, "narration");
  const std::uint32_t a = p.frames(30, "first"), b = p.frames(30, "second");
  p.t().root = p.par({a, b});
  clip(p, 0, a, 30 * kF, "one");
  clip(p, 1, b, 30 * kF, "two");
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(p.wire(), d));
  ASSERT_TRUE(d.contains("NARRATION_OVERLAP")) << et::messages(d);
  EXPECT_NE(et::messages(d).find("narration 0 \"one\" and narration 1 \"two\" both play from frame 0 to frame 29"),
            std::string::npos)
      << et::messages(d);
  // Many at once: one diagnostic for each that starts while another plays, not one per pair.
  et::Package m(30);
  std::vector<std::uint32_t> all;
  for (std::uint8_t k = 0; k < 40; ++k) {
    name_blob(m, k, 10, "narration");
    all.push_back(m.frames(1, "n"));
  }
  m.t().root = m.par(all);
  for (std::uint32_t k = 0; k < 40; ++k) clip(m, k, all[k], kF, "n" + std::to_string(k));
  ir::Diagnostics many;
  EXPECT_FALSE(ir::build_package(m.wire(), many));
  EXPECT_EQ(many.items().size(), 39u);
  // In sequence they build.
  et::Package q(30);
  name_blob(q, 0x11, 10, "narration");
  name_blob(q, 0x22, 10, "narration");
  const std::uint32_t qa = q.frames(30, "first"), qb = q.frames(30, "second");
  q.t().root = q.seq({qa, qb});
  clip(q, 0, qa, 30 * kF, "one");
  clip(q, 1, qb, 30 * kF, "two");
  ir::Diagnostics e;
  EXPECT_TRUE(ir::build_package(q.wire(), e)) << et::messages(e);
}

// Rendering does not read a narration: other audio bytes of the same rounded length change the
// package hash and no frame key (so no render key).
TEST(NarrationClip, AudioBytesMoveNoFrameKey) {
  et::Package a = scene(0x11), b = scene(0x99, kFlicksPerSecond * 5 / 2 - 7);  // same 75 frames
  et::Package digest_only = scene(0x99);
  ir::Diagnostics d;
  auto pa = ir::build_package(a.wire(), d), pb = ir::build_package(b.wire(), d);
  auto pd = ir::build_package(digest_only.wire(), d);
  ASSERT_TRUE(pa && pb && pd) << et::messages(d);
  EXPECT_NE(pa->package_hash, pd->package_hash) << "the audio's digest alone is in the package hash";
  EXPECT_NE(pa->package_hash, pb->package_hash);
  auto ca = ir::parse_container(pa->file, ir::Verify::Full, d), cb = ir::parse_container(pb->file, ir::Verify::Full, d);
  ASSERT_TRUE(ca && cb) << et::messages(d);
  auto ea = palladion::eval::SceneEvaluator::create(*ca, d), eb = palladion::eval::SceneEvaluator::create(*cb, d);
  ASSERT_TRUE(ea && eb) << et::messages(d);
  ASSERT_EQ(ea->duration(), 75);
  for (std::int64_t f = 0; f < ea->duration(); ++f) EXPECT_EQ(et::key_of(*ea, f), et::key_of(*eb, f)) << "frame " << f;
}

// The lowering of a pin at a word: a Constraint from the clip's leaf start, lo = hi = the word's
// offset rounded to whole frames. root = Parallel(Sequential(hold, narration), Sequential(lead,
// pinned), gate): the narration waits for the 2 s gate, so its start is the solve's.
std::optional<std::vector<std::pair<std::int64_t, std::int64_t>>> pinned(std::int64_t offset, ir::Diagnostics& d,
                                                                         std::uint32_t& narr, std::uint32_t& pin) {
  et::Package p(30);
  name_blob(p, 0x11, 10, "narration");
  const std::uint32_t hold = p.elastic(kF * 37 / 3, "hold");  // prefers 12.33 frames
  narr = p.fixed(kF * 151, "narration");
  const std::uint32_t lead = p.elastic(kF * 5, "lead");
  pin = p.frames(10, "pinned");
  const std::uint32_t gate = p.frames(60, "gate");
  const std::uint32_t a = p.seq({hold, narr}), b = p.seq({lead, pin});
  p.t().root = p.par({a, b, gate});
  clip(p, 0, narr, kF * 151, "voice");
  p.constrain(et::end(gate), et::start(narr), 0, et::kUnboundedHi, "after the gate");
  p.constrain(et::start(narr), et::start(pin), offset, offset, "at the word");
  auto built = ir::build_package(p.wire(), d);
  if (!built) return std::nullopt;
  auto c = ir::parse_container(built->file, ir::Verify::Structure, d);
  std::vector<std::pair<std::int64_t, std::int64_t>> out;
  for (const auto* s : *c->package()->baked()->solved()) out.emplace_back(s->start(), s->end());
  return out;
}

TEST(NarrationClip, AWordPinIsAWholeFrameConstraintFromASolvedStart) {
  ir::Diagnostics d;
  std::uint32_t narr = 0, pin = 0;
  const std::int64_t word = kFlicksPerSecond * 1517 / 1000;  // 45.51 frames
  const std::int64_t rounded = (2 * word + kF) / (2 * kF) * kF;  // 46 frames: nearest, ties later
  auto s = pinned(rounded, d, narr, pin);
  ASSERT_TRUE(s) << et::messages(d);
  EXPECT_EQ((*s)[narr].first, 60) << "the narration waits for the gate";
  EXPECT_EQ((*s)[narr].second - (*s)[narr].first, 151);
  EXPECT_EQ((*s)[pin].first, 60 + 46);
}

TEST(NarrationClip, AnUnroundedWordPinIsRefused) {
  ir::Diagnostics d;
  std::uint32_t narr = 0, pin = 0;
  // The solve rounds no hard bound: the lowering must round, or the build refuses.
  EXPECT_FALSE(pinned(kFlicksPerSecond * 1517 / 1000, d, narr, pin));
  EXPECT_TRUE(d.contains("GRID_INFEASIBLE")) << et::messages(d);
  EXPECT_NE(et::messages(d).find("not a whole number of frames"), std::string::npos) << et::messages(d);
}

}  // namespace
