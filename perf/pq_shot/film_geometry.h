// Private CPU oracle. The winding belongs to a draw, not a contour,
// strip, point mask, owner or quantized coverage record.
#pragma once
#include "transmission.h"
#include "palladion/curve/flatten.h"
#include "palladion/render/tier0/display_list.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
#include <utility>

namespace pqfilm::geometry {
using std::size_t;
using F=long double;
struct V { F x,y; size_t in=0; }; // carrier of the incoming polygon edge
struct Line { V a,b; };
struct Face { F t; std::vector<V> polygon; };
struct Moments {
  F a=0,x=0,y=0;
  void add(Moments m,F t=1) { a+=t*m.a; x+=t*m.x; y+=t*m.y; }
  F defect() const { return std::max({std::abs(a-1),std::abs(x-.5L),std::abs(y-.5L)}); }
};

class Partition {
  using Seg=palladion::curve::Segment;
  using Rule=palladion::render::tier0::FillRule;
  static constexpr F eps=std::numeric_limits<F>::epsilon();
  static constexpr V square[]={{0,0,3},{1,0,0},{1,1,1},{0,1,2}};
  std::vector<Line> lines{{square[0],square[1]},{square[1],square[2]},
                          {square[2],square[3]},{square[3],square[0]}};
  static bool same(V a,V b) { return a.x==b.x && a.y==b.y; }
  static F tail(F x,F y,F d) {
    const F z=x-d;
    return (x-(d+z))+(z-y);
  }
  int side(Line l,V p) {
    const auto [a,b]=l;
    if (same(p,a)||same(p,b)) return 0;
    const F x=b.x-a.x,y=b.y-a.y,u=p.x-a.x,v=p.y-a.y;
    if ((!x&&!u)||(!y&&!v)) return 0;
    const F left=x*v,right=y*u,d=left-right;
    if (std::abs(d)>16*eps*(std::abs(left)+std::abs(right))) return d>0 ? 1 : -1;
    if (left==right && left!=0 && !tail(b.x,a.x,x) && !tail(b.y,a.y,y) &&
        !tail(p.x,a.x,u) && !tail(p.y,a.y,v) &&
        std::fma(x,v,-left)==std::fma(y,u,-right)) return 0;
    failure="sign";
    return 0;
  }
  // Separating axes for an actual segment and the open square. Do
  // not count a tangent or a support whose finite leg stops short.
  bool contact(Line l) {
    const auto [a,b]=l;
    if (same(a,b) || std::max(a.x,b.x)<=0 || std::min(a.x,b.x)>=1 ||
        std::max(a.y,b.y)<=0 || std::min(a.y,b.y)>=1) return false;
    bool plus=false,minus=false;
    for (V p:square) {
      const int s=side(l,p);
      plus|=s>0; minus|=s<0;
    }
    return plus&&minus;
  }

  // Intersect the original carriers in one order, not successively
  // shortened edges: both neighbours then get the same vertex.
  V hit(Line l,Line k) {
    for (V p:{l.a,l.b}) if (same(p,k.a)||same(p,k.b)) return p;
    const F x=l.b.x-l.a.x,y=l.b.y-l.a.y,u=k.b.x-k.a.x,v=k.b.y-k.a.y;
    const F d=x*v-y*u;
    if (!(std::abs(d)>16*eps*(std::abs(x*v)+std::abs(y*u)))) {
      failure="parallel";
      return {};
    }
    const F t=((k.a.x-l.a.x)*v-(k.a.y-l.a.y)*u)/d;
    return {u==0 ? k.a.x : std::fma(t,x,l.a.x),v==0 ? k.a.y : std::fma(t,y,l.a.y)};
  }

  // Extend each open leg to a line. This refines, never coarsens,
  // the clipped arrangement. Faces remain convex even for hooks,
  // holes, or multiple meetings inside the pixel.
  void split(Line l) {
    for (size_t j=4;j<lines.size();++j)
      if (!side(lines[j],l.a) && !side(lines[j],l.b)) return;
    const size_t cut=lines.size(),n=faces.size();
    if (cut>=260) { failure="supports"; return; }
    lines.push_back(l);
    std::vector<int> signs;
    for (size_t j=0;j<n && !failure;++j) {
      const auto& f=faces[j];
      const auto& poly=f.polygon;
      signs.clear();
      bool plus=false,minus=false;
      for (V p:poly) {
        const int s=side(l,p);
        signs.push_back(s);
        plus|=s>0; minus|=s<0;
      }
      if (!(plus&&minus)) continue;
      if (faces.size()>=2048) { failure="faces"; return; }
      Face pos{f.t,{}},neg{f.t,{}};
      int prev=signs.back();
      for (size_t i=0;i<poly.size();++i) {
        const V b=poly[i];
        const int s=signs[i];
        if (s*prev<0) {
          V p=hit(lines[b.in],l);
          p.in=prev>0 ? b.in : cut;
          pos.polygon.push_back(p);
          p.in=prev<0 ? b.in : cut;
          neg.polygon.push_back(p);
        }
        if (s>=0) pos.polygon.push_back({b.x,b.y,prev<0 && !s ? cut : b.in});
        if (s<=0) neg.polygon.push_back({b.x,b.y,prev>0 && !s ? cut : b.in});
        prev=s;
      }
      if (pos.polygon.size()<3 || neg.polygon.size()<3) { failure="split"; return; }
      faces[j]=std::move(pos);
      faces.push_back(std::move(neg));
    }
  }

