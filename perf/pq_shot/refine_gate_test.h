#pragma once
// Post-seal only. Use the real snapshot bridge on both sides, not an
// imitation that already knows which ordinals the gate will admit.
#include "cpp/render/tier0/tests/snapshot_scene.h"

namespace pqrefine {
inline void gateControls() {
  namespace t=palladion::render::tier0;
  namespace s=palladion::schema;
  using tier0_test::Outline;
  auto check=[](bool ok){if (!ok) throw std::runtime_error("refine gate control");};
  tier0_test::SnapshotScene scene(1920,1080);
  auto& first=scene.step();
  auto put=[&](const Outline& path,uint32_t id) -> s::Draw2DT& {
    auto d=tier0_test::inline_draw(path,{1,0,0,1},1,id);
    d->transform=tier0_test::affine2f(1,0,0,-1,-960,540); // fixture points already in pixels
    return *first.draws.emplace_back(std::move(d));
  };
  auto pen=[&](const Outline& path,uint32_t id,s::LineCap cap,s::LineJoin join) {
    auto& d=put(path,id);
    d.stroke=std::make_unique<s::StrokeT>();
    d.stroke->width=6; d.stroke->cap=cap; d.stroke->join=join; d.stroke->miter_limit=6;
  };
  put(Outline().move(-5,-5).line(1925,-5).line(1925,1085).line(-5,1085).close(),1);
  const auto gap=Outline().move(500,373).line(510,375);
  pen(gap,2,s::LineCap::Round,s::LineJoin::Round); // inside global box but no tile
  pen(Outline().move(850,367.5f).line(887,375).line(850,382.5f),3,
      s::LineCap::Butt,s::LineJoin::Miter);
  put(Outline().move(900,340).line(918.5f,340).line(918.5f,440).line(900,440).close(),4);
  put(Outline().move(917,340).line(917,440).close(),0); // silent class contact
  put(Outline().move(895,373).line(895,374),6); // closed one-pixel guard
  put(Outline().move(894,373).line(894,374),7);
  put(Outline().move(950,371).line(951,371),8);
  put(Outline().move(950,370).line(951,370),9);
  pen(gap,10,s::LineCap::Square,s::LineJoin::Bevel); // unsupported: keep even on miss
  put(Outline().move(1,1).line(2,2),11);
  put(Outline().move(1918,1078).line(1919,1079),12);
  // Same resource and rank in two poses, but only the later placement reaches.
  for (int j=0;j<2;++j) {
    auto d=scene.resource_draw(42,gap,{0,1,0,1},13);
    d->transform=tier0_test::affine2f(1,0,0,-1,-960+420*j,540);
    scene.step().draws.push_back(std::move(d));
  }

  for (int j=3;j<16;++j) scene.step(); // empty stored poses must stay in order
  auto bytes=scene.pack();
  const auto& snap=*flatbuffers::GetRoot<s::FrameSnapshot>(bytes.data());
  const t::PathResource fetch=[&](const auto& h){return scene.resource(h);};
  std::vector<uint8_t> mask(480*270);
  mask.front()=mask[93*480+229]=mask.back()=1;
  t::OverlayLists full,out;
  t::overlay_lists(snap,1920,1080,fetch,t::kFlattenTolerance,full);
  Gate{}.gather(snap,fetch,mask,out);
  check(out.steps.size()==16 && out.steps[1].draws.empty() && out.steps[2].draws.size()==1);
  check(out.steps.back().draws.empty() && out.steps.back().width==1920);
  check(out.steps[2].draws[0].transform==full.steps[2].draws[0].transform);
  check(out.paths.size()+1==full.paths.size()); // rejected stroke never expanded
  constexpr size_t keep[]={0,2,3,4,5,7,9,10,11};
  auto& list=out.steps[0];
  check(list.draws.size()==std::size(keep));
  for (size_t i=0;i<std::size(keep);++i) {
    const auto& a=list.draws[i];
    const auto& b=full.steps[0].draws[keep[i]];
    check(a.entity==b.entity && a.transform==b.transform && a.color==b.color && a.rule==b.rule &&
          a.path->verbs()==b.path->verbs() && a.path->points()==b.path->points());
  }
  const auto& tip=list.draws[1].path->points();
  check(std::any_of(tip.begin(),tip.end(),[](auto p){return p.x>=896 && p.y>=372 && p.y<376;}));
  t::ThreadPool pool{1};
  t::StripBuilder builder(pool);
  t::StripBuffer strip;
  auto complex=[&](const t::DisplayList& l) {
    builder.build(l,{},strip);
    return (strip.tiles.at(t::kTileWords*(93*30+14)+3)&(1u<<5))!=0;
  };
  check(complex(full.steps[0]) && complex(list));
  list.draws.erase(list.draws.begin()+3);
  check(!complex(list));

  auto rejects=[&] {
    try { Gate{}.gather(snap,fetch,mask,out); }
    catch (const std::invalid_argument&) { return true; }
    return false;
  };
  mask[1]=2; check(rejects());
  mask[1]=0; mask.pop_back(); check(rejects());
  std::cout<<"refineGateControls union=1 winding=1 miter=1 guard=1 fallback=1 class_flip=1"
             " moved=1 malformed=2 exact=1\n";
}
} // namespace pqrefine
