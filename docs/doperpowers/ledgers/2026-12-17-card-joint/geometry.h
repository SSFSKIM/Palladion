// CPU-only screen-space polygon model. Counter-clockwise clipping polygons.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <numbers>
#include <string>
#include <vector>
using namespace std;
using I=int64_t;
constexpr double pi=numbers::pi;
struct P {
    double x,y;
    P operator+(P b)const{return {x+b.x,y+b.y};}
    P operator-(P b)const{return {x-b.x,y-b.y};}
    P operator*(double k)const{return {x*k,y*k};}
    bool operator==(const P&)const=default;
};
using Poly=vector<P>;
using Shape=vector<Poly>;
double cross(P a,P b){return a.x*b.y-a.y*b.x;}
double side(P a,P b,P c){return cross(b-a,c-a);}
Poly box(double x,double y,double w=1,double h=1){
    return {{x,y},{x+w,y},{x+w,y+h},{x,y+h}};
}
double signedArea(const Poly& p){
    double a=0;
    for(size_t j=2;j<p.size();j++)a+=side(p[0],p[j-1],p[j]);
    return a*.5;
}
double mass(const Shape& g){
    double a=0;
    for(auto& p:g)a+=signedArea(p);
    return abs(a);
}
Poly hull(Poly v){
    sort(v.begin(),v.end(),[](P a,P b){return a.x==b.x?a.y<b.y:a.x<b.x;});
    v.erase(unique(v.begin(),v.end()),v.end());
    Poly p;
    for(int d=0;d<2;d++){
        auto n=p.size();
        for(auto a:v){
            while(p.size()>=n+2 && side(p[p.size()-2],p.back(),a)<=0)p.pop_back();
            p.push_back(a);
        }
        p.pop_back();reverse(v.begin(),v.end());
    }
    assert(p.size()>=3 && signedArea(p)>0);
    return p;
}
template<class F> Poly cut(const Poly& p,F distance,I* visited=nullptr){
    Poly q;
    if(p.empty())return q;
    q.reserve(p.size()+2);
    if(visited)*visited+=p.size();
    auto a=p.back();double fa=distance(a);
    for(auto b:p){
        double fb=distance(b);
        if((fa<0)!=(fb<0))q.push_back(a+(b-a)*(fa/(fa-fb)));
        if(fb>=0)q.push_back(b);
        a=b;fa=fb;
    }
    return q;
}
Poly clip(Poly p,const Poly& w,I* cost=nullptr){
    auto a=w.back();
    for(auto b:w){
        p=cut(p,[&](P q){return side(a,b,q);},cost);
        if(p.empty())break;
        a=b;
    }
    return p;
}
Shape clip(const Shape& g,const Poly& w,I* cost=nullptr){
    Shape a;
    for(auto& p:g){
        auto q=clip(p,w,cost);
        if(q.size()>=3)a.push_back(move(q));
    }
    return a;
}
bool inside(const Poly& w,P p){
    auto a=w.back();
    for(auto b:w){
        if(side(a,b,p)<0)return false;
        a=b;
    }
    return true;
}
int winding(const Shape& g,P p){
    int s=0;
    for(auto& ring:g){
        P a=ring.back();
        for(auto b:ring){
            if(a.y<=p.y && p.y<b.y && side(a,b,p)>0)++s;
            if(b.y<=p.y && p.y<a.y && side(a,b,p)<0)--s;
            a=b;
        }
    }
    return s;
}
// A pin-specific reader for the existing licensed coverage outlines.
// Preserve the local y-up orientation; do not take the fixture's line placement.
using Curve4=array<P,4>;
vector<Shape> readGlyphs(int pieces,vector<vector<Curve4>>* curves=nullptr){
    ifstream file("tests/reference/fixtures/f_coverage_glyphs.json");
    string s;
    vector<Shape> out;
    while(getline(file,s)){
        if(!s.starts_with("{\"verbs\":\""))continue;
        auto verbs=s.substr(10,s.find('"',10)-10);
        auto cursor=s.data()+s.find("\"points\":[")+10;
        auto number=[&](){
            uint32_t bits=0;
            auto t=from_chars(cursor,s.data()+s.size(),bits);assert(t.ec==errc{});
            cursor=s.data()+(t.ptr-s.data())+1;
            return double(bit_cast<float>(bits));
        };
        auto point=[&](){return P{number(),number()};};
        Shape g;
        if(curves)curves->emplace_back();
        for(auto op:verbs){
            if(op=='0')g.push_back({point()});
            else if(op=='1')g.back().push_back(point());
            else if(op=='3'){
                auto a=g.back().back(),b=point(),c=point(),d=point();
                if(curves)curves->back().push_back({a,b,c,d});
                for(int j=1;j<=pieces;j++){
                    double t=double(j)/pieces,u=1-t;
                    g.back().push_back(a*(u*u*u)+b*(3*u*u*t)+c*(3*u*t*t)+d*(t*t*t));
                }
            }else assert(op=='4');
        }
        assert(!g.empty() && *(cursor-1)==']' && mass(g)>0);
        out.push_back(move(g));
    }
    assert(out.size()==48);return out;
}
// W-3d orbit, target (0,0,1.2), eye radius 7.5, height 3.2. Local
// billboard x along the horizontal tangent, y up. Keep only points
// of the convex bar on the camera side of the glyph plane.
struct Orbit {
    double scale,c,s;
    Orbit(int width,double frame){
        double a=35*pi/180+pi*.5*frame/60;
        c=cos(a);s=sin(a);
        scale=(width*9/16)*.5/tan(20*pi/180);
    }
    P screen(double x,double z,double toward)const{
        double r=7.5-toward,h=z-3.2;
        double d=7.5*r-2*h;
        assert(d>0);
        return {scale*x*hypot(7.5,2.)/d,-scale*(2*r+7.5*h)/d};
    }
    Poly foreground()const{
        auto front=cut(box(-.02,-.02,.04,.04),[&](P p){return c*p.x+s*p.y;});
        Poly q;
        for(auto p:front)for(double z:{0.,3.})
            q.push_back(screen(-s*p.x+c*p.y,z,c*p.x+s*p.y));
        return hull(q);
    }
    Shape project(Shape glyph,double center,double offset)const{
        for(auto& ring:glyph)for(auto& p:ring)
            p=screen((p.x-center+offset)*.16/(34*.683),2.75+p.y*.16/(34*.683),0);
        return glyph;
    }
};
