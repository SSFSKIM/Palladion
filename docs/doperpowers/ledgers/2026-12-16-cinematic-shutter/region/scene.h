// Two cue-local, geometry-derived lit reconstructions. All samples are doubles.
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
vector<Face> mesh(Scene sc,bool blades,bool reduce=false) {
    vector<Face> out;
    if(!sc.washer) {
        grid(out,1,18,26,[](double t,double v) {
            double u=2*t, s=sin(v*pi2), c=cos(v*pi2);
            return Vertex{{u*u-2.25,u*s,u*c},unit({-1,2*u*s,2*u*c})};
        });
        grid(out,2,reduce?1:2,20,[](double t,double v){
            V n={0,sin(v*pi2),-cos(v*pi2)};
            return Vertex{V{-.46+t*.42,0,0}+n*sqrt(2.),n};
        });
        for(double s:{-1.,1.}) grid(out,2,1,20,[s](double t,double v){
            V n={0,sin(v*pi2),-cos(v*pi2)};
            return Vertex{V{-.25+.21*s,0,0}+n*(sqrt(2.)*t),{s,0,0}};
        });
        double c=cos(ease(sc.k)), s=sin(ease(sc.k));
        grid(out,3,reduce?1:6,reduce?1:6,[=](double u,double v){
            u=4*u-2; v=4*v-2;
            return Vertex{{-.25+.5*u*c-v*s,.5*u*s+v*c,1.15*u},unit({1.15*c,1.15*s,-.5})};
        });
    } else {
        double a=sweep(sc.k), v0=pi2/4;
        for(int id:{4,5}) grid(out,id,reduce && id==5?1:6,20,[=](double u,double v){
            double x=4.4*u-2.2;
            V r=around(v0+a*v);
            return Vertex{V{x,0,0}+r*(id==4?radius(x):1.),unit(r+V{id==4?.44*x:0.,0,0})};
        });
        for(double s:{-1.,1.}) grid(out,6,reduce?1:3,20,[=](double u,double v){
            double x=2.2*s;
            return Vertex{V{x,0,0}+around(v0+a*v)*(1+u*(radius(x)-1)),{s,0,0}};
        });
        if(blades) for(int id:{7,8}) grid(out,id,8,reduce?1:3,[=](double u,double v){
            double x=4.4*u-2.2, t=id==7?v0:v0+a;
            return Vertex{V{x,0,0}+around(t)*(1+v*(radius(x)-1)),{0,-sin(t),cos(t)}};
        });
    }
    return out;
}
struct Crop {
    string name;
    bool washer;
    int x,y,first,length;
};
Crop crop(string name) {
    if(name=="rim") return {name,true,881,868,137,6};
    if(name=="cap") return {name,true,1035,519,324,6};
    if(name=="depth") return {name,false,895,566,45,7};
    if(name=="flash") return {name,false,930,461,49,7};
    bool washer=name!="grazing";
    int k=name=="blade"?52:327;
    V p;
    if(!washer) {
        k=60;
        p={-.25-sin(ease(k)),cos(ease(k)),0};
    } else {
        if(name!="blade" && name!="closing") throw runtime_error("unknown crop");
        p=around(pi2/4+sweep(k))*(name=="blade"?2.5:1.75);
    }
    V q=Scene{washer,double(k)}.camera().project(p);
    return {name,washer,int(q.x)-2,int(q.y)-2,k-3,washer&&k==327?6:7};
}
