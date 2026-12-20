// Standalone CPU control. The reference owns all eight Probe results;
// none of them is available to the candidate for scheduling or replay.
#include "w_math.h"
#include "group.h"
#include "paint_boundary.h"

#include <iostream>
#include <vector>

namespace palladion::pq::group {
namespace {
using opening::Probe;
using opening::Surface;
using Truth = std::array<opening::Page,8>;
using no_view_fold::Sample;

// Scan maximal runs in the independently built records, not the
// candidate's transitions. Same no-view black transfer as grid_test.
Sample reference(const Truth& records,U lane) {
  no_view_fold::RGB closed{};
  U splits=0;
  for (U k=0;k<8;) {
    const auto& raw=records[k][lane];
    U end=k+1;
    while (end<8 && records[end][lane]==raw) ++end;
    if (end<8) splits|=1u<<end;
    for (U c=0;c<3;++c)
      closed[c]+=(float(end-k)/8.f)*fold::light(raw,c,0.f,float(end-k));
    k=end;
  }
  no_view_fold::Traffic ignored;
  return fold::picture(closed,splits,ignored,lane);
}

struct Oracle {
  // Evidence only. Build the expected values from Probe.record(x,y)
  // before replay, including every absent step within supported pages.
  struct Site { U page; Truth raw; U changed; };
  std::vector<Site> sites;
  std::vector<std::array<U,32>> canvas;
  std::array<uint8_t,headers> prior{}, must{};
  size_t nominations=0, changes=0, changed_union=0, calls=0;
  size_t payload=0, capacity=0, directories=0, pose=0, live=0;
  size_t seen=0, overrides=0, sent=0;
  bool partial=false;

  void prepare(Probe& probe,const scene::FrameDescription& frame,const opening::Gather& g) {
    std::array<std::shared_ptr<const Surface>,8> pinned;
    const auto& a=g.opening();
    const auto pages=a.raw.size();
    partial=!g.seed();
    sites.clear();
    sites.reserve(pages);
    canvas.resize(pages);
    nominations=changes=changed_union=calls=payload=capacity=directories=pose=live=0;
    seen=overrides=sent=0;
    std::array<uint8_t,headers> later{};
    for (U k=0;k<8;++k) {
      ASSERT_TRUE(probe.build(frame,k));
      const auto& w=probe.last();
      pinned[k]=probe.pin();
      const auto& surface=*pinned[k];
      ASSERT_EQ(surface.address.size(),headers);
      if (k==0) {
        ASSERT_EQ(surface.address,a.address); // same implicit transparent exterior and zero picks
        ASSERT_EQ(surface.raw,a.raw);
        ASSERT_EQ(a.owners.size(),32*pages);
        if (partial) {
          ASSERT_FALSE(w.seed);
          ASSERT_TRUE(std::ranges::equal(g.changed(),probe.changed()));
          ASSERT_TRUE(std::ranges::equal(g.edits(),probe.opening_changes()));
        }
        for (U t=0;t<headers;++t) {
          must[t]=partial ? uint8_t(prior[t]|probe.changed()[t]) : uint8_t(a.address[t]);
          for (U b=0;b<8;++b) if (a.address[t]&(1u<<b))
            sites.push_back({8*t+b,{},0});
        }
        ASSERT_EQ(sites.size(),pages);
        ASSERT_EQ(g.masks().size(),pages);
      } else {
        ASSERT_FALSE(w.seed);
        size_t q=0, lanes=0;
        for (size_t j=0;j<pages;++j) {
          const U m=g.masks()[j][k-1];
          if (!m) continue;
          if (q>=probe.candidate_pages().size() || probe.candidate_pages()[q]!=sites[j].page)
            FAIL()<<"candidate mismatch "<<k<<':'<<sites[j].page;
          ++q;
          lanes+=std::popcount(m);
        }
        ASSERT_EQ(q,w.candidates);
        ASSERT_EQ(lanes,w.resolved);
        nominations+=w.resolved;
        calls+=w.candidates;
        const size_t bytes=32*w.candidates*pixel_bytes;
        pose=std::max(pose,bytes);
        directories+=sizeof(U)*surface.address.capacity();
        payload+=sizeof(Surface::Block)*surface.blocks.size()+sizeof(Raw)*surface.changes.size();
        capacity+=sizeof(Surface::Block)*surface.blocks.capacity()+sizeof(Raw)*surface.changes.capacity();
        // Probe packs overrides before the step's Overlay dies. Lower
        // bound: excludes posting traversal, growth and small vectors.
        live=std::max(live,bytes+directories+capacity);
        for (U t=0;t<headers;++t) {
          if ((surface.address[t]&255u)&~a.address[t]) FAIL()<<"patch outside opening "<<k<<':'<<t;
          later[t]|=uint8_t(surface.address[t]);
          must[t]|=uint8_t(surface.address[t]);
        }
      }
      for (size_t j=0;j<pages;++j) {
        auto& site=sites[j];
        for (U lane=0;lane<32;++lane) {
          const U x=site.page%240*8+lane%8, y=site.page/240*4+lane/8;
          auto& value=site.raw[k][lane];
          value=probe.record(x,y);
          if (!k && (a.pick(32*j+lane)!=probe.pick(x,y) || value!=a.raw[j][lane]))
            FAIL()<<"opening record or pick "<<x<<','<<y;
          if (k && value!=site.raw[0][lane]) {
            ++changes;
            site.changed|=1u<<lane;
          }
        }
      }
    }
    for (const auto& s:sites) changed_union+=std::popcount(s.changed);
    prior=later;
  }

