// Linked into the independent exposure-major vs spatial-batch control.
#include "gather.h"
#include "paint_boundary.h"
#include "w_math.h"

#include <algorithm>
#include <stdexcept>

namespace palladion::pq::opening {
namespace {
using render::tier0::ThreadPool;

TEST_F(MathPackage, GatherRefusesMixedAndExternal) {
  ThreadPool pool(1);
  auto lookup=paths(opened);
  size_t calls=0;
  Gather g(pool,[&](const schema::Hash256& key) { ++calls; return lookup(key); });
  auto refused=[&](bool external) {
    EXPECT_FALSE(g.build(*description,external));
    EXPECT_TRUE(g.masks().empty());
    EXPECT_TRUE(g.changed().empty());
    EXPECT_THROW((void)g.opening(),std::logic_error);
    EXPECT_THROW((void)g.view(7),std::logic_error);
  };
  ASSERT_NO_FATAL_FAILURE(describe(0));
  refused(false); // short k0, full k1..7; don't install either
  ASSERT_NO_FATAL_FAILURE(describe(1));
  refused(true);
  EXPECT_EQ(calls,0u);
  ASSERT_TRUE(g.build(*description));
  ASSERT_TRUE(g.seed());
  ASSERT_GT(calls,0u);
  const auto cold=calls;
  refused(true); // must revoke even a reusable opening
  ASSERT_TRUE(g.build(*description));
  EXPECT_TRUE(g.seed()); // receiver no longer has a valid predecessor
  ASSERT_NO_FATAL_FAILURE(describe(60));
  refused(false);
  EXPECT_EQ(calls,cold);
}

// Setup includes unpruned seed, hot refresh and proof scratch, excluding
// stock geometry construction. A full opening Overlay or command-sized
// Proof array each alone exceeds this bound on the pinned package.
TEST_F(MathPackage, GatherBoundedOpening) {
  ThreadPool pool(1);
  Gather g(pool,paths(opened));
  Probe oracle(pool,paths(opened));
  for (unsigned frame:{1u,2u,599u,1u}) {
    SCOPED_TRACE(frame);
    ASSERT_NO_FATAL_FAILURE(describe(frame));
    ASSERT_TRUE(g.build(*description));
    ASSERT_TRUE(oracle.build(*description,0));
    const auto& cost=g.cost();
    EXPECT_GT(cost.setup_bytes,0u);
    EXPECT_LT(cost.setup_bytes,128u<<10);
    EXPECT_EQ(cost.opening_sites,oracle.last().resolved);
    EXPECT_EQ(g.seed(),oracle.last().seed);
    EXPECT_TRUE(std::ranges::equal(g.changed(),oracle.changed()));
    const auto expected=oracle.pin();
    EXPECT_TRUE(g.opening().raw==expected->raw);
    EXPECT_TRUE(g.opening().owners==expected->owners);
    EXPECT_TRUE(g.opening().paints==expected->paints);
  }
}

// Two fully covered 8x4 pages. White on opaque white can skip every
// lane, except at k=3 where the translucent paint turns red. No patch
// or comparison is involved. Relabel, hide, and move are distinct.
TEST(GatherControl, RebindAllOwnersAndGuardEachPose) {
  boundary::Inputs input;
  ThreadPool pool(1);
  Gather g(pool,input.paths());
  auto make=[&](uint32_t label,bool move=false) {
    scene::DescriptionBuilder builder;
    scene::View v;
    v.frame_size={1920,1080};
    v.steps.push_back({{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}});
    builder.view(v);
    for (unsigned k=0;k<8;++k) {
      auto base=input.draw(3), top=base;
      base.entity=7;
      top.entity=k ? 100+k : label;
      top.opacity=k ? .5f : 0x1p-30f;
      if (k==3) top.color={1,0,0,1};
      if (move && k==7) top.transform[4]+=1; // same length, different effective key
      builder.overlay_step({base,input.draw(1),top}); // empty path: no paint
    }
    return builder.finish();
  };
  ASSERT_TRUE(g.build(*make(9)));
  ASSERT_EQ(g.masks().size(),2u);
  EXPECT_EQ(g.opening().pick(0),9u);
  ASSERT_TRUE(g.build(*make(0)));
  EXPECT_FALSE(g.seed());
  EXPECT_EQ(g.opening().pick(0),0u);
  for (auto bits:g.changed()) ASSERT_EQ(bits,0u);
  for (unsigned k=1;k<8;++k) {
    const auto pose=g.view(k);
    ASSERT_EQ(pose.paints.size(),2u);
    EXPECT_EQ(pose.paints[1].entity,100+k);
    EXPECT_EQ(pose.paints[1].color[1],k==3 ? 0.f : .5f);
    for (const auto& m:g.masks()) EXPECT_EQ(m[k-1],k==3 ? UINT32_MAX : 0u);
  }
  EXPECT_EQ(g.cost().nominations,64u);
  EXPECT_EQ(g.cost().nominated_union,64u);
  EXPECT_THROW((void)g.view(0),std::out_of_range);
  EXPECT_THROW((void)g.view(8),std::out_of_range);
  EXPECT_FALSE(g.build(*make(24,true)));
  EXPECT_TRUE(g.masks().empty());
  EXPECT_THROW((void)g.view(1),std::logic_error);
  ASSERT_TRUE(g.build(*make(42)));
  EXPECT_TRUE(g.seed());
  EXPECT_EQ(g.opening().pick(0),42u);
}
}  // namespace
}  // namespace palladion::pq::opening
