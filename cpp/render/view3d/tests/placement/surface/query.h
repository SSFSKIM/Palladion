#pragma once
#include "select.h"
namespace ribbon {
struct P {
    double y,t;
    P operator-(P b) const {return {y-b.y,t-b.t};}
    P operator+(P b) const {return {y+b.y,t+b.t};}
    P operator*(double k) const {return {y*k,t*k};}
};
struct Plane {
    double c,k=0,v=0;
    double operator()(P p) const {return c+k*p.y+v*p.t;}
    Plane operator-(Plane b) const {return {c-b.c,k-b.k,v-b.v};}
};
using Poly=vector<P>;
void restrictTo(Poly& p,Plane h,Work& w,bool equality=true) {
    if (p.empty()) return;
    w.planes++;
    if (h.k==0 && h.v==0) {
        if (h.c<0 || (h.c==0 && !equality)) p.clear();
        return;
    }
    P a=p.back();
    Poly next;
    for (P b:p) {
        double x=h(a),y=h(b);
        if ((x>0 && y<0) || (x<0 && y>0)) next.push_back(a+(b-a)*(x/(x-y)));
        if (y>=0) next.push_back(b);
        a=b;
    }
    p.swap(next);
}

struct Integral {
    const Atlas& atlas;
    Work& w;
    struct At { Knot f; size_t end; };
    At read(double u) const {
        auto& k=atlas.knots;
        u=std::clamp(u,0.,1.);
        if (u==0 || u==1) return u==0 ? At{k.front(),1}:At{k.back(),k.size()-1};
        auto it=std::lower_bound(k.begin()+1,k.end(),u,[&](const Knot& a,double x){
            w.comparisons++; return a.u<x;
        });
        ++w.loads;
        Knot a=it[-1];
        a.L=atlas.start(size_t(it-k.begin()));
        double h=u-a.u,slope=(it->L-a.L)/(it->u-a.u);
        double light=a.L+h*slope;
        double a0=h*(a.L+light)/2, a1=h*h*(a.L+2*light)/6, a2=h*h*h*(a.L+3*light)/12;
        return {{u,light,a.m0+a0,a.m1+a.u*a0+a1,a.m2+a.u*a.u*a0+2*a.u*a1+a2},size_t(it-k.begin())};
    }
    // Integral of light times (u-pivot)^2. Very close endpoints
    // lose digits when subtracting prefixes: integrate locally then.
    double ramp(At a,At b,double pivot) const {
        double l=a.f.u,r=b.f.u;
        if (r-l>1e-4)
            return b.f.m2-a.f.m2-2*pivot*(b.f.m1-a.f.m1)+pivot*pivot*(b.f.m0-a.f.m0);
        double sum=0;
        for (size_t j=a.end;j<=b.end;++j) {
            auto q=atlas.knots[j];
            if (q.u<=l) continue;
            if (l==atlas.knots[j-1].u) a.f.L=atlas.start(j);
            if (q.u>=r) q=b.f;
            ++w.local;
            double x=l-pivot,y=q.u-pivot;
            sum+=(q.u-l)/6*(x*x*a.f.L+.5*(x+y)*(x+y)*(a.f.L+q.L)+y*y*q.L);
            l=q.u; a.f=q;
            if (l>=r) break;
        }
        return sum;
    }
    // The area fraction of a triangle above level u of an affine
    // plane is one minus a quadratic ramp, then a quadratic ramp.
    double average(Plane h,P p,P q,P r) const {
        array<double,3> v={h(p),h(q),h(r)};
        std::sort(v.begin(),v.end());
        At b=read(v[1]);
        double l=std::clamp(v[0],0.,1.),m=b.f.u,u=std::clamp(v[2],0.,1.);
        double sum=b.f.m0;
        if (l<m) sum-=ramp(read(l),b,l)/((u-l)*(m-l));
        if (m<u) sum+=ramp(b,read(u),u)/((u-l)*(u-m));
        return sum;
    }
};

Film expose(const Atlas& a,Motion m,double x,Work& w) {
    require(!a.knots.empty(),"refused surface must use full fallback");
    // Split (row, time) into cells with one active lower and upper
    // surface coordinate. This encodes opacity BEFORE lighting integration.
    double d=m.width;
    Plane edge{(x-m.base)/d,-m.shear/d,-m.speed/d};
    Plane wall{(m.cut-m.base)/d,(m.tilt-m.shear)/d,(m.travel-m.speed)/d};
    Plane lows[]={{0},edge,wall}, highs[]={{1},{edge.c+1/d,edge.k,edge.v}};
    Integral f{a,w};
    Film out;
    for (int i=0;i<3;i++) for (int j=0;j<2;j++) {
        auto lo=lows[i],hi=highs[j];
        Poly p{{0,0},{1,0},{1,1},{0,1}};
        restrictTo(p,hi-lo,w);
        for (int k=0;k<3;k++) if (k!=i) restrictTo(p,lo-lows[k],w,i<k);
        restrictTo(p,highs[1-j]-hi,w,j==0);
        if (p.size()<3) continue;
        ++w.cells;
        require(p.size()<=8,"convex clip bound");
        for (size_t k=2;k<p.size();++k) {
            auto b=p[k-1],c=p[k],u=b-p[0],v=c-p[0];
            double area=.5*(u.y*v.t-v.y*u.t);
            if (area<=0) continue;
            ++w.fans;
            out.area+=area*d*(hi-lo)((p[0]+b+c)*(1./3));
            out.energy+=area*d*(f.average(hi,p[0],b,c)-f.average(lo,p[0],b,c));
        }
    }
    return out;
}
} // namespace ribbon
