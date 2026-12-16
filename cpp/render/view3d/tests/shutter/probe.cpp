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

struct Interval { U id; uint16_t l,r; };
struct Bins {
    vector<vector<Interval>> strips;
    vector<int> fan;
    vector<vector<U>> stream;
    I spans=0, refs=0, scans=0, active=0, pixels=0, support=0;
    I sparse=0, kept=0, wide=0, packets=0, maxStrip=0, staticRefs=0;
    Bins(Scene& s,bool global):strips(s.rows),fan(s.cols*s.rows) {
        assert(s.cols<=512);
        stream.resize(s.rows);
        vector<int> delta(s.rows*(s.cols+1));
        for(U i=0;i<s.faces.size();i++) {
            Hull h=s.bounds(i);
            int y0=max(I(0),up(h.t-side,side)),y1=min(I(s.rows),down(h.b,side)+1);
            for(int y=y0;y<y1;y++) {
                scans++;
                auto [l,r]=h.row(y,s.cols);
                // Direct control: test all x in the box, including declined rows.
                for(int x=max(I(0),up(h.l-side,side));x<s.cols && x*side<=h.r;x++)
                    assert((l<=x && x<r)==h.test(x,y));
                if(l>=r) continue;
                spans++; refs+=r-l;
                strips[y].push_back({i,uint16_t(l),uint16_t(r)});
                if(s.materials[s.faces[i].draw].dynamic) {
                    delta[y*(s.cols+1)+l]++;
                    delta[y*(s.cols+1)+r]--;
                }
            }
        }
        for(int y=0;y<s.rows;y++) {
            int n=0;
            vector<int> prefix(s.cols+1);
            for(int x=0;x<s.cols;x++) {
                n+=delta[y*(s.cols+1)+x];
                bool live=global || n!=0;
                fan[y*s.cols+x]=live?0:-1;
                active+=live;
                prefix[x+1]=prefix[x]+live;
                if(live) pixels+=tile*min(tile,s.height-y*tile);
            }
            I count=0;
            for(auto [id,l,r]:strips[y]){
                int len=prefix[r]-prefix[l];
                if(!len) continue;
                sparse+=len; kept++; count++;
                wide+=r-l>8;
                for(int x=l;x<r;x+=8) {
                    int last=min(x+8,int(r));
                    if(prefix[last]==prefix[x]) continue;
                    U word=id|(U(x)<<20)|(U(last-x-1)<<29);
                    stream[y].push_back(word);
                    packets++;
                }
                if(!s.materials[s.faces[id].draw].dynamic) staticRefs+=len;
                for(int x=l;x<r;x++) {
                    int& f=fan[y*s.cols+x];
                    if(f>=0) f++;
                }
            }
            maxStrip=max(maxStrip,count);
            // Independent decode: the active (face, tile) sequence must
            // match expansion even across holes and split packets.
            size_t cursor=0;
            int x=0,end=0;
            U face=0;
            auto next=[&]() -> I {
                for(;;) {
                    if(x==end) {
                        if(cursor==stream[y].size()) return -1;
                        U v=stream[y][cursor++];
                        face=v&0xfffff;
                        x=(v>>20)&511; end=x+1+(v>>29);
                    }
                    int at=x++;
                    if(fan.at(y*s.cols+at)>=0) return I(face)*512+at;
                }
            };
            for(auto [id,l,r]:strips[y]) for(int k=l;k<r;k++)
                if(fan[y*s.cols+k]>=0) assert(next()==I(id)*512+k);
            assert(next()==-1);
        }
        for(int v:fan) if(v>=0) support+=v*64LL;
    }
    void report(const Scene& s,string name,int frame) const {
        vector<int> f;
        for(int v:fan) if(v>=0) f.push_back(v);
        sort(f.begin(),f.end());
        I p=I(s.width)*s.height;
        cout<<name<<" "<<frame<<" "<<s.width<<" V="<<s.vertices<<"/"<<s.dynamicVertices
            <<" F="<<s.faces.size()<<"/"<<s.moving<<" near="<<s.clipped<<" padUsed="<<s.worst
            <<" rows="<<scans<<" spans="<<spans<<" refs="<<refs
            <<" active="<<active<<"/"<<fan.size()<<" pixels="<<pixels<<"/"<<p
            <<" fan99/max="<<(f.empty()?0:f[(f.size()-1)*99/100])<<"/"<<(f.empty()?0:f.back())
            <<" maxRow="<<maxStrip<<" liveRefs="<<sparse<<" static="<<staticRefs
            <<" runs="<<kept<<" long="<<wide<<" packets="<<packets
            <<" listB="<<4*(sparse+fan.size()+1)
            <<" spanB="<<8*kept+4*(s.rows+1)<<" packedB="<<4*(packets+s.rows+1)
            <<" fusedOutputB="<<40*p<<" openingY10B="<<24*p<<" U8Y10B="<<192*p<<endl;
    }
};
#include "consumer.h"
int main(int argc,char** argv) {
    check();
    assert(argc==2);
    string task=argv[1];
    assert(task=="check" || task=="hd" || task=="uhd");
    int w=task=="check"?320:task=="hd"?1920:3840;
    for(int frame:{17,7,51}) {
        if(w>320 && frame!=17) continue;
        Scene s(w,frame);
        Bins b(s,false);
        b.report(s,"movers",frame);
        Consumer c(s,b,frame,w==320);
        if(w==320) compare(s,b,frame,c);
    }
    if(w==320) {
        Scene frozen(w,17,true);
        Bins no(frozen,false);
        no.report(frozen,"frozen",17);
        assert(!no.active && !no.packets);
        Bins all(frozen,true);
        all.report(frozen,"global",17);
        assert(all.active==I(all.fan.size()) && all.sparse==all.refs);
    }
}
