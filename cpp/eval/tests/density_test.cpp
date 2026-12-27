// Light and mist in the air of a 3D scene (package.fbs Density): what a package may state of them, and who draws them.
#include <gtest/gtest.h>

#include <cmath>
#include <string>

#include "palladion/eval/copies.h"
#include "table_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using Kind = S::DensityKind;

void stage(Package& s) {
  s.camera();
  s.t().root = s.frames(4);
}
S::DensityT& of(Package& s, std::uint32_t n) { return *s.pkg->composition->nodes[n]->kind.AsDensity(); }

std::string refusal(Package& s) {
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  return messages(d);
}

TEST(Densities, EachIsRefusedForWhatItCannotBe) {
  const auto why = [](Kind kind, bool covers, auto&& change) {
    Package s;
    stage(s);
    change(of(s, s.density(kind, covers)));
    return refusal(s);
  };
  const auto has = [](const std::string& text, const char* part) {
    return text.find("DENSITY_INVALID") != std::string::npos && text.find(part) != std::string::npos;
  };
  const auto nan = std::nan("");
  for (double core : {0., -1., nan}) EXPECT_TRUE(has(why(Kind::Halo, false, [&](auto& a) { a.core = core; }), "core")) << core;
  EXPECT_TRUE(has(why(Kind::Ball, false, [](auto& a) { a.core = 0.5; }), "a Ball, a Haze and a Point"));
  for (Kind kind : {Kind::Cone, Kind::Shaft}) {
    for (double core : {0., 1.5, nan}) EXPECT_TRUE(has(why(kind, false, [&](auto& a) { a.core = core; }), "up to 1")) << core;
    EXPECT_TRUE(has(why(kind, true, [](auto&) {}), "are light"));
  }
  for (double height : {-1., nan}) EXPECT_TRUE(has(why(Kind::Haze, true, [&](auto& a) { a.height = height; }), "height")) << height;
  EXPECT_TRUE(has(why(Kind::Ball, true, [](auto& a) { a.height = 2; }), "only a Haze"));
  EXPECT_TRUE(has(why(Kind::Haze, false, [](auto&) {}), "covers nothing"));
  EXPECT_TRUE(has(why(Kind::Point, true, [](auto&) {}), "it is light"));
}

TEST(Densities, StrengthIsOfThemAlone) {
  Package s;
  stage(s);
  s.base(s.mesh(0), P::Strength, constant({2}));
  EXPECT_NE(refusal(s).find("strength"), std::string::npos);
}

TEST(Densities, APointOfLightWithoutACameraIsNothing) {
  Package s;
  s.density(Kind::Point);
  s.t().root = s.frames(4);
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  EXPECT_FALSE(e->draws_3d());
  ir::Diagnostics d;
  EXPECT_TRUE(e->snapshot(0, {}, d)) << messages(d);
}

/// A cloud of two balls, by a table whose columns are place, radius and life.
std::uint32_t cloud(Rows& s) {
  const auto table = s.table(2);
  s.constants(table, "place", S::ColumnKind::Place, 3, {0, 0, 1, 1, 0, 1});
  s.constants(table, "radius", S::ColumnKind::Number, 1, {1, .5f});
  s.constants(table, "life", S::ColumnKind::Number, 4, {0, 1.2f, 1.2f, 1.8f, .3f, 1.2f, 1.3f, 1.9f});
  const auto i = s.density(Kind::Cloud, true);
  S::CloudOfT c;
  c.table = table, c.place = 0, c.radius = 1, c.life = 2, c.heads_wide = .2, c.edge = .01, c.thick = 40;
  of(s, i).cloud = std::make_unique<S::CloudOfT>(c);
  return i;
}

TEST(Densities, ACloudIsABallARow) {
  const auto why = [](auto&& change) {
    Rows s;
    stage(s);
    const auto i = cloud(s);
    change(s, i, of(s, i));
    return refusal(s);
  };
  const auto nan = std::nan("");
  Rows fine;
  stage(fine);
  const auto half = cloud(fine);
  of(fine, half).detail = .5, of(fine, half).low = std::make_unique<S::Vec3>(-1, -1, 0), of(fine, half).high = std::make_unique<S::Vec3>(2, 1, 2);
  fine.base(half, P::Age, constant({0.5}));
  EXPECT_TRUE(build(fine));
  const auto has = [](const std::string& text, const char* part) { return text.find(part) != std::string::npos; };
  EXPECT_TRUE(has(why([](auto&, auto, auto& a) { a.cloud.reset(); }), "nothing says what it is made of"));
  EXPECT_TRUE(has(why([](auto&, auto, auto& a) { a.covers = false; }), "covers nothing"));
  EXPECT_TRUE(has(why([](auto&, auto, auto& a) { a.detail = .3; }), "detail"));
  EXPECT_TRUE(has(why([](auto&, auto, auto& a) { a.low = std::make_unique<S::Vec3>(0, 0, 0); }), "from low to high"));
  for (double wide : {-1., nan}) EXPECT_TRUE(has(why([&](auto&, auto, auto& a) { a.cloud->heads_wide = wide; }), "heads")) << wide;
  EXPECT_TRUE(has(why([](auto&, auto, auto& a) { a.cloud->ragged = 2; }), "ragged"));
  EXPECT_TRUE(has(why([&](auto&, auto, auto& a) { a.cloud->wind = nan; }), "wind"));
  EXPECT_TRUE(has(why([](auto&, auto, auto& a) { a.cloud->table = 0; }), "is no Table"));
  EXPECT_TRUE(has(why([](auto&, auto, auto& a) { a.cloud->radius = kNone; }), "no column for where its balls are"));
  EXPECT_TRUE(has(why([](auto&, auto, auto& a) { a.cloud->thin = 9; }), "takes its thin from column 9"));
  EXPECT_TRUE(has(why([](auto&, auto, auto& a) { a.cloud->rises = 1; }), "it is a Number 3 wide"));
  EXPECT_TRUE(has(why([](auto& s, auto, auto& a) { s.of(a.cloud->table).rows = kMostPuffs + 1; }), "")) << "not as many rows as numbers";
  Rows s;
  stage(s);
  const auto haze = s.density(Kind::Haze, true);
  s.base(haze, P::Age, constant({0.5}));
  EXPECT_TRUE(has(refusal(s), "age"));
}

TEST(Densities, TheyNeedACameraAndTheFrameLoop) {
  Package without;
  without.density(Kind::Halo);
  without.t().root = without.frames(4);
  const auto blind = build(without);
  ASSERT_TRUE(blind);
  ir::Diagnostics why;
  EXPECT_FALSE(SceneEvaluator::create(*blind->container, why));
  EXPECT_NE(messages(why).find("no Camera"), std::string::npos) << messages(why);

  Package s;
  stage(s);
  s.density(Kind::Halo);
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  EXPECT_TRUE(e->draws_3d());
  ir::Diagnostics d;
  EXPECT_FALSE(e->snapshot(0, {}, d));
  EXPECT_NE(messages(d).find("DENSITY_INVALID"), std::string::npos) << messages(d);
}

}  // namespace
}  // namespace palladion::eval::test
