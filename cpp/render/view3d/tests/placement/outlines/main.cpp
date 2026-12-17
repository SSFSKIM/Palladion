#include "cells.h"
#include "outline.h"
#include "pilot.h"
#include "quality.h"
#include "work.h"
void check() {
    // A vertical sliver and a diagonal crossing. A separate region at
    // x<=.08 is invisible to the four standard positions.
    vector<Line> cuts={{{.08,0},{.08,1}},{{0,0},{1,1}}};
    auto pieces=partitionPixel(0,0,cuts);
    double a=0,m=0,b=0,total=0;
    for(auto [p,w]:pieces) {
        if(p.x<.08) {a+=w;m+=p.x*w;if(p.y<p.x) b+=w;}
        total+=w;
    }
    cout<<"missed sliver mass="<<a<<" moment="<<m<<" overlap="<<b<<" total="<<total<<endl;
    if(abs(a-.08)>1e-12 || abs(m-.0032)>1e-12 || abs(b-.0032)>1e-12 || abs(total-1)>1e-12)
        throw runtime_error("missed boundary mass");
    I spills=0;
    cuts.resize(9,cuts.front());
    auto grid=partitionPixel(0,0,cuts,&spills);
    if(spills!=1 || grid.size()!=16 || grid.front().centre.x!=.125)
        throw runtime_error("partial fallback");
    // Two connected finite segments form a roof. Below it the area is
    // 1/2 and the y moment 1/6; supporting lines would split both sides.
    auto roof=ribbons(0,0,{{{0,0},{.5,1}},{{.5,1},{1,0}}},nullptr);
    a=m=0;
    for(auto [p,w]:roof) if(p.y<1-abs(2*p.x-1)) {a+=w;m+=w*p.y;}
    if(abs(a-.5)>1e-12 || abs(m-1./6)>1e-12) throw runtime_error("finite roof mass");
    if(contour(1,1,-1,false) || !contour(1,-1,-1,false) || contour(1,-1,1,false)
       || !contour(1,1,1,false) || !contour(-1,0,0,false) || contour(-1,0,0,true))
        throw runtime_error("projected incidence classification");
}
int main(int argc,char** argv) {
    if(argc!=2) return 2;
    cout<<setprecision(8);
    string job=argv[1];
    try {
        if(job=="check") check();
        else if(job=="work") {
            World world;
            Topology topo(world,true);
            Routes routes(topo);
            for(int f:{17,51,31,83}) measure(routes,f);
        }
        else if(job=="ribbons") {
            World world;
            Topology topo(world,true);
            pilot(topo,17,true,true);
            quality(topo,17,{{159,77},{160,75}},true,true);
            quality(topo,31,{{159,31},{188,121}},true,true);
            quality(topo,51,{{241,140},{116,63}},true,true);
            quality(topo,83,{{251,82},{265,88}},true,true);
        }
        else if(job=="depth") {
            World world;
            Topology topo(world,true);
            scan(world,159,77,17);
            pilot(topo,17,true);
            quality(topo,17,{{159,77}},true);
            quality(topo,31,{{159,31}},true);
        }
        else if(job=="quality" || job=="creases") {
            World world;
            Topology topo(world,job=="creases");
            if(job=="creases") pilot(topo,17);
            // Largest change in each pilot class. Not selected on reference error.
            quality(topo,17,{{160,75},{159,77}});
            quality(topo,51,{{241,140},{116,63}});
            quality(topo,31,{{188,121},{159,31}});
            quality(topo,83,{{251,82},{265,88}});
        }
        else if(job=="pilot") {
            World world;
            Topology topo(world);
            for(int f:{17,51,31,83}) pilot(topo,f);
        }
        else return 2;
    } catch(const exception& e) {cerr<<e.what()<<endl;return 1;}
}
