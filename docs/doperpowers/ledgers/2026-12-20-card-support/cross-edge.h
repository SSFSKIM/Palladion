#pragma once
namespace stack::trial {
// A one-wall cut through the unit square. Compare the analytic
// projection against the actual stored alpha, including the snap.
struct EdgeStudy {
    static double ramp(P n,double distance){
        auto a=abs(n.x),b=abs(n.y);
        if(a<b)std::swap(a,b);
        const double d=abs(distance),w=.5*(a+b)-d;
        if(w<=0)return distance>0?1.:0.;
        const double tail=w>=b?(.5*a-d)/a:.5*(w/a)*(w/b);
        return distance<0?tail:1-tail;
    }
    static void controls(){
        long cases=0,changed=0;
        for(int i=0;i<257;++i){
            const double t=.01+i*.006;
            const P n={cos(t),sin(t)};
            for(double target:{slab::threshold,1-slab::threshold,.5+0x1p-12,.25+0x1p-13}){
                const auto a=max(n.x,n.y),b=min(n.x,n.y);
                const double tail=min(target,1-target);
                const double d=tail>=.5*b/a?a*(.5-tail):.5*(a+b)-std::sqrt(2*a*b*tail);
                const Pose h{{n,{-n.y,n.x}},n*(-2.),{}};
                const auto centre=h.at({});
                const double r=centre.x+(target>.5?d:-d);
                for(double x:{std::nextafter(r,0.),r,std::nextafter(r,4.)}){
                    const auto reference=fraction(h,{},{x,4});
                    const auto value=ramp(n,x-centre.x);
                    ++cases;
                    changed+=slab::stored(reference)!=slab::stored(value);
                }
            }
        }
        std::cout<<"crossEdgeControls probes="<<cases<<" unguardedDiff="<<changed<<'\n';
        slab::require(!changed,"single-wall formula changed stored coverage");
    }
};
} // namespace stack::trial
