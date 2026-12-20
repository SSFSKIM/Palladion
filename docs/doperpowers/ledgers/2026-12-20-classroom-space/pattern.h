#pragma once
#include "controls.h"

namespace room::space {
using Pattern=std::array<std::array<motion_detail::P,4>,8>;
inline constexpr Pattern fixed=[]{
    Pattern out{};
    for(auto& pose:out)for(int s=0;s<4;++s)pose[s]=motion_detail::lanes[s];
    return out;
}();

// Time digits p,q,r are pose index bits, NOT tick fractions. The
// spatial bit streams (a,h,q^r,q,r^p) and (u,v,r,q,r^p^q)
// get nested flips: the mask uses only earlier bits of its stream.
inline constexpr Pattern ranks=[]{
    Pattern out{};
    constexpr int order[]={1,3,0,2};
    for(int j=0;j<8;++j)for(int s=0;s<4;++s){
        const int p=j>>2,q=(j>>1)&1,r=j&1;
        const int a=order[s]>>1,h=order[s]&1;
        const int u=1^h^r^p,v=a^r^p^q;
        const int x=a^h,y=u^v;
        const int i=16*a+8*h+4*(x^q^r)+2*(1^x^q^((q^r)&a))+(1^x^r^p^(q&h));
        const int k=16*u+8*v+4*(y^r)+2*(1^y^q^(r&v))+(1^y^r^p^q^(q&u));
        out[j][s]={(i+.5)/32,(k+.5)/32};
    }
    return out;
}();
inline constexpr Pattern pattern=[]{
    Pattern out=ranks;
    out[0]=fixed[0];
    return out;
}();

static_assert(net(ranks)&&!net(fixed));
static_assert(legal(pattern)&&legal(fixed));
static_assert([]{
    auto adjacent=[](double a,double b){return a-b==1./64||b-a==1./64;};
    for(int s=0;s<4;++s){
        auto p=pattern[0][s],r=ranks[0][s];
        if(!adjacent(p.x,r.x)||!adjacent(p.y,r.y))return false;
    }
    return true;
}());
} // namespace room::space
