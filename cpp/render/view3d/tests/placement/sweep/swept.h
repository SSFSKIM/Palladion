#pragma once
#include "model.h"
namespace sweep {
struct Range { double low,high; };
struct Cost {
    int boxes=0,cold=0,hot=0,blend=0,area=0,light=0,faces=0,edges=0,angle=0,invalid=0;
};
double norm(P p) {return std::sqrt(p.dot(p));}
using Quad=std::array<P,4>;

// The lobe moves, but its metric here is held for one interval.
struct Kernel {
    V base,dx,dy;
    double xx,xy,yy,det,c;
    P o;
    Cost& w;

    P solve(P b) const {
        return {(yy*b.x-xy*b.y)/det,(xx*b.y-xy*b.x)/det};
    }
    V g(P p) const {return base+dx*p.x+dy*p.y;}
    Kernel(const Shot& s,P k,const Light& l,Cost& counter):w(counter) {
        auto project=[&](V n){return n+l.h*((s.alpha()-1)*l.h.dot(n));};
        base=asVec(k)*s.alpha();
        dx=project({s.a,0,0});dy=project({0,s.b,0});
        xx=dx.norm2();xy=dx.dot(dy);yy=dy.norm2();det=dx.cross(dy).norm2();
        o=solve({-dx.dot(base),-dy.dot(base)});
        c=g(o).norm2();
    }
    // Signed integral of (constant + grad.r) / Q². A nearly constant
    // edge takes the collinear limit. No temporal sampling inside.
    double face(const Quad& q,double constant,P grad) const {
        double sum=0;
        P flux{};
        ++w.faces;
        for (int j=0;j<4;j++) {
            P a=q[j],b=q[(j+1)%4],e=b-a;
            V u=g(a),v=g(b);
            double d=u.dot(v),n=std::sqrt(u.cross(v).norm2()),L;
            ++w.edges;
            if (n<1e-6*d) L=1/d;
            else {L=std::atan2(n,d)/n;++w.angle;}
            sum+=(a-o).det(b-o)*L;
            flux=flux+P{e.y,-e.x}*L;
        }
        return (constant+grad.dot(o))*sum/(2*c)-.5*grad.dot(solve(flux));
    }
    double swept(const Quad& start,const Quad& end) const {
        double mass=face(end,1,{});
        for (int j=0;j<4;j++) {
            int k=(j+1)%4;
            P a=start[j],e=start[k]-a;
            // Opposite sides are parallel. Use the longer one; the
            // starting side can collapse completely at disocclusion.
            P after=end[k]-end[j];
            if (after.dot(after)>e.dot(e)) e=after;
            double span=e.det(end[j]-a);
            if (std::abs(span)<1e-12) continue;
            P gradient=P{-e.y,e.x}*(1/span);
            mass+=face({a,start[k],end[k],end[j]},-gradient.dot(a),gradient);
        }
        return mass;
    }
};

struct Plan {
    const Grid& g;
    const Shot& s;
    double residual=0;
    int scans=0;
    bool accepted=true;

    explicit Plan(const Grid& mesh):g(mesh),s(mesh.s) {
        // Certificate from all source cells. Each one consists of two
        // triangles. Use the advertised plane only after validation.
        for (int y=0;y<H*g.subdiv;++y) for (int x=0;x<W*g.subdiv;++x) {
            ++scans;
            double zmin=1,zmax=0,err=0;
            P low{1e9,1e9},high{-1e9,-1e9};
            for (int j:{y,y+1}) for (int i:{x,x+1}) {
                auto v=g.vertex(i,j);
                require(v.z>0,"invalid chart");
                P p{v.x/v.z,v.y/v.z};
                zmin=std::min(zmin,v.z);zmax=std::max(zmax,v.z);
                low={std::min(low.x,p.x),std::min(low.y,p.y)};
                high={std::max(high.x,p.x),std::max(high.y,p.y)};
                err=std::max(err,norm(p-s.slope({double(i)/g.subdiv,double(j)/g.subdiv})));
            }
            residual=std::max(residual,err+norm(high-low)*(zmax-zmin)/(4*zmin));
        }
        accepted=residual<=.02*s.alpha();
    }

