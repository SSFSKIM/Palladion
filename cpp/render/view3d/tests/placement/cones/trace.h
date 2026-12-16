#pragma once
#include "cones.h"

struct Calls {
    I rays=0,eyes=0,tries=0,hits=0,lit=0;
    void log() const {
        cout<<" rays="<<rays<<" collect="<<eyes<<" triangles="<<tries<<" hits="<<hits<<" lit="<<lit;
    }
};
struct Image {
    Film beauty;
    V shine{};
    double mass=0;
    V spec{};
    unsigned any=0,all=~0u;
    double maxRatio=0;
    void add(const Image& q,double scale) {
        beauty.add(q.beauty,scale);
        shine=shine+q.shine*scale;
        mass+=q.mass*scale;
        spec=spec+q.spec*scale;
        any|=q.any;
        all&=q.all;
        maxRatio=max(maxRatio,q.maxRatio);
    }
};
struct Trace {
    vector<Face> faces;
    Stack stack;
    Calls work;
    // smooth in the same angular support the cone certifies
    Image at(const World& w,int x,int y,double t,double rough,int n,int phase,bool direct,unsigned mask) {
        Camera cam(w,320,t);
        cam.collect(x,y,faces);
        ++work.eyes;
        Image out;
        auto sample=[&](double u,double v,double weight) {
            V ray=cam.ray(x+u,y+v);
            V eye=normalize(ray)*(-1);
            stackAt(faces,ray,direct,stack);
            ++work.rays;
            work.tries+=faces.size();
            work.hits+=stack.size();
            double through=1;
            unsigned draws=0;
            for(auto& h:stack) {
                draws|=1u<<h.draw;
                Material m=w.draws[h.draw-1].m;
                if(rough) m.rough=rough;
                auto light=shade(m,h.normal,eye);
                ++work.lit;
                double a=m.opacity*through*weight;
                out.beauty.add({light.total(),1},a);
                // Fade from full at 16% peak D to zero at 4%.
                V half=normalize(eye+sun);
                double nh=clamp(dot(h.normal,half),0.,1.);
                double a2=sq(max(.002,sq(m.rough)));
                double ratio=sq(a2/(1-(1-a2)*nh*nh));
                out.spec=out.spec+light.spec*a;
                out.maxRatio=max(out.maxRatio,ratio);
                double z=clamp((ratio-.04)/.12,0.,1.);
                if(z>0) {
                    requireMask(mask,h.draw);
                    double k=z*z*(3-2*z);
                    out.shine=out.shine+light.spec*(k*a);
                    out.mass+=k*a;
                }
                through*=1-m.opacity;
                if(!through) break;
            }
            out.any|=draws;
            out.all&=draws;
        };
        if(n==4) {
            sample(.375,.125,.25);sample(.875,.375,.25);sample(.125,.625,.25);sample(.625,.875,.25);
        } else if(n==16) {
            for(int i=0;i<4;i++) for(int j=0;j<4;j++) sample((i+.5)/4,(j+.5)/4,1./16);
        } else if(n==1) {
            sample(fmod(.5+phase*.7548776662466927,1.),fmod(.5+phase*.5698402909980532,1.),1);
        } else {
            int step=n==89?55:n==233?144:n==610?377:n==1597?987:n==4181?2584:0;
            assert(step && gcd(step,n)==1);
            double a=fmod(.23+phase*.6180339887498949,1.);
            double b=fmod(.64+phase*.414213562373095,1.);
            for(int i=0,j=0;i<n;i++,j=(j+step)%n) sample((i+a)/n,(j+b)/n,1./n);
        }
        return out;
    }
    static void requireMask(unsigned mask,int draw) {
        if(!(mask & (1u<<draw))) throw runtime_error("unmarked lobe at visible hit");
    }
    Image expose(const World& w,int x,int y,int frame,double rough,int n,int times,bool direct,unsigned mask) {
        Image state;
        for(int i=0;i<times;i++)
            state.add(at(w,x,y,frame+.5*(i+(n==4||n==16?0:.5))/times,rough,n,2*i+1,direct,mask),1./times);
        return state;
    }
};
Film correct(const Image& coarse,const Image& extra) {
    Film r=coarse.beauty;
    r.L=r.L-coarse.shine+extra.shine;
    return r;
}
void score(const Index& idx,int frame,double rough) {
    auto p=idx.collect(320,frame,rough);
    Trace left,ref;
    I marked=0,active=0,empty=0,miss=0,worse=0;
    struct Entry {
        double error;
        int x,y;
        double coarse,dense,coverage;
    };
    vector<Entry> entries;
    for(int y=0;y<180;y++) for(int x=0;x<320;x++) {
        auto bits=p.map[y*320+x];
        if(!bits) continue;
        ++marked;
        auto a=left.expose(idx.world,x,y,frame,rough,4,8,false,bits);
        auto b=ref.expose(idx.world,x,y,frame,rough,89,12,true,bits);
        active+=peak(b.shine)>.0001;
        empty+=!a.mass && b.mass>0;
        double da=peak(a.beauty.code()-b.beauty.code());
        double db=peak(correct(a,b).code()-b.beauty.code());
        auto change=peak(a.beauty.code()-correct(a,b).code());
        miss+=change>1;
        worse+=db>da+1;
        entries.push_back({change,x,y,peak(a.shine),peak(b.shine),a.beauty.w});
    }
    cout<<"screen "<<frame<<" rough="<<rough<<" candidates="<<marked<<" litCore="<<active
        <<" absent="<<empty<<" change>1="<<miss<<" worse>1="<<worse<<endl;
    cout<<"left";left.work.log();cout<<" survey";ref.work.log();cout<<endl;
    sort(entries.begin(),entries.end(),[](auto a,auto b){return a.error>b.error;});
    for(int j=0;j<min(6,int(entries.size()));++j) {
        auto [err,x,y,a,b,c]=entries[j];
        cout<<"xy="<<x<<","<<y<<" delta="<<err<<" core="<<a<<","<<b<<" W="<<c<<endl;
    }
}
