#pragma once
#include "sample.h"
#include "crossing.h"
#include "../cones/confirm.h"
struct Sequence {
    int x,y;
    array<Error,12> error{};
    Film corrected{},reused{},jitter{},mid{},jitterMid{};
    void step(const Camera& cam,const Camera& middle,const Bins& bins,int j,Crossings* depth) {
        Pixel p;
        cam.collect(x,y,p.faces);
        Counter work;
        auto lines=bins[y*320+x];
        auto pieces=lines.empty()?lanes:depth?depth->solve(cam,x,y,p.faces,lines):partitionPixel(x,y,lines);
        auto beauty=p.sample(cam,x,y,pieces,work).beauty;
        corrected.add(beauty,1./8);
        if(j%2) reused.add(beauty,1./4);
        // One common projection offset per pose. Thirty-two different
        // projected x positions and y positions across the shutter.
        constexpr int u[]={1,6,3,4,7,0,5,2},v[]={4,1,7,2,0,5,3,6};
        auto shifted=lanes;
        for(auto& a:shifted) a.centre=a.centre+Point{(u[j]-3.5)/32,(v[j]-3.5)/32};
        jitter.add(p.sample(cam,x,y,shifted,work).beauty,1./8);
        middle.collect(x,y,p.faces);
        mid.add(p.sample(middle,x,y,lanes,work).beauty,1./8);
        jitterMid.add(p.sample(middle,x,y,shifted,work).beauty,1./8);
    }
    void finish(const World& world,int f,bool start) {
        Trace tr;
        auto integrate=[&](int n,int steps,bool direct=true) {
            return tr.expose(world,x,y,f,0,n,steps,direct,~0u).beauty;
        };
        auto base=integrate(4,8,false);
        Film left;
        for(int j=0;j<8;++j)
            left.add(tr.at(world,x,y,f+.5*j/8,0,4181,2*j+1,true,~0u).beauty,1./8);
        auto ref=integrate(4181,96);
        Film modes[]={base,corrected,reused,integrate(16,8),integrate(1,128),
                      integrate(1597,96),integrate(4181,48),left,corrected,jitter,mid,jitterMid};
        static_assert(size(modes)==tuple_size_v<decltype(error)>);
        cout<<"site="<<x<<","<<y<<" f="<<f<<" W="<<base.w<<","<<corrected.w<<","<<ref.w<<" peak";
        for(size_t i=0;i<error.size();++i) {
            auto target=i==8?left:ref;
            error[i].add(modes[i],target,start);
            cout<<" "<<peak(modes[i].code()-target.code());
        }
        cout<<endl;
        corrected=reused=jitter=mid=jitterMid={};
    }
};
void quality(const Topology& topo,int frame,vector<Sequence> sites,bool depth=false,bool finite=false) {
    Crossings crossing;
    crossing.finite=finite;
    for(int f=frame-2;f<=frame+2;f++) {
        for(int j=0;j<8;++j) {
            Camera cam(topo.world,320,f+.5*j/8);
            Camera middle(topo.world,320,f+.5*(j+.5)/8);
            Stats stats;
            auto bins=topo.collect(cam,stats);
            for(auto& site:sites) site.step(cam,middle,bins,j,depth?&crossing:nullptr);
        }
        for(auto& site:sites) site.finish(topo.world,f,f==frame-2);
    }
    if(depth) crossing.report();
    const char* names[]={"U8","cells8","reuse4","S16","T128","space","time","denseLeft","cellsVsLeft",
                         "jitter","mid","jitterMid"};
    for(auto& s:sites) {
        cout<<"trace "<<s.x<<","<<s.y<<" f="<<frame<<endl;
        for(size_t i=0;i<size(names);++i) s.error[i].print(names[i]);
    }
}
