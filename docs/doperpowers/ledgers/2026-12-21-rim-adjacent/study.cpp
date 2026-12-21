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
#include "local.h"
#include "mates.h"
#include "tile.h"
#include "list.inc"

namespace residual {
// Standalone active-pose path. No fixed lanes or old centroid
// result as input. Refuse any unexpected prefix on this frozen set.
Result shade(const Camera& c,Pixel p,const FaceList& faces,const Mask& m,
             const array<double,4>* weights,transfer::lighting::Work& paid){
    namespace l=transfer::lighting;
    using l::Use;
    using l::Cover;
    const Cover phase=m.partial()?Cover::Split:m.phase()==2?Cover::Wet:Cover::Dry;
    Sample scratch;
    Result out;
    l::Energy e;
    l::TileRays ray{c,p,faces,phase,scratch};
    if(!weights){
        curved::insist(ray.estimate(m.sphere,m.wet,m.joint,e,paid)==l::Ok,"centroid failed");
        out.suffix[0]=std::move(scratch.suffix);
    }else{
        auto term=[&](Use use,transfer::Moment v){
            if(v.a>1e-12)
                curved::insist(ray.trace(use,{v.x/v.a,v.y/v.a},v.a,e,paid)==l::Ok,"foreground failed");
        };
        auto ball=m.sphere;
        if(phase==Cover::Split){
            term(Use::Wave,m.wet);
            const auto alpha=quadrants::alpha;
            ball={ball.a-alpha*m.joint.a,ball.x-alpha*m.joint.x,ball.y-alpha*m.joint.y};
        }
        term(Use::Sphere,ball);
        if(phase==Cover::Wet)term(Use::Wave,{1-ball.a,.5-ball.x,.5-ball.y});
        l::TileRays background{c,p,faces,Cover::Split,scratch};
        for(int k=0;k<4;++k)if((*weights)[k]>0){
            scratch.suffix.clear();
            curved::insist(background.trace(Use::Background,ballLight::lanes[k],(*weights)[k],
                                             e,paid)==l::Ok,"background failed");
            out.suffix[k]=std::move(scratch.suffix);
        }
    }
    out.value={e.wave,e.ball,e.back};
    return out;
}

void compare(const World& world){
    Mates mates(world);
    mates.controls();
    Local local;
    local.controls();
    FlagBill old;
    transfer::GateBill gate;
    transfer::ClipBill clip;
    transfer::LightBill prior;
    transfer::lighting::Work paid;
    Bill mass,before;
    long active=0,queried=0,sharedFaces=0,quad=0;
    Tile tile;
    long groupReads=0,mateReads=0,rayReads=0;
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
            tile.each(c,base.sampled,[&](Pixel p,const FaceList& faces){
                ++active;
                auto strips=transfer::wet(c,p,gate);
                const auto mask=transfer::makeMask(base.tracks.at(p),j,p,center,poses[j],strips,clip);
                sharedFaces+=long(faces.size());
                bool route=false;
                if(mask.sphere.a<1){
                    ++queried;
                    route=local.classify(c,p,faces);
                    groupReads+=faces.loads;
                    faces.loads=0;
                    curved::insist(route==mates.classify(c,p,faces),"topology route mismatch");
                    mateReads+=faces.loads;
                    faces.loads=0;
                }
                array<double,4> wt{};
                if(route){
                    ++quad;
                    wt=weights(p,mask,center,poses[j],strips,mass);
                }
                const auto y=shade(c,p,faces,mask,route?&wt:nullptr,paid);
                rayReads+=faces.loads;
                // Controls only after the candidate has committed its result.
                const bool expected=flag(c,p,mask,{},{},old);
                curved::insist(route==expected,"route mismatch");
                const auto a=transfer::shadePose(c,p,mask.sphere,mask.wet,mask.joint,true,prior);
                Result x;
                if(expected)x=correct(c,p,mask,wt,a,before);
                else{
                    x.fallback=a.fallback;x.suffix[0]=a.suffix;
                    x.value={a.wave,a.ball,a.background};
                }
                auto same=[](V x,V y){return x.x==y.x&&x.y==y.y&&x.z==y.z;};
                curved::insist(x.fallback==y.fallback&&x.suffix==y.suffix&&
                               same(x.value.wave,y.value.wave)&&same(x.value.ball,y.value.ball)&&
                               same(x.value.suffix,y.value.suffix),"changed active lighting");
            });
        }
    }
    tile.print();
    cout<<"borrow localLookups="<<groupReads<<" matesLookups="<<mateReads
        <<" rayLookups="<<rayReads<<'\n';
    paid.print("standalone");
    old.print();
    local.print();
    mates.print();
    cout<<"adjacent active="<<active<<" flagged="<<quad<<" classify="<<queried
        <<" sharedFaces="<<sharedFaces<<" selectorFaces="<<old.faces
        <<" selectedFaces="<<before.faces
        <<" quadrantTests="<<mass.fanTests<<" fallback="<<before.fallbacks<<'\n';
    curved::insist(active==3016&&queried==old.collections&&quad==498&&quad==old.edge+old.order&&
                   before.poses==quad&&mass.fanTests==54120&&paid.rays==6348&&
                   paid.waves+paid.balls+paid.backs==11553,
                   "changed comparison population");
}
} // namespace residual
#include "frame.h"
#include "revise.h"
#include "move.h"
int main(int argc,char** argv)try{
    World world;
    if(argc==2||argc==3){
        const bool revise=argc==3&&string(argv[2])=="revise";
        const bool move=argc==3&&string(argv[2])=="move";
        curved::insist(argc==2||revise||move||string(argv[2])=="stream","expected stream, revise or move");
        const string f=argv[1];
        curved::insist(f=="31"||f=="32","expected mesh frame 31 or 32");
        if(move)residual::moveStudy(world,stoi(f));
        else if(revise)residual::revise(world,stoi(f));
        else residual::fullFrame(world,stoi(f),argc==3);
        return 0;
    }
    curved::insist(argc==1,"unexpected arguments");
    residual::compare(world);
    cout<<"adjacentPASS\n";
}catch(const std::exception& e){
    std::cerr<<"adjacentFAIL "<<e.what()<<'\n';
    return 1;
}