  // Verify all seven lane masks of exact differences. This also checks
  // inherited records: every absent override must equal the opening.
  void step(size_t j,U k,U changed,const std::array<Run,32>& runs) {
    const auto& raw=sites.at(j).raw;
    for (U i=0;i<32;++i) {
      const bool differs=changed&(1u<<i);
      require(differs==(raw[k][i]!=raw[0][i]),"wrong inherited lane");
      if (differs) {
        require(runs[i].raw==raw[k][i],"wrong packed override");
        ++overrides;
      }
    }
  }

  // The temporal arm never materializes the seven page-steps. Observe
  // each active lane in exposure order, including returns to opening.
  void lane(size_t j,U k,U i,const Raw& got) {
    const auto& raw=sites.at(j).raw;
    require(got==raw[k][i],"wrong packet record or inherited hole");
    overrides+=got!=raw[0][i];
  }

  void page(size_t j,U id,U delta,U send,const Picture& out) {
    const auto& site=sites.at(j);
    require(j==seen++ && id==site.page,"wrong emission order");
    require(delta==site.changed,"wrong changed-lane union");
    require(bool(send)==bool(must[id/8]&(1u<<(id%8))),"wrong restoration or dirty page");
    sent+=bool(send);
    for (U i=0;i<32;++i) {
      const auto expected=reference(site.raw,i);
      if (send&(1u<<i)) {
        const auto& got=out[i];
        require(got.linear==expected.linear && got.splits==expected.splits,"linear or split mismatch");
        canvas[j][i]=got.rgba;
      }
      require(canvas[j][i]==expected.rgba,"stale or wrong output");
    }
  }

