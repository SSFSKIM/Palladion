// The timing solve (K1.c, G2): the fixtures of G2 (a conflicting cycle named,
// GRID_INFEASIBLE on a hard half-frame offset, whole frames in the odd-sum case, two
// runs equal), optimality against exhaustive search, invariance under input order,
// and the earliest optimum as the tie-break.
#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <limits>
#include <numeric>
#include <random>

#include "palladion/eval/time.h"
#include "palladion/eval/timing.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {
namespace {

namespace S = palladion::schema;
using timing::Int128;

constexpr std::int64_t kUnboundedLo = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t kUnboundedHi = std::numeric_limits<std::int64_t>::max();

/// A package with a timing table, at `fps` frames per second.
struct Timeline {
  std::unique_ptr<S::ScenePackageT> pkg = std::make_unique<S::ScenePackageT>();
  std::int64_t frame;  // Flicks per frame

  explicit Timeline(std::int64_t fps = 60) : frame(kFlicksPerSecond / fps) {
    pkg->schema_version = ir::kSchemaVersion;
    pkg->frame_rate = std::make_unique<S::Rational>(fps, 1);
    pkg->composition = std::make_unique<S::CompositionT>();
    pkg->composition->timing = std::make_unique<S::TimingT>();
  }
  S::TimingT& t() { return *pkg->composition->timing; }

  std::uint32_t interval(std::int64_t min, std::int64_t pref, std::int64_t max, double weight = 1.0,
                         S::IntervalGroup group = S::IntervalGroup::Leaf, std::vector<std::uint32_t> children = {},
                         std::string label = {}) {
    auto iv = std::make_unique<S::IntervalT>();
    iv->min = min;
    iv->preferred = pref;
    iv->max = max;
    iv->weight = weight;
    iv->group = group;
    iv->children = std::move(children);
    iv->label = std::move(label);
    iv->provenance = std::make_unique<S::ProvenanceT>();
    iv->provenance->file = "scene.py";
    iv->provenance->line = 100 + std::uint32_t(t().intervals.size());
    t().intervals.push_back(std::move(iv));
    return std::uint32_t(t().intervals.size() - 1);
  }
  std::uint32_t fixed(std::int64_t flicks, std::string label = {}) {
    return interval(flicks, flicks, flicks, 1.0, S::IntervalGroup::Leaf, {}, std::move(label));
  }
  std::uint32_t elastic(std::int64_t pref, std::string label = {}, double weight = 1.0) {
    return interval(0, pref, kUnboundedHi, weight, S::IntervalGroup::Leaf, {}, std::move(label));
  }
  std::uint32_t seq(std::vector<std::uint32_t> children, std::string label = {}) {
    return interval(0, 0, kUnboundedHi, 0.0, S::IntervalGroup::Sequential, std::move(children), std::move(label));
  }
  std::uint32_t par(std::vector<std::uint32_t> children, std::string label = {}) {
    return interval(0, 0, kUnboundedHi, 0.0, S::IntervalGroup::Parallel, std::move(children), std::move(label));
  }
  void constrain(S::TimeAnchor a, S::TimeAnchor b, std::int64_t lo, std::int64_t hi, std::string label = {},
                 std::uint32_t line = 7) {
    auto c = std::make_unique<S::ConstraintT>();
    c->a = std::make_unique<S::TimeAnchor>(a);
    c->b = std::make_unique<S::TimeAnchor>(b);
    c->lo = lo;
    c->hi = hi;
    c->label = std::move(label);
    c->provenance = std::make_unique<S::ProvenanceT>();
    c->provenance->file = "scene.py";
    c->provenance->line = line;
    t().constraints.push_back(std::move(c));
  }
  std::uint32_t cue(std::string name, std::int64_t time) {
    auto c = std::make_unique<S::CueT>();
    c->name = std::move(name);
    c->time = time;
    pkg->composition->cues.push_back(std::move(c));
    return std::uint32_t(pkg->composition->cues.size() - 1);
  }

