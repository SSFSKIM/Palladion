// Untimed primary-visibility experiment, not an engine raster contract.
#include "../2026-12-16-cinematic-shutter/region/scene.h"
#include <cstdint>

namespace {
using I = int64_t;
constexpr int T=8, S=256;
constexpr I Q=I{1}<<32, pixel=S*Q;
constexpr int xoff[]={96,224,32,160}; // 4x, order by increasing y
I down(I n,I d) { return n/d-(n%d<0); }
I up(I n,I d) { return -down(-n,d); }
int rowAt(int y) { return int(up(y-32,64)); }
int ordinate(int r) { return 32+64*r; }
struct Point { int x,y; double iz; };
struct Tri { Point p[3]; int material; };
I edge(Point a,Point b,int x,int y) {
    return I(b.x-a.x)*(y-a.y)-I(b.y-a.y)*(x-a.x);
}
I area(const Tri& f) { return edge(f.p[0],f.p[1],f.p[2].x,f.p[2].y); }
struct Case {
    string name;
    int height;
    bool washer,live;
    double clock,turn;
    bool returns=false;
};
using Poses=array<vector<Tri>,T>;
Poses project(const Case& c) {
    Poses poses;
    for(int i=0;i<T;++i) {
        double t=double(i)/T;
        Scene sc{c.washer,c.clock+(c.live?t:0)};
        double start=c.washer ? -55*rad+.05*(123+c.clock)/30 : -56*rad;
        double u=double(i)/(T-1);
        Camera cam(start+c.turn*(c.returns?4*u*(1-u):t));
        auto p=[&](V v) {
            V w=cam.project(v);
            auto x=lround(w.x*c.height*S/1080), y=lround(w.y*c.height*S/1080);
            assert(w.z>0 && x>=0 && x<=c.height*16/9*S && y>=0 && y<=c.height*S);
            return Point{int(x),int(y),w.z};
        };
        for(const auto& f:mesh(sc,sc.k<drop))
            poses[i].push_back({{p(f.a.p),p(f.b.p),p(f.c.p)},f.id});
    }
    return poses;
}
struct Span {
    int face,left,right;
    bool operator==(const Span&) const =default;
};
using Rows=vector<vector<Span>>;
using Batch=array<Rows,T>;
Batch blanks(int h) {
    Batch b;
    for(auto& rows:b) rows.resize(h*4);
    return b;
}
struct Work {
    I triangles=0,boxes=0,edges=0,endpoints=0,missing=0,groups=0,hulls=0;
    I singles=0,examined=0,uncertain=0,bypassed=0;
    // Illustrative endpoint-equivalents, not instructions. Setup sensitivity in notes.
    I cost(int setup) const {
        return edges*setup+singles+groups*T+hulls*(4*T+8)+examined*3+uncertain*T*2;
    }
};
// Independent reference: oriented integer half spaces with a top-left tie rule.
// Covers every lattice point in each instantaneous triangle box; no scan conversion.
void brute(Tri f,int face,Rows& out,Work& w) {
    if(!area(f)) return;
    if(area(f)<0) swap(f.p[1],f.p[2]);
    auto [a,b,c]=f.p;
    int x0=min({a.x,b.x,c.x}), x1=max({a.x,b.x,c.x});
    int y0=min({a.y,b.y,c.y}), y1=max({a.y,b.y,c.y});
    auto inside=[](Point a,Point b,int x,int y) {
        I e=edge(a,b,x,y);
        return e>0 || (e==0 && (b.y<a.y || (b.y==a.y && b.x>a.x)));
    };
    for(int r=rowAt(y0);ordinate(r)<=y1;++r) {
        int y=ordinate(r), phase=xoff[r%4];
        int l=-1,h=-1;
        for(int u=int(up(x0-phase,S));u*S+phase<=x1;++u) {
            int x=u*S+phase;
            ++w.boxes;
            if(inside(a,b,x,y) && inside(b,c,x,y) && inside(c,a,x,y)){
                if(l<0) l=u;
                else assert(u==h);
                h=u+1;
            }
        }
        if(l>=0) out[r].push_back({face,l,h});
    }
}
struct Hit {
    double iz;
    int face;
    bool operator==(const Hit&) const =default;
};
using Lane=vector<Hit>;
using Stripe=vector<Lane>;
void collect(Stripe& lanes,const vector<Span>& spans,const vector<Tri>& faces,int r) {
    for(auto& l:lanes) l.clear();
    for(auto [f,l,h]:spans) {
        auto [a,b,c]=faces[f].p;
        double d=area(faces[f]);
        for(int u=l;u<h;++u) {
            int x=u*S+xoff[r%4],y=ordinate(r);
            double iz=(a.iz*edge(b,c,x,y)+b.iz*edge(c,a,x,y)+c.iz*edge(a,b,x,y))/d;
            lanes[u].push_back({iz,f});
        }
    }
    for(auto& l:lanes) sort(l.begin(),l.end(),[](Hit a,Hit b) {
        return a.iz==b.iz ? a.face<b.face : a.iz>b.iz;
    });
}
int pick(const Lane& l,const vector<Tri>& p) { return l.empty()?0:p[l[0].face].material; }
// Analytic opaque variant of the disc's material 2; every other layer translucent.
size_t visible(const Lane& l,const vector<Tri>& p) {
    for(size_t i=0;i<l.size();++i) if(p[l[i].face].material==2) return i+1;
    return l.size();
}
struct Checks {
    I raw=0,accepted=0,multi=0,maxLayers=0,newlyExposed=0;
    I staleOrder=0,stalePicks=0,picks=0,movedDepth=0;
};
// Compare even the hidden suffix, then quantify the negative control: retaining
// the opening primitive list, and taking the last step instead of opening picks.
Checks check(const Case& c,const Poses& p,const Batch& gold,const Batch& trial) {
    Checks n;
    int width=c.height*16/9;
    Stripe opening(width),ref(width),test(width);
    for(int r=0;r<c.height*4;r++) for(int t=0;t<T;t++) {
        assert(gold[t][r]==trial[t][r]);
        collect(ref,gold[t][r],p[t],r);
        collect(test,trial[t][r],p[t],r);
        for(int x=0;x<width;x++) {
            const auto &a=ref[x], &b=test[x], &old=opening[x];
            assert(a==b);
            if(!t && !(r%4)) {
                ++n.picks;
                assert(pick(a,p[t])==pick(b,p[t]));
            }
            n.raw+=a.size();
            auto v=visible(a,p[t]);
            n.accepted+=v;
            n.maxLayers=max(n.maxLayers,I(v));
            n.multi+=v>1;
            if(!t) continue;
            if(t==T-1 && !(r%4)) n.stalePicks+=pick(old,p[0])!=pick(a,p[t]);
            auto o=visible(old,p[0]);
            bool same=o==v;
            for(size_t i=0;same && i<v;i++) same=a[i].face==old[i].face;
            if(!same) ++n.staleOrder;
            else if(v && a[0].iz!=old[0].iz) ++n.movedDepth;
            for(size_t i=0;i<v;i++) for(size_t j=o;j<old.size();j++)
                if(a[i].face==old[j].face) ++n.newlyExposed;
        }
        if(!t) opening.swap(ref);
    }
    assert(n.multi && n.staleOrder && n.movedDepth);
    if(c.returns) assert(gold[0]==gold[T-1] && n.stalePicks==0);
    else assert(n.stalePicks);
    return n;
}

// Integer DDA. Floor-rounded start and stride (units 2^-40 pixels) give the
// exact *ceilings* on this bounded lattice; see the denominator argument.
struct Walk {
    int first=0,end=0;
    bool right=false;
    I base=0,step=0;
    I at(int r) const { return base+step*(r-first); }
};
Walk walk(const Tri& f,int i,Work& w) {
    auto a=f.p[i], b=f.p[(i+1)%3];
    I winding=area(f);
    if(!winding || a.y==b.y) return {};
    bool right=(winding>0)==(b.y>a.y);
    if(a.y>b.y) swap(a,b);
    int first=rowAt(a.y),end=rowAt(b.y);
    if(first==end) return {};
    I dx=b.x-a.x,dy=b.y-a.y;
    ++w.edges;
    w.endpoints+=end-first;
    return {first,end,right,a.x*Q+down((ordinate(first)-a.y)*dx*Q,dy),
            down(64*dx*Q,dy)};
}
int crossX(I x,int r) { return int(up(x-xoff[r%4]*Q,pixel)); }
struct Tape {
    int origin=0;
    vector<array<int,2>> cuts;
    void reset(const Tri& f) {
        auto [a,b,c]=f.p;
        origin=rowAt(min({a.y,b.y,c.y}));
        int end=rowAt(max({a.y,b.y,c.y}));
        cuts.assign(area(f)?end-origin:0,{-1,-1});
    }
    void set(int r,bool right,int x) { cuts[r-origin][right]=x; }
    void emit(Rows& out,int face) const {
        for(int j=0;j<int(cuts.size());++j) {
            auto [l,h]=cuts[j];
            assert(l>=0 && l<=h);
            if(l<h) out[j+origin].push_back({face,l,h});
        }
    }
};
void fresh(Tape& dst,Walk e,int l,int h,Work& w) {
    if(h<=l) return;
    w.singles+=h-l;
    I x=e.at(l);
    for(int r=l;r<h;++r,x+=e.step) dst.set(r,e.right,crossX(x,r));
}
enum Mode { DDA, HULL, GATE };
using Tapes=array<Tape,T>;
using Walks=array<Walk,T>;
void together(Tapes& dst,const Walks& a,Mode mode,Work& w) {
    auto ordinary=[&] {
        for(int t=0;t<T;t++) fresh(dst[t],a[t],a[t].first,a[t].end,w);
    };
    ++w.groups;
    int lo=a[0].first,hi=a[0].end;
    for(auto e:a) {
        lo=max(lo,e.first);
        hi=min(hi,e.end);
    }
    if(hi-lo<2) return ordinary();
    ++w.hulls;
    I l0=a[0].at(lo),l1=a[0].at(hi-1),h0=l0,h1=l1;
    for(int t=1;t<T;t++) {
        I u=a[t].at(lo),v=a[t].at(hi-1);
        l0=min(l0,u); h0=max(h0,u);
        l1=min(l1,v); h1=max(h1,v);
    }
    // Optional cost heuristic only. A failed prediction cannot accept a sample.
    if(mode==GATE && (h0-l0)+(h1-l1)>pixel*3/4) {
        w.bypassed+=hi-lo;
        return ordinary();
    }
    for(int t=0;t<T;t++) {
        fresh(dst[t],a[t],a[t].first,lo,w);
        fresh(dst[t],a[t],hi,a[t].end,w);
    }
    I dl=down(l1-l0,hi-lo-1),dh=up(h1-h0,hi-lo-1);
    for(int r=lo;r<hi;r++,l0+=dl,h0+=dh) {
        ++w.examined;
        int u=crossX(l0,r),v=crossX(h0,r);
        if(u!=v) ++w.uncertain;
        for(int t=0;t<T;t++) {
            int x=u==v ? u : crossX(a[t].at(r),r);
            dst[t].set(r,a[t].right,x);
        }
    }
}
Batch raster(const Case& c,const Poses& poses,Mode mode,Work& w) {
    Batch b=blanks(c.height);
    Tapes tmp;
    bool match=true;
    for(const auto& p:poses) {
        w.triangles+=p.size();
        match&=p.size()==poses[0].size();
    }
    // No assumed topology correspondence across births/deaths. The baseline
    // and this fallback need just one step's crossings at a time.
    if(!match || mode==DDA) {
        if(mode!=DDA) w.missing=w.triangles;
        for(int t=0;t<T;t++) for(int j=0;j<int(poses[t].size());++j) {
            auto& f=poses[t][j];
            tmp[0].reset(f);
            for(int i=0;i<3;i++) {
                auto e=walk(f,i,w);
                fresh(tmp[0],e,e.first,e.end,w);
            }
            tmp[0].emit(b[t],j);
        }
    } else for(int j=0;j<int(poses[0].size());++j) {
        for(int t=0;t<T;t++) tmp[t].reset(poses[t][j]);
        for(int i=0;i<3;i++) {
            Walks a;
            for(int t=0;t<T;t++) a[t]=walk(poses[t][j],i,w);
            together(tmp,a,mode,w);
        }
        for(int t=0;t<T;t++) tmp[t].emit(b[t],j);
    }
    assert(w.singles+w.examined*T==w.endpoints);
    return b;
}
void ties() {
    // Opening square puts its top and left sides exactly on the first sample.
    // A diagonal crosses other lattice points. Include a reversed winding,
    // a double layer at equal depth and zero-area input.
    Case c{"ties",9,false,false,0,0};
    Poses p;
    Work w;
    auto gold=blanks(c.height);
    for(int t=0;t<T;t++) {
        Point a{96+t%2,32,1},b{a.x+4*S,32,1},d{a.x,32+4*S,1},e{b.x,d.y,1};
        p[t]={{{a,b,e},1},{{a,d,e},2},{{a,b,e},3},{{a,a,b},4}};
        for(int f=0;f<4;f++) brute(p[t][f],f,gold[t],w);
    }
    for(auto m:{DDA,HULL,GATE}) assert(raster(c,p,m,w)==gold);
    assert(gold[0][0].size()==2 && gold[0][0][0].left==0 && gold[0][0][0].right==4);
    assert(gold[0][16].empty() && gold[1][0][0].left==1);
    Stripe s(16);
    collect(s,gold[0][0],p[0],0);
    assert(s[0].size()==2 && s[0][0].face==0 && s[0][1].face==2);
    cout<<"seam and tie control passed\n";
}
void report(const Case& c) {
    Poses p=project(c);
    Batch gold=blanks(c.height);
    Work base;
    for(int t=0;t<T;t++) for(int j=0;j<int(p[t].size());++j)
        brute(p[t][j],j,gold[t],base);
    Batch dda=raster(c,p,DDA,base);
    assert(gold==dda);
    cout<<c.name<<" tris="<<base.triangles<<" bboxSamples="<<base.boxes
        <<" edges="<<base.edges<<" ddaEnds="<<base.endpoints<<" dda8="<<base.cost(8)<<'\n';
    for(Mode m:{HULL,GATE}) {
        Work w;
        auto trial=raster(c,p,m,w);
        assert(trial==gold && w.endpoints==base.endpoints && w.edges==base.edges);
        cout<<(m==GATE?" gate":" hull")<<" groups="<<w.groups<<" hulls="<<w.hulls
            <<" bypass="<<w.bypassed<<" singles="<<w.singles<<" tried="<<w.examined
            <<" shared="<<w.examined-w.uncertain<<" ambiguous="<<w.uncertain
            <<" topologyTris="<<w.missing<<" charged0="<<w.cost(0)<<" charged8="<<w.cost(8)<<'\n';
        if(m==GATE) {
            auto n=check(c,p,gold,trial);
            cout<<" exact hits="<<n.raw<<" visible="<<n.accepted<<" layered="<<n.multi
                <<" deepest="<<n.maxLayers<<" exposed="<<n.newlyExposed
                <<" picks="<<n.picks<<" redOrder="<<n.staleOrder
                <<" redPicks="<<n.stalePicks<<" sameOrderNewDepth="<<n.movedDepth<<endl;
            if(!c.washer) assert(n.newlyExposed);
        }
    }
}
} // namespace
int main() {
    ties();
    constexpr double orbit=.05/30;
    for(const auto& c:vector<Case>{
        {"disc-slow",1080,false,false,49,orbit/8},
        {"disc",1080,false,false,49,orbit},
        {"disc-fast",1080,false,false,49,16*orbit},
        {"disc-return",1080,false,false,49,orbit,true},
        {"washer",1080,true,false,150,orbit},
        {"washer-270",270,true,false,150,orbit},
        {"washer-live",1080,true,true,150,orbit},
        {"washer-drop",1080,true,true,327,orbit}
    }) report(c);
}
