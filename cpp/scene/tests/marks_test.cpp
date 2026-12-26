// What lies painted on surfaces (package.fbs SurfaceMark) in a frame's description: where each mark lies on each surface, by the
// moment it was laid at, which surfaces have it, in what order, and that a frame drawn alone says what the film's does.
#include <numbers>
#include <set>

#include "corpus.h"
#include "palladion/scene/cutting.h"
#include "program.h"

namespace palladion::scene::test {
namespace {

struct Painted : Package {
  Spans span{*this, {}};
  Painted() { base(camera(), P::Translation, constant({0, 0, 10})); }
  std::uint32_t thing(std::uint32_t parent, double x, double y = 0, double z = 0) {
    const auto n = mesh(parent);
    pkg->composition->nodes[n]->domain = S::RadiometricDomain::SceneReferred;
    base(n, P::Translation, constant({x, y, z}));
    return n;
  }
  std::uint32_t mark(std::uint32_t parent, std::vector<std::uint32_t> on, std::array<double, 3> at = {0, 0, 0}, std::array<double, 2> size = {0, 0}) {
    S::ThrownT t;
    if (size[0] > 0) t.size = std::make_unique<S::Vec2>(size[0], size[1]);
    S::SurfaceMarkT m;
    m.source.Set(std::move(t));
    if (!on.empty()) m.on = std::make_unique<S::ThingsT>(), m.on->only = std::move(on);
    S::NodeKindUnion k;
    k.Set(std::move(m));
    const auto n = add(std::move(k), parent, "Mark");
    base(n, P::Translation, constant({at[0], at[1], at[2]}));
    base(n, P::BaseColor, constant({1, 0, 0}));
    return n;
  }
  S::SurfaceMarkT& of(std::uint32_t mark) { return *pkg->composition->nodes[mark]->kind.AsSurfaceMark(); }
  void slide(std::uint32_t n, std::int64_t from, std::int64_t length, std::array<double, 3> a, std::array<double, 3> b) {
    tween(n, P::Translation, span(from, length), constant({a[0], a[1], a[2]}), constant({b[0], b[1], b[2]}));
  }
  std::shared_ptr<const OpenedScene> open(std::int64_t frames) {
    span.finish(frames);
    const auto b = build(*this);
    EXPECT_TRUE(b);
    ir::Diagnostics d;
    auto o = b ? OpenedScene::open(b->file, d) : nullptr;
    EXPECT_TRUE(o) << messages(d);
    return o;
  }
};
/// The frame, and that one drawn alone is the same.
std::shared_ptr<const FrameDescription> at(const std::shared_ptr<const OpenedScene>& o, Worker& film, std::int64_t f, std::uint32_t steps = 1) {
  ir::Diagnostics why;
  auto d = film.describe(f, {steps}, why);
  EXPECT_TRUE(d) << messages(why);
  const auto alone = Worker(o).describe(f, {steps}, why);
  EXPECT_TRUE(d && alone && d->digest == alone->digest) << "frame " << f;
  return d;
}
/// Where a point of a draw's own space is in its mark `m`'s.
std::array<double, 3> asked(const Draw3& d, std::size_t m, std::array<double, 3> p, std::size_t step = 0) {
  const auto& all = d.marks.at(m).into;
  const CutterPlace& to = all.at(all.size() == 1 ? 0 : step);
  std::array<double, 3> out{};
  for (std::size_t r = 0; r < 3; ++r) out[r] = to[r] * p[0] + to[3 + r] * p[1] + to[6 + r] * p[2] + to[9 + r];
  return out;
}
void near(std::array<double, 3> a, std::array<double, 3> b, double within = 1e-9) {
  for (std::size_t k = 0; k < 3; ++k) EXPECT_NEAR(a[k], b[k], within) << k;
}

// Laid at frame 30, when its thing had come half its way: it goes along from there, back through the frames before too. One that
// doesn't stick stays, and its thing passes under it.
TEST(SceneMarks, OneSticksFromTheMomentItWasLaid) {
  for (const bool sticks : {true, false}) {
    Painted s;
    const auto box = s.thing(0, 0);
    s.slide(box, 0, 60, {0, 0, 0}, {6, 0, 0});
    const auto half = s.span(30, 0);
    const auto m = s.mark(0, {box}, {3, .5, 0});
    s.of(m).sticks = sticks;
    s.of(m).laid_at = std::make_unique<S::TimeAnchor>(S::TimeAnchorKind::IntervalStart, half);
    s.slide(m, 70, 10, {3, .5, 0}, {3, .5, 1});
    const auto o = s.open(90);
    ASSERT_TRUE(o);
    Worker w(o);
    std::array<double, 3> then{};
    {
      const auto d = at(o, w, 30);
      ASSERT_EQ(d->scene3->draw(0).marks.size(), 1u);
      then = asked(d->scene3->draw(0), 0, {0, 0, 0});
      EXPECT_NEAR(then[1], -.5, 1e-9);
    }
    for (const std::int64_t f : {0, 12, 45, 65}) {
      const auto d = at(o, w, f);
      const Draw3& on = d->scene3->draw(0);
      if (sticks) near(asked(on, 0, {0, 0, 0}), then);
      else near(asked(on, 0, {0, 0, 0}), {.1 * double(std::min<std::int64_t>(f, 60)) - 3, -.5, 0}, .06);  // of a frame's way
    }
    // Its own animation counts as of now, in both cases.
    EXPECT_NEAR(asked(at(o, w, 89)->scene3->draw(0), 0, {0, 0, 0})[2], -1, 1e-9);
  }
}

// What holds both counts as of now: a group that turns with its mark leaves it where it was, whenever that was laid.
TEST(SceneMarks, WhatHoldsBothMovesBoth) {
  for (const bool sticks : {true, false}) {
    Painted s;
    const auto all = s.group();
    const auto box = s.thing(all, 1);
    s.tween(all, P::Rotation, s.span(0, 40), constant({0, 0, 0, 1}), constant({0, 0, 1, 0}));
    const auto m = s.mark(all, {}, {1.5, 0, 0});  // on every surface of the scene
    s.of(m).sticks = sticks;
    (void)box;
    const auto o = s.open(60);
    ASSERT_TRUE(o);
    Worker w(o);
    for (const std::int64_t f : {0, 17, 59}) {
      const Draw3& on = at(o, w, f)->scene3->draw(0);
      ASSERT_EQ(on.marks.size(), 1u) << f;
      near(asked(on, 0, {0, 0, 0}), {-.5, 0, 0});
    }
  }
}

// One over the seam of two that then part: each keeps its half.
TEST(SceneMarks, ThingsThatPartKeepTheirHalves) {
  Painted s;
  const auto a = s.thing(0, 0), b = s.thing(0, 1), other = s.thing(0, 5);
  s.slide(a, 10, 20, {0, 0, 0}, {-4, 2, 0});
  s.slide(b, 10, 20, {1, 0, 0}, {4, -1, 0});
  s.mark(0, {a, b}, {1, .5, 0}, {1, 1});
  const auto o = s.open(40);
  ASSERT_TRUE(o);
  (void)other;
  Worker w(o);
  for (const std::int64_t f : {0, 20, 39}) {
    const auto d = at(o, w, f);
    near(asked(d->scene3->draw(0), 0, {0, 0, 0}), {-1, -.5, 0});
    near(asked(d->scene3->draw(1), 0, {0, 0, 0}), {0, -.5, 0});
    EXPECT_TRUE(d->scene3->draw(2).marks.empty());
  }
}

// The lowest first: those that multiply and don't stick last, then by their z index, then in the nodes' order. One that is hidden, or
// not there at all, is in no frame; nor is one whose box misses the surface.
TEST(SceneMarks, TheirOrderAndWhichShow) {
  Painted s;
  const auto box = s.thing(0, 0);
  const auto shade = s.mark(0, {box}), low = s.mark(0, {box}), high = s.mark(0, {box}), last = s.mark(0, {box}), hidden = s.mark(0, {box}), clear = s.mark(0, {box});
  const auto far = s.mark(0, {box}, {5, 0, 0}, {1, 1}), beside = s.mark(0, {box}, {1.2, .5, 0}, {1, 1});
  s.pkg->composition->nodes[shade]->blend = S::BlendMode::Multiply, s.of(shade).sticks = false;
  int k = 0;
  for (const auto n : {shade, low, high, last, hidden, clear, far, beside}) s.base(n, P::Opacity, constant({n == clear ? 0 : .1 * ++k}));
  s.base(high, P::ZIndex, constant({2}));
  s.base(hidden, P::Visible, constant({0}));
  const auto o = s.open(5);
  ASSERT_TRUE(o);
  Worker w(o);
  const Draw3 on = at(o, w, 2)->scene3->draw(0);
  std::vector<float> seen;
  for (const DrawMark& m : on.marks) seen.push_back(m.mark->opacity);
  EXPECT_EQ(seen, (std::vector<float>{.2f, .4f, .7f, .3f, .1f}));
  EXPECT_TRUE(on.marks.back().mark->shades);
  EXPECT_FALSE(on.marks[0].mark->shades);
}

// A mark that moves, or a surface under one, is in more than one place in a frame that is open for a while; a colour that changes changes the frame.
TEST(SceneMarks, WhatMovesIsAskedAtEachMomentOfAFrame) {
  Painted s;
  const auto box = s.thing(0, 0), still = s.thing(0, 3);
  const auto m = s.mark(0, {box}), rests = s.mark(0, {still});
  s.of(m).sticks = false;
  s.slide(box, 10, 10, {0, 0, 0}, {5, 0, 0});
  s.tween(rests, P::BaseColor, s.span(30, 10), constant({1, 0, 0}), constant({0, 0, 1}));
  const auto o = s.open(50);
  ASSERT_TRUE(o);
  Worker w(o);
  EXPECT_EQ(at(o, w, 5, 4)->scene3->draw(0).marks[0].into.size(), 1u);
  const auto moving = at(o, w, 15, 4);
  EXPECT_EQ(moving->scene3->draw(0).marks[0].into.size(), 4u);
  EXPECT_EQ(moving->scene3->draw(1).marks[0].into.size(), 1u);
  std::set<ir::Hash> digests;
  for (const std::int64_t f : {5, 25, 33, 36, 45}) digests.insert(at(o, w, f)->digest);
  EXPECT_EQ(digests.size(), 5u) << "a frame is taken for another";
}

// A sheer mark changes what it states and no more; paint all of it, by plain paint's numbers.
TEST(SceneMarks, WhatIsNotStatedIsPlainPaints) {
  for (const bool sheer : {false, true}) {
    Painted s;
    const auto box = s.thing(0, 0);
    const auto m = s.mark(0, {box});
    s.of(m).sheer = sheer;
    s.base(m, P::Coat, constant({.7}));
    const auto o = s.open(3);
    ASSERT_TRUE(o);
    Worker w(o);
    const Draw3 on = at(o, w, 0)->scene3->draw(0);
    const Mark& got = *on.marks.at(0).mark;
    EXPECT_TRUE(got.colors && got.coats);
    EXPECT_EQ((std::array<bool, 3>{got.metals, got.roughens, got.glows}), (std::array<bool, 3>{!sheer, !sheer, !sheer}));
    EXPECT_EQ(got.metalness, 0);
    EXPECT_EQ(got.roughness, .5f);
    EXPECT_EQ(got.coat, .7f);
    EXPECT_TRUE(on.layers);
  }
}

}  // namespace
}  // namespace palladion::scene::test
