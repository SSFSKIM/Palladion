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

  void page(size_t j,U id,U delta,const Picture* out) {
    const auto& site=sites.at(j);
    require(j==seen++ && id==site.page,"wrong emission order");
    require(delta==site.changed,"wrong changed-lane union");
    require(bool(out)==bool(must[id/8]&(1u<<(id%8))),"wrong restoration or dirty page");
    sent+=bool(out);
    for (U i=0;i<32;++i) {
      const auto expected=reference(site.raw,i);
      if (out) {
        const auto& got=(*out)[i];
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
  History history;
  Oracle check;
  struct Seek { U frame, changes; };
  // Mid-exposure replacement, warm seeks, shortened opening and return.
  constexpr Seek visits[]={{0,0},{1,72881},{2,72776},{14,72966},{60,0},{599,60234},{1,72881}};
  for (auto [frame,changes]:visits) {
    SCOPED_TRACE(frame);
    ASSERT_NO_FATAL_FAILURE(describe(frame));
    ASSERT_TRUE(description->scene3->lights.empty());
    ASSERT_EQ(description->scene3->environment,scene::Vec3{});
    if (!g.build(*description)) {
      history.valid=false;
      ASSERT_EQ(changes,0u);
      std::cout<<"group frame="<<frame<<" unavailable\n";
      continue;
    }
    ASSERT_NE(changes,0u);
    ASSERT_EQ(g.seed(),!history.valid);
    ASSERT_NO_FATAL_FAILURE(check.prepare(probe,*description,g));
    ASSERT_EQ(check.changes,changes);
    const auto r=replay(g,pool,history,check);
    check.verify(g,r);
    ASSERT_GT(r.nominations,0u);
    EXPECT_EQ(r.resolver_bytes,0u)<<"still materialized the later Overlay planes";
    EXPECT_LT(r.scratch_bytes,check.pose);
    std::cout<<"group frame="<<frame<<" probe_patch_B="<<check.payload
             <<" probe_capacity_B="<<check.capacity<<" probe_dirs_B="<<check.directories
             <<" probe_pose_B="<<check.pose<<" probe_live_min_B="<<check.live;
    report(std::cout,g,r);
  }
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
