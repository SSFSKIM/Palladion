#pragma once
#include "directed.h"
#include <tuple>

// Whole-frame admission and work. The visibility queries include every
// draw, not just the candidates in the swept angular map.
void incidence(const Index& idx,int frame,double rough) {
    auto plan=idx.collect(320,frame,rough);
    cout<<"frame="<<frame<<" r="<<rough<<" ";plan.report("incidence");
    Budget full,anchor;
    Trace base;
    using Change=tuple<double,int,int>;
    Change highlight{},loser{};
    I changed=0,missed=0,absent=0,above=0,clipMax=0;
    double loss=0;
    for(int y=0;y<180;++y) for(int x=0;x<320;++x) {
        auto bits=plan.map[y*320+x];
        auto a=base.expose(idx.world,x,y,frame,rough,4,8,false,bits);
        if (!bits) continue;
        I prev=full.samples;
        auto b=directed(idx.world,x,y,frame,rough,bits,8,.5,false,full);
        auto c=directed(idx.world,x,y,frame,rough,bits,8,.5,true,anchor);
        clipMax=max(clipMax,full.samples-prev);
        if(!a.beauty.w && peak(b.shine)>0) ++absent;
        auto change=peak(a.beauty.code()-correct(a,b).code());
        auto err=peak(correct(a,b).code()-correct(a,c).code());
        highlight=max(highlight,Change{change,x,y});
        loser=max(loser,Change{err,x,y});
        changed+=change>1;
        missed+=!a.mass && change>1;
        above+=err>1;
        loss+=err*err;
    }
    cout<<"base";base.work.log();cout<<"\nfull ";full.log();
    cout<<"anchor ";anchor.log();
    cout<<"changed="<<changed<<" noMass="<<missed<<" emptyW="<<absent<<" maxSamples="<<clipMax
        <<" anchorOver1="<<above<<" anchorRMS="<<sqrt(loss/(320*180))<<endl;
    auto show=[&](const char* title,Change sample) {
        auto [change,x,y]=sample;
        cout<<title<<" delta="<<change<<" at="<<x<<","<<y<<endl;
    };
    show("highlight",highlight);
    show("anchor",loser);
}