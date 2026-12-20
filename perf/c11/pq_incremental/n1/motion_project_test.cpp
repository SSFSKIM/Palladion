// Test-only discriminator upstream of motion::Producer. Candidate first;
// neither the complete bridge nor its expanded paths are an input.
#include "motion.h"
#include "motion_project.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/frame_program.h"
#include <gtest/gtest.h>
#include <cstdlib>
#include <cstring>
#include <iostream>

namespace palladion::pq::motion {
namespace {
using namespace render::tier0;

PathResource paths(std::shared_ptr<const scene::OpenedScene> scene) {
  return [scene=std::move(scene)](const schema::Hash256& h) {
    ir::Hash key;
    std::memcpy(key.bytes.data(),h.bytes()->data(),key.bytes.size());
    return scene->evaluator().resource(key).value();
  };
}

struct Full {
  explicit Full(PathResource p):lookup(std::move(p)) {}
  PathResource lookup;
  OverlayLists all;
  size_t wire=0,submitted=0,strokes=0,fetches=0;
  bool build(const scene::FrameDescription& f) {
    const auto data=scene::to_snapshot(f);
    wire=data.size();
    submitted=strokes=fetches=0;
    const auto* snap=flatbuffers::GetRoot<schema::FrameSnapshot>(data.data());
    for (const auto* step:*snap->overlay()->steps()) if (step->draws())
      for (const auto* d:*step->draws()) {
        ++submitted;
        strokes+=d->stroke()!=nullptr;
      }
    overlay_lists(*snap,width,height,[&](const auto& h){ ++fetches; return lookup(h); },kFlattenTolerance,all);
    return all.steps.size()==steps;
  }
  const DisplayList& operator[](size_t k) const { return all.steps.at(k); }
};

bool identical(const Draw& a,const Draw& b) {
  auto same=[](const auto& x,const auto& y) {
    return x.size()==y.size() && (x.empty() || !std::memcmp(x.data(),y.data(),x.size()*sizeof(x.front())));
  };
  return a.entity==b.entity && a.rule==b.rule && same(a.color,b.color) &&
      !std::memcmp(&a.transform,&b.transform,sizeof(a.transform)) &&
      same(a.path->verbs(),b.path->verbs()) && same(a.path->points(),b.path->points());
}

TEST(IllustrationProjection, BeforeExpansion) {
  const auto* path=std::getenv("PLD_MOTION_ILLUSTRATION");
  ASSERT_TRUE(path);
  ir::Diagnostics diag;
  auto opened=scene::OpenedScene::open_file(path,diag);
  ASSERT_TRUE(opened);
  ASSERT_EQ(opened->duration(),360);
  if (const char* expected=std::getenv("PLD_MOTION_HASH"))
    ASSERT_EQ(opened->package_hash().hex(),expected);
  scene::Worker worker(opened);
  Projector candidate(paths(opened));
  Full oracle(paths(opened));
  std::cout<<"projection package="<<opened->package_hash().hex()<<'\n';
  bool cold=true;
  for (unsigned position:{274u,275u,295u,310u,274u,200u,290u,330u}) {
    SCOPED_TRACE(position);
    const auto frame=worker.describe(position,steps,diag);
    ASSERT_TRUE(frame);
    const bool hit=candidate.build(*frame);
    const bool distinct=oracle.build(*frame);
    EXPECT_EQ(distinct,position!=330);
    EXPECT_EQ(hit,position!=200 && distinct);
    std::cout<<"projection frame="<<position<<" accepted="<<hit
             <<" full_B="<<oracle.wire<<" subset_B="<<candidate.wire
             <<" full_draws="<<oracle.submitted<<" selected="<<candidate.submitted
             <<" full_strokes="<<oracle.strokes<<" expanded="<<candidate.strokes
             <<" full_fetches="<<oracle.fetches<<" fetches="<<candidate.fetches
             <<" cold="<<candidate.cold<<" movers="<<candidate.movers
             <<" encoded_B="<<candidate.encoded<<" compared_B="<<candidate.compared
             <<" aliases="<<candidate.aliases<<" signatures_B="<<candidate.signatures
             <<" static_paths_B="<<candidate.stationary_bytes<<" mobile_paths_B="<<candidate.active_bytes
             <<" expanded_frame_B="<<candidate.frame_bytes
             <<" visible_B="<<candidate.visible_bytes<<" subset_peak_B="<<candidate.peak_subset
             <<" subset_draw_B="<<candidate.subset_draw_bytes
             <<" copied_B="<<candidate.draw_copies*sizeof(Draw)
             <<" relabel_B="<<candidate.label_writes*sizeof(uint32_t)<<'\n';
    if (position==200 || !distinct) {
      EXPECT_EQ(candidate.submitted,0u);
      EXPECT_THROW((void)candidate.frame(),std::logic_error);
      cold=true;
      continue;
    }
    ASSERT_TRUE(hit);
    EXPECT_EQ(candidate.cold,cold);
    EXPECT_LT(candidate.submitted,oracle.submitted/(cold ? 4 : 16));
    EXPECT_LT(candidate.strokes,oracle.strokes/(cold ? 4 : 16));
    for (unsigned k=0;k<steps;++k) {
      const auto& a=candidate[k];
      const auto& b=oracle[k];
      ASSERT_EQ(a.width,b.width);
      ASSERT_EQ(a.height,b.height);
      ASSERT_EQ(a.draws.size(),b.draws.size());
      for (size_t i=0;i<b.draws.size();++i)
        if (!identical(a.draws[i],b.draws[i])) FAIL()<<"expanded mismatch step="<<k<<" rank="<<i;
    }
    cold=false;
  }
}

// Compare the complete input to the verified fold. Only the evidence
// side expands a dense frame; do not compare two rendered pictures and
// lose evidence for covered strokes or the omitted old support.
void compare_streams(const Exposure& candidate,const Exposure& reference) {
  ASSERT_EQ(candidate.cold,reference.cold);
  ASSERT_TRUE(std::ranges::equal(candidate.labels,reference.labels));
  ASSERT_TRUE(std::ranges::equal(candidate.current,reference.current));
  ASSERT_TRUE(std::ranges::equal(candidate.previous,reference.previous));
  struct Pair { Stream actual,expected; };
  std::vector<Pair> seen;
  for (unsigned k=0;k<steps;++k)
    for (unsigned id=0;id<cols*rows;++id) {
      const auto a=candidate.cell(k,id), b=reference.cell(k,id);
      if (a.complex!=b.complex || a.reclassified!=b.reclassified)
        FAIL()<<"cell class "<<k<<':'<<id;
      for (unsigned j=0;j<2;++j) {
        auto x=a.streams[j], y=b.streams[j];
        auto already=[&](const Pair& p) {
          return p.actual.source==x.source && p.expected.source==y.source &&
              p.actual.ordinal.data()==x.ordinal.data() && p.expected.ordinal.data()==y.ordinal.data() &&
              p.actual.ordinal.size()==x.ordinal.size() && p.expected.ordinal.size()==y.ordinal.size();
        };
        if (std::ranges::any_of(seen,already)) continue;
        ASSERT_TRUE(std::ranges::equal(x.ordinal,y.ordinal))<<k<<':'<<id;
        ASSERT_TRUE(x.source->same_content(*y.source))<<k<<':'<<id;
        seen.push_back({x,y});
      }
    }
}

TEST(IllustrationProjection, IntoStrips) {
  const auto* path=std::getenv("PLD_MOTION_ILLUSTRATION");
  ASSERT_TRUE(path);
  ir::Diagnostics diag;
  auto opened=scene::OpenedScene::open_file(path,diag);
  ASSERT_TRUE(opened);
  ASSERT_EQ(opened->duration(),360);
  if (const char* expected=std::getenv("PLD_MOTION_HASH"))
    ASSERT_EQ(opened->package_hash().hex(),expected);
  scene::Worker worker(opened);
  ThreadPool pool(1);
  Full oracle(paths(opened));
  constexpr auto policy=Producer::Repair::OnDemand;
  Projector projected(paths(opened),pool,policy);
  const auto& candidate=projected.producer();
  Producer reference(pool,policy);
  for (unsigned position:{274u,275u,295u,310u,274u,200u,290u,330u}) {
    SCOPED_TRACE(position);
    const auto d=worker.describe(position,steps,diag);
    ASSERT_TRUE(d);
    const bool admitted=projected.build(*d);
    const bool distinct=oracle.build(*d);
    Frame f;
    if (distinct) std::move(oracle.all.steps.begin(),oracle.all.steps.end(),f.begin());
    else reference.reset();
    ASSERT_EQ(admitted,distinct && reference.build(f));
    ASSERT_EQ(admitted,position!=330 && position!=200);
    if (!admitted) {
      EXPECT_THROW((void)candidate.exposure(),std::logic_error);
      continue;
    }
    ASSERT_NO_FATAL_FAILURE(compare_streams(candidate.exposure(),reference.exposure()));
    const auto& w=candidate.cost();
    EXPECT_EQ(w.discovery_pairs,0u);
    EXPECT_EQ(projected.frame_bytes,0u);
    EXPECT_EQ(w.sublist_bytes,w.selected*sizeof(Draw)); // recovery only
    EXPECT_EQ(w.segments,reference.cost().segments);
    std::cout<<"direct frame="<<position<<" selected="<<projected.submitted
             <<" full="<<oracle.submitted<<" signatures_B="<<projected.signatures
             <<" intermediate_B="<<projected.frame_bytes<<" tags_B="<<4*projected.label_writes
             <<" temp_selected_B="<<projected.stationary_bytes+projected.active_bytes
             <<" encoded_B="<<projected.encoded<<" compared_B="<<projected.compared
             <<" full_key_B="<<reference.cost().key_bytes
             <<" full_path_B="<<reference.cost().path_bytes<<" "<<w<<'\n';
  }
}
} // namespace
} // namespace palladion::pq::motion
