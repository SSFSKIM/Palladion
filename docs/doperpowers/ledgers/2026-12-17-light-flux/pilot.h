// Private, CPU-only. Extracted from the scene.h and pilot.cpp of 132c28899.
// Prescribed plane receivers, uniform square light, opaque triangles inside the slab.
// Same GGX model, BVH any-hit ray, line clipper, sample net and AgX display transform.
#pragma once
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <fstream>
#include <iostream>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
using namespace std;
constexpr double pi2 = 2*numbers::pi, rad = pi2/360;
constexpr int side = 4;
struct V {
    double x=0, y=0, z=0;
    V operator+(V b) const { return {x+b.x,y+b.y,z+b.z}; }
    V operator-(V b) const { return {x-b.x,y-b.y,z-b.z}; }
    V operator*(double s) const { return {x*s,y*s,z*s}; }
    V operator/(double s) const { return *this*(1/s); }
};
double dot(V a,V b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
V cross(V a,V b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
V unit(V a) { return a/sqrt(dot(a,a)); }
template<class F> V each(V a,F fn) { return {fn(a.x),fn(a.y),fn(a.z)}; }
V srgb(int rgb) {
    return each({double(rgb>>16),double((rgb>>8)&255),double(rgb&255)},[](double x){
        x/=255;
        return x<=.04045 ? x/12.92 : pow((x+.055)/1.055,2.4);
    });
}
struct Matrix {
    V a,b,c;
    V map(V v) const { return {dot(a,v),dot(b,v),dot(c,v)}; }
    V inverse(V v) const {
        return (cross(b,c)*v.x+cross(c,a)*v.y+cross(a,b)*v.z)/dot(a,cross(b,c));
    }
};
// Read the repository's AgX transforms and actual contrast table, not a fitted curve.
struct View {
    Matrix to2020,inset,outset;
    array<double,4096> lut;
    View() {
        string root="cpp/render/frame/colour/", line;
        ifstream config(root+"agx.ocio");
        for(auto m:{&to2020,&inset,&outset}) {
            while(getline(config,line) && line.find("matrix: [")==string::npos) {}
            assert(config);
            string rows=line.substr(line.find('[')+1);
            for(int i=0;i<2;i++) { getline(config,line); rows+=" "+line; }
            replace(rows.begin(),rows.end(),',',' ');
            istringstream stream(rows);
            for(auto p:{&m->a,&m->b,&m->c}) {
                double pad;
                stream>>p->x>>p->y>>p->z>>pad;
                assert(stream && pad==0);
            }
        }
        ifstream curve(root+"agx_contrast.spi1d");
        while(getline(curve,line) && line!="{") {}
        for(double &v:lut) { curve>>v; assert(curve); }
    }
    V operator()(V linear) const {
        V b=each(inset.map(to2020.map(linear)),[&](double x){
            double t=4095*clamp((log2(max(1e-10,x))+12.47393)/16.499999,0.,1.);
            int i=min(4094,int(t));
            return lut[i]+(lut[i+1]-lut[i])*(t-i);
        });
        return each(to2020.inverse(each(outset.inverse(b),[](double v){
            return pow(max(0.,v),2.2);
        })),[](double v){return clamp(v,0.,1.);});
    }
};
struct Film {
    V signal{};
    double weight=0;
    void add(Film f,double scale) { signal=signal+f.signal*scale; weight+=f.weight*scale; }
    V code() const {
        static const View view;
        if(weight<=0) return {};
        V mapped=view(signal/weight)*weight;
        return each(mapped,[](double x){return 255*(x<=.0031308?12.92*x:1.055*pow(x,1/2.4)-.055);});
    }
};
struct Camera {
    V right,up,back;
    Camera(double t) {
        double p=68*rad;
        right={-sin(t),cos(t),0};
        up={-cos(p)*cos(t),-cos(p)*sin(t),sin(p)};
        back={sin(p)*cos(t),sin(p)*sin(t),cos(p)};
    }
    V project(V p) const {
        double d=20-dot(back,p);
        return {960+2700*dot(p,right)/d,540-2700*dot(p,up)/d,1/d};
    }
    V view(double x,double y) const {
        return unit(back*2700-right*(x-960)+up*(y-540));
    }
};
constexpr double drop=330*(1-.05/(pi2-.03));
double sweep(double k) {return .03+(pi2-.03)*k/330;}
double ease(double k) {
    double s=1/(1+exp(5.));
    return .55*(1/(1+exp(5-10*k/96))-s)/(1-2*s);
}
struct Scene {
    bool washer;
    double k; // local frame, including fraction
    Camera camera() const { return Camera(washer ? -55*rad+.05*(123+k)/30 : -56*rad); }
};
struct Vertex { V p,n; };
struct Face {
    Vertex a,b,c;
    int id;
};
struct Material {V base; double alpha;};
const Material mat[] = {
    {{},0}, {srgb(0x29abca),.22},{srgb(0x5cd0b3),.75},{srgb(0xfc6255),.28},
    {srgb(0xffc94a),.8},{srgb(0x4fc3f7),.92},{srgb(0x8e949b),.95},
    {srgb(0x2e9b86),.95},{srgb(0x2e9b86),.95}
};
template<class F> void grid(vector<Face>& faces,int id,int nu,int nv,F vertex) {
    vector<Vertex> v;
    int row=nu+1;
    for(int j=0;j<=nv;j++)
        for(int i=0;i<=nu;i++)
            v.push_back(vertex(double(i)/nu,double(j)/nv));
    for(int j=0;j<nv;j++) for(int i=0;i<nu;i++) {
        int a=i+j*row;
        faces.push_back({v[a],v[a+1],v[a+row+1],id});
        faces.push_back({v[a],v[a+row+1],v[a+row],id});
    }
}
V around(double a) { return {0,cos(a),sin(a)}; }
double radius(double x) { return 2.5-.22*x*x; }
vector<Face> mesh(Scene sc,bool blades) {
    vector<Face> out;
    if(!sc.washer) {
        grid(out,1,18,26,[](double t,double v) {
            double u=2*t, s=sin(v*pi2), c=cos(v*pi2);
            return Vertex{{u*u-2.25,u*s,u*c},unit({-1,2*u*s,2*u*c})};
        });
        grid(out,2,2,20,[](double t,double v){
            V n={0,sin(v*pi2),-cos(v*pi2)};
            return Vertex{V{-.46+t*.42,0,0}+n*sqrt(2.),n};
        });
        for(double s:{-1.,1.}) grid(out,2,1,20,[s](double t,double v){
            V n={0,sin(v*pi2),-cos(v*pi2)};
            return Vertex{V{-.25+.21*s,0,0}+n*(sqrt(2.)*t),{s,0,0}};
        });
        double c=cos(ease(sc.k)), s=sin(ease(sc.k));
        grid(out,3,6,6,[=](double u,double v){
            u=4*u-2; v=4*v-2;
            return Vertex{{-.25+.5*u*c-v*s,.5*u*s+v*c,1.15*u},unit({1.15*c,1.15*s,-.5})};
        });
    } else {
        double a=sweep(sc.k), v0=pi2/4;
        for(int id:{4,5}) grid(out,id,6,20,[=](double u,double v){
            double x=4.4*u-2.2;
            V r=around(v0+a*v);
            return Vertex{V{x,0,0}+r*(id==4?radius(x):1.),unit(r+V{id==4?.44*x:0.,0,0})};
        });
        for(double s:{-1.,1.}) grid(out,6,3,20,[=](double u,double v){
            double x=2.2*s;
            return Vertex{V{x,0,0}+around(v0+a*v)*(1+u*(radius(x)-1)),{s,0,0}};
        });
        if(blades) for(int id:{7,8}) grid(out,id,8,3,[=](double u,double v){
            double x=4.4*u-2.2, t=id==7?v0:v0+a;
            return Vertex{V{x,0,0}+around(t)*(1+v*(radius(x)-1)),{0,-sin(t),cos(t)}};
        });
    }
    return out;
}
#include <cstdint>
#include <iomanip>
#include <numeric>

using Tri = array<V,3>;
using Span = pair<double,double>;
constexpr double H=5.4, R=1.7; // square emitter [-R,R]^2, z=H
double axis(V a,int k) { return k==0?a.x:k==1?a.y:a.z; }
double length2(V v) { return dot(v,v); }
double sq(double v) { return v*v; }

// Opaque, two-sided shadow casters. All vertices strictly between planes.
struct Node {
    V lo{1e6,1e6,1e6},hi{-1e6,-1e6,-1e6};
    int first=0,end=0,right=0;
    void add(V p) {
        lo={min(lo.x,p.x),min(lo.y,p.y),min(lo.z,p.z)};
        hi={max(hi.x,p.x),max(hi.y,p.y),max(hi.z,p.z)};
    }
};
struct Cost {
    int boxes=0, tris=0, spans=0, compare=0, maxSpan=0, brdf=0;
};
struct Mesh {
    vector<Tri> t;
    vector<Node> b;
    int sweep=0;
    void quad(V o,V a,V c) {
        t.push_back({o,o+a,o+a+c});
        t.push_back({o,o+a+c,o+c});
    }
    int build(int l,int r) {
        Node n;
        n.first=l; n.end=r;
        for(int i=l;i<r;i++) for(V p:t[i]) n.add(p);
        int id=int(b.size());
        b.push_back(n);
        if(r-l>3) {
            V d=n.hi-n.lo;
            int k=d.x>d.y?0:1;
            if(d.z>axis(d,k)) k=2;
            int m=(l+r)/2;
            auto key=[&](const Tri& f){return axis(f[0]+f[1]+f[2],k);};
            nth_element(t.begin()+l,t.begin()+m,t.begin()+r,[&](auto& a,auto& c){
                return key(a)<key(c);
            });
            build(l,m);
            int right=build(m,r);
            b[id].right=right;
        }
        return id;
    }
    void finish() {
        V sum;
        for(auto& f:t) {
            Node n;
            for(V p:f){assert(p.z>0&&p.z<H); n.add(p);}
            sum=sum+(n.hi-n.lo);
        }
        sweep=sum.y>sum.x; // slice along the shorter dimension of long casters
        if(!t.empty()) build(0,int(t.size()));
    }
    // Conventional any-hit shadow ray. Shared BVH, not the line intersections.
    bool blocked(V p,V d,Cost& c,int j=0) const {
        if(b.empty()) return false;
        const Node& n=b[j];
        c.boxes++;
        double a=n.lo.z/H,h=n.hi.z/H;
        for(int k:{0,1}) {
            double s=axis(d,k), x=axis(p,k);
            if(s==0) {
                if(x<axis(n.lo,k)||x>axis(n.hi,k)) return false;
            } else {
                double l=(axis(n.lo,k)-x)/s,u=(axis(n.hi,k)-x)/s;
                a=max(a,min(l,u)); h=min(h,max(l,u));
                if(a>h) return false;
            }
        }
        if(n.right) return blocked(p,d,c,j+1)||blocked(p,d,c,n.right);
        for(int i=n.first;i<n.end;i++) {
            c.tris++;
            auto [v,w,z]=t[i];
            V e=w-v,f=z-v,g=cross(d,f),q=p-v,r=cross(q,e);
            double det=dot(e,g);
            if(abs(det)<1e-16) continue;
            double u=dot(q,g)/det,vv=dot(d,r)/det;
            if(u>=0 && vv>=0 && u+vv<=1) return true; // entire triangle inside segment slab
        }
        return false;
    }
    // All intersections with the pencil of rays from p to a light-plane
    // line at coordinate x on axis k. Orthogonal coordinate y remains free.
    void slice(V p,int k,double x,vector<Span>& cuts,Cost& c,int j=0) const {
        if(b.empty()) return;
        const Node& n=b[j];
        c.boxes++;
        double q=axis(p,k),r=axis(p,1-k);
        auto proj=[&](double y,double z){return q+(y-q)*H/z;};
        auto low=[&](double y){return min(proj(y,n.lo.z),proj(y,n.hi.z));};
        auto high=[&](double y){return max(proj(y,n.lo.z),proj(y,n.hi.z));};
        if(x<low(axis(n.lo,k))||x>high(axis(n.hi,k))) return;
        q=r;
        if(R<low(axis(n.lo,1-k))||-R>high(axis(n.hi,1-k))) return;
        if(n.right) {
            slice(p,k,x,cuts,c,j+1); slice(p,k,x,cuts,c,n.right);
            return;
        }
        for(int i=n.first;i<n.end;i++) {
            c.tris++;
            auto f=t[i];
            double l=R,u=-R;
            auto dist=[&](V v){return H*(axis(v,k)-axis(p,k))-(x-axis(p,k))*v.z;};
            V a=f[2]; double da=dist(a);
            for(V v:f) {
                double dv=dist(v);
                if((da>0)!=(dv>0)) {
                    V s=a+(v-a)*(da/(da-dv));
                    double y=r+(axis(s,1-k)-r)*H/s.z;
                    l=min(l,y); u=max(u,y);
                }
                a=v; da=dv;
            }
            l=max(l,-R); u=min(u,R);
            if(l<u) cuts.emplace_back(l,u);
        }
    }
};

struct Site {
    V p,view,base;
    double alpha;
    // p, view, base and alpha supplied by the track.
    V density(V d) const {
        double r2=length2(d);
        V l=d/sqrt(r2),h=unit(l+view);
        double a2=alpha*alpha, nv=view.z,nl=l.z;
        double F=.04+.96*pow(1-dot(view,h),5);
        double D=a2/(numbers::pi*sq(1+(a2-1)*h.z*h.z));
        auto g=[&](double x){return sqrt(a2+(1-a2)*x*x);};
        double spec=.5*F*D/(nl*g(nv)+nv*g(nl));
        return (base*((1-F)/numbers::pi)+V{spec,spec,spec})*(12*nl*nl/r2);
    }
};
uint32_t mix(uint32_t x) {
    x^=x>>16; x*=0x7feb352dU; x^=x>>15; x*=0x846ca68bU; return x^(x>>16);
}
double rand01(uint32_t seed){return (double(mix(seed))+.5)/4294967296.;}
unsigned reverseBits(unsigned x,int n) {
    unsigned y=0;
    for(;n>1;n>>=1,x>>=1) y=(y<<1)|(x&1);
    return y;
}
// Nested binary digit permutations: an independently randomized (0,m,2)
// Hammersley net for each proposal. Also stratifies each 1D marginal.
double scramble(unsigned i,int n,uint32_t s) {
    unsigned prefix=1;
    for(int bit=n>>1;bit;bit>>=1)
        prefix=2*prefix+(((i&bit)!=0)^(mix(s+prefix)&1));
    return (prefix-n+rand01(s+prefix))/n;
}
