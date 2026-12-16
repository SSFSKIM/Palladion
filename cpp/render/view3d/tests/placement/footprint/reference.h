#pragma once
#include <OpenColorIO/OpenColorIO.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string_view>
#include <vector>
namespace fp {
namespace oc = OCIO_NAMESPACE;
constexpr double pi = std::numbers::pi;
constexpr double opacity = .75;
constexpr double irradiance = .03 / 1.2;

void require(bool ok, const char* why) {
  if (!ok) throw std::runtime_error(why);
}

struct XY { double x, y; };
struct V { double x, y, z; };
struct Film {
  double area = 0, energy = 0;  // before opacity
  double code() const {
    if (area == 0) return 0;
    static const auto cpu = [] {
      auto cfg = oc::Config::CreateFromFile("cpp/render/frame/colour/agx.ocio");
      auto t = oc::DisplayViewTransform::Create();
      t->setSrc("Linear Rec.709 (sRGB)");
      t->setDisplay("sRGB - Display");
      t->setView("AgX");
      return cfg->getProcessor(t)->getOptimizedCPUProcessor(
          oc::BIT_DEPTH_F32, oc::BIT_DEPTH_F32, oc::OPTIMIZATION_LOSSLESS);
    }();
    const auto q = float(energy / area);
    float rgb[] = {q,q,q};
    cpu->applyRGB(rgb);
    const double e = rgb[0];
    const double b = opacity * area * (e <= .04045 ? e/12.92 : std::pow((e+.055)/1.055,2.4));
    return 255 * (b <= .0031308 ? 12.92*b : 1.055*std::pow(b,1/2.4)-.055);
  }
};
Film mix(Film a, Film b) { return { .5*(a.area+b.area), .5*(a.energy+b.energy) }; }

// Width .5, rotation about the strip middle. Axial parameters determine
// the two endpoint normals; transverse variation tests a full-rank field.
struct Scene {
  const char* name;
  double rough = .10, left = -.2, right = .2;
  double degrees = 0, crossSlope = 0, crossOffset = 0;
  double wall = .25, wallTilt = 0;
  double bend = 0; // optional nonlinear truth invisible to endpoint interpolation
};

struct Plane { double a, b, edge; }; // a*x+b*y >= edge
struct Shot {
  Scene s;
  double c, d, lz, rz;
  explicit Shot(Scene scene) : s(scene), c(std::cos(s.degrees*pi/180)), d(std::sin(s.degrees*pi/180)),
      lz(std::sqrt(1-s.left*s.left)), rz(std::sqrt(1-s.right*s.right)) {}
  std::array<Plane,3> bounds() const {
    const double b = .25*c + .5*d - .25;
    const double k = s.wallTilt;
    return {{{c,d,b}, {-c,-d,-.5-b}, {c-k*d,d+k*c,b+s.wall+k*(.5*c-.25*d)}}};
  }
  V normal(double x, double y) const {
    const double t = 2*((x-.25)*c + (y-.5)*d + .25);
    const double v = (y-.5)*c - (x-.25)*d;
    return {s.left + (s.right-s.left)*t + s.bend*t*(1-t),
            s.crossOffset + s.crossSlope*v, lz + (rz-lz)*t};
  }
  double radiance(double x, double y) const {
    const auto n = normal(x,y);
    const double q = n.z / std::sqrt(n.x*n.x + n.y*n.y + n.z*n.z);
    const double a2 = std::pow(s.rough,4);
    const double f = 1 - q*q*(1-a2);
    const double D = a2 / (pi*f*f);
    const double visibility = .25 / (q*std::sqrt(q*q*(1-a2) + a2));
    return irradiance * q * (.01*.96/pi + .04*D*visibility);
  }
};

// Independent scanline intersection, no polygon, no derivative model.
// Choose the longer projected normal axis for inner integration. Each
// line clips directly to the two strip edges and the optional wall.
Film dense(const Shot& shot, bool wall, int n) {
  bool swap = std::abs(shot.d) > std::abs(shot.c);
  // Interpolate signed distances between scanline endpoints, not
  // the half-plane coefficients used by the polygon estimator.
  auto gaps=[&](double x, double y) {
    if (swap) std::swap(x,y);
    const double u=(x-.25)*shot.c+(y-.5)*shot.d+.25;
    const double v=(y-.5)*shot.c-(x-.25)*shot.d;
    return std::array<double,3>{u,.5-u,u+shot.s.wallTilt*v-shot.s.wall};
  };
  Film f;
  for (int j = 0; j < n; ++j) {
    const double y = (j+.5)/n;
    double lo=0, hi=1;
    auto start=gaps(0,y), end=gaps(1,y);
    for (int k=0; k<2+wall; ++k) {
      if (start[k]<0 && end[k]<0) {hi=-1; break;}
      if (start[k]<0) lo=std::max(lo,start[k]/(start[k]-end[k]));
      if (end[k]<0) hi=std::min(hi,start[k]/(start[k]-end[k]));
    }
    if (hi <= lo) continue;
    int m=std::max(1,int(std::ceil((hi-lo)*n)));
    double sum=0;
    for (int i=0; i<m; ++i) {
      // Two-point Gauss avoids a large bias when the glossy peak
      // falls just outside a clipped endpoint.
      for (double delta : {-.28867513459481287,.28867513459481287}) {
        double x=lo+(hi-lo)*((i+.5+delta)/m);
        sum += .5*(swap ? shot.radiance(y,x) : shot.radiance(x,y));
      }
    }
    f.area += (hi-lo)/n;
    f.energy += sum/m*((hi-lo)/n);
  }
  return f;
}

unsigned mask(const Shot& shot, bool wall, double& energy) {
  constexpr XY lanes[] = {{.375,.125},{.875,.375},{.125,.625},{.625,.875}};
  auto limits = shot.bounds();
  unsigned bits = 0;
  energy=0;
  for (int i=0; i<4; ++i) {
    auto [x,y] = lanes[i];
    bool hit=true;
    for (int k=0; k<2+wall; ++k) {
      auto [a,b,edge]=limits[k];
      hit &= a*x+b*y>=edge;
    }
    if (hit) { bits |= 1u<<i; energy+=.25*shot.radiance(x,y); }
  }
  return bits;
}
}  // namespace fp
