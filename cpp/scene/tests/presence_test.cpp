// N1's presence row (program.h, Varies' presence): a frame runs, walks and proves equal only what something present at
// it needs. Each fixture's descriptions are compared with the evaluator's snapshots in every mode (corpus.h), the
// self-check's walk among them, so a step left stale where something present reads it fails there; each also states
// what presence saves, which the frame program before it did not.
#include <cmath>

#include "corpus.h"
#include "rig_build.h"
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

/// Replaces the samples the build made of node n's step clip on `property`, one a frame and the last at its end.
void samples(ir::PackageBuild& pb, Package& s, std::uint32_t n, P property, std::uint32_t dims, std::vector<double> values) {
  HandBake h;
  while (s.pkg->composition->tracks[h.track]->node != n || s.pkg->composition->tracks[h.track]->property != property)
    ++h.track;
  h.step = s.frame;
  h.dims = dims;
  h.values = std::move(values);
  add_bakes(pb, {h});
}

/// Three drawings of one thing, each a square that turns with the clock in a group, of which a step clip shows one: a
/// clip on each group's own Visible, and one on a tracker that the groups' Visible read, held for each frame. Only the
/// shown one's steps run, and a frame whose drawing is still changes nothing.
TEST(ScenePresence, ADrawingThatAStepClipDoesNotShowRunsNothing) {
  const std::vector<double> chosen{0, 0, 0, 1, 1, 1, 1, 2, 2, 0, 0, 0, 0};  // twelve frames and the end
  for (const bool tracked : {false, true}) {
    Package s;
    const auto iv = s.frames(12);
    s.t().root = iv;
    std::uint32_t from = 0;
    if (tracked) {
      from = tracker(s);
      s.base(from, P::Value, constant({0, 0}));
      s.step(from, P::Value, iv, {s.b.param(1).id, s.b.param(2).id});
      s.pkg->composition->tracks.back()->clips.back()->content.AsStepClip()->sample_mode = S::SampleMode::Hold;
    }
    std::vector<std::uint32_t> groups;
    for (int k = 0; k < 3; ++k) {
      const auto g = s.group();
      groups.push_back(g);
      if (tracked) {
        const E at = read(s, from, C::Property, 0, P::Value);
        s.base(g, P::Visible, expr({select(eq(at, s.b.constant(k)), s.b.constant(1), s.b.constant(0)).id}));
      } else {
        s.base(g, P::Visible, constant({k == 0 ? 1.0 : 0.0}));
        s.step(g, P::Visible, iv, {s.b.param(1).id});
      }
      for (int q = 0; q < 4; ++q) {
        const auto n = square(s, g, q, k, k == 2);  // the third drawing's are still
        if (k != 2)
          s.base(n, P::Translation, expr({sin(s.b.time() + double(q)).id, s.b.constant(k).id, s.b.constant(0.0).id}));
      }
    }
    auto b = build(s, [&](ir::PackageBuild& pb) {
      if (tracked) {
        std::vector<double> pairs;
        for (double c : chosen) pairs.insert(pairs.end(), {c, 0});
        return samples(pb, s, from, P::Value, 2, pairs);
      }
      for (int k = 0; k < 3; ++k) {
        std::vector<double> shows;
        for (double c : chosen) shows.push_back(c == k ? 1 : 0);
        samples(pb, s, groups[std::size_t(k)], P::Visible, 1, shows);
      }
    });
    ASSERT_TRUE(b);
    expect_same(tracked ? "drawings-tracked" : "drawings", *b);
    const auto o = open(*b);
    ASSERT_TRUE(o);
    EXPECT_TRUE(o->counts().presence) << o->counts().presence_off;
    for (int k = 0; k < 3; ++k)
      for (std::int64_t f = 0; f < 12; ++f)
        EXPECT_EQ(o->impl().varies->present_at(groups[std::size_t(k)], f), chosen[std::size_t(f)] == k) << k << " at " << f;
    const PerFrame pf = per_frame(o, 12);
    for (std::int64_t f : {1, 2, 4, 5, 6, 10, 11}) {
      EXPECT_GT(pf.steps[std::size_t(f)], 0u) << "frame " << f;
      EXPECT_LE(pf.steps[std::size_t(f)], 12u) << "frame " << f;  // four squares' places, and what stands on them
    }
    EXPECT_EQ(pf.steps[8], 0u);
    EXPECT_TRUE(o->holds_between(7, 8, {8}));
  }
}

