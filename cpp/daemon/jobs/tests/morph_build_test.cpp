// A Morph through the build job (C3 V2, composite AD8): K1's bake stage bakes every Morph on
// the scene the stages before it made, the layout stage's poses included, so the package the
// job closes draws it. Owner: C3's V2.
#include <gtest/gtest.h>

#include <cstdint>

#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "scene_build.h"

namespace jobs = palladion::daemon::jobs;
namespace et = palladion::eval::test;
namespace ev = palladion::eval;
namespace ir = palladion::ir;
namespace S = palladion::schema;

namespace {

using P = S::PropertyId;

std::uint32_t row(et::Package& p, double gap) {
  S::FlexContainerT f;
  f.direction = S::FlexDirection::Row;
  f.align = S::FlexAlign::Center;
  f.gap = et::constant({gap});
  f.padding = et::constant({0});
  S::NodeKindUnion k;
  k.Set(std::move(f));
  return p.add(std::move(k), 0, "Flex");
}

std::uint32_t morph(et::Package& p, std::uint32_t source, std::uint32_t target, std::uint32_t interval) {
  S::MorphT m;
  m.source = source;
  m.target = target;
  m.interval = interval;
  S::Path2DT path;
  path.source.Set(std::move(m));
  S::NodeKindUnion k;
  k.Set(std::move(path));
  return p.add(std::move(k), 0, "Morph");
}

// Two 2x2 squares in a centred row with a gap of 0.5, so layout puts the first one's centre at
// x = -1.25 (layout_test.cpp), and a third 5 above the origin. The first morphs into the third
// over frames 2 to 12.
TEST(MorphBuild, TheBuildJobBakesAMorphOnTheLaidOutScene) {
  et::Package p;
  const std::uint32_t r = row(p, 0.5);
  const std::uint32_t a = p.path(r, et::unit_square());
  p.path(r, et::unit_square());
  const std::uint32_t z = p.path(0, et::unit_square());
  p.base(z, P::Translation, et::constant({0, 5, 0}));
  const std::uint32_t iv = p.frames(10);
  p.t().root = p.seq({p.frames(2), iv, p.frames(2)});
  const std::uint32_t m = morph(p, a, z, iv);
  p.tween(m, P::MorphProgress, iv, et::constant({0}), et::constant({1}));

  ir::Diagnostics d;
  const auto built = jobs::build_package(p.wire(), d);
  ASSERT_TRUE(built) << et::messages(d);
  const auto c = ir::parse_container(built->file, ir::Verify::Full, d);
  ASSERT_TRUE(c) << et::messages(d);

  // The package holds the morph's bake.
  const S::Baked* baked = c->package()->baked();
  ASSERT_TRUE(baked && baked->morphs());
  ASSERT_EQ(baked->morphs()->size(), 1u);
  const S::MorphBake& bake = *baked->morphs()->Get(0);
  EXPECT_EQ(bake.node(), m);
  ASSERT_TRUE(bake.data());
  const auto* data = flatbuffers::GetRoot<S::MorphData>(c->resource(bake.data()->index()).data());
  ASSERT_TRUE(data->verbs());
  EXPECT_GT(data->verbs()->size(), 0u);

  // And draws it: the source where layout placed it, the target at the end, between them halfway.
  auto e = ev::SceneEvaluator::create(*c, d);
  ASSERT_TRUE(e) << et::messages(d);
  struct At {
    std::int64_t frame;
    double x0, x1, y0, y1;
  };
  for (const At& at : {At{2, -2.25, -0.25, -1, 1}, At{7, -1.625, 0.375, 1.5, 3.5}, At{12, -1, 1, 4, 6}}) {
    SCOPED_TRACE(at.frame);
    const ev::EvaluatedScene s = e->evaluate(e->grid().frame_start(at.frame));
    const auto& g = s.nodes[m].geometry;
    ASSERT_TRUE(g.path);
    EXPECT_FALSE(g.path->verbs.empty());
    ASSERT_FALSE(s.nodes[m].bounds.empty());
    EXPECT_NEAR(s.nodes[m].bounds.min[0], at.x0, 1e-5);
    EXPECT_NEAR(s.nodes[m].bounds.max[0], at.x1, 1e-5);
    EXPECT_NEAR(s.nodes[m].bounds.min[1], at.y0, 1e-5);
    EXPECT_NEAR(s.nodes[m].bounds.max[1], at.y1, 1e-5);
  }
}

}  // namespace
