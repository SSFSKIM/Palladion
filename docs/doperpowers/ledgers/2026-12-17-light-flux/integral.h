#pragma once
#include <optional>
#include "profile.h"

double norm(V a){return sqrt(length2(a)/3);}
V mirror(const Site& s) {return s.p-s.view*(H/s.view.z)+V{0,0,2*H};}

// Exact boundary flux for 1/(1+|A(l-o)|²)². For specular A is the
// differential of the half-vector slope at the mirror, divided by alpha.
// The visible trapezoid need not contain the peak. Sum original-area
// cross products: the change of area cancels the transformed determinant.
V squash(V a,V v) {return a-v*dot(a,v);}
double kernel(Trap r,V o,double width,V v,bool broken=false) {
    array<V,4> q{{{r.a,r.la,0},{r.b,r.lb,0},{r.b,r.hb,0},{r.a,r.ha,0}}};
    o.z=0;v.z=0;
    auto map=[&](V p){return squash(p-o,v)/width+V{0,0,1};};
    double total=0;
    for(int i=0;i<4;i++){
        V a=q[i],b=q[(i+1)%4],u=map(a),w=map(b);
        double sine=sqrt(length2(cross(u,w))),cosine=dot(u,w);
        double f=sine<1e-18?1/cosine:atan2(sine,cosine)/sine;
        total+=cross(a-o,b-o).z*f;
    }
    return broken?total:total*.5;
}
struct Approx {
    V o,p,v,diff,spec;
    double width;
    Approx(const Site& s):o(mirror(s)),p(s.p),v(s.view),
        diff(s.base*(12*.96/(numbers::pi*H*H))),width(2*s.alpha*H) {
        V viewPlane{v.x,v.y,0};
        // Match the GGX peak, not the combined shading at the peak.
        double f=.04+.96*pow(1-v.z,5);
        spec=s.density(o-p)-s.base*(12*(1-f)/numbers::pi*sq(H/length2(o-p)));
        v=viewPlane;
    }
    V eval(V l) const {
        V a=l-p;a.z=0;
        return diff/sq(1+length2(a)/sq(H))+spec/sq(1+length2(squash(l-o,v))/sq(width));
    }
};
V proxy(const vector<Trap>& t,const Site& s,Meter& m) {
    if(t.empty())return {};
    Approx a(s);++m.brdf;
    V result;
    for(auto r:t) {
        result=result+a.diff*kernel(r,a.p,H,{})+a.spec*kernel(r,a.o,a.width,a.v);
        m.angles+=8;
    }
    return result;
}

// Truncated radial guide of ffc193911, here on the square without strips.
struct Cdf {
    double center,w;
    double f(double x) const {
        double d=x-center;
        return .5+.5*d/sqrt(d*d+w*w);
    }
    double inverse(double u) const {
        u=f(-R)+u*(f(R)-f(-R));
        return center+w*(u-.5)/sqrt(u*(1-u));
    }
    double pdf(double x) const {
        double t=sq(x-center)+sq(w);
        return .5*sq(w)/(t*sqrt(t)*(f(R)-f(-R)));
    }
};
struct NoScreen {bool operator()(V)const{return false;}};
template<class Screen=NoScreen>
V sample(const Mesh& world,const Site& s,const vector<Trap>* visible,int n,
         unsigned seed,Meter& m,bool residual,Screen blocked={}) {
    if(visible&&visible->empty())return {};
    V result,peak=mirror(s);
    Cdf x{peak.x,2*s.alpha*H};
    auto cond=[&](double u){return Cdf{peak.y,numbers::pi/4*hypot(x.w,u-peak.x)};};
    // Only residual estimates require a proxy. Charge setup again here.
    optional<Approx> fit;
    if(residual){fit.emplace(s);++m.brdf;}
    n/=2;
    for(int j=0;j<2;j++) {
        auto sx=mix(seed+2*j),sy=mix(seed+2*j+1);
        for(int i=0;i<n;i++) {
            double u=scramble(i,n,sx),v=scramble(reverseBits(i,n),n,sy);
            double a=j?x.inverse(u):R*(2*u-1);
            Cdf y=cond(a);
            V l{a,j?y.inverse(v):R*(2*v-1),H};
            if(blocked(l))continue;
            if(visible) {
                bool hit=false;
                for(auto& r:*visible){++m.lookups;if(r.inside(l)){hit=true;break;}}
                if(!hit) continue;
            } else if(world.blocked(s.p,l-s.p,m.ray))continue;
            ++m.brdf;
            double pdf=1/sq(2*R)+x.pdf(a)*y.pdf(l.y);
            V rgb=s.density(l-s.p);
            if(fit)rgb=rgb-fit->eval(l);
            result=result+rgb/(n*pdf);
        }
    }
    return result;
}

// Oracle: original triangle pencil vs BVH. Resolve each y interval with
// composite Gauss-Legendre, x by dense midpoint (no silhouette events).
V reference(const Mesh& world,const Site& s,int n) {
    V result;
    Cost discard;
    vector<Span> cuts;
    constexpr double node[]={.1834346424956498,.525532409916329,.7966664774136267,.9602898564975363};
    constexpr double weight[]={.362683783378362,.3137066458778873,.2223810344533745,.1012285362903763};
    int axis=(n==512||n==4096); // coarse check cuts along the other axis
    for(int i=0;i<n;i++) {
        double x=R*(2*(i+.5)/n-1);
        cuts.clear();
        world.slice(s.p,axis,x,cuts,discard);
        sort(cuts.begin(),cuts.end());
        double cursor=-R;
        auto add=[&](double y){
            if(y<=cursor)return;
            int parts=max(1,int(ceil((y-cursor)/((n==512?2.5:1.25)*s.alpha*H))));
            double h=(y-cursor)/(2*parts);
            for(int j=0;j<parts;j++) for(int k=0;k<4;k++) for(int sign:{-1,1}) {
                V l{x,cursor+h*(2*j+1+sign*node[k]),H};
                if(axis)swap(l.x,l.y);
                result=result+s.density(l-s.p)*(h*weight[k]);
            }
        };
        for(auto [a,b]:cuts){add(a);cursor=max(cursor,b);}
        add(R);
    }
    return result*(2*R/n);
}
