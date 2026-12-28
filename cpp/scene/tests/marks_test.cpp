// What lies painted on surfaces (package.fbs SurfaceMark) in a frame's description: where each mark lies on each surface, by the
// moment it was laid at, which surfaces have it, in what order, and that a frame drawn alone says what the film's does.
#include <numbers>
#include <set>

#include "corpus.h"
#include "palladion/scene/cutting.h"
#include "program.h"
#include "table_build.h"

namespace palladion::scene::test {
namespace {

struct Painted : eval::test::Rows {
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
      near(then, {0, -.5, 0}, .06);  // of a frame's way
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
      const auto d = at(o, w, f);
      const Draw3& on = d->scene3->draw(0);
      ASSERT_EQ(on.marks.size(), 1u) << f;
      near(asked(on, 0, {0, 0, 0}), {-.5, 0, 0});
    }
  }
}

// What the package says of how a thing stood goes before the moment. And a play that moves the thing and the mark alike, each by its own
// track, moves the mark once: it lies still on the thing meanwhile, and what moves it alone after that does so from there. Of two things
// one stays: over that one it goes.
TEST(SceneMarks, WhatMovesBothAlikeMovesItOnce) {
  Painted s;
  const auto box = s.thing(0, 2), stays = s.thing(0, 0, 3);
  const auto m = s.mark(0, {box, stays});
  const auto both = s.span(10, 20), own = s.span(40, 10), at_once = s.span(60, 0);
  for (const auto& [n, y, x] : {std::tuple{box, 0., 2.}, {m, 0., 0.}}) s.tween(n, P::Translation, both, constant({x, y, 0}), constant({x + 4, y, 0}));
  s.tween(m, P::Translation, own, constant({4, 0, 0}), constant({4, 1, 0}));
  s.tween(box, P::Translation, at_once, constant({6, 0, 0}), constant({6, 0, 5})), s.tween(m, P::Translation, at_once, constant({4, 1, 0}), constant({4, 1, 5}));
  auto& of = s.of(m);
  const auto said = [&](std::uint32_t on, std::vector<double> way) {
    auto l = std::make_unique<S::LaidOnT>();
    l->on = on, l->way = std::move(way);
    of.laid.push_back(std::move(l));
  };
  said(box, {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0});  // it was at 0 at the line, and at 2 by the time
  const auto taken = [&](std::uint32_t span, std::optional<std::vector<double>> way) {
    auto t = std::make_unique<S::TakenAlongT>();
    t->since = std::make_unique<S::TimeAnchor>(S::TimeAnchorKind::IntervalStart, span), t->until = std::make_unique<S::TimeAnchor>(S::TimeAnchorKind::IntervalEnd, span);
    t->on = {box};
    if (way) t->way = *way;
    else t->by = m;
    of.taken.push_back(std::move(t));
  };
  taken(both, {}), taken(at_once, std::vector<double>{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 5});
  const auto o = s.open(80);
  ASSERT_TRUE(o);
  Worker w(o);
  for (const std::int64_t f : {0, 10, 17, 30, 35, 50, 59, 60, 79}) {
    const auto d = at(o, w, f);
    SCOPED_TRACE(f);
    ASSERT_EQ(d->scene3->draw(0).marks.size(), 1u);
    near(asked(d->scene3->draw(0), 0, {0, 0, 0}), {0, f >= 50 ? -1. : 0., 0}, 1e-6);
  }
  near(asked(at(o, w, 30)->scene3->draw(1), 0, {0, 0, 0}), {-4, 3, 0});
}

// Things are left out with all that they hold, whatever is named beside them.
TEST(SceneMarks, WhatIsLeftOutIsLeftOutWhole) {
  Painted s;
  const auto wall = s.thing(0, 0), group = s.group(), door = s.thing(group, 1);
  const auto m = s.mark(0, {wall, door});
  s.of(m).on->but = {group};
  const auto o = s.open(3);
  ASSERT_TRUE(o);
  Worker w(o);
  const auto d = at(o, w, 1);
  EXPECT_EQ(d->scene3->draw(0).marks.size(), 1u);
  EXPECT_TRUE(d->scene3->draw(1).marks.empty());
}

