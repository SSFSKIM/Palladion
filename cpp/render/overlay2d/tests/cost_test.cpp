// D21's overlay half on the CPU: the work counts, the cost and the cut. A cut covers each list exactly, in order, in
// whole workgroups but its last chunk; the bound's refusal names the finest chunk.
#include <gtest/gtest.h>

#include "fixtures.h"
#include "palladion/render/overlay2d/adapter.h"
#include "palladion/render/overlay2d/cost.h"
#include "palladion/render/tier0/thread_pool.h"

namespace palladion::render::overlay2d::test {
namespace {

TEST(Overlay2dCost, CutsCoverEachListExactlyInWholeWorkgroups) {
  ListWork l;
  l.tiles = 37;
  l.heaviest = {12, 400};
  for (std::uint32_t tpg : {1u, 2u, 4u, 8u}) {
    for (Cut how : {Cut::None, Cut::Finest, Cut::Bound}) {
      Coefficients c;
      c.fixed_ns = 1000;
      c.per_tile_ns[0] = 10;
      c.per_command_ns[0] = 5;
      c.per_data_word_ns[0] = 1;
      const CutPlan p = cut(l, tpg, how, c, false, 1000 + 3.5 * (10 + 60 + 400) * tpg);
      ASSERT_TRUE(p.error.empty()) << p.error;
      std::uint32_t next = 0;
      for (std::size_t k = 0; k < p.ranges.size(); ++k) {
        EXPECT_EQ(p.ranges[k].first, next);
        if (k + 1 < p.ranges.size()) EXPECT_EQ(p.ranges[k].count % tpg, 0u);
        if (how == Cut::Bound) EXPECT_LE(cost_ns(c, l, p.ranges[k].count, false), 1000 + 3.5 * 470 * tpg);
        next += p.ranges[k].count;
      }
      EXPECT_EQ(next, l.tiles);
      if (how == Cut::None) EXPECT_EQ(p.ranges.size(), 1u);
      if (how == Cut::Finest) EXPECT_EQ(p.ranges.size(), (l.tiles + tpg - 1) / tpg);
    }
  }
  EXPECT_TRUE(cut(ListWork{}, 1, Cut::Finest, {}, false, 0).ranges.empty());
}

TEST(Overlay2dCost, OverTheBoundAtTheFinestChunkIsRefusedByName) {
  ListWork l;
  l.tiles = 10;
  l.heaviest = {1, 0};
  Coefficients c;
  c.fixed_ns = 5000;
  const CutPlan p = cut(l, 4, Cut::Bound, c, true, 4000);
  EXPECT_TRUE(p.ranges.empty());
  EXPECT_NE(p.error.find("complex dispatch is estimated over the bound"), std::string::npos) << p.error;
}

TEST(Overlay2dCost, TodaysGridSplitsAbove65535Groups) {
  EXPECT_EQ(grid(256, 1).x, 256u);
  EXPECT_EQ(grid(256, 1).y, 1u);
  EXPECT_EQ(grid(65536, 1).x, 65535u);
  EXPECT_EQ(grid(65536, 1).y, 2u);
  EXPECT_EQ(grid(9, 8).x, 2u);
}

TEST(Overlay2dCost, TheHeaviestTileBoundsEveryTile) {
  PathStore res;
  scene::DescriptionBuilder b;
  b.view(view());
  b.overlay_step(scene_draws(res, 1));
  const auto d = b.finish();
  StepList list;
  PathCache cache;
  display_list(*d->overlay[0], 0, d->view->frame_size, 320, 180, [&](const ir::Hash& h) { return res(h); }, cache,
               tier0::kFlattenTolerance, list);
  tier0::ThreadPool pool(1);
  tier0::StripBuilder builder(pool);
  for (int w : {8, 64}) {
    tier0::Config cfg;
    cfg.wide_w = w;
    tier0::StripBuffer s;
    builder.build(list.list, cfg, s);
    const Work work = work_of(s);
    EXPECT_EQ(work.tiles_per_group, std::uint32_t(64 / w));
    EXPECT_EQ(work.simple.tiles, s.simple.size());
    EXPECT_EQ(work.complex.tiles, s.complex.size());
    std::uint64_t most = 0;
    for (std::size_t t = 0; t < s.tiles.size() / 4; ++t) most = std::max<std::uint64_t>(most, s.tiles[4 * t + 1]);
    EXPECT_EQ(std::max(work.simple.heaviest.commands, work.complex.heaviest.commands), most);
    EXPECT_GT(work.complex.heaviest.data_words, 0u) << "masks in the complex tiles";
  }
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
