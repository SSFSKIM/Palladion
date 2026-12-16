#pragma once
#include "../footprint/estimate.h"

namespace sweep {
using P=fp::P<double>;
using V=fp::N<double>;
using fp::Film;
using fp::pi;
using fp::require;
constexpr double E=.25;
constexpr int W=8,H=4,frames=12;
constexpr double eps=1e-5;
struct Shot {
    const char* name;
    double a,b,rough;      // slope gradients, roughness
    P from,delta;          // half-vector peak centre, displacement per frame
    double edge,travel;    // x left of this moving edge is occluded
    double ripple=0;
    P centre(double t) const {return from+delta*t;}
    double wall(double t) const {return edge+travel*t;}
    P slope(P p) const {return {a*(p.x-W*.5),b*(p.y-H*.5)};}
    double alpha() const {return rough*rough;}
};
V unit(V v) {return v*(1/std::sqrt(v.norm2()));}
V asVec(P p) {return {p.x,p.y,1};}
struct Light {
    V h,l;
    double fresnel;
    explicit Light(P k):h(unit(asVec(k))),l(h*(2*h.z)+V{0,0,-1}),
                        fresnel(.04+.96*std::pow(1-h.z,5)) {}
};

// Geometric plane with a regular projected normal grid. Actual
// barycentric interpolation of UNIT vertex normals; the test does not
// feed exact per-point slopes to the point or quadrature controls.
struct Grid {
    Shot s;
    int subdiv;
    std::vector<V> n;
    explicit Grid(Shot shot,int divisions):s(shot),subdiv(divisions) {
        for (int j=0;j<=H*subdiv;j++) for (int i=0;i<=W*subdiv;i++) {
            P p{double(i)/subdiv,double(j)/subdiv};
            auto k=s.slope(p);
            k.x+=s.ripple*std::sin(3*pi*p.x)*std::sin(pi*p.y/2);
            n.push_back(unit(asVec(k)));
        }
    }
    V vertex(int i,int j) const {return n[j*(W*subdiv+1)+i];}
    V normal(P p) const {
        double x=p.x*subdiv,y=p.y*subdiv;
        int i=std::min(int(x),W*subdiv-1), j=std::min(int(y),H*subdiv-1);
        x-=i; y-=j;
        V d=x>y?vertex(i+1,j):vertex(i,j+1);
        return unit(vertex(i,j)*(1-std::max(x,y))+d*std::abs(x-y)+vertex(i+1,j+1)*std::min(x,y));
    }
};

struct Parts {double diffuse=0,spec=0;};
Parts point(const Grid& g,const Light& light,P pixel) {
    V n=g.normal(pixel);
    double nl=n.dot(light.l);
    if (nl<=0) return {};
    double nv=n.z,nh=std::clamp(n.dot(light.h),0.,1.);
    double a2=std::pow(g.s.rough,4),f=1+(a2-1)*nh*nh;
    double d=a2/(pi*f*f);
    double vis=.5/(nl*std::sqrt(nv*nv*(1-a2)+a2)+nv*std::sqrt(nl*nl*(1-a2)+a2));
    return {E*nl*.01*(1-light.fresnel)/pi,E*nl*vis*d*light.fresnel};
}
struct Truth {
    double area=0,spec=0,diffuse=0;
    Film film() const {return {area,spec+diffuse};}
};
// Independent composite Gauss-Legendre quadrature. Spatial breaks
// around the ideal peak are an efficiency aid, not clipping to a lobe.
// Always cover the whole visible rectangle at every time.
template<class Fn>
void gauss(double a,double b,bool fine,Fn fn) {
    static constexpr double x4[]={.3399810435848563,.8611363115940526};
    static constexpr double w4[]={.6521451548625461,.3478548451374538};
    static constexpr double x8[]={.1834346424956498,.525532409916329,.7966664774136267,.9602898564975363};
    static constexpr double w8[]={.362683783378362,.3137066458778873,.2223810344533745,.1012285362903763};
    double r=(b-a)/2,c=(a+b)/2;
    for (int i=0;i<(fine?4:2);++i) {
        double x=(fine?x8[i]:x4[i])*r,w=(fine?w8[i]:w4[i])*r;
        fn(c-x,w);
        fn(c+x,w);
    }
}
template<class Fn>
void axis(double a,double b,double c,double spread,bool fine,Fn fn) {
    double last=a;
    for (double d:{-64.,-16.,-4.,-1.,0.,1.,4.,16.,64.}) {
        double cut=c+d*spread;
        if (cut>last && cut<b) {gauss(last,cut,fine,fn);last=cut;}
    }
    gauss(last,b,fine,fn);
}
Truth integrate(const Grid& g,int f,int x,int y,int panels,bool fine,bool refine=false) {
    auto& s=g.s;
    Truth r;
    for (int k=0;k<panels;k++) gauss(double(k)/panels,double(k+1)/panels,false,[&](double t,double wt) {
        double time=f+.5*t;
        double l=std::max(double(x),s.wall(time));
        if (l>=x+1) return;
        P centre=s.centre(time);
        Light light(s.slope(centre));
        r.area+=wt*(x+1-l);
        auto spatial=[&](double lo,double hi,double c,double width,auto fn) {
            if (!refine) {axis(lo,hi,c,width,fine,fn);return;}
            // Interleave twice as many breaks, still integrating the
            // far field to each clipped pixel edge.
            double last=lo;
            for (double z:{-128.,-64.,-32.,-16.,-8.,-4.,-2.,-1.,-.5,0.,.5,1.,2.,4.,8.,16.,32.,64.,128.}) {
                double b=c+z*width;
                if (b>last && b<hi) {gauss(last,b,fine,fn);last=b;}
            }
            gauss(last,hi,fine,fn);
        };
        spatial(y,y+1,centre.y,s.alpha()/s.b,[&](double j,double wj){
            auto sample=[&](double i,double wi) {
                auto p=point(g,light,{i,j});
                r.diffuse+=p.diffuse*wi*wj*wt;
                r.spec+=p.spec*wi*wj*wt;
            };
            if (s.ripple==0) {
                spatial(l,x+1,centre.x,s.alpha()/s.a,sample);
                return;
            }
            // The bent control need not peak near the fitted centre.
            // Cover every cell and its triangle diagonal at this y.
            double offset=j-std::floor(j*g.subdiv)/g.subdiv;
            for (int z=x*g.subdiv;z<(x+1)*g.subdiv;z++) {
                double a=double(z)/g.subdiv;
                for (double b:{a+offset,double(z+1)/g.subdiv}) {
                    if (b>std::max(a,l)) {
                        double begin=std::max(a,l);
                        if (refine) {
                            gauss(begin,.5*(begin+b),true,sample);
                            gauss(.5*(begin+b),b,true,sample);
                        } else gauss(begin,b,true,sample);
                    }
                    a=b;
                }
            }
        });
    });
    return r;
}

Film baseline(const Grid& g,int f,int x,int y) {
    Film out;
    for (int i=0;i<8;i++) {
        double t=f+i/16.;
        Light light(g.s.slope(g.s.centre(t)));
        for (P p:std::array<P,4>{{{.375,.125},{.875,.375},{.125,.625},{.625,.875}}}) {
            p=p+P{double(x),double(y)};
            if (p.x<g.s.wall(t)) continue;
            auto q=point(g,light,p);
            out.area+=1./32;out.energy+=(q.diffuse+q.spec)/32;
        }
    }
    return out;
}
}
