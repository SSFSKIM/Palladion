#pragma once
#include "sample.h"
#include "crossing.h"
struct Change {
    Film update;
    bool marked=false,mixed=false;
    I jobs=0;
};

void pilot(const Topology& topo,int frame,bool depth=false,bool finite=false) {
    Stats stats;
    Crossings cross;
    cross.finite=finite;
    Counter base,extra;
    Pixel pixel;
    I groups=0,hidden=0,maxCuts=0,maxCells=0,spills=0;
    vector<Change> changes(320*180);
    for(int i=0;i<8;++i) {
        Camera cam(topo.world,320,frame+.5*i/8);
        auto bins=topo.collect(cam,stats);
        for(int p=0;p<320*180;++p) {
            auto& lines=bins[p];
            if(lines.empty()) continue;
            ++groups;
            int x=p%320,y=p/320;
            cam.collect(x,y,pixel.faces);
            auto pieces=depth?cross.solve(cam,x,y,pixel.faces,lines,&spills):partitionPixel(x,y,lines,&spills);
            auto a=pixel.sample(cam,x,y,lanes,base);
            auto b=pixel.sample(cam,x,y,pieces,extra);
            maxCuts=max(maxCuts,I(lines.size()));
            maxCells=max(maxCells,I(pieces.size()));
            auto& c=changes[p];
            c.marked=true;
            c.mixed|=a.mixed();
            hidden+=!a.mixed() && b.mixed();
            c.jobs+=pieces.size();
            c.update.add(a.beauty,-1./8);
            c.update.add(b.beauty,1./8);
        }
    }
    cout<<"frame="<<frame<<" ";stats.log();
    if(depth) cross.report();
    cout<<"groups="<<groups<<" missedGroups="<<hidden<<" maxCuts="<<maxCuts<<" maxCells="<<maxCells<<" spills="<<spills
        <<" base="<<base.rays<<","<<base.tests<<","<<base.lights
        <<" extra="<<extra.rays<<","<<extra.tests<<","<<extra.lights<<endl;
    Trace trace;
    I changed=0,silent=0;
    vector<pair<double,int>> entries;
    for(int p=0;p<320*180;++p) {
        auto& c=changes[p];
        if(!c.marked) continue;
        auto a=trace.expose(topo.world,p%320,p/320,frame,0,4,8,false,~0u).beauty;
        auto b=a;
        b.add(c.update,1);
        double delta=peak(a.code()-b.code());
        if(delta>1) {++changed;silent+=!c.mixed;}
        entries.emplace_back(delta,p);
    }
    sort(entries.rbegin(),entries.rend());
    cout<<"selected="<<entries.size()<<" over1="<<changed<<" uniformOver1="<<silent<<endl;
    for(bool mixed:{false,true}) {
        int k=0;
        for(auto [delta,p]:entries) if(changes[p].mixed==mixed) {
            cout<<"mixed="<<mixed<<" xy="<<p%320<<","<<p/320<<" delta="<<delta
                <<" jobs="<<changes[p].jobs<<endl;
            if(++k>=4) break;
        }
    }
}
