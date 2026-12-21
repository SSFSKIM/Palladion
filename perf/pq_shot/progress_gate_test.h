#pragma once
// Post-publication only: real encoded steps, compared with the ordinary
// (unfiltered, uncollapsed) overlay bridge on the same synthetic input.
#include "cpp/render/tier0/tests/snapshot_scene.h"

namespace pqprogress {
inline void gateControls() {
#if PQ_STROKE_REPLAY
  palladion::pq::cubic::controls();
#endif
  namespace s=palladion::schema;
  namespace t=palladion::render::tier0;
  using tier0_test::Outline;
  pqevent::Proof proof;
  pqevent::eventControls([&](const auto& a,const auto& b){return proof.same(a,b);});
  auto check=[](bool ok){if (!ok) throw std::runtime_error("progress gate control");};
  tier0_test::SnapshotScene scene(1920,1080);
  // A A B B clear clear A A. Only an entity changes at B.
  for (int j=0;j<8;++j) {
    auto& step=scene.step();
    if (j==4 || j==5) continue;
    auto put=[&](const Outline& path,uint32_t id) -> s::Draw2DT& {
      auto d=tier0_test::inline_draw(path,{1,0,0,1},1,id);
      d->transform=tier0_test::affine2f(1,0,0,-1,-960,540);
      return *step.draws.emplace_back(std::move(d));
    };
    auto pen=[&](const Outline& path,uint32_t id,s::LineCap cap,s::LineJoin join) {
      auto& d=put(path,id);
      d.stroke=std::make_unique<s::StrokeT>();
      d.stroke->width=6; d.stroke->cap=cap; d.stroke->join=join; d.stroke->miter_limit=6;
    };
    put(Outline().move(-50,0).line(-21,10).line(-50,20).close(),1);
    put(Outline().move(-10,-10).line(1930,-10).line(1930,1090).line(-10,1090).close(),
        j==2 || j==3 ? 0 : 2);
    pen(Outline().move(-46,367.5f).line(-9,375).line(-46,382.5f),3,
        s::LineCap::Butt,s::LineJoin::Miter); // only the tip enters
    const auto far=Outline().move(40,-40).line(50,-30);
    pen(far,4,s::LineCap::Round,s::LineJoin::Round);
    put(Outline().move(-1,7).line(-1,9),5);
    pen(far,6,s::LineCap::Square,s::LineJoin::Bevel); // fallback even offscreen
    put(Outline().move(1922,9).line(1923,9),7);
    put(Outline().move(50,1081).line(55,1081),8);
  }
  auto data=scene.pack();
  const auto& snap=*flatbuffers::GetRoot<s::FrameSnapshot>(data.data());
  const t::PathResource fetch=[&](const auto& h){return scene.resource(h);};
  t::OverlayLists full,out;
  t::overlay_lists(snap,1920,1080,fetch,t::kFlattenTolerance,full);
  Gate gate;
  gate.gather(snap,fetch,out);
  check(out.steps.size()==4 && out.steps[2].draws.empty());
  check(out.paths.size()==3*(8+2)); // no repeated local paths or skipped outlines
  constexpr size_t ordinals[]={1,2,4,5,7};
  for (size_t run=0;run<4;++run) {
    check(gate.index(run)==int(run*2));
    if (run==2) continue;
    const auto& got=out.steps[run].draws;
    check(got.size()==std::size(ordinals));
    for (size_t i=0;i<got.size();++i) {
      const auto& a=got[i];
      const auto& b=full.steps[run*2].draws[ordinals[i]];
      check(a.entity==b.entity && a.transform==b.transform && a.color==b.color && a.rule==b.rule &&
            a.path->verbs()==b.path->verbs() && a.path->points()==b.path->points());
    }
  }
  const auto& tip=out.steps[0].draws[1].path->points();
  check(std::any_of(tip.begin(),tip.end(),[](auto p){return p.x>0;}));
  // Continue A across a group boundary, then keep B's true ordinal.
  // If the predecessor is B instead, the owner change must survive.
  Gate sameBoundary,differentBoundary;
  const auto& steps=*snap.overlay()->steps();
  sameBoundary.gather(snap,fetch,out,steps.Get(7));
  check(out.steps.size()==3 && sameBoundary.index(0)==2 && sameBoundary.index(2)==6);
  differentBoundary.gather(snap,fetch,out,steps.Get(3));
  check(out.steps.size()==4 && differentBoundary.index(0)==0);
  const auto prior=data;
  const auto* previous=flatbuffers::GetRoot<s::FrameSnapshot>(prior.data())->overlay()->steps()->Get(7);
  scene.f.overlay->steps.resize(1);
  data=scene.pack();
  Gate held;
  held.gather(*flatbuffers::GetRoot<s::FrameSnapshot>(data.data()),fetch,out);
  check(out.steps.size()==1 && held.index(0)==0 && out.steps[0].draws.size()==5);
  Gate continued;
  continued.gather(*flatbuffers::GetRoot<s::FrameSnapshot>(data.data()),fetch,out,previous);
  check(out.steps.empty() && out.paths.empty());
  scene.step();
  data=scene.pack();
  bool refused=false;
  try { Gate{}.gather(*flatbuffers::GetRoot<s::FrameSnapshot>(data.data()),fetch,out); }
  catch (const std::invalid_argument&) { refused=true; }
  check(refused);
  tier0_test::SnapshotScene oversized(1920,1080);
  oversized.step().draws.push_back(oversized.resource_draw(1,Outline().move(0,0),{1,0,0,1},1));
  data=oversized.pack();
  const std::vector<uint8_t> large((1u<<20)+1);
  refused=false;
  try {
    Gate{}.gather(*flatbuffers::GetRoot<s::FrameSnapshot>(data.data()),
                  [&](const auto&){return std::span<const uint8_t>(large);},out);
  } catch (const std::length_error&) { refused=true; }
  check(refused);
  std::cout<<"progressGateControls resource_cap=1 starts=0,2,4,6 owner=1 clear=1 return=1 miter=1 guard=1"
             " winding=1 fallback=1 held=1 extent=1 continued=1 exact=1\n";
}
} // namespace pqprogress