  void verify(const opening::Gather& g,const Counts& r) const {
    EXPECT_EQ(seen,sites.size());
    EXPECT_EQ(overrides,changes);
    EXPECT_EQ(changes,r.changes);
    EXPECT_EQ(changed_union,r.changed_union);
    EXPECT_EQ(sent,r.sent);
    EXPECT_EQ(partial,r.partial);
    EXPECT_EQ(calls,r.calls);
    EXPECT_EQ(nominations,r.nominations);
    EXPECT_EQ(r.nominations,g.cost().nominations);
    EXPECT_EQ(r.nominated_union,g.cost().nominated_union);
    EXPECT_LE(r.resolver_bytes,2048u); // at most one 8x4 result, including vector capacity
  }
};

TEST_F(MathPackage, GroupExposure) {
  ASSERT_EQ(opened->package_hash().hex(),"170712cbeea9e918edbe23770e59c3816608947a789958f52c4c3fa18feac5ac");
  ThreadPool pool(1);
  Probe probe(pool,paths(opened));
  opening::Gather g(pool,paths(opened));
  History history, original, scalar_history, ordinal_history;
  Oracle check;
  decltype(check.canvas) original_canvas, scalar_canvas, ordinal_canvas;
  struct Seek { U frame, changes; };
  // Mid-exposure replacement, warm seeks, shortened opening and return.
  constexpr Seek visits[]={{0,0},{1,72881},{2,72776},{14,72966},{60,0},{599,60234},{1,72881}};
  for (auto [frame,changes]:visits) {
    SCOPED_TRACE(frame);
    ASSERT_NO_FATAL_FAILURE(describe(frame));
    ASSERT_TRUE(description->scene3->lights.empty());
    ASSERT_EQ(description->scene3->environment,scene::Vec3{});
    if (!g.build(*description)) {
      history.valid=original.valid=scalar_history.valid=ordinal_history.valid=false;
      ASSERT_EQ(changes,0u);
      std::cout<<"group frame="<<frame<<" unavailable\n";
      continue;
    }
    ASSERT_NE(changes,0u);
    ASSERT_EQ(g.seed(),!history.valid);
    ASSERT_NO_FATAL_FAILURE(check.prepare(probe,*description,g));
    ASSERT_EQ(check.changes,changes);
    // Each arm has its own receiving canvas, including across seeks.
    original_canvas.resize(check.sites.size());
    original_canvas.swap(check.canvas);
    const auto baseline=replay<OverlayPages>(g,pool,original,check);
    check.verify(g,baseline);
    original_canvas.swap(check.canvas);
    check.seen=check.overrides=check.sent=0;
    scalar_canvas.resize(check.sites.size());
    scalar_canvas.swap(check.canvas);
    const auto direct=replay<DirectLanes>(g,pool,scalar_history,check);
    check.verify(g,direct);
    scalar_canvas.swap(check.canvas);
    check.seen=check.overrides=check.sent=0;
    const auto r=replay(g,pool,history,check);
    check.verify(g,r);
    ordinal_canvas.resize(check.sites.size());
    ordinal_canvas.swap(check.canvas);
    check.seen=check.overrides=check.sent=0;
    const auto small=replay<Ordinal>(g,pool,ordinal_history,check);
    check.verify(g,small);
    ordinal_canvas.swap(check.canvas);
    EXPECT_EQ(history.later,ordinal_history.later);
    EXPECT_EQ(small.packet.binds,0u);
    EXPECT_EQ(small.packet.uses,r.packet.uses);
    EXPECT_EQ(small.paints+small.packet.slot_uses,small.packet.uses);
    EXPECT_EQ(small.commands,r.commands);
    EXPECT_EQ(small.coverage_pairs,r.coverage_pairs);
    EXPECT_EQ(small.overflows,r.overflows);
    EXPECT_EQ(small.run_writes,r.run_writes);
    EXPECT_EQ(small.pixels,r.pixels);
    EXPECT_LT(small.scratch_bytes,r.scratch_bytes);
    std::cout<<"ordinal frame="<<frame;
    report(std::cout,g,small);
    ASSERT_GT(r.nominations,0u);
    EXPECT_EQ(r.resolver_bytes,0u)<<"still materialized the later Overlay planes";
    EXPECT_EQ(r.overlay_calls,0u);
    EXPECT_EQ(r.clear_bytes+r.store_bytes+r.read_bytes,0u);
    EXPECT_EQ(baseline.overlay_calls,check.calls);
    EXPECT_EQ(baseline.clear_bytes,32*check.calls*pixel_bytes);
    EXPECT_EQ(baseline.store_bytes,check.nominations*pixel_bytes);
    EXPECT_EQ(baseline.read_bytes,check.nominations*8*sizeof(float));
    EXPECT_EQ(r.scalar_calls,check.nominations);
    EXPECT_EQ(r.overflows,baseline.overflows);
    EXPECT_EQ(r.loads,baseline.loads);
    EXPECT_EQ(history.later,original.later);
    EXPECT_LT(direct.scratch_bytes,baseline.scratch_bytes);
    EXPECT_LT(baseline.scratch_bytes,check.pose);
    EXPECT_EQ(history.later,scalar_history.later);
    EXPECT_EQ(r.pixels,direct.pixels);
    EXPECT_EQ(r.simple_calls,direct.simple_calls);
    EXPECT_EQ(r.run_writes,direct.run_writes);
    EXPECT_LT(r.commands,direct.commands)<<"still scanning commands per lane and pose";
    EXPECT_LT(r.coverage_pairs,direct.coverage_pairs)<<"still decoding coverage at every pose";
    EXPECT_LT(r.paints,direct.paints)<<"still looking up paints per lane";
    EXPECT_LT(r.scratch_bytes,8192u);
    EXPECT_EQ(r.packet.fallback,0u);
    EXPECT_EQ(r.packet.uses,direct.paints);
    EXPECT_EQ(r.packet.binds,r.paints);
    EXPECT_EQ(r.paint_color_flags,direct.paint_color_flags);
    EXPECT_EQ(r.packet.decode_lanes,r.nominated_union);
    EXPECT_EQ(r.view_binds,7u);
    EXPECT_EQ(r.packet.holes+r.nominations,7*r.nominated_union);
    EXPECT_EQ(direct.view_binds,direct.calls);
    EXPECT_EQ(r.tile_reads,direct.tile_reads);
    EXPECT_LE(r.packet.posts,r.commands);
    EXPECT_LE(r.coverage_pairs,r.packet.visits);
    std::cout<<"group frame="<<frame<<" probe_patch_B="<<check.payload
             <<" probe_capacity_B="<<check.capacity<<" probe_dirs_B="<<check.directories
             <<" probe_pose_B="<<check.pose<<" probe_live_min_B="<<check.live
             <<" old_overlay_calls="<<baseline.overlay_calls<<" old_clear_B="<<baseline.clear_bytes
             <<" old_store_B="<<baseline.store_bytes<<" old_pack_read_B="<<baseline.read_bytes
             <<" old_scratch_B="<<baseline.scratch_bytes
             <<" direct_scratch_B="<<direct.scratch_bytes<<" direct_commands_B="<<direct.commands*8
             <<" direct_coverage_B="<<direct.coverage_pairs*8<<" direct_paint_refs="<<direct.paints;
    report(std::cout,g,r);
  }
}

// Last page of the second wide header, with both complexity classes.
// Use a nonzero command and payload base. The simple side has an
// ALPHA with zero area but a live point. The complex side forces
// nearest-fragment merges and exercises both halves of a 64-bit mask.
TEST(GroupExposure, DirectLaneArithmetic) {
  using namespace render::tier0;
  ThreadPool pool(1);
  StripBuffer b;
  b.tiles={0,0,0,0, 1,9,3,1u<<15};
  b.commands={0,0};
  b.data={0,0,0};
  b.paints.resize(9);
  for (U rank=0;rank<9;++rank) {
    auto& p=b.paints[rank];
    p.flags=kPaintOpaque;
    p.entity=rank+10;
    p.color[0]=float(rank)/8;
    p.color[3]=1;
    for (U c=0;c<4;++c) p.fixed[c]=to_fixed(p.color[c]);
  }
  b.commands.insert(b.commands.end(),{command_word(kOpAlpha,56,59,0),0});
  for (U x=0;x<4;++x) b.data.insert(b.data.end(),{0x80402000u,0x8421u});
  b.commands.insert(b.commands.end(),{command_word(kOpFill,60,63,1),0});
  for (U rank=2;rank<9;++rank) {
    b.commands.push_back(command_word(kOpMask,60,63,rank));
    b.commands.push_back(U(b.data.size()-3));
    for (U i=0;i<16;++i) {
      const auto m=uint64_t{1}<<((rank-2)*10+i%4);
      b.data.push_back(U(m));
      b.data.push_back(U(m>>32));
    }
  }
  const std::array<uint8_t,2> columns{0,128};
  const retained::View v{b,b.commands,b.data,b.paints,columns,b.tiles,128,4,64,2,1,0x3f211000u,{}};
  constexpr U lanes=(1u<<31)|(1u<<28)|(1u<<11)|1u;
  Counts ref, direct;
  OverlayPages old;
  DirectLanes fresh;
  old.begin(v,pool,15,lanes,ref);
  fresh.begin(v,pool,15,lanes,direct);
  for (U i:{0u,11u,28u,31u}) {
    const auto raw=fresh.packed(v,i,direct);
    EXPECT_EQ(raw,old.packed(v,i,ref))<<i;
    EXPECT_EQ(fresh.entity(),old.image.entity[i])<<i;
    if (!i) {
      EXPECT_EQ(raw[3],0u);
      EXPECT_EQ(raw[4],0x3c00u);
    }
  }
  EXPECT_GT(ref.overflows,0u);
  EXPECT_EQ(direct.overflows,ref.overflows);
  EXPECT_EQ(direct.scalar_calls,4u);
  EXPECT_EQ(direct.simple_calls,2u);
  EXPECT_EQ(direct.tile_reads,1u);
  EXPECT_EQ(direct.commands,36u);
  EXPECT_EQ(direct.paints,18u);
  EXPECT_EQ(direct.coverage_pairs,16u);

  // Partially disjoint masks. A command in the complex half must not
  // look up a pose that nominated only the simple half, or vice versa.
  Temporal packet(Temporal::Views{v,v,v,v,v,v,v});
  Counts shared;
  const opening::Gather::Masks steps{lanes,1u,0,0,0,0,1u<<31};
  size_t seen=0;
  ASSERT_TRUE(packet.render(15,steps,lanes,shared,[&](U i,U k,const Raw* raw,U label) {
    EXPECT_EQ(bool(raw),bool(steps[k-1]&(1u<<i)));
    if (!raw) return;
    ++seen;
    EXPECT_EQ(*raw,old.packed(v,i,ref));
    EXPECT_EQ(label,old.image.entity[i]);
  }));
  EXPECT_EQ(seen,6u);
  EXPECT_EQ(shared.commands,9u);
  EXPECT_EQ(shared.coverage_pairs,16u);
  EXPECT_EQ(shared.paints,18u); // nine for all four, one and eight for the two singletons
  EXPECT_EQ(shared.packet.uses,27u);
  EXPECT_EQ(shared.packet.holes,22u);
  EXPECT_EQ(shared.packet.mask_pairs,14u);
  EXPECT_EQ(shared.packet.mask_uses,21u);
  EXPECT_GT(shared.overflows,direct.overflows);
}

// Same row across poses, including a row split between two storage
// spans, then equal counts on different rows. Also try a held first pose.
TEST(GroupExposure, OrdinalRowsAndSpill) {
  boundary::Inputs inputs;
  ThreadPool pool(1);
  Probe probe(pool,inputs.paths());
  opening::Gather g(pool,inputs.paths());
  Oracle check;
  History history;
  for (U visit=0;visit<3;++visit) {
    scene::DescriptionBuilder b;
    b.view(*inputs.frame(0,false,1)->view);
    for (U k=0;k<8;++k) {
      std::vector<scene::Draw2> stack(5,inputs.draw(3));
      for (auto& d:stack) d.opacity=.25f;
      if (k && !(visit==2 && k==1)) {
        stack[(visit==1 && k==5) ? 1 : 0].color={0,1,0,1};
        stack[4].color={float(k)/8,0,1,1};
      }
      b.overlay_step(std::move(stack));
    }
    const auto frame=b.finish();
    ASSERT_TRUE(g.build(*frame));
    ASSERT_GT(g.cost().spill_bytes,0u);
    ASSERT_NO_FATAL_FAILURE(check.prepare(probe,*frame,g));
    const auto r=replay<Ordinal>(g,pool,history,check);
    check.verify(g,r);
    EXPECT_EQ(r.packet.binds,0u);
    EXPECT_EQ(r.packet.uses,5*r.nominations);
    EXPECT_EQ(r.nominations,(visit==2 ? 6u : 7u)*64u);
    if (visit==1 || !Ordinal::supports_offsets) {
      EXPECT_EQ(r.packet.slot_reads,0u);
      EXPECT_EQ(r.paints,r.packet.uses);
    } else if (visit==0) {
      EXPECT_EQ(r.packet.slot_reads,r.packet.posts);
      EXPECT_EQ(r.paints,0u);
      EXPECT_EQ(r.packet.slot_uses,r.packet.uses);
    }
  }
}

// Span cap is local storage policy, not a limit on eligible scenes.
// No partial emission or counters credited to the abandoned fast path.
TEST(GroupExposure, OverloadedPacket) {
  boundary::Inputs inputs;
  ThreadPool pool(1);
  Probe probe(pool,inputs.paths());
  opening::Gather g(pool,inputs.paths());
  scene::DescriptionBuilder b;
  b.view(*inputs.frame(0,false,1)->view);
  for (U k=0;k<8;++k) {
    std::vector<scene::Draw2> stack(Temporal::limit+1,inputs.draw(3));
    for (auto& d:stack) d.opacity=.5f;
    if (k) stack.back().color={0,1,0,1};
    b.overlay_step(std::move(stack));
  }
  const auto frame=b.finish();
  ASSERT_TRUE(g.build(*frame));
  Oracle check;
  History history;
  ASSERT_NO_FATAL_FAILURE(check.prepare(probe,*frame,g));
  const auto r=replay(g,pool,history,check);
  check.verify(g,r);
  EXPECT_EQ(r.packet.fallback,2u);
  EXPECT_EQ(r.packet.decode_lanes,0u);
  EXPECT_GT(r.packet.posts,0u); // charge abandoned work
  EXPECT_EQ(r.scalar_calls,448u);
  EXPECT_EQ(r.changed_union,64u);
}

// A step without nominations after a deviation returns to *opening*.
// The next held exposure still has to restore the previous dirty pages.
// Changing just the opening label (even to zero) needs no colour page.
TEST(GroupExposure, HolesRestorationAndPicks) {
  boundary::Inputs inputs;
  ThreadPool pool(1);
  Probe probe(pool,inputs.paths());
  opening::Gather g(pool,inputs.paths());
  History history;
  Oracle check;
  for (unsigned visit=0;visit<3;++visit) {
    scene::DescriptionBuilder b;
    b.view(*inputs.frame(0,false,1)->view);
    for (U k=0;k<8;++k) {
      auto paint=inputs.draw(3);
      paint.entity=k ? 99 : visit==2 ? 0 : 42;
      if (!visit && (k==1 || k==3 || k==4)) paint.color={0,1,0,1};
      b.overlay_step({paint});
    }
    const auto frame=b.finish();
    ASSERT_TRUE(g.build(*frame));
    ASSERT_NO_FATAL_FAILURE(check.prepare(probe,*frame,g));
    const auto r=replay(g,pool,history,check);
    check.verify(g,r);
    EXPECT_EQ(r.partial,visit!=0);
    EXPECT_EQ(r.sent,visit==2 ? 0u : 2u);
    EXPECT_EQ(r.changed_union,visit ? 0u : 64u);
    EXPECT_EQ(r.changes,visit ? 0u : 192u);
    EXPECT_EQ(g.opening().pick(31),visit==2 ? 0u : 42u);
  }
}
} // namespace
} // namespace palladion::pq::group
