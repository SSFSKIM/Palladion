#pragma once
#include "colour.h"
struct Limit {
    double target,lo,hi,black,white,correction,bound;
    double output(const Stream& s) const {return raw(s)+correction;}
    explicit Limit(const Stream& s) {
        I dummy=0;
        target=spanView(s,0,8,dummy);
        array<double,8> bg{},ink{};
        black=white=0;
        for(int i=0;i<8;i++) {
            if(s[i].a!=s.front().a || s[i].field!=s.front().field) throw runtime_error("nonconstant support");
            black+=::apply(s[i],0)/8;
            white+=::apply(s[i],1)/8;
            bg[i]=(1-s[i].a)*enc(closeRun(s[i].radiance,0));
            ink[i]=s[i].pm;
        }
        sort(bg.begin(),bg.end());
        sort(ink.begin(),ink.end());
        lo=hi=0;
        for(int i=0;i<8;i++) {
            lo+=dec(bg[7-i]+ink[i])/8;
            hi+=dec(bg[i]+ink[i])/8;
        }
        // With all phase differences fixed the only free parameter is
        // one additive shift, common to every permutation. Project the
        // unconstrained minimax shift onto the allowed interval.
        correction=max(black-lo,min(white-hi,target-.5*(lo+hi)));
        bound=max(abs(hi+correction-target),abs(lo+correction-target));
    }
};
void limits() {
    mt19937 rnd(317);
    double hiGap=0,anchorGap=0,minScene=0,minInk=0,contrast=0,maxInk=0;
    I constrained=0;
    for(int n=0;n<16384;++n) {
        Stream s;
        double a=(16+rnd()%33)/64.;
        for(auto& slot:s) {
            double p=a*(rnd()%33)/32.;
            double l=ldexp(1.+(rnd()%256)/256.,int(rnd()%17)-12);
            slot={p,a,0x55555555,5,l};
        }
        Limit h(s);
        double v=h.output(s);
        if(v<h.black-1e-10 || v>h.white+1e-10) throw runtime_error("outside bounds");
        if(h.bound>(h.hi-h.lo)*.5+1e-10) ++constrained;
        hiGap=max(hiGap,h.bound);
        double shift=alternative(s)-raw(s);
        double loss=max(abs(h.hi+shift-h.target),abs(h.lo+shift-h.target));
        if(loss+1e-10<h.bound) throw runtime_error("minimum anchor beat lower bound");
        anchorGap=max(anchorGap,loss-h.bound);
        auto t=s;
        for(int i=0;i<8;i++) t[i].pm=s[7-i].pm;
        auto delta=Limit(t).output(t)-v;
        contrast=max(contrast,abs(delta-(raw(t)-raw(s))));
        int k=rnd()%8;
        auto u=s;
        u[k].pm=min(a,u[k].pm+1./4096);
        double ink=code(Limit(u).output(u))-code(v);
        maxInk=max(maxInk,ink);minInk=min(minInk,ink);
        auto r=s;
        r[k].radiance*=2;
        minScene=min(minScene,code(Limit(r).output(r))-code(v));
        if(n<3) {
            // Independent complete permutation checks of the extremal
            // argument, not a search over just a few orderings.
            auto less=[](State x,State y){return x.pm<y.pm;};
            auto sorted=s;
            sort(sorted.begin(),sorted.end(),less);
            double lo=1,hi=0;
            do {
                for(int i=0;i<8;i++) t[i].pm=sorted[i].pm;
                double m=raw(t);
                lo=min(lo,m);hi=max(hi,m);
            } while(next_permutation(sorted.begin(),sorted.end(),less));
            if(abs(lo-h.lo)+abs(hi-h.hi)>1e-10) throw runtime_error("phase extrema");
        }
    }
    cout<<"streams=16384 constrained="<<constrained<<" maxLowerBound="<<hiGap
        <<" maxAnchorExcess="<<anchorGap<<" phaseDelta="<<contrast
        <<" inkStep="<<minInk<<","<<maxInk<<" worstDoubling="<<minScene<<endl;
    Stream s;
    for(int i=0;i<8;i++) s[i]={i<4?0.:.5,.5,0x55555555,5,i<4?.015625:12.};
    for(int n=0;n<3;++n) {
        if(n==1) for(int i=1;i<8;++i) s[i].pm=.5;
        if(n==2) for(int i=0;i<8;++i) s[i].pm=i<4?.25:.25+1./4096;
        Limit h(s);
        cout<<"case="<<n<<" one="<<code(h.target)<<" minimum="<<code(alternative(s))
            <<" minimax="<<code(h.output(s))<<" low="<<code(h.lo+h.correction)<<" high="<<code(h.hi+h.correction)
            <<" linearBound="<<h.bound<<endl;
    }
}