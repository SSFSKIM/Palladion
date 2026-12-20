#pragma once
// Private time-of-sample probe: consume one original full display
// list at a time. The caller owns the SDK clock and sequence checks.
#include "beam_lanes.h"
#include <memory>

namespace pqbeam {
// After the real spool is sealed. Compare a non-tile-aligned slab
// to all stock fields from the independent full-frame resolve.
inline void clockControls() {
  namespace t=palladion::render::tier0;
  t::ThreadPool pool{1};
  t::StripBuilder builder{pool};
  t::StripBuffer fb;
  t::Overlay dense;
  t::DisplayList list{1920,1080,{}};
  palladion::curve::Path first,last,diagonal;
  first.move_to({918.25f,344}).line_to({919,344}).line_to({919,345}).line_to({918.25f,345}).close();
  last.move_to({933.5f,433}).line_to({934,433}).line_to({934,434}).line_to({933.5f,434}).close();
  diagonal.move_to({916,360}).line_to({939,409}).line_to({920,380}).close();
  list.draws.push_back({&first,{},{.5f,0,0,.5f},t::FillRule::NonZero,73});
  list.draws.push_back({&last,{},{0,1,0,1},t::FillRule::NonZero,99});
  list.draws.push_back({&diagonal,{},{0,0,.75f,.75f},t::FillRule::EvenOdd,212});
  builder.build(list,{},fb);
  t::resolve(fb,pool,dense);
  TimeHistory source;
  const auto slab=source.gather(list,fb);
  demand(slab.size()==1440);
  for (int y=344;y<434;++y) for (int x=918;x<934;++x) {
    const size_t i=1920*y+x;
    const auto& r=slab[(x-918)*90+(y-344)];
    for (unsigned c=0;c<4;++c) {
      demand(r.raw[c]==std::bit_cast<uint16_t>(_Float16(dense.rgba[4*i+c])));
      demand(r.raw[c+4]==std::bit_cast<uint16_t>(_Float16(dense.alpha_at[4*i+c])));
    }
    demand(r.owner==dense.entity[i]);
  }
  auto mass=[](const Record& r) {
    demand(r.type==Type::Boundary);
    double sum=0;
    for (auto e:r.edges) sum+=.5*(e.a.x*e.b.y-e.a.y*e.b.x)*e.weight;
    return sum;
  };
  demand(slab.front().owner==73 && mass(slab.front())==.625);
  demand(slab.back().owner==0 && mass(slab.back())==.5);
  // The next pose may erase everything. Neither owners nor geometry
  // from the preceding borrowed slab may survive.
  list.draws.clear();
  const auto clear=source.gather(list);
  demand(clear.size()==1440);
  for (const auto& r:clear)
    demand(!r.owner && r.raw==Record{}.raw && r.type==Type::Constant && r.edges.empty());
  std::cout<<"clockControls dense=1440 clear=1440 corners=2 mismatches=0\n";
}
} // namespace pqbeam
