// What a frame has once is read as its shutter opens, though no step of several stands there (eval::read_at_opening): a
// worker evaluates the opening for itself where something of it is another at the first step, by the steps it needs and in
// no other frame, and what is compared of two frames begins there. The descriptions are held to the oracle's and to
// production's by every case's verify.
#include <algorithm>

#include "corpus.h"
#include "program.h"

namespace palladion::scene::test {
namespace {

constexpr eval::Shutter kEight{8, 180};

std::shared_ptr<const OpenedScene> open(const Built& b) {
  ir::Diagnostics d;
  auto o = OpenedScene::open(b.file, d);
  EXPECT_TRUE(o) << messages(d);
  return o;
}

std::shared_ptr<const FrameDescription> described(Worker& w, std::int64_t frame, const eval::Shutter& shutter) {
  ir::Diagnostics d;
  auto out = w.describe(frame, shutter, d);
  EXPECT_TRUE(out) << "frame " << frame << ": " << messages(d);
  return out;
}

/// The frames of [0, end) whose opening a worker evaluated for itself, in order.
std::vector<std::int64_t> opened_apart(const std::shared_ptr<const OpenedScene>& o, const eval::Shutter& shutter) {
  Worker w(o);
  std::vector<std::int64_t> out;
  for (std::int64_t f = 0; f < o->duration(); ++f) {
    const std::uint64_t before = w.counts().openings;
    described(w, f, shutter);
    if (w.counts().openings != before) out.push_back(f);
  }
  return out;
}

using Frames = std::vector<std::int64_t>;

TEST(SceneOpening, OnlyWhatIsReadThereIsEvaluatedThere) {
  // A camera that moves all through past still and moving surfaces, a card that moves with still text on it, a label that
  // moves over them: nothing that a frame has once. Then a colour, a fade, a square crossing the card, and the
  // text's own opacity, each over its two frames.
  Package s;
  Spans span{s, {}};
  const auto total = span(0, 24);
  const auto cam = s.camera();
  s.tween(cam, P::Translation, total, constant({0, 0, 9}), constant({3, 1, 8}));
  s.light();
  s.mesh(0);
  const auto flying = s.mesh(0);
  s.tween(flying, P::Translation, total, constant({0, 0, 0}), constant({3, 0, 0}));
  const E u = s.b.param(0), v = s.b.param(1);
  s.surface(0, u, v, u * v * s.b.time());
  const auto label = s.path(0, unit_square());
  styled(s, label);
  s.tween(label, P::Translation, total, constant({0, 0, 0}), constant({1, 0, 0}));
  const auto card = s.group(0, S::Embedding::PlanarInWorld);
  s.tween(card, P::Translation, total, constant({0, 0, 0}), constant({0, 2, 0}));
  const auto text = s.path(card, unit_square());
  styled(s, text);
  const auto crossing = s.path(card, unit_square());
  styled(s, crossing);
  s.tween(flying, P::BaseColor, span(4, 2), constant({0, 0, 0}), constant({1, 1, 1}));
  s.tween(flying, P::Opacity, span(8, 2), constant({1}), constant({0}));
  s.tween(crossing, P::Translation, span(12, 2), constant({0, 0, 0}), constant({1, 0, 0}));
  s.tween(text, P::Opacity, span(16, 2), constant({1}), constant({0.5}));
  span.finish(24);
  const auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("openings", *built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  EXPECT_EQ(opened_apart(o, kEight), (Frames{4, 5, 8, 9, 12, 13, 16, 17}));
  EXPECT_EQ(opened_apart(o, {}), Frames{}) << "one step stands at the opening";
  // The steps run there are those that what is read needs: of these nodes, none of the camera's or the label's.
  std::vector<std::uint32_t> run;
  o->impl().varies->opening_steps(0, run);
  for (const std::uint32_t k : run) {
    const std::uint32_t node = o->impl().e->order[k].node;
    EXPECT_TRUE(node != cam && node != label) << node;
  }
  // The frames before and after it, and in whatever order: the same description, by its digest.
  Worker forth(o), back(o);
  std::vector<Hash> digests;
  for (std::int64_t f = 0; f < 24; ++f) digests.push_back(described(forth, f, kEight)->digest);
  for (std::int64_t f = 23; f >= 0; --f) EXPECT_EQ(described(back, f, kEight)->digest, digests[std::size_t(f)]) << f;
}

TEST(SceneOpening, WhatIsInThe3DPassIsTheSameUnderAnyShutter) {
  // A surface that fades in from nothing at frame 3 and out by frame 9, beside one that never moves, and a card that comes
  // up at a moment within frame 5: which of them a frame has is asked before its shutter is chosen.
  Package s;
  Spans span{s, {}};
  const auto cam = s.camera();
  s.base(cam, P::Translation, constant({0, 0, 9}));
  const auto fading = s.mesh(0);
  s.base(fading, P::Opacity, constant({0}));
  s.tween(fading, P::Opacity, span(3, 2), constant({0}), constant({1}));
  s.tween(fading, P::Opacity, span(7, 2), constant({1}), constant({0}));
  const auto card = s.group(0, S::Embedding::PlanarInWorld);
  s.base(card, P::Visible, expr({select(lt(s.b.constant(5.01 / 60), s.b.time()), s.b.constant(1), s.b.constant(0)).id}));
  styled(s, s.path(card, unit_square()));
  span.finish(12);
  const auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("in and out", *built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  Worker one(o), eight(o);
  for (std::int64_t f = 0; f < 12; ++f) {
    const auto a = described(one, f, {}), b = described(eight, f, kEight);
    EXPECT_EQ(a->scene3->draw_count, f > 3 && f < 9 ? 1u : 0u) << f;
    EXPECT_EQ(b->scene3->draw_count, a->scene3->draw_count) << f;
    EXPECT_EQ(a->scene3->cards.size(), f > 5 ? 1u : 0u) << f;
    EXPECT_EQ(b->scene3->cards.size(), a->scene3->cards.size()) << f;
  }
}

TEST(SceneOpening, FramesThatOpenDifferentlyAreNoRun) {
  // A card that comes up over frame 5, hidden as it opens and shown at each of its steps: frame 5 is no run with those
  // before it or after it, by either way of asking.
  Package s;
  Spans span{s, {}};
  const auto cam = s.camera();
  s.base(cam, P::Translation, constant({0, 0, 9}));
  s.mesh(0);
  const auto card = s.group(0, S::Embedding::PlanarInWorld);
  s.tween(card, P::Visible, span(5, 1), constant({0}), constant({1}));
  styled(s, s.path(card, unit_square()));
  const auto blink = s.path(0, unit_square());  // as a frame starts: from frame 8 on
  styled(s, blink);
  s.tween(blink, P::Visible, span(8, 0), constant({0}), constant({1}));
  span.finish(12);
  const auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("opens apart", *built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  Worker w(o);
  EXPECT_EQ(opened_apart(o, kEight), Frames{5});
  EXPECT_EQ(described(w, 5, kEight)->scene3->cards.size(), 0u);
  EXPECT_EQ(described(w, 6, kEight)->scene3->cards.size(), 1u);
  for (const eval::Shutter& shutter : {eval::Shutter{}, kEight, eval::Shutter{8, 360}}) {
    std::vector<std::int64_t> starts;
    for (const OpenedScene::Run& r : o->runs(0, 12, shutter)) starts.push_back(r.first);
    EXPECT_EQ(starts, (Frames{0, 5, 6, 8}));
    for (std::int64_t f = 1; f < 12; ++f) {
      const bool holds = o->holds_between(f - 1, f, shutter);
      EXPECT_EQ(std::ranges::count(starts, f), holds ? 0 : 1) << "frame " << f << " at " << shutter.steps << " steps";
      if (holds) EXPECT_EQ(described(w, f - 1, shutter)->digest, described(w, f, shutter)->digest) << f;
    }
  }
}

TEST(SceneOpening, OneStepMayStandAtTheMiddle) {
  // What an odd shutter's middle step shows, and what a frame has once as it is at the frame's start all the same.
  Package s;
  Spans span{s, {}};
  const auto total = span(0, 12);
  s.tween(s.camera(), P::Translation, total, constant({0, 0, 9}), constant({3, 1, 8}));
  s.light();
  const auto flying = s.mesh(0);
  s.tween(flying, P::Translation, total, constant({0, 0, 0}), constant({3, 0, 0}));
  s.tween(flying, P::BaseColor, total, constant({0, 0, 0}), constant({1, 1, 1}));
  span.finish(12);
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  Worker w(o);
  EXPECT_EQ(eval::Shutter{}.at_middle(), eval::Shutter{}) << "a sharp frame shows its start";
  EXPECT_FALSE((eval::Shutter{8, 180, true}.fault().empty()));
  for (const eval::Shutter shutter : {eval::Shutter{3, 180}, eval::Shutter{3, 360}}) {
    const auto three = described(w, 5, shutter), one = described(w, 5, shutter.at_middle()), start = described(w, 5, {});
    ASSERT_TRUE(three && one && start);
    const auto draw = [](const FrameDescription& d) -> const Draw3& { return d.scene3->runs.at(0).run->draws[0]; };
    ASSERT_EQ(draw(*one).model.size(), 1u);
    EXPECT_EQ(draw(*one).model[0], draw(*three).model[1]);
    EXPECT_FALSE(draw(*one).model[0] == draw(*start).model[0]);
    ASSERT_EQ(one->view->steps.size(), 1u);
    const auto &at = one->view->steps[0].view_from_world, &middle = three->view->steps[1].view_from_world;  // each from its own origin
    for (std::size_t k = 0; k < 12; ++k) EXPECT_EQ(at[k], middle[k]);
    for (std::size_t k = 0; k < 3; ++k) EXPECT_NEAR(one->scene3->origin[k] - at[12 + k], three->scene3->origin[k] - middle[12 + k], 1e-6);
    EXPECT_EQ(draw(*one).material.base_color, draw(*start).material.base_color);
  }
}

}  // namespace
}  // namespace palladion::scene::test
