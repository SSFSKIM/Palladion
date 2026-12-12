// Track resolution on solved times (K1.c, G2): half-open boundaries, the terminal
// hold, from_current(), AMBIGUOUS_PREDECESSOR, PROPERTY_CONFLICT, a fixture where a
// clip's preferred and solved boundaries differ, and a spring's start refused when it
// depends on a runtime input.
#include <gtest/gtest.h>

#include "palladion/eval/timing.h"
#include "palladion/eval/tracks.h"
#include "scene_fixture.h"

namespace palladion::eval {
namespace {

using namespace test;
using P = S::PropertyId;

struct Result {
  std::optional<SolvedTiming> timing;
  std::optional<std::vector<Predecessor>> from;
  ir::Diagnostics d;
};

Result resolve(Scene& s) {
  Result r;
  const S::ScenePackage& pkg = s.pack();
  r.timing = solve_timing(pkg, r.d);
  if (r.timing) r.from = resolve_tracks(pkg, r.timing->intervals, r.d);
  return r;
}

std::string messages(const ir::Diagnostics& d) {
  std::string s;
  for (const auto& i : d.items()) s += std::string(i.code->code) + ": " + i.message + "\n";
  return s;
}

/// Three beats back to back: [0, 10), [10, 20), [20, 30) frames.
struct Three {
  Scene s;
  std::uint32_t n, a, b, c;
  Three() {
    n = s.node();
    a = s.frames(10);
    b = s.frames(10);
    c = s.frames(10);
    s.t().root = s.seq({a, b, c});
  }
};

TEST(Tracks, HalfOpenClipsThatMeetDoNotConflict) {
  Three f;
  f.s.tween(f.n, P::Opacity, f.a, constant({0}), constant({1}));
  f.s.tween(f.n, P::Opacity, f.b, constant({1}), constant({0}));
  Result r = resolve(f.s);
  ASSERT_TRUE(r.from) << messages(r.d);
  EXPECT_TRUE(r.d.items().empty());
}

TEST(Tracks, OverlappingAbsoluteClipsConflict) {
  Scene s;
  const auto n = s.node();
  const auto a = s.frames(10), b = s.frames(10);
  s.t().root = s.par({a, b});
  s.tween(n, P::Opacity, a, constant({0}), constant({1}), S::ClipMode::Absolute, 31);
  s.tween(n, P::Opacity, b, constant({1}), constant({0}), S::ClipMode::Absolute, 32);
  Result r = resolve(s);
  EXPECT_FALSE(r.from);
  ASSERT_EQ(r.d.items().size(), 1u) << messages(r.d);
  const ir::Diagnostic& diag = r.d.items()[0];
  EXPECT_EQ(diag.code->code, "PROPERTY_CONFLICT");
  EXPECT_EQ(diag.line, 32u);
  EXPECT_EQ(diag.node_id, 0x5000u);
  EXPECT_EQ(diag.time_start, 0);
  EXPECT_EQ(diag.time_end, 10 * s.frame);
  EXPECT_NE(diag.message.find("Circle.opacity"), std::string::npos) << diag.message;

  // An additive clip may overlap; so may clips of another property.
  s.pkg->composition->tracks[0]->clips[1]->mode = S::ClipMode::Additive;
  Result ok = resolve(s);
  EXPECT_TRUE(ok.from) << messages(ok.d);
}

TEST(Tracks, FromCurrentIsTheLatestWriterEndingAtOrBeforeTheStart) {
  Three f;
  f.s.tween(f.n, P::Opacity, f.a, constant({0}), constant({1}));
  const auto w1 = f.s.tween(f.n, P::Opacity, f.b, constant({1}), constant({0.5}));
  const auto cur = f.s.tween(f.n, P::Opacity, f.c, from_current(), constant({0}));
  f.s.tween(f.n, P::Translation, f.a, from_current(), constant({1, 2, 0}));  // nothing before it: the base value
  Result r = resolve(f.s);
  ASSERT_TRUE(r.from) << messages(r.d);
  ASSERT_EQ(r.from->size(), 2u);
  EXPECT_EQ((*r.from)[0].track, 0u);
  EXPECT_EQ((*r.from)[0].clip, cur);
  EXPECT_EQ((*r.from)[0].predecessor, std::int32_t(w1));
  EXPECT_EQ((*r.from)[1].track, 1u);
  EXPECT_EQ((*r.from)[1].predecessor, -1);
}

TEST(Tracks, ATerminalHoldCarriesAcrossAGap) {
  // a [0, 10) writes; only an additive clip runs during b, and it is no writer; c
  // starts from the value a holds.
  Three f;
  const auto w = f.s.tween(f.n, P::Opacity, f.a, constant({0}), constant({0.25}));
  const auto cur = f.s.tween(f.n, P::Opacity, f.c, from_current(), constant({1}));
  f.s.tween(f.n, P::Opacity, f.b, constant({0}), constant({1}), S::ClipMode::Additive);
  Result r = resolve(f.s);
  ASSERT_TRUE(r.from) << messages(r.d);
  ASSERT_EQ(r.from->size(), 1u);
  EXPECT_EQ((*r.from)[0].clip, cur);
  EXPECT_EQ((*r.from)[0].predecessor, std::int32_t(w));
}

TEST(Tracks, TwoWritersAtOneInstantAreAnAmbiguousPredecessor) {
  // Two elastic beats that prefer no time solve to zero frames at frame 10, each
  // with an absolute clip: they share no frame, so they do not conflict, but the
  // clip that starts there from the current value has two latest writers.
  Scene s;
  const auto n = s.node();
  const auto a = s.frames(10), z1 = s.elastic(0), z2 = s.elastic(0), c = s.frames(10);
  const auto blip = s.par({z1, z2});
  s.t().root = s.seq({a, blip, c});
  s.tween(n, P::Opacity, z1, constant({0}), constant({1}), S::ClipMode::Absolute, 41);
  s.tween(n, P::Opacity, z2, constant({0}), constant({0.5}), S::ClipMode::Absolute, 42);
  s.tween(n, P::Opacity, c, from_current(), constant({0}), S::ClipMode::Absolute, 43);
  Result r = resolve(s);
  ASSERT_TRUE(r.timing);
  EXPECT_EQ(r.timing->intervals[z1].start(), 10);
  EXPECT_EQ(r.timing->intervals[z1].end(), 10);
  EXPECT_FALSE(r.from);
  ASSERT_EQ(r.d.items().size(), 1u) << messages(r.d);
  EXPECT_EQ(r.d.items()[0].code->code, "AMBIGUOUS_PREDECESSOR");
  EXPECT_EQ(r.d.items()[0].line, 43u);
  EXPECT_NE(r.d.items()[0].message.find("scene.py:41"), std::string::npos);
  EXPECT_NE(r.d.items()[0].message.find("scene.py:42"), std::string::npos);

  // Without the clip after them, the value they leave held is ambiguous instead.
  s.pkg->composition->tracks[0]->clips.pop_back();
  Result held = resolve(s);
  EXPECT_FALSE(held.from);
  ASSERT_EQ(held.d.items().size(), 1u) << messages(held.d);
  EXPECT_EQ(held.d.items()[0].code->code, "AMBIGUOUS_PREDECESSOR");
  EXPECT_EQ(held.d.items()[0].time_start, 10 * s.frame);

  // With one zero-length writer the order is clear: [0, 10) then the instant at 10.
  s.pkg->composition->tracks[0]->clips.pop_back();
  s.tween(n, P::Opacity, a, constant({1}), constant({0}));
  s.tween(n, P::Opacity, c, from_current(), constant({1}));
  Result one = resolve(s);
  ASSERT_TRUE(one.from) << messages(one.d);
  EXPECT_EQ(one.from->back().predecessor, 0);  // the clip on z1
}

TEST(Tracks, AClipAtTheInstantOfAnotherIsUnordered) {
  Scene s;
  const auto n = s.node();
  const auto a = s.frames(10), z1 = s.elastic(0), z2 = s.elastic(0);
  s.t().root = s.seq({a, s.par({z1, z2})});
  s.tween(n, P::Opacity, a, constant({0}), constant({1}));
  s.tween(n, P::Opacity, z1, constant({0}), constant({1}));
  s.tween(n, P::Opacity, z2, from_current(), constant({0.5}));
  Result r = resolve(s);
  EXPECT_FALSE(r.from);
  EXPECT_TRUE(r.d.contains("AMBIGUOUS_PREDECESSOR")) << messages(r.d);
}

TEST(Tracks, ThePredecessorFollowsSolvedNotPreferredBoundaries) {
  // Two branches in parallel. Branch one: w [0, 5) then x [5, 15). Branch two: an
  // elastic beat e preferring 12 frames, then y, whose start a cue at frame 20 pins.
  // At preferred durations y would start at 12, before x ends: its predecessor would
  // be w, and x and y would overlap. Solved, e stretches to 20 frames, so y starts
  // after x ends and x is its predecessor, with no conflict.
  Scene s(60);
  const auto n = s.node();
  const auto w = s.frames(5, "w"), x = s.frames(10, "x");
  const auto e = s.elastic(12 * s.frame, "e"), y = s.frames(10, "y");
  s.t().root = s.par({s.seq({w, x}), s.seq({e, y})});
  const auto q = s.cue("now", 20 * s.frame);
  s.constrain(cue_at(q), start(y), 0, 0);
  const auto cw = s.tween(n, P::Opacity, w, constant({0}), constant({0.5}));
  const auto cx = s.tween(n, P::Opacity, x, constant({0.5}), constant({1}));
  const auto cy = s.tween(n, P::Opacity, y, from_current(), constant({0}));
  (void)cw;
  Result r = resolve(s);
  ASSERT_TRUE(r.from) << messages(r.d);
  const auto& iv = s.t().intervals;
  EXPECT_EQ(iv[e]->preferred, 12 * s.frame);       // preferred: y at frame 12
  EXPECT_EQ(r.timing->intervals[y].start(), 20);  // solved: y at frame 20
  EXPECT_EQ(r.timing->intervals[x].end(), 15);
  ASSERT_EQ(r.from->size(), 1u);
  EXPECT_EQ((*r.from)[0].clip, cy);
  EXPECT_EQ((*r.from)[0].predecessor, std::int32_t(cx));

  // Pinned at the preferred time instead, y would overlap x.
  s.pkg->composition->cues[0]->time = 12 * s.frame;
  Result early = resolve(s);
  EXPECT_FALSE(early.from);
  EXPECT_TRUE(early.d.contains("PROPERTY_CONFLICT")) << messages(early.d);
}

TEST(Tracks, ASpringsStartMayNotDependOnARuntimeInput) {
  {  // through the base value
    Scene s;
    const auto n = s.node();
    const auto a = s.frames(30);
    s.t().root = a;
    const E amp = s.slider("amplitude");
    s.base(n, P::Opacity, expr({(amp * 0.5).id}));
    s.spring(n, P::Opacity, a, constant({1}), 100, 20, 1, 51);
    Result r = resolve(s);
    EXPECT_FALSE(r.from);
    ASSERT_EQ(r.d.items().size(), 1u) << messages(r.d);
    const ir::Diagnostic& diag = r.d.items()[0];
    EXPECT_EQ(diag.code->code, "RUNTIME_INPUT_IN_BAKED_SINK");
    EXPECT_EQ(diag.line, 51u);
    EXPECT_NE(diag.message.find("runtime input 'amplitude'"), std::string::npos) << diag.message;
    EXPECT_NE(diag.message.find("base value"), std::string::npos) << diag.message;
  }
  {  // through the end of the clip before it, two clips back
    Scene s;
    const auto n = s.node();
    const auto a = s.frames(10), b = s.frames(10), c = s.frames(30);
    s.t().root = s.seq({a, b, c});
    const E amp = s.slider("amplitude");
    s.tween(n, P::Opacity, a, constant({0}), expr({amp.id}));
    s.tween(n, P::Opacity, b, from_current(), constant({0.5}), S::ClipMode::Absolute, 0, (s.b.param(0) * amp).id);
    s.spring(n, P::Opacity, c, constant({1}), 100, 20, 1, 52);
    Result r = resolve(s);
    EXPECT_FALSE(r.from);
    EXPECT_TRUE(r.d.contains("RUNTIME_INPUT_IN_BAKED_SINK")) << messages(r.d);
  }
  {  // time is fine: a bake samples it
    Scene s;
    const auto n = s.node();
    const auto a = s.frames(10), c = s.frames(30);
    s.t().root = s.seq({a, c});
    s.slider("amplitude");
    s.tween(n, P::Opacity, a, constant({0}), expr({sin(s.b.time()).id}));
    s.spring(n, P::Opacity, c, constant({1}), 100, 20);
    Result r = resolve(s);
    EXPECT_TRUE(r.from) << messages(r.d);
  }
}

TEST(Tracks, ShapeIsCheckedBeforeAnySolve) {
  // check_tracks needs no solved times: the validation stage runs it before anything
  // typesets or solves.
  {
    Three f;
    f.s.tween(f.n, P::Opacity, 7, constant({0}), constant({1}));  // no interval 7
    ir::Diagnostics d;
    EXPECT_FALSE(check_tracks(f.s.pack(), d));
    EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
  }
  {  // base properties are sorted by id and unique, so every reader sees one value
    Three f;
    f.s.base(f.n, P::Opacity, constant({0.25}));
    f.s.base(f.n, P::Opacity, constant({0.75}));
    ir::Diagnostics d;
    EXPECT_FALSE(check_tracks(f.s.pack(), d));
    ASSERT_EQ(d.items().size(), 1u) << messages(d);
    EXPECT_NE(d.items()[0].message.find("sorted by id and unique"), std::string::npos);
    EXPECT_EQ(d.items()[0].node_id, 0x5000u);
    EXPECT_EQ(d.items()[0].line, 10u);
  }
  {
    Three f;
    f.s.base(f.n, P::Opacity, constant({1}));
    f.s.base(f.n, P::Scale, constant({1, 1, 1}));  // out of order: Scale's id is lower
    ir::Diagnostics d;
    EXPECT_FALSE(check_tracks(f.s.pack(), d));
  }
  {
    Three f;
    f.s.tween(f.n, P::Opacity, f.a, constant({0}), constant({1}));
    ir::Diagnostics d;
    EXPECT_TRUE(check_tracks(f.s.pack(), d));
    EXPECT_TRUE(d.items().empty());
  }
}

TEST(Tracks, StructureIsChecked) {
  {
    Three f;
    f.s.tween(f.n, P::Opacity, f.a, from_current(), constant({1}), S::ClipMode::Additive);
    Result r = resolve(f.s);
    EXPECT_FALSE(r.from);
    EXPECT_TRUE(r.d.contains("PACKAGE_INVALID")) << messages(r.d);
  }
  {
    Three f;
    f.s.tween(f.n, P::Translation, f.a, constant({0, 0}), constant({1, 1, 1}));
    Result r = resolve(f.s);
    EXPECT_FALSE(r.from);
    EXPECT_NE(messages(r.d).find("has 2 components; translation has 3"), std::string::npos) << messages(r.d);
  }
  {
    Three f;
    f.s.spring(f.n, P::Opacity, f.a, constant({1}), 0, 1);
    Result r = resolve(f.s);
    EXPECT_FALSE(r.from);
    EXPECT_TRUE(r.d.contains("PACKAGE_INVALID")) << messages(r.d);
  }
  {
    Three f;
    f.s.base(f.n, P::Opacity, from_current());
    Result r = resolve(f.s);
    EXPECT_FALSE(r.from);
    EXPECT_TRUE(r.d.contains("PACKAGE_INVALID")) << messages(r.d);
  }
}

TEST(Tracks, AClipTaggedWithoutItsTableIsInvalid) {
  // A Tween tag with no table (the object API cannot pack one: the tag is set in
  // place on a packed clip whose content is NONE, stored as every builder stores it).
  Three f;
  f.s.tween(f.n, P::Opacity, f.a, constant({0}), constant({1}));
  f.s.pkg->composition->tracks[0]->clips[0]->content.Reset();
  const S::ScenePackage& pkg = f.s.pack();
  const S::Clip* clip = pkg.composition()->tracks()->Get(0)->clips()->Get(0);
  auto* table = reinterpret_cast<flatbuffers::Table*>(const_cast<S::Clip*>(clip));
  ASSERT_TRUE(table->SetField<std::uint8_t>(S::Clip::VT_CONTENT_TYPE, std::uint8_t(S::ClipContent::Tween), 0));
  ASSERT_EQ(clip->content_type(), S::ClipContent::Tween);
  ir::Diagnostics d;
  EXPECT_FALSE(check_tracks(pkg, d));
  EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
  EXPECT_NE(messages(d).find("no content"), std::string::npos) << messages(d);
}

// ------------------------------------------------- C3 AD13: the step clip

/// A step's outputs: the previous sample, component by component (Params 1..n).
std::vector<std::uint32_t> previous(Scene& s, std::uint32_t n) {
  std::vector<std::uint32_t> out;
  for (std::uint32_t j = 0; j < n; ++j) out.push_back(s.b.param(1 + j).id);
  return out;
}

TEST(Tracks, AStepClipStartsFromTheCurrentValue) {
  Three f;
  f.s.tween(f.n, P::Opacity, f.a, constant({0}), constant({1}));
  f.s.step(f.n, P::Opacity, f.b, previous(f.s, 1));
  Result r = resolve(f.s);
  ASSERT_TRUE(r.from) << messages(r.d);
  ASSERT_EQ(r.from->size(), 1u);
  EXPECT_EQ((*r.from)[0].clip, 1u);
  EXPECT_EQ((*r.from)[0].predecessor, 0);
}

TEST(Tracks, AZeroLengthStepClipIsRefused) {
  // Refusal 1: it takes no step.
  Scene s;
  const auto n = s.node();
  const auto a = s.frames(10), z = s.elastic(0);
  s.t().root = s.seq({a, z});
  s.step(n, P::Opacity, z, previous(s, 1), 0, S::ClipMode::Absolute, 61);
  Result r = resolve(s);
  EXPECT_FALSE(r.from);
  ASSERT_EQ(r.d.items().size(), 1u) << messages(r.d);
  const ir::Diagnostic& diag = r.d.items()[0];
  EXPECT_EQ(diag.code->code, "PACKAGE_INVALID");
  EXPECT_EQ(diag.message,
            "Circle.opacity (the node at scene.py:10): the clip at scene.py:61 [10, 10) is a StepClip and solves to "
            "zero length: it takes no step. Give its interval a positive minimum length.");
  EXPECT_EQ(diag.node_id, 0x5000u);
  EXPECT_EQ(diag.line, 61u);
  EXPECT_EQ(diag.time_start, 10 * s.frame);
}

TEST(Tracks, AStepClipsStartMayNotDependOnARuntimeInput) {
  // Refusal 4: the start value is baked at build.
  {  // through the base value
    Scene s;
    const auto n = s.node();
    const auto a = s.frames(30);
    s.t().root = a;
    const E amp = s.slider("amplitude");
    s.base(n, P::Opacity, expr({(amp * 0.5).id}));
    s.step(n, P::Opacity, a, previous(s, 1), 0, S::ClipMode::Absolute, 71);
    Result r = resolve(s);
    EXPECT_FALSE(r.from);
    ASSERT_EQ(r.d.items().size(), 1u) << messages(r.d);
    const ir::Diagnostic& diag = r.d.items()[0];
    EXPECT_EQ(diag.code->code, "RUNTIME_INPUT_IN_BAKED_SINK");
    EXPECT_EQ(diag.line, 71u);
    EXPECT_EQ(diag.message,
              "Circle.opacity (the node at scene.py:10): the StepClip at the clip at scene.py:71 [0, 30) is baked at "
              "build from the current value, which depends on runtime input 'amplitude' through the property's base "
              "value. Give the property a value independent of the runtime input before the step clip.");
  }
  {  // through the end of the clip before it
    Scene s;
    const auto n = s.node();
    const auto a = s.frames(10), c = s.frames(30);
    s.t().root = s.seq({a, c});
    const E amp = s.slider("amplitude");
    s.tween(n, P::Opacity, a, constant({0}), expr({amp.id}), S::ClipMode::Absolute, 72);
    s.step(n, P::Opacity, c, previous(s, 1), 0, S::ClipMode::Absolute, 73);
    Result r = resolve(s);
    EXPECT_FALSE(r.from);
    ASSERT_EQ(r.d.items().size(), 1u) << messages(r.d);
    EXPECT_EQ(r.d.items()[0].code->code, "RUNTIME_INPUT_IN_BAKED_SINK");
    EXPECT_NE(r.d.items()[0].message.find("through the clip at scene.py:72 [0, 10) and what it starts from"),
              std::string::npos)
        << messages(r.d);
  }
  {  // through what the base value reads of another node (facts through reads)
    Scene s;
    const auto n = s.node(), m = s.node();
    const auto a = s.frames(30);
    s.t().root = a;
    const E amp = s.slider("amplitude");
    s.base(m, P::Opacity, expr({amp.id}));
    auto rd = std::make_unique<S::ReadT>();
    rd->node = m;
    rd->channel = S::ReadChannel::Property;
    rd->property = P::Opacity;
    s.pkg->composition->reads.push_back(std::move(rd));
    s.base(n, P::Opacity, expr({(s.b.read(0) * 2.0).id}));
    s.step(n, P::Opacity, a, previous(s, 1), 0, S::ClipMode::Absolute, 74);
    Result r = resolve(s);
    EXPECT_FALSE(r.from);
    ASSERT_EQ(r.d.items().size(), 1u) << messages(r.d);
    EXPECT_EQ(r.d.items()[0].code->code, "RUNTIME_INPUT_IN_BAKED_SINK");
    EXPECT_NE(r.d.items()[0].message.find("depends on a runtime input, read from another node, through the "
                                          "property's base value"),
              std::string::npos)
        << messages(r.d);
  }
  {  // reads the stage cannot take binding times through (validation refuses them first): a defect
    Scene s;
    const auto n = s.node();
    const auto a = s.frames(30);
    s.t().root = a;
    auto rd = std::make_unique<S::ReadT>();
    rd->node = 99;  // no such node
    rd->channel = S::ReadChannel::Property;
    rd->property = P::Opacity;
    s.pkg->composition->reads.push_back(std::move(rd));
    s.base(n, P::Opacity, expr({(s.b.read(0) * 2.0).id}));
    s.step(n, P::Opacity, a, previous(s, 1), 0, S::ClipMode::Absolute, 75);
    Result r = resolve(s);
    EXPECT_FALSE(r.from);
    ASSERT_EQ(r.d.items().size(), 1u) << messages(r.d);
    EXPECT_EQ(r.d.items()[0].code->code, "BUILD_INTERNAL");
    EXPECT_EQ(r.d.items()[0].message.rfind("track stage: a step clip's start could not take binding times through "
                                           "the scene's reads, which validation accepted: ",
                                           0),
              0u)
        << messages(r.d);
    EXPECT_NE(r.d.items()[0].message.find("Composition.reads[0]: node 99 does not exist"), std::string::npos)
        << messages(r.d);
  }
  {  // time is fine: the loop evaluates it at each frame
    Scene s;
    const auto n = s.node();
    const auto a = s.frames(10), c = s.frames(30);
    s.t().root = s.seq({a, c});
    s.slider("amplitude");
    s.tween(n, P::Opacity, a, constant({0}), expr({sin(s.b.time()).id}));
    s.step(n, P::Opacity, c, previous(s, 1));
    Result r = resolve(s);
    EXPECT_TRUE(r.from) << messages(r.d);
  }
}

TEST(Tracks, AStepClipsShapeIsChecked) {
  // Refusal 9, the track stage's part: absolute only; one output per component; a step.
  {
    Three f;
    f.s.step(f.n, P::Opacity, f.a, previous(f.s, 1), 0, S::ClipMode::Additive);
    ir::Diagnostics d;
    EXPECT_FALSE(check_tracks(f.s.pack(), d));
    ASSERT_EQ(d.items().size(), 1u) << messages(d);
    EXPECT_EQ(d.items()[0].code->code, "PACKAGE_INVALID");
    EXPECT_EQ(d.items()[0].message, "track 0, clip 0: a StepClip is an absolute clip");
  }
  {
    Three f;
    f.s.step(f.n, P::Translation, f.a, previous(f.s, 2));
    ir::Diagnostics d;
    EXPECT_FALSE(check_tracks(f.s.pack(), d));
    EXPECT_NE(messages(d).find("track 0, clip 0: the StepClip's step has 2 components; translation has 3"),
              std::string::npos)
        << messages(d);
  }
  {
    Three f;
    f.s.step(f.n, P::Opacity, f.a, previous(f.s, 1));
    f.s.pkg->composition->tracks[0]->clips[0]->content.AsStepClip()->step.reset();
    ir::Diagnostics d;
    EXPECT_FALSE(check_tracks(f.s.pack(), d));
    EXPECT_NE(messages(d).find("track 0, clip 0: the StepClip has no step"), std::string::npos) << messages(d);
  }
  {
    Three f;
    f.s.step(f.n, P::Opacity, f.a, previous(f.s, 1));
    ir::Diagnostics d;
    EXPECT_TRUE(check_tracks(f.s.pack(), d)) << messages(d);
  }
}

TEST(Tracks, TwoStepClipsSharingAFrameConflict) {
  // Refusal 9: one property advances by one step clip at a frame (PROPERTY_CONFLICT).
  Scene s;
  const auto n = s.node();
  const auto a = s.frames(10), b = s.frames(10);
  s.t().root = s.par({a, b});
  s.step(n, P::Opacity, a, previous(s, 1));
  s.step(n, P::Opacity, b, {(s.b.param(1) * 0.5).id}, 1);
  Result r = resolve(s);
  EXPECT_FALSE(r.from);
  ASSERT_EQ(r.d.items().size(), 1u) << messages(r.d);
  EXPECT_EQ(r.d.items()[0].code->code, "PROPERTY_CONFLICT");
  // Back to back, they meet without sharing a frame.
  Three f;
  f.s.step(f.n, P::Opacity, f.a, previous(f.s, 1));
  f.s.step(f.n, P::Opacity, f.b, previous(f.s, 1), 1);
  Result ok = resolve(f.s);
  EXPECT_TRUE(ok.from) << messages(ok.d);
}

}  // namespace
}  // namespace palladion::eval
