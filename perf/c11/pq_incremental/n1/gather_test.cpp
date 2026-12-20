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
  Gather blocks(pool,paths(opened),Gather::Lookup::Blocks);
  for (unsigned frame:{1u,2u,14u,599u}) {
    SCOPED_TRACE(frame);
    ASSERT_NO_FATAL_FAILURE(describe(frame));
    ASSERT_TRUE(g.build(*description));
    ASSERT_TRUE(blocks.build(*description));
    ASSERT_TRUE(std::ranges::equal(g.masks(),blocks.masks()));
    const auto& c=g.cost();
    const auto& b=blocks.cost();
    ASSERT_FALSE(c.dense);
    const size_t n=g.opening().paints.size();
    // The logical payload must cover every live remap, recycled
    // edit and nomination word on this no-spill shared-row control.
    EXPECT_GE(c.staged_bytes,c.palette_bytes+c.recycled_bytes+c.mask_bytes);
    EXPECT_LE(c.index_bytes,2*n); // no seven independent dense columns here
    EXPECT_LE(c.mask_bytes,sizeof(uint32_t)*g.opening().raw.size());
    EXPECT_EQ(c.nominations,b.nominations);
    EXPECT_EQ(c.nominated_union,b.nominated_union);
    EXPECT_EQ(7*c.mask_updates,b.mask_updates);
    for (unsigned k=1;k<=7;++k) {
      const auto x=g.view(k), y=blocks.view(k);
      ASSERT_TRUE(x.blocks.empty());
      ASSERT_FALSE(y.blocks.empty());
      for (size_t i=0;i<n;++i)
        if (x.paint(i)!=y.paint(i)) FAIL()<<"offset mismatch "<<k<<':'<<i;
    }
    // One pose bind per nonempty page-step in the scalar control.
    // A hoisted caller substitutes its own actual binds and lookups.
    size_t binds=0;
    for (const auto& page:g.masks()) for (auto m:page) binds+=m!=0;
    auto fixed=[&](const auto& cost) {
      return cost.schedule_bytes+cost.nomination_bytes+binds*cost.base_bytes;
    };
    ASSERT_LT(c.lookup_bytes,b.lookup_bytes);
    const auto cross=fixed(c)<fixed(b) ? 0 :
        (fixed(c)-fixed(b))/(b.lookup_bytes-c.lookup_bytes)+1;
    std::cout<<"rank_map frame="<<frame<<" binds="<<binds<<" rows="<<c.rows
             <<" mask_rows="<<c.mask_rows<<" mask_B="<<c.mask_bytes
             <<" mask_expand_B="<<c.mask_expand_bytes
             <<" direct_mask_rmw_B="<<8*c.mask_updates<<" blocks_mask_rmw_B="<<8*b.mask_updates
             <<" blocks_schedule_B="<<b.schedule_bytes<<" direct_schedule_B="<<c.schedule_bytes
             <<" blocks_nominate_B="<<b.nomination_bytes<<" direct_nominate_B="<<c.nomination_bytes
             <<" blocks_local_B="<<b.local_bytes<<" direct_local_B="<<c.local_bytes
             <<" blocks_stage_peak_B="<<b.stage_peak_bytes<<" direct_stage_peak_B="<<c.stage_peak_bytes
             <<" blocks_fixed_B="<<fixed(b)<<" direct_fixed_B="<<fixed(c)
             <<" blocks_per_lookup="<<b.lookup_bytes<<" direct_per_lookup="<<c.lookup_bytes
             <<" first_win_refs="<<cross<<'\n';
  }
}

// Every later pose edits the same rank, and every white guard passes.
// Only the fifth actually changes a colour, so the lane masks differ.
TEST(GatherControl, PaintRowsDoNotProveMaskRows) {
  boundary::Inputs input;
  ThreadPool pool(1);
  Gather g(pool,input.paths());
  scene::DescriptionBuilder b;
  b.view(*input.frame(0,false,1)->view);
  for (unsigned k=0;k<8;++k) {
    auto p=input.draw(3);
    p.opacity=k==5 ? .75f : .5f;
    p.entity=k;
    b.overlay_step({input.draw(2),p}); // keep the all-ranks-dense bypass out of this control
  }
  ASSERT_TRUE(g.build(*b.finish()));
  ASSERT_EQ(g.cost().rows,1u);
  ASSERT_EQ(g.cost().nominations,64u);
  for (const auto& page:g.masks())
    for (unsigned k=1;k<=7;++k) EXPECT_EQ(page[k-1],k==5 ? UINT32_MAX : 0u);
}

