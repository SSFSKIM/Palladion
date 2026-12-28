// How values went over the film, as a field over its seconds (package.fbs Followed): the build's numbers are those that the
// evaluated frames have, whatever moves them.
#include "palladion/eval/followed.h"

#include <gtest/gtest.h>

#include <cmath>

#include "palladion/eval/scene.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using U = std::uint32_t;

struct Scene3 : Package {
  U whole = 0, thing = 0, field = 0;
  std::array<U, 6> of{};  // of two things, each three numbers

  U tracker() {
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    return add(std::move(k), 0, "Tracker");
  }
  E world(U node, U component) {
    auto r = std::make_unique<S::ReadT>();
    r->node = node, r->channel = S::ReadChannel::World, r->component = component;
    pkg->composition->reads.push_back(std::move(r));
    return b.read(U(pkg->composition->reads.size() - 1));
  }
  /// A thing under a group that turns at an even rate, sprung from one side to another; where it is in the scene, and the time.
  Scene3() {
    whole = frames(60);
    t().root = whole;
    const U turning = group();
    const E half = 0.5 * b.time(), zero = b.constant(0);
    expr_clip(turning, P::Rotation, whole, {zero.id, zero.id, sin(half).id, cos(half).id});
    thing = group(turning);
    spring(thing, P::Translation, frames(30), constant({3, 0, 1}), 100, 6);
    for (U& t : of) t = tracker();
    expr_clip(of[0], P::Value, whole, {world(thing, 12).id, zero.id});
    expr_clip(of[1], P::Value, whole, {world(thing, 13).id, zero.id});
    expr_clip(of[2], P::Value, whole, {b.time().id, zero.id});
    expr_clip(of[3], P::Value, whole, {(2.0 * b.time()).id, zero.id});
    expr_clip(of[4], P::Value, whole, {b.constant(7).id, zero.id});
    expr_clip(of[5], P::Value, whole, {(b.constant(1) - b.time()).id, zero.id});
    field = grid({axis(1, 0, 1. / 120), axis(2)});
    grid_column(field, "place", 2, column_data(std::vector<float>(4)));
    grid_column(field, "clock", 1, column_data(std::vector<float>(2)));
    grid_of(field).followed = std::make_unique<S::FollowedT>();
    grid_of(field).followed->of = {of.begin(), of.end()};
  }
};

TEST(Followed, TheFieldHoldsWhatTheFramesHave) {
  Scene3 s;
  const auto b = build(s);
  ASSERT_TRUE(b);
  const ir::Container& c = *b->container;
  const auto& f = *c.package()->composition()->nodes()->Get(s.field)->kind_as_SampledField();
  EXPECT_TRUE(f.followed()->made());
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const double fps = double(kFlicksPerSecond) / double(e->grid().frame_start(1));
  const std::size_t places = f.axes()->Get(0)->count();
  EXPECT_EQ(places, std::size_t(std::lround(60 / fps * 120)) + 1);
  const auto held = [&](U column) { return flatbuffers::GetRoot<S::ColumnData>(c.resource(f.columns()->Get(column)->data()->index()).data())->singles(); };
  ASSERT_EQ(held(0)->size(), 4 * places);
  ASSERT_EQ(held(1)->size(), 2 * places);
  double most = 0;
  for (std::int64_t k = 0; k < 60; ++k) {
    const EvaluatedScene frame = e->evaluate(e->grid().frame_start(k));
    const U i = U(std::lround(double(k) / fps * 120));
    ASSERT_NEAR(i / 120., double(k) / fps, 1e-9) << "a frame lies on a place";
    for (U n = 0; n < 2; ++n) EXPECT_NEAR(held(0)->Get(2 * i + n), frame.nodes[s.of[n]][P::Value][0], 1e-6) << k;
    EXPECT_NEAR(held(1)->Get(i), double(k) / fps, 1e-6);
    EXPECT_NEAR(held(0)->Get(2 * U(places) + 2 * i), 2 * double(k) / fps, 1e-6);
    EXPECT_EQ(held(0)->Get(2 * U(places) + 2 * i + 1), 7);
    EXPECT_NEAR(held(1)->Get(U(places) + i), 1 - double(k) / fps, 1e-6);
    most = std::max(most, std::abs(double(held(0)->Get(2 * i + 1))));
  }
  EXPECT_GT(most, .5) << "it was carried round";
}

TEST(Followed, WhatHasATimeOfItsOwnIsWhereThatTimeHasIt) {
  Scene3 s;
  auto slow = std::make_unique<S::ExprRefT>();
  slow->outputs = {(.5 * s.b.time()).id};
  s.pkg->composition->nodes[s.thing]->own_time = std::move(slow);
  const auto b = build(s);
  ASSERT_TRUE(b);
  const ir::Container& c = *b->container;
  const auto& f = *c.package()->composition()->nodes()->Get(s.field)->kind_as_SampledField();
  const auto* held = flatbuffers::GetRoot<S::ColumnData>(c.resource(f.columns()->Get(0)->data()->index()).data())->singles();
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const double fps = double(kFlicksPerSecond) / double(e->grid().frame_start(1));
  double most = 0;
  for (std::int64_t k = 0; k < 60; ++k) {
    const EvaluatedScene frame = e->evaluate(e->grid().frame_start(k));
    for (U n = 0; n < 2; ++n) EXPECT_NEAR(held->Get(2 * U(std::lround(double(k) / fps * 120)) + n), frame.nodes[s.of[n]][P::Value][0], 1e-6) << k;
    most = std::max(most, std::abs(frame.nodes[s.of[1]][P::Value][0]));
  }
  EXPECT_GT(most, .1) << "it goes";
}

TEST(Followed, WhatDoesNotHoldTogetherIsRefusedByName) {
  const auto refused = [](Scene3& s) {
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d));
    return messages(d);
  };
  Scene3 made;
  made.grid_of(made.field).followed->made = true;
  EXPECT_NE(refused(made).find("which only the build does"), std::string::npos);
  Scene3 many;
  many.grid_of(many.field).followed->of.pop_back();
  EXPECT_NE(refused(many).find("follows 5 values, and has a place for 6"), std::string::npos);
  Scene3 none;
  none.grid_of(none.field).followed->of[1] = none.thing;
  EXPECT_NE(refused(none).find("which is no Tracker"), std::string::npos);
}

}  // namespace
}  // namespace palladion::eval::test