// Of two with one z index the later in the scene's order is on top, which a paint rank says from its moment on.
TEST(SceneMarks, ARankOrdersThemFromItsMoment) {
  Painted s;
  const auto box = s.thing(0, 0);
  const auto b = s.mark(0, {box}), a = s.mark(0, {box});
  s.base(b, P::PaintRank, constant({3})), s.base(a, P::PaintRank, constant({2})), s.base(b, P::Opacity, constant({.25})), s.base(a, P::Opacity, constant({.75}));
  s.tween(a, P::PaintRank, s.span(10, 0), constant({4}), constant({4}));
  const auto o = s.open(20);
  ASSERT_TRUE(o);
  Worker w(o);
  EXPECT_EQ(at(o, w, 5)->scene3->draw(0).marks.back().mark->opacity, .25f);
  EXPECT_EQ(at(o, w, 15)->scene3->draw(0).marks.back().mark->opacity, .75f);
}

// And the rank of what holds them, where nothing else of the thing or of the marks changes.
TEST(SceneMarks, WhatHoldsThemOrdersThem) {
  Painted s;
  const auto box = s.thing(0, 0), one = s.group(), other = s.group();
  const auto b = s.mark(one, {box}), a = s.mark(other, {box});
  s.base(one, P::PaintRank, constant({3})), s.base(other, P::PaintRank, constant({2})), s.base(b, P::Opacity, constant({.25})), s.base(a, P::Opacity, constant({.75}));
  s.tween(other, P::PaintRank, s.span(10, 0), constant({4}), constant({4}));
  const auto o = s.open(20);
  ASSERT_TRUE(o);
  Worker w(o);
  for (const std::int64_t f : {4, 5, 9, 10, 11, 15}) EXPECT_EQ(at(o, w, f, 3)->scene3->draw(0).marks.back().mark->opacity, f < 10 ? .25f : .75f) << f;
}

// What the rows show and how they look is as the shutter opens, whatever else has the frame look there.
TEST(SceneMarks, RowsLookAsTheShutterOpens) {
  for (const bool other : {false, true}) {
    Painted s;
    const auto box = s.thing(0, 0), beside = s.thing(0, 3);
    const auto t = tracker(s);
    s.base(t, P::Value, constant({0, 0}));
    s.tween(t, P::Value, s.span(0, 40), constant({0, 0}), constant({1, 0}));
    if (other) s.base(beside, P::BaseColor, constant({0, 0, 0})), s.tween(beside, P::BaseColor, s.span(0, 40), constant({0, 0, 0}), constant({1, 1, 1}));
    const auto rows = s.table(3);
    s.formula(rows, "at", {s.b.param(0) * .2, s.b.constant(.1), s.b.constant(0)}, eval::test::Kind::Place);
    s.formula(rows, "there", {read(s, t, C::Property, 0, P::Value)});
    S::CopiesT c;
    c.table = rows, c.place = 0;
    S::NodeKindUnion u;
    u.Set(std::move(c));
    const auto m = s.mark(s.add(std::move(u), 0, "Copies"), {box}, {0, 0, 0}, {.2, .2});
    s.base(m, P::Opacity, expr({s.b.column(s.reads(rows, 1, 0)).id}));
    const auto o = s.open(50);
    ASSERT_TRUE(o);
    Worker w(o);
    float before = -1;
    for (const std::int64_t f : {10, 11, 12, 30}) {
      const auto d = at(o, w, f, 4);
      ASSERT_EQ(d->scene3->draw(0).marks.size(), 3u);
      const float now = d->scene3->draw(0).marks[0].mark->opacity;
      EXPECT_NEAR(now, double(f) / 40, 1e-6) << f;
      EXPECT_NE(now, before);
      before = now;
    }
  }
}

// A coat that is hidden leaves the thing without one, in the film as in the frame alone.
TEST(SceneMarks, OnlyACoatThatShowsIsOne) {
  Painted s;
  const auto box = s.thing(0, 0), m = s.mark(0, {box});
  s.base(m, P::Coat, constant({1}));
  s.base(m, P::Visible, constant({0}));
  s.tween(m, P::Visible, s.span(10, 0), constant({1}), constant({1}));
  const auto o = s.open(20);
  ASSERT_TRUE(o);
  Worker w(o);
  EXPECT_FALSE(at(o, w, 5)->scene3->draw(0).layers);
  EXPECT_TRUE(at(o, w, 15)->scene3->draw(0).layers);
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
    EXPECT_EQ(got.coat_roughens, !sheer);
    EXPECT_EQ((std::array<bool, 3>{got.metals, got.roughens, got.glows}), (std::array<bool, 3>{!sheer, !sheer, !sheer}));
    EXPECT_EQ(got.metalness, 0);
    EXPECT_EQ(got.roughness, .5f);
    EXPECT_EQ(got.coat, .7f);
    EXPECT_TRUE(on.layers);
  }
}

