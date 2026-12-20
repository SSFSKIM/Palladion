#pragma once
// Private executable control, after geometry_local.h and beam_history.h.
namespace pqbeam {
inline void historyControls() {
  namespace t=palladion::render::tier0;
  auto rejects=[](auto test) {
    try { test(); } catch (const std::runtime_error&) { return; }
    throw std::runtime_error("history accepted an invalid borrow");
  };
  History h;
  h.empty(0);
  rejects([&] { (void)h.sparse(); });
  rejects([&] { h.empty(0); });

  // Right pair of tiles above a left pair. Physical packing is in
  // the opposite order from x-major records. Each pair covers one
  // complete 128-wide stratum on each of its four pixel rows.
  const std::vector<unsigned> tiles{28,29,30,31};
  uint32_t seed=15485863;
  for (int i=0;i<15;++i) seed=1664525u*seed+1013904223u;
  const int target=1792+int(seed>>25);
  using Path=palladion::curve::Path;
  Path top,lower;
  const float edge=float(target)+.5f;
  top.move_to({1700,-1}).line_to({edge,-1}).line_to({edge,4}).line_to({1700,4}).close();
  lower.move_to({-1,4}).line_to({160,4}).line_to({160,12}).line_to({-1,12}).close();
  t::DisplayList list{1920,1080,{}};
  list.draws.push_back({&top,{},{},t::FillRule::NonZero,77}); // inactive
  list.draws.push_back({&top,{},{0,.5f,0,.5f},t::FillRule::NonZero,37});
  list.draws.push_back({&lower,{},{1,0,0,1},t::FillRule::NonZero,99});
  t::ThreadPool pool{1};
  t::lift::LocalRows local(pool);
  t::Overlay stock;
  for (unsigned j=0;j<8;++j) {
    if (j==4) list.draws[1].color={}; // clear replacement, not a held pose
    t::lift::Rows cost;
    const auto packed=local.assemble(list,tiles,cost);
    t::resolve(packed,pool,stock);
    if (!j) {
      rejects([&] { History bad; bad.local(0,1,list,tiles,stock,local); });
      auto copy=list;
      rejects([&] { History bad; bad.local(0,0,copy,tiles,stock,local); });
      const std::vector<unsigned> unordered{29,28,30,31};
      rejects([&] { History bad; bad.local(0,0,list,unordered,stock,local); });
    }
    h.local(1,j,list,tiles,stock,local);
  }
  const auto& result=h.sparse();
  demand(result[0].empty() && result[1].size()==8);
  bool seen=false;
  for (const auto& s:result[1]) {
    for (unsigned j=0;j<8;++j) {
      const auto& r=s.steps[8+j];
      if (s.y>=4) {
        demand(s.x<128 && s.y<8 && r.type==Type::Zero && r.owner==99 &&
               r.raw[0]==0x3c00 && r.raw[3]==0x3c00 && r.edges.empty());
      } else if (j>=4) {
        demand(r.type==Type::Constant && !r.owner && r.raw==Record{}.raw && r.edges.empty());
      } else if (s.y==0) {
        demand(s.x==target && r.type==Type::Boundary && r.owner==37);
        demand(r.raw[4]==0x3800 && r.raw[5]==0 && r.raw[6]==0x3800 && r.raw[7]==0);
        double area=0;
        for (const auto& e:r.edges) area+=(e.a.x*e.b.y-e.a.y*e.b.x)*e.weight/2;
        demand(area==.75);
        seen=true;
      }
    }
  }
  demand(seen);
  rejects([&] { (void)h.complete(); });
  std::cout<<"historyControls sites=8 empty=1 stale=1 clear=1 points=4 radialMass=0.75\n";
}
} // namespace pqbeam