    Range bound(int f,int x,int y) const {
        P k=s.slope(s.centre(f)),j=s.slope(s.centre(f+.5));
        P a=s.slope({double(x),double(y)})-P{residual,residual};
        P b=s.slope({x+1.,y+1.})+P{residual,residual};
        auto axis=[](double lo,double hi,double p,double q) {
            double l=lo-std::max(p,q),h=hi-std::min(p,q);
            return Range{std::max({0.,l,-h}),std::max(std::abs(l),std::abs(h))};
        };
        auto u=axis(a.x,b.x,k.x,j.x),v=axis(a.y,b.y,k.y,j.y);
        auto sq=[](double t){return t*t;};
        double R=std::hypot(std::max(std::abs(a.x),std::abs(b.x)),std::max(std::abs(a.y),std::abs(b.y)));
        double K=std::max(norm(k),norm(j)), nz=1/std::sqrt(1+R*R);
        double a2=sq(s.alpha());
        auto D=[&](double sin2){return a2/(pi*sq(a2+(1-a2)*std::min(1.,sin2)));};
        double F=.04+.96*std::pow(1-1/std::sqrt(1+K*K),5);
        double nl=std::max(0.,(1-K*K-2*K*R)*nz/(1+K*K));
        double big=D((sq(u.low)+sq(v.low))/((1+R*R)*(1+K*K)));
        double small=D(sq(u.high)+sq(v.high));
        return {.01*E*nl*small,E*F*big/(4*nz)};
    }

    Film piece(int x,int y,double t0,double t1,double strength,Range limits,Cost& w) const {
        double xmax=x+1;
        // Times are split at both wall crossings. A closed interval
        // is empty throughout, even if its endpoint rounds inside.
        if (s.wall(.5*(t0+t1))>=xmax) return {};
        double a=std::clamp(xmax-s.wall(t0),0.,1.),b=std::clamp(xmax-s.wall(t1),0.,1.);
        if (a+b==0) return {};
        ++w.area;
        double area=.5*(a+b), mid=t0+(t1-t0)*(a+2*b)/(3*(a+b));
        P centre{xmax-(a*a+a*b+b*b)/(3*(a+b)),y+.5};
        P k=s.slope(s.centre(mid));
        Light light(k);
        auto smith=[&](V n) {
            double nl=n.dot(light.l),nv=n.z,alpha2=s.alpha()*s.alpha();
            if (nl<=0) return 0.;
            return E*light.fresnel*nl*.5/
                (nl*std::sqrt(nv*nv*(1-alpha2)+alpha2)+nv*std::sqrt(nl*nl*(1-alpha2)+alpha2));
        };
        V nc=unit(asVec(s.slope(centre)));
        double diffuse=E*(1-light.fresnel)*.01/pi*std::max(0.,nc.dot(light.l));
        double alpha2=s.alpha()*s.alpha();
        double d=1-(1-alpha2)*std::pow(std::max(0.,nc.dot(light.h)),2);
        double cheap=smith(nc)*alpha2/(pi*d*d),spec=cheap;
        ++w.light;
        if (strength>0) {
            auto rect=[&](double t,double width)->Quad {
                P q=s.centre(t);
                double l=xmax-width-q.x,r=xmax-q.x,h=y-q.y;
                return {{{l,h},{r,h},{r,h+1},{l,h+1}}};
            };
            auto first=rect(t0,a),last=rect(t1,b);
            auto nearest=[](double lo,double hi){return std::clamp(0.,lo,hi);};
            P at{nearest(std::min(first[0].x,last[0].x),std::max(first[1].x,last[1].x)),
                 nearest(std::min(first[0].y,last[0].y),std::max(first[2].y,last[2].y))};
            V n=asVec(k+P{s.a*at.x,s.b*at.y});
            ++w.light;
            Kernel kernel(s,k,light,w);
            double mass=kernel.swept(first,last);
            double hot=mass*smith(unit(n))*alpha2*n.norm2()*n.norm2()/(pi*area);
            if (mass<0 || !std::isfinite(hot)) {++w.invalid;hot=cheap;}
            spec=std::lerp(cheap,hot,strength);
        }
        return {area,area*(diffuse+std::clamp(spec,limits.low,limits.high))};
    }

    Film evaluate(int f,int x,int y,int steps,Cost& w,bool select) const {
        if (!accepted) return baseline(g,f,x,y);
        if (std::min(s.wall(f),s.wall(f+.5))>=x+1) return {};
        auto limits=bound(f,x,y);++w.boxes;
        double r=select?std::clamp(((limits.high-limits.low)/eps-1)/3,0.,1.):1.;
        if (r==0) ++w.cold; else if (r==1) ++w.hot; else ++w.blend;
        Film sum;
        for (int j=0;j<steps;j++) {
            double u=f+.5*j/steps,v=f+.5*(j+1)/steps;
            double cut[4]={u,v};
            int n=2;
            if (s.travel!=0) for (int edge:{x,x+1}) {
                double t=(edge-s.edge)/s.travel;
                if (t>u && t<v) cut[n++]=t;
            }
            std::sort(cut,cut+n);
            for (int i=1;i<n;++i) {
                auto q=piece(x,y,cut[i-1],cut[i],r,limits,w);
                double share=2*(cut[i]-cut[i-1]);
                sum.area+=q.area*share;
                sum.energy+=q.energy*share;
            }
        }
        return sum;
    }
};
} // namespace sweep
