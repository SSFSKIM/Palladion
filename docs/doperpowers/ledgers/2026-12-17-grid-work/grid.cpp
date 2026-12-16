// Untimed admission study: reject only triangles with zero discrete support.
// Source: W-3d mesh constructors, default shutter and motion. No engine headers.
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <vector>
using namespace std;
#include "geometry.inc"

using I=int64_t;
constexpr int B=8;
constexpr int off[4][2]={{96,32},{224,96},{32,160},{160,224}};
V3 mag(V3 v){ return {abs(v.x),abs(v.y),abs(v.z)}; }
V3 vmax(V3 a,V3 b){ return {max(a.x,b.x),max(a.y,b.y),max(a.z,b.z)}; }
struct Patch {
    V3 origin,du,dv,e;
};
struct Grid {
    Motion kind;
    V3 anchor;
    int w,h;
    vector<V3> p;
    vector<array<int,3>> tri;
    vector<Patch> patches;
    Grid(const Mesh& m,int u,int v,Motion k,V3 a):kind(k),anchor(a),w(u),h(v){
        assert(u%B==0 && v%B==0 && int(m.positions.size())==3*(u+1)*(v+1));
        for(size_t i=0;i<m.positions.size();i+=3)
            p.push_back({float(m.positions[i]),float(m.positions[i+1]),float(m.positions[i+2])});
        for(size_t i=0;i<m.indices.size();i+=3){
            array<int,3> f;
            for(int j=0;j<3;j++) f[j]=int(m.indices[i+j]);
            tri.push_back(f);
        }
        for(int y=0;y<h;y+=B) for(int x=0;x<w;x+=B){
            auto at=[&](int i,int j){ return p[(y+j)*(w+1)+x+i]; };
            // A fitted affine base plus a residual box on ALL original vertices.
            // No smoothness/continuity assumption. Corners alone would not suffice.
            V3 du=(at(B,0)-at(0,0)+at(B,B)-at(0,B))*(.5/B);
            V3 dv=(at(0,B)-at(0,0)+at(B,B)-at(B,0))*(.5/B);
            V3 o=at(B/2,B/2)-(du+dv)*(B*.5);
            V3 lo{},hi{};
            for(int j=0;j<=B;j++) for(int i=0;i<=B;i++){
                auto r=at(i,j)-(o+du*i+dv*j);
                lo=vmax(lo,r*(-1)); hi=vmax(hi,r);
            }
            patches.push_back({o+(hi-lo)*.5,du,dv,(lo+hi)*.5});
        }
    }
};
vector<Grid> makeGrids(){
    int which=0,all=0;
    vector<Grid> out;
    auto add=[&](const Mesh& m,bool transparent,array<float,4>,array<float,3>,float,
                 Motion kind=Motion::Static,V3 anchor={}){
        ++which;
        all+=m.indices.size()/3;
        constexpr int w[]={512,384,256,256,512,256}, h[]={512,192,256,128,48,128};
        int i=which-6;
        if(i>=0 && i<6){
            assert(transparent);
            out.emplace_back(m,w[i],h[i],kind,anchor);
        }
    };
    #include "draws.inc"
    assert(which==13 && all==993444 && out.size()==6);
    return out;
}
struct Project {
    V3 x,y,z,t;
    int width,height;
    V3 dir(V3 a) const { return {dot(x,a),dot(y,a),dot(z,a)}; }
    V3 point(V3 a) const { return dir(a)+t; }
    V3 error(V3 r) const { return {dot(mag(x),r)+1e-8,dot(mag(y),r)+1e-8,dot(mag(z),r)+1e-10}; }
    Project(const Grid& g,int h,double time):width(h*16/9),height(h){
        auto eye=camera_eye(time),front=normalize(kTarget-eye);
        auto right=normalize(cross(front,{0,0,1})),up=cross(right,front);
        double focal=.5*h/tan(.5*float(40*kPi/180));
        auto m=motion(g.kind,g.anchor,time);
        auto col=[&](int k){return V3{m.at(0,k),m.at(1,k),m.at(2,k)};};
        auto row=[&](V3 v){ return V3{dot(v,col(0)),dot(v,col(1)),dot(v,col(2))}; };
        x=row(right*focal); y=row(up*(-focal)); z=row(front);
        auto o=col(3)-eye;
        t={dot(o,right*focal),dot(o,up*(-focal)),dot(o,front)};
    }
};
struct Point{ int x,y; };
Point snap(V3 a,const Project& p){
    assert(a.z>.1 && a.z<100);
    return {int(lround(256*(p.width*.5+a.x/a.z))),int(lround(256*(p.height*.5+a.y/a.z)))};
}
I orient(Point a,Point b,Point c){ return I(b.x-a.x)*(c.y-a.y)-I(b.y-a.y)*(c.x-a.x); }
bool inside(Point a,Point b,Point p){
    I d=orient(a,b,p);
    return d>0 || (d==0 && (b.y<a.y || (b.y==a.y && b.x>a.x)));
}
struct Test {
    I points=0,hits=0;
};
Test raster(Point a,Point b,Point c,const Project& p){
    I d=orient(a,b,c);
    if(!d) return {};
    if(d<0) swap(b,c);
    int x0=min({a.x,b.x,c.x}),x1=max({a.x,b.x,c.x});
    int y0=min({a.y,b.y,c.y}),y1=max({a.y,b.y,c.y});
    Test r;
    for(auto& offxy:off){
        int l=max(0,(x0-offxy[0]+255)/256),h=min(p.width-1,int(floor((x1-offxy[0])/256.)));
        int top=max(0,(y0-offxy[1]+255)/256),bottom=min(p.height-1,int(floor((y1-offxy[1])/256.)));
        for(int y=top;y<=bottom;y++) for(int x=l;x<=h;x++){
            Point pos{x*256+offxy[0],y*256+offxy[1]};
            r.points++;
            r.hits+=inside(a,b,pos)&&inside(b,c,pos)&&inside(c,a,pos);
        }
    }
    return r;
}
struct Counts {
    I poses=0,patch=0,boxEmpty=0,bypass=0,probes=0,ill=0,candidates=0;
    I faces=0,used=0,whole=0,compact=0,verts=0,keptVerts=0,coarseVerts=0;
    I fine=0,coarse=0,fresh=0,hits=0,stale=0,missing=0,changed=0,changedWords=0;
    void show(const char* label) const {
        cout<<label<<" poses "<<poses<<" patches "<<patch<<" boxEmpty "<<boxEmpty
            <<" bypass "<<bypass<<" probes "<<probes<<" ill "<<ill<<" markCell "<<candidates
            <<" faces "<<faces<<" coarse "<<whole<<" compact "<<compact<<" used "<<used
            <<" verts "<<verts<<" coarseVerts "<<coarseVerts<<" compactVerts "<<keptVerts
            <<" points "<<fresh<<" coarsePoints "<<coarse<<" compactPoints "<<fine
            <<" hits "<<hits<<" staleHitFaces "<<stale<<" staleAdmission "<<missing
            <<" changedBits "<<changed<<" changedWords "<<changedWords<<endl;
    }
};
// One bit per grid cell. Both submitted triangles keep their original order.
using Mask=uint64_t;
constexpr Mask full=~Mask{};
struct Range {
    double l=1e30,h=-1e30;
    void include(double n,double e,double lo,double hi){
        l=min(l,(n-e)/((n-e)>0?hi:lo));
        h=max(h,(n+e)/((n+e)>0?lo:hi));
    }
};
Mask selectCells(const Patch& patch,const Project& p,Counts& count,int limit){
    ++count.patch;
    V3 a=p.point(patch.origin),b=p.dir(patch.du),c=p.dir(patch.dv),e=p.error(patch.e);
    Range rx,ry;
    double far=0;
    for(int i:{0,B}) for(int j:{0,B}){
        auto v=a+b*i+c*j;
        if(v.z-e.z<=.1){ ++count.bypass; return full; }
        rx.include(v.x,e.x,v.z-e.z,v.z+e.z);
        ry.include(v.y,e.y,v.z-e.z,v.z+e.z);
        far=max(far,v.z+e.z);
    }
    // Any convex combination of rounded vertices is within half a snap
    // of a convex combination of unsnapped screen positions. That combination
    // projects from a point of the same triangle (positive w).
    constexpr double eps=1./512+1e-8;
    struct Box{ int xl,xh,yl,yh; };
    Box boxes[4];
    int n=0;
    for(int s=0;s<4;s++){
        double dx=p.width*.5-off[s][0]/256.,dy=p.height*.5-off[s][1]/256.;
        Box r{max(0,int(ceil(dx+rx.l-eps))),min(p.width-1,int(floor(dx+rx.h+eps))),
              max(0,int(ceil(dy+ry.l-eps))),min(p.height-1,int(floor(dy+ry.h+eps)))};
        n+=max(0,r.xh-r.xl+1)*max(0,r.yh-r.yl+1);
        boxes[s]=r;
    }
    if(!n){ ++count.boxEmpty; return 0; }
    if(n>limit){ ++count.bypass; return full; }
    Mask mask=0;
    for(int s=0;s<4;s++){
        auto [xl,xh,yl,yh]=boxes[s];
        for(int y=yl;y<=yh;y++) for(int x=xl;x<=xh;x++){
            ++count.probes;
            double sx=x+off[s][0]/256.-p.width*.5,sy=y+off[s][1]/256.-p.height*.5;
            double ux=b.x-sx*b.z,uy=b.y-sy*b.z,vx=c.x-sx*c.z,vy=c.y-sy*c.z;
            double tx=sx*a.z-a.x,ty=sy*a.z-a.y;
            double det=ux*vy-uy*vx;
            if(abs(det)<1e-8){ ++count.ill; return full; }
            double u=(tx*vy-ty*vx)/det,v=(ux*ty-uy*tx)/det;
            double ex=e.x+abs(sx)*e.z+far*eps,ey=e.y+abs(sy)*e.z+far*eps;
            double eu=(abs(vy)*ex+abs(vx)*ey+1e-7)/abs(det)+1e-7;
            double ev=(abs(uy)*ex+abs(ux)*ey+1e-7)/abs(det)+1e-7;
            if(u+eu<0 || v+ev<0 || u-eu>B || v-ev>B) continue;
            int i0=int(max(0.,u-eu)),i1=int(min(double(B-1),u+eu));
            int j0=int(max(0.,v-ev)),j1=int(min(double(B-1),v+ev));
            for(int j=j0;j<=j1;j++) for(int i=i0;i<=i1;i++){
                mask|=Mask{1}<<(j*B+i);
                ++count.candidates;
            }
        }
    }
    return mask;
}
struct Work {
    I patchVertices=0,livePatches=0,fullPatches=0,retained=0,unionFaces=0;
};
void shot(const vector<Grid>& grids,int h,int frame,int steps,int limit){
    Counts all;
    Work w;
    for(const Grid& g:grids){
        vector<Mask> opening,united(g.patches.size());
        for(int t=0;t<steps;t++){
            ++all.poses;
            auto time=(frame+.5*t/8.)/60.;
            Project p(g,h,time);
            vector<Mask> mask;
            for(auto& info:g.patches) mask.push_back(selectCells(info,p,all,limit));
            if(!t) opening=mask;
            for(size_t i=0;i<mask.size();i++){
                auto word=mask[i];
                united[i]|=word;
                all.changed+=popcount(word^opening[i]);
                all.changedWords+=word!=opening[i];
                w.livePatches+=word!=0;
                w.fullPatches+=word==full;
                // Simulate a local workgroup enumerating vertices from the
                // bitset rather than compacting a global index buffer.
                uint16_t prior=0;
                for(int j=0;j<=B;j++){
                    uint16_t r=j==B?0:((word>>(8*j))&255);
                    uint16_t pair=r|prior;
                    w.patchVertices+=popcount(unsigned(pair|(pair<<1)));
                    prior=r;
                }
            }
            vector<Point> screen;
            for(auto v:g.p) screen.push_back(snap(p.point(v),p));
            vector<char> coarse(g.p.size()),fine(g.p.size());
            for(auto tri:g.tri){
                auto [a,b,c]=tri;
                int x=min({a%(g.w+1),b%(g.w+1),c%(g.w+1)});
                int y=min({a/(g.w+1),b/(g.w+1),c/(g.w+1)});
                int k=(y/B)*(g.w/B)+x/B;
                Mask bit=Mask{1}<<((y%B)*B+(x%B));
                bool keep=mask[k]&bit;
                bool whole=mask[k]!=0;
                auto raw=raster(screen[a],screen[b],screen[c],p);
                // Exact witness for every dropped primitive. Kept indices
                // and the entire vertex resource are unchanged.
                assert(keep || !raw.hits);
                all.faces++;
                all.used+=raw.hits>0;
                all.whole+=whole;
                all.compact+=keep;
                all.fresh+=raw.points;
                all.fine+=keep*raw.points;
                all.coarse+=whole*raw.points;
                all.hits+=raw.hits;
                all.stale+=(raw.hits>0) && !(opening[k]&bit);
                all.missing+=keep && !(opening[k]&bit);
                if(t==steps-1) w.unionFaces+=bool(united[k]&bit);
                for(int i:tri) {
                    fine[i]|=keep;
                    coarse[i]|=whole;
                }
            }
            all.verts+=g.p.size();
            all.keptVerts+=count(fine.begin(),fine.end(),1);
            all.coarseVerts+=count(coarse.begin(),coarse.end(),1);
        }
        w.retained+=g.patches.size()*sizeof(Patch);
    }
    cout<<"h "<<h<<" f "<<frame<<" steps "<<steps<<" cutoff "<<limit<<" patchBytes "<<w.retained
        <<" patchLocalVertices "<<w.patchVertices<<" dispatched "<<w.livePatches
        <<" full "<<w.fullPatches<<" unionFacesOnce "<<w.unionFaces<<endl;
    all.show("grid");
    assert(all.hits && all.compact>=all.used && all.whole>=all.compact);
    if(h==180 && steps>1) assert(all.stale>0);
}
int main(){
    auto grids=makeGrids();
    for(auto& g:grids)
        cout<<"grid "<<g.w<<"x"<<g.h<<" positions "<<g.p.size()<<" faces "<<g.tri.size()
            <<" patches "<<g.patches.size()<<endl;
    for(int frame:{17,51,83}) shot(grids,180,frame,8,32);
    shot(grids,180,51,8,10000000);
    shot(grids,540,51,8,32);
    shot(grids,1080,51,8,32);
    shot(grids,1080,51,1,10000000);
    cout<<"OK"<<endl;
}
