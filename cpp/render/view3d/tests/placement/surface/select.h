#pragma once
#include "scene.h"
namespace ribbon {
// Cumulative light moments in the surface coordinate, not frame history.
struct Knot {double u,L,m0=0,m1=0,m2=0;};
struct Atlas {
    vector<Knot> knots;
    Build cost;
    double relative=0,absolute=0;
    int limit;
    double alpha2;
    bool discontinuous=false;
    // In a packed span the endpoint stores the left limit there.
    // Recover the other end from the conserved zeroth moment.
    double start(size_t end) const {
        auto& a=knots[end-1];
        auto& b=knots[end];
        if (!discontinuous) return a.L;
        return 2*(b.m0-a.m0)/(b.u-a.u)-b.L;
    }
    Atlas(int cap,double a2):limit(cap),alpha2(a2),discontinuous(true) {
        knots.reserve(cap+1);
    }
    double light(double p) {
        cost.lights++;
        double r=p*p,b=1+r,c=alpha2+r;
        return (.025/pi)*(.0096/std::sqrt(b)+.01*alpha2*b*b*std::sqrt(b)/(c*c*std::sqrt(1+alpha2*r)));
    }

    // Test an entire source interval against a single linear light chord.
    // The extrema of x/z on each positive-z source span are endpoints.
    bool fits(const Mesh& m,double l,double r,N a,N b) {
        ++cost.nodes;
        double pl=a.slope(),pr=b.slope(),low=std::min(pl,pr),high=std::max(pl,pr);
        double p=pl,z=a.z,residual=0,curve=0;
        auto sample=[&](double u,N n) {
            ++cost.spans;
            double q=n.slope();
            low=std::min(low,q); high=std::max(high,q);
            double prediction=std::lerp(pl,pr,(u-l)/(r-l));
            residual=std::max(residual,std::abs(q-prediction));
            // Exact rational-minus-linear interpolation residual contains
            // t(1-t)*(p-q)*(z-n.z)/lerp(z,n.z).
            curve=std::max(curve,.25*std::abs((p-q)*(z-n.z))/std::min(z,n.z));
            p=q; z=n.z;
        };
        for (int j=int(l*m.s.divisions)+1;j<r*m.s.divisions;++j)
            sample(double(j)/m.s.divisions,m.vertex[j]);
        sample(r,b);
        double M=std::max(std::abs(low),std::abs(high)), minP=std::max({0.,low,-high});
        double s=minP*minP,t=M*M,B=1+s,C=alpha2+s,E=1+alpha2*s;
        double k=.025/pi;
        double specMax=k*.01*alpha2*std::pow(1+t,2.5)/(C*C*std::sqrt(E));
        double lower=k*(.0096/std::sqrt(1+t)+.01*alpha2*B*B*std::sqrt(B)/
                        ((alpha2+t)*(alpha2+t)*std::sqrt(1+alpha2*t)));
        double g1=M*(5/B+4/C+alpha2/E);
        double g2=5/B+4/C+alpha2/E;
        double slope=specMax*g1+k*.0096*M/(B*std::sqrt(B));
        double curvature=specMax*(g1*g1+g2)+k*.0096*2/(B*std::sqrt(B));
        double error=slope*(residual+curve)+curvature*(pl-pr)*(pl-pr)/8;
        return error<=absolute+relative*lower;
    }

    bool refine(const Mesh& m,double l,double r,N a,N b,int depth) {
        if (int(knots.size())>limit) return false;
        if (!fits(m,l,r,a,b)) {
            if (!depth) return false;
            double v=.5*(l+r);
            auto mid=m.at(v);
            return refine(m,l,v,a,mid,depth-1) && refine(m,v,r,mid,b,depth-1);
        }
        auto start=knots.back();
        Knot end{r,light(b.slope()),start.m0,start.m1,start.m2};
        // Simpson is exact for the product of a linear interpolant with u^0..u^2.
        for (int i=0;i<3;i++) {
            double q=.5*i,u=std::lerp(l,r,q);
            double w=(r-l)/6*(i==1?4:1)*std::lerp(start.L,end.L,q);
            end.m0+=w; end.m1+=w*u; end.m2+=w*u*u;
        }
        knots.push_back(end);
        return true;
    }

    explicit Atlas(const Mesh& m,int cap,double scale=1):limit(cap),alpha2(std::pow(m.s.rough,4)) {
        // Restart the complete surface at one relaxed tolerance. On a
        // second refusal no prefix can be read, even for the opening frame.
        knots.reserve(limit+1);
        for (double factor:{scale,scale*8}) {
            cost.attempts++;
            relative=.005*factor; absolute=.000001*factor;
            knots.clear();
            knots.push_back({0,light(m.vertex.front().slope())});
            if (refine(m,0,1,m.vertex.front(),m.vertex.back(),24)) return;
        }
        knots.clear();
    }
    double value(double u) const {
        require(!knots.empty(),"declined atlas");
        auto j=std::lower_bound(knots.begin()+1,knots.end(),u,[](Knot k,double v){return k.u<v;});
        auto a=*(j-1);
        return std::lerp(start(size_t(j-knots.begin())),j->L,(u-a.u)/(j->u-a.u));
    }
};
} // namespace ribbon
