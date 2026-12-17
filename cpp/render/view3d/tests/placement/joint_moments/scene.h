#pragma once
constexpr int W=24,H=16,N=W*H;
Poly oval(Pt centre,double r,double h) {
    Poly p;
    for(int i=0;i<64;i++) {
        double a=i*2*numbers::pi/64;
        p.push_back(centre+Pt{cos(a)*r,sin(a)*h});
    }
    return p;
}
struct Bounds {double x,y,r,b;};
Bounds polygonBounds(const Poly& p) {
    Bounds q{1e9,1e9,-1e9,-1e9};
    for(auto v:p) {
        q.x=min(q.x,v.x);q.y=min(q.y,v.y);
        q.r=max(q.r,v.x);q.b=max(q.b,v.y);
    }
    return q;
}
struct Scene {
    Poly outer,inner;
    array<vector<Edge>,H> rows;
    array<bool,N> edge{};
    array<vector<int>,N> bins;
    vector<Poly> front;
    double phase,gap;
    I rowRefs=0,edgeMarks=0,triRefs=0;
    // Equal-size projected panels at 3-pixel pitch. The competing
    // plane cuts inside both triangles; larger reversed Z wins.
    Scene(double t,double slit,Cost& setup):phase(.03125-t/4),gap(slit) {
        Pt c{5.875+t/8,8.125+.625*sin(2*numbers::pi*t/24)};
        outer=oval(c,4.625,6);
        inner=oval(c,3.75,5.125);
        auto bin=[&](Bounds b,auto fn){
            int x0=max(0,int(floor(b.x))),x1=min(W,int(ceil(b.r)));
            int y0=max(0,int(floor(b.y))),y1=min(H,int(ceil(b.b)));
            for(int y=y0;y<y1;y++) for(int x=x0;x<x1;x++) fn(y*W+x);
        };
        for(int sign:{1,-1}) {
            const Poly& poly=sign==1?outer:inner;
            for(auto e:contour(poly,sign)) {
                for(int y=int(floor(e.a.y));y<ceil(e.b.y);y++) if(y>=0 && y<H) {
                    rows[y].push_back(e);++rowRefs;
                }
            }
            // Horizontal boundaries also matter for selection.
            for(size_t i=0;i<poly.size();i++) {
                auto b=polygonBounds({poly[i],poly[(i+1)%poly.size()]});
                bin(b,[&](int k){edge[k]=true;++edgeMarks;});
            }
        }
        phase-=3*floor(phase/3);
        for(int j=-1;j<=7;j++) {
            double l=phase+3*j;
            auto p=box(l,0,1.875,H);
            for(auto tri:{Poly{p[0],p[1],p[2]},Poly{p[0],p[2],p[3]}}) {
                // z_panel - z_wall is proportional to l+gap-x.
                auto piece=clip(tri,[&](Pt a){return l+gap-a.x;},setup);
                int index=front.size();
                front.push_back(piece);
                bin(polygonBounds(piece),[&](int k){bins[k].push_back(index);++triRefs;});
            }
        }
    }
    bool lit(double x) const {
        double u=x-phase;
        return u-3*floor(u/3)<gap;
    }
    bool covered(Pt q) const {
        int n=0;
        for(auto [a,b,s]:rows[int(q.y)])
            if(a.y<=q.y && q.y<b.y && cross(q-a,b-a)>=0) n+=s;
        return n!=0;
    }
};
// Unbinned control: no signed edge accumulation and no triangle
// subdivision. Intersect the two convex contours and a full strip
// directly as polygons, removing the hole by subtraction.
Poly intersect(Poly p,const Poly& bound,Cost& c) {
    Pt last=bound.back();
    for(auto b:bound) {
        if(p.empty()) break;
        p=clip(p,[&](Pt a){return cross(b-last,a-last);},c);
        last=b;
    }
    return p;
}
Joint reference(const Scene& s,Poly p,Pt o,double alpha,Cost& c) {
    M full=moment(p,o);
    M ink=moment(intersect(p,s.outer,c),o)-moment(intersect(p,s.inner,c),o);
    return {full,full-ink*alpha};
}
Poly band(const Scene& s,Pt o) {
    double l=s.phase+3*floor((o.x-s.phase)/3);
    if(l+s.gap<=o.x) l+=3;
    double a=max(l,o.x),b=min(l+s.gap,o.x+1);
    return a<b?box(a,o.y,b-a):Poly{};
}