  static Line local(const Seg& s,int x,int y) {
    return {{F(s.x0)-x,F(s.y0)-y},{F(s.x1)-x,F(s.y1)-y}};
  }
  bool inside(std::span<const Seg> row,Rule rule,int x,int y,V p) {
    int winding=0;
    for (const auto& s:row) {
      Line l=local(s,x,y);
      if ((l.a.y>p.y)==(l.b.y>p.y)) continue;
      const int sign=side(l,p);
      if (!sign) { failure="winding"; return false; }
      if ((sign>0)==(l.b.y>l.a.y)) winding+=sign;
    }
    return rule==Rule::NonZero ? winding!=0 : winding%2!=0;
  }

  // A local fan avoids subtracting large shoelace terms on tiny caps.
  // Require strict turns, including after narrowing. A failed face
  // invalidates the step; never remove it and renormalize the rest.
  static Moments moments(const auto& poly) {
    Moments m;
    const size_t n=poly.size();
    auto point=[&](size_t i) { return V{poly[i%n].x,poly[i%n].y}; };
    const V o=point(0);
    for (size_t i=0;i<n;++i) {
      const V a=point(i),b=point(i+1),c=point(i+2);
      if (!(a.x>=0 && a.x<=1 && a.y>=0 && a.y<=1 &&
            (b.x-a.x)*(c.y-a.y)>(b.y-a.y)*(c.x-a.x))) return {};
      if (!i || i+1==n) continue;
      const F area=((a.x-o.x)*(b.y-o.y)-(a.y-o.y)*(b.x-o.x))*.5L;
      if (!(area>0)) return {};
      m.add({area,area*(o.x+a.x+b.x)/3,area*(o.y+a.y+b.y)/3});
    }
    return m;
  }

 public:
  std::vector<Face> faces{{1,{square[0],square[1],square[2],square[3]}}};
  size_t draws=0,whole=0,legs=0;
  const char* failure=nullptr;
  Moments mass;
  F defect=0;

  // Include the entire row of this draw, not just segments touching
  // the pixel. A path surrounding the pixel can have no contacts.
  void add(std::span<const Seg> row,float opacity,Rule rule,int x=0,int y=0) {
    if (failure || opacity==0) return;
    if (!(opacity>0 && opacity<=1)) { failure="opacity"; return; }
    const size_t before=legs;
    for (const auto& s:row) {
      Line l=local(s,x,y);
      if (contact(l)) { ++legs; split(l); }
      if (failure) return;
    }
    const bool uniform=legs==before;
    const bool solid=uniform && inside(row,rule,x,y,{.5L,.5L});
    if (uniform && !solid) return;
    size_t painted=0;
    for (auto& f:faces) {
      if (!uniform) {
        V p{};
        for (V v:f.polygon) { p.x+=v.x; p.y+=v.y; }
        p.x/=f.polygon.size(); p.y/=f.polygon.size();
        if (!inside(row,rule,x,y,p)) continue;
      }
      ++painted;
      const F old=f.t;
      f.t*=1-F(opacity);
      if (old>0 && (!(f.t<old) || (!f.t && opacity<1))) failure="attenuation";
    }
    draws+=painted>0;
    whole+=painted==faces.size();
  }

  bool emit(Step& s) {
    s.cells.clear();
    mass={};
    Moments total,wire;
    for (const auto& f:faces) {
      if (failure) break;
      auto& c=s.cells.emplace_back();
      c.t=double(f.t);
      for (V p:f.polygon) c.polygon.push_back({double(p.x),double(p.y)});
      const auto a=moments(f.polygon),b=moments(c.polygon);
      if (!(a.a>0 && b.a>0) || (f.t>0 && !(double(b.a)*c.t>0)) ||
          (f.t<1 && c.t==1)) { failure="narrow"; break; }
      total.add(a); wire.add(b);
      mass.add(a,f.t);
    }
    defect=std::max(total.defect(),wire.defect());
    if (!failure && !(defect<1e-12L)) failure="partition";
    if (!failure) return true;
    s.cells.clear(); faces.clear(); mass={};
    return false;
  }
};
} // namespace pqfilm::geometry
