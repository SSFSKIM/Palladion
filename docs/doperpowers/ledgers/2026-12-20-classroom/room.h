#pragma once
// Private CPU control, NovaZeeke's Japanese Classroom (CC BY 3.0).
// Geometry and full notice: 01fd2283d:perf/c11/library/classroom/LICENSE.txt.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace room {
inline void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
struct V {
    double x=0,y=0,z=0;
    V operator+(V b)const{return {x+b.x,y+b.y,z+b.z};}
    V operator-(V b)const{return {x-b.x,y-b.y,z-b.z};}
    V operator-()const{return {-x,-y,-z};}
    V operator*(double s)const{return {x*s,y*s,z*s};}
    V operator*(V b)const{return {x*b.x,y*b.y,z*b.z};}
    V operator/(double s)const{return {x/s,y/s,z/s};}
    V& operator+=(V b){return *this=*this+b;}
    double operator[](int k)const{return k==0?x:k==1?y:z;}
};
inline V operator*(double s,V a){return a*s;}
inline double dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline double dot2(V a){return dot(a,a);}
inline V cross(V a,V b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline V normalize(V a){double n=std::sqrt(dot2(a));return n>0?a/n:V{};}
inline double peak(V a){return std::max({std::abs(a.x),std::abs(a.y),std::abs(a.z)});}
using Pixel=std::pair<int,int>;
using Set=std::set<Pixel>;
struct Triangle {V a,b,c;int mesh;};
struct Mesh {std::string name,material;V color;};
struct Box {
    V lo{1e30,1e30,1e30},hi{-1e30,-1e30,-1e30};
    void add(V p){
        lo={std::min(lo.x,p.x),std::min(lo.y,p.y),std::min(lo.z,p.z)};
        hi={std::max(hi.x,p.x),std::max(hi.y,p.y),std::max(hi.z,p.z)};
    }
};
struct Node {Box box;int begin=0,end=0,right=0;};
struct World {
    std::vector<Triangle> triangles;
    std::vector<Mesh> meshes;
    int target=-1;
    std::vector<int> indices,eraser;
    std::vector<Node> tree;
    explicit World(std::istream&);
};

inline constexpr double nearZ=double(.1f),farZ=1000.;
struct Camera {
    static constexpr int width=1920,height=1080;
    double frame,focal,cx=960; // optional horizontal sensor shift, in pixels
    V eye,right,up,forward;
    explicit Camera(double time):frame(time){
        // Re-evaluate the authored smoothstep and Rz(-5°) Rx(90°-11°u)
        // in double. This is not a replay of a float frame snapshot.
        constexpr double rad=std::numbers::pi/180.;
        const double t=std::clamp((time-30)/240.,0.,1.),u=t*t*(3-2*t),v=1-u;
        eye={-.18-1.02*v*v*v*v*v,-4.8+9.65*u,.77+.40*u+3*u*v*v*v};
        right={std::cos(-5*rad),std::sin(-5*rad),0};
        const V aisle{-right.y,right.x,0},z{0,0,1};
        const double tilt=11*rad*u;
        forward=aisle*std::cos(tilt)-z*std::sin(tilt);
        up=aisle*std::sin(tilt)+z*std::cos(tilt);
        const float fov=float(2*std::atan(std::tan(30*rad)*9/16));
        focal=540/std::tan(.5*fov);
    }
    V ray(double x,double y)const{
        return forward+right*((x-cx)/focal)+up*((540-y)/focal);
    }
};
struct Hit {int face=-1;double depth=0;};
struct RayBill {
    long rays=0,boxes=0,tests=0;
    void print(const char* label)const{
        std::cout<<label<<" rays="<<rays<<" boxes="<<boxes<<" tests="<<tests<<'\n';
    }
};
inline Hit nearest(const World&,const Camera&,V ray,RayBill&);
struct Frame {int f;Set footprint,possible;};
} // namespace room
