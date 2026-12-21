// Private CPU geometry control. Extract prepare.cpp:283–307 into stock.inc.
// Coordinate origin at viewport centre; screen y increases downwards.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

using std::abs;
using std::max;
using std::min;
struct P {
  double x,y;
  P operator+(P b) const { return {x+b.x,y+b.y}; }
  P operator-(P b) const { return {x-b.x,y-b.y}; }
  P operator*(double q) const { return {q*x,q*y}; }
};
double dot(P a,P b) { return a.x*b.x+a.y*b.y; }
double cross(P a,P b) { return a.x*b.y-a.y*b.x; }
struct Matrix {
  P x,y;
  P operator()(P v) const { return {dot(x,v),dot(y,v)}; }
  Matrix inverse() const {
    double d=cross(x,y);
    if (!std::isfinite(d)||abs(d)<1e-9) throw std::domain_error("bad basis");
    return {{y.y/d,-x.y/d},{-y.x/d,x.x/d}};
  }
};
struct M4 {
  double m[4][4]{};
  double at(int i,int j) const { return m[i][j]; }
};
#include "stock.inc"

constexpr int half=32;
constexpr std::array<P,4> corners{{{-1,-1},{1,-1},{1,1},{-1,1}}};
constexpr std::array<P,4> offsets{{{-.125,-.375},{.375,-.125},{-.375,.125},{.125,.375}}};
struct Pose {
  Matrix a; P centre,g;
  double w(P p) const { return 1+dot(g,p-centre); }
  P at(P p) const { return a(p-centre)*(1/w(p)); }
  P slope(P p,P v) const { return (a(v)-at(p)*dot(g,v))*(1/w(p)); }
  M4 clip() const {
    // Inverse of at: p = centre + B u / (1 - g dot B u), B = inv(a).
    auto b=a.inverse();
    M4 m;
    for (int i=0;i<2;++i) {
      auto v=b(i ? P{0,1} : P{1,0});
      m.m[3][i]=-dot(g,v);
      m.m[0][i]=(v.x+centre.x*m.m[3][i])/half;
      m.m[1][i]=-(v.y+centre.y*m.m[3][i])/half;
    }
    m.m[3][3]=1;
    m.m[0][3]=centre.x/half;
    m.m[1][3]=-centre.y/half;
    return m;
  }
};

// The footprint parallelogram clipped to the actual ink square,
// independent of the proxy and of the local path coordinate system.
double fraction(const Pose& h,P p,P radius) {
  P centre=h.at(p), dx=h.slope(p,{1,0}), dy=h.slope(p,{0,1});
  std::vector<P> poly;
  for (auto c:corners) poly.push_back(centre+(dx*c.x+dy*c.y)*.5);
  for (P n:{P{1,0},P{-1,0},P{0,1},P{0,-1}}) {
    std::vector<P> out;
    for (size_t i=0;i<poly.size();++i) {
      P u=poly[i], v=poly[(i+1)%poly.size()];
      double lo=dot(n,u)-abs(dot(n,radius)), hi=dot(n,v)-abs(dot(n,radius));
      if (lo<=0) out.push_back(u);
      if ((lo<=0)!=(hi<=0)) out.push_back(u+(v-u)*(lo/(lo-hi)));
    }
    poly.swap(out);
  }
  double area=0;
  for (size_t i=2;i<poly.size();++i) area+=cross(poly[i-1]-poly[0],poly[i]-poly[0]);
  return .5*abs(area/cross(dx,dy));
}