/// A square stepped by a spring that comes to rest: it moves while its samples do, frames 2 to 4, and before and after
/// that nothing runs. A sample of -0.0 is copied at its frame and mixes to 0.0 inside it, so such a one moves.
TEST(ScenePresence, AStepClipIsStillWhereItsSamplesRepeat) {
  Package s;
  const auto iv = s.frames(9);
  s.t().root = iv;
  const auto n = square(s, 0, 0, 0);
  s.step(n, P::Translation, iv, {s.b.param(1).id, s.b.param(2).id, s.b.param(3).id});
  auto b = build(s, [&](ir::PackageBuild& pb) {
    std::vector<double> at;
    for (double x : {0.25, 0.25, 0.25, 0.5, 0.75, 1.0, 1.0, 1.0, -0.0, -0.0}) at.insert(at.end(), {x, 0, 0});
    samples(pb, s, n, P::Translation, 3, at);
  });
  ASSERT_TRUE(b);
  expect_same("settled", *b);
  const auto o = open(*b);
  ASSERT_TRUE(o);
  for (std::uint32_t steps : {1u, 8u}) {
    EXPECT_TRUE(o->holds_between(0, 1, {steps}));
    EXPECT_FALSE(o->holds_between(1, 2, {8}));  // it starts to move inside frame 2
    for (std::int64_t f = 2; f < 5; ++f) EXPECT_FALSE(o->holds_between(f, f + 1, {steps})) << f;
    EXPECT_TRUE(o->holds_between(5, 6, {steps}));
    EXPECT_FALSE(o->holds_between(6, 7, {8}));
  }
  const PerFrame pf = per_frame(o, 9);
  for (std::int64_t f : {1, 6}) EXPECT_EQ(pf.steps[std::size_t(f)], 0u) << "frame " << f;
  for (std::int64_t f : {2, 3, 4}) EXPECT_GT(pf.steps[std::size_t(f)], 0u) << "frame " << f;
}

/// A trail that draws a held step clip's track takes the whole clip as moving, and so does what reads the track to know
/// whether it shows: a group shown from the frame its value changes on is there.
TEST(ScenePresence, AHeldStepClipThatATrailDrawsIsNotTakenAtItsStart) {
  Package s;
  const auto iv = s.frames(12);
  s.t().root = iv;
  const auto x = tracker(s);
  s.base(x, P::Value, constant({0, 0}));
  s.step(x, P::Value, iv, {s.b.param(1).id, s.b.param(2).id});
  const std::uint32_t track = std::uint32_t(s.pkg->composition->tracks.size() - 1);
  s.pkg->composition->tracks[track]->clips.back()->content.AsStepClip()->sample_mode = S::SampleMode::Hold;
  std::vector<std::uint32_t> groups;
  for (int k = 0; k < 2; ++k) {
    groups.push_back(s.group());
    s.base(groups.back(), P::Visible,
           expr({select(eq(read(s, x, C::Property, 0, P::Value), s.b.constant(k)), s.b.constant(1), s.b.constant(0)).id}));
    square(s, groups.back(), 0, k);
  }
  S::StepTrailT trail;
  trail.track = track;
  S::PathSourceUnion source;
  source.Set(std::move(trail));
  styled(s, s.path2d(0, std::move(source), "Trail"));
  auto b = build(s, [&](ir::PackageBuild& pb) {
    std::vector<double> at;
    for (int k = 0; k <= 12; ++k) at.insert(at.end(), {k < 5 ? 0.0 : 1.0, 0.1 * k});
    samples(pb, s, x, P::Value, 2, at);
  });
  ASSERT_TRUE(b);
  expect_same("held-and-drawn", *b);
  const auto o = open(*b);
  ASSERT_TRUE(o);
  for (std::int64_t f = 5; f < 12; ++f) EXPECT_TRUE(o->impl().varies->present_at(groups[1], f)) << "frame " << f;
}

