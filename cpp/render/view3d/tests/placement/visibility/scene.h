#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>

namespace vis {
using std::vector;
using std::array;
using Count = std::int64_t;
struct P {
    double x,y;
    P operator+(P b) const {return {x+b.x,y+b.y};}
    P operator-(P b) const {return {x-b.x,y-b.y};}
    P operator*(double t) const {return {x*t,y*t};}
    double cross(P b) const {return x*b.y-y*b.x;}
};
struct Vertex { P p; double z; };
struct Tri {
    Vertex v[3];
    bool opaque;
    int draw;
};
using Scene=vector<Tri>;
struct Plane {
    double a,b,c;
    double operator()(P p) const {return a*p.x+b*p.y+c;}
    double lo() const {return c+std::min(0.,a)+std::min(0.,b);}
    double hi() const {return c+std::max(0.,a)+std::max(0.,b);}
    Plane operator-(Plane f) const {return {a-f.a,b-f.b,c-f.c};}
};
Tri triangle(P a,P b,P c,Plane z={0,0,.5},bool solid=false,int draw=0) {
    if ((b-a).cross(c-a)<0) std::swap(b,c);
    return {{{a,z(a)},{b,z(b)},{c,z(c)}},solid,draw};
}
void require(bool ok,const char* why) {if (!ok) throw std::runtime_error(why);}

struct Mass {
    double area=0,x=0,y=0;
    void add(P p,double a) {area+=a; x+=p.x*a; y+=p.y*a;}
    double distance(Mass f) const {
        return std::max({std::abs(area-f.area),std::abs(x-f.x),std::abs(y-f.y)});
    }
};
constexpr P samples[4]={{.375,.125},{.875,.375},{.125,.625},{.625,.875}};

// Point baseline and independent high-density checks: barycentric hit
// and depth directly from projected vertices, no clipping planes or bins.
bool hit(const Tri& t,P p,double& z) {
    auto a=t.v[0],b=t.v[1],c=t.v[2];
    double A=(b.p-p).cross(c.p-p);
    double B=(c.p-p).cross(a.p-p);
    double C=(a.p-p).cross(b.p-p);
    if (A<0 || B<0 || C<0) return false;
    z=(A*a.z+B*b.z+C*c.z)/(A+B+C);
    return true;
}
Mass reference(const Scene& s,int n) {
    Mass m;
    for (int j=0;j<n;j++) for (int i=0;i<n;i++) {
        P p{(i+.5)/n,(j+.5)/n};
        double z,d;
        if (!hit(s[0],p,z)) continue;
        bool alive=true;
        for (size_t k=1;k<s.size();k++) if (s[k].opaque && hit(s[k],p,d) && d>=z) {
            alive=false; break;
        }
        if (alive) m.add(p,1./(n*n));
    }
    return m;
}
} // namespace vis
