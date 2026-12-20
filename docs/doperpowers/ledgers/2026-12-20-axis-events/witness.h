#pragma once
// Private CPU falsifiers. Predicted on the world plane Y=3 independently
// of projected-edge events, signed flux and mesh quadrature.
namespace events {
using axis::Pixel;
using joint::Set;
using joint::Rows;
using barlight::check;
constexpr Pixel gap{649,1049},tail{642,1053},negative{641,1053};

void selectionChecks(const axis::Frame& g,const Set& halo,const Set& hits,
                     const Set& onlyTail,const Set& paid){
    for(auto p:{gap,tail,negative}){
        check(!g.cells.count(p)&&halo.count(p),"uncut f51 control not in sparse halo");
        check(bool(hits.count(p))==(p!=negative),"wrong f51 event decision");
        check(bool(onlyTail.count(p))==(p==tail),"wrong f51 event interval");
        check(bool(paid.count(p))==(p!=negative),"wrong f51 gated support");
    }
}
void witnessChecks(const Rows& rows){
    for(auto p:{gap,tail,negative}){
        const auto& r=rows.at(p);
        check(!r.legacy&&!r.bad&&r.goal.top<1e-9,"unexpected top or invalid witness");
        if(p==gap){
            check(r.active&&abs(r.base.ground-.2)<1e-9&&abs(r.goal.ground-.192793426)<1e-8
                  &&abs(r.refined.tail.ground)<1e-9&&abs(r.raw.ground-r.goal.ground)<.0007,
                  "lost j1 to j2 floor crossing");
            check(abs((r.rgb[joint::Fixed]-r.truth).x-1.037000261)<1e-6,"fixed f51 changed");
        }else if(p==tail){
            double end=1-r.goal.ground;
            check(r.active&&abs(r.base.ground-1)<1e-9&&abs(r.refined.gaps.ground)<1e-9
                  &&r.refined.tail.ground<-.015&&end>.01562&&end<.01569
                  &&abs(r.raw.ground-r.goal.ground)<.0007,"lost unsampled tail");
        }else{
            check(!r.active&&abs(r.goal.ground-1)<1e-9
                  &&peak(r.rgb[joint::Fixed]-r.rgb[joint::Lit])==0,"changed all-floor negative");
        }
        cout<<"f51Control x="<<p.first<<" y="<<p.second<<" active="<<r.active
            <<" floor8="<<(r.active?r.base.ground:1.)<<" gaps="<<r.refined.gaps.ground
            <<" tail="<<r.refined.tail.ground<<" floor192="<<r.goal.ground
            <<" fixedPeak="<<peak(r.rgb[joint::Fixed]-r.truth)
            <<" eventPeak="<<peak(r.rgb[joint::Lit]-r.truth)<<'\n';
    }
}
} // namespace events
