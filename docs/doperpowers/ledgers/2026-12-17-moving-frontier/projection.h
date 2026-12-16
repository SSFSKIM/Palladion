#pragma once
// Private CPU probe, no graph or GPU linkage. See README for exact boundaries.
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <numeric>
#include <string>
#include <vector>

using namespace std;
using I = int64_t;
using U = uint32_t;
#include "geometry.inc"

constexpr int tile=8, unit=256, side=tile*unit;
struct P { I x,y; double iz; };
using Tri = array<P,3>;
constexpr int dx[]={96,224,32,160}, dy[]={32,96,160,224};
I edge(P a,P b,P q) { return (b.x-a.x)*(q.y-a.y)-(b.y-a.y)*(q.x-a.x); }

bool covers(const Tri& t,P q) {
    if(edge(t[0],t[1],t[2])<=0) return false;
    for(int i=0;i<3;i++){
        auto a=t[i],b=t[(i+1)%3];
        I e=edge(a,b,q);
        if(e<0 || (!e && (a.y<b.y || (a.y==b.y && a.x>b.x)))) return false;
    }
    return true;
}
struct Range { int l=0,r=0; }; // half open
Range scan(const Tri&,int,int,int);
struct Hull {
    I l=INT64_MAX,r=INT64_MIN,t=l,b=r,s=l,S=r,d=l,D=r;
    void add(I x,I y) {
        l=min(l,x); r=max(r,x); t=min(t,y); b=max(b,y);
        s=min(s,x+y); S=max(S,x+y); d=min(d,x-y); D=max(D,x-y);
    }
    bool test(int x,int y) const {
        I X=x*side,Y=y*side;
        return X<=r && X+side>=l && Y<=b && Y+side>=t &&
            X+Y<=S && X+Y+2*side>=s && X-Y-side<=D && X-Y+side>=d;
    }
    Range row(int,int) const;
};
void check() {
    // A shared diagonal through lane 0. Reverse edge owns the exact tie.
    Tri a{{{96,32,1},{4192,32,1},{4192,4128,1}}};
    Tri b{{{96,32,1},{4192,4128,1},{96,4128,1}}};
    assert(covers(a,{96,32,1}) && !covers(b,{96,32,1}));
    for(auto tri:{a,b,Tri{{{-800,-25,1},{8240,512,1},{106,5090,1}}},Tri{}}) {
        Hull h;
        for(auto v:tri) h.add(v.x,v.y);
        for(int y=0;y<5;y++) {
            auto run=h.row(y,6);
            for(int x=0;x<6;x++) assert((run.l<=x && x<run.r)==h.test(x,y));
        }
        for(int y=0;y<40;y++) for(int k=0;k<4;k++) {
            auto run=scan(tri,y,k,48);
            for(int x=0;x<48;x++) assert((run.l<=x && x<run.r)==covers(tri,{x*unit+dx[k],y*unit+dy[k],1}));
        }
    }
}
I down(I a,I b) { assert(b>0); return a/b-(a%b<0); }
I up(I a,I b) { return -down(-a,b); }

Range Hull::row(int y,int cols) const {
    I Y=y*side;
    if(Y>b || Y+side<t) return {};
    I lo=max({l-side,s-Y-2*side,d+Y-side,I(0)});
    I hi=min({r,S-Y,D+Y+side,I(cols-1)*side});
    if(lo>hi) return {};
    return {int(up(lo,side)),int(down(hi,side))+1};
}
Range scan(const Tri& t,int y,int k,int width) {
    I l=0,r=width;
    if(edge(t[0],t[1],t[2])<=0) return {};
    for(int i=0;i<3;i++) {
        auto a=t[i],b=t[(i+1)%3];
        I p=edge(a,b,{dx[k],y*unit+dy[k],1})-(a.y<b.y || (a.y==b.y && a.x>b.x));
        I stride=(a.y-b.y)*unit;
        if(stride>0) l=max(l,up(-p,stride));
        else if(stride<0) r=min(r,down(p,-stride)+1);
        else if(p<0) return {};
    }
    return l<r ? Range{int(l),int(r)} : Range{};
}

