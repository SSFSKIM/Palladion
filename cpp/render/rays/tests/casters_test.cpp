// Which draws a frame's scene for rays holds, where and at which moments, and what its nodes' keys follow.
#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include "palladion/gpu/gpu.h"
#include "palladion/render/rays/rays.h"

namespace palladion::render::rays {
namespace {

using U = std::uint32_t;

ir::Hash named(std::uint8_t k) {
  ir::Hash h;
  h.bytes[0] = k;
  return h;
}

scene::Mat4 at(float x, float scale = 1, float z = 1) { return {scale, 0, 0, 0, 0, scale, 0, 0, 0, 0, z, 0, x, 0, 0, 1}; }

scene::Draw3 draw(std::uint8_t mesh, std::vector<scene::Mat4> model) {
  scene::Draw3 d;
  d.mesh = named(mesh);
  d.model.assign(model.begin(), model.end());
  d.domain = schema::RadiometricDomain::SceneReferred;
  d.material.base_color = {.5f, .5f, .5f, 1};
  d.casts_shadows = true;
  return d;
}

scene::Draw3 surface(std::vector<float> leaves) {
  scene::Draw3 d = draw(0, {at(0)});
  d.kind = scene::Draw3::Kind::Kernel;
  d.kernel = {named(9), {1, 2, 3}, 1, std::move(leaves), 5, 4, {0, 1, 0, 1}};
  return d;
}

std::shared_ptr<const scene::FrameDescription> frame(std::vector<scene::Draw3> draws) {
  auto d = std::make_shared<scene::FrameDescription>();
  auto s = std::make_shared<scene::Scene3>();
  s->add(scene::make_run3({draws.begin(), draws.end()}));
  d->scene3 = s;
  return d;
}

U mask(const Placed& p) { return p.index >> 24; }

TEST(Casters, AreTheLitDrawsThatCastByTheirIndex) {
  auto ink = draw(1, {at(0)}), none = ink, glass = ink, solid = ink;
  ink.domain = schema::RadiometricDomain::DisplayReferred, ink.casts_shadows = false;
  none.casts_shadows = false;
  glass.translucent = true, glass.material.base_color[3] = .3f;
  auto other = solid;
  other.model = {at(1)};
  const auto c = Casters::of(frame({ink, none, glass, solid, other}), 1);
  ASSERT_TRUE(c);
  ASSERT_EQ(c->placed.size(), 3u);
  for (U k = 0; k < 3; ++k) {
    EXPECT_EQ(c->placed[k].index & 0xFFFFFF, k + 2);
    EXPECT_EQ(mask(c->placed[k]), 0xFFu);
    EXPECT_EQ(c->placed[k].what >> 24, gpu::instanceFlags(gpu::Instance::Opacity::AsBuilt));
  }
  // One mesh, once as triangles that light may pass and once for both of the others.
  ASSERT_EQ(c->parts.size(), 2u);
  EXPECT_FALSE(c->parts[0].opaque);
  EXPECT_TRUE(c->parts[1].opaque);
  EXPECT_EQ(c->placed[1].what, c->placed[2].what);
  EXPECT_FALSE(Casters::of(frame({ink, none}), 1));
}

TEST(Casters, WhatMovesIsThereOncePerPlaceItTakes) {
  std::vector<scene::Mat4> moving, stepping;
  for (U s = 0; s < 8; ++s) moving.push_back(at(float(s))), stepping.push_back(at(s < 5 ? 0.f : 1.f));
  const auto c = Casters::of(frame({draw(1, moving), draw(1, stepping), draw(1, std::vector(8, at(3)))}), 8);
  ASSERT_EQ(c->placed.size(), 8u + 2u + 1u);
  for (U m = 0; m < 8; ++m) {
    EXPECT_EQ(mask(c->placed[m]), 1u << m);
    EXPECT_EQ(c->placed[m].transform[3], float(m));
  }
  EXPECT_EQ(mask(c->placed[8]), 0x1Fu);
  EXPECT_EQ(mask(c->placed[9]), 0xE0u);
  EXPECT_EQ(mask(c->placed[10]), 0xFFu);
}

// Opaque meshes under one transform are one structure, which moves as they do and knows which of them is which.
TEST(Casters, WhatLiesAlikeIsOneStructure) {
  std::vector<scene::Mat4> moving;
  for (U s = 0; s < 8; ++s) moving.push_back(at(float(s)));
  auto glass = draw(3, {at(0)});
  glass.translucent = true;
  const auto c = Casters::of(frame({draw(1, {at(0)}), draw(1, moving), glass, draw(2, {at(0)}), draw(2, moving), draw(3, {at(5)}), draw(1, {at(0)})}), 8);
  ASSERT_EQ(c->parts.size(), 4u);
  EXPECT_EQ(c->parts[0].more, (std::vector<U>{3, 6}));
  EXPECT_EQ(c->parts[0].draw_of(2), 6u);
  EXPECT_EQ(c->parts[1].more, std::vector<U>{4});
  EXPECT_TRUE(c->parts[2].more.empty() && c->parts[3].more.empty());
  EXPECT_EQ(c->parts[3].meshes, named(3));
  ASSERT_EQ(c->placed.size(), 1u + 8u + 1u + 1u);
  // The same things elsewhere, or beside others, are the same structure; in another order they are not.
  const auto there = Casters::of(frame({draw(9, {at(1)}), draw(1, {at(7)}), draw(2, {at(7)}), draw(1, {at(7)})}), 1);
  EXPECT_EQ(there->parts[1].meshes, c->parts[0].meshes);
  const auto turned = Casters::of(frame({draw(2, {at(7)}), draw(1, {at(7)}), draw(1, {at(7)})}), 1);
  EXPECT_NE(turned->parts[0].meshes, c->parts[0].meshes);
}

// A group is about as large as it should be, a large mesh is none's, and what comes or goes changes its own group alone.
TEST(Casters, GroupsAreCutWhereTheirMeshesSay) {
  std::vector<scene::Draw3> draws;
  for (U k = 0; k < 400; ++k) {
    draws.push_back(draw(1, {at(0)}));
    draws.back().mesh = ir::blake3({reinterpret_cast<const std::uint8_t*>(&k), 4});
  }
  draws[7].mesh = named(77);
  Casters::Choice choice;
  choice.bytes = [](const ir::Hash& h) { return h == named(77) ? kTogether / 3 : kTogether / 50; };
  const auto groups = [&](const std::vector<scene::Draw3>& d) {
    std::set<ir::Hash> out;
    for (const auto& p : Casters::of(frame(d), 1, kMoments, choice)->parts) out.insert(p.meshes);
    return out;
  };
  const auto all = groups(draws);
  EXPECT_GE(all.size(), 5u);
  EXPECT_LE(all.size(), 16u);
  EXPECT_TRUE(all.contains(named(77)));
  draws.erase(draws.begin() + 200);
  const auto less = groups(draws);
  std::size_t kept = 0;
  for (const auto& h : less) kept += all.contains(h);
  EXPECT_GE(kept + 2, all.size());
}

TEST(Casters, MomentsShowTheStepTheirMiddleFallsIn) {
  EXPECT_EQ(moment_steps(1), std::vector<U>{0});
  EXPECT_EQ(moment_steps(4), (std::vector<U>{0, 1, 2, 3}));
  EXPECT_EQ(moment_steps(8), (std::vector<U>{0, 1, 2, 3, 4, 5, 6, 7}));
  EXPECT_EQ(moment_steps(16), (std::vector<U>{1, 3, 5, 7, 9, 11, 13, 15}));
  EXPECT_EQ(moment_steps(8, 2), (std::vector<U>{2, 6}));
  EXPECT_EQ(moment_step(0, 5), 0u);
  EXPECT_EQ(moment_step(7, 5), 4u);
  std::vector<scene::Mat4> moving;
  for (U s = 0; s < 8; ++s) moving.push_back(at(float(s)));
  const auto c = Casters::of(frame({draw(1, moving)}), 8, 2);
  ASSERT_EQ(c->placed.size(), 2u);
  EXPECT_EQ(mask(c->placed[0]), 0x0Fu);
  EXPECT_EQ(mask(c->placed[1]), 0xF0u);
}

// Two described moments tell of all eight: a thing that turns stays on its circle, and is as large as it was.
TEST(Casters, TwoStepsTellWhereAThingIsAtEveryMoment) {
  const auto turned = [](double t) {
    const double by = (t - .5) * 1.2;
    const float c = float(std::cos(by)), s = float(std::sin(by));
    return scene::Mat4{c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, float(t), 0, 0, 1};
  };
  auto bending = surface({0, 1});
  bending.model = {at(0), at(1)};
  Casters::Choice choice;
  choice.between = true;
  const auto d = frame({draw(1, {turned(.25), turned(.75)}), bending});
  const auto c = Casters::of(d, 2, kMoments, choice);
  ASSERT_EQ(c->placed.size(), 8u + 2u);
  for (U m = 0; m < 8; ++m) {
    EXPECT_EQ(mask(c->placed[m]), 1u << m);
    const auto want = turned((m + .5) / 8);
    for (int r = 0; r < 3; ++r)
      for (int k = 0; k < 4; ++k) EXPECT_NEAR(c->placed[m].transform[4 * r + k], want[4 * k + r], 1e-6) << m;
  }
  // What changes its shape has two, each where it is that shape.
  EXPECT_EQ(mask(c->placed[8]), 0x0Fu);
  EXPECT_EQ(c->placed[9].transform[3], 1.f);
  EXPECT_EQ(Casters::of(d, 2)->placed.size(), 2u + 2u);
}

// A sheet with a drawing that no view shows is among the lamps' casters, and in no scene of all that is seen. It turns about the place that its
// card does, and between more than two moments goes straight from one to the next, as the card's light is asked for.
TEST(Casters, AnUnseenSheetIsWhereItsCardIs) {
  const auto turned = [](double t) {
    const double by = (t - .5) * 1.2;
    const float c = float(std::cos(by)), s = float(std::sin(by));
    return scene::Mat4{c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, float(t), 0, 0, 1};
  };
  const float aside[2] = {.7f, -.3f};
  const auto sheet = [&](std::vector<double> moments) {
    std::vector<scene::Mat4> at;
    for (const double t : moments) {
      scene::Mat4 m = turned(t);
      for (int r = 0; r < 3; ++r) m[12 + r] += m[r] * aside[0] + m[4 + r] * aside[1];
      at.push_back(m);
    }
    auto d = draw(1, at);
    d.unseen = d.translucent = true, d.pivot = {-aside[0], -aside[1], 0};
    return d;
  };
  Casters::Choice choice;
  choice.between = true;
  const auto two = frame({sheet({.25, .75}), draw(2, {at(0)})});
  const auto c = Casters::of(two, 2, kMoments, choice);
  ASSERT_EQ(c->placed.size(), 8u + 1u);
  for (U m = 0; m < 8; ++m) {
    auto want = turned((m + .5) / 8);
    for (int r = 0; r < 3; ++r) want[12 + r] += want[r] * aside[0] + want[4 + r] * aside[1];
    for (int r = 0; r < 3; ++r)
      for (int k = 0; k < 4; ++k) EXPECT_NEAR(c->placed[m].transform[4 * r + k], want[4 * k + r], 1e-6) << m;
  }
  const auto four = Casters::of(frame({sheet({.125, .375, .625, .875})}), 4, kMoments, choice);
  ASSERT_EQ(four->placed.size(), 8u);
  const auto a = turned(.125), b = turned(.375);
  EXPECT_NEAR(four->placed[1].transform[0], .75 * a[0] + .25 * b[0], 1e-6);
  choice.unseen = false;
  EXPECT_EQ(Casters::of(two, 2, kMoments, choice)->placed.size(), 1u);
  EXPECT_FALSE(Casters::of(frame({sheet({.5})}), 1, kMoments, choice));
  choice = {}, choice.seen = true;
  EXPECT_EQ(Casters::of(two, 2, kMoments, choice)->placed.size(), 1u);
}

TEST(Casters, ASurfaceHasAStructureForEveryStepShown) {
  auto bending = surface({0, 1, 2, 3, 4, 5, 6, 7}), still = surface({0});
  std::vector<scene::Mat4> moving;
  for (U s = 0; s < 8; ++s) moving.push_back(at(float(s)));
  still.model.assign(moving.begin(), moving.end());
  const auto c = Casters::of(frame({draw(1, {at(0)}), bending, still}), 8);
  ASSERT_EQ(c->parts.size(), 3u);
  EXPECT_EQ(c->parts[1].structures, 8u);
  EXPECT_EQ(c->parts[2].structures, 1u);
  ASSERT_EQ(c->structures.size(), 10u);
  ASSERT_EQ(c->placed.size(), 1u + 8u + 8u);
  for (U m = 0; m < 8; ++m) {
    EXPECT_EQ(c->placed[1 + m].what & 0xFFFFFF, 1 + m);
    EXPECT_EQ(mask(c->placed[1 + m]), 1u << m);
    EXPECT_EQ(c->placed[9 + m].what & 0xFFFFFF, 9u);
  }
}

TEST(Casters, SmallSurfacesOfOneNodeAreOneStructure) {
  const auto glass = [](float leaf) {
    auto s = surface({leaf});
    s.translucent = true;
    return s;
  };
  auto aside = surface({5});
  aside.model = {at(1)};
  // Glass follows glass by the draws' order, so that an instance and a geometry are its draw; what is opaque need not.
  const auto c = Casters::of(frame({surface({0}), glass(1), glass(2), surface({3}), glass(4), aside}), 1);
  ASSERT_EQ(c->parts.size(), 4u);
  EXPECT_EQ(c->parts[0].more, std::vector<U>{3});
  EXPECT_EQ(c->parts[1].more, std::vector<U>{2});
  EXPECT_TRUE(c->parts[2].more.empty() && c->parts[3].more.empty());
  EXPECT_TRUE(c->parts[0].opaque && !c->parts[1].opaque);
  ASSERT_EQ(c->parts[1].sheets.size(), 2u);
  EXPECT_NE(c->parts[1].sheets[0].offset, c->parts[1].sheets[1].offset);
  EXPECT_EQ(c->placed.size(), 4u);
  // One node builds the structures of either sort.
  ASSERT_EQ(c->nodes.size(), 2u);
  EXPECT_EQ(c->nodes[0].parts, (std::vector<U>{0, 3}));
  EXPECT_EQ(c->nodes[1].parts, (std::vector<U>{1, 2}));
  EXPECT_EQ(c->nodes[1].structures, 2u);
  EXPECT_EQ(c->parts[2].before, 1u);
}

// Meshes whose points are data over time are refitted from their shapes at rest, however small: each distinct one is there once,
// whoever poses it. One that rests nowhere is of another node, which each frame builds, and so is a large one.
TEST(Casters, PosedMeshesAreRefittedFromTheirShapesAtRest) {
  constexpr std::uint8_t kBody = 1, kCoat = 2, kRobe = 3, kRag = 4, kSea = 5;
  const auto posed = [](std::uint8_t mesh, std::uint8_t now, float x, bool rests = true, U triangles = 500) {
    scene::Shape s;
    s.mesh = named(mesh), s.samples = {named(now)}, s.at = {{0, 0, 0}};
    if (rests) s.rest = named(std::uint8_t(100 + mesh));
    s.points = s.vertices = 300, s.triangles = triangles;
    scene::Draw3 d = draw(mesh, {at(x)});
    d.kind = scene::Draw3::Kind::Shape, d.shape = std::make_shared<const scene::Shape>(s);
    return d;
  };
  // Three figures of a body and a coat, the third in another coat, one thing without a rest, and a large one.
  const auto c = Casters::of(frame({posed(kBody, 11, 1), posed(kCoat, 12, 1), posed(kBody, 13, 2), posed(kCoat, 14, 2), posed(kBody, 15, 3), posed(kRobe, 16, 3),
                                    posed(kRag, 17, 4, false), posed(kSea, 18, 5, true, shapes::kRestFrom)}), 1);
  ASSERT_EQ(c->parts.size(), 5u);
  ASSERT_EQ(c->nodes.size(), 3u);
  const Casters::Node &small = c->nodes[0], &built = c->nodes[1], &large = c->nodes[2];
  EXPECT_EQ(small.parts, (std::vector<U>{0, 1, 2}));
  EXPECT_EQ(small.rest.of, (std::vector<U>{0, 0, 1}));
  ASSERT_EQ(small.rest.sets.size(), 2u);
  EXPECT_EQ(small.rest.points.size(), 3u);  // the body's is in both
  EXPECT_EQ(small.rest.sets[1][0].offset, small.rest.sets[0][0].offset);
  EXPECT_EQ(small.rest.sets[1][1].faces, named(kRobe));
  EXPECT_TRUE(built.rest.sets.empty());
  EXPECT_EQ(large.rest.sets.size(), 1u);
  // What they are refitted from is the same in a frame that poses them otherwise.
  const auto later = Casters::of(frame({posed(kBody, 21, 1), posed(kCoat, 22, 1), posed(kBody, 23, 2), posed(kRobe, 24, 2)}), 1);
  EXPECT_EQ(later->nodes[0].rest.hash, small.rest.hash);
}

TEST(Casters, WhatIsFlattenedCastsAndWhatIsNothingDoesNot) {
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const auto c = Casters::of(frame({draw(1, {at(0, 1, 0)}), draw(1, {at(0, 0, 0)}), draw(1, {at(0, 0, 1)}), draw(1, {at(nan)}),
                                    draw(1, {at(0, 1e-9f, 1e-9f)})}), 1);
  ASSERT_EQ(c->placed.size(), 2u);  // the sheet, and what is only small
  EXPECT_EQ(c->placed[0].index & 0xFFFFFF, 0u);
  EXPECT_EQ(c->placed[1].index & 0xFFFFFF, 4u);
  EXPECT_NEAR(c->placed[0].transform[10], 0, 2e-6f);
  EXPECT_NE(c->placed[0].transform[10], 0);
  EXPECT_FALSE(Casters::of(frame({draw(1, {at(0, 0, 0)})}), 1));
}

}  // namespace
}  // namespace palladion::render::rays
