// N1's presence row (program.h, Varies' presence): a frame runs, walks and proves equal only what something present at
// it needs. Each fixture's descriptions are compared with the evaluator's snapshots in every mode (corpus.h), the
// self-check's walk among them, so a step left stale where something present reads it fails there; each also states
// what presence saves, which the frame program before it did not.
#include <cmath>

#include "corpus.h"
#include "program.h"

namespace palladion::scene::test {
namespace {

std::shared_ptr<const OpenedScene> open(const Built& b, const OpenOptions& options = {}) {
  ir::Diagnostics d;
  auto o = OpenedScene::open(b.file, d, options);
  EXPECT_TRUE(o) << messages(d);
  return o;
}

/// Per frame, in order at one shutter step: the steps one worker ran and the paint walk's visits.
struct PerFrame {
  std::vector<std::uint64_t> steps, visits;
};
PerFrame per_frame(const std::shared_ptr<const OpenedScene>& o, std::int64_t frames) {
  Worker w(o);
  PerFrame out;
  for (std::int64_t f = 0; f < frames; ++f) {
    const WorkerCounts before = w.counts();
    ir::Diagnostics x;
    EXPECT_TRUE(w.describe(f, {1}, x)) << messages(x);
    out.steps.push_back(w.counts().steps_run - before.steps_run);
    out.visits.push_back(w.counts().paint_visits - before.paint_visits);
  }
  return out;
}

/// Node n on screen over frames [from, to), as the SDK writes presence: hidden in its base, and at each edge a
/// zero-length Tween between two equal constants.
void shown(Package& s, Spans& span, std::uint32_t n, std::int64_t from, std::int64_t to) {
  s.base(n, P::Visible, constant({0}));
  s.tween(n, P::Visible, span(from, 0), constant({1}), constant({1}));
  s.tween(n, P::Visible, span(to, 0), constant({0}), constant({0}));
}

/// A small styled square at (x, y); with `place` unset its Translation is left for the caller to set.
std::uint32_t square(Package& s, std::uint32_t parent, double x, double y, bool place = true) {
  const auto n = s.path(parent, unit_square());
  styled(s, n);
  if (place) s.base(n, P::Translation, constant({x, y, 0}));
  s.base(n, P::Scale, constant({0.1, 0.1, 1}));
  return n;
}

/// A square whose place reads the clock, on screen for frames [0, 10), then a still one: once the first is off
/// screen nothing runs, and frames 10 to 29 are one run (before presence, the clock made every frame its own).
TEST(ScenePresence, AClockReaderOffScreenRunsNothingAndBreaksNoRun) {
  Package s;
  Spans span{s, {}};
  const auto clock = square(s, 0, 0, 0, false);
  s.base(clock, P::Translation, expr({sin(s.b.time() * 3.0).id, s.b.constant(0.0).id, s.b.constant(0.0).id}));
  shown(s, span, clock, 0, 10);
  shown(s, span, square(s, 0, 1, 0), 10, 30);
  span.finish(30);
  auto b = build(s);
  ASSERT_TRUE(b);
  expect_same("off-screen-clock", *b);
  const auto o = open(*b);
  ASSERT_TRUE(o);
  EXPECT_TRUE(o->counts().presence) << o->counts().presence_off;
  const auto runs = o->runs(0, 30, {1});
  ASSERT_EQ(runs.size(), 11u);
  EXPECT_EQ(runs.back().first, 10);
  EXPECT_EQ(runs.back().length, 20);
  for (std::uint32_t steps : {1u, 8u})
    for (std::int64_t f = 11; f < 30; ++f) EXPECT_TRUE(o->holds_between(10, f, {steps})) << f << " at " << steps;
  const PerFrame pf = per_frame(o, 30);
  for (std::int64_t f = 11; f < 30; ++f) EXPECT_EQ(pf.steps[std::size_t(f)], 0u) << "frame " << f;
}

/// A square in a group that hides over frames [5, 12) while the square's place and fill tween: nothing of it runs
/// while it is hidden, and the frame it shows again it is where its tracks put it (every mode, random access too).
TEST(ScenePresence, ANodeShownAgainAfterAGapIsWhereItsTracksPutIt) {
  Package s;
  Spans span{s, {}};
  const auto g = s.group();
  const auto n = square(s, g, 0, 0);
  s.tween(n, P::Translation, span(6, 4), constant({-1, 0, 0}), constant({1, 0.5, 0}));
  s.tween(n, P::FillOpacity, span(7, 2), constant({1}), constant({0.3}));
  s.tween(g, P::Visible, span(5, 0), constant({0}), constant({0}));
  s.tween(g, P::Visible, span(12, 0), constant({1}), constant({1}));
  square(s, 0, 1, 1);  // drawn throughout
  span.finish(20);
  auto b = build(s);
  ASSERT_TRUE(b);
  expect_same("shown-again", *b);
  const auto o = open(*b);
  ASSERT_TRUE(o);
  const PerFrame pf = per_frame(o, 20);
  for (std::int64_t f = 6; f < 12; ++f) EXPECT_EQ(pf.steps[std::size_t(f)], 0u) << "frame " << f;
  EXPECT_GT(pf.steps[12], 0u);  // what moved while it was hidden, run once
}

/// Reads across a gap: a square whose place reads the clock is on screen for frames [0, 5) only, and a square on
/// screen over [10, 20) reads it; a tracker that is never drawn reads the clock, and a square on over [15, 20) reads
/// that. Each source runs where its reader is present and nowhere else.
TEST(ScenePresence, AReadOfANodeOffScreenRunsItsSourceWhileItsReaderIsPresent) {
  Package s;
  Spans span{s, {}};
  const auto source = square(s, 0, 0, 0, false);
  s.base(source, P::Translation, expr({cos(s.b.time() * 2.0).id, s.b.constant(0.0).id, s.b.constant(0.0).id}));
  shown(s, span, source, 0, 5);
  const auto reader = square(s, 0, 0, 1, false);
  s.base(reader, P::Translation,
         expr({read(s, source, C::Property, 0, P::Translation).id, s.b.constant(1.0).id, s.b.constant(0.0).id}));
  shown(s, span, reader, 10, 20);
  const auto held = tracker(s);
  s.base(held, P::Value, expr({(s.b.time() * 0.5).id, s.b.constant(0.0).id}));
  const auto scaled = s.path(0, unit_square());
  styled(s, scaled);
  s.base(scaled, P::Translation, constant({-1, -1, 0}));
  const E k = 0.1 + 0.05 * read(s, held, C::Property, 0, P::Value);
  s.base(scaled, P::Scale, expr({k.id, k.id, s.b.constant(1.0).id}));
  shown(s, span, scaled, 15, 20);
  span.finish(20);
  auto b = build(s);
  ASSERT_TRUE(b);
  expect_same("read-across-a-gap", *b);
  const auto o = open(*b);
  ASSERT_TRUE(o);
  EXPECT_TRUE(o->counts().presence) << o->counts().presence_off;
  const PerFrame pf = per_frame(o, 20);
  for (std::int64_t f = 6; f < 10; ++f) EXPECT_EQ(pf.steps[std::size_t(f)], 0u) << "frame " << f;
  for (std::int64_t f = 11; f < 20; ++f) EXPECT_GT(pf.steps[std::size_t(f)], 0u) << "frame " << f;
  const auto runs = o->runs(0, 20, {1});
  ASSERT_GE(runs.size(), 6u);
  EXPECT_EQ(runs[5].first, 5);  // frames 5 to 9 show nothing that moves
  EXPECT_EQ(runs[5].length, 5);
}

/// A square whose place reads the clock, shown by an expression of time and no track, from the middle of frame 8 to the
/// middle of frame 12: found frame by frame, by halving (varies' `kLooks`), and at every shutter step.
TEST(ScenePresence, AVisibleOfTheClockIsFoundFrameByFrame) {
  Package s;
  Spans span{s, {}};
  const auto clock = square(s, 0, 0, 0, false);
  s.base(clock, P::Translation, expr({sin(s.b.time() * 3.0).id, s.b.constant(0.0).id, s.b.constant(0.0).id}));
  const double frame = eval::FrameGrid::seconds(s.frame);
  s.base(clock, P::Visible,
         expr({(select(lt(s.b.constant(8.5 * frame), s.b.time()), s.b.constant(1), s.b.constant(0)) *
                select(lt(s.b.time(), s.b.constant(12.5 * frame)), s.b.constant(1), s.b.constant(0)))
                   .id}));
  square(s, 0, 1, 0);
  span.finish(200);
  auto b = build(s);
  ASSERT_TRUE(b);
  expect_same("shown-by-the-clock", *b);
  const auto o = open(*b);
  ASSERT_TRUE(o);
  EXPECT_TRUE(o->counts().presence) << o->counts().presence_off;
  const auto runs = o->runs(0, 200, {4});
  ASSERT_EQ(runs.size(), 7u);  // frames 0 to 7, five that move, and the rest
  EXPECT_EQ(runs[0].length, 8);
  EXPECT_EQ(runs[6].length, 187);
}

/// A Visible that reads what its source's step makes of its value besides evaluating it: a rotation, which the step
/// normalizes. Its expression's w is 2, its normalized w at most 1, so a square shown where w < 1.5 is shown at every
/// instant; it is not taken as hidden on the expression's own enclosure.
TEST(ScenePresence, AVisibleReadingARotationIsNotEnclosedOnItsExpression) {
  Package s;
  Spans span{s, {}};
  const auto turning = square(s, 0, 0, 0);
  const E zero = s.b.constant(0.0);
  s.base(turning, P::Rotation, expr({zero.id, zero.id, (2.0 * sin(s.b.time() * 3.0)).id, s.b.constant(2.0).id}));
  const auto shown_by = square(s, 0, 1, 0);
  s.base(shown_by, P::Visible, expr({lt(read(s, turning, C::Property, 3, P::Rotation), s.b.constant(1.5)).id}));
  span.finish(12);
  auto b = build(s);
  ASSERT_TRUE(b);
  expect_same("visible-reading-a-rotation", *b);
  const auto o = open(*b);
  ASSERT_TRUE(o);
  for (std::int64_t f = 0; f < 12; ++f) EXPECT_TRUE(o->impl().varies->present_at(shown_by, f)) << "frame " << f;
}

/// Where what a step reads cannot be known at open (a read N1 has no rule for, OpenOptions::unknown_read), or every
/// step is taken as varying, presence is off: every step is needed at every frame, as before it.
TEST(ScenePresence, WhatCannotBeKnownAtOpenRunsEverything) {
  Package s;
  Spans span{s, {}};
  const auto source = square(s, 0, 0, 0, false);
  s.base(source, P::Translation, expr({cos(s.b.time() * 2.0).id, s.b.constant(0.0).id, s.b.constant(0.0).id}));
  shown(s, span, source, 0, 5);
  const auto reader = square(s, 0, 0, 1, false);
  s.base(reader, P::Translation,
         expr({read(s, source, C::Property, 0, P::Translation).id, s.b.constant(1.0).id, s.b.constant(0.0).id}));
  shown(s, span, reader, 10, 20);
  span.finish(20);
  auto b = build(s);
  ASSERT_TRUE(b);
  OpenOptions unknown;
  unknown.unknown_read = 0;
  OpenOptions every;
  every.every_step_varies = true;
  for (const OpenOptions& options : {unknown, every}) {
    const auto o = open(*b, options);
    ASSERT_TRUE(o);
    EXPECT_FALSE(o->counts().presence);
    EXPECT_FALSE(o->counts().presence_off.empty());
    EXPECT_EQ(o->counts().presence_epochs, 1u);
    const PerFrame pf = per_frame(o, 20);
    for (std::int64_t f = 6; f < 10; ++f) EXPECT_GT(pf.steps[std::size_t(f)], 0u) << "frame " << f;
  }
}

/// Twenty shots of thirty squares, each shot on screen for three frames in turn: a frame's paint walk visits one
/// shot's squares, whatever the number of shots (before presence, every shot's at every frame).
TEST(ScenePresence, AFrameWalksOnlyWhatIsPresent) {
  constexpr int kShots = 20, kSquares = 30;
  Package s;
  Spans span{s, {}};
  for (int k = 0; k < kShots; ++k)
    for (int q = 0; q < kSquares; ++q) shown(s, span, square(s, 0, -3 + 0.2 * q, -1 + 0.1 * k), 3 * k, 3 * k + 3);
  span.finish(3 * kShots);
  auto b = build(s);
  ASSERT_TRUE(b);
  expect_same("shots-in-turn", *b);
  const auto o = open(*b);
  ASSERT_TRUE(o);
  EXPECT_GE(o->counts().walk_epochs, std::uint32_t(kShots));
  const PerFrame pf = per_frame(o, 3 * kShots);
  for (std::int64_t f = 0; f < 3 * kShots; ++f)
    EXPECT_LE(pf.visits[std::size_t(f)], std::uint64_t(kSquares + 2)) << "frame " << f;
}

}  // namespace
}  // namespace palladion::scene::test
