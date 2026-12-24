// A change of shape through the build job (C3 V2; package.fbs OutlineCapture): the bake stage captures every outline on
// the scene the stages before it made, the layout stage's poses included. Owner: C3's V2.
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

// Two 2x2 squares in a centred row with a gap of 0.5, so layout puts the first one's centre at
// x = -1.25 (layout_test.cpp), and a third 5 above the origin. The first becomes the third over frames 2 to 12, and
// stands in the row all the while: it is drawn there, by an outline that brings the third to it.
TEST(OutlineBuild, TheBuildJobTakesTheEndsWhereLayoutPutsThem) {
  et::Package p;
  const std::uint32_t r = row(p, 0.5);
  const std::uint32_t a = p.path(r, et::unit_square());
  p.path(r, et::unit_square());
  const std::uint32_t z = p.path(0, et::unit_square());
  p.base(z, P::Translation, et::constant({0, 5, 0}));
  const std::uint32_t iv = p.frames(10);
  const std::uint32_t now = p.become(a, {z}, iv);
  p.t().root = p.seq({p.frames(2), now, iv, p.frames(2)});

  ir::Diagnostics d;
  const auto built = jobs::build_package(p.wire(), d);
  ASSERT_TRUE(built) << et::messages(d);
  const auto c = ir::parse_container(built->file, ir::Verify::Full, d);
  ASSERT_TRUE(c) << et::messages(d);

  const S::Baked* baked = c->package()->baked();
  ASSERT_TRUE(baked && baked->outlines());
  ASSERT_EQ(baked->outlines()->size(), 1u);
  EXPECT_EQ(baked->outlines()->Get(0)->node(), a);
  EXPECT_EQ(baked->outlines()->Get(0)->alternate(), 1u);

  // Its own square where layout placed it, the third at the end, and between them halfway.
  auto e = ev::SceneEvaluator::create(*c, d);
  ASSERT_TRUE(e) << et::messages(d);
  struct At {
    std::int64_t frame;
    double x0, x1, y0, y1;
  };
  for (const At& at : {At{2, -2.25, -0.25, -1, 1}, At{7, -1.625, 0.375, 1.5, 3.5}, At{12, -1, 1, 4, 6}}) {
    SCOPED_TRACE(at.frame);
    const ev::EvaluatedScene s = e->evaluate(e->grid().frame_start(at.frame));
    ASSERT_FALSE(s.nodes[a].bounds.empty());
    EXPECT_NEAR(s.nodes[a].bounds.min[0], at.x0, 1e-5);
    EXPECT_NEAR(s.nodes[a].bounds.max[0], at.x1, 1e-5);
    EXPECT_NEAR(s.nodes[a].bounds.min[1], at.y0, 1e-5);
    EXPECT_NEAR(s.nodes[a].bounds.max[1], at.y1, 1e-5);
  }
}

}  // namespace