struct Face { U v[3]; int draw; };
struct Material { bool dynamic; array<float,4> base; };
struct Scene {
    int width,height,cols,rows;
    vector<Material> materials;
    vector<Face> faces;
    // Static projected vertex only once, moving ones at steps 0..7 and close.
    vector<P> pos;
    I moving=0, vertices=0, dynamicVertices=0, clipped=0;
    double worst=0;
    M4 view;
    Scene(int w,int frame,bool frozen=false):width(w),height(w*9/16),
        cols((w+7)/8),rows((height+7)/8) {
        double time=frame/60.;
        V3 eye=camera_eye(time);
        view=look_at({0,0,0},kTarget-eye,{0,0,1});
        double scale=height*.5/tan(float(40*kPi/180)/2.);
        auto project=[&](V3 p) {
            assert(-p.z>=.099999 && -p.z<100);
            return P{llround(unit*(width*.5-scale*p.x/p.z)),
                     llround(unit*(height*.5+scale*p.y/p.z)),-1/p.z};
        };
        auto add=[&](const Mesh& m,bool translucent,array<float,4> base,array<float,3>,float,
                     Motion kind=Motion::Static,V3 anchor={0,0,0}) {
            bool live=!frozen && kind!=Motion::Static;
            int id=materials.size(), n=live?9:1;
            assert(translucent==(base[3]<1));
            materials.push_back({live,base});
            U first=pos.size();
            vector<V3> cam;
            for(int s=0;s<n;s++) {
                M4 rel=translate(eye*(-1))*motion(kind,anchor,(frame+.5*s/8)/60.);
                for(double& a:rel.m) a=float(a);
                M4 v=view*rel;
                for(size_t i=0;i<m.positions.size();i+=3) {
                    V3 p{v.at(0,3),v.at(1,3),v.at(2,3)};
                    for(int k=0;k<3;k++)
                        p=p+V3{v.at(0,k),v.at(1,k),v.at(2,k)}*float(m.positions[i+k]);
                    cam.push_back(p);
                }
            }
            U nv=m.positions.size()/3;
            vertices+=nv;
            if(live) dynamicVertices+=nv;
            for(U i=0;i<nv;i++) for(int s=0;s<n;s++){
                V3 p=cam[s*nv+i];
                if(live) assert(-p.z>=.1);
                pos.push_back(-p.z>=.1?project(p):P{});
            }
            for(size_t i=0;i<m.indices.size();i+=3) {
                Face f{{},id};
                bool clip=false;
                for(int k=0;k<3;k++) {
                    U index=m.indices[i+k];
                    f.v[k]=first+index*n;
                    clip|=pos[f.v[k]].iz==0;
                }
                if(!clip) { faces.push_back(f); moving+=live; continue; }
                // Only the static ground can intersect near here.
                assert(!live);
                clipped++;
                vector<U> poly;
                for(int k=0;k<3;k++) {
                    V3 a=cam[m.indices[i+k]],b=cam[m.indices[i+(k+1)%3]];
                    if(a.z<=-.1) poly.push_back(f.v[k]);
                    if((a.z<=-.1)!=(b.z<=-.1)){
                        poly.push_back(pos.size());
                        pos.push_back(project(a+(b-a)*((-.1-a.z)/(b.z-a.z))));
                    }
                }
                for(size_t j=2;j<poly.size();j++) faces.push_back({{poly[0],poly[j-1],poly[j]},id});
            }
        };
        #include "draws.inc"
        assert(materials.size()==13 && count_if(materials.begin(),materials.end(),
            [](Material m){return m.dynamic;})==(frozen?0:4));
        assert(faces.size()<(1<<20));
    }
    Tri triangle(U id,int s) const {
        auto f=faces[id];
        if(!materials[f.draw].dynamic) s=0;
        Tri t{pos[f.v[0]+s],pos[f.v[1]+s],pos[f.v[2]+s]};
        if(edge(t[0],t[1],t[2])<0) swap(t[1],t[2]);
        return t; // two-sided coverage control, including opaque meshes
    }
    Hull bounds(U id) {
        auto f=faces[id];
        Hull h;
        for(U i:f.v) {
            P a=pos[i];
            h.add(a.x,a.y);
            if(!materials[f.draw].dynamic) continue;
            P m=pos[i+4],z=pos[i+8];
            h.add(z.x,z.y);
            // Outward round the quadratic Bezier control. No reliance on
            // equal endpoints. Validate pad separately at every U8 vertex.
            I x=4*m.x-a.x-z.x, y=4*m.y-a.y-z.y;
            h.add(down(x,2),down(y,2)); h.add(up(x,2),up(y,2));
            h.add(down(x,2),up(y,2)); h.add(up(x,2),down(y,2));
            for(int j=1;j<8;j++) {
                double t=j/8.,u=1-t;
                worst=max({worst,abs(a.x*u*u+x*u*t+z.x*t*t-pos[i+j].x),
                                  abs(a.y*u*u+y*u*t+z.y*t*t-pos[i+j].y)});
            }
        }
        if(materials[f.draw].dynamic){
            constexpr I pad=4; // subpixel units per axis
            assert(worst<=pad);
            h.l-=pad; h.r+=pad; h.t-=pad; h.b+=pad;
            h.s-=2*pad; h.S+=2*pad; h.d-=2*pad; h.D+=2*pad;
        }
        return h;
    }
};