  std::optional<SolvedTiming> solve(ir::Diagnostics& d) {
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    fbb.Finish(S::ScenePackage::Pack(fbb, pkg.get()));
    bytes.assign(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
    return solve_timing(*S::GetScenePackage(bytes.data()), d);
  }
  /// The same, with every interval's children vector written, empty ones included
  /// (the object API above leaves an empty vector out, as a build's repack does).
  std::optional<SolvedTiming> solve_with_empty_vectors(ir::Diagnostics& d) {
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    std::vector<flatbuffers::Offset<S::Interval>> intervals;
    for (const auto& iv : t().intervals)
      intervals.push_back(S::CreateIntervalDirect(fbb, iv->min, iv->preferred, iv->max, iv->weight, iv->group,
                                                  &iv->children, iv->node));
    std::vector<flatbuffers::Offset<S::Constraint>> constraints;
    for (const auto& c : t().constraints) constraints.push_back(S::CreateConstraint(fbb, c.get()));
    std::vector<flatbuffers::Offset<S::Cue>> cues;
    for (const auto& c : pkg->composition->cues) cues.push_back(S::CreateCueDirect(fbb, c->name.c_str(), c->time));
    const auto timing = S::CreateTiming(fbb, fbb.CreateVector(intervals), fbb.CreateVector(constraints), t().root);
    const auto cue_vector = fbb.CreateVector(cues);
    S::CompositionBuilder comp(fbb);
    comp.add_timing(timing);
    comp.add_cues(cue_vector);
    const auto composition = comp.Finish();
    S::ScenePackageBuilder root(fbb);
    root.add_schema_version(pkg->schema_version);
    root.add_frame_rate(pkg->frame_rate.get());
    root.add_composition(composition);
    fbb.Finish(root.Finish());
    bytes.assign(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
    return solve_timing(*S::GetScenePackage(bytes.data()), d);
  }
  std::vector<std::uint8_t> bytes;
};

S::TimeAnchor start(std::uint32_t i) { return S::TimeAnchor(S::TimeAnchorKind::IntervalStart, i); }
S::TimeAnchor end(std::uint32_t i) { return S::TimeAnchor(S::TimeAnchorKind::IntervalEnd, i); }
S::TimeAnchor scene_start() { return S::TimeAnchor(S::TimeAnchorKind::SceneStart, 0); }
S::TimeAnchor cue_at(std::uint32_t j) { return S::TimeAnchor(S::TimeAnchorKind::Cue, j); }

std::vector<std::pair<std::int64_t, std::int64_t>> spans(const SolvedTiming& s) {
  std::vector<std::pair<std::int64_t, std::int64_t>> out;
  for (const auto& iv : s.intervals) out.emplace_back(iv.start(), iv.end());
  return out;
}
using Spans = std::vector<std::pair<std::int64_t, std::int64_t>>;

// The items of the sequence, those of a sequence in it too; a Parallel is one, whatever plays in it.
TEST(TimelineItems, AreWhatPlaysOneAfterAnother) {
  Timeline tl;
  const auto frame = kFlicksPerSecond / 60;
  const auto a = tl.fixed(10 * frame), none = tl.fixed(0), b = tl.fixed(4 * frame), c = tl.fixed(7 * frame), d = tl.fixed(20 * frame),
             e = tl.fixed(5 * frame), f = tl.fixed(3 * frame);
  const auto inner = tl.seq({b, none, c}), both = tl.par({d, tl.seq({e, f})}), last = tl.fixed(6 * frame);
  tl.t().root = tl.seq({a, inner, both, last});
  tl.constrain(end(both), start(last), 2 * frame, 2 * frame);  // a gap
  ir::Diagnostics diagnostics;
  const auto solved = tl.solve(diagnostics);
  ASSERT_TRUE(solved);
  EXPECT_TRUE(timeline_items(*S::GetScenePackage(tl.bytes.data())).empty()) << "of a package that is not built";
  tl.pkg->baked = std::make_unique<S::BakedT>();
  tl.pkg->baked->solved = solved->intervals;
  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(S::ScenePackage::Pack(fbb, tl.pkg.get()));
  Spans items;
  for (const auto& i : timeline_items(*S::GetScenePackage(fbb.GetBufferPointer()))) items.emplace_back(i.start(), i.end());
  const std::int64_t gap = solved->intervals[last].start() - solved->intervals[both].end();
  EXPECT_EQ(items, (Spans{{0, 10}, {10, 14}, {14, 21}, {21, 41}, {41 + gap, 47 + gap}}));
  EXPECT_EQ(gap, 2);
}

TEST(TimingSolve, SequenceOfFixedBeats) {
  Timeline tl;
  const auto a = tl.fixed(kFlicksPerSecond), b = tl.fixed(kFlicksPerSecond / 2);
  tl.t().root = tl.seq({a, b});
  ir::Diagnostics d;
  const auto s = tl.solve(d);
  ASSERT_TRUE(s) << (d.items().empty() ? "" : d.items()[0].message);
  EXPECT_EQ(spans(*s), (Spans{{0, 60}, {60, 90}, {0, 90}}));
  EXPECT_EQ(s->duration, 90);
}

TEST(TimingSolve, HardBoundsOffTheGridThatCannotBeMetAreGridInfeasible) {
  // An interval's [min, max] is hard: exact in continuous time, rounded inward on the
  // grid. A fixed 0.1 s at 24 fps (2.4 frames) has no whole frame in [2.4, 2.4].
  Timeline tl(24);
  const auto a = tl.fixed(kFlicksPerSecond, "a"), b = tl.fixed(kFlicksPerSecond / 10, "tenth");
  tl.t().root = tl.seq({a, b});
  ir::Diagnostics d;
  EXPECT_FALSE(tl.solve(d));
  ASSERT_EQ(d.items().size(), 1u);
  const ir::Diagnostic& diag = d.items()[0];
  EXPECT_EQ(diag.code->code, "GRID_INFEASIBLE");
  EXPECT_EQ(diag.line, 101u);  // the interval's own line: no constraint is in the cycle
  EXPECT_NE(diag.message.find("interval 'tenth' (scene.py:101) lasts at least 0.1 s [not a whole number of frames]"),
            std::string::npos)
      << diag.message;
}

/// The window the SDK's beat(d) emits: preferred d exactly, min and max the whole
/// frames below and above it (both d when d is whole frames).
std::uint32_t sdk_beat(Timeline& tl, std::int64_t flicks) {
  const std::int64_t below = flicks / tl.frame * tl.frame;
  const std::int64_t above = below == flicks ? flicks : below + tl.frame;
  return tl.interval(below, flicks, above);
}

TEST(TimingSolve, AChainOfFractionalBeatsDriftsUnlessAnchored) {
  // Five beat(0.1) at 24 fps: 2.4 frames each, 12 in all.
  Timeline tl(24);
  std::vector<std::uint32_t> beats;
  for (int k = 0; k < 5; ++k) beats.push_back(sdk_beat(tl, kFlicksPerSecond / 10));
  const auto root = tl.seq(beats);
  tl.t().root = root;
  ir::Diagnostics d;
  auto s = tl.solve(d);
  ASSERT_TRUE(s);
  // Unanchored, each beat takes its nearest length on its own: 2 frames, 10 in all,
  // two frames short of the nominal 12 (up to half a frame of drift per beat).
  EXPECT_EQ(spans(*s), (Spans{{0, 2}, {2, 4}, {4, 6}, {6, 8}, {8, 10}, {0, 10}}));
  // A pinned total absorbs it: two beats take 3 frames, the latest ones (the earliest
  // optimum).
  tl.constrain(start(root), end(root), kFlicksPerSecond / 2, kFlicksPerSecond / 2);
  s = tl.solve(d);
  ASSERT_TRUE(s) << (d.items().empty() ? "" : d.items()[0].message);
  EXPECT_EQ(spans(*s), (Spans{{0, 2}, {2, 4}, {4, 6}, {6, 9}, {9, 12}, {0, 12}}));
}

TEST(TimingSolve, AFractionalUpstreamEditShiftsLaterBeatsByWholeFrames) {
  // Editing the first beat from 1 s to 1.2 s (24 -> 28.8 frames) moves every later
  // beat by whole frames and changes none of their lengths, so their frame keys hold.
  auto solve = [](std::int64_t first) {
    Timeline tl(24);
    std::vector<std::uint32_t> beats{sdk_beat(tl, first)};
    for (std::int64_t ms : {100, 150, 230, 1000, 70}) beats.push_back(sdk_beat(tl, kFlicksPerSecond / 1000 * ms));
    tl.t().root = tl.seq(beats);
    ir::Diagnostics d;
    return *tl.solve(d);
  };
  const SolvedTiming before = solve(kFlicksPerSecond), after = solve(kFlicksPerSecond * 12 / 10);
  const std::int64_t shift = after.intervals[1].start() - before.intervals[1].start();
  EXPECT_EQ(shift, 5);
  for (std::size_t i = 1; i < 6; ++i) {
    EXPECT_EQ(after.intervals[i].start(), before.intervals[i].start() + shift) << i;
    EXPECT_EQ(after.intervals[i].end() - after.intervals[i].start(),
              before.intervals[i].end() - before.intervals[i].start())
        << i;
  }
}

TEST(TimingSolve, AConflictingCycleIsNamed) {
  Timeline tl;
  const auto a = tl.fixed(kFlicksPerSecond, "intro"), b = tl.fixed(kFlicksPerSecond, "proof");
  tl.t().root = tl.seq({a, b}, "chapter");
  tl.constrain(start(a), end(b), kUnboundedLo, 3 * kFlicksPerSecond / 2, "tight", 42);
  ir::Diagnostics d;
  EXPECT_FALSE(tl.solve(d));
  ASSERT_EQ(d.items().size(), 1u);
  const ir::Diagnostic& diag = d.items()[0];
  EXPECT_EQ(diag.code->code, "TIMING_CONFLICT");
  EXPECT_EQ(diag.file, "scene.py");
  EXPECT_EQ(diag.line, 42u);  // the constraint of the cycle
  for (const char* part : {"constraint 'tight' (scene.py:42)", "is at most 1.5 s",
                           "interval 'intro' (scene.py:100) lasts at least 1 s",
                           "interval 'proof' (scene.py:101) lasts at least 1 s"})
    EXPECT_NE(diag.message.find(part), std::string::npos) << part << "\n" << diag.message;
}

TEST(TimingSolve, AHardHalfFrameOffsetIsGridInfeasible) {
  Timeline tl;
  const auto a = tl.elastic(kFlicksPerSecond, "a"), b = tl.fixed(kFlicksPerSecond, "b");
  tl.t().root = tl.seq({a, b});
  tl.constrain(scene_start(), end(a), tl.frame / 2, tl.frame / 2, "half", 9);
  ir::Diagnostics d;
  EXPECT_FALSE(tl.solve(d));
  ASSERT_EQ(d.items().size(), 1u);
  const ir::Diagnostic& diag = d.items()[0];
  EXPECT_EQ(diag.code->code, "GRID_INFEASIBLE");
  EXPECT_EQ(diag.line, 9u);
  EXPECT_NE(diag.message.find("constraint 'half' (scene.py:9)"), std::string::npos) << diag.message;
  EXPECT_NE(diag.message.find("[not a whole number of frames]"), std::string::npos) << diag.message;

  // The same offset as a whole frame solves.
  tl.t().constraints[0]->lo = tl.t().constraints[0]->hi = tl.frame;
  ir::Diagnostics ok;
  const auto s = tl.solve(ok);
  ASSERT_TRUE(s);
  EXPECT_EQ(spans(*s), (Spans{{0, 1}, {1, 61}, {0, 61}}));
}

TEST(TimingSolve, AnOddSumSplitsInWholeFramesEarliestFirst) {
  // Two equally preferred elastic beats of 2.5 frames that must sum to 5: the
  // continuous optimum splits at a half; the solve gives whole frames, and of the two
  // optima (2, 3) and (3, 2) the earliest placement, the shorter beat first.
  Timeline tl(10);
  const auto a = tl.elastic(tl.frame * 5 / 2, "a"), b = tl.elastic(tl.frame * 5 / 2, "b");
  const auto root = tl.seq({a, b});
  tl.t().root = root;
  tl.constrain(start(root), end(root), 5 * tl.frame, 5 * tl.frame);
  ir::Diagnostics d;
  const auto s1 = tl.solve(d), s2 = tl.solve(d);
  ASSERT_TRUE(s1 && s2);
  EXPECT_EQ(spans(*s1), (Spans{{0, 2}, {2, 5}, {0, 5}}));
  EXPECT_EQ(spans(*s1), spans(*s2));  // two runs equal

  // Node ids, and which interval is listed first, do not move it.
  tl.pkg->composition->nodes.clear();
  for (std::uint64_t id : {0x9000ull, 0x1000ull}) {
    auto n = std::make_unique<S::NodeT>();
    n->id = id;
    tl.pkg->composition->nodes.push_back(std::move(n));
  }
  tl.t().intervals[a]->node = 0;
  tl.t().intervals[b]->node = 1;
  ir::Diagnostics d2;
  EXPECT_EQ(spans(*tl.solve(d2)), spans(*s1));
}

TEST(TimingSolve, PreferredDurationsWeighed) {
  // A span of 10 frames shared by elastic beats a and b preferring 4 and 8 frames:
  // minimise wa (x-4)^2 + wb (2-x)^2 over a's whole-frame length x. With weights 1
  // and 3, x = 2 and x = 3 both cost 4: a tie, and the earliest placement ends a at 2.
  Timeline tl(10);
  const auto a = tl.elastic(4 * tl.frame, "a", 1.0), b = tl.elastic(8 * tl.frame, "b", 3.0);
  const auto root = tl.seq({a, b});
  tl.t().root = root;
  tl.constrain(start(root), end(root), 10 * tl.frame, 10 * tl.frame);
  ir::Diagnostics d;
  auto s = tl.solve(d);
  ASSERT_TRUE(s);
  EXPECT_EQ(spans(*s)[a], (std::pair<std::int64_t, std::int64_t>{0, 2}));
  // Weight 4 on b breaks the tie: x=2: 4, x=3: 1+4 = 5.
  tl.t().intervals[b]->weight = 4.0;
  s = tl.solve(d);
  EXPECT_EQ(spans(*s)[a], (std::pair<std::int64_t, std::int64_t>{0, 2}));
  tl.t().intervals[b]->weight = 2.0;  // x=2: 4+2=6, x=3: 1+2=3
  s = tl.solve(d);
  EXPECT_EQ(spans(*s)[a], (std::pair<std::int64_t, std::int64_t>{0, 3}));
}

TEST(TimingSolve, AParallelGroupEndsWithItsLastChildUnlessHeld) {
  Timeline tl(10);
  const auto a = tl.fixed(3 * tl.frame), b = tl.fixed(5 * tl.frame);
  const auto p = tl.par({a, b});
  const auto c = tl.fixed(2 * tl.frame);
  tl.t().root = tl.seq({p, c});
  ir::Diagnostics d;
  auto s = tl.solve(d);
  ASSERT_TRUE(s);
  EXPECT_EQ(spans(*s), (Spans{{0, 3}, {0, 5}, {0, 5}, {5, 7}, {0, 7}}));
  // A cue at 1 s that c must start on holds the group open to frame 10.
  const auto q = tl.cue("go", kFlicksPerSecond);
  tl.constrain(cue_at(q), start(c), 0, 0);
  s = tl.solve(d);
  ASSERT_TRUE(s);
  EXPECT_EQ(spans(*s), (Spans{{0, 3}, {0, 5}, {0, 10}, {10, 12}, {0, 12}}));
}

// ---------------------------------------------------------------- holds: stretch first, then hold

using Span = std::pair<std::int64_t, std::int64_t>;

/// `group` followed by a fixed two-frame beat, whose start is pinned to `pin` frames
/// unless `pin` is negative; the solved spans.
Spans solve_then(Timeline& tl, std::uint32_t group, std::int64_t pin) {
  const auto c = tl.fixed(2 * tl.frame);
  tl.t().root = tl.seq({group, c});
  if (pin >= 0) tl.constrain(cue_at(tl.cue("pin", pin * tl.frame)), start(c), 0, 0);
  ir::Diagnostics d;
  const auto s = tl.solve(d);
  if (!s) ADD_FAILURE() << (d.items().empty() ? "no solve" : d.items()[0].message);
  return s ? spans(*s) : Spans(tl.t().intervals.size(), Span{-1, -1});  // never indexed out of range
}

TEST(TimingHold, APinnedSuccessorStretchesTheNamedChildAndNotItsShorterSibling) {
  for (double weight : {1.0 / 65536, 1.0, 256.0}) {  // stretch first, whatever the weight
    Timeline tl(10);
    const auto a = tl.elastic(3 * tl.frame, "a"), b = tl.elastic(5 * tl.frame, "b", weight);
    const auto p = tl.par({a, b});
    const Spans s = solve_then(tl, p, 10);
    EXPECT_EQ(s[a], (Span{0, 3})) << weight;
    EXPECT_EQ(s[b], (Span{0, 10})) << weight;
    EXPECT_EQ(s[p], (Span{0, 10})) << weight;
  }
  // A sequence stretches whichever of its children can, before it holds.
  Timeline tl(10);
  const auto a = tl.elastic(3 * tl.frame, "a", 1.0 / 65536), b = tl.fixed(2 * tl.frame, "b");
  const auto q = tl.seq({a, b});
  const Spans s = solve_then(tl, q, 10);
  EXPECT_EQ(s[a], (Span{0, 8}));
  EXPECT_EQ(s[b], (Span{8, 10}));
  EXPECT_EQ(s[q], (Span{0, 10}));
}

TEST(TimingHold, WithoutAPinElasticSiblingsKeepTheirPreferredLengths) {
  Timeline tl(10);
  const auto a = tl.elastic(3 * tl.frame), b = tl.elastic(5 * tl.frame);
  const auto p = tl.par({a, b});
  const Spans s = solve_then(tl, p, -1);
  EXPECT_EQ(s, (Spans{{0, 3}, {0, 5}, {0, 5}, {5, 7}, {0, 7}}));
}

TEST(TimingHold, AGroupOfOneChildBehavesAsTheChildAlone) {
  for (std::int64_t pin : {-1, 6}) {
    Timeline alone(10);
    const auto x = alone.elastic(3 * alone.frame);
    const Spans want = solve_then(alone, x, pin);
    for (bool parallel : {false, true}) {
      Timeline tl(10);
      const auto y = tl.elastic(3 * tl.frame);
      const auto g = parallel ? tl.par({y}) : tl.seq({y});
      const Spans s = solve_then(tl, g, pin);
      EXPECT_EQ(s[y], want[x]) << pin << parallel;
      EXPECT_EQ(s[g], want[x]) << pin << parallel;
      EXPECT_EQ(s.back(), want.back()) << pin << parallel;
    }
  }
}

TEST(TimingHold, AGroupHoldsWhenNoChildCanStretch) {
  {  // a fixed child, then a pin
    Timeline tl(10);
    const auto a = tl.fixed(3 * tl.frame);
    const auto q = tl.seq({a});
    const Spans s = solve_then(tl, q, 6);
    EXPECT_EQ(s[a], (Span{0, 3}));
    EXPECT_EQ(s[q], (Span{0, 6}));
  }
  {  // a fixed named child: its elastic shorter sibling is not pulled; the group holds
    Timeline tl(10);
    const auto a = tl.elastic(3 * tl.frame), b = tl.fixed(5 * tl.frame);
    const auto p = tl.par({a, b});
    const Spans s = solve_then(tl, p, 8);
    EXPECT_EQ(s[a], (Span{0, 3}));
    EXPECT_EQ(s[b], (Span{0, 5}));
    EXPECT_EQ(s[p], (Span{0, 8}));
  }
}

TEST(TimingHold, ASiblingHeldLaterThanTheNamedChildPullsIt) {
  // a must end at frame 7 or later; the group ends with a, and its named child b
  // (the longer preferred), being elastic, stretches to the group's end.
  for (bool b_elastic : {true, false}) {
    Timeline tl(10);
    const auto a = tl.elastic(3 * tl.frame), b = b_elastic ? tl.elastic(5 * tl.frame) : tl.fixed(5 * tl.frame);
    const auto p = tl.par({a, b});
    tl.constrain(scene_start(), end(a), 7 * tl.frame, kUnboundedHi);
    const Spans s = solve_then(tl, p, -1);
    EXPECT_EQ(s[a], (Span{0, 7}));
    EXPECT_EQ(s[b], (b_elastic ? Span{0, 7} : Span{0, 5}));
    EXPECT_EQ(s[p], (Span{0, 7}));
  }
}

TEST(TimingHold, NestedGroupsHoldAtTheOuterLevel) {
  for (bool parallel : {false, true}) {
    Timeline tl(10);
    const auto a = tl.fixed(3 * tl.frame);
    const auto inner = parallel ? tl.par({a}) : tl.seq({a});
    const auto outer = parallel ? tl.par({inner}) : tl.seq({inner});
    const Spans s = solve_then(tl, outer, 6);
    EXPECT_EQ(s[inner], (Span{0, 3})) << parallel;
    EXPECT_EQ(s[outer], (Span{0, 6})) << parallel;
  }
}

TEST(TimingHold, AnEmptyGroupHoldsFromItsStartWhetherItsChildrenAreAbsentOrEmpty) {
  for (bool parallel : {false, true})
    for (bool elastic : {false, true}) {  // an elastic neighbour stretches instead
      Timeline tl(10);
      const auto a = elastic ? tl.elastic(2 * tl.frame) : tl.fixed(2 * tl.frame);
      const auto g = parallel ? tl.par({}) : tl.seq({});
      const auto c = tl.fixed(2 * tl.frame);
      tl.t().root = tl.seq({a, g, c});
      tl.constrain(cue_at(tl.cue("pin", 5 * tl.frame)), start(c), 0, 0);
      ir::Diagnostics d1, d2;
      const auto absent = tl.solve(d1), present = tl.solve_with_empty_vectors(d2);
      ASSERT_TRUE(absent && present) << parallel << elastic;
      EXPECT_EQ(spans(*absent), spans(*present)) << parallel << elastic;
      EXPECT_EQ(spans(*absent)[g], (elastic ? Span{5, 5} : Span{2, 5})) << parallel << elastic;
      EXPECT_EQ(spans(*absent)[a], (elastic ? Span{0, 5} : Span{0, 2})) << parallel << elastic;
    }
}

TEST(TimingHold, AParallelTieNamesTheFirstChild) {
  Timeline tl(10);
  const auto a = tl.elastic(4 * tl.frame), b = tl.elastic(4 * tl.frame);
  const auto p = tl.par({a, b});
  const Spans s = solve_then(tl, p, 6);
  EXPECT_EQ(s[a], (Span{0, 6}));
  EXPECT_EQ(s[b], (Span{0, 4}));
}

// The SDK's lowering of `.at(...)` (C3 AD5): a pinned item is preceded by an implicit
// hold, a group without children when its pin cannot move and a free leaf of weight 0
// when it can; in a Parallel the hold and the item are a Sequential of their own.
struct Lowered {
  Timeline tl{30};
  std::int64_t sec(double s) const { return std::int64_t(s * double(kFlicksPerSecond)); }
  /// An elastic animation of at least `s` seconds (SpringTo(run_time=(s, None))).
  std::uint32_t spring(double s, std::string label) {
    return tl.interval(sec(s), sec(s), kUnboundedHi, 1.0, S::IntervalGroup::Leaf, {}, std::move(label));
  }
  std::uint32_t wait(double s, std::string label) { return tl.fixed(sec(s), std::move(label)); }
  /// The hold before an item pinned at a fixed time, and the pin.
  std::uint32_t fixed_hold(std::uint32_t item, double at) {
    tl.constrain(cue_at(tl.cue("t", sec(at))), start(item), 0, 0);
    return tl.seq({}, "hold");
  }
  /// The hold before an item pinned to a point that can move, and the pin.
  std::uint32_t free_hold(std::uint32_t item, S::TimeAnchor at) {
    tl.constrain(at, start(item), 0, 0);
    return tl.interval(0, 0, kUnboundedHi, 0.0, S::IntervalGroup::Leaf, {}, "hold");
  }
};

TEST(TimingHold, AFollowerThatOutlastsItsBranchLeavesTheSourceStretchedToItsPin) {
  // Parallel(Sequential(sp, Wait(1).at(5.0)), Wait(1.5).at(sp.end)) at 30 fps: the
  // spring stretches to the pin at 5 s; the follower then plays past the first
  // branch's end, which is no hold of that branch.
  Lowered l;
  const auto sp = l.spring(1, "S"), w = l.wait(1, "W");
  const auto a = l.tl.seq({sp, l.fixed_hold(w, 5.0), w}, "Sequential");
  const auto f = l.wait(1.5, "F");
  const auto b = l.tl.seq({l.free_hold(f, end(sp)), f}, "hold");
  const auto p = l.tl.par({a, b}, "Parallel");
  l.tl.t().root = p;
  ir::Diagnostics d;
  const auto s = l.tl.solve(d);
  ASSERT_TRUE(s) << (d.items().empty() ? "" : d.items()[0].message);
  EXPECT_EQ(spans(*s)[sp], (Span{0, 150}));
  EXPECT_EQ(spans(*s)[f], (Span{150, 195}));
  EXPECT_EQ(spans(*s)[p], (Span{0, 195}));
}

TEST(TimingHold, AFollowerPinnedToTheNamedChildsEndIsSequencedAfterIt) {
  // The fill rule (C3 AD5 names both): Parallel(Sequential(sp), F(3).at(sp.end),
  // W(1).at(5)) at 30 fps. The follower's branch is the named child (the latest
  // preferred end); the spring stretches until that branch reaches the pin's end.
  // Without the follower the first branch is named, and it stretches to the group's end.
  for (bool follower : {true, false}) {
    Lowered l;
    const auto sp = l.spring(1, "S");
    std::vector<std::uint32_t> children{l.tl.seq({sp}, "Sequential")};
    if (follower) {
      const auto f = l.wait(3, "F");
      children.push_back(l.tl.seq({l.free_hold(f, end(sp)), f}, "hold"));
    }
    const auto w = l.wait(1, "W");
    children.push_back(l.tl.seq({l.fixed_hold(w, 5.0), w}, "hold"));
    l.tl.t().root = l.tl.par(children, "Parallel");
    ir::Diagnostics d;
    const auto s = l.tl.solve(d);
    ASSERT_TRUE(s) << (d.items().empty() ? "" : d.items()[0].message);
    EXPECT_EQ(spans(*s)[sp], (Span{0, follower ? 90 : 180})) << follower;
    EXPECT_EQ(spans(*s)[w], (Span{150, 180})) << follower;
  }
}

TEST(TimingHold, APinInALaterParallelDoesNotDelayItsUnpinnedSibling) {
  // Sequential(G, Parallel(c(0.5), W(1).at(5))) at 30 fps, G a group of fixed content
  // ending at 2 s: c starts when G's content ends; the wait before the pin is the
  // pin's, not G's hold.
  for (bool parallel : {false, true}) {
    Lowered l;
    const auto a = l.wait(2, "a"), b = l.wait(1, "b");
    const auto g = parallel ? l.tl.par({a, b}, "G") : l.tl.seq({a}, "G");
    const auto c = l.wait(0.5, "c"), w = l.wait(1, "W");
    const auto q = l.tl.par({c, l.tl.seq({l.fixed_hold(w, 5.0), w}, "hold")}, "Parallel");
    l.tl.t().root = l.tl.seq({g, q}, "Sequential");
    ir::Diagnostics d;
    const auto s = l.tl.solve(d);
    ASSERT_TRUE(s) << (d.items().empty() ? "" : d.items()[0].message);
    EXPECT_EQ(spans(*s)[g], (Span{0, 60})) << parallel;
    EXPECT_EQ(spans(*s)[c], (Span{60, 75})) << parallel;
    EXPECT_EQ(spans(*s)[w], (Span{150, 180})) << parallel;
  }
}

TEST(TimingHold, AWaitAfterAParallelIsFilledFromItsNamedChild) {
  // Sequential(Parallel(sp, F.at(sp.end)), wait, X(1).at(5)) at 30 fps, the wait a
  // group without children. The content before the wait is the Parallel's named
  // child, followed down its named children. With F of 1.5 s its branch is named and
  // ends last: the spring stretches until F ends at the pin. With F of 0.5 s the
  // spring is named although F ends later: the wait is measured from the spring's
  // end, F's play counts as the Parallel's hold, and the spring stretches as far as F
  // still ends by the pin.
  for (double follower : {1.5, 0.5}) {
    Lowered l;
    const auto sp = l.spring(1, "S"), f = l.wait(follower, "F");
    const auto p = l.tl.par({sp, l.tl.seq({l.free_hold(f, end(sp)), f}, "hold")}, "Parallel");
    const auto x = l.wait(1, "X");
    l.tl.t().root = l.tl.seq({p, l.fixed_hold(x, 5.0), x}, "Sequential");
    ir::Diagnostics d;
    const auto s = l.tl.solve(d);
    ASSERT_TRUE(s) << (d.items().empty() ? "" : d.items()[0].message);
    const std::int64_t e = follower > 1 ? 105 : 135;
    EXPECT_EQ(spans(*s)[sp], (Span{0, e})) << follower;
    EXPECT_EQ(spans(*s)[f], (Span{e, 150})) << follower;
    EXPECT_EQ(spans(*s)[p], (Span{0, 150})) << follower;
    EXPECT_EQ(spans(*s)[x], (Span{150, 180})) << follower;
  }
}

TEST(TimingHold, ARigidNamedChildIsNotStartedLateToMeetItsGroupsEnd) {
  // Sequential(Parallel(a(1), b(2)), Parallel(c, W(1).at(5))) at 30 fps. With c of
  // 2 s, c is the second Parallel's named child and W plays past it: c still starts
  // when a and b end, and the Parallel holds; the first Parallel does not hold to
  // start c late. A wait's own length is no hold (counting it paid the solve to start
  // late: c at 120).
  for (double c_len : {2.0, 0.5}) {
    Lowered l;
    const auto a = l.wait(1, "a"), b = l.wait(2, "b");
    const auto g = l.tl.par({a, b}, "G");
    const auto c = l.wait(c_len, "c"), w = l.wait(1, "W");
    const auto q = l.tl.par({c, l.tl.seq({l.fixed_hold(w, 5.0), w}, "hold")}, "Parallel");
    l.tl.t().root = l.tl.seq({g, q}, "Sequential");
    ir::Diagnostics d;
    const auto s = l.tl.solve(d);
    ASSERT_TRUE(s) << (d.items().empty() ? "" : d.items()[0].message);
    EXPECT_EQ(spans(*s)[g], (Span{0, 60})) << c_len;
    EXPECT_EQ(spans(*s)[c], (Span{60, 60 + std::int64_t(c_len * 30)})) << c_len;
    EXPECT_EQ(spans(*s)[q], (Span{60, 180})) << c_len;
  }
}

TEST(TimingSolve, ACueMapsToTheNearestFrame) {
  Timeline tl(10);
  const auto a = tl.elastic(tl.frame), b = tl.fixed(tl.frame);
  tl.t().root = tl.seq({a, b});
  const auto q = tl.cue("word", 34 * tl.frame / 10);  // 3.4 frames -> 3
  tl.constrain(cue_at(q), start(b), 0, 0);
  ir::Diagnostics d;
  auto s = tl.solve(d);
  ASSERT_TRUE(s);
  EXPECT_EQ(spans(*s)[b], (std::pair<std::int64_t, std::int64_t>{3, 4}));
}

TEST(TimingSolve, MalformedTablesAreRefused) {
  {
    Timeline tl;
    const auto a = tl.fixed(kFlicksPerSecond);
    tl.seq({a});
    tl.t().root = tl.seq({a});  // a in two groups
    ir::Diagnostics d;
    EXPECT_FALSE(tl.solve(d));
    EXPECT_TRUE(d.contains("PACKAGE_INVALID"));
  }
  {
    Timeline tl;
    tl.t().root = tl.interval(0, 1, std::int64_t(1) << 50);
    ir::Diagnostics d;
    EXPECT_FALSE(tl.solve(d));
    EXPECT_TRUE(d.contains("PACKAGE_INVALID"));
  }
  {
    Timeline tl;
    tl.t().root = tl.interval(0, 1, 2, -1.0);
    ir::Diagnostics d;
    EXPECT_FALSE(tl.solve(d));
    EXPECT_TRUE(d.contains("PACKAGE_INVALID"));
  }
}

TEST(TimingSolve, WeightsAreExactOrRefused) {
  // A weight is 0 or a whole number of 1/65536 up to 256: the solve uses it exactly.
  for (double w : {1e-6, 0.1, 256.5, -1.0}) {
    Timeline tl;
    tl.t().root = tl.interval(0, kFlicksPerSecond, kUnboundedHi, w);
    ir::Diagnostics d;
    EXPECT_FALSE(tl.solve(d)) << w;
    ASSERT_EQ(d.items().size(), 1u);
    EXPECT_EQ(d.items()[0].code->code, "PACKAGE_INVALID");
    EXPECT_EQ(d.items()[0].line, 100u);  // the interval's line
  }
  // The smallest weight still pulls a lone elastic beat to its preference.
  Timeline tl;
  tl.t().root = tl.interval(0, kFlicksPerSecond, kUnboundedHi, 1.0 / 65536);
  ir::Diagnostics d;
  const auto s = tl.solve(d);
  ASSERT_TRUE(s);
  EXPECT_EQ(s->duration, 60);
}

TEST(TimingSolve, AFrameRateWithoutWholeFlicksPerFrameIsRefused) {
  // At 11 fps a frame is 64,145,454.5 Flicks: frame starts would alternate between
  // two spacings, and a whole-frame shift could change what a bake sees.
  Timeline tl(60);
  tl.pkg->frame_rate = std::make_unique<S::Rational>(11, 1);
  tl.t().root = tl.fixed(kFlicksPerSecond);
  ir::Diagnostics d;
  EXPECT_FALSE(tl.solve(d));
  ASSERT_EQ(d.items().size(), 1u);
  EXPECT_NE(d.items()[0].message.find("not a whole number of Flicks"), std::string::npos) << d.items()[0].message;
}

TEST(TimingSolve, AConstraintWithAnOmittedAnchorIsRefused) {
  Timeline tl;
  tl.t().root = tl.fixed(kFlicksPerSecond);
  tl.constrain(scene_start(), end(0), 0, kFlicksPerSecond, "half", 31);
  tl.t().constraints[0]->b.reset();
  ir::Diagnostics d;
  EXPECT_FALSE(tl.solve(d));
  ASSERT_EQ(d.items().size(), 1u);
  EXPECT_EQ(d.items()[0].code->code, "PACKAGE_INVALID");
  EXPECT_EQ(d.items()[0].line, 31u);
}

TEST(TimingSolve, CuesAreCheckedWithoutIntervals) {
  // No interval to place, but a constraint between two cues still has to hold.
  Timeline tl;
  const auto a = tl.cue("a", kFlicksPerSecond), b = tl.cue("b", 2 * kFlicksPerSecond);
  tl.constrain(cue_at(a), cue_at(b), 0, kFlicksPerSecond / 2, "close", 12);
  ir::Diagnostics d;
  EXPECT_FALSE(tl.solve(d));
  ASSERT_EQ(d.items().size(), 1u);
  EXPECT_EQ(d.items()[0].code->code, "TIMING_CONFLICT");
  EXPECT_EQ(d.items()[0].line, 12u);
  tl.t().constraints[0]->hi = 2 * kFlicksPerSecond;
  ir::Diagnostics ok;
  const auto s = tl.solve(ok);
  ASSERT_TRUE(s);
  EXPECT_EQ(s->duration, 0);
  // Cues and no timing table at all: nothing to solve.
  tl.pkg->composition->timing.reset();
  ir::Diagnostics none;
  const auto empty = tl.solve(none);
  ASSERT_TRUE(empty);
  EXPECT_TRUE(empty->intervals.empty() && none.items().empty());
}

TEST(TimingSolve, AnUnboundedConstraintOnAFarCueIsInert) {
  Timeline tl;
  const auto a = tl.fixed(kFlicksPerSecond);
  tl.t().root = a;
  const auto q = tl.cue("far", kUnboundedLo + 1);
  tl.constrain(end(a), cue_at(q), kUnboundedLo, kUnboundedHi);
  ir::Diagnostics d;
  ASSERT_TRUE(tl.solve(d));
}

// ---------------------------------------------------------------- optimality

/// Every point of [0, h]^n with x[0] = 0, by brute force: the optimal value and the
/// componentwise least optimum.
struct Brute {
  timing::Cost best;
  std::vector<std::int64_t> least;
  bool any = false;
};
Brute brute(const timing::Problem& p, std::int64_t h) {
  Brute out;
  std::vector<std::int64_t> x(p.variables, 0);
  std::function<void(std::uint32_t)> rec = [&](std::uint32_t v) {
    if (v == p.variables) {
      if (!timing::feasible(p, x)) return;
      const timing::Cost f = timing::objective(p, x);
      if (!out.any || f < out.best) {
        out.any = true;
        out.best = f;
        out.least = x;
      } else if (f == out.best) {
        for (std::size_t i = 0; i < x.size(); ++i) out.least[i] = std::min(out.least[i], x[i]);
      }
      return;
    }
    for (std::int64_t value = 0; value <= h; ++value) {
      x[v] = value;
      rec(v + 1);
    }
  };
  rec(1);
  return out;
}

TEST(TimingOptimize, MatchesExhaustiveSearch) {
  std::mt19937_64 rng(20261207);
  int solved = 0;
  for (int trial = 0; trial < 4000; ++trial) {
    timing::Problem p;
    const std::int64_t h = 3 + std::int64_t(rng() % 5);
    p.variables = 2 + std::uint32_t(rng() % 4);
    p.scale = 1 + std::int64_t(rng() % 4);
    for (std::uint32_t v = 1; v < p.variables; ++v) {
      p.bounds.push_back({v, 0, 0});  // x[v] >= 0
      p.bounds.push_back({0, v, h});  // x[v] <= h
    }
    const int extra = int(rng() % 5);
    for (int k = 0; k < extra; ++k) {
      const std::uint32_t a = std::uint32_t(rng() % p.variables), b = std::uint32_t(rng() % p.variables);
      p.bounds.push_back({a, b, std::int64_t(rng() % (2 * h + 1)) - h});
      if (rng() % 2) p.bounds.push_back({b, a, -p.bounds.back().c});  // a fixed distance
    }
    const int terms = 1 + int(rng() % 4);
    for (int k = 0; k < terms; ++k) {
      timing::Term t;
      t.start = std::uint32_t(rng() % p.variables);
      t.end = std::uint32_t(rng() % p.variables);
      t.weight = std::int64_t(rng() % 4) * 65536 + (rng() % 3 == 0 ? std::int64_t(rng() % 65536) : 0);
      t.target = Int128(std::int64_t(rng() % (2 * h * p.scale + 1)) - h * p.scale);
      p.terms.push_back(t);
    }
    const int holds = int(rng() % 3);  // within [0, h]^n, so bounded below
    for (int k = 0; k < holds; ++k)
      p.holds.push_back({std::uint32_t(rng() % p.variables), std::uint32_t(rng() % p.variables)});
    const int waits = int(rng() % 3);
    for (int k = 0; k < waits; ++k)
      p.waits.push_back({std::uint32_t(rng() % p.variables), std::uint32_t(rng() % p.variables)});
    const Brute b = brute(p, h);
    const auto start = timing::earliest(p);
    ASSERT_EQ(b.any, start.has_value()) << "trial " << trial;
    if (!start) continue;
    ++solved;
    const auto x = timing::optimize(p, *start);
    ASSERT_TRUE(timing::feasible(p, x)) << "trial " << trial;
    ASSERT_TRUE(timing::objective(p, x) == b.best) << "trial " << trial;
    ASSERT_EQ(x, b.least) << "trial " << trial;
  }
  EXPECT_GT(solved, 1500);
}

// ---------------------------------------------------------------- packages: brute force and input order

/// A random timing tree of 2-4 leaves under one root, with constraints, at 10 fps,
/// bounded to `h` frames by a constraint on the root (which half the time also
/// holds the root open).
void random_timeline(Timeline& tl, std::mt19937_64& rng, std::int64_t h) {
  const std::int64_t f = tl.frame;
  auto flicks = [&](std::int64_t lo_halves, std::int64_t hi_halves) {  // a multiple of half a frame, sometimes off grid
    const std::int64_t halves = lo_halves + std::int64_t(rng() % std::uint64_t(hi_halves - lo_halves + 1));
    return halves * f / 2 + (rng() % 7 == 0 ? f / 5 : 0);
  };
  std::vector<std::uint32_t> pool;
  const int leaves = 2 + int(rng() % 3);
  for (int k = 0; k < leaves; ++k) {
    const std::int64_t pref = flicks(0, 6);
    const std::int64_t lo = rng() % 3 == 0 ? pref : std::max<std::int64_t>(0, pref - flicks(0, 4));
    const std::int64_t hi = rng() % 3 == 0 ? pref : (rng() % 2 ? kUnboundedHi : pref + flicks(0, 4));
    pool.push_back(tl.interval(lo, pref, hi, double(rng() % 3) + (rng() % 2 ? 0.5 : 0.0)));
  }
  while (pool.size() > 1) {  // group two or three of the pool
    const std::size_t take = std::min<std::size_t>(pool.size(), 2 + rng() % 2);
    std::vector<std::uint32_t> children;
    for (std::size_t k = 0; k < take; ++k) {
      const std::size_t at = rng() % pool.size();
      children.push_back(pool[at]);
      pool.erase(pool.begin() + std::ptrdiff_t(at));
    }
    pool.push_back(rng() % 2 ? tl.seq(children) : tl.par(children));
  }
  tl.t().root = pool[0];
  // Bounded to h frames, and half the time held open to a random length.
  tl.constrain(scene_start(), end(pool[0]), rng() % 2 ? kUnboundedLo : flicks(0, 2 * h), h * f);
  const std::uint32_t n = std::uint32_t(tl.t().intervals.size());
  if (rng() % 2) tl.cue("c", flicks(0, 2 * h));
  const int constraints = int(rng() % 3);
  for (int k = 0; k < constraints; ++k) {
    auto anchor = [&]() {
      const int kind = int(rng() % 6);
      if (kind == 0) return scene_start();
      if (kind == 1 && !tl.pkg->composition->cues.empty()) return cue_at(0);
      const std::uint32_t i = std::uint32_t(rng() % n);
      return kind % 2 ? start(i) : end(i);
    };
    const S::TimeAnchor a = anchor(), b = anchor();
    const std::uint32_t line = 300 + std::uint32_t(k);
    const std::int64_t lo = rng() % 3 == 0 ? kUnboundedLo : flicks(-4, 6);
    const std::int64_t hi = rng() % 3 == 0 ? kUnboundedHi : std::max(lo == kUnboundedLo ? 0 : lo, flicks(-2, 8));
    tl.constrain(a, b, lo, hi, {}, line);
  }
}

/// Brute force over every anchor in [0, h] frames, from the semantics of timing.h
/// written out again here: the least optimum's intervals, or nothing. `two_ranks`,
/// when given, receives the least optimum of the objective before K1.i (no waits; an
/// empty group's length a hold), so a test can count the instances K1.i decides.
std::optional<Spans> brute_package(const Timeline& tl, std::int64_t h, Spans* two_ranks = nullptr) {
  const S::TimingT& t = *tl.pkg->composition->timing;
  const FrameGrid grid(tl.pkg->frame_rate->num(), tl.pkg->frame_rate->den());
  const std::uint32_t n = std::uint32_t(t.intervals.size());
  // Requirements as x[b] - x[a] in [lo, hi] over anchors 0 (scene start), 1+2i, 2+2i, cue 1+2n.
  struct Req {
    std::uint32_t a, b;
    std::int64_t lo, hi;
  };
  std::vector<Req> reqs;
  constexpr std::int64_t kBig = std::int64_t(1) << 40;
  auto st = [](std::uint32_t i) { return 1 + 2 * i; };
  auto en = [](std::uint32_t i) { return 2 + 2 * i; };
  reqs.push_back({0, st(t.root), 0, 0});
  for (std::uint32_t i = 0; i < n; ++i) {
    const S::IntervalT& iv = *t.intervals[i];
    reqs.push_back({st(i), en(i), iv.min > 0 ? grid.frames_ceil(iv.min) : 0,
                    iv.max == kUnboundedHi ? kBig : grid.frames_floor(iv.max)});
    reqs.push_back({0, st(i), 0, kBig});
    if (iv.group == S::IntervalGroup::Sequential) {
      std::uint32_t at = st(i);
      for (std::uint32_t c : iv.children) {
        reqs.push_back({at, st(c), 0, 0});
        at = en(c);
      }
      reqs.push_back({at, en(i), 0, kBig});
    } else if (iv.group == S::IntervalGroup::Parallel) {
      for (std::uint32_t c : iv.children) {
        reqs.push_back({st(i), st(c), 0, 0});
        reqs.push_back({en(c), en(i), 0, kBig});
      }
    }
  }
  const std::uint32_t cue_anchor = 1 + 2 * n;
  std::int64_t cue_frame = 0;
  if (!tl.pkg->composition->cues.empty()) cue_frame = grid.nearest_frame(tl.pkg->composition->cues[0]->time);
  auto anchor = [&](const S::TimeAnchor& a) -> std::uint32_t {
    switch (a.kind()) {
      case S::TimeAnchorKind::SceneStart: return 0;
      case S::TimeAnchorKind::IntervalStart: return st(a.index());
      case S::TimeAnchorKind::IntervalEnd: return en(a.index());
      default: return cue_anchor;
    }
  };
  for (const auto& c : t.constraints)
    reqs.push_back({anchor(*c->a), anchor(*c->b), c->lo == kUnboundedLo ? -kBig : grid.frames_ceil(c->lo),
                    c->hi == kUnboundedHi ? kBig : grid.frames_floor(c->hi)});
  const std::int64_t num = tl.pkg->frame_rate->num(), den = tl.pkg->frame_rate->den();
  const std::int64_t g = std::gcd(kFlicksPerSecond * den, num), q = kFlicksPerSecond * den / g, r = num / g;

  // Enumerate the scene start, then each interval's anchors from the last interval
  // (the groups, the root) down, checking a requirement once both its anchors are set.
  std::vector<std::uint32_t> order{0};
  for (std::uint32_t i = n; i-- > 0;) {
    order.push_back(st(i));
    order.push_back(en(i));
  }
  std::vector<std::uint32_t> position(cue_anchor + 1, 0);
  for (std::uint32_t k = 0; k < order.size(); ++k) position[order[k]] = k;
  std::vector<std::vector<const Req*>> check(order.size());
  for (const Req& rq : reqs)
    check[std::max(rq.a == cue_anchor ? 0 : position[rq.a], rq.b == cue_anchor ? 0 : position[rq.b])].push_back(&rq);
  // The child each group holds to: the last of a sequence; the parallel child with
  // the latest preferred end (a group's: summed, or the longest), the first such.
  std::function<std::int64_t(std::uint32_t)> preferred = [&](std::uint32_t i) -> std::int64_t {
    const S::IntervalT& iv = *t.intervals[i];
    std::int64_t sum = 0, longest = 0;
    for (std::uint32_t c : iv.children) {
      sum += preferred(c);
      longest = std::max(longest, preferred(c));
    }
    if (iv.children.empty()) return iv.preferred;
    return iv.group == S::IntervalGroup::Sequential ? sum : longest;
  };
  auto named_child = [&](std::uint32_t i) -> std::int64_t {
    const S::IntervalT& iv = *t.intervals[i];
    if (iv.group == S::IntervalGroup::Leaf || iv.children.empty()) return -1;
    std::uint32_t named = iv.children.back();
    if (iv.group == S::IntervalGroup::Parallel) {
      named = iv.children[0];
      for (std::uint32_t c : iv.children)
        if (preferred(c) > preferred(named)) named = c;
    }
    return named;
  };
  std::vector<std::pair<std::uint32_t, std::uint32_t>> holds, waits, empties;  // (from, to) anchors
  for (std::uint32_t i = 0; i < n; ++i) {
    const S::IntervalT& iv = *t.intervals[i];
    if (iv.group == S::IntervalGroup::Leaf) continue;
    const std::int64_t named = named_child(i);
    if (named >= 0) {
      holds.emplace_back(en(std::uint32_t(named)), en(i));
      continue;
    }
    empties.emplace_back(st(i), en(i));  // a hold before K1.i
    // An empty group is no hold: it waits from the end of what precedes it, the
    // previous sibling of its branch in the nearest sequence, down named children.
    std::uint32_t from = st(i), cur = i;
    for (bool found = false; !found;) {
      std::int64_t up = -1;
      for (std::uint32_t j = 0; j < n && up < 0; ++j)
        for (std::uint32_t c : t.intervals[j]->children)
          if (c == cur) up = j;
      if (up < 0) break;
      const S::IntervalT& p = *t.intervals[std::size_t(up)];
      const auto at = std::find(p.children.begin(), p.children.end(), cur);
      if (p.group == S::IntervalGroup::Sequential && at != p.children.begin()) {
        std::uint32_t g = *(at - 1);
        for (std::int64_t m = named_child(g); m >= 0; m = named_child(g)) g = std::uint32_t(m);
        from = en(g);
        found = true;
      }
      cur = std::uint32_t(up);
    }
    waits.emplace_back(from, en(i));
  }
  std::vector<std::int64_t> x(cue_anchor + 1, 0);
  x[cue_anchor] = cue_frame;
  bool any = false;
  timing::Cost best, best2;
  std::vector<std::int64_t> least, least2;
  std::function<void(std::uint32_t)> rec = [&](std::uint32_t k) {
    if (k == order.size()) {
      timing::Cost f;  // the total wait, then the total hold, then the weighted deviations
      for (auto [from, to] : waits) f.wait += x[to] - x[from];
      for (auto [from, to] : holds) f.hold += x[to] - x[from];
      for (std::uint32_t i = 0; i < n; ++i) {
        const S::IntervalT& iv = *t.intervals[i];
        const Int128 dev = Int128(x[en(i)] - x[st(i)]) * q - Int128(iv.preferred) * r;
        f.stretch += Int128(std::llround(iv.weight * 65536.0)) * dev * dev;
      }
      timing::Cost f2 = f;  // before K1.i: no waits, and an empty group's length a hold
      f2.wait = 0;
      for (auto [from, to] : empties) f2.hold += x[to] - x[from];
      if (!any || f2 < best2) {
        best2 = f2;
        least2 = x;
      } else if (f2 == best2) {
        for (std::size_t i = 0; i < x.size(); ++i) least2[i] = std::min(least2[i], x[i]);
      }
      if (!any || f < best) {
        any = true;
        best = f;
        least = x;
      } else if (f == best) {
        for (std::size_t i = 0; i < x.size(); ++i) least[i] = std::min(least[i], x[i]);
      }
      return;
    }
    const std::uint32_t v = order[k];
    for (std::int64_t value = 0; value <= (v == 0 ? 0 : h); ++value) {
      x[v] = value;
      bool ok = true;
      for (const Req* rq : check[k]) {
        const std::int64_t diff = x[rq->b] - x[rq->a];
        if (diff < rq->lo || diff > rq->hi) {
          ok = false;
          break;
        }
      }
      if (ok) rec(k + 1);
    }
  };
  rec(0);
  if (!any) return std::nullopt;
  Spans out;
  for (std::uint32_t i = 0; i < n; ++i) out.emplace_back(least[st(i)], least[en(i)]);
  if (two_ranks) {
    two_ranks->clear();
    for (std::uint32_t i = 0; i < n; ++i) two_ranks->emplace_back(least2[st(i)], least2[en(i)]);
  }
  return out;
}

TEST(TimingSolve, PackagesMatchExhaustiveSearch) {
  std::mt19937_64 rng(7);
  int solved = 0, refused = 0, holds = 0, pulls = 0;
  for (int trial = 0; trial < 2000; ++trial) {
    Timeline tl(10);
    const std::int64_t h = 6;
    random_timeline(tl, rng, h);
    ir::Diagnostics d;
    const auto s = tl.solve(d);
    const auto b = brute_package(tl, h);
    ASSERT_EQ(s.has_value(), b.has_value()) << "trial " << trial << (d.items().empty() ? "" : ": " + d.items()[0].message);
    if (s) {
      ++solved;
      ASSERT_EQ(spans(*s), *b) << "trial " << trial;
      bool held = false, stretched = false;  // a group ends after its last child; a parallel child is pulled
      for (std::uint32_t i = 0; i < tl.t().intervals.size(); ++i) {
        const S::IntervalT& iv = *tl.t().intervals[i];
        std::int64_t last = s->intervals[i].start();
        for (std::uint32_t c : iv.children) last = std::max(last, s->intervals[c].end());
        held = held || (!iv.children.empty() && s->intervals[i].end() > last);
        if (iv.group == S::IntervalGroup::Parallel)
          for (std::uint32_t c : iv.children)
            stretched = stretched || (s->intervals[c].end() == s->intervals[i].end() &&
                                      (s->intervals[c].end() - s->intervals[c].start()) * tl.frame >
                                          tl.t().intervals[c]->preferred + tl.frame);
      }
      holds += held;
      pulls += stretched;
    } else {
      ++refused;
      ASSERT_EQ(d.items().size(), 1u);
      ASSERT_TRUE(d.contains("TIMING_CONFLICT") || d.contains("GRID_INFEASIBLE")) << d.items()[0].message;
    }
  }
  EXPECT_GT(solved, 800);
  EXPECT_GT(refused, 100);
  EXPECT_GT(holds, 50) << "trials where a group holds";
  EXPECT_GT(pulls, 50) << "trials where a parallel child stretches to its group's end";
}

/// C3 AD5's shapes, at 10 fps within `h` frames, with random lengths, weights and
/// child orders: elastic content, then a wait (a group without children) before a beat
/// pinned to a frame; a fixed follower pinned to that content's end in a sibling
/// branch; and, around it, a group before the wait or after it.
void random_pinned_timeline(Timeline& tl, std::mt19937_64& rng, std::int64_t h) {
  const std::int64_t f = tl.frame;
  auto frames = [&](std::int64_t lo, std::int64_t hi) { return (lo + std::int64_t(rng() % std::uint64_t(hi - lo + 1))) * f; };
  auto leaf = [&]() {
    const std::int64_t pref = frames(0, 3);
    return rng() % 3 == 0 ? tl.fixed(pref) : tl.interval(rng() % 2 ? pref : 0, pref, kUnboundedHi, 0.5 * double(1 + rng() % 4));
  };
  auto group = [&](std::vector<std::uint32_t> children) {
    if (rng() % 2) std::reverse(children.begin(), children.end());
    return rng() % 2 ? tl.seq(std::move(children)) : tl.par(std::move(children));
  };
  auto wait = [&]() { return rng() % 2 ? tl.seq({}) : tl.par({}); };
  auto pinned = [&](std::uint32_t beat) {
    tl.constrain(scene_start(), start(beat), 0, 0, {}, 400);
    tl.t().constraints.back()->lo = tl.t().constraints.back()->hi = frames(2, h - 2);
  };
  const auto content = leaf();
  std::vector<std::uint32_t> chain;
  if (rng() % 3 == 0) chain.push_back(leaf());
  chain.push_back(content);
  const auto beat = tl.fixed(frames(0, 2));
  chain.push_back(wait());
  chain.push_back(beat);
  pinned(beat);
  std::uint32_t top = tl.seq(chain);
  if (rng() % 2) {  // a follower of the content in a sibling branch
    const auto follower = tl.fixed(frames(1, 4));
    tl.constrain(end(content), start(follower), 0, 0, {}, 401);
    const std::uint32_t branch = rng() % 2 ? tl.seq({tl.interval(0, 0, kUnboundedHi, 0.0), follower}) : follower;
    top = rng() % 2 ? tl.par({top, branch}) : tl.par({branch, top});
  }
  switch (rng() % 3) {
    case 0: top = tl.seq({group({leaf(), leaf()}), top}); break;  // a group before it
    case 1: {  // a group, then a parallel with a pinned beat after a wait
      const auto later = tl.fixed(frames(0, 2));
      pinned(later);
      top = tl.seq({top, group({leaf(), tl.seq({wait(), later})})});
      break;
    }
    default: break;
  }
  tl.t().root = top;
  tl.constrain(scene_start(), end(top), kUnboundedLo, h * f);
}

TEST(TimingSolve, PinnedShapesMatchExhaustiveSearch) {
  std::mt19937_64 rng(20261208);
  int solved = 0, waits = 0;
  for (int trial = 0; trial < 1000; ++trial) {
    Timeline tl(10);
    const std::int64_t h = 8;
    random_pinned_timeline(tl, rng, h);
    ir::Diagnostics d;
    const auto s = tl.solve(d);
    Spans two_ranks;
    const auto b = brute_package(tl, h, &two_ranks);
    ASSERT_EQ(s.has_value(), b.has_value()) << "trial " << trial << (d.items().empty() ? "" : ": " + d.items()[0].message);
    if (!s) continue;
    ++solved;
    ASSERT_EQ(spans(*s), *b) << "trial " << trial;
    waits += two_ranks != *b;
  }
  EXPECT_GT(solved, 400);
  EXPECT_GT(waits, 20) << "trials K1.i's ranks decide";
}

TEST(TimingSolve, InvariantUnderInputOrder) {
  std::mt19937_64 rng(11);
  int compared = 0;
  for (int trial = 0; trial < 1000; ++trial) {
    Timeline tl(10);
    if (trial % 2)
      random_pinned_timeline(tl, rng, 8);  // waits, whose measure walks the groups
    else
      random_timeline(tl, rng, 6);
    ir::Diagnostics d1;
    const auto s1 = tl.solve(d1);
    // Permute the intervals (renumbering every reference) and the constraints. A
    // group's children keep their order: a sequence's is its meaning, and a parallel
    // group's breaks a tie for the child it holds to.
    S::TimingT& t = tl.t();
    const std::uint32_t n = std::uint32_t(t.intervals.size());
    std::vector<std::uint32_t> perm(n);  // new index of old interval i
    std::iota(perm.begin(), perm.end(), 0u);
    std::shuffle(perm.begin(), perm.end(), rng);
    std::vector<std::unique_ptr<S::IntervalT>> moved(n);
    for (std::uint32_t i = 0; i < n; ++i) {
      for (std::uint32_t& c : t.intervals[i]->children) c = perm[c];
      moved[perm[i]] = std::move(t.intervals[i]);
    }
    t.intervals = std::move(moved);
    t.root = perm[t.root];
    for (auto& c : t.constraints)
      for (auto* a : {c->a.get(), c->b.get()})
        if (a->kind() == S::TimeAnchorKind::IntervalStart || a->kind() == S::TimeAnchorKind::IntervalEnd)
          *a = S::TimeAnchor(a->kind(), perm[a->index()]);
    std::shuffle(t.constraints.begin(), t.constraints.end(), rng);
    ir::Diagnostics d2;
    const auto s2 = tl.solve(d2);
    ASSERT_EQ(s1.has_value(), s2.has_value()) << "trial " << trial;
    if (!s1) {
      // The same requirements named in the same words, wherever the tables list them.
      ASSERT_EQ(d1.items()[0].code, d2.items()[0].code) << "trial " << trial;
      ASSERT_EQ(d1.items()[0].line, d2.items()[0].line) << "trial " << trial << "\n"
                                                        << d1.items()[0].message << "\n" << d2.items()[0].message;
      ASSERT_EQ(d1.items()[0].file, d2.items()[0].file);
      ASSERT_EQ(d1.items()[0].message, d2.items()[0].message) << "trial " << trial;  // the same text, too
      continue;
    }
    ++compared;
    for (std::uint32_t i = 0; i < n; ++i) {
      ASSERT_EQ(s1->intervals[i].start(), s2->intervals[perm[i]].start()) << "trial " << trial;
      ASSERT_EQ(s1->intervals[i].end(), s2->intervals[perm[i]].end()) << "trial " << trial;
    }
    ASSERT_EQ(s1->duration, s2->duration);
  }
  EXPECT_GT(compared, 400);
}

TEST(TimingSolve, ALongTimelineSolvesQuickly) {
  // A narration-length scene: 2,000 elastic beats in sequence, every 50th pinned to a
  // cue, at 60 fps.
  Timeline tl(60);
  std::vector<std::uint32_t> beats;
  for (int k = 0; k < 2000; ++k) beats.push_back(tl.interval(tl.frame * 10, tl.frame * (20 + k % 7) + tl.frame / 3,
                                                            tl.frame * 60, 1.0 + (k % 3)));
  tl.t().root = tl.seq(beats);
  for (int k = 50; k < 2000; k += 50) {
    const auto q = tl.cue("w", std::int64_t(k) * 23 * tl.frame + tl.frame / 4);
    tl.constrain(cue_at(q), start(beats[std::size_t(k)]), 0, 0);
  }
  ir::Diagnostics d;
  const auto s = tl.solve(d);
  ASSERT_TRUE(s) << (d.items().empty() ? "" : d.items()[0].message);
  for (int k = 50; k < 2000; k += 50)
    EXPECT_EQ(s->intervals[beats[std::size_t(k)]].start(),
              FrameGrid(60, 1).nearest_frame(std::int64_t(k) * 23 * tl.frame + tl.frame / 4));
}

}  // namespace
}  // namespace palladion::eval
