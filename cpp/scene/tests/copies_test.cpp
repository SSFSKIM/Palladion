// Copies of nodes for the rows of a table (package.fbs Copies, description.h Copied): what a frame says of them, when one
// frame's is another's, and that what stands still is shared.
#include <gtest/gtest.h>

#include <set>

#include "around.h"
#include "corpus.h"
#include "palladion/scene/moments.h"
#include "palladion/eval/shaders.h"
#include "program.h"
#include "table_build.h"

namespace palladion::scene::test {
namespace {

using eval::test::Kind;
using eval::test::kStep;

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

TEST(SceneCopies, AMiddleHasTheRowsOfAllThreeMoments) {
  Field s;
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto o = open(*built);
  ASSERT_TRUE(o);
  Worker w(o);
  const std::int64_t moving = at_sample(*o, 1.2);
  const auto two = described(w, moving, 2), three = described(w, moving, 3);
  ASSERT_TRUE(two && three);
  const auto middle = with_middle(*two, three.get());
  ASSERT_TRUE(middle);
  const Run3& run = *middle->scene3->runs[0].run;
  EXPECT_TRUE(run.copied);
  EXPECT_EQ(run.steps, 3u);
  EXPECT_EQ(run.draws[0].copied->places->hash, three->scene3->draw(0).copied->places->hash);
  EXPECT_NE(middle->scene3->hash, two->scene3->hash);
  EXPECT_FALSE(with_middle(*two)) << "the rows at the middle don't follow from those at the two";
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

}  // namespace
}  // namespace palladion::scene::test