using Poses=std::array<Pose,8>;
struct Quad {
  Matrix from_plane;
  std::array<float,4> box;
  bool covers(P u) const {
    auto p=from_plane(u);
    return p.x>box[0] && p.x<box[2] && p.y>box[1] && p.y<box[3];
  }
};
Quad stock(Matrix basis,P radius,const Poses& steps) {
  P span{0,0};
  for (auto c:corners) {
    P v=basis({radius.x*c.x,radius.y*c.y});
    span={max(span.x,abs(v.x)),max(span.y,abs(v.y))};
  }
  Quad q{basis,{-float(span.x),-float(span.y),float(span.x),float(span.y)}};
  auto a=basis.inverse();
  float xf[6]{float(a.x.x),float(a.y.x),float(a.x.y),float(a.y.y),0,0};
  double need=0;
  for (auto h:steps) need=max(need,margin(q.box.data(),xf,h.clip(),64,64));
  pad_box(q.box.data(),need);
  return q;
}
Quad candidate(Matrix basis,P radius,const Poses& steps) {
  // Start with the transformed control hull, not the image of a
  // path-axis bounding box (that can grow arbitrarily under shear).
  const auto to_plane=basis.inverse();
  auto up=[](double x) { return std::nextafter(float(x),std::numeric_limits<float>::infinity()); };
  P hull{}, pad{};
  for (auto c:corners) {
    P v=to_plane(basis({radius.x*c.x,radius.y*c.y}));
    hull={max(hull.x,abs(v.x)),max(hull.y,abs(v.y))};
  }
  for (const Pose& h:steps) {
    auto bound_pad=[&](P lo,P hi) {
      // At = N/w. Each derivative has an affine numerator. Bound the
      // L1 row norms across the viewport before dividing by minimum w².
      double wmin=std::numeric_limits<double>::infinity();
      P rows{};
      for (P corner:corners) {
        const P point{corner.x<0 ? lo.x : hi.x,corner.y<0 ? lo.y : hi.y};
        const double w=h.w(point);
        if (!(w>0)) throw std::domain_error("inverse horizon");
        wmin=min(wmin,w);
        const P numerator=h.a(point-h.centre);
        auto bound=[&](P row,double n) {
          P d=row*w-h.g*n;
          return abs(d.x)+abs(d.y);
        };
        rows={max(rows.x,bound(h.a.x,numerator.x)),max(rows.y,bound(h.a.y,numerator.y))};
      }
      // Filter radius 1/2, lane offset <=3/8. Keep the remaining 1/8 as slack.
      return rows*(1/(wmin*wmin));
    };
    const P broad=hull+bound_pad({-half,-half},{half,half});
    const M4 m=h.clip();
    P lo{half,half},hi{-half,-half};
    for (P c:corners) {
      auto row=[&](int i){ return m.m[i][0]*up(broad.x)*c.x+m.m[i][1]*up(broad.y)*c.y+m.m[i][3]; };
      if (!(max(abs(row(0)),abs(row(1)))<row(3))) throw std::domain_error("outside unclipped fixture");
      const P p{half*row(0)/row(3),-half*row(1)/row(3)};
      lo={min(lo.x,p.x),min(lo.y,p.y)};
      hi={max(hi.x,p.x),max(hi.y,p.y)};
    }
    // All required sample positions lie in this projection. Include
    // their centres too, then bound both the derivative at the centre
    // and the intervening segment on just this subdomain.
    const P slack{.375,.375};
    const P tight=bound_pad(lo-slack,hi+slack);
    pad={max(pad.x,tight.x),max(pad.y,tight.y)};
  }
  const float x=up(hull.x+pad.x),y=up(hull.y+pad.y);
  // A shared eight-pose box can be wider than any given pose needs.
  for (const Pose& h:steps) {
    const M4 m=h.clip();
    for (P c:corners) {
      auto row=[&](int i){ return m.m[i][0]*x*c.x+m.m[i][1]*y*c.y+m.m[i][3]; };
      if (!(max(abs(row(0)),abs(row(1)))<row(3))) throw std::domain_error("outside shared domain");
    }
  }
  return {{{1,0},{0,1}}, {-x,-y,x,y}};
}
struct Bill {
  int exposed=0, lanes=0, holes=0, oldHoles=0, oldLaunch=0, launch=0, lostPicks=0;
};
#include "viewport.h"
#include "slab.h"
#include "stack-study.h"
#include "stack-rings.h"
#include "stack-sheet.h"
#include "stack-rows.h"
#ifdef CROSSING_STUDY
#include "cross-world.h"
#include "cross-edge.h"
#include "cross-audit.h"
#include "cross-edit.h"
int main(){
  try {
    stack::trial::EdgeStudy::controls();
    stack::trial::CrossEdit{}.run();
    stack::trial::checkWorld();
    stack::trial::crossCutControls();
    stack::trial::crossAreaControls();
    for(int i:{0,1,2,3})stack::trial::audit(i);
    std::cout<<"crossPASS\n";
  } catch(const std::exception& e){
    std::cerr<<"crossFAIL "<<e.what()<<'\n';
    return 1;
  }
}
#else
int main() {
  const Matrix identity{{1,0},{0,1}};
  const std::array<Matrix,6> paths{{identity,{{2,0},{0,1}},{{1,0},{0,2}},{{1,-1},{1,1}},
                                    {{1,32},{0,1}},{{-1,0},{0,1}}}};
  Bill total;
  bool overdraw=false;
  for (int scenario=0;scenario<3;++scenario) {
    Bill b;
    Poses steps{};
    for (int k=0;k<8;++k) {
      double t=k/7., angle=scenario ? .5*t : 0.;
      double c=cos(angle),s=sin(angle);
      steps[k]={{{c,s},{-s,c}},scenario?P{.5+6*t,.5-4*t}:P{.5,.5},
                scenario==2?P{.005*t,-.003}:P{}};
    }
    for (P r:{P{11./64,11./64},P{5./64,1.625},P{2.5,3.5}}) {
      std::vector<Quad> old,now;
      for (auto basis:paths) {
        old.push_back(stock(basis,r,steps));
        now.push_back(candidate(basis,r,steps));
      }
      for (auto h:steps) for (int y=-half;y<half;++y) for (int x=-half;x<half;++x) {
        const P p{x+.5,y+.5};
        const bool ink=fraction(h,p,r)>=1./16384;
        b.exposed+=ink;
        for (size_t j=0;j<4;++j) {
          P u=h.at(p+offsets[j]);
          for (size_t i=0;i<paths.size();++i) {
            bool before=old[i].covers(u), after=now[i].covers(u);
            b.oldLaunch+=before; b.launch+=after;
            if (!ink) continue;
            ++b.lanes;
            b.oldHoles+=!before; b.holes+=!after; b.lostPicks+=!j&&!after;
          }
        }
      }
    }
    std::cout<<"case="<<scenario<<" pixelPoses="<<b.exposed<<" required="<<b.lanes
             <<" holes="<<b.oldHoles<<"->"<<b.holes<<" missingSample0="<<b.lostPicks
             <<" launch="<<b.oldLaunch<<"->"<<b.launch<<'\n';
    if (!b.oldHoles || !b.exposed) return 2;
    total.holes+=b.holes;
    overdraw|=b.launch>b.oldLaunch;
  }
  Poses unsafe{};
  unsafe.fill({identity,{0,0},{.04,0}});
  bool refused=false;
  try { (void)candidate(identity,{1,1},unsafe); } catch (const std::domain_error&) { refused=true; }
  std::cout<<"missing="<<total.holes<<" horizonRefused="<<refused<<'\n';
  if (overdraw) std::cerr<<"projection widened launch beyond the ordinary arm\n";
  if (total.holes || !refused || overdraw) return 1;
  if (const int status=screen::test()) return status;
  slab::test();
  stack::trial::run();
  stack::trial::ringStudy();
  stack::trial::sheet();
  stack::trial::modelStudy();
  return 0;
}
#endif
