// Private finite model. Geometry, orbit and DDA after 132c28899 camera-proof/scan.cpp.
// No implication that fixed planes are a native rasterizer's planes.
#pragma once
#include "scene.h"
#include <bit>
#include <cstdint>
#include <limits>
#include <numeric>

using I = int64_t;
using U = uint32_t;
constexpr int T=8, S=256;
constexpr int xs[]={96,224,32,160};
constexpr I Q=I{1}<<32, pixel=S*Q, unitZ=I{1}<<48;
I down(I a,I b){ return a/b-(a%b<0); }
I up(I a,I b){ return -down(-a,b); }
int firstRow(int y){ return int(up(y-32,64)); }
int ordinate(int r){ return 32+64*r; }

struct P { int x,y; double z; V n; };
I edge(P a,P b,int x,int y){ return I(b.x-a.x)*(y-a.y)-I(b.y-a.y)*(x-a.x); }
struct Plane {
    I origin,dx,dy;
    I at(int x,int y) const { return origin+dx*x+dy*y; }
    float sample(int x,int y,int s) const {
        I z=at(x*S+xs[s],ordinate(y*4+s));
        assert(0<z && z<unitZ/8);
        return float(z)*0x1p-48f;
    }
};
struct Tri {
    P a,b,c;
    int id;
    Plane z;
    I area() const { return edge(a,b,c.x,c.y); }
    void setup() {
        I d=area();
        if(!d) return;
        auto slope=[&](int b1,int c1) {
            double v=((b.z-a.z)*c1-(c.z-a.z)*b1)*unitZ/d;
            assert(abs(v)<double(I{1}<<39));
            return llround(v);
        };
        z.dx=slope(b.y-a.y,c.y-a.y);
        z.dy=slope(a.x-b.x,a.x-c.x);
        z.origin=llround(a.z*unitZ)-a.x*z.dx-a.y*z.dy;
    }
};
using Mesh=vector<Tri>;
struct Case {
    string name;
    int h;
    bool washer,live;
    double clock,turn;
    bool returns=false;
    int width() const { return h*16/9; }
    Camera camera(int t) const {
        double start=washer ? -55*rad+.05*(123+clock)/30 : -56*rad;
        double u=double(t)/(T-1);
        return Camera(start+turn*(returns?4*u*(1-u):double(t)/T));
    }
};
using Views=array<Mesh,T>;
Views project(const Case& test) {
    Views all;
    for(int t=0;t<T;t++){
        auto cam=test.camera(t);
        Scene sc{test.washer,test.clock+(test.live?double(t)/T:0.)};
        auto point=[&](Vertex v) {
            V p=cam.project(v.p);
            int x=lround(p.x*test.h*S/1080), y=lround(p.y*test.h*S/1080);
            assert(x>=0 && y>=0 && x<=test.width()*S && y<=test.h*S && p.z>0 && p.z<.125);
            return P{x,y,p.z,v.n};
        };
        for(auto f:mesh(sc,sc.k<drop)){
            Tri tri{point(f.a),point(f.b),point(f.c),f.id,{}};
            tri.setup();
            all[t].push_back(tri);
        }
    }
    return all;
}
struct Work {
    I triangles=0,walks=0,ends=0,spans=0,hits=0,rows=0;
    I touches=0,events=0,buckets=0,peak=0,peakActive=0,updates=0,refused=0,wasted=0;
    I runs=0,proofs=0,failed=0,checks=0,sorts=0,centre=0,samples=0,compare=0;
    I shade=0,fold=0,opaque=0,distinct=0,active=0,certified=0,ties=0;
    I bytes=0,highBytes=0,dirs=0,naiveRuns=0;
};
struct Walk {
    int lo=0,hi=0;
    bool right=false;
    I x=0,step=0;
};
struct Walker {
    Walk e[3];
    int lo=0,hi=0;
    Walker(const Tri& f,Work& w){
        ++w.triangles;
        I d=f.area();
        if(!d) return;
        P p[]={f.a,f.b,f.c,f.a};
        lo=firstRow(min({p[0].y,p[1].y,p[2].y}))/4;
        hi=(firstRow(max({p[0].y,p[1].y,p[2].y}))+3)/4;
        for(int j=0;j<3;j++){
            auto a=p[j],b=p[j+1];
            if(a.y==b.y) continue;
            bool right=(d>0)==(b.y>a.y);
            if(a.y>b.y) swap(a,b);
            int l=firstRow(a.y),h=firstRow(b.y);
            if(l==h) continue;
            I dx=b.x-a.x,dy=b.y-a.y;
            ++w.walks;
            e[j]={l,h,right,a.x*Q+down((ordinate(l)-a.y)*dx*Q,dy),down(64*dx*Q,dy)};
        }
    }
    // At most four spans in flight for this face. No span stream between stages.
    template<class F> void row(int y,Work& w,F emit) {
        ++w.rows;
        for(int s=0;s<4;s++){
            int r=y*4+s,cut[2]={-1,-1};
            for(auto& a:e) if(a.lo<=r && r<a.hi){
                cut[a.right]=int(up(a.x-xs[s]*Q,pixel));
                a.x+=a.step;
                ++w.ends;
            }
            assert(cut[0]<=cut[1] && (cut[0]<0)==(cut[1]<0));
            if(cut[0]==cut[1]) continue;
            ++w.spans;
            w.hits+=cut[1]-cut[0];
            emit(cut[0],cut[1],s);
        }
    }
};
// Independent half-space oracle. Check spans while building the direct control.
bool covers(const Tri& f,int u,int y,int s) {
    int x=u*S+xs[s],v=ordinate(y*4+s);
    auto in=[&](P a,P b) {
        if(f.area()<0) swap(a,b);
        I d=edge(a,b,x,v);
        return d>0 || (d==0 && (b.y<a.y || (b.y==a.y && b.x>a.x)));
    };
    return f.area() && in(f.a,f.b) && in(f.b,f.c) && in(f.c,f.a);
}
