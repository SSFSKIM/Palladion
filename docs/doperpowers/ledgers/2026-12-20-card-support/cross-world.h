#pragma once
#include "cross-cuts.h"

namespace stack::trial {
// Screen-space depth planes, NOT centres in the coordinates of a mark.
// Dyadic coefficients keep the translations and lane depths exact on
// the sampled grid. Geometry is still a double-precision CPU model.
struct Crossing {
    static Scene pose(int variant,double t){
        const bool glass=variant!=0;
        auto basis=[](double a,bool mirror){
            const P x{cos(a),sin(a)};
            return Matrix{mirror?x*(-1):x,{-x.y,x.x}};
        };
        auto plane=[](P slope,double z){
            return Plane{slope,z-dot(slope,{24,16})};
        };
        const auto red=plane({glass?1./16:1./64,1./128},.375+.25*t);
        const auto green=plane({glass?-1./16:-1./64,1./64},.625-.25*t);
        Scene s{};
        s.ink[0]={basis(.25-.65*t,false),{17+13*t,14+4*t},{11,8},red,glass?.75:1.};
        s.ink[1]={basis(-.55+.81*t,glass),{31-13*t,17-3*t},{10,9},green,glass?.375:1.};
        // A local change plus a start-only event: the latter must
        // affect picking without entering any of the eight exposures.
        if(variant==2){
            if(t>=.25&&t<.75)s.ink[1].centre.x+=.375;
            if(t==.75)s.ink[1].centre.x+=.5;
        }
        // Relative to variant 2: retain the early edit, move a
        // shorter section differently and change one frame's paint.
        if(variant==3){
            if(t>=.25&&t<.5)s.ink[1].centre.x+=.375;
            if(t>=.5&&t<.625)s.ink[1].centre.x-=.25;
            if(t>=.625&&t<.6875)s.ink[0].opacity=.5;
        }
        s.normal={.25,-1};
        s.limit=-14+9*t;
        s.block=plane({-1./128,1./64},.625);
        return s;
    }
    static Scene local(Scene s,P p){
        for(auto& ink:s.ink)ink.depth.z=ink.depth.at(p);
        s.block.z=s.block.at(p);
        return Cards::local(s,p);
    }
};

inline void checkWorld(){
    for(int variant:{0,1,2,3})for(int i=0;i<=256;++i){
        const auto world=Crossing::pose(variant,i/256.);
        for(P centre:{P{.5,.5},P{24.5,16.5},P{47.5,31.5}}){
            const auto local=Crossing::local(world,centre);
            auto check=[&](Plane a,Plane b){
                for(auto q:offsets)
                    slab::require(a.at(centre+q)==b.at(q),"screen depth changed at pixel rebase");
            };
            for(int j=0;j<2;++j)check(world.ink[j].depth,local.ink[j].depth);
            check(world.block,local.block);
        }
    }
    // A negative outside the dyadic budget. The global red plane
    // leads by one ULP at its intercept. At x=16.5 both round to
    // the same local z. Even independent local oracles lose the lead.
    Scene s=halves(true);
    s.limit=-100;
    for(auto& a:s.ink){
        a.centre={16.5,.5};a.radius={2,2};a.depth={{1./64,0},.25};
    }
    s.ink[0].opacity=.5;s.ink[1].opacity=.25;
    s.ink[0].depth.z+=0x1p-54;
    slab::require(s.ink[0].depth.z>s.ink[1].depth.z,"missing global order");
    auto v=Crossing::local(s,{16.5,.5});
    slab::require(v.ink[0].depth.z==v.ink[1].depth.z,"missing rounding control");
    Samples sample;
    Reference ref;
    close(sample.solve(v),{.375,.25});
    close(ref.solve(v),{.375,.25});
    slab::require(sample.pick()==2,"wrong local tie");
    // Translate the depth origin as well (no slab intersection here)
    // to preserve the actual separation when evaluating the reference.
    for(int j=0;j<2;++j)v.ink[j].depth.z=s.ink[j].depth.z;
    close(ref.solve(v),{.5,.125});
    std::cout<<"crossRebase globalFront=1 roundedLocalFront=2\n";
}
} // namespace stack::trial
