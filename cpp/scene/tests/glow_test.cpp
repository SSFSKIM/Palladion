// What gives off light: the bodies that the build finds (cpp/eval glows.h), and what a frame says of them (Scene3::glow).
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

#include "palladion/eval/glows.h"
#include "palladion/ir/glow.h"
#include "palladion/scene/frame_program.h"
#include "palladion/scene/hashes.h"
#include "table_build.h"

namespace palladion::scene::test {
namespace {

namespace S = palladion::schema;

using eval::test::constant;
using eval::test::expr;
using P = S::PropertyId;
using U = std::uint32_t;

struct Stage : eval::test::Rows {
  U eye;
  Stage() {
    eye = camera();
    base(eye, P::Translation, constant({0, 0, 8}));
  }
  /// The kit's triangle, one metre a side, that shines.
  U shining(U parent, std::array<double, 3> at = {}, double light = 1) {
    const U n = mesh(parent);
    base(n, P::Translation, constant({at[0], at[1], at[2]}));
    base(n, P::Emission, constant({light, light, light}));
    return n;
  }
  /// Along x, so many metres a second.
  void goes(U node, double speed) { base(node, P::Translation, expr({(b.time() * b.constant(speed)).id, b.constant(0).id, b.constant(0).id})); }
  S::SurfaceT& surface_of(U n) { return *pkg->composition->nodes[n]->kind.AsSurface(); }
};

struct Made {
  std::unique_ptr<eval::test::Built> built;
  std::shared_ptr<const eval::Glows> glows;
  std::shared_ptr<const OpenedScene> scene;
  explicit Made(Stage& s) : built(eval::test::build(s)) {
    if (!built) return;
    std::string error;
    glows = eval::held_glows(*built->container, error);
    EXPECT_EQ(error, "");
    ir::Diagnostics d;
    scene = OpenedScene::open(built->file, d, {});
    EXPECT_TRUE(scene) << eval::test::messages(d);
  }
  std::shared_ptr<const FrameDescription> at(std::int64_t frame, U steps = 1) const {
    Worker w(scene);
    ir::Diagnostics d;
    auto out = w.describe(frame, {steps}, d);
    EXPECT_TRUE(out) << eval::test::messages(d);
    if (out) EXPECT_EQ(eval::test::messages(validate_description(*out, steps)), "");
    return out;
  }
  const eval::Glows::Body* body(U node) const {
    const auto* of = glows ? glows->of(node) : nullptr;
    return of ? &glows->bodies[of->body] : nullptr;
  }
};

TEST(GlowBodies, WhatDoesntShineForOthersIsInNone) {
  Stage s;
  const U plain = s.mesh(0), dark = s.shining(0, {}, 0), alone = s.shining(0);
  s.surface_of(alone).lights_others = 0;
  EXPECT_FALSE(Made(s).glows) << "nothing gives off light";
  const U lit = s.shining(0, {1, 0, 0}), shown = s.shining(0, {2, 0, 0}), stood = s.shining(0, {3, 0, 0});
  s.pkg->composition->nodes[shown]->domain = S::RadiometricDomain::DisplayReferred;
  const U bulb = s.light(0, S::LightKind::Ball);
  s.base(bulb, P::Power, constant({100}));
  s.pkg->composition->nodes[bulb]->kind.AsLight()->stands_in = stood;
  const Made m(s);
  ASSERT_TRUE(m.glows);
  EXPECT_TRUE(m.body(lit));
  for (const U n : {plain, dark, alone, shown, stood}) EXPECT_FALSE(m.body(n)) << n;
  const auto d = m.at(0);
  ASSERT_EQ(d->scene3->glow.draws.size(), 1u);
  EXPECT_EQ(d->scene3->draw(d->scene3->glow.draws[0].draw).material.emission[0] > 0, true);
}

TEST(GlowBodies, WhatKeepsItsPlaceToOneAnotherAndStandsNearIsOne) {
  Stage s;
  const U cart = s.group(), sign = s.group(cart);
  s.goes(cart, 2);
  const U a = s.shining(sign), b = s.shining(sign, {1.2, 0, 0}), far = s.shining(sign, {40, 0, 0});
  const U still = s.shining(0, {0, 5, 0}), beside = s.shining(0, {.5, 5, 0});
  const U own = s.shining(cart);
  s.base(own, P::Rotation, expr({s.b.constant(0).id, s.b.constant(0).id, sin(s.b.time()).id, cos(s.b.time()).id}));
  const Made m(s);
  ASSERT_TRUE(m.glows);
  EXPECT_EQ(m.body(a), m.body(b));
  EXPECT_EQ(m.body(a)->frame, cart) << "what moves with the cart";
  EXPECT_NE(m.body(a), m.body(far)) << "too far off to hide it from all sides";
  EXPECT_EQ(m.body(far)->frame, cart);
  EXPECT_EQ(m.body(still), m.body(beside));
  EXPECT_EQ(m.body(still)->frame, ~0u);
  EXPECT_EQ(m.body(own)->frame, own) << "it turns by itself";
  EXPECT_LE(m.glows->cells, ir::kMostGlowCells);
  for (const auto& body : m.glows->bodies) {
    EXPECT_EQ(std::exp2(std::round(std::log2(body.side))), body.side);
    EXPECT_GE(std::ldexp(body.side / 2, int(body.bits)), 1) << "its cells hold a metre";
  }
}

TEST(GlowBodies, WhatBendsIsOneOfItsOwnWithRoomToGo) {
  Stage s;
  auto& b = s.b;
  const U wave = s.surface(0, b.param(0), b.param(1), b.param(0) * sin(b.time() * b.constant(6)), 24), flat = s.shining(0);
  s.base(wave, P::Emission, constant({3, 2, 1}));
  const Made m(s);
  ASSERT_TRUE(m.body(wave));
  EXPECT_NE(m.body(wave), m.body(flat));
  EXPECT_LT(m.body(wave)->low[2], -.8) << "as low as it comes while the film goes on";
  EXPECT_EQ(m.body(wave)->rank, 0u) << "it gives more";
  EXPECT_EQ(m.body(flat)->rank, 1u);
}

TEST(GlowBodies, MoreThanThereIsRoomForIsInLargerCells) {
  Stage s;
  for (auto& p : s.pkg->composition->nodes[s.eye]->properties)
    if (p->id == P::Translation) p->value = constant({0, 0, .5});  // so near that the finest would be asked for
  const U n = s.shining(0);
  s.base(n, P::Scale, constant({30, 30, 30}));
  const Made m(s);
  ASSERT_TRUE(m.body(n));
  EXPECT_LE(m.glows->cells, ir::kMostGlowCells);
  EXPECT_GT(m.glows->cells, ir::kMostGlowCells / 8);
  EXPECT_NEAR(450 / (m.body(n)->side * m.body(n)->side), m.glows->cells, .5 * m.glows->cells) << "as many as its area has";
}

// So many that no cell is small enough: the cells grow to what holds them all, and no further.
TEST(GlowBodies, MoreCopiesThanCellsShareThem) {
  Stage s;
  const U many = 20000, table = s.table(many);
  std::vector<double> place;
  for (U k = 0; k < many; ++k) place.insert(place.end(), {double(k % 200) * 2, double(k / 200) * 2, 0});
  s.constants(table, "place", S::ColumnKind::Place, 3, place);
  S::CopiesT c;
  c.table = table, c.place = 0;
  S::NodeKindUnion k;
  k.Set(std::move(c));
  const U n = s.shining(s.add(std::move(k), 0, "Copies"));
  const Made m(s);
  ASSERT_TRUE(m.body(n));
  EXPECT_LE(m.glows->cells, ir::kMostGlowCells);
  EXPECT_GT(m.body(n)->side, 2) << "a cell of a copy each is more than there are";
  EXPECT_LT(m.body(n)->side, 32);
}

TEST(GlowBodies, WhatFlashesBetweenTheMomentsThatAreLookedAtIsOne) {
  Stage s;
  const U n = s.shining(0), still = s.shining(0, {30, 0, 0});
  const auto now = s.b.time(), on = select(lt(now, s.b.constant(1.9 / 60)), s.b.constant(0), select(lt(now, s.b.constant(2.9 / 60)), s.b.constant(5), s.b.constant(0)));
  s.base(n, P::Emission, expr({on.id, on.id, on.id}));
  const Made m(s);
  ASSERT_TRUE(m.body(still));
  ASSERT_TRUE(m.body(n)) << "in its third frame alone";
}

TEST(GlowFrames, SayWhichDrawsShineAndWhereTheirBodiesStand) {
  Stage s;
  const U cart = s.group();
  s.goes(cart, 6);
  const U moving = s.shining(cart, {0, 1, 0}), still = s.shining(0, {0, 5, 0}), plain = s.mesh(0);
  s.base(still, P::Visible, expr({select(lt(s.b.time(), s.b.constant(.5)), s.b.constant(1), s.b.constant(0)).id}));
  const Made m(s);
  ASSERT_TRUE(m.scene);
  const auto d = m.at(6, 4);
  const Glow& g = d->scene3->glow;
  ASSERT_EQ(g.draws.size(), 2u);
  ASSERT_EQ(g.bodies.size(), 2u);
  const auto of = [&](U node) -> const Glow::Body& { return *std::ranges::find(g.bodies, m.glows->of(node)->body, &Glow::Body::number); };
  EXPECT_EQ(of(still).place.size(), 1u);
  ASSERT_EQ(of(moving).place.size(), 4u);
  EXPECT_GT(of(moving).place[3].at[0], of(moving).place[0].at[0]);
  EXPECT_EQ(g.cells, m.glows->cells);
  for (const Glow::Of& x : g.draws) EXPECT_NE(d->scene3->draw(x.draw).material.emission, Vec3{});
  // One that is hidden is no more there, nor its body; and the frame has another name.
  const auto later = m.at(45);
  EXPECT_EQ(later->scene3->glow.draws.size(), 1u);
  EXPECT_EQ(later->scene3->glow.bodies.size(), 1u);
  Scene3 other = *later->scene3;
  other.glow = {};
  EXPECT_NE(scene3_hash(other), later->scene3->hash);
  EXPECT_FALSE(m.body(plain));
}

TEST(GlowFrames, CopiesAreOneBody) {
  Stage s;
  const U table = s.table(3);
  s.constants(table, "place", S::ColumnKind::Place, 3, {0, 0, 0, 2, 0, 0, 4, 0, 0});
  s.constants(table, "glow", S::ColumnKind::Number, 3, {1, 0, 0, 0, 1, 0, 0, 0, 1});
  S::CopiesT c;
  c.table = table, c.place = 0;
  S::NodeKindUnion k;
  k.Set(std::move(c));
  const U copies = s.add(std::move(k), 0, "Copies"), n = s.mesh(copies);
  s.base(n, P::Emission, expr({s.b.column(s.reads(table, 1, 0)).id, s.b.column(s.reads(table, 1, 1)).id, s.b.column(s.reads(table, 1, 2)).id}));
  s.surface_of(n).lights_others = .5f;
  const Made m(s);
  ASSERT_TRUE(m.body(n));
  EXPECT_GE(std::ldexp(m.body(n)->side / 2, int(m.body(n)->bits)), 5) << "from the first to the last";
  const auto d = m.at(0);
  ASSERT_EQ(d->scene3->glow.draws.size(), 1u);
  EXPECT_EQ(d->scene3->draw(d->scene3->glow.draws[0].draw).material.throws, .5f);
}

}  // namespace
}  // namespace palladion::scene::test
