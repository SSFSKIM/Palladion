#pragma once
#include "search.h"
#include "../cones/confirm.h"
#include "../outlines/outline.h"

struct Probe {int x,y,f;};
// Independent of the fitted clouds. Among the edges of an unseen frame
// choose the highest corner contrast in each quadrant, using neither
// candidate errors nor the integrated reference.
vector<Probe> held(const World& w) {
    Topology topo(w,true);
    vector<Probe> out;
    Pixel pixel;
    Counter work;
    for(int f:{37,71}) {
        Camera cam(w,320,f+.193);
        Stats stats;
        auto bins=topo.collect(cam,stats);
        array<pair<double,int>,4> best{};
        for(int p=0;p<320*180;p++) {
            if(bins[p].empty()) continue;
            int x=p%320,y=p/320;
            cam.collect(x,y,pixel.faces);
            V lo{300,300,300},hi{};
            for(double u:{.03,.97}) for(double v:{.03,.97}) {
                auto c=pixel.sample(cam,x,y,{{{u,v},1}},work).beauty.code();
                lo={min(lo.x,c.x),min(lo.y,c.y),min(lo.z,c.z)};
                hi={max(hi.x,c.x),max(hi.y,c.y),max(hi.z,c.z)};
            }
            int i=(x>=160)+2*(y>=90);
            best[i]=max(best[i],pair{peak(hi-lo),p});
        }
        for(auto [delta,p]:best) {
            if(!delta) throw runtime_error("empty quadrant");
            out.push_back({p%320,p/320,f});
            cout<<"contrast "<<f<<" xy="<<p%320<<","<<p/320<<" range="<<delta<<endl;
        }
    }
    return out;
}

using Patterns=array<Pattern,5>;
void compare(const World& w,const Patterns& schemes,const vector<Probe>& sites) {
    Pixel pixel;
    Trace tr;
    array<Error,12> error{};
    array<Counter,10> work{};
    for(auto s:sites) for(int f=s.f-2;f<=s.f+2;++f) {
        auto ref=[&](int n,int t){
            return tr.expose(w,s.x,s.y,f,0,n,t,true,~0u).beauty;
        };
        auto truth=ref(4181,96);
        array<Film,12> film{};
        for(int phase=0;phase<2;++phase) for(int j=0;j<8;j++) {
            Camera cam(w,320,f+.5*(j+.5*phase)/8);
            cam.collect(s.x,s.y,pixel.faces);
            for(int k=0;k<5;++k) {
                int key=phase*5+k;
                auto a=pixel.sample(cam,s.x,s.y,schemes[k].positions(j),work[key]);
                film[key].add(a.beauty,1./8);
            }
        }
        film[10]=ref(1597,96);
        film[11]=ref(4181,48);
        cout<<"xy="<<s.x<<","<<s.y<<" f="<<f<<" peak";
        for(int i=0;i<12;++i) {
            error[i].add(film[i],truth,f==s.f-2);
            cout<<" "<<peak(film[i].code()-truth.code());
        }
        cout<<endl;
    }
    const char* labels[]={"U8","prior","plain","wrap","mirror","M8","priorM","plainM","wrapM","mirrorM","space","time"};
    for(int i=0;i<12;++i) {
        error[i].print(labels[i]);
        if(i<10) cout<<"rays="<<work[i].rays<<" tests="<<work[i].tests<<" lights="<<work[i].lights<<endl;
    }
}
// Each logical lane gets a single native source. Explicitly enumerate
// the rectangular guard and verify bijection onto the output lattice.
void verify(const Pattern& p,int w,int h) {
    I guard=0,neighbors=0,split=0;
    for(int j=0;j<8;++j) {
        int lx=0,hx=0,ly=0,hy=0;
        for(int i=0;i<4;++i) {
            auto q=p.at(j,i);
            int dx=int(floor(q.x)),dy=int(floor(q.y));
            lx=min(lx,-dx);hx=max(hx,-dx);
            ly=min(ly,-dy);hy=max(hy,-dy);
        }
        split+=(lx!=hx || ly!=hy);
        guard+=I(w+hx-lx)*(h+hy-ly)-I(w)*h;
        vector<unsigned char> seen(w*h);
        for(int y=ly;y<h+hy;y++) for(int x=lx;x<w+hx;x++) for(int i=0;i<4;++i) {
            auto q=p.at(j,i);
            int a=x+int(floor(q.x)),b=y+int(floor(q.y));
            if(a<0 || a>=w || b<0 || b>=h) continue;
            auto& mask=seen[b*w+a];
            if(mask&(1<<i)) throw runtime_error("duplicate owner");
            mask|=1<<i;
            neighbors+=a!=x || b!=y;
        }
        for(auto m:seen) if(m!=15) throw runtime_error("missing owner");
    }
    cout<<"extent="<<w<<"x"<<h<<" guardPixelPoses="<<guard<<" shiftedLanes="<<neighbors
        <<" splitPoses="<<split<<endl;
}
void scene() {
    Patterns schemes={original,prior,optimize(false),optimize(true),optimize(false,true)};
    for(auto& s:schemes) {
        s.print();
        verify(s,320,180);verify(s,1920,1080);
    }
    World world;
    auto test=held(world);
    cout<<"held"<<endl;
    compare(world,schemes,test);
    cout<<"stress"<<endl;
    compare(world,schemes,{{160,75,17},{159,77,17},{241,140,51},{116,63,51},
                            {188,121,31},{159,31,31},{251,82,83},{265,88,83}});
}