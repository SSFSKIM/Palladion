// Light and mist in the air of a 3D scene (package.fbs Density): what a package may state of them, and who draws them.
#include <gtest/gtest.h>

#include <cmath>
#include <string>

#include "scene_build.h"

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
  EXPECT_TRUE(has(why(Kind::Ball, false, [](auto& a) { a.core = 0.5; }), "a Ball and a Haze"));
  for (Kind kind : {Kind::Cone, Kind::Shaft}) {
    for (double core : {0., 1.5, nan}) EXPECT_TRUE(has(why(kind, false, [&](auto& a) { a.core = core; }), "up to 1")) << core;
    EXPECT_TRUE(has(why(kind, true, [](auto&) {}), "are light"));
  }
  for (double height : {-1., nan}) EXPECT_TRUE(has(why(Kind::Haze, true, [&](auto& a) { a.height = height; }), "height")) << height;
  EXPECT_TRUE(has(why(Kind::Ball, true, [](auto& a) { a.height = 2; }), "only a Haze"));
  EXPECT_TRUE(has(why(Kind::Haze, false, [](auto&) {}), "covers nothing"));
}

TEST(Densities, StrengthIsOfThemAlone) {
  Package s;
  stage(s);
  s.base(s.mesh(0), P::Strength, constant({2}));
  EXPECT_NE(refusal(s).find("strength"), std::string::npos);
}

TEST(Densities, ACloudSaysWhatItIsAndGrowsAlone) {
  const auto why = [](auto&& change, Kind kind = Kind::Cloud) {
    Package s;
    stage(s);
    const auto i = s.density(kind, true);
    auto& a = of(s, i);
    if (kind == Kind::Cloud) a.cloud = std::make_unique<S::CloudWordsT>();
    change(s, i, a);
    return refusal(s);
  };
  const auto nan = std::nan("");
  Package fine;
  stage(fine);
  const auto half = fine.density(Kind::Cloud, true);
  of(fine, half).cloud = std::make_unique<S::CloudWordsT>(), of(fine, half).detail = .5;
  fine.base(half, P::Age, constant({0.5}));
  EXPECT_TRUE(build(fine));
  EXPECT_NE(why([](auto&, auto, auto& a) { a.cloud.reset(); }).find("nothing says what it is like"), std::string::npos);
  EXPECT_NE(why([](auto&, auto, auto& a) { a.covers = false; }).find("covers nothing"), std::string::npos);
  EXPECT_NE(why([](auto&, auto, auto& a) { a.detail = .3; }).find("detail"), std::string::npos);
  for (double height : {.01, 30., nan}) EXPECT_NE(why([&](auto&, auto, auto& a) { a.cloud->height = height; }).find("height"), std::string::npos) << height;
  EXPECT_NE(why([&](auto&, auto, auto& a) { a.cloud->wind = nan; }).find("wind"), std::string::npos);
  EXPECT_NE(why([](auto&, auto, auto& a) { a.cloud = std::make_unique<S::CloudWordsT>(); }, Kind::Haze).find("is none"), std::string::npos);
  EXPECT_NE(why([](auto& s, auto i, auto&) { s.base(i, P::Age, constant({0.5})); }, Kind::Haze).find("age"), std::string::npos);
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
