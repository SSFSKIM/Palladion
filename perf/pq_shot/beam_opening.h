#pragma once
// Private sample-zero pick for the 16 x 90 panel. The caller supplies
// the actual expanded opening pose, never a midpoint or colour record.
#include "geometry_local.h"
#include "beam_clock.h"

namespace pqbeam {
// Independent dense stock check, never used for the measured pick.
inline void openingControls() {
  namespace t=palladion::render::tier0;
  using Path=palladion::curve::Path;
  using Rule=t::FillRule;
  auto ring=[](Path& p,float x0,float y0,float x1,float y1) {
    p.move_to({x0,y0}).line_to({x1,y0}).line_to({x1,y1}).line_to({x0,y1}).close();
  };
  Path back,left,hole,none,steep,wide;
  ring(back,-100,-100,2200,1300); // neither vertical leg inside the panel
  const float tie=920.375f;
  ring(left,-1,344,tie,350);
  ring(left,-1,350,std::nextafter(tie,0.f),354);
  ring(hole,919,360.125f,933,372.125f);
  ring(hole,923,363.125f,929,369.125f);
  ring(none,926,380,931,390); // a covering entity zero is not a miss
  steep.move_to({-500,373}).line_to({2000,373.25f}).line_to({2000,374}).close();
  for (int i=0;i<16;++i) ring(wide,919,430,934,434);
  t::DisplayList list{1920,1080,{}};
  auto paint=[&](const Path& p,float a,uint32_t id,Rule rule=Rule::NonZero) {
    list.draws.push_back({&p,{},{0,0,0,a},rule,id});
  };
  paint(back,1,7);
  paint(left,.25f,41);
  paint(hole,1,29,Rule::EvenOdd);
  paint(none,0x1p-26f,0);
  paint(steep,.75f,83);
  paint(wide,1,104);
  paint(back,0,999);
  t::ThreadPool pool{1};
  t::StripBuilder builder{pool};
  t::StripBuffer stock;
  t::Overlay full;
  OpeningLabels picks;
  auto verify=[&] {
    const auto labels=picks.gather(list);
    builder.build(list,{},stock);
    demand(!stock.stats.gap_violations);
    t::resolve(stock,pool,full);
    demand(labels.size()==1440);
    for (int y=344;y<434;++y) for (int x=918;x<934;++x)
      demand(labels[(x-918)*90+y-344]==full.entity[1920*y+x]);
    return labels;
  };
  const auto labels=verify();
  auto at=[&](int x,int y) { return labels[(x-918)*90+y-344]; };
  demand(at(920,344)==41 && at(920,351)==7);
  demand(at(925,360)==29 && at(925,363)==7 && at(925,369)==29 && at(925,372)==7);
  demand(at(929,385)==0 && at(925,385)==7 && at(933,433)==104);
  list.draws.clear();
  for (auto id:verify()) demand(!id);
  std::cout<<"openingControls stock=1440 clear=1440 ties=1 parity=1 zero_owner=1 wide=1\n";
}
} // namespace pqbeam
