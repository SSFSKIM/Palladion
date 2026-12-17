#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>
#include "pattern.cpp"
using namespace std;
using I=int64_t;
using palladion::render::tier0::standard_pattern;
void require(bool ok,const char* msg) {if(!ok) throw runtime_error(msg);}
struct Pt {double x,y;};
Pt operator+(Pt a,Pt b){return {a.x+b.x,a.y+b.y};}
Pt operator-(Pt a,Pt b){return {a.x-b.x,a.y-b.y};}
Pt operator*(Pt a,double b){return {a.x*b,a.y*b};}
double cross(Pt a,Pt b){return a.x*b.y-a.y*b.x;}
using Poly=vector<Pt>;
struct M {double a=0,x=0,y=0;};
M operator+(M a,M b){return {a.a+b.a,a.x+b.x,a.y+b.y};}
M operator-(M a,M b){return {a.a-b.a,a.x-b.x,a.y-b.y};}
M operator*(M a,double s){return {a.a*s,a.x*s,a.y*s};}
double norm(M a){return max({abs(a.a),abs(a.x),abs(a.y)});}
struct Cost {
    I clips=0,vertices=0,wedges=0,edges=0,empties=0;
};
template<class H> Poly clip(const Poly& p,H h,Cost& c) {
    Poly out;
    if(p.empty()) return out;
    c.clips++;c.vertices+=p.size();
    Pt a=p.back();
    double l=h(a);
    for(auto b:p) {
        double r=h(b);
        if((l<0)!=(r<0)) out.push_back(a+(b-a)*(l/(l-r)));
        if(r>=0) out.push_back(b);
        a=b;l=r;
    }
    return out;
}
Poly box(double x,double y,double w=1,double h=1) {
    return {{x,y},{x+w,y},{x+w,y+h},{x,y+h}};
}
M moment(const Poly& p,Pt origin) {
    M z;
    for(size_t i=1;i+1<p.size();i++) {
        double a=cross(p[i]-p[0],p[i+1]-p[0])/2;
        Pt c=(p[i]+p[i+1]+p[0])*(1./3)-origin;
        z=z+M{a,a*c.x,a*c.y};
    }
    return z;
}
struct Edge {Pt a,b;int sign;};
vector<Edge> contour(const Poly& p,int weight=1) {
    vector<Edge> e;
    for(size_t j=0;j<p.size();j++) {
        Pt a=p[j],b=p[(j+1)%p.size()];
        if(a.y==b.y) continue;
        int s=weight;
        if(a.y<b.y) s=-s;
        else swap(a,b);
        e.push_back({a,b,s});
    }
    return e;
}
struct Joint {M full,visible;};
