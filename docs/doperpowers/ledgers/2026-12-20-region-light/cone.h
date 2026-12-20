// Local to the experiment, included after the original boundary control.
#pragma once
#include "../2026-12-17-relight-bounds/range.h"
namespace relight {
using namespace barlight;
enum Mode { Stock, Satin, Park, Sweep, Bevel, Modes };
constexpr const char* names[Modes]={"stock","satin","park","sweep","bevel"};
constexpr int anchor=4;
constexpr double edge=double(float(.02)),height=double(float(.04));
constexpr double offset=.05,speed=.375;
constexpr V up{0,0,1};
const V targetH=normalize(sun+normalize({-.4800754,.6864645,.5461631}));
const V tangent=normalize(cross(targetH,up));
struct Surface {
    Material m;
    Mode mode;
    Surface(const World& w,Mode v):m(w.draws[barId-1].m),mode(v){
        if(mode==Park||mode==Sweep)m.rough=.16;
        if(mode==Bevel)m.rough=.20;
    }
    // Shading normals, never geometry or visibility normals. World coordinates
    // on the top plane, extended to virtual centre directions for every pose.
    V normal(V p,int j)const{
        switch(mode){
            case Stock:return up;
            case Satin:return normalize(up+V{.02*(p.y-1.5),0,0});
            case Park:return normalize(targetH+tangent*offset);
            case Sweep:return normalize(targetH+tangent*(offset+speed*(2.*(j-anchor)/15)));
            case Bevel:return normalize(targetH+tangent*(.16*p.x/edge));
            default:throw std::runtime_error("mode");
        }
    }
    V value(const Camera& c,V ray,int j)const{
        V p=c.eye+ray*((height-c.eye.z)/ray.z);
        return shade(m,normal(p,j),normalize(ray)*(-1)).total();
    }
};
struct Mass {
    double total=0;
    int age=0,poses=0;
    bool atAnchor=false;
    void observe(double area,int j){
        total+=area*weight(j);
        if(area>0)age=max(age,abs(j-anchor));
        if(area>eps){++poses;if(j==anchor)atAnchor=true;}
    }
};
struct Domain {
    V viewer,point;
    double sensor,foot;
    Domain(const Camera& c,Pixel p){
        V r=c.ray(p.first+.5,p.second+.5);
        sensor=sqrt(.5)/c.focal;
        check(-r.z>sensor,"top plane parallel");
        viewer=normalize(r)*(-1);
        point=c.eye+r*((height-c.eye.z)/r.z);
        // Norm of projection parallel to r onto the top plane = |r|/|rz|.
        foot=(c.eye.z-height)/(-r.z-sensor)*sensor*sqrt(dot2(r))/(-r.z);
    }
    double excursion(Mode mode,int age)const{
        double dt=age*kPi/1800;
        double bend=.5*dt*dt*hypot(point.x,point.y);
        switch(mode){
            case Stock:case Park:return 0;
            case Sweep:return speed*(2.*age/15);
            case Satin:return .02*(foot+dt*abs(point.x)+bend);
            case Bevel:return .16/edge*(foot+dt*abs(point.y)+bend);
            default:throw std::runtime_error("mode");
        }
    }
};
struct Lobe {
    Material m;
    V n,v,h;
    double spatial,dt,dn,dv,dh,nl,nv,alpha;
    Lobe(const Domain& domain,const Surface& s,Mass mass,bool ground,const World& world):
          m(ground?world.draws[0].m:s.m),
          n(ground?up:s.normal(domain.point,anchor)),v(domain.viewer),h(normalize(v+sun)),
          spatial(domain.sensor),dt(mass.age*kPi/1800),
          dn(ground?0:domain.excursion(s.mode,mass.age)),dv(spatial+dt),
          dh(dv/max(1e-12,sqrt(dot2(v+sun))-dv)),nl(dot(n,sun)),nv(dot(n,v)),
          alpha(max(.002,sq(m.rough))){}
    bool risky()const{
        // Cheap warning only, not an admission proof. A highlight can change
        // on a tail, even if the cone never reaches perfect alignment.
        return nl<=dn||nv<=dn+dv+1e-4||
            (dn+dh>.35*alpha&&dot2(n-h)<=sq(dn+dh+3*alpha));
    }
    bool bounds(Range& box)const{
        // p=V.L, n=anchor shading normal. Bound the rotating centre's
        // slope explicitly; off-centre view adds at most spatial.
        V spin{-v.y,v.x,0};
        auto variation=[&](V dir){
            return spatial+dt*abs(dot(spin,dir))+.5*dt*dt*hypot(dir.x,dir.y)+1e-12;
        };
        double p=dot(v,sun),dp=variation(sun),dc=dn+variation(n);
        double ll=nl-dn-1e-12,lh=min(1.,nl+dn+1e-12);
        double vl=nv-dc,vh=min(1.,nv+dc);
        if(ll<=0||vl<=1e-4||p-dp<=-1)return false;
        double wl=sqrt((1+p-dp)*.5),wh=sqrt(min(1.,(1+p+dp)*.5));
        double d=sqrt(dot2(n-h)),rad=dn+dh+1e-12;
        double lowH=max({0.,1-.5*sq(d+rad),(vl+ll)/(2*wh)});
        double highH=min({1.,1-.5*sq(max(0.,d-rad)),(vh+lh)/(2*wl)});
        if(lowH>highH||wl<=0)return false;
        double k=sq(alpha);
        auto a=[&](double c){return sqrt(k+(1-k)*c*c);};
        if(ll*a(vl)+vl*a(ll)<=1e-7)return false;
        auto smith=[&](double l,double t){return .5/(a(t)+t*a(l)/l);};
        auto dist=[&](double t){return k/(kPi*sq(1-(1-k)*t*t));};
        auto fresnel=[](double t){return .04+.96*pow(1-t,5);};
        double fl=fresnel(wh),fh=fresnel(wl);
        V ambient=m.emission+V{.08,.09,.11}*(m.base*.96+scalar(.04));
        box.lo=ambient+E*(m.base*(ll*(1-fh)/kPi)+scalar(fl*smith(ll,vh)*dist(lowH)));
        box.hi=ambient+E*(m.base*(lh*(1-fl)/kPi)+scalar(fh*smith(lh,vl)*dist(highH)));
        return true;
    }
};
struct Budget {
    long lights=0,domains=0,poseLights=0,reused=0,boxes=0,transforms=0;
    long vetoFallback=0,certFallback=0;
};
struct Decision {
    V once{},perPose{};
    bool warn=false,valid=true,accept=false;
    Range display{};
    long extra=0;
};
// No clipped positions, references or baseline errors enter the decision.
inline Decision decide(const World& world,const vector<Camera>& cameras,Pixel site,
                       const Cells& cells,const Surface& s,V dark,Display& film,Budget& cost){
    Decision r;
    Domain domain(cameras[anchor],site);++cost.domains;
    Mass top,floor;
    for(int j=0;j<8;j++){
        top.observe(cells[j].top,j);
        floor.observe(cells[j].floor,j);
    }
    V base=dark*(1-top.total-floor.total);
    Range light{base,base};
    r.once=base;
    for(bool ground:{false,true}){
        Mass m=ground?floor:top;
        if(m.total<=0)continue;
        Lobe l(domain,s,m,ground,world);
        if(m.total>eps){
            V color=shade(l.m,l.n,l.v).total();
            r.once=r.once+color*m.total;++cost.lights;
            if(m.atAnchor)++cost.reused;
        }
        r.extra+=m.poses-(m.atAnchor&&m.total>eps?1:0);
        r.warn|=l.risky();
        Range box;
        ++cost.boxes;
        if(!l.bounds(box)){r.valid=false;continue;}
        light.lo=light.lo+box.lo*m.total;
        light.hi=light.hi+box.hi*m.total;
    }
    if(r.valid){
        ++cost.transforms;
        // Arithmetic slack, not a claim about rasterization or native half.
        light.lo=light.lo-scalar(1e-6);light.hi=light.hi+scalar(1e-6);
        r.display=film.bound(light,1,V{});
        V out=code(r.once);
        r.accept=max(peak(out-r.display.lo),peak(out-r.display.hi))<=1;
    }
    if(r.warn)cost.vetoFallback+=r.extra;
    if(!r.accept)cost.certFallback+=r.extra;
    // Independent fallback control, priced separately even on accepted sites.
    r.perPose=base;
    for(int j=0;j<8;j++){
        auto& c=cameras[j];
        V ray=c.ray(site.first+.5,site.second+.5);
        if(cells[j].top>eps){
            r.perPose=r.perPose+s.value(c,ray,j)*(weight(j)*cells[j].top);
            ++cost.poseLights;
        }
        if(cells[j].floor>eps){
            r.perPose=r.perPose+shade(world.draws[0].m,up,normalize(ray)*(-1)).total()
                *(weight(j)*cells[j].floor);
            ++cost.poseLights;
        }
    }
    return r;
}
}
