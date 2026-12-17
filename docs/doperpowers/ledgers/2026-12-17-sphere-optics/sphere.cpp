// Private CPU-only ideal dielectric. One prescribed camera ray at a time.
// No reconstruction, other refraction, interference or polarization history.
#include "../2026-12-17-light-flux/pilot.h"
#include <complex>
#include <bit>
#include <limits>

namespace globe {
using Z=complex<double>;
constexpr double ratio=1.52,pi=numbers::pi,twopi=2*pi;
constexpr int frames=48;
struct Cap {
    V n;
    double cosRadius;
    bool inside(V d)const{return dot(n,d)>cosRadius;}
};
V heading(double a,double z){
    double h=sqrt(1-z*z);
    return {h*cos(a),h*sin(a),z};
}
struct Scene {
    Cap light,shade;
    V target,d,origin,axis;
    V bright;
    double radius=.9;
    Scene(int f,double cosine,int edit){
        double x=f/(frames-1.);
        target={.19*sin(x*6),-.43+.34*x,.9+.13*cos(3*x)};
        // Track fixed incidence strata as the centre and sightline move.
        V outward=heading(-.32+.69*x,.003*sin(x*6.3));
        V tangent=unit(cross(V{0,0,1},outward));
        d=tangent*sqrt(1-cosine*cosine)-outward*cosine;
        origin=target+outward*radius-d*4.6;
        axis=unit({.38,-.56,.71});
        light={heading(2.60-.61*x,.005+.005*cos(x*5)),cos(.015)};
        shade={heading(2.3+.18*sin(9*x)+(edit==2?.12:0),.004),cos(.028)};
        bright=edit==1?V{15,830,2500}:V{2300,370,29};
    }
    V sky(V v)const{
        double u=dot(v,axis);
        return V{.065,.12,.25}+V{.035,.044,.042}*u+V{.42,.19,.11}*sq(u);
    }
    V radiance(V v)const{return sky(v)+(light.inside(v)&&!shade.inside(v)?bright:V{});}
};
struct Work {
    long directions=0,hits=0,blocked=0,passes=0,shifts=0,arcs=0,windows=0,powers=0,miss=0;
    int steps=0;
};
double rms(V v){return sqrt(length2(v)/3);}
V code(V v){return each(Film{v,1}.code(),[](double t){return floor(t+.5);});}
struct Orbit {
    V u,v; // outward normal and positive tangent at the first hit
    double a,s,b,R,T;
    Z z,w;
    explicit Orbit(const Scene& g) {
        V q=g.origin-g.target;
        double h=-dot(q,g.d),delta=h*h+g.radius*g.radius-length2(q);
        assert(delta>0);
        u=unit(q+g.d*(h-sqrt(delta)));
        a=-dot(u,g.d);
        auto tangent=g.d+u*a;
        s=sqrt(length2(tangent));v=tangent/s;
        double t=s/ratio;
        b=sqrt(1-t*t);
        R=.5*(sq((a-ratio*b)/(a+ratio*b))+sq((ratio*a-b)/(ratio*a+b)));
        T=1-R;
        // First reflected direction w, kth transmitted direction z^k w.
        w={a,s};z={1-2*b*b,2*b*t};
        z/=abs(z);w/=abs(w);
    }
    V lift(Z p)const{return u*p.real()+v*p.imag();}
    // Remaining probability beyond the kth interior exit: T R^k.
    int cutoff(double tail)const{
        if(tail>=T)return 0;
        return int(ceil(log(tail/T)/log(R)));
    }
    Z harmonic(Z phase)const{return R+T*T*phase/(1.-R*phase);}
    V smooth(const Scene& g)const{
        Z h=Z{dot(u,g.axis),-dot(v,g.axis)}*w;
        double first=real(h*harmonic(z));
        double second=.5*(norm(h)+real(h*h*harmonic(z*z)));
        return V{.065,.12,.25}+V{.035,.044,.042}*first+V{.42,.19,.11}*second;
    }
};
V direct(const Scene& g,const Orbit& o,int n,Work& work,bool residual=false){
    Z x=o.w;
    double scale=o.T*o.T;
    V sum=residual?o.smooth(g):V{};
    for(int k=0;k<=n;k++){
        V v=o.lift(x);
        ++work.directions;
        double weight=k?scale:o.R;
        if(!residual)sum=sum+g.sky(v)*weight;
        if(g.light.inside(v)) {
            if(g.shade.inside(v))++work.blocked;
            else {++work.hits;sum=sum+g.bright*weight;}
        }
        if(k)scale*=o.R;
        x*=o.z;
    }
    return sum;
}
// Independent geometric control. Intersect each chord of the sphere,
// reflect at its exit and refract to air using the local surface normal.
// No complex phases. Use only for moderate incidence (roundoff grows
// rapidly when recovering cosines near critical refraction).
V trace(const Scene& g,int n,Work& work){
    V v=g.d,p=g.origin-g.target;
    double h=-dot(v,p);
    p=unit(p+v*(h-sqrt(h*h+sq(g.radius)-length2(p))))*g.radius;
    V sum;
    double weight=1;
    for(int k=0;k<=n;k++) {
        if(k)p=unit(p-v*(2*dot(p,v)))*g.radius;
        V normal=unit(p)*(k?-1.:1.);
        double c=-dot(normal,v),eta=k?ratio:1/ratio;
        V tangent=(v+normal*c)*eta;
        double z=sqrt(1-length2(tangent));
        double f=.5*(sq((eta*c-z)/(eta*c+z))+sq((c-eta*z)/(c+eta*z)));
        V refracted=unit(tangent-normal*z),bounce=unit(v+normal*(2*c));
        V exit=k?refracted:bounce;
        sum=sum+g.radiance(exit)*(weight*(k?1-f:f));
        ++work.directions;
        weight*=k?f:1-f;
        v=k?bounce:refracted;
    }
    return sum;
}
struct Arc {
    double angle=0,r=0;
    bool empty=true;
    Arc(const Orbit& o,Cap cap){
        double x=dot(cap.n,o.u),y=dot(cap.n,o.v);
        double len=hypot(x,y);
        if(len<=cap.cosRadius)return;
        angle=atan2(y,x);r=acos(cap.cosRadius/len);
        empty=false;
    }
};
struct Window {double l,h;};
struct Visible {
    array<Window,2> segments{};
    int n=0;
    Visible(const Orbit& o,const Scene& g,bool ignore=false) {
        Arc a(o,g.light),b(o,g.shade);
        if(a.empty)return;
        if(b.empty||ignore){segments[n++]={a.angle-a.r,a.angle+a.r};return;}
        double d=remainder(b.angle-a.angle,twopi);
        if(-a.r<d-b.r)segments[n++]={a.angle-a.r,a.angle+min(a.r,d-b.r)};
        if(d+b.r<a.r)segments[n++]={a.angle+max(-a.r,d+b.r),a.angle+a.r};
    }
};
// Quotient the phase sequence by a short approximate period Q. For
// k=j+Qm, angle = angle_j + m epsilon mod 2pi, epsilon small. Intersect
// each unwrapped light interval with this arithmetic progression and sum
// its contiguous geometric weights. The phase itself is never snapped.
struct Period {
    int q=1;
    double step,epsilon;
    Period(const Orbit& o,int count,Work& w):step(arg(o.z)),epsilon(step){
        double best=numeric_limits<double>::max();
        for(int i=1;i<=min(256,count);i++){
            ++w.passes;
            double delta=remainder(step*i,twopi);
            double bound=i+abs(delta)*count/twopi;
            if(bound<best){best=bound;q=i;epsilon=delta;}
        }
    }
};
double grouped(const Scene& g,const Orbit& o,int n,Work& work,bool ignore=false) {
    Visible v(o,g,ignore);
    if(!v.n)return 0;
    V reflected=o.lift(o.w);
    double total=g.light.inside(reflected)&&(ignore||!g.shade.inside(reflected))?o.R:0;
    Period p(o,n,work);
    double logR=log(o.R),block=p.q*logR;
    double divisor=-expm1(block);
    for(int j=1;j<=min(n,p.q);j++) {
        ++work.shifts;
        int count=(n-j)/p.q;
        double a=remainder(arg(o.w)+j*p.step,twopi);
        double b=a+count*p.epsilon;
        for(int k=0;k<v.n;k++) {
            auto arc=v.segments[k];++work.arcs;
            int l=int(ceil((min(a,b)-arc.h)/twopi));
            int h=int(floor((max(a,b)-arc.l)/twopi));
            for(int shift=l;shift<=h;shift++) {
                ++work.windows;
                double x=arc.l+shift*twopi,y=arc.h+shift*twopi;
                int start=0,end=count;
                if(p.epsilon!=0) {
                    double first=(x-a)/p.epsilon,last=(y-a)/p.epsilon;
                    if(first>last)swap(first,last);
                    start=int(clamp(floor(first)+1.,0.,count+1.));
                    end=int(clamp(ceil(last)-1.,-1.,double(count)));
                } else if(!(x<a&&a<y))continue;
                if(start>end)continue;
                work.hits+=end-start+1;work.powers+=2;
                total+=o.T*o.T*exp((j-1)*logR+start*block)*(-expm1((end-start+1)*block))/divisor;
            }
        }
    }
    return total;
}

struct Stats {
    double linear=0,packed=0,drift=0,peak=0,maxLinear=0;
    int count=0,steps=0,bad=0;
    V prev;
    void add(V v,V ref,int f){
        double d=rms(v-ref);
        V e=code(v)-code(ref);
        ++count;linear+=d*d;maxLinear=max(maxLinear,d);
        packed+=sq(rms(e));peak=max(peak,rms(e));bad+=length2(e)>0;
        if(f){drift+=sq(rms(e-prev));++steps;}
        prev=e;
    }
    void print(string name)const{
        if(!count)return;
        cout<<name<<" "<<scientific<<sqrt(linear/count)<<" "<<maxLinear
            <<" "<<fixed<<sqrt(packed/count)<<" "<<peak<<" "<<sqrt(drift/steps)<<" "<<bad<<"/"<<count<<"\n";
    }
};
void counts(string label,Work w) {
    cout<<label<<" "<<w.directions<<" "<<w.hits<<" "<<w.blocked<<" "
        <<w.passes<<" "<<w.shifts<<" "<<w.arcs<<" "<<w.windows<<" "<<w.powers<<"\n";
}
struct Record {
    V sky;
    double transfer;
};
Record capture(const Scene& g,const Orbit& o,int n,Work& w,bool ignore=false){
    return {o.smooth(g),grouped(g,o,n,w,ignore)};
}
V resolve(Record r,const Scene& g){return r.sky+g.bright*r.transfer;}
int run(bool ignore) {
    cout<<setprecision(7);
    for(double c:{.62,.19,.054,.012,.002,.00025}) {
        array<Stats,6> s;
        array<Work,6> cost;
        array<Record,frames> book;
        int nMin=INT32_MAX,nMax=0,altered=0,checked=0;
        double tail=0;
        for(int edit:{0,1,2})for(int f=0;f<frames;f++) {
            Scene scene(f,c,edit);
            Orbit orbit(scene);
            int n=orbit.cutoff(1e-12);
            nMin=min(nMin,n);nMax=max(nMax,n);
            auto ref=direct(scene,orbit,n,cost[0]);
            auto plain=direct(scene,orbit,min(8,n),cost[1]);
            auto fast=direct(scene,orbit,orbit.cutoff(1e-7),cost[2]);
            auto harmonic=direct(scene,orbit,orbit.cutoff(1e-7),cost[3],true);
            auto packet=capture(scene,orbit,n,cost[4],ignore);
            auto group=resolve(packet,scene);
            s[0].add(plain,ref,f);
            s[1].add(fast,ref,f);
            s[2].add(harmonic,ref,f);
            s[3].add(group,ref,f);
            if(!edit)book[f]=packet;
            if(edit==1){
                auto hit=resolve(book[f],scene);
                assert((bit_cast<array<uint64_t,3>>(hit)==bit_cast<array<uint64_t,3>>(group)));
                ++checked;
            }
            if(edit==2){
                auto stale=resolve(book[f],scene);
                altered+=length2(code(stale)-code(group))>0;
                s[4].add(stale,ref,f);
            }
            if(c>=.012){
                auto physical=trace(scene,n,cost[5]);s[5].add(physical,ref,f);
                if(rms(physical-ref)>1e-5){cerr<<"FAIL Snell trajectory c="<<c<<" frame="<<f<<" delta="<<rms(physical-ref)<<"\n";return 1;}
            }
            tail=max(tail,2500*orbit.T*pow(orbit.R,n));
            if(rms(group-ref)>1e-7){
                cerr<<"FAIL angular transfer c="<<c<<" frame="<<f<<" edit="<<edit
                    <<" code="<<rms(code(group)-code(ref))<<" linear="<<rms(group-ref)<<"\n";
                return 1;
            }
        }
        cout<<"cos "<<c<<" steps "<<nMin<<".."<<nMax<<" bound "<<scientific<<tail
            <<" recordB "<<sizeof(book)<<" relights "<<checked<<" staleChanged "<<altered<<"\n";
        cout<<"method linearRMS maxLinear packedRMS peak adjRMS wrong\n";
        for(int i=0;i<6;i++)s[i].print(array<string,6>{"exit8","tail1e-7","analyticSky","group","stale","world"}[i]);
        cout<<"method directions hits blocked periodSearch starts arcs intervals powers\n";
        for(int i=0;i<6;i++)counts(array<string,6>{"reference","exit8","tail1e-7","analyticSky","group","world"}[i],cost[i]);
        cout<<flush;
    }
    return 0;
}
// One radial pixel of a 512-pixel projected sphere. Orthographic, full
// coverage of the inner rim; varying incidence and entry point, common
// incident direction. Average radiance before display. No tangential AA.
int rim(){
    for(double pixels:{.25,1.,8.}){
        array<Stats,4> s;
        Work group,fresh;
        long total=0,deep=0;
        double deepest=0;
        for(int f=0;f<frames;f++){
            auto integrate=[&](int n,bool compare){
                V truth,base,fast,series;
                for(int j=0;j<n;j++){
                    double r=1-pixels*(j+.5)/(n*512);
                    double c=sqrt(1-r*r);
                    Scene g(f,c,0);
                    // Preserve incidence angle but use the same orientation
                    // for all sample rays in this orthographic aperture.
                    Scene center(f,.03,0);
                    auto u=heading(-.32+.69*f/(frames-1.),.003*sin(6.3*f/(frames-1.)));
                    V axis=unit(cross(u,center.d)),side=unit(cross(center.d,axis));
                    g.d=center.d;g.origin=g.target+side*(r*g.radius)-g.d*4.6;
                    Orbit o(g);assert(abs(o.a-c)<1e-8);
                    int steps=o.cutoff(1e-12);
                    Work discard;
                    truth=truth+direct(g,o,steps,compare?fresh:discard);
                    if(compare) {
                        base=base+direct(g,o,min(8,steps),discard);
                        fast=fast+direct(g,o,o.cutoff(1e-7),discard);
                        series=series+resolve(capture(g,o,steps,group),g);
                        ++total;deep+=steps>256;deepest=max(deepest,double(steps));
                    }
                }
                return array<V,4>{truth/n,base/n,fast/n,series/n};
            };
            auto coarse=integrate(128,false),fine=integrate(512,true);
            s[0].add(coarse[0],fine[0],f);
            for(int i=1;i<4;i++)s[i].add(fine[i],fine[0],f);
        }
        cout<<"width "<<pixels<<" sites "<<total<<" deeper256 "<<deep<<" max "<<deepest<<"\n";
        for(int i=0;i<4;i++)s[i].print(array<string,4>{"refDelta","exit8","tail1e-7","group"}[i]);
        counts("reference",fresh);counts("group",group);
    }
    return 0;
}
#include "radial.h"
#include "transfer.h"
} // namespace globe
int main(int argc,char**argv){
    if(argc!=2)return 2;
    string cmd=argv[1];
    if(cmd=="table")return globe::table();
    if(cmd=="radial"||cmd=="fold")return globe::radial(cmd=="fold");
    if(cmd=="rim")return globe::rim();
    if(cmd=="run"||cmd=="leak")return globe::run(cmd=="leak");
    return 2;
}
