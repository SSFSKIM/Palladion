// What a frame's shadows are made from, without a device: which lamps cast, their records, the points, and the nodes.
#include <algorithm>
#include <bit>
#include <set>

#include "scenes.h"

namespace palladion::render::shadows::test {
namespace {

TEST(Shadows, OnlyAFrameWithALampAndASurfaceThatCastHasAny) {
  const Box thing{{0, 0, 1}, {.1f, .1f, .1f}};
  auto quiet = thing;
  quiet.casts = false;
  auto still = sun({0, 0, 1}, .01f), dark = still;
  still.casts_shadows = false;
  dark.value.values = {{}};
  EXPECT_TRUE(casts(*above({box(thing)}, {sun({0, 0, 1}, .01f)})));
  EXPECT_FALSE(casts(*above({box(quiet)}, {sun({0, 0, 1}, .01f)})));
  EXPECT_FALSE(casts(*above({box(thing)}, {still})));
  EXPECT_FALSE(casts(*above({box(thing)}, {dark})));
  EXPECT_FALSE(casts(*above({box(thing)}, {})));
  auto ink = box(thing);
  ink.domain = schema::RadiometricDomain::DisplayReferred;
  EXPECT_FALSE(casts(*above({ink}, {sun({0, 0, 1}, .01f)})));
  // A drawing on an unseen sheet is enough, with no solid anywhere.
  auto sheet = box(thing);
  sheet.mesh = scene::unit_sheet(), sheet.translucent = sheet.unseen = true;
  const auto drawn = above({sheet}, {sun({0, 0, 1}, .01f)});
  EXPECT_TRUE(casts(*drawn));
  const auto of_it = scenes_of(drawn, 1, {});
  ASSERT_EQ(of_it.size(), 1u);
  EXPECT_TRUE(of_it[0].translucent && !of_it[0].opaque);

  const auto d = above({box(thing)}, {still, sun({0, 0, 1}, .01f), panel(2, 1, 1), still, panel(3, 1, 1), sun({1, 0, 1}, .01f)});
  EXPECT_EQ(casting_lamps(*d->scene3), (std::vector<U>{1, 2, 4, 5}));
  EXPECT_EQ(view3d::shares_where(*d->scene3), (std::array<U, 2>{0x00020100u, 0x00000403u}));
}

// Who knows how many places there are says so, and all of them have their light whatever frames before needed; what those had to spare takes
// no frame past the most that a list has.
TEST(PlacedLight, HasRoomForAllThatItIsToldOf) {
  graph::Registry r;
  graph::register_today_kinds(r), graph::register_engine_forms(r), graph::register_graph_tuning(r);
  exprnodes::register_kind(r);
  view3d::register_surfaces_kind(r), view3d::register_surfaces(r), view3d::register_lit_kind(r);
  rays::register_rays(r), register_shadows(r);
  std::string why;
  const auto all = r.freeze(&why);
  ASSERT_TRUE(all) << why;
  const auto rooms = [&](const char* kind, U expected, std::optional<std::uint64_t> learned) {
    const auto of = std::ranges::find_if(all->implementations(), [&](const auto& i) { return i->kind == kind; });
    graph::Node n;
    n.params.resize(8, graph::Value::u32(expected));
    const graph::Node* const nodes[] = {&n};
    const graph::Fragment f;
    const std::optional<std::uint64_t> told[] = {learned};
    return (*of)->exec.outputs({.nodes = nodes, .fragment = f, .learned = told}).at(0).at(0);
  };
  for (const auto& [kind, bytes] : {std::pair{kPlacedLight, 8u}, {view3d::kSheetPaper, 16u}}) {
    EXPECT_EQ(rooms(kind, 6400, {}), 6400u * bytes) << kind;
    EXPECT_EQ(rooms(kind, 6400, 100), 6400u * bytes) << kind;
    EXPECT_EQ(rooms(kind, 6400, 8000), 8000u * bytes) << kind;
    EXPECT_EQ(rooms(kind, 6400, std::uint64_t(1) << 25), std::uint64_t(view3d::kMostAsked) * bytes) << kind;
  }
}

// A ball, or a ninth lamp; and one that is out counts as one that burns.
TEST(Shadows, ManyLampsAreAskedByTheScenesLampsAndNotByThoseThatBurn) {
  const Box thing{{0, 0, 1}, {.1f, .1f, .1f}};
  if (!view3d::kManyDrawn) GTEST_SKIP() << "a Mac asks lamps by nodes of three";
  const auto many = [&](std::vector<scene::Lamp> lamps) { return view3d::many_lamps(*above({box(thing)}, lamps)->scene3); };
  auto out = ball({0, 0, 2}, .1f);
  out.value.values = {{}};
  std::vector<scene::Lamp> eight(8, sun({0, 0, 1}, .01f));
  EXPECT_FALSE(many({sun({0, 0, 1}, .01f), panel(2, 1, 1)}));
  EXPECT_FALSE(many(eight));
  EXPECT_FALSE(many({out}));  // nothing burns, so nothing is asked
  EXPECT_TRUE(many({ball({0, 0, 2}, .1f)}));
  EXPECT_TRUE(many({sun({0, 0, 1}, .01f), out}));
  auto dark = eight[0];
  dark.value.values = {{}};
  eight.push_back(dark);
  EXPECT_TRUE(many(eight));
}

TEST(Shadows, ALampsRecordIsWhereItsLightComesFrom) {
  const CastLamp s = cast_lamp(sun({3, 0, 4}, .02f), 0);
  EXPECT_EQ(s.kind, 0u);
  EXPECT_FLOAT_EQ(s.away[0], -.6f);
  EXPECT_FLOAT_EQ(s.away[2], -.8f);
  EXPECT_FLOAT_EQ(s.half_u, std::tan(.01f));
  EXPECT_GT(cast_lamp(sun({0, 0, 1}, 0), 0).half_u, 0);  // an edge without a width is one that nobody looks for
  auto l = panel(2, 1, .5f);
  l.value.values[0].place = {0, 3, 0, 0, -1, 0, 0, 0, 0, 0, 2, 0, 5, 6, 7, 1};
  const CastLamp p = cast_lamp(l, 0);
  EXPECT_EQ(p.kind, 1u);
  EXPECT_FLOAT_EQ(p.half_u, 1.5f);
  EXPECT_FLOAT_EQ(p.half_v, .25f);
  EXPECT_FLOAT_EQ(p.u[1], 1);
  EXPECT_FLOAT_EQ(p.v[0], -1);
  EXPECT_FLOAT_EQ(p.away[2], -1);
  EXPECT_FLOAT_EQ(p.at[1], 6);
  l.two_sided = true;
  EXPECT_EQ(cast_lamp(l, 0).kind, 2u);
}

// Whether each pixel asks two points or four, its block has the lamp, the pixel and the shutter covered evenly.
TEST(Shadows, ThePointsOfABlockCoverTheLamp) {
  Frame f{};
  put_points(f);
  for (const U asked : {2u, 4u})
    for (U block = 0; block < 4; ++block) {
      const U each = 16 * asked;
      double middle[5]{};
      std::set<U> moments;
      for (U n = 0; n < each; ++n) {
        const U k = 64 * block + n;
        const CastPoint &p = f.point[1][k], &s = f.point[0][k];
        for (const float v : {p.lamp[0], p.lamp[1], 2 * p.pixel[0], 2 * p.pixel[1]}) EXPECT_LE(std::abs(v), 1.f);
        EXPECT_LE(s.lamp[0] * s.lamp[0] + s.lamp[1] * s.lamp[1], 1.0001f);
        EXPECT_TRUE(p.moment >= 0 && p.moment < 1);
        const double v[5] = {p.lamp[0], p.lamp[1], p.pixel[0], p.pixel[1], p.moment - .5};
        for (int i = 0; i < 5; ++i) middle[i] += v[i] / each;
        moments.insert(U(p.moment * 8));
      }
      for (const double m : middle) EXPECT_LT(std::abs(m), .05);
      EXPECT_EQ(moments.size(), 8u);
    }
}

// What sheets take adds up to the product of what they let by, and one that lets nothing by to nothing.
TEST(Shadows, WhatSheetsTakeAddsUp) {
  EXPECT_EQ(view3d::takes(0), 0u);
  EXPECT_EQ(view3d::takes(.5f), 1u << 20);
  EXPECT_EQ(view3d::takes(1), 1u << 30);
  EXPECT_NEAR(std::exp2(-double(view3d::takes(.3f) + view3d::takes(.6f)) / (1 << 20)), .7 * .4, 1e-6);
  const auto d = above({box({{0, 0, 0}, {1, 1, 1}}), box({{0, 0, 2}, {1, 1, 1}, .5f}), box({{0, 0, 2}, {1, 1, 1}, .5f, false})}, {});
  EXPECT_EQ(taken_by(*d->scene3).words, (std::vector<U>{0, 1u << 20, 0}));
  EXPECT_TRUE(taken_by(*above({box({{0, 0, 0}, {1, 1, 1}})}, {})->scene3).words.empty());
}

// What moves is told by draw, and each mover's rows take a point from where the view shows it to where it is at a moment.
TEST(Shadows, AMoversRowsTakeAPointThroughTheShutter) {
  Box runs{{0, 0, 1}, {.1f, .1f, .1f}};
  runs.speed = 8;
  auto ink = box(runs, 8);
  ink.domain = schema::RadiometricDomain::DisplayReferred;
  const auto d = above({box({{0, 0, 0}, {1, 1, 1}}), ink, box(runs, 8)}, {});
  const Movers m = movers(*d, 2);
  EXPECT_TRUE(m.any);
  ASSERT_EQ(m.draws, (std::vector<U>{2}));
  EXPECT_FALSE(movers(*above({box(runs)}, {}), 0).any);
  const std::vector<U> chunks{7, 0, 2, 2, 1};
  view3d::Takes taken;
  taken.words = {1, 2, 3};
  std::vector<std::byte> to(sizeof(Frame) + after_bytes(taken, m, chunks.size()));
  Frame f{};
  EXPECT_EQ(put_after(*d, nullptr, 2, taken, m, chunks, nullptr, f, to.data()), to.size() - sizeof(Frame));
  EXPECT_EQ(f.moves, sizeof(Frame) + 16);
  const auto word = [&](std::size_t k) { U v; std::memcpy(&v, to.data() + sizeof(Frame) + 16 + 4 * k, 4); return v; };
  EXPECT_EQ(word(0), 1u);
  for (U k = 0; k < kMoments; ++k) EXPECT_FLOAT_EQ(std::bit_cast<float>(word(4 + 12 * k + 3)), float(k) - 2);
  const std::size_t table = 4 + 12 * kMoments;
  EXPECT_EQ((std::vector<U>{word(table), word(table + 1), word(table + 2), word(table + 3), word(table + 4)}), (std::vector<U>{7, 0, 1, 1, 0}));
}

}  // namespace
}  // namespace palladion::render::shadows::test