/// The background is the fill colour of a path that nothing draws (Composition.background_of): it changes in every frame its
/// colour does, whether that has a track of its own or reads a value that has one, though the path is hidden all through.
TEST(ScenePresence, TheBackgroundFollowsTheFillOfAPathThatIsNeverShown) {
  for (const bool reads : {true, false}) {
    Package s;
    Spans span{s, {}};
    const auto ground = s.path(0, unit_square());
    s.base(ground, P::Visible, constant({0}));
    if (reads) {
      const auto held = tracker(s);
      s.base(held, P::Value, constant({0.9, 0}));
      s.tween(held, P::Value, span(3, 5), constant({0.9, 0}), constant({0.1, 0}));
      const E v = read(s, held, C::Property, 0, P::Value);
      s.base(ground, P::FillColor, expr({v.id, v.id, s.b.constant(0.5).id}));
    } else {
      s.base(ground, P::FillColor, constant({0.9, 0.9, 0.5}));
      s.tween(ground, P::FillColor, span(3, 5), constant({0.9, 0.9, 0.5}), constant({0.1, 0.1, 0.5}));
    }
    s.pkg->composition->background_of = ground;
    square(s, 0, 0, 0);
    span.finish(11);
    auto b = build(s);
    ASSERT_TRUE(b);
    expect_same(reads ? "background-read" : "background-tweened", *b);
    const auto o = open(*b);
    ASSERT_TRUE(o);
    EXPECT_TRUE(o->counts().presence) << o->counts().presence_off;
    for (std::int64_t f = 0; f < 10; ++f) EXPECT_EQ(o->holds_between(f, f + 1, {1}), f < 2 || f >= 8) << "frame " << f;
    Worker w(o);
    for (std::int64_t f : {0, 5, 9}) {
      ir::Diagnostics d;
      const auto at = w.describe(f, {1}, d);
      ASSERT_TRUE(at) << messages(d);
      EXPECT_NEAR(at->view->background[0], f == 0 ? 0.9 : f == 9 ? 0.1 : 0.58, 1e-6) << "frame " << f;
    }
  }
}

// -- Things in space: one that is hidden costs whether it shows and no more ------------------------------------------------

/// The steps that a worker runs in each frame, in order, each frame of `steps` moments.
std::vector<std::uint64_t> run_in(const std::shared_ptr<const OpenedScene>& o, std::int64_t frames, std::uint32_t steps) {
  Worker w(o);
  std::vector<std::uint64_t> out;
  for (std::int64_t f = 0; f < frames; ++f) {
    const std::uint64_t before = w.counts().steps_run;
    ir::Diagnostics d;
    EXPECT_TRUE(w.describe(f, {steps, 180}, d)) << messages(d);
    out.push_back(w.counts().steps_run - before);
  }
  return out;
}

/// A mesh, a surface and a card with a square on it, below a group that is hidden over frames [6, 14): all of them move and change
/// their looks by the clock, or by tweens that run while they are hidden. A mesh beside them stands, and changes its colour in the
/// frame that shows them again, whose opening then is worked out by itself.
TEST(ScenePresence, WhatIsHiddenInSpaceRunsNothing) {
  Package s;
  Spans span{s, {}};
  s.base(s.camera(), P::Translation, constant({0, 0, 9}));
  s.light();
  const E zero = s.b.constant(0), one = s.b.constant(1), t = s.b.time();
  const auto beside = s.mesh(0), g = s.group(0);
  s.tween(beside, P::BaseColor, span(14, 1), constant({1, 1, 1}), constant({0, 0, 1}));
  const auto thing = s.mesh(g);
  s.base(thing, P::Translation, expr({sin(t * 3.0).id, zero.id, zero.id}));
  s.base(thing, P::Roughness, expr({(0.5 + 0.4 * sin(t * 9.0)).id}));
  s.tween(thing, P::BaseColor, span(8, 4), constant({1, 0, 0}), constant({0, 1, 0}));
  s.tween(thing, P::Opacity, span(9, 2), constant({1}), constant({0.5}));
  const E u = s.b.param(0), v = s.b.param(1);
  s.surface(g, u, v, u * v * sin(t * 5.0));
  const auto card = s.group(g, S::Embedding::PlanarInWorld);
  s.base(card, P::Translation, expr({zero.id, cos(t * 2.0).id, one.id}));
  const auto on_card = square(s, card, 0, 0, false);
  s.base(on_card, P::Translation, expr({sin(t * 4.0).id, zero.id, zero.id}));
  s.tween(on_card, P::FillOpacity, span(7, 4), constant({1}), constant({0.25}));
  s.tween(g, P::Visible, span(6, 0), constant({0}), constant({0}));
  s.tween(g, P::Visible, span(14, 0), constant({1}), constant({1}));
  span.finish(20);
  const auto b = build(s);
  ASSERT_TRUE(b);
  expect_same("hidden-in-space", *b);
  const auto o = open(*b);
  ASSERT_TRUE(o);
  EXPECT_TRUE(o->counts().presence) << o->counts().presence_off;
  for (const std::uint32_t steps : {1u, 8u}) {
    const auto run = run_in(o, 20, steps);
    for (std::size_t f = 7; f < 14; ++f) EXPECT_EQ(run[f], 0u) << "frame " << f << " at " << steps;
    for (const std::size_t f : {3u, 5u, 14u, 17u}) EXPECT_GE(run[f], 8u) << "frame " << f << " at " << steps;
    for (std::int64_t f = 8; f < 14; ++f) EXPECT_TRUE(o->holds_between(7, f, {steps, 180})) << f << " at " << steps;
  }
}