// Once for each row of a table, whose places go along with the thing by themselves or stay as the table has them, below a group that is
// moved within each: each with its own colour and opacity, a later over an earlier, and none for a row that isn't shown.
TEST(SceneMarks, OneForEachRow) {
  using Kind = eval::test::Kind;
  for (const bool along : {true, false}) {
    SCOPED_TRACE(along ? "rows that go along" : "rows that stay");
    Painted s;
    const auto box = s.thing(0, 1), other = s.thing(0, 0, 40);
    s.slide(box, 0, 60, {1, 0, 0}, {7, 0, 2});
    const auto rows = s.table(5);
    const auto row = s.b.param(0) * .2;  // the thing reaches from 0 to 1
    if (along) s.formula(rows, "at", {row + read(s, box, C::World, 12), read(s, box, C::World, 13), read(s, box, C::World, 14)}, Kind::Place);
    else s.formula(rows, "at", {row + 1, s.b.constant(0), s.b.constant(0)}, Kind::Place);
    s.constants(rows, "shown", Kind::Number, 1, {1, 1, 0, 1, 1});
    s.constants(rows, "tint", Kind::Color, 3, {1, 0, 0, 0, 1, 0, 0, 0, 1, .5, .5, 0, 0, .5, .5});
    s.constants(rows, "there", Kind::Number, 1, {1, .5, 1, 0, .25});
    S::CopiesT c;
    c.table = rows, c.place = 0, c.shown = 1;
    S::NodeKindUnion u;
    u.Set(std::move(c));
    const auto copies = s.add(std::move(u), 0, "Copies"), in = s.group(copies);
    s.base(in, P::Translation, constant({0, .3, 0}));
    const auto m = s.mark(in, {box, other}, {0, 0, 0}, {.2, .2});
    s.of(m).goes_along = along;
    s.of(m).source.AsThrown()->near = -1, s.of(m).source.AsThrown()->far = 1;
    std::erase_if(s.pkg->composition->nodes[m]->properties, [](const auto& p) { return p->id == P::BaseColor; });
    s.base(m, P::BaseColor, expr({s.b.column(s.reads(rows, 2, 0)).id, s.b.column(s.reads(rows, 2, 1)).id, s.b.column(s.reads(rows, 2, 2)).id}));
    s.base(m, P::Opacity, expr({s.b.column(s.reads(rows, 3, 0)).id}));
    const auto o = s.open(70);
    ASSERT_TRUE(o);
    Worker w(o);
    std::set<ir::Hash> digests;
    for (const std::int64_t f : {0, 31, 59, 65}) {
      SCOPED_TRACE(f);
      const auto d = at(o, w, f, 3);
      digests.insert(d->digest);
      ASSERT_EQ(d->scene3->draw_count, 2u);
      const Draw3& on = d->scene3->draw(0);
      if (f == 65 || !along) EXPECT_TRUE(d->scene3->draw(1).marks.empty()) << "they lie nowhere near it, at any step alike";
      ASSERT_EQ(on.marks.size(), 3u);  // of five one isn't shown and one lets all through
      const int which[] = {0, 1, 4};
      for (std::size_t k = 0; k < 3; ++k) {
        for (std::size_t step = 0; step < 3; ++step) near(asked(on, k, {.2 * which[k], .3, 0}, step), {0, 0, 0}, 1e-6);
        EXPECT_EQ(on.marks[k].mark->opacity, (std::array{1.f, .5f, .25f})[k]);
      }
      EXPECT_EQ(on.marks[1].mark->color, (std::array<float, 3>{0, 1, 0}));
    }
    EXPECT_EQ(digests.size(), 4u);
  }
}

}  // namespace
}  // namespace palladion::scene::test
