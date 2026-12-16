#pragma once
#include "trace.h"
#include "slabs.h"
struct Budget {
    I candidate=0,cones=0,planes=0,polys=0,fans=0,samples=0,rays=0,tests=0,lights=0;
    void log() const {
        cout<<"candidates="<<candidate<<" cones="<<cones<<" clips="<<planes<<" polys="<<polys<<" fans="<<fans
            <<" samples="<<samples<<" rays="<<rays<<" tests="<<tests<<" lights="<<lights<<endl;
    }
};
// Projected vertex: x/y relative to the pixel, unnormalized normal
// divided by clip w. All five coordinates interpolate affinely here.
struct Projected {
    double x,y;
    V n;
    Projected operator*(double k) const {return {x*k,y*k,n*k};}
    Projected operator+(Projected b) const {return {x+b.x,y+b.y,n+b.n};}
};
template<class Fn>
void trim(vector<Projected>& poly,Fn side,Budget& cost) {
    if(poly.empty()) return;
    ++cost.planes;
    vector<Projected> kept;
    auto a=poly.back();
    double f=side(a);
    for(auto b:poly) {
        double g=side(b);
        if((f>0 && g<0)||(f<0 && g>0)) {
            double s=f/(f-g);
            kept.push_back(a*(1-s)+b*s);
        }
        if(g>=0) kept.push_back(b);
        a=b;f=g;
    }
    poly.swap(kept);
}

// Eager calls pass the already gathered stack candidates as emitters;
// queued calls need that stack only at the first nonzero quadrature site.
bool integrate(const Camera& cam,int x,int y,double rough,unsigned mask,int times,bool single,
               Budget& cost,Image& out,const vector<Face>& emitters,vector<Face>& faces,bool gathered,
               Slabs* slabs=nullptr) {
    Stack stack;
    double a2=sq(max(.002,rough*rough)), cone=asin(2*sqrt(a2/(1-a2)));
    V q=sun-normalize(cam.ray(x+.5,y+.5));
    V h=normalize(q),u=normalize(cross(h,{0,0,1})),v=cross(h,u);
    // Bound half-vector variation across pixel, before coverage.
    double radius=cone+asin(sqrt(.5)/cam.focal/length(q))+1e-8;
    assert(radius<kPi/2 && dot2(u)>.99);
    double k=tan(radius);
    for(auto& f:emitters) {
        if(!(mask & (1u<<f.draw->id))) continue;
        ++cost.cones;
        auto project=[&](V p,V n) {
            double z=dot(p,cam.forward);
            if(z<.1) throw runtime_error("near-plane fallback required");
            return Projected{160-x+cam.focal*dot(p,cam.right)/z,
                             90-y-cam.focal*dot(p,cam.up)/z,n*((f.front?1.:-1.)/z)};
        };
        vector<Projected> poly={project(f.a,f.n0),project(f.b,f.n1),project(f.c,f.n2)};
        for(V axis:{u,v,u*(-1),v*(-1)}) trim(poly,[&](Projected a){return dot(a.n,h*k+axis);},cost);
        trim(poly,[](Projected a){return a.x;},cost);
        trim(poly,[](Projected a){return 1-a.x;},cost);
        trim(poly,[](Projected a){return a.y;},cost);
        trim(poly,[](Projected a){return 1-a.y;},cost);
        if(poly.size()<3) continue;
        ++cost.polys;
        assert(poly.size()<=11);
        auto visibility=[&](Projected p) {
            if(!gathered) {
                cam.collect(x,y,faces);
                cost.candidate+=faces.size();
                if(slabs) slabs->build(cam,x,y,faces);
                gathered=true;
            }
            ++cost.rays;
            V ray=cam.ray(x+p.x,y+p.y);
            if(slabs) cost.tests+=slabs->query(faces,ray,p.x,p.y,stack);
            else {
                cost.tests+=faces.size();
                stackAt(faces,ray,false,stack);
            }
            double trans=1;
            for(auto& b:stack) {
                double alpha=faces[b.at].draw->m.opacity;
                if(faces[b.at].draw==f.draw && faces[b.at].index==f.index) return trans*alpha;
                trans*=1-alpha;
                if(!trans) break;
            }
            return 0.;
        };
        Projected centre{};
        for(auto p:poly) centre=centre+p*(1./poly.size());
        double common=single?visibility(centre):0;
        auto sample=[&](Projected p,double weight) {
            ++cost.samples;
            V eye=normalize(cam.ray(x+p.x,y+p.y))*(-1);
            V n=normalize(p.n);
            double nh=clamp(dot(n,normalize(sun+eye)),0.,1.);
            double ratio=sq(a2/(1-(1-a2)*nh*nh));
            if(ratio<=.04) return;
            double z=clamp((ratio-.04)/.12,0.,1.);
            double trans=single?common:visibility(p);
            if(!trans) return;
            ++cost.lights;
            Material m=f.draw->m;
            m.rough=rough;
            out.shine=out.shine+shade(m,n,eye).spec*(weight*trans*z*z*(3-2*z)/times);
        };
        for(size_t r=1;r+1<poly.size();r++) {
            auto a=poly[0],b=poly[r],c=poly[r+1];
            double area=.5*abs((b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x));
            if(area<1e-15) continue;
            ++cost.fans;
            // Symmetric degree-five triangle rule.
            sample((a+b+c)*(1./3),area*.225);
            auto orbit=[&](double d,double t) {
                sample(a*(1-2*d)+(b+c)*d,t*area);
                sample(b*(1-2*d)+(a+c)*d,t*area);
                sample(c*(1-2*d)+(a+b)*d,t*area);
            };
            orbit(.470142064105115,.132394152788506);
            orbit(.101286507323456,.125939180544827);
        }
    }
    return gathered;
}

Image directed(const World& w,int x,int y,int frame,double rough,unsigned mask,int times,double offset,bool single,Budget& cost) {
    Image out;
    if(!mask) return out;
    vector<Face> faces;
    for(int j=0;j<times;j++) {
        Camera cam(w,320,frame+.5*(j+offset)/times);
        cam.collect(x,y,faces);
        cost.candidate+=faces.size();
        integrate(cam,x,y,rough,mask,times,single,cost,out,faces,faces,true);
    }
    return out;
}