/// What is hidden is worked out where something that shows follows it: a mesh that stands where it does, a camera that looks
/// from there, a square on a card that goes by its colour. And it comes into the frame in the middle of the shutter by the clock,
/// though the frame opened without it.
TEST(ScenePresence, WhatFollowsAHiddenThingFindsItWhereItIs) {
  enum class By { Mesh, Camera, Card, Nothing };
  for (const By by : {By::Mesh, By::Camera, By::Card, By::Nothing}) {
    SCOPED_TRACE(int(by));
    Package s;
    Spans span{s, {}};
    const E zero = s.b.constant(0), t = s.b.time();
    const auto cam = s.camera();
    s.light();
    s.mesh(0);
    const auto figure = s.group(0), hand = s.mesh(figure);
    s.base(figure, P::Translation, expr({(t * 2.0).id, zero.id, zero.id}));
    s.base(hand, P::Translation, expr({zero.id, sin(t * 6.0).id, zero.id}));
    s.tween(hand, P::BaseColor, span(0, 12), constant({1, 0, 0}), constant({0, 1, 0}));
    const double frame = eval::FrameGrid::seconds(s.frame);
    const E shows = select(lt(s.b.constant(8.3 * frame), t), s.b.constant(1), s.b.constant(0));
    s.base(figure, P::Visible, expr({shows.id}));
    const auto at = [&](std::uint32_t k) { return read(s, hand, C::World, 12 + k, P::Translation); };
    s.base(cam, P::Translation, by == By::Camera ? expr({at(0).id, at(1).id, (at(2) + 9.0).id}) : constant({0, 0, 9}));
    if (by == By::Mesh) s.base(s.mesh(0), P::Translation, expr({at(0).id, at(1).id, at(2).id}));
    if (by == By::Card) {
      const auto n = square(s, s.group(0, S::Embedding::PlanarInWorld), 0, 0, false);
      s.base(n, P::Translation, expr({read(s, hand, C::Property, 0, P::BaseColor).id, read(s, hand, C::Property, 1, P::BaseColor).id, zero.id}));
    }
    span.finish(12);
    const auto b = build(s);
    ASSERT_TRUE(b);
    expect_same("followed-though-hidden", *b);
    const auto o = open(*b);
    ASSERT_TRUE(o);
    EXPECT_TRUE(o->counts().presence) << o->counts().presence_off;
    const auto run = run_in(o, 12, 8);
    for (std::size_t f = 2; f < 8; ++f) EXPECT_EQ(run[f] == 0, by == By::Nothing) << "frame " << f << ": " << run[f];
    for (std::size_t f = 8; f < 12; ++f) EXPECT_GT(run[f], 0u) << "frame " << f;
  }
}