// An exceptional opening can leave the first later pose as its own
// reference. An empty role has no stored column, not a copy of k2.
TEST(GatherControl, EmptyThenSixAndTwoDistinct) {
  boundary::Inputs input;
  ThreadPool pool(1);
  Gather g(pool,input.paths());
  Gather blocks(pool,input.paths(),Gather::Lookup::Blocks);
  for (unsigned groups:{1u,2u,0u,1u}) {
    scene::DescriptionBuilder b;
    b.view(*input.frame(0,false,1)->view);
    for (unsigned k=0;k<8;++k) {
      auto left=input.draw(3),right=left;
      right.transform[4]+=8;
      left.opacity=right.opacity=.25f;
      if (k>=2 && groups) {
        auto& changed=groups==2 && k%2 ? right : left;
        changed.opacity=.0625f*(k+3);
      }
      b.overlay_step({left,right});
    }
    auto frame=b.finish();
    ASSERT_TRUE(g.build(*frame));
    ASSERT_TRUE(blocks.build(*frame));
    ASSERT_TRUE(std::ranges::equal(g.masks(),blocks.masks()));
    EXPECT_EQ(g.cost().mask_bytes,groups*4*g.opening().raw.size());
    EXPECT_EQ(g.cost().index_bytes,groups*2*g.opening().paints.size());
    for (unsigned k=1;k<=7;++k) {
      const auto x=g.view(k), y=blocks.view(k);
      for (unsigned rank=0;rank<2;++rank) EXPECT_EQ(x.paint(rank),y.paint(rank));
    }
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
  EXPECT_EQ(g.cost().rows,4u);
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
// stock geometry construction. A second hot candidate array plus the
// 32-page float batch exceeds this bound even at identical lane counts.
TEST_F(MathPackage, GatherBoundedOpening) {
  ThreadPool pool(1);
  Gather g(pool,paths(opened));
  Gather batch(pool,paths(opened),Gather::Lookup::Direct16,Gather::Refresh::Batch);
  Probe oracle(pool,paths(opened));
  for (unsigned frame:{1u,2u,599u,1u}) {
    SCOPED_TRACE(frame);
    ASSERT_NO_FATAL_FAILURE(describe(frame));
    ASSERT_TRUE(g.build(*description));
    ASSERT_TRUE(batch.build(*description));
    ASSERT_TRUE(oracle.build(*description,0));
    const auto& cost=g.cost();
    const auto& ref=batch.cost();
    EXPECT_GT(cost.setup_bytes,0u);
    EXPECT_LT(cost.setup_bytes,64u<<10);
    EXPECT_EQ(cost.opening_sites,oracle.last().resolved);
    EXPECT_EQ(cost.opening_pages,oracle.last().candidates);
    EXPECT_EQ(cost.opening_pages,ref.opening_pages);
    EXPECT_EQ(cost.opening_sites,ref.opening_sites);
    EXPECT_EQ(cost.opening_resets,ref.opening_resets);
    EXPECT_LT(cost.setup_bytes,ref.setup_bytes);
    EXPECT_GT(ref.opening_clear,0u);
    EXPECT_EQ(cost.opening_clear+cost.opening_planes+cost.opening_read,0u);
    EXPECT_EQ(cost.opening_calls,0u);
    EXPECT_TRUE(std::ranges::equal(g.masks(),batch.masks()));
    EXPECT_EQ(g.seed(),oracle.last().seed);
    EXPECT_TRUE(std::ranges::equal(g.changed(),oracle.changed()));
    EXPECT_TRUE(std::ranges::equal(g.edits(),oracle.opening_changes()));
    const auto expected=oracle.pin();
    EXPECT_TRUE(g.opening().raw==expected->raw);
    EXPECT_TRUE(g.opening().owners==expected->owners);
    EXPECT_TRUE(g.opening().paints==expected->paints);
    std::cout<<"refresh frame="<<frame<<" pages="<<cost.opening_pages
             <<" sites="<<cost.opening_sites<<" local_reset_B="<<cost.opening_resets
             <<" batch_calls="<<ref.opening_calls<<" clear_B="<<ref.opening_clear
             <<" store_B="<<ref.opening_planes<<" pack_read_B="<<ref.opening_read
             <<" batch_palette_writes_B="<<ref.opening_paint_writes
             <<" inline_palette_writes_B="<<cost.opening_paint_writes
             <<" batch_setup_B="<<ref.setup_bytes<<" inline_setup_B="<<cost.setup_bytes<<'\n';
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
