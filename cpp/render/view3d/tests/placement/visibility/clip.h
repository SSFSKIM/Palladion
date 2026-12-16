#pragma once
#include "scene.h"
namespace vis {
using Poly=vector<P>;
struct Fragment {
    int id;
    bool full;
    unsigned bits, live;
    Plane edges[3], depth;
};

// p is pixel-local. Projected triangles must be CCW. With x and y
// already tested by the AABB, the three normals complete the SAT.
bool candidate(const Scene& s,int id,P corner,Fragment& f) {
    const Tri& t=s[id];
    f={id,true,0,0,{},{}};
    const auto a=t.v[0].p,b=t.v[1].p,c=t.v[2].p;
    if (std::max({a.x,b.x,c.x})<=corner.x || std::min({a.x,b.x,c.x})>=corner.x+1 ||
        std::max({a.y,b.y,c.y})<=corner.y || std::min({a.y,b.y,c.y})>=corner.y+1) return false;
    for (int i=0;i<3;i++) {
        P u=t.v[i].p, v=t.v[(i+1)%3].p-u;
        Plane edge{-v.y,v.x,v.cross(corner-u)};
        if (edge.hi()<=0) return false;
        f.full &= edge.lo()>=0;
        f.edges[i]=edge;
    }
    P u=b-a, v=c-a;
    double area=u.cross(v);
    require(area>0,"expected CCW");
    double h=t.v[1].z-t.v[0].z,k=t.v[2].z-t.v[0].z;
    double dx=(v.y*h-u.y*k)/area,dy=(u.x*k-v.x*h)/area;
    f.depth={dx,dy,t.v[0].z+dx*(corner.x-a.x)+dy*(corner.y-a.y)};
    return true;
}

struct Work {
    int pairs=0, passes=0, sides=0, cuts=0, depthCuts=0;
    int pieces=1, vertices=0, peakVerts=0, maxPoly=0;
    bool split=false;
    bool overflow() const {return pieces>8 || maxPoly>12 || passes>96 || pairs>64;}
    void observe(int n) {
        maxPoly=std::max(maxPoly,n);
        require(n<=128,"control polygon bound");
    }
};

Mass measure(const Poly& p) {
    Mass m;
    for (size_t i=2;i<p.size();i++) {
        P u=p[i-1]-p[0], v=p[i]-p[0];
        m.add(p[0]+(u+v)*(1./3),u.cross(v)*.5);
    }
    return m;
}

// In-place positive half; optional disjoint remainder. Endpoints
// on a plane don't manufacture two copies of a full polygon.
void partition(Poly& p,Plane h,Work& w,Poly* rest=nullptr,bool depth=false) {
    w.passes++;
    w.sides+=int(p.size());
    Poly kept;
    kept.reserve(p.size()+1);
    P a=p.back();
    double x=h(a);
    for (P b:p) {
        double y=h(b);
        if ((x<0 && y>0)||(x>0 && y<0)) {
            auto mid=a+(b-a)*(x/(x-y));
            kept.push_back(mid);
            if (rest) rest->push_back(mid);
            w.cuts++;
            if (depth) w.depthCuts++;
        }
        if (y>=0) kept.push_back(b);
        if (rest && y<=0) rest->push_back(b);
        a=b; x=y;
    }
    p.swap(kept);
    w.observe(int(p.size()));
    if (rest) w.observe(int(rest->size()));
}

// Exclude the intersection of an opaque triangle with the half-plane
// in which it wins. Preserve the old piece if the intersection is empty.
void subtract(const Poly& p,const Fragment& blocker,Plane z,Work& w,vector<Poly>& dst) {
    size_t mark=dst.size();
    Poly inner=p;
    for (int k=0;k<4;k++) {
        Plane h=k==3 ? z : blocker.edges[k];
        if (h.lo()>=0) continue;
        Poly outside;
        partition(inner,h,w,&outside,k==3);
        if (measure(inner).area<=1e-15) {
            dst.resize(mark);
            dst.push_back(p);
            return;
        }
        if (measure(outside).area>1e-15) dst.push_back(std::move(outside));
    }
}

struct Result {
    Mass raw, visible;
    Work w;
    int count=0;
    bool missingBlocker=false;
};
enum class Known { All, Sampled };
Result solve(const Fragment& f,const vector<Fragment>& solid,Known selection=Known::All) {
    Result r;
    auto& w=r.w;
    auto square=[] {return Poly{{0,0},{1,0},{1,1},{0,1}};};
    vector<Poly> pieces;
    // A full pixel stays implicit until a competing primitive can
    // actually partition it. A visible uniform result needs no polygon.
    bool implicit=f.full;
    if (implicit) r.raw={1,.5,.5};
    else {
        Poly p=square();
        for (auto h:f.edges) if (!p.empty() && h.lo()<0) partition(p,h,w);
        r.raw=measure(p);
        if (r.raw.area<=1e-14) return r;
        w.peakVerts=int(p.size());
        pieces.push_back(std::move(p));
    }
    for (auto& b:solid) {
        if (!implicit && pieces.empty()) break;
        if (b.id==f.id) continue;
        w.pairs++;
        Plane z=b.depth-f.depth;
        // Equal depth throughout: later primitive wins. A crossing
        // line itself has zero area, so either closed side is fine.
        if (z.hi()<0 || (z.hi()==0 && (z.lo()<0 || b.id<f.id))) continue;
        if (!b.bits) {
            r.missingBlocker=true;
            if (selection==Known::Sampled) continue;
        }
        if (b.full && z.lo()>=0) return r;
        if (implicit) {
            pieces.push_back(square());
            w.peakVerts=w.maxPoly=4;
            implicit=false;
        }
        vector<Poly> next;
        for (const auto& piece:pieces) subtract(piece,b,z,w,next);
        pieces.swap(next);
        int n=int(pieces.size()), vertices=0;
        require(n<=4096 && w.passes<=250000,"control piece limit");
        for (auto& piece:pieces) vertices+=int(piece.size());
        w.peakVerts=std::max(w.peakVerts,vertices);
        w.pieces=std::max(w.pieces,n);
        w.split |= n>1;
    }
    if (implicit) {
        r.visible=r.raw;
        r.count=1;
        return r;
    }
    r.count=int(pieces.size());
    for (auto& piece:pieces) {
        w.vertices+=int(piece.size());
        auto m=measure(piece);
        r.visible.area+=m.area;
        r.visible.x+=m.x;
        r.visible.y+=m.y;
    }
    require(r.visible.area<=r.raw.area+1e-9,"occluder created area");
    return r;
}

struct Pixel {
    vector<Fragment> solid, thin;
    Count points=0, depthTests=0;
    void add(const Scene& s,int id,P corner) {
        auto& t=s[id];
        Fragment f;
        bool keep=candidate(s,id,corner,f);
        unsigned bits=0;
        for (int i=0;i<4;i++) {
            double z;
            points++;
            if (hit(t,corner+samples[i],z)) bits |= 1u<<i;
        }
        require(keep || !bits,"conservative discovery missed a sample");
        if (!keep) return;
        f.bits=bits;
        (t.opaque?solid:thin).push_back(f);
    }
    void opaqueTest() {
        for (int i=0;i<4;i++) {
            P p=samples[i];
            int winner=-1;
            double depth=-1e30;
            auto wins=[&](const Fragment& f) {
                depthTests++;
                double z=f.depth(p);
                return z>depth || (z==depth && f.id>winner);
            };
            for (auto& f:solid) if ((f.bits>>i&1) && wins(f)) {
                winner=f.id;
                depth=f.depth(p);
            }
            for (auto& f:solid) if (winner==f.id) f.live|=1u<<i;
            for (auto& f:thin) if ((f.bits>>i&1) && wins(f)) f.live|=1u<<i;
        }
    }
};

Pixel gather(const Scene& s) {
    Pixel p;
    for (int i=0;i<int(s.size());i++) p.add(s,i,{});
    p.opaqueTest();
    return p;
}
Mass target(const Scene& s) {
    auto p=gather(s);
    if (p.thin.empty()) return {};
    return solve(p.thin.at(0),p.solid).visible;
}
} // namespace vis