/// A figure in a group that is hidden over frames [6, 14), and what it holds, which stands by numbers read off its rig: neither is
/// worked out meanwhile, though such a number is another at every instant. Where something that shows goes by one, the figure's
/// numbers are, and what those go by, and its mesh is not: the time, or where something hidden with it is, which moves and keeps
/// its shape.
TEST(ScenePresence, AFigureThatIsHiddenIsNotPosed) {
  for (const auto& [followed, beside] : {std::pair{false, false}, {true, false}, {false, true}, {true, true}}) {
    SCOPED_TRACE(std::string(followed ? "followed" : "") + (beside ? " told where another is" : ""));
    Package s;
    Spans span{s, {}};
    s.base(s.camera(), P::Translation, constant({0, 0, 9}));
    s.light();
    s.mesh(0);
    const auto figure = s.group(0);
    const auto goes = s.mesh(figure);
    s.tween(goes, P::Translation, span(1, 18), constant({0, 0, 0}), constant({2, 0, 0}));
    const auto [rig, skin] = add_bent(s, 0.5 * (beside ? read(s, goes, C::AnchorBox, 0) : s.b.time()));
    auto& nodes = s.pkg->composition->nodes;
    nodes[rig]->parent = nodes[skin]->parent = std::int32_t(figure);
    const auto by_it = [&](std::uint32_t n) { s.base(n, P::Translation, expr({rig_number(s, rig, 1).id, rig_number(s, rig, 2).id, rig_number(s, rig, 3).id})); };
    by_it(s.mesh(figure));
    if (followed) by_it(s.mesh(0));
    s.tween(figure, P::Visible, span(6, 0), constant({0}), constant({0}));
    s.tween(figure, P::Visible, span(14, 0), constant({1}), constant({1}));
    span.finish(20);
    const auto b = build(s);
    ASSERT_TRUE(b);
    expect_same("a-hidden-figure", *b);
    const auto o = open(*b);
    ASSERT_TRUE(o);
    EXPECT_TRUE(o->counts().presence) << o->counts().presence_off;
    for (const std::uint32_t steps : {1u, 8u}) {
      const auto run = run_in(o, 20, steps);
      for (std::size_t f = 7; f < 14; ++f) EXPECT_EQ(run[f] == 0, !followed) << "frame " << f << " at " << steps << ": " << run[f];
      for (std::size_t f = 7; f < 14; ++f) EXPECT_LT(run[f], run[3]) << "frame " << f << " at " << steps;
      EXPECT_GT(run[14], 0u);
    }
  }
}

/// What surfaces send on was measured of the whole scene, at some moments of it, and what is about to show changes it before it does: a
/// frame in which nothing that shows moves may then have other light than the one before it, and other light at each of its steps.
TEST(ScenePresence, LightGoesOnTowardsWhatIsAboutToShow) {
  Package s;
  Spans span{s, {}};
  s.base(s.camera(), P::Translation, constant({0, 0, 9}));
  s.base(s.mesh(0), P::Scale, constant({6, 6, 1}));
  const auto glows = s.mesh(0);
  s.base(glows, P::Emission, constant({10, 5, 1}));
  s.base(glows, P::Translation, constant({0, 0, 1}));
  const auto comes = s.mesh(0);
  s.base(comes, P::Translation, expr({sin(s.b.time() * 3.0).id, s.b.constant(0).id, s.b.constant(.5).id}));
  s.base(comes, P::Scale, constant({3, 3, 1}));
  shown(s, span, comes, 12, 24);
  span.finish(30);
  const auto b = build(s);
  ASSERT_TRUE(b);
  expect_same("light-ahead", *b);
  const auto o = open(*b);
  ASSERT_TRUE(o);
  EXPECT_TRUE(o->counts().presence) << o->counts().presence_off;
  int ahead = 0;  // frames without it whose light changes
  Worker w(o);
  std::shared_ptr<const FrameDescription> before;
  for (std::int64_t f = 0; f < 30; ++f) {
    ir::Diagnostics d;
    const auto at = w.describe(f, {8, 180}, d), whole = w.describe_oracle(f, {8, 180});
    ASSERT_TRUE(at && whole) << messages(d);
    EXPECT_EQ(at->digest, whole->digest) << f;
    if ((f < 12 || f >= 24) && at->scene3->sent.light.values.size() > 1) ++ahead;
    if (before && o->holds_between(f - 1, f, {8, 180})) EXPECT_EQ(before->digest, at->digest) << f;
    before = at;
  }
  EXPECT_GT(ahead, 0);
}

