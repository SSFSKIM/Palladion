// Copies of nodes for the rows of a table (package.fbs Copies, description.h Copied): what a frame says of them, when one
// frame's is another's, and that what stands still is shared.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <random>
#include <set>

#include "around.h"
#include "corpus.h"
#include "hand_glyphs.h"
#include "palladion/eval/shaders.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/moments.h"
#include "program.h"
#include "table_build.h"

namespace palladion::scene::test {
namespace {

using eval::test::Kind;
using eval::test::kStep;
using eval::Builder;

std::shared_ptr<const OpenedScene> open(const Built& b) {
  ir::Diagnostics d;
  auto o = OpenedScene::open(b.file, d, {});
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

/// Two meshes below a Copies that is moved, one of them in a group that is turned, for the rows of a table whose places
/// come from four samples; what each copy looks like is its own.
struct Field : eval::test::Rows {
  std::uint32_t rocks, copies, first, inner, second;
  Field() {
    camera();
    light();
    rocks = Rows::table(3);
    column(rocks, "at", Kind::Place, 3, S::ColumnSource::Sampled);                 // 0
    constants(rocks, "kind", Kind::Whole, 1, {0, 1, 0});                           // 1
    constants(rocks, "tint", Kind::Color, 3, {1, 0, 0, 0, 1, 0, 0, 0, 1});          // 2
    for (int k = 0; k < 4; ++k) samples(rocks, {{1000. + k, 0, 0, 1001, double(k), 0, 1002, 0, 0}});
    S::CopiesT c;
    c.table = rocks, c.place = 0, c.which = 1;
    S::NodeKindUnion u;
    u.Set(std::move(c));
    copies = add(std::move(u), 0, "Copies");
    base(copies, P::Translation, constant({0, 0, 5}));
    first = mesh(copies);
    inner = group(copies);
    base(inner, P::Translation, constant({0, 2, 0}));
    second = mesh(inner);
    base(second, P::Translation, constant({3, 0, 0}));
    base(first, P::BaseColor, expr({b.column(reads(rocks, 2, 0)).id, b.column(reads(rocks, 2, 1)).id, b.column(reads(rocks, 2, 2)).id}));
  }
  S::CopiesT& of_copies() { return *pkg->composition->nodes[copies]->kind.AsCopies(); }
};

TEST(SceneCopies, AFrameHoldsThePrototypesOnceAndWhatDecidesTheRows) {
  Field s;
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  Worker w(o);
  const auto d = described(w, at_sample(*o, .5));
  ASSERT_TRUE(d);
  ASSERT_EQ(d->scene3->draw_count, 2u);
  const Draw3 &a = d->scene3->draw(0), &b = d->scene3->draw(1);
  ASSERT_TRUE(a.copied && b.copied);
  EXPECT_EQ(a.copied->places, b.copied->places);
  EXPECT_EQ(a.copied->child, 0u);
  EXPECT_EQ(b.copied->child, 1u);
  EXPECT_EQ(a.copied->below, std::vector<Mat4>{(Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1})});
  EXPECT_EQ(b.copied->below, std::vector<Mat4>{(Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 3, 2, 0, 1})});
  // The places are counted from the middle of all that the column holds, which the draw's own matrix has in 64 bits.
  const auto& from = a.copied->places->ask->placing->origin;
  EXPECT_EQ(from, (std::array<double, 3>{1024, 0, 0}));
  EXPECT_EQ(a.model.at(0).at, (Vec3d{1024, 0, 5}));
  EXPECT_EQ(b.model, a.model);
  ASSERT_TRUE(a.copied->looks);
  EXPECT_EQ(a.copied->own[0], 0u);
  EXPECT_EQ(a.copied->own[1], eval::kNone);
  EXPECT_FALSE(b.copied->looks);
  EXPECT_TRUE(d->scene3->runs[0].run->copied);
}

// What a run of loose things gives: a node that is no copy goes by one row of the table, while nothing else about it changes.
TEST(SceneCopies, WhatGoesByARowMovesAsItsRowDoes) {
  Field s;
  s.along(s.rocks, s.b.time());  // a row that a node goes by is of the scene's own time
  const auto one = s.group(0);
  s.mesh(one);
  s.base(one, P::Translation, expr({s.b.column(s.reads(s.rocks, 0, 0), s.b.constant(1)).id, s.b.column(s.reads(s.rocks, 0, 1), s.b.constant(1)).id, s.b.constant(0).id}));
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  Worker w(o);
  for (const double sample : {0., 1., 2.5, .5}) {
    const std::int64_t frame = at_sample(*o, sample);
    const auto d = described(w, frame);
    ASSERT_TRUE(d);
    const double at = o->impl().e->evaluate(o->impl().e->grid.frame_start(frame)).nodes[one].world[13];
    EXPECT_NEAR(at, sample, .3) << "at the frame that shows it";
    bool there = false;
    for (std::uint32_t k = 0; k < d->scene3->draw_count; ++k)
      if (!d->scene3->draw(k).copied) {
        there = true;
        EXPECT_EQ(d->scene3->draw(k).model.at(0).at, (Vec3d{1001, at, 0})) << sample;
      }
    EXPECT_TRUE(there);
  }
  expect_same("what goes by a row", *built);
}

// A lamp for one of the two: its draw says so for all the copies of it, and the other draw for none.
TEST(SceneCopies, ALampIsForTheCopiesOfAPrototype) {
  for (const bool whole : {false, true}) {
    Field s;
    const auto lamp = std::find_if(s.pkg->composition->nodes.begin(), s.pkg->composition->nodes.end(), [](const auto& n) { return n->kind.type == S::NodeKind::Light; });
    ASSERT_NE(lamp, s.pkg->composition->nodes.end());
    (*lamp)->kind.AsLight()->lights = std::make_unique<S::ThingsT>();
    (*lamp)->kind.AsLight()->lights->only = {whole ? s.copies : s.inner};
    const auto built = build(s);
    ASSERT_TRUE(built);
    const auto o = open(*built);
    ASSERT_TRUE(o);
    Worker w(o);
    const auto d = described(w, at_sample(*o, .5));
    ASSERT_TRUE(d);
    EXPECT_EQ(d->scene3->lamps_at(0).lights, whole ? 1u : 0u);
    EXPECT_EQ(d->scene3->lamps_at(1).lights, 1u);
  }
}

TEST(SceneCopies, AFrameIsAnotherWhereItsRowsAre) {
  Field s;
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  Worker w(o);
  const std::int64_t moving = at_sample(*o, 1.2), after = at_sample(*o, 3) + 1;
  const auto x = described(w, moving), y = described(w, moving + 1), z = described(w, after), zz = described(w, after + 5);
  ASSERT_TRUE(x && y && z && zz);
  EXPECT_NE(x->scene3->hash, y->scene3->hash);
  EXPECT_NE(x->scene3->draw(0).copied->places->hash, y->scene3->draw(0).copied->places->hash);
  EXPECT_EQ(z->scene3->hash, zz->scene3->hash);
  EXPECT_EQ(z->scene3->runs[0].run, zz->scene3->runs[0].run) << "the table is past its last sample: one run for all frames";
  // Frames in which it moves are apart, the others held together.
  const auto runs = o->runs(0, after + 8, {});
  EXPECT_EQ(runs.back().first + runs.back().length, after + 8);
  EXPECT_GE(runs.back().length, 8);
  for (const auto& r : runs)
    if (r.first + r.length <= after - 1) EXPECT_EQ(r.length, 1) << r.first;
  // A shutter that is open while they move has as many steps, and one after it.
  EXPECT_EQ(described(w, moving, 4)->scene3->draw(0).copied->places->steps, 4u);
  EXPECT_EQ(described(w, moving, 4)->scene3->runs[0].run->steps, 4u);
  EXPECT_EQ(described(w, after, 4)->scene3->draw(0).copied->places->steps, 1u);
}

TEST(SceneCopies, WhereATableStandsIsFollowedToWhatItPlaces) {
  // Held for 6 frames, taken from its first sample to its last over 12, and held again: the copies move with it, whether
  // it is their own table or one that a formula of theirs reads, which comes after them among the nodes.
  for (const bool other : {false, true}) {
    Field s;
    std::uint32_t moved = s.rocks;
    if (other) {
      s.along(s.rocks, s.b.constant(0));
      moved = s.table(1);
      s.column(moved, "far", Kind::Number, 1, S::ColumnSource::Sampled);
      s.samples(moved, {{0, 1, 2, 3}}, 4);
      s.formula(s.rocks, "beside", {s.b.param(0), s.b.column(s.reads(moved, 0), s.b.constant(0)), s.b.constant(0)}, Kind::Place);
      s.of_copies().place = 3;
    }
    s.along(moved, s.b.constant(0));
    s.tween(moved, P::SampleTime, Spans{s, {}}(6, 12), constant({0}), constant({3. / 24}));
    const auto built = build(s);
    ASSERT_TRUE(built);
    const auto o = open(*built);
    ASSERT_TRUE(o);
    Worker w(o);
    std::vector<ir::Hash> h;
    for (std::int64_t f = 0; f < 30; ++f) h.push_back(described(w, f)->scene3->hash);
    EXPECT_EQ(std::set<ir::Hash>(h.begin(), h.begin() + 7).size(), 1u) << other;
    EXPECT_EQ(std::set<ir::Hash>(h.begin() + 6, h.begin() + 18).size(), 12u) << other;
    EXPECT_EQ(std::set<ir::Hash>(h.begin() + 18, h.end()).size(), 1u) << other;
    Worker back(o);  // and in any order
    for (std::int64_t f = 30; f-- > 0;) EXPECT_EQ(described(back, f)->scene3->hash, h[std::size_t(f)]) << f;
    EXPECT_EQ(described(w, 10, 4)->scene3->draw(0).copied->places->steps, 4u) << "each step of a shutter at its own moment";
    EXPECT_EQ(o->runs(0, 30, {}).front().length, 6) << other;  // up to where the line begins
    expect_same("a table taken along its samples", *built);
  }
}

TEST(SceneCopies, WhatTheirMaterialIsCalledWithByTheRowIsInTheirFrame) {
  // Two copied meshes wear one shader: its second vector's first two numbers and its last field are the row's; the third mesh,
  // no copy, wears another of that type.
  const auto made = [](float last) {
    Field s;
    s.constants(s.rocks, "worth", Kind::Number, 1, {.25f, .5f, last});  // 3
    const auto wear = [&](std::uint32_t of) {
      const auto stone = s.shader(S::ShaderPoint::SurfaceMaterial, "Stone", "stone");
      s.shader_value(stone, "two", {3, 4}), s.shader_value(stone, "one", {5});
      s.pkg->composition->nodes[of]->kind.AsSurface()->shader = stone;
      return stone;
    };
    const auto stone = wear(s.first);
    s.pkg->composition->nodes[s.second]->kind.AsSurface()->shader = stone;
    s.base(s.second, P::Opacity, expr({s.b.column(s.reads(s.rocks, 3)).id}));
    wear(s.mesh(0));
    std::vector<std::uint32_t> values = eval::values_of(*[&] {
      static flatbuffers::FlatBufferBuilder fbb;
      fbb.Clear(), fbb.Finish(S::Composition::Pack(fbb, s.pkg->composition.get()));
      return flatbuffers::GetRoot<S::Composition>(fbb.GetBufferPointer());
    }(), stone);
    const auto by_row = [&](std::uint32_t v, std::vector<E> e) {
      while (e.size() < 4) e.push_back(s.b.constant(0));
      std::vector<std::uint32_t> ids;
      for (const E& x : e) ids.push_back(x.id);
      s.pkg->composition->nodes[v]->properties.clear();
      s.base(v, P::ShaderElement, expr(ids));
    };
    by_row(values.at(0), {s.b.column(s.reads(s.rocks, 3)), s.b.constant(1) - s.b.column(s.reads(s.rocks, 3))});
    by_row(values.at(1), {s.b.column(s.reads(s.rocks, 3))});
    return eval::test::build(s, [](ir::PackageBuild& pb) {
      using T = S::ShaderFieldType;
      std::map<std::string, std::vector<S::ShaderFieldT>> fields;
      fields["Stone"] = {eval::test::shader_field("one", T::Float), eval::test::shader_field("two", T::Float, 2)};
      eval::test::add_shaders(pb, fields);
    });
  };
  std::vector<ir::Hash> all;
  for (const float last : {.75f, .8f}) {
    const auto built = made(last);
    ASSERT_TRUE(built);
    const auto o = open(*built);
    ASSERT_TRUE(o);
    Worker w(o);
    const auto d = described(w, at_sample(*o, .5));
    ASSERT_TRUE(d);
    std::size_t copied = 0, single = 0;
    d->scene3->each_draw([&](std::uint32_t, const Draw3& x) {
      ASSERT_TRUE(x.shader);
      ASSERT_EQ(x.shader->values.size(), 3u);
      if (!x.copied) return void(++single);
      ++copied;
      ASSERT_EQ(x.copied->params.size(), 3u);
      for (std::uint32_t k = 0; k < 3; ++k) EXPECT_EQ(x.copied->params[k].word, k);
      EXPECT_EQ(x.copied->params[1].component, 0u);
      EXPECT_EQ(x.copied->params[2].component, 1u);
      EXPECT_NE(x.copied->params[0].value, x.copied->params[1].value);
      const bool clear = x.copied->own[4] != eval::kNone;
      EXPECT_EQ(clear, x.copied->child == 1);
      EXPECT_EQ(x.translucent, clear);
      EXPECT_EQ(x.glass, clear);
      EXPECT_EQ(x.casts_shadows, !clear);
    });
    EXPECT_EQ(copied, 2u);
    EXPECT_EQ(single, 1u);
    // What stands still there, for the light from all round, has its places alone.
    detail::only_still(*d, std::vector<std::uint8_t>(3, 1))->scene3->each_draw([&](std::uint32_t, const Draw3& x) {
      EXPECT_FALSE(x.shader);
      EXPECT_FALSE(x.copied && (x.copied->looks || !x.copied->params.empty()));
    });
    all.push_back(d->scene3->hash);
  }
  EXPECT_NE(all[0], all[1]);
}

TEST(SceneCopies, PaintChangesInsideTheExposureWithoutMovingTheRows) {
  Field s;
  s.of_copies().place = eval::kNone;
  const auto stone = s.shader(S::ShaderPoint::SurfaceMaterial, "Stone", "stone");
  const auto v = s.shader_value(stone, "amount", {0});
  s.pkg->composition->nodes[s.first]->kind.AsSurface()->shader = stone;
  s.pkg->composition->nodes[v]->properties.clear();
  const auto zero = s.b.constant(0.);
  // Neither quarter sees the pulse. A view at the middle does.
  const auto pulse = max(zero, s.b.constant(.25) - abs(s.b.time() * 60. - .5));
  const auto control = tracker(s);
  s.base(control, P::Value, expr({pulse.id, zero.id}));
  const auto hold = tracker(s);
  s.pkg->composition->nodes[hold]->at_opening = true;
  s.base(hold, P::Value, expr({s.b.time().id, zero.id}));
  const auto red = s.b.column(s.reads(s.rocks, 2, 0));
  const auto amount = (read(s, control, C::Property, 0, P::Value) + read(s, hold, C::Property, 0, P::Value)) * red;
  // Opacity remains an ordinary look, even when its own formula uses the clock.
  s.base(s.first, P::Opacity, expr({(s.b.constant(1.) - red * s.b.time()).id}));
  s.base(v, P::ShaderElement, expr({amount.id, zero.id, zero.id, zero.id}));
  Spans{s, {}}.finish(3);
  const auto built = eval::test::build(s, [](ir::PackageBuild& pb) {
    eval::test::add_shaders(pb, {{"Stone", {eval::test::shader_field("amount", S::ShaderFieldType::Float)}}});
  });
  ASSERT_TRUE(built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  Worker w(o);
  const auto first = described(w, 0, 8), next = described(w, 1, 8);
  ASSERT_TRUE(first && next);
  EXPECT_NE(first->digest, next->digest);
  EXPECT_EQ(scene3_steps(*first), 8u);
  EXPECT_EQ(scene3_steps(*next), 1u);
  EXPECT_TRUE(w.shading_varies(0, {8}));
  const auto& paint = first->scene3->draw(0).copied;
  ASSERT_TRUE(paint && paint->looks && paint->numbers);
  EXPECT_EQ(paint->numbers->steps, 8u);
  EXPECT_EQ(paint->looks->steps, 1u);
  EXPECT_EQ(paint->places->hash, next->scene3->draw(0).copied->places->hash);
  ir::Diagnostics d;
  const auto middle = w.describe(0, {2}, d, false, false, {}, Worker::Shade::AtMiddle);
  const auto quarters = described(w, 0, 2);
  ASSERT_TRUE(middle && quarters) << messages(d);
  EXPECT_NE(middle->digest, quarters->digest);
  EXPECT_EQ(scene3_steps(*quarters), 1u);
  EXPECT_EQ(paint->looks->hash, middle->scene3->draw(0).copied->looks->hash);
}

TEST(SceneCopies, WhetherTheMiddlesNumbersAreOfTheRowsOfEveryStepIsTold) {
  // One of two rows is gone at the table's second sample. The table stands at its first in both quarters of the frame, and at the
  // second in the middle or not at all.
  for (const bool gone : {false, true}) {
    SCOPED_TRACE(gone);
    eval::test::Rows s;
    s.camera();
    const std::vector<std::uint32_t> one{0};
    const auto rows = s.table(2);
    s.column(rows, "at", Kind::Place, 3, S::ColumnSource::Sampled);
    s.constants(rows, "heat", Kind::Number, 1, {1, 2});
    s.samples(rows, {{0, 0, 0, 1, 0, 0}});
    s.samples(rows, {{0, 0, 0}}, 1, &one);
    const auto pulse = max(s.b.constant(0.), s.b.constant(1.) - abs(s.b.time() * 60. - .5) * 8.);
    s.along(rows, pulse * (gone ? double(kStep) / double(eval::kFlicksPerSecond) : 0.));
    S::CopiesT c;
    c.table = rows, c.place = 0;
    S::NodeKindUnion u;
    u.Set(std::move(c));
    const auto copies = s.add(std::move(u), 0, "Copies"), stone = s.shader(S::ShaderPoint::SurfaceMaterial, "Stone", "stone"), v = s.shader_value(stone, "amount", {0});
    s.pkg->composition->nodes[s.mesh(copies)]->kind.AsSurface()->shader = stone;
    s.pkg->composition->nodes[v]->properties.clear();
    const auto zero = s.b.constant(0.);
    s.base(v, P::ShaderElement, expr({(s.b.column(s.reads(rows, 1, 0)) * s.b.time()).id, zero.id, zero.id, zero.id}));
    Spans{s, {}}.finish(3);
    const auto built = eval::test::build(s, [](ir::PackageBuild& pb) {
      eval::test::add_shaders(pb, {{"Stone", {eval::test::shader_field("amount", S::ShaderFieldType::Float)}}});
    });
    ASSERT_TRUE(built);
    const auto o = open(*built);
    ASSERT_TRUE(o);
    Worker w(o);
    ir::Diagnostics d;
    const auto middle = w.describe(0, {2}, d, false, false, {}, Worker::Shade::AtMiddle);
    ASSERT_TRUE(middle && middle->scene3->draw(0).copied && middle->scene3->draw(0).copied->numbers) << messages(d);
    EXPECT_EQ(scene3_steps(*middle), 1u);
    EXPECT_TRUE(numbers_may_be_absent(*middle->scene3));
    EXPECT_TRUE(w.shading_varies(0, {8}));
    const auto each = described(w, 0, 8);
    ASSERT_TRUE(each);
    EXPECT_EQ(numbers_of_same_rows(*middle->scene3, *each->scene3), !gone);
    EXPECT_FALSE(numbers_come_or_go(*each->scene3)) << "none of these steps is at the pulse's top";
  }
}

TEST(SceneCopies, OneThatHasNoNumberAtSomeStepsComesOrGoes) {
  // Copies whose places are of one table's rows, and whose shader is told by those of another, which lacks one in the second half of a
  // frame; or by the same table's, which then lacks its place as well.
  // Even with every row present, division by zero takes away the first copy before the change and the second after it.
  // A change of rows matters separately for the light from all round.
  for (const auto& [same, gone] : {std::pair{false, false}, std::pair{false, true}, std::pair{true, true}}) {
    SCOPED_TRACE(gone);
    SCOPED_TRACE(same);
    eval::test::Rows s;
    s.camera();
    const std::vector<std::uint32_t> one{0};
    const auto told = s.table(2), places = s.table(2);
    s.column(told, "at", Kind::Place, 3, S::ColumnSource::Sampled);
    s.column(told, "heat", Kind::Number, 1, S::ColumnSource::Sampled);
    s.samples(told, {{0, 0, 0, 1, 0, 0}, {1, 2}});
    if (gone) s.samples(told, {{0, 0, 0}, {3}}, 1, &one);
    else s.samples(told, {{0, 0, 0, 1, 0, 0}, {3, 4}});
    s.along(told, select(lt(s.b.time() * 60., s.b.constant(.5)), s.b.constant(0.), s.b.constant(double(kStep) / double(eval::kFlicksPerSecond))));
    s.constants(places, "at", Kind::Place, 3, {0, 0, 0, 1, 0, 0});
    s.formula(places, "heat", {s.b.column(s.reads(told, 1, 0), s.b.param(0))});
    S::CopiesT c;
    c.table = same ? told : places, c.place = 0;
    S::NodeKindUnion u;
    u.Set(std::move(c));
    const auto copies = s.add(std::move(u), 0, "Copies"), stone = s.shader(S::ShaderPoint::SurfaceMaterial, "Stone", "stone"), v = s.shader_value(stone, "amount", {0});
    const auto surface = s.mesh(copies);
    s.pkg->composition->nodes[surface]->kind.AsSurface()->shader = stone;
    s.pkg->composition->nodes[v]->properties.clear();
    const auto zero = s.b.constant(0.);
    const auto heat = s.b.column(s.reads(same ? told : places, 1, 0));
    const auto amount = gone ? heat : 2. / ((heat - 1.) * (4. - heat));
    s.base(v, P::ShaderElement, expr({amount.id, zero.id, zero.id, zero.id}));
    Spans{s, {}}.finish(3);
    const auto built = eval::test::build(s, [](ir::PackageBuild& pb) {
      eval::test::add_shaders(pb, {{"Stone", {eval::test::shader_field("amount", S::ShaderFieldType::Float)}}});
    });
    ASSERT_TRUE(built);
    const auto o = open(*built);
    ASSERT_TRUE(o);
    Worker w(o);
    const auto each = described(w, 0, 8), later = described(w, 1, 8);
    ASSERT_TRUE(each && later);
    EXPECT_EQ(numbers_come_or_go(*each->scene3), gone && !same);
    EXPECT_EQ(placing_steps(*each), 8u) << "the first step's surfaces cannot be kept for the rest";
    EXPECT_EQ(moving_steps(*each), 8u) << "the shader still needs the numbers of every instant";
    EXPECT_FALSE(numbers_come_or_go(*later->scene3));
    const detail::AroundTimes times(o->impl());
    EXPECT_EQ(times.still(times.stretches().front(), surface), !gone);
  }
}

TEST(SceneCopies, AnArrayOfNumbersIsToldWhole) {
  // Two to four numbers of an array lie in one value (package.fbs ShaderValue), after another field and before one.
  for (const std::uint32_t many : {2u, 3u, 4u}) {
    SCOPED_TRACE(many);
    Field s;
    const auto stone = s.shader(S::ShaderPoint::SurfaceMaterial, "Stone", "stone");
    s.shader_value(stone, "before", {1, 2});
    const auto v = s.shader_value(stone, "amounts", std::vector<double>(many, 0));
    s.shader_value(stone, "after", {3});
    s.pkg->composition->nodes[s.first]->kind.AsSurface()->shader = stone;
    s.pkg->composition->nodes[v]->properties.clear();
    std::vector<std::uint32_t> each;
    for (std::uint32_t k = 0; k < 4; ++k) each.push_back((s.b.column(s.reads(s.rocks, 2, k % 3)) + double(10 * k)).id);
    s.base(v, P::ShaderElement, expr(each));
    Spans{s, {}}.finish(3);
    const auto built = eval::test::build(s, [&](ir::PackageBuild& pb) {
      using T = S::ShaderFieldType;
      eval::test::add_shaders(pb, {{"Stone", {eval::test::shader_field("before", T::Float, 2), eval::test::shader_field("amounts", T::Float, 1, many), eval::test::shader_field("after", T::Float)}}});
    });
    ASSERT_TRUE(built);
    const auto o = open(*built);
    ASSERT_TRUE(o);
    Worker w(o);
    const auto d = described(w, 1);
    ASSERT_TRUE(d && d->scene3->draw(0).copied);
    const auto& told = d->scene3->draw(0).copied->params;
    EXPECT_EQ(told.size(), many);
    for (std::uint32_t k = 0; k < std::min<std::size_t>(many, told.size()); ++k) {
      EXPECT_EQ(told[k].word, 2 + k);
      EXPECT_EQ(told[k].component, k);
      EXPECT_EQ(told[k].value, told[0].value);
    }
  }
}

TEST(SceneCopies, WhatWorksARowOutIsFollowedToItsNodes) {
  // A formula of the table reads a tracker that runs for a while: until then and after it the frames are one.
  Field s;
  const auto t = tracker(s);
  Spans span{s, {}};
  s.tween(t, P::Value, span(20, 4), constant({0, 0}), constant({1, 0}));
  auto& c = s.formula(s.rocks, "seen", {s.b.constant(1.) - read(s, t, C::Property, 0, P::Value) * s.b.param(0) * s.b.constant(.5)});
  (void)c;
  s.of_copies().shown = 3;
  s.of_copies().place = eval::kNone;
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  Worker w(o);
  std::vector<ir::Hash> h;
  for (std::int64_t f = 0; f < 32; ++f) h.push_back(described(w, f)->scene3->hash);
  EXPECT_EQ(std::set<ir::Hash>(h.begin(), h.begin() + 20).size(), 1u);
  EXPECT_EQ(std::set<ir::Hash>(h.begin() + 19, h.begin() + 25).size(), 5u);
  EXPECT_EQ(std::set<ir::Hash>(h.begin() + 24, h.end()).size(), 1u);
}

TEST(SceneCopies, AFrameIsTheSameWhicheverWasDescribedFirst) {
  // A formula with the time in it, held from some frame on: each frame's record is its own.
  Field s;
  auto& c = s.formula(s.rocks, "shown", {min(s.b.time(), s.b.constant(.1)) * s.b.param(0)});
  (void)c;
  s.of_copies().shown = 3;
  s.of_copies().place = eval::kNone;
  const auto built = build(s);
  ASSERT_TRUE(built);
  std::vector<ir::Hash> up, down;
  const auto one = open(*built), other = open(*built);
  ASSERT_TRUE(one && other);
  Worker a(one), b(other);
  for (std::int64_t f = 0; f < 24; ++f) up.push_back(described(a, f)->scene3->hash);
  for (std::int64_t f = 24; f-- > 0;) down.insert(down.begin(), described(b, f)->scene3->hash);
  EXPECT_EQ(up, down);
}

TEST(SceneCopies, EveryModeGivesOnePicture) {
  Field s;
  s.tween(s.copies, P::Translation, Spans{s, {}}(0, 24), constant({0, 0, 5}), constant({1, 0, 6}));
  const auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("copies of two shapes", *built);
}

// -- copies of 2D nodes: the same picture as one ordinary node a copy --------------------------------

/// What a row says, in terms of the row's number: written once as a table's columns and once as each node's own values.
struct RowsOf {
  struct Say {
    P id;
    std::function<std::vector<E>(Builder&, E)> values;
  };
  std::uint32_t rows = 9;
  std::function<std::vector<E>(Builder&, E)> place, turn, size, shown, which;
  std::map<int, std::vector<Say>> own;  // by the part of the thing that is copied: 0 the first child, 1 the second, 2 what is in it
  bool blended = false;                 // what is a fill alone multiplies what it lies on
  /// Another thing in its place: `at` as Twice::thing takes it.
  std::function<void(struct Twice&, std::uint32_t at, std::optional<std::uint32_t> row)> made;
};

/// A thing of two children (a square with a stroke, a turned group of trimmed curves, words and a translucent square), and
/// what stands around it, with its rows as copies or as nodes of their own.
struct Twice {
  eval::test::Rows s;
  std::uint32_t host = 0, table = 0, copies = 0;
  std::uint32_t shade = s.gradient<S::LinearGradientT>(s.stop_list({{0, {1, 0, 0}}, {1, {0, 0, 1}}}), {0, 0, 0}, {1, 0, 0});

  std::vector<HandEquation> words;

  std::unique_ptr<Built> built() {
    return build_typeset(s, [&](ir::PackageBuild& pb) {
      for (const HandEquation& w : words) w.typeset(pb);
    });
  }
  /// `node`'s TrimEnd: `part` from the instant `from` to `until`, in frames, and all of it else. A frame's steps draw it by
  /// its resource where it is whole and by its points where it is cut, and all of them by its points where one does.
  void cut(std::uint32_t node, double from, double until, double part = .5) {
    const E before = lt(s.b.time(), s.b.constant(from / 60)), during = lt(s.b.time(), s.b.constant(until / 60));
    s.base(node, P::TrimEnd, expr({select(before, s.b.constant(1), select(during, s.b.constant(part), s.b.constant(1))).id}));
  }
  /// What each copy has its own of on node `n`; `row` as thing()'s.
  void own(std::uint32_t n, const RowsOf::Say& x, std::optional<std::uint32_t> row) {
    std::erase_if(s.pkg->composition->nodes[n]->properties, [&](const auto& p) { return p->id == x.id; });
    std::vector<std::uint32_t> out;
    const std::vector<E> v = x.values(s.b, row ? s.b.constant(*row) : s.b.param(0));
    if (row) {
      for (const E e : v) out.push_back(e.id);
    } else {  // the row's own number is a column's, since a property reads no parameter
      const std::uint32_t column = std::uint32_t(s.of(table).columns.size());
      s.formula(table, "own" + std::to_string(column), v);
      for (std::uint32_t k = 0; k < v.size(); ++k) out.push_back(s.b.column(s.reads(table, column, k)).id);
    }
    s.base(n, x.id, expr(out));
  }

  /// The thing's children below `at`; `row`: nothing for what is copied, and each node's own number else.
  void thing(std::uint32_t at, const RowsOf& r, std::optional<std::uint32_t> row) {
    if (r.made) return r.made(*this, at, row);
    if (!r.which) at = s.group(at);  // one child, of both
    const std::uint32_t square = s.path(at, unit_square());
    styled(s, square, 0.06);
    s.base(square, P::StrokeScale, constant({2}));
    const std::uint32_t inner = s.group(at);
    s.base(inner, P::Translation, constant({.3, .1, .2}));
    s.base(inner, P::Angle, constant({.4}));
    s.base(inner, P::Brightness, constant({.75}));
    const std::uint32_t wave = s.expr_path(inner, path_verbs({S::PathVerb::MoveTo, S::PathVerb::LineTo, S::PathVerb::LineTo}),
                                           {s.b.constant(0), s.b.time(), s.b.constant(1), s.b.constant(.5), s.b.constant(1.5), -s.b.time()});
    styled(s, wave, 0.03, 0);
    s.base(wave, P::TrimEnd, constant({.8}));
    const std::uint32_t pane = s.path(inner, unit_square());
    styled(s, pane, 0.02, .5);
    s.base(pane, P::ZIndex, constant({-1}));
    s.base(pane, P::Scale, constant({.5, .25, 1}));
    s.tween(pane, P::Translation, span(4, 6), constant({0, 0, 0}), constant({.5, 0, 0}));
    const std::uint32_t shaded = s.path(inner, unit_square());
    styled(s, shaded, 0);
    s.base(shaded, P::Scale, constant({.25, .5, 1}));
    s.paint_with(shaded, true, shade);
    if (r.blended) s.pkg->composition->nodes[shaded]->blend = S::BlendMode::Multiply;
    for (const auto& [from, until] : {std::pair(2.2, 5.2), std::pair(9.6, 10.), std::pair(10.6, 11.)}) {
      const std::uint32_t arc = s.path(inner, path_data({S::PathVerb::MoveTo, S::PathVerb::CubicTo}, {0, 0, 0, 1, 1, 1, 1, 0}));
      styled(s, arc, 0.02, 0);
      cut(arc, from, until);
    }
    words.push_back(three_items(s, true, inner));
    s.base(words.back().node, P::Scale, constant({.3, .3, 1}));
    cut(words.back().glyphs[0], 4.2, 6.3, .7);
    const std::uint32_t nodes[] = {square, inner, pane, wave};
    for (const auto& [part, says] : r.own)
      for (const RowsOf::Say& x : says) own(nodes[part], x, row);
  }
  std::uint32_t span(std::int64_t from, std::int64_t length) {
    const std::uint32_t iv = s.frames(length);
    roots.push_back(s.seq({s.frames(from), iv}));
    return iv;
  }
  std::vector<std::uint32_t> roots;

  explicit Twice(const RowsOf& r, bool as_copies, const std::function<std::uint32_t(Twice&)>& around, const std::function<void(Twice&)>& after_all = {}) {
    host = around(*this);
    const auto before = s.path(host, unit_square());
    styled(s, before);
    if (as_copies) {
      table = s.table(r.rows);
      S::CopiesT c;
      c.table = table;
      const auto column = [&](const auto& f, std::uint32_t& to, Kind kind) {
        if (!f) return;
        to = std::uint32_t(s.of(table).columns.size());
        const std::vector<E> v = f(s.b, s.b.param(0));
        s.formula(table, "column" + std::to_string(to), v, kind);
      };
      column(r.place, c.place, Kind::Place);
      column(r.turn, c.turn, r.turn && r.turn(s.b, s.b.param(0)).size() == 4 ? Kind::Turn : Kind::Number);
      column(r.size, c.size, Kind::Number), column(r.shown, c.shown, Kind::Number), column(r.which, c.which, Kind::Number);
      S::NodeKindUnion u;
      u.Set(std::move(c));
      copies = s.add(std::move(u), host, "Copies");
      hold(copies);
      thing(copies, r, std::nullopt);
    } else {
      copies = s.group(host);
      hold(copies);
      for (std::uint32_t row = 0; row < r.rows; ++row) {
        const auto say = [&](std::uint32_t n, P id, const auto& f, std::size_t fill, double with) {
          if (!f) return;
          std::vector<E> v = f(s.b, s.b.constant(row));
          while (v.size() < fill) v.push_back(s.b.constant(with));
          std::vector<std::uint32_t> out;
          for (const E e : v) out.push_back(e.id);
          s.base(n, id, expr(out));
        };
        const std::uint32_t one = s.group(copies);
        say(one, P::Translation, r.place, 3, 0);
        if (r.turn) say(one, r.turn(s.b, s.b.constant(row)).size() == 4 ? P::Rotation : P::Angle, r.turn, 1, 0);
        if (r.size) {
          std::vector<E> v = r.size(s.b, s.b.constant(row));
          const std::size_t n = v.size();
          while (v.size() < 3) v.push_back(n == 1 ? v[0] : s.b.constant(1));
          s.base(one, P::Scale, expr({v[0].id, v[1].id, v[2].id}));
        }
        if (r.shown) s.base(one, P::Visible, expr({select(lt(r.shown(s.b, s.b.constant(row))[0], s.b.constant(.5)), s.b.constant(0), s.b.constant(1)).id}));
        const std::uint32_t from = std::uint32_t(s.pkg->composition->nodes.size());
        thing(one, r, row);
        if (r.which)  // its two children, a node each before what is in the second, show by turns
          for (std::uint32_t k = 0, child = 0; k < 2; ++k, child = 1) {
            const E near = floor(r.which(s.b, s.b.constant(row))[0] + .5);
            s.base(from + child, P::Visible, expr({s.b.op(eval::ExprOp::Select, s.b.op(eval::ExprOp::Eq, near, s.b.constant(k)), s.b.constant(1), s.b.constant(0)).id}));
          }
      }
    }
    const auto after = s.path(host, unit_square());
    styled(s, after);
    if (after_all) after_all(*this);
    roots.push_back(s.frames(20));
    s.t().root = s.par(roots);
  }
  void hold(std::uint32_t n) {  // what is the Copies' own reaches each copy
    s.base(n, P::Opacity, constant({.9}));
    s.base(n, P::StrokeScale, constant({1.5}));
    s.base(n, P::Translation, constant({.5, -.25, 1}));
    s.base(n, P::Skew, constant({.2, 0, 0}));
    s.tween(n, P::Angle, span(8, 6), constant({0}), constant({1}));
  }
};

/// The draws of a step as a frame shows them, the shapes of what is copied by their bytes.
std::vector<Draw2> shown(const OverlayStep& s) {
  std::vector<Draw2> out;
  for (const Draw2* d : s.draws)
    if (auto c = composed_draw(*d, s.header)) out.push_back(*std::move(c));
  return out;
}
void expect_alike(const std::vector<DrawGroup>& a, const std::vector<DrawGroup>& b, const std::string& what) {
  ASSERT_EQ(a.size(), b.size()) << what << ": its groups";
  for (std::size_t k = 0; k < a.size(); ++k) {
    DrawGroup x = a[k], y = b[k];
    EXPECT_NEAR(x.opacity, y.opacity, 1e-6) << what << ": group " << k;
    x.opacity = y.opacity = 1;
    EXPECT_EQ(x, y) << what << ": group " << k;
  }
}
void expect_alike(const Draw2& a, const Draw2& b, const std::string& what) {
  EXPECT_EQ(a.geometry.kind, b.geometry.kind) << what;
  EXPECT_EQ(a.geometry.hash, b.geometry.hash) << what;
  const auto near = [&](float x, float y, const char* of) { EXPECT_NEAR(x, y, 2e-6 * std::max(1.f, std::fabs(x))) << what << " " << of; };
  for (std::size_t k = 0; k < 6; ++k) near(a.transform[k], b.transform[k], "transform");
  ASSERT_EQ(a.scene_map.has_value(), b.scene_map.has_value()) << what;
  for (std::size_t k = 0; a.scene_map && k < 6; ++k) near((*a.scene_map)[k], (*b.scene_map)[k], "scene map");
  EXPECT_EQ(a.fill_rule, b.fill_rule) << what;
  ASSERT_EQ(a.stroke.has_value(), b.stroke.has_value()) << what;
  if (a.stroke) near(a.stroke->width, b.stroke->width, "width");
  EXPECT_EQ(a.paint, b.paint) << what;
  for (std::size_t k = 0; k < 4; ++k) near(a.color[k], b.color[k], "colour");
  near(a.opacity, b.opacity, "opacity");
  near(a.brightness, b.brightness, "brightness");
  EXPECT_EQ(a.blend, b.blend) << what;
  ASSERT_EQ(bool(a.geometry.path), bool(b.geometry.path)) << what;
  if (a.geometry.path) EXPECT_TRUE(a.geometry.path->verbs == b.geometry.path->verbs && a.geometry.path->points == b.geometry.path->points) << what;
  const auto pictures = [&](const PictureUse& a, const PictureUse& b, const std::string& what) {
    for (std::size_t k = 0; k < 6; ++k) near(float(a.place[k]), float(b.place[k]), "picture's place");
    EXPECT_EQ(a.tinted, b.tinted) << what;
    EXPECT_EQ(a.inverse, b.inverse) << what;
    ASSERT_TRUE(a.soft && b.soft) << what;
    EXPECT_EQ(a.soft->sigma, b.soft->sigma) << what;
    const PictureContent &x = *a.soft->content, &y = *b.soft->content;
    ASSERT_EQ(x.draws.size(), y.draws.size()) << what << ": its picture";
    for (std::size_t d = 0; d < x.draws.size() && !::testing::Test::HasFailure(); ++d) expect_alike(x.draws[d], y.draws[d], what + ": its picture's draw " + std::to_string(d));
    expect_alike(x.groups, y.groups, what + ": its picture");
  };
  ASSERT_EQ(bool(a.picture), bool(b.picture)) << what;
  if (a.picture) pictures(*a.picture, *b.picture, what);
  ASSERT_EQ(bool(a.form), bool(b.form)) << what;
  if (a.form) {
    ASSERT_EQ(a.form->casters.size(), b.form->casters.size()) << what;
    for (std::size_t k = 0; k < a.form->casters.size(); ++k) {
      ASSERT_TRUE(a.form->casters[k].picture && b.form->casters[k].picture) << what;
      pictures(*a.form->casters[k].picture, *b.form->casters[k].picture, what + ": what shades it, " + std::to_string(k));
    }
  }
  ASSERT_EQ(bool(a.gradient), bool(b.gradient)) << what;
  if (!a.gradient) return;
  EXPECT_EQ(a.gradient->stops->hash, b.gradient->stops->hash) << what;
  for (std::size_t k = 0; k < 6; ++k) near(float(a.gradient->place[k]), float(b.gradient->place[k]), "gradient's place");
}
void expect_the_same_picture(const RowsOf& r, const std::string& name, const std::function<std::uint32_t(Twice&)>& around = [](Twice&) { return 0u; },
                             const std::function<void(Twice&)>& after_all = {}) {
  const SelfCheckAs checked(true);
  Twice a(r, true, around, after_all), b(r, false, around, after_all);
  const auto one = a.built(), other = b.built();
  ASSERT_TRUE(one && other) << name;
  const auto x = open(*one), y = open(*other);
  ASSERT_TRUE(x && y) << name;
  Worker w(x), v(y);
  std::size_t most = 0;
  for (const std::uint32_t steps : {1u, 4u})
    for (const std::int64_t f : {0, 1, 2, 3, 4, 5, 6, 9, 10, 11, 15, 16, 17, 3, 0}) {
      const auto c = described(w, f, steps), n = described(v, f, steps);
      ASSERT_TRUE(c && n) << name;
      Worker fresh(x), alone(y);
      EXPECT_EQ(described(fresh, f, steps)->digest, c->digest) << name << ": frame " << f << " at " << steps << " steps drawn alone";
      EXPECT_EQ(described(alone, f, steps)->digest, n->digest) << name << ": frame " << f << " at " << steps << " steps of ordinary nodes drawn alone";
      const auto at = [](const FrameDescription& d, std::size_t k) -> const OverlayStep& { return *d.overlay[std::min(k, d.overlay.size() - 1)]; };
      for (std::size_t k = 0; k < std::max(c->overlay.size(), n->overlay.size()); ++k) {
        const auto p = shown(at(*c, k)), q = shown(at(*n, k));
        ASSERT_EQ(p.size(), q.size()) << name << ": frame " << f << " step " << k;
        most = std::max(most, p.size());
        for (std::size_t d = 0; d < p.size() && !::testing::Test::HasFailure(); ++d)
          expect_alike(p[d], q[d], name + ": frame " + std::to_string(f) + " step " + std::to_string(k) + " draw " + std::to_string(d));
        expect_alike(at(*c, k).groups, at(*n, k).groups, name + ": frame " + std::to_string(f) + " step " + std::to_string(k));
      }
      ASSERT_EQ(c->world.size(), n->world.size());
      for (std::size_t l = 0; l < c->world.size(); ++l) {
        const SeenLayer &u = c->world[l], &v = n->world[l];
        const auto p = shown(*u.content), q = shown(*v.content);
        ASSERT_EQ(p.size(), q.size()) << name;
        EXPECT_EQ(std::tuple(u.z, u.blur, u.opacity, u.brightness, u.blend), std::tuple(v.z, v.blur, v.opacity, v.brightness, v.blend)) << name;
        ASSERT_EQ(u.seen.size(), v.seen.size()) << name;
        for (std::size_t m = 0; m < u.seen.size(); ++m) EXPECT_EQ(u.seen[m].transform, v.seen[m].transform) << name;
        expect_alike(u.content->groups, v.content->groups, name + ": a layer");
        most = std::max(most, p.size());
        for (std::size_t d = 0; d < p.size() && !::testing::Test::HasFailure(); ++d) expect_alike(p[d], q[d], name + ": a layer's draw " + std::to_string(d));
      }
      if (::testing::Test::HasFailure()) return;
    }
  EXPECT_GT(most, 4u) << name << ": nothing of it was drawn";
}

using Rowed = std::function<std::vector<E>(Builder&, E)>;
const Rowed kFlowing = [](Builder& b, E r) { return std::vector<E>{r * .5 + b.time() * 3. - 2., sin(r + b.time() * 5.)}; };

TEST(FlatCopies, AreTheNodesThatTheyStandFor) {
  RowsOf placed;
  placed.place = kFlowing;
  expect_the_same_picture(placed, "placed");

  RowsOf all = placed;
  all.turn = [](Builder& b, E r) { return std::vector<E>{r * .3 + b.time()}; };
  all.size = [](Builder& b, E r) { return std::vector<E>{b.constant(.2) + r * .1}; };
  expect_the_same_picture(all, "turned and sized");
  all.size = [](Builder& b, E r) { return std::vector<E>{b.constant(.2) + r * .1, b.constant(-.5) + r * .05}; };
  expect_the_same_picture(all, "sized each way, some turned over");

  all.place = [](Builder& b, E r) { return std::vector<E>{r * .5 - 2., cos(r), b.time() * r}; };
  all.turn = [](Builder& b, E r) { return std::vector<E>{sin(r), b.constant(.3), r * .1, b.time() + 1.}; };
  all.size = [](Builder& b, E r) { return std::vector<E>{b.constant(.5), b.constant(.25) + r * .1, b.constant(2)}; };
  expect_the_same_picture(all, "tumbling in space");

  RowsOf which = placed;
  which.which = [](Builder& b, E r) { return std::vector<E>{r - 3. * floor(r / 3.) + b.time()}; };  // of the third there is none
  which.shown = [](Builder& b, E r) { return std::vector<E>{sin(r * 2. + b.time() * 9.)}; };
  expect_the_same_picture(which, "some hidden, each one of the two");
}

TEST(FlatCopies, HaveColoursOfTheirOwn) {
  RowsOf r;
  r.place = kFlowing;
  const Rowed colour = [](Builder& b, E x) { return std::vector<E>{x / 9., b.time(), sin(x)}; }, share = [](Builder& b, E x) { return std::vector<E>{x / 6. - b.time()}; };
  r.own[0] = {{P::FillColor, colour}, {P::StrokeOpacity, share}, {P::Opacity, [](Builder& b, E x) { return std::vector<E>{b.constant(1) - x / 8.}; }}};
  r.own[1] = {{P::Opacity, share}};
  r.own[2] = {{P::FillOpacity, share}, {P::StrokeColor, colour}, {P::Opacity, [](Builder& b, E) { return std::vector<E>{b.constant(.5)}; }}};
  expect_the_same_picture(r, "colours of their own");
}

TEST(FlatCopies, StandUnderACameraThatMoves) {
  RowsOf r;
  r.place = kFlowing;
  r.turn = [](Builder&, E x) { return std::vector<E>{x * .3}; };
  r.own[0] = {{P::Opacity, [](Builder& b, E x) { return std::vector<E>{b.constant(1) - x / 9.}; }}};
  for (const bool layers : {false, true})
    expect_the_same_picture(r, layers ? "a view group and a layer" : "a view group", [&](Twice& t) {
      const std::uint32_t view = t.s.group();
      t.s.pkg->composition->view_group = view;
      t.s.tween(view, P::Scale, t.span(1, 12), constant({1, 1, 1}), constant({1.5, 1.5, 1}));
      t.s.tween(view, P::Translation, t.span(1, 5), constant({0, 0, 0}), constant({1, 2, 0}));
      const std::uint32_t within = t.s.group(view);
      t.s.base(within, P::Scale, constant({.7, .7, 1}));
      t.s.base(within, P::StrokeScale, constant({.7}));
      if (layers) {  // which goes from fixed to the frame to standing in the world, with a shutter of its own
        const std::uint32_t camera = t.s.camera();
        t.s.base(camera, P::VerticalFov, constant({2 * std::atan(4.0 / 20)}));
        t.s.base(camera, P::Translation, constant({0, 0, 20}));
        for (const S::Stands stands : {S::Stands::Fixed, S::Stands::World}) {
          auto w = std::make_unique<S::WorldLayerT>();
          w->stands = stands, w->shutter = S::LayerShutter::Blurred;
          w->laid_out_at = std::make_unique<S::TimeAnchor>(scene_start());
          t.s.pkg->composition->nodes[within]->world.push_back(std::move(w));
        }
        t.s.base(within, P::Distance, constant({15}));
        t.s.tween(within, P::WorldChoice, t.span(6, 0), constant({1}), constant({2}));
      }
      return within;
    });
}

TEST(FlatCopies, LieInAGroupsPictureAndInABlurredOne) {
  RowsOf r;
  r.place = kFlowing;
  expect_the_same_picture(r, "in a group that fades as one", [&](Twice& t) {
    const std::uint32_t g = t.s.group();
    t.s.pkg->composition->nodes[g]->isolate = true;
    t.s.base(g, P::LayerOpacity, constant({.5}));
    return g;
  });
  // The blurred picture of a group that holds them: one content, made again as they move.
  Twice a(r, true, [](Twice& t) { return t.s.group(); });
  const auto shadow = a.s.path(0, unit_square());
  styled(a.s, shadow);
  a.s.paint_with(shadow, true, a.s.soft_picture(a.host, {.1, .1}));
  const auto built = a.built();
  ASSERT_TRUE(built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  const SelfCheckAs checked(true);
  Worker w(o);
  std::set<ir::Hash> pictures;
  for (std::int64_t f = 0; f < 5; ++f) {
    const auto d = described(w, f);
    ASSERT_TRUE(d);
    const auto& draws = d->overlay[0]->draws;
    const auto painted = std::ranges::find_if(draws, [](const Draw2* x) { return x->picture != nullptr; });
    ASSERT_NE(painted, draws.end());
    EXPECT_EQ((*painted)->picture->soft->content->draws.size() + 2, draws.size()) << "all that the group has, and the shadow's stroke beside";
    pictures.insert((*painted)->picture->soft->hash);
  }
  EXPECT_EQ(pictures.size(), 5u);
}

TEST(FlatCopies, CountInTheBoxOfTheirGroup) {
  // A square that is as large as the group that holds them is at each instant, and one that is as large as the Copies' own
  // box in its parent.
  RowsOf r;
  r.place = kFlowing;
  r.turn = [](Builder& b, E x) { return std::vector<E>{x * .3 + b.time()}; };
  r.size = [](Builder& b, E x) { return std::vector<E>{b.constant(.2) + x * .1, b.constant(.5)}; };
  for (const bool in_frame : {false, true})
    for (const C channel : {C::PointsBox, C::AnchorBox})
      expect_the_same_picture(r, in_frame ? "a box in the group's space" : "a box in the scene's", [](Twice& t) {
        const std::uint32_t g = t.s.group();
        t.s.base(g, P::Translation, constant({.5, 0, 0}));
        return g;
      }, [&](Twice& t) {
        const std::uint32_t of = in_frame ? t.copies : t.host, frame = in_frame ? t.host : eval::kWorldFrame;
        const std::uint32_t bounds = t.s.path(0, unit_square());
        styled(t.s, bounds);
        const auto side = [&](std::uint32_t k) { return read(t.s, of, channel, k, P::Translation, false, frame); };
        t.s.base(bounds, P::Translation, expr({((side(0) + side(3)) * .5).id, ((side(1) + side(4)) * .5).id, t.s.b.constant(0).id}));
        t.s.base(bounds, P::Scale, expr({((side(3) - side(0)) * .5).id, ((side(4) - side(1)) * .5).id, t.s.b.constant(1).id}));
      });
}

TEST(FlatCopies, GoByTheTimeOfWhatHoldsThem) {
  // In a group that is held on threes, one that is late and slow, and one that is both, whose box something outside follows.
  RowsOf r;
  r.place = kFlowing;
  r.turn = [](Builder& b, E x) { return std::vector<E>{x * .3 + b.time()}; };
  r.own[0] = {{P::FillColor, [](Builder& b, E x) { return std::vector<E>{x / 9., b.time(), sin(x)}; }}};
  for (const int how : {1, 2, 3})
    expect_the_same_picture(r, how == 1 ? "held" : how == 2 ? "slow" : "held and slow", [&](Twice& t) {
      const std::uint32_t g = t.s.group();
      const auto say = [](E e) {
        auto out = std::make_unique<S::ExprRefT>();
        out->outputs = {e.id};
        return out;
      };
      if (how & 1) t.s.pkg->composition->nodes[g]->shown_frame = say(floor(t.s.b.param(0) / 3.) * 3.);
      if (how & 2) t.s.pkg->composition->nodes[g]->own_time = say(t.s.b.time() * .5 - .05);
      return g;
    }, [&](Twice& t) {
      const std::uint32_t bounds = t.s.path(0, unit_square());
      styled(t.s, bounds);
      const auto side = [&](std::uint32_t k) { return read(t.s, t.host, C::PointsBox, k, P::Translation, false, eval::kWorldFrame); };
      t.s.base(bounds, P::Translation, expr({((side(0) + side(3)) * .5).id, ((side(1) + side(4)) * .5).id, t.s.b.constant(0).id}));
      t.s.base(bounds, P::Scale, expr({((side(3) - side(0)) * .5).id, ((side(4) - side(1)) * .5).id, t.s.b.constant(1).id}));
    });
}

// Writes flow-<rows>-copies.pdl and flow-<rows>-nodes.pdl to the directory COPIES_OUT, for `pld-scene describe`: a thing of
// two pieces (a filled square and a stroked curve) that goes along a wave, turns and fades, for each row.
TEST(FlatCopies, DISABLED_WriteThoseThatAreTimed) {
  const char* const out = std::getenv("COPIES_OUT");
  ASSERT_TRUE(out);
  for (const std::uint32_t rows : {10u, 1000u, 10000u})
    for (const bool as_copies : {true, false}) {
      eval::test::Rows s;
      const auto along = [&](E r) { return r / double(rows) + s.b.time() * .1 - floor(r / double(rows) + s.b.time() * .1); };
      const auto place = [&](E r) { return std::vector<E>{along(r) * 12. - 6., sin(along(r) * 9.) * 2. + sin(r * 7.) * .5}; };
      const auto turn = [&](E r) { return r + s.b.time() * 2.; };
      const auto fade = [&](E r) { return min(s.b.constant(1), min(along(r) * 10., (s.b.constant(1) - along(r)) * 10.)); };
      const auto pieces = [&](std::uint32_t at, E opacity) {
        const std::uint32_t square = s.path(at, unit_square());
        styled(s, square, 0);
        s.base(square, P::Scale, constant({.03, .03, 1}));
        s.base(square, P::Opacity, expr({opacity.id}));
        const std::uint32_t line = s.expr_path(at, path_verbs({S::PathVerb::MoveTo, S::PathVerb::LineTo, S::PathVerb::LineTo}),
                                               {s.b.constant(0), s.b.constant(0), s.b.constant(-.1), s.b.constant(.02), s.b.constant(-.2), s.b.constant(0)});
        styled(s, line, 0.01, 0);
      };
      if (as_copies) {
        const std::uint32_t table = s.table(rows);
        s.formula(table, "at", place(s.b.param(0)), Kind::Place);
        s.formula(table, "turn", {turn(s.b.param(0))});
        s.formula(table, "fade", {fade(s.b.param(0))});
        S::CopiesT c;
        c.table = table, c.place = 0, c.turn = 1;
        S::NodeKindUnion u;
        u.Set(std::move(c));
        const std::uint32_t copies = s.add(std::move(u), 0, "Copies");
        pieces(s.group(copies), s.b.column(s.reads(table, 2)));
      } else {
        for (std::uint32_t r = 0; r < rows; ++r) {
          const E row = s.b.constant(r);
          const std::uint32_t one = s.group();
          const std::vector<E> at = place(row);
          s.base(one, P::Translation, expr({at[0].id, at[1].id, s.b.constant(0).id}));
          s.base(one, P::Angle, expr({turn(row).id}));
          pieces(one, fade(row));
        }
      }
      s.t().root = s.frames(120);
      const auto built = build(s);
      ASSERT_TRUE(built);
      std::ofstream(std::string(out) + "/flow-" + std::to_string(rows) + (as_copies ? "-copies.pdl" : "-nodes.pdl"), std::ios::binary)
          .write(reinterpret_cast<const char*>(built->file.data()), std::streamsize(built->file.size()));
    }
}

TEST(FlatCopies, StandStillWithTheirTable) {
  // Until frame 12 a tracker holds that a column reads; the thing itself holds too.
  eval::test::Rows s;
  Spans span{s, {}};
  const auto t = tracker(s);
  s.base(t, P::Value, constant({0, 0}));
  s.tween(t, P::Value, span(12, 4), constant({0, 0}), constant({1, 0}));
  const std::uint32_t table = s.table(500);
  s.formula(table, "at", {s.b.param(0) * .01 + read(s, t, C::Property, 0, P::Value), s.b.constant(0)}, Kind::Place);
  S::CopiesT c;
  c.table = table, c.place = 0;
  S::NodeKindUnion u;
  u.Set(std::move(c));
  const std::uint32_t copies = s.add(std::move(u), 0, "Copies");
  const std::uint32_t thing = s.group(copies), wave = s.expr_path(thing, path_verbs({S::PathVerb::MoveTo, S::PathVerb::LineTo}),
                                                                 {s.b.constant(0), s.b.constant(0), s.b.constant(1), read(s, t, C::Property, 0, P::Value)});
  styled(s, s.path(thing, unit_square()));
  styled(s, wave, .05, 0);
  const std::uint32_t shaded = s.path(thing, unit_square());
  styled(s, shaded, 0);
  s.paint_with(shaded, true, s.gradient<S::LinearGradientT>(s.stop_list({{0, {1, 0, 0}}, {1, {0, 0, 1}}}), {0, 0, 0}, {1, 0, 0}));
  const std::uint32_t other = s.path(0, unit_square());
  styled(s, other);
  s.tween(other, P::Translation, span(0, 20), constant({0, 0, 0}), constant({1, 0, 0}));
  span.finish(20);
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  Worker w(o);
  const auto first = described(w, 0);
  ASSERT_TRUE(first);
  EXPECT_EQ(first->overlay[0]->draws.size(), 2002u);
  const auto made = [&](std::int64_t f) {
    const auto before = w.counts().records_made;
    EXPECT_TRUE(described(w, f));
    return w.counts().records_made - before;
  };
  if (!ir::self_check()) {
    for (std::int64_t f = 1; f < 12; ++f) EXPECT_EQ(made(f), 2u) << f << ": only what moves beside them is written again";
    EXPECT_EQ(made(14), 2002u);
    EXPECT_EQ(made(17), 2002u);
    EXPECT_EQ(made(18), 2u);
  }
  // What was kept is what a frame drawn alone has, when the frame that made it is gone.
  for (const std::int64_t f : {2, 11, 13, 19}) {
    Worker alone(o);
    const auto kept = described(w, f), fresh = described(alone, f);
    ASSERT_TRUE(kept && fresh);
    const auto x = shown(*kept->overlay[0]), y = shown(*fresh->overlay[0]);
    ASSERT_EQ(x.size(), y.size());
    for (std::size_t d = 0; d < x.size() && !::testing::Test::HasFailure(); ++d) expect_alike(x[d], y[d], std::to_string(f) + ": draw " + std::to_string(d));
  }
}

TEST(FlatCopies, AreWhereTheirTableStandsAlongItsSamples) {
  // Held for 6 frames, taken from its first sample to its last over 12, and held again; a square follows the box of them.
  eval::test::Rows s;
  Spans span{s, {}};
  const std::uint32_t table = s.table(2);
  s.column(table, "at", Kind::Place, 2, S::ColumnSource::Sampled);
  s.samples(table, {{0, 0, 1, 0, 1, 0, 2, 0, 2, 0, 3, 0, 3, 0, 4, 0}}, 4);
  s.along(table, s.b.constant(0));
  s.tween(table, P::SampleTime, span(6, 12), constant({0}), constant({3. / 24}));
  S::CopiesT c;
  c.table = table, c.place = 0;
  S::NodeKindUnion u;
  u.Set(std::move(c));
  const std::uint32_t copies = s.add(std::move(u), 0, "Copies");
  styled(s, s.path(copies, unit_square()), 0);
  const std::uint32_t follows = s.path(0, unit_square());
  styled(s, follows, 0);
  s.base(follows, P::Translation, expr({read(s, copies, C::PointsBox, 0, P::Translation, false, eval::kWorldFrame).id, s.b.constant(0).id, s.b.constant(0).id}));
  span.finish(30);
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  Worker w(o), back(o);
  std::vector<ir::Hash> h;
  for (std::int64_t f = 0; f < 30; ++f) {
    const auto d = described(w, f);
    ASSERT_TRUE(d);
    h.push_back(d->digest);
    const auto draws = shown(*d->overlay[0]);
    ASSERT_EQ(draws.size(), 3u);
    const double gone = std::clamp(double(f - 6) / 12, 0., 1.) * 3;  // the sample there
    const double unit = draws[1].transform[4] - draws[0].transform[4];
    EXPECT_NEAR((draws[0].transform[4] - draws[2].transform[4]) / unit, draws[0].transform[4] == draws[2].transform[4] ? 0 : 1, 1e-5) << f << ": the box is not theirs";
    if (f) EXPECT_NEAR(std::fabs(draws[0].transform[4] - shown(*described(back, 0)->overlay[0])[0].transform[4]) / std::fabs(unit), gone, 1e-4) << f;
  }
  EXPECT_EQ(std::set<ir::Hash>(h.begin(), h.begin() + 7).size(), 1u);
  EXPECT_EQ(std::set<ir::Hash>(h.begin() + 6, h.begin() + 19).size(), 13u);
  EXPECT_EQ(std::set<ir::Hash>(h.begin() + 18, h.end()).size(), 1u);
  for (std::int64_t f = 30; f-- > 0;) EXPECT_EQ(described(back, f)->digest, h[std::size_t(f)]) << f;
}

TEST(FlatCopies, EveryModeGivesOnePicture) {
  RowsOf r;
  r.place = kFlowing;
  r.shown = [](Builder& b, E x) { return std::vector<E>{sin(x * 2. + b.time() * 9.)}; };
  r.own[0] = {{P::FillColor, [](Builder& b, E x) { return std::vector<E>{x / 9., b.time(), sin(x)}; }}};
  Twice s(r, true, [](Twice& t) {
    const std::uint32_t view = t.s.group();
    t.s.pkg->composition->view_group = view;
    t.s.tween(view, P::Scale, t.span(1, 12), constant({1, 1, 1}), constant({1.5, 1.5, 1}));
    return view;
  });
  const auto built = s.built();
  ASSERT_TRUE(built);
  expect_same("copies in 2D", *built, true);
}

/// What an author does to a drawing, done to node `n`: the copies of one, or the group of all that stands for them.
struct Done {
  std::string name;
  std::function<void(Twice&, std::uint32_t n)> to;
  bool blended = false, seen = false;  // `seen`: before a camera, in a view group that moves
};
S::NodeT& the(Twice& t, std::uint32_t n) { return *t.s.pkg->composition->nodes[n]; }
void stands(Twice& t, std::uint32_t n, S::Stands how) {
  auto w = std::make_unique<S::WorldLayerT>();
  w->stands = how, w->shutter = S::LayerShutter::Blurred;
  w->laid_out_at = std::make_unique<S::TimeAnchor>(scene_start());
  the(t, n).world.push_back(std::move(w));
}
const Done kDone[] = {
    {"isolated", [](Twice& t, std::uint32_t n) { the(t, n).isolate = true; }, true},
    {"faded as one", [](Twice& t, std::uint32_t n) { t.s.base(n, P::LayerOpacity, constant({.5})); }},
    {"fading as one", [](Twice& t, std::uint32_t n) { t.s.tween(n, P::LayerOpacity, t.span(3, 9), constant({0}), constant({1})); }, true},
    {"isolated and fading", [](Twice& t, std::uint32_t n) { the(t, n).isolate = true, t.s.tween(n, P::Opacity, t.span(3, 9), constant({1}), constant({0})); }, true},
    {"blending", [](Twice& t, std::uint32_t n) { the(t, n).blend = S::BlendMode::Multiply; }, true},
    {"adding its light", [](Twice& t, std::uint32_t n) { the(t, n).blend = S::BlendMode::Plus, t.s.tween(n, P::Opacity, t.span(3, 9), constant({1}), constant({.2})); }},
    {"darkened", [](Twice& t, std::uint32_t n) { t.s.base(n, P::Brightness, constant({.5})); }},
    {"darkening", [](Twice& t, std::uint32_t n) { t.s.tween(n, P::Brightness, t.span(3, 9), constant({1}), constant({.2})); }},
    {"the mask of its group", [](Twice& t, std::uint32_t n) { the(t, n).part = S::Part::Mask, t.s.tween(n, P::Opacity, t.span(3, 9), constant({1}), constant({.2})); }},
    {"a source for a picture", [](Twice& t, std::uint32_t n) { the(t, n).part = S::Part::Source, t.s.whole_picture(t.host, t.s.soft_picture(n, {.1, .1})); }},
    {"with a glow", [](Twice& t, std::uint32_t n) { t.s.whole_picture(t.host, t.s.soft_picture(n, {.2, .2}), .8); }},
    {"with a shadow", [](Twice& t, std::uint32_t n) {
       const std::uint32_t shadow = t.s.whole_picture(t.host, t.s.soft_picture(n, {.1, .05}, true), .4);
       t.s.base(shadow, P::Translation, constant({.1, -.1, 0})), t.s.base(shadow, P::ZIndex, constant({-1}));
     }, true},
    {"painted beside another", [](Twice& t, std::uint32_t n) {
       const std::uint32_t apart = t.s.group(0), other = t.s.path(apart, unit_square());
       styled(t.s, other), styled(t.s, t.s.path(apart, unit_square()));
       the(t, n).order_by.emplace_back(other, S::OrderSide::InFront);
       t.s.tween(n, P::Order, t.span(6, 0), constant({0}), constant({1}));
       t.s.tween(apart, P::Opacity, t.span(3, 9), constant({1}), constant({.2}));
     }},
    {"with another painted beside it", [](Twice& t, std::uint32_t n) {
       const std::uint32_t other = t.s.path(t.s.group(0), unit_square());
       styled(t.s, other);
       the(t, other).order_by.emplace_back(n, S::OrderSide::Behind);
       t.s.base(other, P::Order, constant({1}));
     }},
    {"fixed to the frame", [](Twice& t, std::uint32_t n) { stands(t, n, S::Stands::Fixed), t.s.base(n, P::WorldChoice, constant({1})); }, false, true},
    {"fixed to the frame, what is in it blending", [](Twice& t, std::uint32_t n) { stands(t, n, S::Stands::Fixed), t.s.base(n, P::WorldChoice, constant({1})); }, true, true},
    {"fixed to the frame, blending and faded", [](Twice& t, std::uint32_t n) {
       stands(t, n, S::Stands::Fixed), t.s.base(n, P::WorldChoice, constant({1}));
       the(t, n).blend = S::BlendMode::Multiply, t.s.base(n, P::LayerOpacity, constant({.5}));
     }, true, true},
    {"in the world", [](Twice& t, std::uint32_t n) { stands(t, n, S::Stands::World), t.s.base(n, P::WorldChoice, constant({1})), t.s.base(n, P::Distance, constant({15})); }, false, true},
    {"going into the world", [](Twice& t, std::uint32_t n) {
       stands(t, n, S::Stands::Fixed), stands(t, n, S::Stands::World), t.s.base(n, P::Distance, constant({15}));
       t.s.tween(n, P::WorldChoice, t.span(6, 0), constant({1}), constant({2}));
     }, false, true},
    {"in the world, adding a light that fades", [](Twice& t, std::uint32_t n) {
       stands(t, n, S::Stands::World), t.s.base(n, P::WorldChoice, constant({1})), t.s.base(n, P::Distance, constant({15}));
       the(t, n).blend = S::BlendMode::Plus, t.s.base(n, P::LayerOpacity, constant({.5})), t.s.tween(n, P::Opacity, t.span(3, 9), constant({1}), constant({.2}));
     }, false, true},
};
std::uint32_t before_a_camera(Twice& t) {
  const std::uint32_t view = t.s.group();
  t.s.pkg->composition->view_group = view;
  t.s.tween(view, P::Scale, t.span(1, 12), constant({1, 1, 1}), constant({1.5, 1.5, 1}));
  t.s.tween(view, P::Translation, t.span(1, 5), constant({0, 0, 0}), constant({1, 2, 0}));
  const std::uint32_t camera = t.s.camera();
  t.s.base(camera, P::VerticalFov, constant({2 * std::atan(4.0 / 20)}));
  t.s.base(camera, P::Translation, constant({0, 0, 20}));
  return t.s.group(view);
}

TEST(FlatCopies, TakeWhatIsDoneToADrawing) {
  RowsOf r;
  r.place = kFlowing;
  r.own[0] = {{P::Opacity, [](Builder& b, E x) { return std::vector<E>{b.constant(1) - x / 9.}; }}};
  for (const Done& done : kDone) {
    r.blended = done.blended;
    expect_the_same_picture(r, done.name, [&](Twice& t) { return done.seen ? before_a_camera(t) : t.s.group(); }, [&](Twice& t) { done.to(t, t.copies); });
  }
}

TEST(FlatCopies, StandBeforeALamp) {
  // What they cover takes one lamp from a wall, in black whatever their colours, and they are the glass before another, in their own.
  RowsOf r;
  r.place = kFlowing;
  r.own[0] = {{P::FillColor, [](Builder& b, E x) { return std::vector<E>{x / 9., b.time(), x / 18.}; }}, {P::FillOpacity, [](Builder&, E x) { return std::vector<E>{x / 9.}; }}};
  std::size_t seen = 0;
  const auto wall = [&](Twice& t) {
    const std::uint32_t wall = t.s.path(0, unit_square());
    styled(t.s, wall, 0);
    const E zero = t.s.b.constant(0), one = t.s.b.constant(1);
    const auto paint = t.s.form_paint(t.s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}}), {.3, .2, .1});
    const auto moon = t.s.form_lamp({1, 1, 2}), candle = t.s.form_lamp({-1, 1, 2}), stops = t.s.stop_list({{0, {1, 1, 1}}, {1, {0, 0, 0}, 0}});
    t.s.form_light(paint, moon, stops), t.s.form_light(paint, candle, stops);
    auto& shade = t.s.cast(paint, t.copies);
    shade.picture = t.s.soft_picture(t.copies, {.1, .1}, true), shade.height = .5, shade.lamp = moon;
    auto& glass = t.s.cast(paint, t.host);
    glass.picture = t.s.soft_picture(t.host, {.1, .1}), glass.height = .5, glass.lamp = candle, glass.inverse = true;
    t.s.paint_with(wall, true, paint);
  };
  expect_the_same_picture(r, "before a lamp", [](Twice& t) { return t.s.group(); }, wall);
  Twice a(r, true, [](Twice& t) { return t.s.group(); }, wall);
  const auto built = a.built();
  ASSERT_TRUE(built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  Worker w(o);
  const auto d = described(w, 7);
  ASSERT_TRUE(d);
  for (const Draw2* x : d->overlay[0]->draws)
    if (x->form) {
      const auto &shade = x->form->casters.at(0).picture->soft->content->draws, &glass = x->form->casters.at(1).picture->soft->content->draws;
      for (const Draw2& y : shade)
        if (y.paint == PaintKind::Solid) EXPECT_EQ(std::tuple(y.color[0], y.color[1], y.color[2]), std::tuple(0.f, 0.f, 0.f));
      EXPECT_TRUE(std::ranges::any_of(glass, [](const Draw2& y) { return y.color[1] > 0; }));
      seen += shade.size();
    }
  EXPECT_GT(seen, 4u);
}

TEST(FlatCopies, BlendWhereEachIsOneDraw) {
  // A fill that each copy has its own share of, and no stroke.
  RowsOf r;
  r.place = kFlowing;
  r.made = [](Twice& t, std::uint32_t at, std::optional<std::uint32_t> row) {
    const std::uint32_t square = t.s.path(at, unit_square());
    styled(t.s, square, 0);
    the(t, square).blend = S::BlendMode::Multiply;
    t.own(square, {P::FillOpacity, [](Builder&, E x) { return std::vector<E>{x / 9.}; }}, row);
  };
  expect_the_same_picture(r, "a fill of its own that multiplies");
}

TEST(FlatCopies, KnowWhichOfThemIsDrawnByItsPoints) {
  // Which of what is copied some step of a frame draws cut is said by the frame's steps together, and by no change of the
  // scene: one is cut at the end of frame 3 alone, one from within frame 5 on, one at the end of 6, another at that of 7,
  // and one in the middle of 9. Nothing else ever changes.
  for (const bool as_copies : {true, false})
    for (const int where : {0, 1, 2, 3, 4}) {
      RowsOf r;
      r.rows = 3;
      r.made = [](Twice& t, std::uint32_t at, std::optional<std::uint32_t>) {
        at = t.s.group(at);
        for (const auto& [from, until] : {std::pair(3.7, 4.), std::pair(5.2, 1000.), std::pair(6.7, 7.), std::pair(7.7, 8.), std::pair(9.3, 9.7)}) {
          const std::uint32_t square = t.s.path(at, unit_square());
          styled(t.s, square);
          t.cut(square, from, until);
        }
      };
      Twice t(r, as_copies, [&](Twice& x) {
        if (where == 0) return x.s.group();
        if (where == 4) {
          const std::uint32_t mover = x.s.path(0, unit_square());
          styled(x.s, mover);
          x.s.tween(mover, P::Translation, x.span(1, 12), constant({0, 0, 0}), constant({1, 0, 0}));
          return x.s.group();
        }
        if (where == 3) return before_a_camera(x);
        const std::uint32_t view = x.s.group();
        x.s.pkg->composition->view_group = view;
        const std::uint32_t camera = x.s.camera(), layer = x.s.group(view);
        x.s.base(camera, P::VerticalFov, constant({2 * std::atan(4.0 / 20)})), x.s.base(camera, P::Translation, constant({0, 0, 20}));
        stands(x, layer, where == 1 ? S::Stands::World : S::Stands::Fixed);
        x.s.base(layer, P::Distance, constant({15})), x.s.base(layer, P::WorldChoice, constant({1}));
        return layer;
      });
      // Hold what Twice turns.
      std::erase_if(t.s.pkg->composition->tracks, [&](const auto& track) { return track->node == t.copies; });
      const auto built = t.built();
      ASSERT_TRUE(built);
      const auto o = open(*built);
      ASSERT_TRUE(o);
      for (const bool check : {false, true})
        for (const std::uint32_t steps : {1u, 4u, 8u}) {
          const SelfCheckAs checked(check);
          Worker w(o);
          for (const std::int64_t f : {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 3, 4, 9, 4, 0}) {
            Worker alone(o);
            const auto walked = described(w, f, steps), fresh = described(alone, f, steps);
            ASSERT_TRUE(walked && fresh);
            EXPECT_EQ(walked->digest, fresh->digest) << (as_copies ? "copies" : "ordinary nodes") << ", " << (where == 0 ? "flat" : where == 1 ? "in the world" : where == 2 ? "fixed to the frame" : where == 3 ? "under a camera that moves" : "beside one that moves")
                                                     << ": frame " << f << " at " << steps << " steps";
          }
        }
    }
}

/// Things made at random, in random places, with something done to all their copies: the pictures that ordinary nodes give,
/// and each frame whatever was drawn before it.
TEST(FlatCopies, AnyThingCopiedIsTheNodesThatItStandsFor) {
  for (std::uint32_t seed = 0; seed < (kSanitized ? 6u : 60u); ++seed) {
    std::mt19937 rng(seed);
    const auto pick = [](std::mt19937& g, int n) { return int(g() % std::uint32_t(n)); };
    const auto real = [](std::mt19937& g, double a, double b) { return a + (b - a) * double(g() % 1000) / 1000; };
    RowsOf r;
    r.rows = 2 + std::uint32_t(pick(rng, 5));
    r.place = kFlowing;
    if (pick(rng, 2)) r.turn = [](Builder& b, E x) { return std::vector<E>{x * .3 + b.time()}; };
    if (pick(rng, 2)) r.size = [](Builder& b, E x) { return std::vector<E>{b.constant(.4) + x * .1}; };
    if (pick(rng, 3) == 0) r.shown = [](Builder& b, E x) { return std::vector<E>{sin(x * 2. + b.time() * 9.)}; };
    const Done* const done = pick(rng, 3) ? &kDone[pick(rng, int(std::size(kDone)))] : nullptr;
    const bool seen = done ? done->seen : pick(rng, 2), blends = done ? done->blended : pick(rng, 2);
    const std::uint32_t kind = std::uint32_t(rng());
    r.made = [&](Twice& t, std::uint32_t at, std::optional<std::uint32_t> row) {
      std::mt19937 g(kind);  // the same thing for every row, and for what is copied
      std::vector<std::uint32_t> groups{t.s.group(at)};
      const auto moving = [&](std::uint32_t n) {
        const auto span = [&] {
          const int from = pick(g, 14), length = pick(g, 4) ? 1 + pick(g, 5) : 0;
          return t.span(from, length);
        };
        if (pick(g, 4) == 0) t.s.tween(n, P::Translation, span(), constant({0, 0, 0}), constant({real(g, -1, 1), real(g, -1, 1), 0}));
        if (pick(g, 5) == 0) t.s.tween(n, P::Angle, span(), constant({0}), constant({real(g, -1, 1)}));
        if (pick(g, 6) == 0) t.s.tween(n, P::Visible, span(), constant({1}), constant({0}));
        if (pick(g, 6) == 0) t.s.tween(n, P::ZIndex, span(), constant({0}), constant({real(g, -2, 2)}));
        if (pick(g, 6) == 0) t.s.tween(n, P::StrokeScale, span(), constant({1}), constant({real(g, .5, 2)}));
        if (pick(g, 6) == 0) t.s.base(n, P::Brightness, constant({real(g, 0, 1)}));
        if (pick(g, 3) == 0) t.own(n, {P::Opacity, [by = real(g, 1, 9)](Builder& b, E x) { return std::vector<E>{b.constant(1) - x / by}; }}, row);
        else if (pick(g, 5) == 0) t.s.tween(n, P::Opacity, span(), constant({1}), constant({real(g, 0, 1)}));
      };
      const auto trimmed = [&](std::uint32_t n) {
        const double from = pick(g, 14) + .2 + .25 * pick(g, 4);
        if (const int how = pick(g, 4); how == 0) t.s.tween(n, P::TrimEnd, t.span(pick(g, 10), 1 + pick(g, 6)), constant({real(g, 0, .5)}), constant({1}));
        else if (how < 3) t.cut(n, from, how == 1 ? std::ceil(from) : from + real(g, .3, 6), real(g, .1, .9));
      };
      const int parts = 3 + pick(g, 5);
      for (int k = 0; k < parts; ++k) {
        const std::uint32_t in = groups[std::size_t(pick(g, int(groups.size())))];
        std::uint32_t n = 0;
        switch (pick(g, 6)) {
          case 0:
            groups.push_back(n = t.s.group(in));
            moving(n);
            continue;
          case 1:
            t.words.push_back(three_items(t.s, true, in));
            t.s.base(t.words.back().node, P::Scale, constant({.4, .4, 1}));
            for (const std::uint32_t glyph : t.words.back().glyphs) moving(glyph), trimmed(glyph);
            continue;
          case 2:
            n = t.s.expr_path(in, path_verbs({S::PathVerb::MoveTo, S::PathVerb::LineTo, S::PathVerb::LineTo}),
                              {t.s.b.constant(0), t.s.b.time(), t.s.b.constant(1), t.s.b.constant(.5), t.s.b.constant(1.5), -t.s.b.time()});
            styled(t.s, n, .03, 0);
            trimmed(n);
            break;
          case 3:
            n = t.s.path(in, unit_square());
            styled(t.s, n, 0, real(g, .1, 1));
            if (blends && pick(g, 2)) the(t, n).blend = S::BlendMode::Multiply;
            if (pick(g, 2)) t.own(n, {P::FillOpacity, [](Builder&, E x) { return std::vector<E>{x / 6.}; }}, row);
            else if (pick(g, 2)) t.s.paint_with(n, true, t.shade);
            break;
          default:
            n = t.s.path(in, unit_square());
            styled(t.s, n, .04, pick(g, 2) ? .5 : 0);
            trimmed(n);
            if (pick(g, 3) == 0) t.own(n, {P::StrokeColor, [](Builder& b, E x) { return std::vector<E>{x / 9., b.time(), sin(x)}; }}, row);
        }
        t.s.base(n, P::Scale, constant({real(g, .2, 1), real(g, .2, 1), 1}));
        moving(n);
      }
      styled(t.s, t.s.path(groups[0], unit_square()), .02, .3);
    };
    expect_the_same_picture(r, "seed " + std::to_string(seed) + (done ? ", " + done->name : ""), [&](Twice& t) { return seen ? before_a_camera(t) : t.s.group(); },
                            [&](Twice& t) { if (done) done->to(t, t.copies); });
    if (::testing::Test::HasFailure()) return;
  }
}

TEST(FlatCopies, NameTheCurveThatIsNotResolved) {
  eval::test::Rows s;
  const std::uint32_t table = s.table(3);
  S::CopiesT c;
  c.table = table;
  S::NodeKindUnion u;
  u.Set(std::move(c));
  const std::uint32_t copies = s.add(std::move(u), 0, "Copies"), square = s.path(copies, unit_square());
  styled(s, square);
  s.overdash(square);
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  Worker w(o);
  ir::Diagnostics d;
  EXPECT_FALSE(w.describe(0, {1}, d));
  EXPECT_NE(messages(d).find("node " + std::to_string(square)), std::string::npos) << messages(d);
}

}  // namespace
}  // namespace palladion::scene::test
