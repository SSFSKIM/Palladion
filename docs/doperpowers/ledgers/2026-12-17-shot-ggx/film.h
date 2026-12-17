// Shared CPU control from 0eac81e9c, shutter/gloss. The light direction is a parameter here.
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
#include <cstdint>
#include <functional>
#include <numeric>
#include <iomanip>
using namespace std;
#include "geometry.inc"
using V=V3;
V operator/(V a,double x){return a*(1/x);}
V operator*(V a,V b){return {a.x*b.x,a.y*b.y,a.z*b.z};}
double dot2(V v){return dot(v,v);}
double peak(V v){return max({abs(v.x),abs(v.y),abs(v.z)});}
double sq(double x){return x*x;}
template<class F> V each(V a,F fn){return {fn(a.x),fn(a.y),fn(a.z)};}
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
const V sun=normalize({.4,-.3,.85});
const V E{3,3*.97,3*.92};
struct Film {
    V L{}; // scene-linear, premultiplied
    double w=0;
    void add(Film f,double k){ L=L+f.L*k; w+=f.w*k; }
    V code() const {
        static const View view;
        static const V bg=each(V{.05,.05,.06},[](double x){return pow((x+.055)/1.055,2.4);});
        V linear=bg*(1-w)+(w>0?view(L/w)*w:V{});
        return each(linear,[](double x){return 255*(x<=.0031308?12.92*x:1.055*pow(x,1/2.4)-.055);});
    }
};
struct Material { V base,emission; double opacity,rough; };
struct Light {
    V other{},spec{};
    V total() const {return other+spec;}
};
// tier1_geometry.slang at metalness 0. Exposure cancels by construction.
Light shade(Material m,V n,V view,V sun=::sun){
    Light out;
    out.other=m.emission+V{.08,.09,.11}*(m.base*.96+V{.04,.04,.04});
    double nl=dot(n,sun);
    if(nl<=0) return out;
    double nv=max(dot(n,view),1e-4);
    V h=normalize(sun+view);
    double nh=clamp(dot(n,h),0.,1.),vh=clamp(dot(view,h),0.,1.);
    double a2=sq(max(.002,sq(m.rough)));
    double D=a2/(kPi*sq(1+nh*nh*(a2-1)));
    double g=nl*sqrt(nv*nv*(1-a2)+a2)+nv*sqrt(nl*nl*(1-a2)+a2);
    double F=.04+.96*pow(1-vh,5);
    out.spec=E*(nl*F*D*.5/max(1e-7,g));
    out.other=out.other+m.base*E*(nl*(1-F)/kPi);
    return out;
}