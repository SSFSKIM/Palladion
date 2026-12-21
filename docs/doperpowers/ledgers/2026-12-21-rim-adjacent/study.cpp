// Same 377 active rim sites as c63568470. Compare each pose, not
// just the total number of requests for extra background samples.
#include "transfer_base.inc"
namespace residual {
using transfer::Pixel;
using transfer::Mask;
using transfer::Sample;
using transfer::Energy;
using transfer::Order;
}
#include "residual.h"
#include "../2026-12-20-rim-residual/flag.h"
#include "shared.inc"
#include "local.h"

namespace residual {
void compare(const World& world){
    Local local;
    local.controls();
    FlagBill old;
    transfer::GateBill gate;
    transfer::ClipBill clip;
    transfer::LightBill prior,shared;
    Bill mass,before,after;
    long active=0,queried=0,sharedFaces=0,quad=0;
    vector<Face> faces;
    curved::Shape mesh;
    for(int i:{0,1}){
        const int frame=31+i;
        array<rim::PoseCuts,8> poses;
        rim::Frame base;
        rim::build(mesh,frame,poses,base);
        curved::insist(base.sampled.size()==(i?183:194),"changed active rim");
        for(int j=0;j<8;++j){
            Camera c(world,320,frame+j/15.);
            curved::Eye eye(frame,2.*j/15,1);
            auto center=eye.project(eye.centre);
            for(auto p:base.sampled){
                ++active;
                auto strips=transfer::wet(c,p,gate);
                const auto mask=transfer::makeMask(base.tracks.at(p),j,p,center,poses[j],strips,clip);
                c.collect(p.first,p.second,faces);
                sharedFaces+=long(faces.size());
                bool route=false;
                if(mask.sphere.a<1){
                    ++queried;
                    route=local.classify(c,p,faces);
                }
                const bool expected=flag(c,p,mask,{},{},old);
                curved::insist(route==expected,"route mismatch");
                const auto a=transfer::shadePose(c,p,mask.sphere,mask.wet,mask.joint,true,prior);
                const auto b=transfer::shadePose(c,p,mask.sphere,mask.wet,mask.joint,true,shared,faces);
                auto same=[](V x,V y){return x.x==y.x&&x.y==y.y&&x.z==y.z;};
                curved::insist(same(a.fixed,b.fixed)&&same(a.candidate,b.candidate)&&
                               same(a.background,b.background)&&same(a.wave,b.wave)&&same(a.ball,b.ball)&&
                               a.fallback==b.fallback&&a.suffix==b.suffix,"changed base lighting");
                if(!route)continue;
                ++quad;
                const auto wt=weights(p,mask,center,poses[j],strips,mass);
                const auto x=correct(c,p,mask,wt,a,before);
                const auto y=correct(c,p,mask,wt,b,after,faces);
                curved::insist(x.fallback==y.fallback&&x.suffix==y.suffix&&
                               same(x.value.wave,y.value.wave)&&same(x.value.ball,y.value.ball)&&
                               same(x.value.suffix,y.value.suffix),"changed quadrant lighting");
            }
        }
    }
    old.print();
    local.print();
    cout<<"adjacent active="<<active<<" flagged="<<quad<<" classify="<<queried
        <<" sharedFaces="<<sharedFaces<<" selectorFaces="<<old.faces
        <<" selectedFaces="<<before.faces<<" maxFaceCapacity_B="<<faces.capacity()*sizeof(Face)
        <<" quadrantTests="<<mass.fanTests<<" fallback="<<after.fallbacks<<'\n';
    curved::insist(active==3016&&queried==old.collections&&quad==498&&quad==old.edge+old.order&&
                   after.poses==quad&&after.faces==before.faces&&mass.fanTests==54120,
                   "changed comparison population");
}
} // namespace residual
int main()try{
    const World world;
    residual::compare(world);
    cout<<"adjacentPASS\n";
}catch(const std::exception& e){
    std::cerr<<"adjacentFAIL "<<e.what()<<'\n';
    return 1;
}
