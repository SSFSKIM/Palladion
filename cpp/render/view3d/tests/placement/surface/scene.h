#pragma once
#include <OpenColorIO/OpenColorIO.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

namespace ribbon {
using std::vector;
using std::array;
using I=std::int64_t;
constexpr double pi=std::numbers::pi;
namespace oc=OCIO_NAMESPACE;
void require(bool ok,const char* message) {if (!ok) throw std::runtime_error(message);}
struct Surface {
    double rough=.1, left=-.2, right=.2, bend=0;
    int waves=0, divisions=256;
};
struct N {double x,z; double slope() const {return x/z;}};
N lerp(N a,N b,double t) {return {std::lerp(a.x,b.x,t),std::lerp(a.z,b.z,t)};}
struct Mesh {
    Surface s;
    vector<N> vertex;
    explicit Mesh(Surface spec):s(spec) {
        // Resubdivision keeps the endpoint interpolant in the flat case.
        // Otherwise normals vary per source row and interpolate between rows.
        for (int i=0;i<=s.divisions;++i) {
            double u=double(i)/s.divisions;
            double x=std::lerp(s.left,s.right,u)+s.bend*std::sin(2*pi*s.waves*u);
            double z=s.bend==0 ? std::lerp(std::sqrt(1-s.left*s.left),std::sqrt(1-s.right*s.right),u)
                               : std::sqrt(1-x*x);
            require(z>.5 && s.rough>=.045,"outside trial family");
            vertex.push_back({x,z});
        }
    }
    N at(double u) const {
        double f=std::clamp(u,0.,1.)*s.divisions;
        int i=std::min(int(f),s.divisions-1);
        return lerp(vertex[i],vertex[i+1],f-i);
    }
    // Direct BRDF control. L=V=H along z, no emission or environment,
    // illuminance .03, pre-exposure 1/1.2, dielectric, base gray .01.
    double light(double u) const {
        auto [x,z]=at(u);
        double q=z/std::sqrt(x*x+z*z), a2=std::pow(s.rough,4);
        double d=1-q*q*(1-a2);
        double ggx=a2/(pi*d*d);
        double smith=.25/(q*std::sqrt(q*q*(1-a2)+a2));
        return .025*q*(.0096/pi+.04*ggx*smith);
    }
};
struct Motion {
    // x = base + width*u + shear*y + speed*t. An opaque black wall
    // leaves x >= cut + tilt*y + travel*t. y,t in the unit square.
    double width,base,shear,speed,cut,tilt,travel;
    Motion at(int frame) const {
        auto a=*this;
        a.base+=2*frame*speed;
        a.cut+=2*frame*travel;
        return a;
    }
    bool touches(double x) const {
        double hi=base+width+std::max(0.,shear)+std::max(0.,speed);
        double lo=std::max(base+std::min(0.,shear)+std::min(0.,speed),
                           cut+std::min(0.,tilt)+std::min(0.,travel));
        return hi>x && lo<x+1 && lo<hi;
    }
};
struct Film {
    double area=0,energy=0;
    double code() const {
        if (area<1e-14) return 0;
        static const auto cpu=[] {
            auto cfg=oc::Config::CreateFromFile("cpp/render/frame/colour/agx.ocio");
            auto t=oc::DisplayViewTransform::Create();
            t->setSrc("Linear Rec.709 (sRGB)");
            t->setDisplay("sRGB - Display");
            t->setView("AgX");
            return cfg->getProcessor(t)->getOptimizedCPUProcessor(
                oc::BIT_DEPTH_F32,oc::BIT_DEPTH_F32,oc::OPTIMIZATION_LOSSLESS);
        }();
        float q=float(std::max(0.,energy/area));
        float rgb[]={q,q,q};
        cpu->applyRGB(rgb);
        double e=rgb[0];
        double b=.75*area*(e<=.04045 ? e/12.92 : std::pow((e+.055)/1.055,2.4));
        return 255*(b<=.0031308 ? 12.92*b : 1.055*std::pow(b,1/2.4)-.055);
    }
};
struct Build {I nodes=0, spans=0, lights=0; int attempts=0;};
struct Work {I planes=0,cells=0,fans=0,loads=0,comparisons=0,local=0,pointHits=0,pointTests=0;};
} // namespace ribbon
