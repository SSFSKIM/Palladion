#pragma once
// Private post-render diagnostic, after parallax-soft.h. Nothing here
// selects a bandwidth or supplies a sample to either measured picture.
#include <bit>

namespace room::refine {
namespace island_detail {

inline void controls(){
    soft::States s{};
    nearby::Lights l{};
    // Same paint+area, only taps change; then a simultaneous paint,
    // alpha and tap change, then two more small area steps. Hard cut
    // to a hidden run. An opaque run may not supply light.
    for(int j=0;j<nearby::steps;++j){
        const double a=j<8?0.:j<12?1./256:j<16?3./256:j<20?5./256:1.;
        s[j]=ink::state({1,.25,.5},1,a,j<4?0:j<8?1:2);
        if(a!=1&&j!=13){
            l[j].alpha=1;
            l[j].base=j<4?V{24,1,4}:V{.125,.25,.375};
        }
    }
    Exposure e(s,l);
    check(e.n==6&&e.active==all&&e.kind[1]==point&&e.kind[2]==clear&&
          e.kind[3]==faint&&e.kind[4]==other&&!e.kind[5],"island classification");
    ink::TimeRuns stock(nearby::steps);
    ink::TimeBill cost;
    for(int j=0;j<nearby::steps;++j)stock.add(s[j],l[j],cost);
    soft::Bill b;
    check(same(e.fold(0),stock.finish(cost).base)&&same(e.fold(all),soft::scan(s,l,64,b)),
          "island endpoint drift");
    check(same(e.fold(all,1),e.fold(all^point))&&peak(e.fold(point)-e.fold(0))>1,
          "point-only cut did not isolate changing light");

    // Independent chronological pair products for every intervention,
    // without run grouping or either directional recurrence.
    for(unsigned mask=0;mask<=all;++mask){
        V sum{};
        for(int i=0;i<nearby::steps;++i){
            soft::Sum mix;
            for(int j=0;j<nearby::steps;++j){
                double w=1-s[j].a;
                for(int h=min(i,j);h<max(i,j);++h){
                    const int to=h+1;
                    if(to%4==0 && !(mask&(1u<<(to/4-1))))w=0;
                    w*=soft::link(s[h],s[h+1],64);
                }
                mix.add({l[j].base,soft::t::weight(l[j].alpha),1},w);
            }
            sum+=soft::shade(s[i].o,s[i].a,mix)/nearby::steps;
        }
        check(peak(soft::t::codes(sum)-e.fold(mask))<1e-8,"island masked pair sum");
    }
    check(changed({2.49,0,0},{2.51,0,0}),"island byte rounding");
    cout<<"islandControls masks=16 endpoints=2 point=1 simultaneous=1 sky=1 opaque=1 rounding=1\n";
}

} // namespace island_detail
} // namespace room::refine
