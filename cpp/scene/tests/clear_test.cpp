// Clear solids (package.fbs ClearBody, description.h Clear; C12): what a frame says of one, and what it is a frame of when it changes.
#include <gtest/gtest.h>

#include "corpus.h"
#include "scene_build.h"

namespace palladion::scene::test {
namespace {

using P = S::PropertyId;

/// A matte thing and a clear one behind it, whose tint, roughness and opacity go somewhere in five frames.
struct Bar : eval::test::Package {
  std::uint32_t wood, gem;
  explicit Bar(double ior = 1.77, double depth = 0, bool thin = false, bool goes = false) {
    camera(), light();
    wood = mesh(0), gem = mesh(0);
    auto c = std::make_unique<S::ClearBodyT>();
    c->ior = ior, c->depth = depth, c->thin = thin;
    pkg->composition->nodes[gem]->kind.AsSurface()->clear = std::move(c);
    base(gem, P::BaseColor, constant({.5, .25, .125}));
    base(gem, P::Roughness, constant({.1}));
    base(gem, P::Metalness, constant({1}));  // which a clear one has none of, nor light of its own
    base(gem, P::Emission, constant({1, 2, 3}));
    const auto all = frames(5);
    if (goes) {
      tween(gem, P::BaseColor, all, constant({.5, .25, .125}), constant({.1, .2, .9}));
      tween(gem, P::Roughness, all, constant({.1}), constant({.6}));
      tween(gem, P::Opacity, all, constant({1}), constant({0}));
    }
    t().root = all;
  }
};

std::vector<std::shared_ptr<const FrameDescription>> film(Bar&& s) {
  const auto b = eval::test::build(s);
  ir::Diagnostics d;
  const auto scene = b ? OpenedScene::open(b->file, d, {}) : nullptr;
  EXPECT_TRUE(scene) << messages(d);
  std::vector<std::shared_ptr<const FrameDescription>> out;
  if (!scene) return out;
  Worker w(scene);
  for (std::int64_t f = 0; f < 5; ++f) {
    out.push_back(w.describe(f, {1}, d));
    EXPECT_TRUE(out.back()) << messages(d);
    EXPECT_EQ(w.describe_oracle(f, {1})->digest, out.back()->digest) << f;
  }
  return out;
}

const Draw3* drawn(const FrameDescription& f, bool clear) {
  const Draw3* out = nullptr;
  f.scene3->each_draw([&](std::uint32_t, const Draw3& d) {
    if (d.clear.has_value() == clear) out = &d;
  });
  return out;
}

TEST(SceneClear, AFrameSaysWhatTheBodyIsAndNoMetalOrLightOfIt) {
  const auto got = film(Bar(1.77, 2, false));
  const Draw3* gem = drawn(*got[0], true);
  ASSERT_TRUE(gem);
  EXPECT_EQ(*gem->clear, (Clear{1.77f, 2, false}));
  EXPECT_TRUE(gem->translucent && gem->glass) << "whatever its opacity";
  EXPECT_FALSE(gem->double_sided);
  EXPECT_EQ(gem->material.base_color[3], 1);
  EXPECT_FLOAT_EQ(gem->material.roughness, .1f);
  EXPECT_EQ(gem->material.metalness, 0);
  EXPECT_EQ(gem->material.emission, (Vec3{0, 0, 0}));
  const Draw3* wood = drawn(*got[0], false);
  ASSERT_TRUE(wood);
  EXPECT_FALSE(wood->translucent || wood->glass);
  bool runs = false;
  for (const auto& r : got[0]->scene3->runs) runs |= r.run->clear;
  EXPECT_TRUE(runs);
  EXPECT_EQ(*drawn(*film(Bar(1.5, 0, true))[0], true)->clear, (Clear{1.5f, 0, true}));
}

TEST(SceneClear, ItsTintItsRoughnessAndItsOpacityGoWithTheFrames) {
  const auto still = film(Bar()), goes = film(Bar(1.77, 0, false, true));
  for (std::size_t f = 1; f < still.size(); ++f) EXPECT_EQ(still[f]->digest, still[0]->digest) << f;
  for (std::size_t f = 1; f < goes.size(); ++f) {
    EXPECT_NE(goes[f]->digest, goes[f - 1]->digest) << f;
    const Draw3 *a = drawn(*goes[f - 1], true), *b = drawn(*goes[f], true);
    ASSERT_TRUE(a && b) << f;
    EXPECT_EQ(a->clear, b->clear) << f;
    EXPECT_GT(b->material.roughness, a->material.roughness) << f;
    EXPECT_LT(b->material.base_color[3], a->material.base_color[3]) << f;
    EXPECT_GT(b->material.base_color[2], a->material.base_color[2]) << f;
  }
}

/// Another index, depth or thinness is another frame, and the matte thing beside it has the draw it always had.
TEST(SceneClear, AnotherBodyIsAnotherFrame) {
  const auto a = film(Bar());
  const auto wood = draw3_hash(*drawn(*a[0], false));
  for (auto&& other : {film(Bar(1.5)), film(Bar(1.77, 1)), film(Bar(1.77, 0, true))}) {
    EXPECT_NE(other[0]->digest, a[0]->digest);
    EXPECT_EQ(draw3_hash(*drawn(*other[0], false)), wood);
  }
}

}  // namespace
}  // namespace palladion::scene::test
