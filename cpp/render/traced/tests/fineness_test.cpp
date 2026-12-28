// Into how many moments a shutter is divided: by how far things go in the picture, whatever carries them; and that what is worked out of a table's rows
// on the processor is where the rows are.
#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <numbers>
#include <tuple>

#include "palladion/render/rows/rows.h"
#include "palladion/render/traced/traced.h"
#include "palladion/scene/frame_program.h"
#include "table_build.h"

namespace palladion::render::traced {
namespace {

using namespace eval::test;
using eval::E;
S::ValueUnion said(std::vector<std::uint32_t> of) { return eval::test::expr(std::move(of)); }  // render::expr is a namespace
using P = schema::PropertyId;
using U = std::uint32_t;

// Seen from nine metres above, where a picture 1080 px high is nine of them.
struct Film : Rows {
  Film() {
    eye = camera();
    base(eye, P::Translation, constant({0, 0, 9})), base(eye, P::VerticalFov, constant({2 * std::atan(.5)}));
    base(light(), P::Illuminance, constant({2}));
    way = frames(1);
    t().root = par({way, frames(4)});
  }
  U block(U parent = 0) {
    const U n = mesh(parent);
    pkg->composition->nodes[n]->domain = S::RadiometricDomain::SceneReferred;
    return n;
  }
  U copies(U table, U place) {
    S::CopiesT c;
    c.table = table, c.place = place;
    S::NodeKindUnion k;
    k.Set(std::move(c));
    return add(std::move(k), 0, "Copies");
  }
  std::shared_ptr<const scene::FrameDescription> described(U steps = 8) {
    const auto built = eval::test::build(*this);
    if (!built) return nullptr;
    ir::Diagnostics d;
    const auto opened = scene::OpenedScene::open(built->file, d);
    EXPECT_TRUE(opened) << messages(d);
    if (!opened) return nullptr;
    auto out = scene::Worker(opened, {.all_light = true}).describe(0, {steps, 180}, d);
    EXPECT_TRUE(out) << messages(d);
    return out;
  }
  U eye = 0, way = 0;  // `way`: the first frame, of whose first half the shutter is open
};
std::optional<std::array<float, 6>> small(U) { return std::array<float, 6>{-.01f, -.01f, -.01f, .01f, .01f, .01f}; }
Fineness of(Film& f, U steps = 8, const AboutDraw& about = small) {
  const auto d = f.described(steps);
  return d ? fineness(*d, {1920, 1080}, about) : Fineness{0, NAN};
}

TEST(Fineness, FollowsFromHowFarThingsGo) {
  Film still;
  still.block();
  EXPECT_EQ(of(still).sets, 1u);
  EXPECT_EQ(of(still).pixels, 0);
  // So many metres while the shutter is open, 120 px each.
  for (const auto& [metres, sets] : {std::pair{.05, 1u}, {.1, 2u}, {.5, 8u}, {8., 32u}}) {
    Film f;
    f.tween(f.block(), P::Translation, f.way, constant({-metres, 0, 0}), constant({metres, 0, 0}));
    const Fineness got = of(f);
    EXPECT_NEAR(got.pixels, metres * 120 / 8, .02 * metres * 120 / 8);
    EXPECT_EQ(got.sets, sets) << metres;
    EXPECT_EQ(of(f, 4).sets, 1u) << "who asks for four pictures gets four";
  }
  // What turns goes as far as it is wide.
  Film turns;
  const E angle = turns.b.time() * 60.0;  // half a radian
  turns.base(turns.block(), P::Rotation, said({turns.b.constant(0).id, turns.b.constant(0).id, eval::sin(angle * .5).id, eval::cos(angle * .5).id}));
  EXPECT_LT(of(turns).pixels, .2);
  EXPECT_NEAR(of(turns, 8, [](U) { return std::array<float, 6>{0, 0, 0, 2, 0, 0}; }).pixels, 2 * 120 * .5 / 8, .2);
}

TEST(Fineness, OfCopiesACameraAndALamp) {
  // The rows of a table at places that are stored, and that a formula works out.
  for (const bool formula : {false, true}) {
    Film f;
    const U rows = f.table(3);
    if (formula) {
      const E row = f.b.param(0);
      f.formula(rows, "at", {row - 1.0, f.b.time() * 60.0 * row * .5, f.b.constant(0)}, Kind::Place);
    } else {
      f.column(rows, "at", Kind::Place, 3, S::ColumnSource::Sampled);
      f.samples(rows, {{-1, 0, 0, 0, 0, 0, 1, 0, 0}});
      f.samples(rows, {{-1, 0, 0, 0, 1.25, 0, 1, 2.5, 0}});  // a 24th of a second later: half a metre in the shutter's 120th
    }
    f.block(f.copies(rows, 0));
    const Fineness got = of(f);
    EXPECT_NEAR(got.pixels, 7.5, .2) << formula;
    EXPECT_EQ(got.sets, 8u) << formula;
  }
  // One that is back where it was before the shutter closes: from step to step it goes half a metre's part of the way round at the most.
  Film swings_back;
  const U back = swings_back.table(3);
  swings_back.formula(back, "at", {eval::sin(swings_back.b.time() * (2 * std::numbers::pi * 120)) * .5, swings_back.b.param(0), swings_back.b.constant(0)}, Kind::Place);
  swings_back.block(swings_back.copies(back, 0));
  EXPECT_NEAR(of(swings_back).pixels, std::sin(std::numbers::pi / 8) * 120, .2);
  // The world as a camera turns by a tenth of a radian; and one that goes by what stands near.
  Film turned;
  turned.block();
  const E angle = turned.b.time() * 12.0;
  turned.base(turned.eye, P::Rotation, said({turned.b.constant(0).id, turned.b.constant(0).id, eval::sin(angle * .5).id, eval::cos(angle * .5).id}));
  EXPECT_NEAR(of(turned).pixels, std::hypot(960, 540) * .1 / 8, .3);
  EXPECT_EQ(of(turned).sets, 16u);
  Film passes;
  passes.block();
  passes.tween(passes.eye, P::Translation, passes.way, constant({-.5, 0, 9}), constant({.5, 0, 9}));
  EXPECT_NEAR(of(passes).pixels, .5 * 120 / 8, .3);
  // A lamp that swings, whose shadows go as it does.
  Film swings;
  swings.block();
  const U bulb = swings.light(0, S::LightKind::Ball);
  swings.base(bulb, P::LampRadius, constant({.05})), swings.base(bulb, P::Power, constant({200}));
  swings.tween(bulb, P::Translation, swings.way, constant({-.5, 0, 1}), constant({.5, 0, 1}));
  EXPECT_NEAR(of(swings).pixels, .5 * 1080 / 8 / 8, .3);
}

// Every set has structures of its own over the same things; of too many there are fewer.
TEST(Fineness, ThingsForEverySet) {
  Film f;
  f.tween(f.block(), P::Translation, f.way, constant({-8, 0, 0}), constant({8, 0, 0}));
  f.block();
  const auto d = f.described();
  ASSERT_TRUE(d);
  const auto bytes = [](const ir::Hash&) { return std::size_t(1000); };
  const auto by = [](U sets, std::vector<float> each) {
    Fineness f;
    f.sets = sets, f.each = std::move(each);
    return f;
  };
  const Things one = Things::of(d, bytes), many = Things::of(d, bytes, by(32, {60, 0}));
  EXPECT_EQ(one.sets(), 1u);
  ASSERT_EQ(many.sets(), 32u);
  EXPECT_EQ(many.all().size(), 32 * one.all().size());
  EXPECT_EQ(many.all()[0], many.seen[0]);
  ASSERT_TRUE(many.casters[0].opaque);
  EXPECT_EQ(many.all()[1], many.casters[0].opaque);
  EXPECT_EQ(one.seen[0]->instances, 8u + 1u);
  for (const auto& c : many.all()) EXPECT_EQ(c->instances, one.seen[0]->instances);
  // Of what goes slowly a set has fewer places, as many as bring it a pixel farther or a step on.
  for (const auto& [sets, pixels, places] : {std::tuple{32u, 7.f, 2u}, {32u, .1f, 1u}, {8u, .1f, 1u}, {4u, .1f, 2u}, {2u, .1f, 4u}, {2u, 2.f, 8u}}) {
    const Things of = Things::of(d, bytes, by(sets, {pixels, 0}));
    ASSERT_EQ(of.sets(), sets);
    for (const auto& c : of.all()) EXPECT_EQ(c->instances, places + 1) << sets << ' ' << pixels;
  }
  // As far as they go by themselves, whatever the camera does.
  Film followed;
  followed.tween(followed.block(), P::Translation, followed.way, constant({-8, 0, 0}), constant({8, 0, 0}));
  followed.block();
  followed.tween(followed.eye, P::Translation, followed.way, constant({-8, 0, 9}), constant({8, 0, 9}));
  const Fineness goes = of(followed);
  EXPECT_EQ(goes.sets, 32u);
  ASSERT_EQ(goes.each.size(), 2u);
  EXPECT_NEAR(goes.each[0], 120, 3);
  EXPECT_EQ(goes.each[1], 0);
}

// Each of a row of columns reads the one before it three times.
TEST(Stands, WorkOutEachValueOnce) {
  Film f;
  const U rows = f.table(2);
  f.formula(rows, "0", {f.b.param(0), f.b.time(), f.b.constant(1)}, Kind::Place);
  for (U k = 1; k <= 16; ++k) {
    const E x = f.b.column(f.reads(rows, k - 1, 0)), y = f.b.column(f.reads(rows, k - 1, 1)), z = f.b.column(f.reads(rows, k - 1, 2));
    f.formula(rows, std::to_string(k), {(x + y) * .5, (y + z) * .5, (z + x) * .5}, Kind::Place);
  }
  f.block(f.copies(rows, 16));
  const auto d = f.described();
  ASSERT_TRUE(d);
  const auto got = rows::Stands(d->scene3->draw(0).copied->places).at(0, 1);
  ASSERT_TRUE(got);
  for (const U k : {3u, 7u, 11u}) EXPECT_NEAR(got->matrix[k], (1 + 1 / 1920. + 1) / 3, 1e-4);
}

TEST(Stands, AreWhereTheRowsAre) {
  Film f;
  const U rows = f.table(40);
  const E row = f.b.param(0), time = f.b.time();
  f.formula(rows, "late", {eval::sin(row) * .1 + time});
  const E late = f.b.column(f.reads(rows, 0));
  f.formula(rows, "at", {row * .1, late * late, late - row}, Kind::Place);
  f.formula(rows, "turn", {f.b.constant(0), f.b.constant(0), late, f.b.constant(2)}, Kind::Turn);
  f.formula(rows, "size", {late + 1.0});
  f.formula(rows, "shown", {row - 3.0});
  const U copies = f.copies(rows, 1);
  auto& c = *f.pkg->composition->nodes[copies]->kind.AsCopies();
  c.turn = 2, c.size = 3, c.shown = 4;
  f.block(copies);
  const auto d = f.described();
  ASSERT_TRUE(d);
  const auto& work = d->scene3->draw(0).copied->places;
  ASSERT_EQ(work->steps, 8u);
  const rows::Stands stands(work);
  EXPECT_TRUE(stands.formulas());
  for (U step = 0; step < 8; ++step)
    for (U r = 0; r < 40; ++r) {
      const auto got = stands.at(step, r);
      ASSERT_EQ(got.has_value(), r != 3) << r;
      if (!got) continue;
      const double t = (step + .5) / 8 / 120, l = std::sin(double(r)) * .1 + t, q = 1 / std::sqrt(l * l + 4), z = l * q, w = 2 * q;
      const std::array<double, 12> want{(1 - 2 * z * z) * (l + 1), -2 * z * w * (l + 1), 0, r * .1, 2 * z * w * (l + 1), (1 - 2 * z * z) * (l + 1), 0, l * l, 0, 0, l + 1, l - r};
      for (std::size_t k = 0; k < 12; ++k) EXPECT_NEAR(got->matrix[k], want[k], 1e-6) << step << ' ' << r << ' ' << k;
    }
}

}  // namespace
}  // namespace palladion::render::traced
