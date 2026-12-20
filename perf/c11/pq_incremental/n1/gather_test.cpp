// Linked into the independent exposure-major vs spatial-batch control.
#include "gather.h"
#include "paint_boundary.h"
#include "w_math.h"

#include <algorithm>
#include <stdexcept>

namespace palladion::pq::opening {
namespace {
using render::tier0::ThreadPool;

TEST_F(MathPackage, GatherDirectLookup) {
  ThreadPool pool(1);
  Gather g(pool,paths(opened));
  for (unsigned frame:{1u,2u,14u,599u}) {
    SCOPED_TRACE(frame);
    ASSERT_NO_FATAL_FAILURE(describe(frame));
    ASSERT_TRUE(g.build(*description));
    const auto& c=g.cost();
    ASSERT_FALSE(c.dense);
    const size_t n=g.opening().paints.size();
    EXPECT_LE(c.index_bytes,2*n); // no seven independent dense columns here
    for (unsigned k=1;k<=7;++k)
      EXPECT_TRUE(g.view(k).blocks.empty())<<"still reads a block per paint at "<<k;
  }
}

// Equal edit counts are not equal supports. Rotate label-only edits
// across a word boundary, leave a hole, then recolor a different rank.
TEST(GatherControl, OffsetRowsAreNotCounts) {
  boundary::Inputs input;
  ThreadPool pool(1);
  Gather g(pool,input.paths());
  scene::DescriptionBuilder b;
  b.view(*input.frame(0,false,1)->view);
  for (unsigned k=0;k<8;++k) {
    std::vector<scene::Draw2> draws(35,input.draw(3));
    for (unsigned i=0;i<draws.size();++i) draws[i].entity=i+1;
    if (k && k!=4) {
      draws[30+k%3].entity=0;
      if (k==7) draws[34].color={0,1,0,1};
    }
    b.overlay_step(std::move(draws));
  }
  const auto frame=b.finish();
  ASSERT_TRUE(g.build(*frame));
  retained::Producer oracle(pool,input.paths());
  for (unsigned k:{7u,2u,4u,1u,5u,3u,6u}) {
    const auto v=g.view(k);
    const auto expected=oracle.build(*frame,k);
    for (unsigned i=0;i<35;++i)
      ASSERT_EQ(v.paint(i),expected.paints[i])<<k<<':'<<i;
    for (const auto& page:g.masks()) EXPECT_EQ(page[k-1],k==7 ? UINT32_MAX : 0u);
  }
}

TEST_F(MathPackage, GatherCompactPaints) {
  ThreadPool pool(1);
  Gather g(pool,paths(opened));
  retained::Producer stock(pool,paths(opened));
  for (unsigned frame:{1u,2u,14u,599u,1u}) {
    SCOPED_TRACE(frame);
    ASSERT_NO_FATAL_FAILURE(describe(frame));
    ASSERT_TRUE(g.build(*description));
    const auto& base=g.opening().paints;
    size_t edits=0;
    for (unsigned k:{7u,1u,6u,2u,3u,5u,4u}) {
      const auto v=g.view(k);
      const auto expected=stock.build(*description,k);
      ASSERT_EQ(base.size(),expected.paints.size());
      for (size_t i=0;i<base.size();++i) {
        if (v.paint(i)!=expected.paints[i]) FAIL()<<"step="<<k<<" rank="<<i;
        edits+=base[i]!=expected.paints[i];
      }
    }
    const auto& c=g.cost();
    const auto dense=6*base.size()*sizeof(render::tier0::Paint);
    EXPECT_EQ(c.edits,edits);
    EXPECT_EQ(c.recycled_bytes+c.spill_bytes,edits*sizeof(render::tier0::Paint));
    EXPECT_LT(c.palette_bytes,dense/4);
    EXPECT_LT(c.staged_bytes,c.mask_bytes+dense/4);
    std::cout<<"palette frame="<<frame<<" edits="<<edits<<" dense_B="<<dense
             <<" logical_B="<<c.staged_bytes-c.mask_bytes<<" extra_B="<<c.palette_bytes
             <<" directory_B="<<c.index_bytes<<" recycled_B="<<c.recycled_bytes
             <<" spill_B="<<c.spill_bytes<<'\n';
  }
}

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

// Cross a rank-word boundary, then overflow one palette and finally
// change every label. Empty and inactive paths consume no paint slots.
TEST(GatherControl, SparseSpillDenseAndBack) {
  boundary::Inputs input;
  ThreadPool pool(1);
  Gather g(pool,input.paths());
  retained::Producer stock(pool,input.paths());
  for (unsigned changes:{2u,8u,33u,0u,2u}) {
    scene::DescriptionBuilder b;
    b.view(*input.frame(0,false,1)->view);
    for (unsigned k=0;k<8;++k) {
      std::vector<scene::Draw2> draws;
      for (unsigned i=0;i<33;++i) {
        if (i==31) draws.push_back(input.draw(1));
        if (i==k) {
          draws.push_back(input.draw(3));
          draws.back().opacity=0.f;
        }
        auto d=input.draw(3);
        d.entity=k && i>=33-changes ? 0u : i+1;
        if (k==2 && changes==2 && i==32) d.color={1,0,0,1};
        draws.push_back(d);
      }
      b.overlay_step(std::move(draws));
    }
    auto frame=b.finish();
    ASSERT_TRUE(g.build(*frame));
    EXPECT_EQ(g.opening().pick(0),33u);
    EXPECT_EQ(g.cost().nominations,changes==2 ? 64u : 0u);
    EXPECT_LE(g.cost().palette_bytes,6*33*sizeof(render::tier0::Paint));
    EXPECT_EQ(g.cost().dense,changes==33);
    if (changes==8) EXPECT_GT(g.cost().spill_bytes,0u);
    for (unsigned k=1;k<=7;++k) {
      auto view=g.view(k);
      const auto expected=stock.build(*frame,k);
      ASSERT_EQ(expected.paints.size(),33u);
      for (size_t i=0;i<33;++i)
        EXPECT_EQ(view.paint(i),expected.paints[i])<<changes<<':'<<k<<':'<<i;
      // Check the resolver's actual lookup too, even for a label-only
      // change which the group path need not resolve at all.
      const uint32_t page=0;
      view.pages={&page,1};
      view.width=view.wide_w=8;
      view.height=4;
      view.tiles_x=view.tiles_y=1;
      render::tier0::Overlay image;
      retained::resolve(view,pool,image);
      EXPECT_EQ(image.entity.at(0),changes ? 0u : 33u);
    }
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
    EXPECT_EQ(pose.paint(1).entity,100+k);
    EXPECT_EQ(pose.paint(1).color[1],k==3 ? 0.f : .5f);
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