/// A lamp, a cutter and what stands round a lamp are asked whether they show or not: a cutter that is hidden cuts nothing, one of
/// a body's two surfaces that is hidden is no part of it, and the copies of a hidden prototype are none, whatever they are placed by.
TEST(ScenePresence, WhatActsOnOthersIsAskedEvenHidden) {
  Package s;
  Spans span{s, {}};
  s.base(s.camera(), P::Translation, constant({0, 0, 9}));
  const E zero = s.b.constant(0), t = s.b.time();
  const auto lamp = s.light(0, S::LightKind::Ball);
  s.base(lamp, P::Translation, expr({sin(t * 2.0).id, zero.id, s.b.constant(3).id}));
  const auto first = s.mesh(0), second = s.mesh(0);
  s.base(second, P::Translation, expr({zero.id, zero.id, sin(t * 3.0).id}));
  S::NodeKindUnion k;
  k.Set(S::CutterT{});
  const auto cutter = s.add(std::move(k), 0, "HalfSpace");
  s.base(cutter, P::Translation, expr({zero.id, cos(t * 3.0).id, zero.id}));
  auto& nodes = s.pkg->composition->nodes;
  for (const auto n : {first, second}) nodes[n]->cut_by = {cutter}, nodes[n]->kind.AsSurface()->double_sided = false;
  nodes[first]->kind.AsSurface()->body = true;
  nodes[second]->kind.AsSurface()->body_with = first;
  for (const auto& [n, from, to] : {std::tuple{lamp, 2, 5}, {cutter, 4, 8}, {second, 7, 11}}) {
    s.tween(n, P::Visible, span(from, 0), constant({0}), constant({0}));
    s.tween(n, P::Visible, span(to, 0), constant({1}), constant({1}));
  }
  span.finish(14);
  const auto b = build(s);
  ASSERT_TRUE(b);
  expect_same("acts-hidden", *b);
  const auto o = open(*b);
  ASSERT_TRUE(o);
  Worker w(o);
  for (std::int64_t f = 0; f < 14; ++f) {
    ir::Diagnostics d;
    const auto at = w.describe(f, {8, 180}, d);
    ASSERT_TRUE(at) << messages(d);
    EXPECT_EQ(at->scene3->lamps.size(), f >= 2 && f < 5 ? 0u : 1u) << f;
    EXPECT_EQ(at->scene3->draw_count, f >= 7 && f < 11 ? 1u : 2u) << f;
  }
}

/// Of so many things in space, each shown from a frame of its own on, that when each is needed takes too long to say, all are needed
/// throughout: the pictures are the same, and what is known of the rest of the scene stays known.
TEST(ScenePresence, SoManyThingsThatComeOneByOneAreAllNeeded) {
  for (const std::int64_t many : {60, 3200}) {
    Package s;
    Spans span{s, {}};
    s.base(s.camera(), P::Translation, constant({0, 0, 9}));
    s.light();
    const E zero = s.b.constant(0), t = s.b.time();
    std::uint32_t last = 0;
    for (std::int64_t k = 0; k < many; ++k) {
      last = s.mesh(0);
      s.base(last, P::Translation, expr({sin(t * 3.0).id, zero.id, zero.id}));
      s.base(last, P::Visible, constant({0}));
      s.tween(last, P::Visible, span((k * 7919) % many, 0), constant({1}), constant({1}));
    }
    span.finish(many);
    const auto b = build(s);
    ASSERT_TRUE(b);
    const auto o = open(*b);
    ASSERT_TRUE(o);
    EXPECT_TRUE(o->counts().presence) << o->counts().presence_off;
    const auto& varies = *o->impl().varies;
    EXPECT_EQ(varies.epochs(), many == 60 ? 61u : 1u);
    EXPECT_EQ(varies.present_at(last, 0), (many - 1) * 7919 % many == 0);
    Worker w(o);
    for (const std::int64_t f : {many / 3, many / 3 + 1, many - 1}) {
      ir::Diagnostics d;
      const auto at = w.describe(f, {}, d), whole = w.describe_oracle(f, {});
      ASSERT_TRUE(at && whole) << messages(d);
      EXPECT_EQ(at->scene3->draw_count, std::size_t(f + 1));
      EXPECT_EQ(at->digest, whole->digest) << f;
    }
  }
}

}  // namespace
}  // namespace palladion::scene::test
