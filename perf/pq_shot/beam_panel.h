#pragma once
// Private cold panel, after the unchanged per-pose selection and key.
#include "cpp/media/tests/delivery/geometry_local.h"
#include "beam_clock.h"
#include "../c11/pq_incremental/n1/beam_patch.h"
#include "beam_stream.h"

namespace pqbeam {
// Executed separately after sealing. Compare every field, including
// the exact order and bits of the fans, with the full display path.
inline void panelControls() {
  namespace t=palladion::render::tier0;
  using Path=palladion::curve::Path;
  using Rule=t::FillRule;
  auto box=[](Path& p,float l,float top,float r,float bottom) {
    p.move_to({l,top}).line_to({r,top}).line_to({r,bottom}).line_to({l,bottom}).close();
  };
  Path outer,ink,silent,remote,stroke,ring;
  box(outer,-50,-50,2048,1300); // inside without any local edges
  box(ink,900,340,918.5f,440);
  silent.move_to({917,340}).line_to({917,440}).close();
  box(remote,700,330,760,450);
  box(stroke,931.25f,430,935,440);
  box(ring,899,331,956,480);
  box(ring,922.5f,347.25f,932.5f,433.25f);
  t::DisplayList selected{1920,1080,{}};
  t::Draw far{&remote,{},{0,1,0,1},Rule::NonZero,55};
  PanelHistory panel;
  TimeHistory reference;
  t::ThreadPool pool{1};
  t::StripBuilder builder(pool);
  t::StripBuffer full;
  size_t checked=0;
  auto verify=[&] {
    auto unfiltered=selected;
    unfiltered.draws.insert(unfiltered.draws.begin(),far);
    const auto got=panel.gather(selected);
    builder.build(unfiltered,{},full);
    const auto expected=reference.gather(unfiltered,full);
    demand(got.size()==1440 && got.size()==expected.size());
    for (size_t i=0;i<got.size();++i) {
      const auto& a=got[i];
      const auto& b=expected[i];
      demand(a.raw==b.raw && a.owner==b.owner && a.type==b.type && a.edges.size()==b.edges.size());
      for (size_t k=0;k<a.edges.size();++k) {
        using Bits=std::array<uint64_t,5>;
        demand(std::bit_cast<Bits>(a.edges[k])==std::bit_cast<Bits>(b.edges[k]));
      }
      ++checked;
    }
    return got;
  };
  selected.draws.push_back({&outer,{},{0,0,1,1},Rule::NonZero,7});
  selected.draws.push_back({&ink,{},{1,0,0,1},Rule::NonZero,27});
  const auto alone=verify().front();
  // No paint at any tap. Removing this draw changes a neighbouring
  // half pixel from MASK to byte alpha in the original 4x4 tile.
  selected.draws.push_back({&silent,{},{0,1,0,1},Rule::NonZero,99});
  const auto paired=verify().front();
  demand(alone.raw!=paired.raw && alone.owner==27 && paired.owner==27);
  demand(alone.type==Type::Zero && paired.type==Type::Zero);
  selected.draws={{&outer,{},{},Rule::NonZero,50},
                  {&ring,{},{0,0,.5f,.5f},Rule::EvenOdd,42},
                  {&stroke,{},{.25f,0,0,.25f},Rule::NonZero,0}};
  const auto detail=verify();
  demand(detail.front().owner==42 && detail.back().owner==0);
  demand(detail[14*90+89].type==Type::Boundary);
  selected.draws.clear();
  for (const auto& r:verify()) demand(!r.owner && r.type==Type::Constant && r.edges.empty());
  std::cout<<"panelControls exact="<<checked<<" class_flip=1 remote=1 zero_owner=1 clear=1\n";
}
} // namespace pqbeam
