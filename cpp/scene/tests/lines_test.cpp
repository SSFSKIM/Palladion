// What a frame says of lines in space and points of light (package.fbs Lines), from a package to its description: what each
// shows and how wide, what its rows are at each step of a shutter, when one frame's is another's, and what is not there at all.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <set>

#include "corpus.h"
#include "palladion/scene/hashes.h"
#include "program.h"
#include "table_build.h"

namespace palladion::scene::test {
namespace {

using eval::test::Kind;
using eval::test::kStep;

std::shared_ptr<const OpenedScene> open(const std::unique_ptr<Built>& b) {
  if (!b) return nullptr;
  ir::Diagnostics d;
  auto o = OpenedScene::open(b->file, d, {});
  EXPECT_TRUE(o) << messages(d);
  return o;
}
std::shared_ptr<const FrameDescription> described(Worker& w, std::int64_t frame, std::uint32_t steps = 1) {
  ir::Diagnostics d;
  auto out = w.describe(frame, {steps}, d);
  EXPECT_TRUE(out) << "frame " << frame << ": " << messages(d);
  return out;
}
/// The frame that shows `sample` of a table.
std::int64_t at_sample(const OpenedScene& o, double sample) { return o.impl().e->grid.frame_at(std::int64_t(sample * double(kStep)) + 1); }

/// One line of light through a table of three rows, whose places are the same at all times.
struct Thread : eval::test::Rows {
  std::uint32_t table, line;
  Thread() {
    base(camera(), P::Translation, constant({0, 0, 9}));
    table = Rows::table(3);
    constants(table, "at", Kind::Place, 3, {1000, 0, 0, 1001, 0, 0, 1002, 1, 0});  // 0
    line = lines(table, 0);
    base(line, P::Emission, constant({4, 2, 1}));
    base(line, P::StrokeWidth, constant({.02}));
  }
  S::LinesT& of() { return of_lines(line); }
  /// In place of what the line had of it.
  void now(P id, const std::vector<double>& values) {
    std::erase_if(pkg->composition->nodes[line]->properties, [&](const auto& p) { return p->id == id; });
    base(line, id, constant(values));
  }
};

TEST(SceneLines, EachSaysWhatItShows) {
  Thread s;
  s.constants(s.table, "tint", Kind::Color, 4, std::vector<float>(12, .5f));            // 1
  s.constants(s.table, "wide", Kind::Number, 1, {1, 2, 3});                             // 2
  s.formula(s.table, "way", {s.b.param(0), s.b.param(0), s.b.constant(0)}, Kind::Place);  // 3
  s.base(s.line, P::Translation, constant({1, 2, 3}));
  s.base(s.line, P::Opacity, constant({.5}));
  s.base(s.line, P::StrokeOpacity, constant({.25}));  // of what is drawn alone
  s.base(s.line, P::TrimEnd, constant({.75}));
  s.base(s.line, P::MotionBlur, constant({.5}));
  s.of().width = 2, s.of().most_smear = 3, s.of().closed = true, s.of().cap = S::LineCap::Butt;
  const auto drawn = s.lines(s.table, 3);
  s.pkg->composition->nodes[drawn]->domain = S::RadiometricDomain::DisplayReferred;
  s.of_lines(drawn).color = 1, s.of_lines(drawn).dots = true, s.of_lines(drawn).width_in = S::LineWidth::Space;
  s.base(drawn, P::StrokeColor, constant({.5, 1, 0}));
  s.base(drawn, P::StrokeOpacity, constant({.5}));
  s.base(drawn, P::Opacity, constant({.5}));
  s.base(drawn, P::StrokeWidth, constant({.1}));
  const auto built = build(s);
  const auto o = open(built);
  ASSERT_TRUE(o);
  expect_same("still lines", *built);
  Worker w(o);
  const auto d = described(w, 1, 4);
  ASSERT_TRUE(d);
  const auto& got = d->scene3->lines;
  ASSERT_EQ(got.size(), 2u);
  const Lines& a = got[0];
  EXPECT_EQ(a.domain, S::RadiometricDomain::SceneReferred);
  EXPECT_EQ(a.color, (Vec3{4, 2, 1}));
  EXPECT_FLOAT_EQ(a.opacity, .5f);
  EXPECT_FLOAT_EQ(a.width, .02f);
  EXPECT_FLOAT_EQ(a.most_smear, 3.f);
  EXPECT_FLOAT_EQ(a.blur, .5f);
  EXPECT_TRUE(a.closed && a.covers && !a.dots && !a.in_space);
  EXPECT_EQ(a.cap, S::LineCap::Butt);
  EXPECT_EQ(a.rows, 3u);
  ASSERT_EQ(a.pose.size(), 1u) << "what stands still is said once";
  EXPECT_EQ(a.pose[0].at, (Vec3d{1, 2, 3}));
  EXPECT_EQ(a.part, std::vector<Vec2>{(Vec2{0, .75f})});
  // The rows' places are counted from near the middle of what the column holds; a column that is none is said to be none.
  EXPECT_EQ(a.origin, (Vec3d{1024, 0, 0}));
  ASSERT_TRUE(a.places && a.looks);
  EXPECT_EQ(a.places->steps, 1u);
  EXPECT_EQ(a.values[Lines::Place], 0u);
  EXPECT_EQ(a.values[Lines::Width], 0u) << "the first of its looks";
  for (const int none : {Lines::Shown, Lines::Start, Lines::End, Lines::Line, Lines::Color, Lines::Light, Lines::Along}) EXPECT_EQ(a.values[std::size_t(none)], Lines::kNone) << none;
  EXPECT_EQ(a.color_width, 0);

  const Lines& b = got[1];
  EXPECT_EQ(b.domain, S::RadiometricDomain::DisplayReferred);
  EXPECT_NEAR(b.color[0], .2140411, 1e-6) << "what is drawn, decoded";
  EXPECT_EQ(b.color[1], 1);
  EXPECT_EQ(b.color[2], 0);
  EXPECT_FLOAT_EQ(b.opacity, .25f);
  EXPECT_TRUE(b.dots && b.in_space);
  EXPECT_EQ(b.origin, Vec3d{}) << "a formula's are as they are worked out";
  EXPECT_EQ(b.color_width, 4);
  EXPECT_TRUE(b.color_encoded);
  EXPECT_EQ(d->scene3->draw_count, 0u);
  EXPECT_NE(d->scene3->hash, Hash{});
}

/// Strands of three points each, two of them, that grow out of something, beside the thread; with a lamp that is not theirs.
struct Coat : Thread {
  std::uint32_t rows, coat;
  Coat() {
    rows = Rows::table(6);
    constants(rows, "at", Kind::Place, 3, {0, 0, 0, 0, 0, 1, 0, 0, 2, 1, 0, 0, 1, 0, 1, 1, 0, 2});  // 0
    constants(rows, "tint", Kind::Color, 3, std::vector<float>(18, .5f));                          // 1
    constants(rows, "wide", Kind::Number, 1, {1, .5, 0, 1, .5, 0});                               // 2
    constants(rows, "out", Kind::Place, 3, {0, 0, .1f, 0, 0, 0, 0, 0, 0, 0, 0, .2f, 0, 0, 0, 0, 0, 0});  // 3
    coat = lines(rows, 0);
    S::LinesT& l = of_lines(coat);
    l.strand = 3, l.width_in = S::LineWidth::Space, l.color = 1, l.width = 2, l.ground = 3, l.scale_tilt = .05, l.casts_shadows = true;
    base(coat, P::BaseColor, constant({.4, .2, .1}));
    base(coat, P::StrokeWidth, constant({.01}));
  }
};

TEST(SceneLines, StrandsHaveALookAndTheScenesLight) {
  Coat s;
  s.light();
  const auto rim = s.light();
  auto things = std::make_unique<S::ThingsT>();
  things->only = {s.line};
  s.pkg->composition->nodes[rim]->kind.AsLight()->lights = std::move(things);
  s.base(s.coat, P::Specular, constant({.75}));
  s.base(s.coat, P::Opacity, constant({.5}));
  Spans span{s, {}};
  s.tween(s.coat, P::Roughness, span(0, 16), constant({.2}), constant({.6}));
  s.tween(s.coat, P::Translation, span(0, 16), constant({0, 0, 0}), constant({8, 0, 0}));
  s.tween(s.coat, P::TrimEnd, span(0, 16), constant({0}), constant({1}));
  span.finish(32);
  const auto built = build(s);
  const auto o = open(built);
  ASSERT_TRUE(o);
  expect_same("strands whose look changes as they grow and go", *built);
  Worker w(o);
  const auto d = described(w, 8, 4), first = described(w, 0), last = described(w, 20);
  ASSERT_TRUE(d && first && last);
  EXPECT_EQ(messages(validate_description(*d, 4)), "");
  ASSERT_EQ(d->scene3->lines.size(), 2u);
  const Lines &a = d->scene3->lines[0], &b = d->scene3->lines[1];
  EXPECT_EQ(a.strand, 0u);
  EXPECT_EQ(a.lamps, 0u);
  EXPECT_EQ(a.base_color, Vec3{});
  EXPECT_EQ(b.strand, 3u);
  EXPECT_EQ(b.rows, 6u);
  EXPECT_EQ(b.domain, S::RadiometricDomain::SceneReferred);
  EXPECT_EQ(b.base_color, (Vec3{.4f, .2f, .1f}));
  EXPECT_EQ(b.color, Vec3{});
  EXPECT_NEAR(b.roughness, .4, 1e-6) << "as the frame opens, whatever its shutter";
  EXPECT_FLOAT_EQ(b.specular, .75f);
  EXPECT_FLOAT_EQ(b.scale_tilt, .05f);
  EXPECT_TRUE(b.casts_shadows && b.covers && b.in_space);
  EXPECT_FLOAT_EQ(b.opacity, .5f);
  EXPECT_FLOAT_EQ(b.width, .01f);
  EXPECT_EQ(b.lamps & 3, 1u) << "the second lights the thread alone";
  EXPECT_EQ(b.color_width, 3);
  EXPECT_TRUE(b.color_encoded);
  EXPECT_EQ(b.values[Lines::Width], 0u);
  EXPECT_EQ(b.values[Lines::Color], 1u);
  EXPECT_EQ(b.values[Lines::Ground], 2u) << "the last of its looks";
  ASSERT_TRUE(b.looks);
  EXPECT_EQ(b.looks->steps, 1u);
  EXPECT_EQ(b.looks->ask->plan.wanted.size(), 3u);
  EXPECT_EQ(b.pose.size(), 4u);
  EXPECT_EQ(b.part.size(), 4u);
  EXPECT_NEAR(first->scene3->lines[1].roughness, .2, 1e-6);
  EXPECT_NEAR(last->scene3->lines[1].roughness, .6, 1e-6);
  EXPECT_EQ(described(w, 24)->scene3->hash, last->scene3->hash) << "nothing moves";
}

TEST(SceneLines, StrandsThatChangeInTheirLookAloneAreAnotherFrameEach) {
  Coat s;
  s.base(s.coat, P::Roughness, constant({.2}));
  Spans span{s, {}};
  s.tween(s.coat, P::Roughness, span(4, 8), constant({.2}), constant({.6}));
  s.tween(s.coat, P::BaseColor, span(12, 8), constant({.4, .2, .1}), constant({0, 0, 0}));
  span.finish(32);
  const auto built = build(s);
  const auto o = open(built);
  ASSERT_TRUE(o);
  expect_same("strands that turn rough and then black", *built);
  Worker w(o);
  std::vector<Hash> h;
  for (std::int64_t f = 0; f < 32; ++f) h.push_back(described(w, f)->scene3->hash);
  EXPECT_EQ(std::set<Hash>(h.begin(), h.begin() + 5).size(), 1u);
  EXPECT_EQ(std::set<Hash>(h.begin() + 4, h.begin() + 21).size(), 17u);
  EXPECT_EQ(std::set<Hash>(h.begin() + 20, h.end()).size(), 1u);
  EXPECT_EQ(moving_steps(*described(w, 8, 4)), 1u) << "none of it moves within a shutter";
  EXPECT_EQ(described(w, 30)->scene3->lines.size(), 2u) << "black ones hide what is behind them";
}

TEST(SceneLines, StrandsThatAreNoneAreFound) {
  Coat s;
  const auto o = open(build(s));
  ASSERT_TRUE(o);
  Worker w(o);
  const auto d = described(w, 0);
  ASSERT_TRUE(d);
  const auto said = [&](std::size_t of, auto&& change) {
    FrameDescription x = *d;
    auto scene = std::make_shared<Scene3>(*x.scene3);
    change(scene->lines[of]);
    scene->hash = scene3_hash(*scene);
    x.scene3 = scene;
    return messages(validate_description(x, 1));
  };
  EXPECT_NE(said(0, [](Lines& l) { l.roughness = .5f; }).find("what strands alone have"), std::string::npos);
  EXPECT_NE(said(1, [](Lines& l) { l.strand = 4; }).find("no whole number of strands"), std::string::npos);
  EXPECT_NE(said(1, [](Lines& l) { l.dots = true; }).find("strands cover"), std::string::npos);
  EXPECT_NE(said(1, [](Lines& l) { l.base_color[1] = -1; }).find("is no colour"), std::string::npos);
  EXPECT_NE(said(1, [](Lines& l) { l.specular = -1; }).find("specular"), std::string::npos);
  EXPECT_NE(said(1, [](Lines& l) { l.scale_tilt = 2; }).find("scale_tilt"), std::string::npos);
}

TEST(SceneLines, WhatShowsNothingIsNotThere) {
  const auto count = [](auto&& change) {
    Thread s;
    change(s);
    const auto o = open(build(s));
    if (!o) return std::size_t(99);
    Worker w(o);
    const auto d = described(w, 0);
    return d ? d->scene3->lines.size() : std::size_t(99);
  };
  EXPECT_EQ(count([](Thread&) {}), 1u);
  EXPECT_EQ(count([](Thread& s) { s.base(s.line, P::Visible, constant({0})); }), 0u);
  EXPECT_EQ(count([](Thread& s) { s.base(s.line, P::Opacity, constant({0})); }), 0u);
  EXPECT_EQ(count([](Thread& s) { s.now(P::StrokeWidth, {0}); }), 0u);
  EXPECT_EQ(count([](Thread& s) { s.base(s.line, P::StrokeScale, constant({0})); }), 0u);
  EXPECT_EQ(count([](Thread& s) { s.base(s.line, P::StrokeOpacity, constant({0})); }), 1u) << "which is a drawing's";
  EXPECT_EQ(count([](Thread& s) {
              s.base(s.line, P::StrokeOpacity, constant({0}));
              s.pkg->composition->nodes[s.line]->domain = S::RadiometricDomain::DisplayReferred;
            }),
            0u);
  const auto dark = [](Thread& s) { s.now(P::Emission, {0, 0, 0}); };
  EXPECT_EQ(count(dark), 1u) << "a black thread hides what is behind it";
  EXPECT_EQ(count([&](Thread& s) { dark(s), s.of().covers = false; }), 0u) << "one that only adds adds nothing";
}

TEST(SceneLines, AGlowIsSaidWhereItGivesSomething) {
  const auto shown = [](auto&& change) {
    Thread s;
    s.of().glow = S::LineGlow::Own;
    s.base(s.line, P::GlowSize, constant({.5}));
    s.base(s.line, P::GlowStrength, constant({2}));
    change(s);
    Worker w(open(build(s)));
    return described(w, 0)->scene3->lines;
  };
  const auto dark = [](Thread& s) { s.now(P::Emission, {0, 0, 0}); };
  const auto state = [](Thread& s) { s.of().glow = S::LineGlow::Stated, s.now(P::GlowColor, {3, .5, -1}); };
  const auto draw = [](Thread& s) { s.pkg->composition->nodes[s.line]->domain = S::RadiometricDomain::DisplayReferred; };
  const auto none = [](const Lines& l) { return l.glow == S::LineGlow::None && l.glow_color == Vec3{} && l.glow_size == 0 && l.glow_strength == 0; };

  auto got = shown([](Thread&) {});
  ASSERT_EQ(got.size(), 1u);
  EXPECT_EQ(got[0].glow, S::LineGlow::Own);
  EXPECT_FLOAT_EQ(got[0].glow_size, .5f);
  EXPECT_FLOAT_EQ(got[0].glow_strength, 2.f);
  EXPECT_EQ(got[0].glow_color, Vec3{}) << "its own is the line's";
  EXPECT_EQ(shown([](Thread& s) { s.base(s.line, P::StrokeScale, constant({3})); })[0].glow_size, .5f) << "no stroke scale makes a glow larger";

  got = shown(state);
  EXPECT_EQ(got[0].glow, S::LineGlow::Stated);
  EXPECT_EQ(got[0].glow_color, (Vec3{3, .5f, 0})) << "of a line that is light, a light";
  got = shown([&](Thread& s) { state(s), draw(s), s.now(P::GlowColor, {.5, 1, 0}); });
  EXPECT_NEAR(got[0].glow_color[0], .2140411, 1e-6) << "of a drawing, what is shown, decoded";
  EXPECT_EQ(got[0].glow_color[1], 1);

  // What gives nothing isn't there, and the line is what it was.
  EXPECT_TRUE(none(shown([](Thread& s) { s.of().glow = S::LineGlow::None; })[0]));
  EXPECT_TRUE(none(shown([](Thread& s) { s.now(P::GlowStrength, {0}); })[0]));
  EXPECT_TRUE(none(shown([](Thread& s) { s.now(P::GlowSize, {-1}); })[0]));
  EXPECT_TRUE(none(shown(dark)[0])) << "a dark line's own glow is dark";
  EXPECT_TRUE(none(shown([&](Thread& s) { state(s), s.now(P::GlowColor, {0, 0, 0}); })[0]));

  // A line that adds nothing itself is there for its glow, and one that isn't seen has none.
  got = shown([&](Thread& s) { state(s), dark(s), s.of().covers = false; });
  ASSERT_EQ(got.size(), 1u);
  EXPECT_EQ(got[0].glow, S::LineGlow::Stated);
  EXPECT_EQ(shown([&](Thread& s) { dark(s), s.of().covers = false; }).size(), 0u);
  EXPECT_EQ(shown([&](Thread& s) { state(s), s.now(P::Opacity, {0}); }).size(), 0u);
  // One that is asked for alone has its line's colour and hides nothing; without it nothing is there.
  const auto alone = [](Thread& s) { s.of().glow = S::LineGlow::Alone; };
  const Vec3 colour = shown([](Thread&) {})[0].color;
  got = shown(alone);
  EXPECT_EQ(got[0].glow, S::LineGlow::Alone);
  EXPECT_EQ(got[0].color, colour);
  EXPECT_FALSE(got[0].covers);
  EXPECT_EQ(shown([&](Thread& s) { alone(s), s.now(P::GlowStrength, {0}); }).size(), 0u);
  EXPECT_EQ(shown([&](Thread& s) { state(s), s.now(P::StrokeWidth, {0}); }).size(), 0u);
}

TEST(SceneLines, AGlowRoundADrawingHasTheScenesLook) {
  Thread s;
  s.pkg->composition->nodes[s.line]->domain = S::RadiometricDomain::DisplayReferred;
  s.pkg->composition->look = S::Look::Vivid;
  s.of().glow = S::LineGlow::Own;
  s.base(s.line, P::StrokeColor, constant({1, .5, 0}));
  s.base(s.line, P::GlowSize, constant({.5})), s.base(s.line, P::GlowStrength, constant({2}));
  Worker w(open(build(s)));
  const auto d = described(w, 0);
  ASSERT_TRUE(d);
  ASSERT_EQ(d->scene3->lines.size(), 1u);
  EXPECT_EQ(d->scene3->air_look, S::Look::Vivid);
  EXPECT_EQ(d->view->look, S::Look::Vivid);
  EXPECT_FALSE(validate_description(*d, 1).has_errors());
}

TEST(SceneLines, AGlowPastAllNumbersIsRefused) {
  for (const P of : {P::GlowSize, P::GlowStrength}) {
    Thread s;
    s.of().glow = S::LineGlow::Own;
    s.base(s.line, P::GlowSize, constant({.5})), s.base(s.line, P::GlowStrength, constant({2}));
    s.now(of, {1e50});
    Worker w(open(build(s)));
    ir::Diagnostics d;
    EXPECT_FALSE(w.describe(0, {1}, d));
    ASSERT_FALSE(d.items().empty());
    EXPECT_EQ(d.items()[0].code->code, "SNAPSHOT_INVALID");
  }
}

TEST(SceneLines, AWidthIsScaledByAllAboveIt) {
  Thread s;
  const auto g = s.group();
  s.base(g, P::StrokeScale, constant({3}));
  s.base(g, P::Scale, constant({5, 5, 5}));  // which a width of the frame has nothing of
  const auto below = s.lines(s.table, 0, g);
  s.base(below, P::StrokeWidth, constant({.02}));
  s.base(below, P::StrokeScale, constant({2}));
  const auto o = open(build(s));
  ASSERT_TRUE(o);
  Worker w(o);
  const auto d = described(w, 0);
  ASSERT_EQ(d->scene3->lines.size(), 2u);
  EXPECT_FLOAT_EQ(d->scene3->lines[1].width, .12f);
}

TEST(SceneLines, AFrameIsAnotherWhereItsRowsAre) {
  // Places and widths by samples, four of each: the first are asked for at every step of a shutter, the others once.
  Thread s;
  const auto t = s.Rows::table(2);
  s.column(t, "at", Kind::Place, 3, S::ColumnSource::Sampled);
  s.column(t, "wide", Kind::Number, 1, S::ColumnSource::Sampled);
  for (int k = 0; k < 4; ++k) s.samples(t, {{1000. + k, 0, 0, 1001, double(k), 0}, {1. + k, 1}});
  s.of().table = t, s.of().width = 1;
  const auto built = build(s);
  const auto o = open(built);
  ASSERT_TRUE(o);
  Worker w(o);
  const std::int64_t moving = at_sample(*o, 1.2), after = at_sample(*o, 3) + 1;
  const auto x = described(w, moving), y = described(w, moving + 1), z = described(w, after), zz = described(w, after + 5);
  ASSERT_TRUE(x && y && z && zz);
  EXPECT_NE(x->scene3->hash, y->scene3->hash);
  EXPECT_NE(x->digest, y->digest);
  EXPECT_EQ(z->scene3->hash, zz->scene3->hash) << "the table is past its last sample";
  const auto open_shutter = described(w, moving, 4), still = described(w, after, 4);
  const Lines& l = open_shutter->scene3->lines[0];
  EXPECT_EQ(l.places->steps, 4u);
  EXPECT_EQ(l.looks->steps, 1u);
  EXPECT_EQ(l.pose.size(), 1u);
  EXPECT_EQ(moving_steps(*open_shutter), 4u) << "its rows alone move, and the frame has steps";
  for (std::uint32_t k = 1; k < 4; ++k) EXPECT_GT(l.places->moment(k, t).share, l.places->moment(k - 1, t).share);
  EXPECT_EQ(l.looks->moment(0, t).share, x->scene3->lines[0].places->moment(0, t).share) << "at the instant that the frame opens";
  EXPECT_EQ(still->scene3->lines[0].places->steps, 1u);
  EXPECT_EQ(moving_steps(*still), 1u);
  const auto runs = o->runs(0, after + 8, {});
  EXPECT_GE(runs.back().length, 8) << "the frames in which nothing moves are one";
  for (const auto& r : runs)
    if (r.first + r.length <= after - 1) EXPECT_EQ(r.length, 1) << r.first;
  expect_same("lines that move by their table", *built);
}

TEST(SceneLines, WhereATableStandsIsFollowedToItsLines) {
  // Held for 6 frames, taken from its first sample to its last over 12, and held again: the lines move with it, whether it is
  // their own table or one that a formula of theirs reads, which comes after them among the nodes.
  for (const bool other : {false, true}) {
    Thread s;
    const auto moved = s.Rows::table(3);
    s.column(moved, "at", Kind::Place, 3, S::ColumnSource::Sampled);
    for (int k = 0; k < 4; ++k) s.samples(moved, {{0, 0, 0, 1, double(k), 0, 2, 0, 0}});
    if (other)
      s.formula(s.table, "beside", {s.b.param(0), s.b.column(s.reads(moved, 0, 1), s.b.param(0)), s.b.constant(0)}, Kind::Place), s.of().place = 1;
    else
      s.of().table = moved;
    s.along(moved, s.b.constant(0));
    Spans span{s, {}};
    s.tween(moved, P::SampleTime, span(6, 12), constant({0}), constant({3. / 24}));
    span.finish(30);
    const auto built = build(s);
    const auto o = open(built);
    ASSERT_TRUE(o);
    Worker w(o);
    std::vector<ir::Hash> h;
    for (std::int64_t f = 0; f < 30; ++f) h.push_back(described(w, f)->scene3->hash);
    EXPECT_EQ(std::set<ir::Hash>(h.begin(), h.begin() + 7).size(), 1u) << other;
    EXPECT_EQ(std::set<ir::Hash>(h.begin() + 6, h.begin() + 18).size(), 12u) << other;
    EXPECT_EQ(std::set<ir::Hash>(h.begin() + 18, h.end()).size(), 1u) << other;
    EXPECT_EQ(described(w, 10, 4)->scene3->lines[0].places->steps, 4u) << "each step of a shutter at its own moment";
    expect_same("lines of a table taken along its samples", *built);
  }
}

TEST(SceneLines, RowsThatComeAndGoMakeAnother) {
  // The same places and the same column of who is there; other rows of the table there.
  Thread s;
  s.column(s.table, "seen", Kind::Number, 1, S::ColumnSource::Sampled);  // 1
  const std::vector<std::uint32_t> first{0, 1}, then{1, 2};
  for (const auto* there : {&first, &first, &then, &then, &then}) s.samples(s.table, {{1, 1}}, 1, there);
  const auto built = build(s);
  const auto o = open(built);
  ASSERT_TRUE(o);
  Worker w(o);
  const auto hash = [&](double sample) { return described(w, at_sample(*o, sample))->scene3->hash; };
  EXPECT_NE(hash(.5), hash(2.5));
  EXPECT_EQ(hash(2.5), hash(3.5)) << "the same rows are there, and a value that no one asks for is none of the frame's";
  expect_same("lines whose rows come and go", *built);
}

TEST(SceneLines, WhatMovesWithinAShutterHasItsSteps) {
  Thread s;
  Spans span{s, {}};
  s.tween(s.line, P::Translation, span(0, 8), constant({0, 0, 0}), constant({8, 0, 0}));
  s.tween(s.line, P::TrimEnd, span(12, 8), constant({0}), constant({1}));
  s.tween(s.line, P::Opacity, span(24, 4), constant({1}), constant({0}));
  span.finish(32);
  const auto built = build(s);
  const auto o = open(built);
  ASSERT_TRUE(o);
  Worker w(o);
  const auto flies = described(w, 2, 4), grows = described(w, 14, 4);
  ASSERT_EQ(flies->scene3->lines.size(), 1u);
  const Lines &f = flies->scene3->lines[0], &g = grows->scene3->lines[0];
  ASSERT_EQ(f.pose.size(), 4u);
  EXPECT_EQ(f.part.size(), 1u);
  EXPECT_EQ(f.places->steps, 1u);
  for (std::size_t k = 1; k < 4; ++k) EXPECT_GT(f.pose[k].at[0], f.pose[k - 1].at[0]);
  EXPECT_EQ(g.pose.size(), 1u);
  ASSERT_EQ(g.part.size(), 4u);
  for (std::size_t k = 1; k < 4; ++k) EXPECT_GT(g.part[k][1], g.part[k - 1][1]);
  EXPECT_EQ(moving_steps(*flies), 4u);
  EXPECT_EQ(moving_steps(*grows), 4u);
  EXPECT_EQ(described(w, 22, 4)->digest, described(w, 23, 4)->digest) << "nothing moves";
  EXPECT_LT(described(w, 26)->scene3->lines[0].opacity, 1);
  EXPECT_TRUE(described(w, 30)->scene3->lines.empty());
  expect_same("lines that fly, grow and fade", *built);
}

TEST(SceneLines, WhatWorksARowOutIsFollowed) {
  // A formula of the table reads a tracker that runs for a while: until then and after it the frames are one.
  Thread s;
  const auto t = tracker(s);
  Spans span{s, {}};
  s.tween(t, P::Value, span(20, 4), constant({0, 0}), constant({1, 0}));
  span.finish(32);
  s.formula(s.table, "way", {s.b.param(0), read(s, t, C::Property, 0, P::Value) * s.b.param(0), s.b.constant(0)}, Kind::Place);  // 1
  s.of().place = 1;
  const auto o = open(build(s));
  ASSERT_TRUE(o);
  Worker w(o);
  std::vector<Hash> h;
  for (std::int64_t f = 0; f < 32; ++f) h.push_back(described(w, f)->scene3->hash);
  EXPECT_EQ(std::set<Hash>(h.begin(), h.begin() + 20).size(), 1u);
  EXPECT_EQ(std::set<Hash>(h.begin() + 19, h.begin() + 25).size(), 5u);
  EXPECT_EQ(std::set<Hash>(h.begin() + 24, h.end()).size(), 1u);
}

TEST(SceneLines, UnderACopiesItIsThereOnceWithItsCopies) {
  Thread s;
  const auto t = s.Rows::table(2);
  s.constants(t, "at", Kind::Place, 3, {0, 0, 0, 0, 4, 0});
  s.constants(t, "which", Kind::Whole, 1, {0, 1});
  S::CopiesT c;
  c.table = t, c.place = 0, c.which = 1;
  S::NodeKindUnion u;
  u.Set(std::move(c));
  const auto copies = s.add(std::move(u), 0, "Copies");
  s.base(copies, P::Translation, constant({0, 0, 5}));
  s.mesh(copies);
  const auto g = s.group(copies);
  s.base(g, P::Translation, constant({0, 2, 0}));
  const auto line = s.lines(s.table, 0, g);
  s.base(line, P::StrokeWidth, constant({.02}));
  s.base(line, P::Translation, constant({3, 0, 0}));
  const auto built = build(s);
  const auto o = open(built);
  ASSERT_TRUE(o);
  expect_same("a line and a solid, copied", *built);
  Worker w(o);
  const auto d = described(w, 0, 4);
  ASSERT_TRUE(d);
  ASSERT_EQ(d->scene3->lines.size(), 2u);
  ASSERT_EQ(d->scene3->draw_count, 1u);
  EXPECT_FALSE(d->scene3->lines[0].copied) << "which is beside them";
  const Lines& l = d->scene3->lines[1];
  const Draw3& solid3 = d->scene3->draw(0);
  ASSERT_TRUE(l.copied && solid3.copied);
  EXPECT_EQ(l.copied->places->hash, solid3.copied->places->hash) << "one work, by its name, for all that is copied";
  EXPECT_EQ(solid3.copied->child, 0u);
  EXPECT_EQ(l.copied->child, 1u);
  EXPECT_EQ(l.copied->below, std::vector<Mat4>{(Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 3, 2, 0, 1})});
}

TEST(SceneLines, AFramesNameHasAllThatShowsAndNothingElse) {
  // Each field on its own changes the name of the lines.
  Thread s;
  s.constants(s.table, "wide", Kind::Number, 1, {1, 2, 3});
  s.constants(s.table, "tint", Kind::Light, 3, std::vector<float>(9, 1.f));
  s.of().width = 1, s.of().color = 2;
  const auto o = open(build(s));
  ASSERT_TRUE(o);
  Worker w(o);
  const auto d = described(w, 0);
  ASSERT_EQ(d->scene3->lines.size(), 1u);
  const Lines l = d->scene3->lines[0];
  const auto name = [](const Lines& x, S::Look look = S::Look::Film) { return lines_hash({&x, 1}, look); };
  std::set<Hash> names{name(l), name(l, S::Look::Vivid)};
  std::size_t count = 2;
  const auto changes = [&](const char* what, auto&& change) {
    Lines x = l;
    change(x);
    names.insert(name(x));
    EXPECT_EQ(names.size(), ++count) << what;
  };
  const auto other = [](const std::shared_ptr<const eval::RowWork>& of) {
    auto x = std::make_shared<eval::RowWork>(*of);
    x->hash.bytes[0] ^= 1;
    return x;
  };
  changes("places", [&](Lines& x) { x.places = other(x.places); });
  changes("looks", [&](Lines& x) { x.looks = other(x.looks); });
  changes("values", [](Lines& x) { std::swap(x.values[Lines::Width], x.values[Lines::Color]); });
  changes("origin", [](Lines& x) { x.origin[1] += 1; });
  changes("color_encoded", [](Lines& x) { x.color_encoded = !x.color_encoded; });
  changes("rows", [](Lines& x) { x.rows += 1; });
  changes("dots", [](Lines& x) { x.dots = true; });
  changes("closed", [](Lines& x) { x.closed = true; });
  changes("covers", [](Lines& x) { x.covers = false; });
  changes("in_space", [](Lines& x) { x.in_space = true; });
  changes("cap", [](Lines& x) { x.cap = S::LineCap::Square; });
  changes("domain", [](Lines& x) { x.domain = S::RadiometricDomain::DisplayReferred; });
  changes("color", [](Lines& x) { x.color[2] += 1; });
  changes("opacity", [](Lines& x) { x.opacity = .5f; });
  changes("width", [](Lines& x) { x.width *= 2; });
  changes("most_smear", [](Lines& x) { x.most_smear = 3; });
  changes("blur", [](Lines& x) { x.blur = 0; });
  changes("glow", [](Lines& x) { x.glow = S::LineGlow::Own, x.glow_size = x.glow_strength = 1; });
  changes("glow, alone", [](Lines& x) { x.glow = S::LineGlow::Alone, x.glow_size = x.glow_strength = 1; });
  changes("glow, stated", [](Lines& x) { x.glow = S::LineGlow::Stated, x.glow_size = x.glow_strength = 1; });
  changes("glow_color", [](Lines& x) { x.glow = S::LineGlow::Stated, x.glow_size = x.glow_strength = 1, x.glow_color[1] = 1; });
  changes("glow_size", [](Lines& x) { x.glow = S::LineGlow::Own, x.glow_size = 2, x.glow_strength = 1; });
  changes("glow_strength", [](Lines& x) { x.glow = S::LineGlow::Own, x.glow_size = 1, x.glow_strength = 2; });
  changes("pose", [](Lines& x) { x.pose[0].at[0] += 1; });
  changes("part", [](Lines& x) { x.part[0][1] = .5f; });
  changes("strand", [](Lines& x) { x.strand = 3; });
  Lines coat = l;
  coat.strand = 3;
  const auto of_a_strand = [&](const char* what, auto&& change) {
    Lines x = coat;
    change(x);
    names.insert(name(x));
    EXPECT_EQ(names.size(), ++count) << what;
  };
  of_a_strand("base_color", [](Lines& x) { x.base_color[1] = .5f; });
  of_a_strand("roughness", [](Lines& x) { x.roughness = .5f; });
  of_a_strand("specular", [](Lines& x) { x.specular = .5f; });
  of_a_strand("scale_tilt", [](Lines& x) { x.scale_tilt = .5f; });
  of_a_strand("casts_shadows", [](Lines& x) { x.casts_shadows = true; });
  of_a_strand("lamps", [](Lines& x) { x.lamps = 1; });
  of_a_strand("ground", [](Lines& x) { x.values[Lines::Ground] = 0; });
  Lines same = l;
  same.entity += 1;
  EXPECT_EQ(name(same), name(l)) << "who it is shows nowhere";
}

}  // namespace
}  // namespace palladion::scene::test
