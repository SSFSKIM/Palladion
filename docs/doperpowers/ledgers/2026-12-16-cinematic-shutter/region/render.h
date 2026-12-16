#pragma once
#include "scene.h"

// Old studies chose the side by the interpolated normal. The native
// fragment shader uses the triangle's facing instead.
inline bool primitiveSide=false;
double normalSign(const Face& f,V geometric) {
    return dot(geometric,f.a.n+f.b.n+f.c.n)<0?-1.:1.;
}

struct Counts {
    long long times=0, triangles=0, edges=0, tests=0, roots=0, pairs=0;
    long long cuts=0, sort=0, shades=0, layers=0, samples=0;
    long long maxPixel=0,hulls=0,refined=0,lookups=0,views=0;
    long long lit=0, builds=0, proxies=0, slots=0;
    long long visits[side*side]={};
    long long byPixel[side*side]={}, lamp[side*side]={}, mark=0,markLit=0,peakShade=0,peakLit=0;
    long long maxCells=0,areaPixels=0,panels=0,masses=0,spills=0;
    long long peakDeferred=0;
    void frame() {
        fill(begin(visits),end(visits),0);
        fill(begin(byPixel),end(byPixel),0);
        fill(begin(lamp),end(lamp),0);
    }
    void charge(int i,long long start) {
        visits[i]+=total()-start;
        maxPixel=max(maxPixel,visits[i]);
        byPixel[i]+=shades-mark;
        lamp[i]+=lit-markLit;
        peakShade=max(peakShade,byPixel[i]);
        peakLit=max(peakLit,lamp[i]);
        mark=shades;
        markLit=lit;
    }
    long long total() const {
        return times+triangles+edges+tests+hulls+roots+pairs+cuts+sort+shades+layers+samples+lookups+views+builds+proxies+masses;
    }
    void sorted(int n) {
        for(int i=1;i<n;i*=2) sort+=n;
    }
};
struct Hit {
    double depth;
    int id;
    V radiance;
    int face=-1;
};
struct Visible {
    V first{};
    double mass=0;
};
using Stack = vector<Hit>;
struct FilmSample { Film film; int first; };
using Mass=array<double,size(mat)>;
FilmSample resolve(Stack& s,Counts& work,Mass* distribution=nullptr,double dt=0,
                   Visible* moments=nullptr,V position={}) {
    work.sorted(int(s.size()));
    work.samples++;
    sort(s.begin(),s.end(),[](auto a,auto b){
        return a.depth==b.depth?a.id>b.id:a.depth<b.depth;
    });
    Film acc;
    double t=1;
    for(size_t i=0;i<s.size();++i) {
        auto &h=s[i];
        if(i && h.id==s[i-1].id && abs(h.depth-s[i-1].depth)<1e-10) continue;
        double a=t*mat[h.id].alpha;
        if(moments){
            auto& v=moments[h.face];
            v.mass+=a*dt;
            v.first=v.first+position*(a*dt);
            work.masses++;
        }
        if(distribution){
            (*distribution)[h.id]+=a*dt;
            work.masses++;
        }
        acc.signal=acc.signal+h.radiance*a;
        acc.weight+=a;
        t-=a;
        work.layers++;
    }
    return {acc,s.empty()?0:s[0].id};
}
V shade(int id,V normal,V view,Counts& work) {
    work.shades++;
    V n=unit(normal);
    if(!primitiveSide && dot(n,view)<0) n=n*(-1);
    static const V sun=unit({-7,-9,10});
    V c=mat[id].base;
    V sky=c*.96+V{.04,.04,.04};
    double nl=dot(n,sun);
    if(nl<=0) return sky/1.2;
    work.lit++;
    V h=unit(view+sun);
    double nh=max(0.,dot(n,h)),nv=max(1e-4,dot(n,view));
    constexpr double a2=.25*.25;
    double d=1+(a2-1)*nh*nh;
    double D=a2/(numbers::pi*d*d);
    double G=.5/(nl*sqrt(nv*nv*(1-a2)+a2)+nv*sqrt(nl*nl*(1-a2)+a2));
    double F=.04+.96*pow(1-dot(view,h),5);
    double spec=F*D*G;
    return (sky+(c*((1-F)/numbers::pi)+V{spec,spec,spec})*(1.5*nl))/1.2;
}
struct Box {
    double x0=1e10,x1=-1e10,y0=1e10,y1=-1e10;
    void add(V p){
        x0=min(x0,p.x);x1=max(x1,p.x);y0=min(y0,p.y);y1=max(y1,p.y);
    }
    bool overlaps(double x,double y,double w) const {
        return x0<=x+w && y0<=y+w && x<=x1 && y<=y1;
    }
};
// Reference and uniform controls: explicit world-space ray/triangle tests.
// Keep the same culling across schedules except for swept vs instantaneous bounds.
struct Flat {
    Face f;
    Box box;
    V edge1,edge2,origin,q;
    double depth,sign;
    Flat(Face face,Camera cam):f(face){
        box.add(cam.project(f.a.p));box.add(cam.project(f.b.p));box.add(cam.project(f.c.p));
        edge1=f.b.p-f.a.p; edge2=f.c.p-f.a.p;
        origin=cam.back*20-f.a.p;
        q=cross(origin,edge1);
        depth=dot(edge2,q);
        V geom=cross(edge1,edge2);
        sign=primitiveSide && dot(origin,geom)*normalSign(f,geom)<0 ? -1.:1.;
    }
    V weights(V dir) const {
        V h=cross(dir,edge2);
        double det=dot(h,edge1);
        if(abs(det)<1e-15) return {-1,0,0};
        return {depth/det,dot(h,origin)/det,dot(q,dir)/det};
    }
    V normal(V w) const { return (f.a.n*(1-w.y-w.z)+f.b.n*w.y+f.c.n*w.z)*sign; }
};
struct Frame {
    Camera cam;
    vector<Flat> faces;
    Frame(const Crop& c,double t,Counts& work,bool reduce=false):cam(Scene{c.washer,t}.camera()) {
        work.times++;
        for(auto f:mesh({c.washer,t},t<drop,reduce)){
            work.triangles++;
            Flat a(f,cam);
            if(a.box.overlaps(c.x,c.y,side)) faces.push_back(a);
        }
    }
};
const array<V,4> four = {{{.375,.125,0},{.875,.375,0},{.125,.625,0},{.625,.875,0}}};
vector<V> pattern(int n) {
    if(n==2) return vector<V>(four.begin(),four.end());
    vector<V> p;
    for(int j=0;j<n;j++) for(int i=0;i<n;i++) p.push_back({(i+.5)/n,(j+.5)/n,0});
    return p;
}
struct Pixel {
    Film film;
    int id=-1;
};
using Image=array<Pixel,side*side>;
void direct(const Crop& c,const Frame& frame,const vector<V>& points,double weight,
            bool pixelRate,Image& out,Counts& w) {
    Stack hits;
    // Each cached colour belongs to one triangle of one pixel of one step.
    vector<V> colour(frame.faces.size());
    vector<int> tag(frame.faces.size(),-1);
    for(int i=0;i<side*side;i++){
        auto begin=w.total();
        int x=c.x+i%side,y=c.y+i/side;
        V centre=frame.cam.view(x+.5,y+.5);
        for(auto p:points){
            V view=frame.cam.view(x+p.x,y+p.y);
            hits.clear();
            for(size_t j=0;j<frame.faces.size();++j) {
                auto &f=frame.faces[j];
                w.edges++;
                if(!f.box.overlaps(x+p.x,y+p.y,0)) continue;
                w.tests++;
                auto u=f.weights(view*(-1));
                if(u.x<=0 || u.y<0 || u.z<0 || u.y+u.z>1) continue;
                if(pixelRate && tag[j]!=i){
                    colour[j]=shade(f.f.id,f.normal(f.weights(centre*(-1))),centre,w);
                    tag[j]=i;
                }
                hits.push_back({u.x,f.f.id,pixelRate?colour[j]:shade(f.f.id,f.normal(u),view,w)});
            }
            auto sample=resolve(hits,w);
            out[i].film.add(sample.film,weight/points.size());
            if(out[i].id<0) out[i].id=sample.first;
        }
        w.charge(i,begin);
    }
}
Image uniformSteps(const Crop& c,int f,int steps,int grid,bool middle,bool pixelRate,Counts& w,bool reduce=false) {
    auto points=pattern(grid);
    Image out{};
    if(middle && pixelRate){
        // Midpoint colour never answers the opening pick. Pay one exact
        // opening lane, including its otherwise unnecessary shading here.
        Image pick{};
        direct(c,Frame(c,f,w),{four[0]},1,false,pick,w);
        for(size_t i=0;i<out.size();i++) out[i].id=pick[i].id;
    }
    for(int i=0;i<steps;i++){
        double k=f+(i+(middle?.5:0.))/steps;
        Frame frame(c,k,w,reduce);
        direct(c,frame,points,1./steps,pixelRate,out,w);
    }
    return out;
}
