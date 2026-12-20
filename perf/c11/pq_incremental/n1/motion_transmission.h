// Private CPU classification of a trusted disjoint convex CCW
// partition of the unit square. No geometry is inferred from Y5.
#pragma once
#include "transmission.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <limits>

namespace pqfilm::reduction {
using std::size_t;
struct Anatomy { size_t draws=0,legs=0,whole=0; };

namespace proof {
using F=long double;
struct V {
  F x,y;
  explicit V(const auto& p):x(p.x),y(p.y) {}
};
constexpr F eps=std::numeric_limits<F>::epsilon();

// Error-free subtraction residual. Only needed to certify collinearity
// of represented vertices in the cancellation case.
inline F tail(F x,F y,F d) {
  const F z=x-d;
  return (x-(d+z))+(z-y);
}
enum class Side { Minus,On,Plus,Unsure };
inline Side side(V a,V b,V p) {
  if ((p.x==a.x && p.y==a.y) || (p.x==b.x && p.y==b.y)) return Side::On;
  const F x=b.x-a.x,y=b.y-a.y,u=p.x-a.x,v=p.y-a.y;
  if ((x==0 && u==0) || (y==0 && v==0)) return Side::On;
  const F l=x*v,r=y*u,d=l-r;
  if (std::abs(d)>16*eps*(std::abs(l)+std::abs(r)) && std::isnormal(d))
    return d>0 ? Side::Plus : Side::Minus;
  // Equal rounded products alone cannot prove equality. Require exact
  // differences and equal product residuals too, away from underflow.
  if (l==r && std::abs(l)>std::numeric_limits<F>::min()/(eps*eps) &&
      tail(b.x,a.x,x)==0 && tail(b.y,a.y,y)==0 &&
      tail(p.x,a.x,u)==0 && tail(p.y,a.y,v)==0 &&
      std::fma(x,v,-l)==std::fma(y,u,-r)) return Side::On;
  return Side::Unsure;
}

struct Bin {
  size_t counts[5]{};
  void add(Kind k) { ++counts[size_t(k)]; }
  void print(int first,const char* name) const {
    std::cout<<"filmClass first="<<first<<" set="<<name
             <<" zero="<<counts[size_t(Kind::Zero)]<<" uniform="<<counts[size_t(Kind::Uniform)]
             <<" line="<<counts[size_t(Kind::Line)]<<" complex="<<counts[size_t(Kind::Complex)]
             <<" uncertain="<<counts[size_t(Kind::Uncertain)]<<'\n';
  }
};
inline bool partial(const Step& s) { return s.raw[3]>0 && s.raw[3]<0x3c00; }
} // namespace proof

class Census {
  using F=proof::F;
  using V=proof::V;
  using Side=proof::Side;
  proof::Bin all,certified,unknown,clear,opaque,many,multi,whole,covered,complexInput;
  size_t submitted=0,faces=0,vertices=0,trials=0,tests=0;
  size_t missing=0,invalid=0,precision=0,three=0,nonlinear=0,representation=0;
  size_t zeroConflict=0,zeroPartial=0;

  // A nonconstant half-plane on a full finite partition must include
  // an interior edge of a darker face on the separator. Enumerating
  // these edges is complete; testing ALL vertices proves containment
  // by convexity, including disjoint components and horizontal seams.
  Kind divide(Step& s,const auto& cells,F lo,F hi) {
    bool ambiguous=false;
    for (const auto& face:cells) {
      if (face.t!=lo) continue;
      const auto& poly=face.polygon;
      for (size_t i=0;i<poly.size();++i) {
        const V a(poly[i]),b(poly[(i+1)%poly.size()]);
        const F x=a.y-b.y,y=b.x-a.x;
        if ((x==0 && (a.y==0 || a.y==1)) || (y==0 && (a.x==0 || a.x==1)) ||
            (x==0 && y==0)) continue;
        ++trials;
        const F norm=std::max(std::abs(x),std::abs(y));
        const double A=double(x/norm),B=double(y/norm),C=double(-(x*a.x+y*a.y)/norm);
        bool wrong=false,unclear=false;
        for (const auto& f:cells) {
          const bool dark=f.t==lo;
          bool interior=false;
          for (const auto& point:f.polygon) {
            ++tests;
            const V p(point);
            const Side side=proof::side(a,b,p);
            if (side==Side::On) continue;
            if (side==Side::Unsure) { unclear=true; continue; }
            if ((side==Side::Plus)!=dark) { wrong=true; break; }
            // Do not silently discard a positive face at the binary64 seam.
            const double exported=A*double(p.x)+B*double(p.y)+C;
            if ((dark ? exported : -exported)<=0) unclear=true;
            interior=true;
          }
          if (wrong) break;
          if (!interior) unclear=true;
        }
        if (wrong) continue;
        if (unclear) { ambiguous=true; continue; }
        const double opacity=double((hi-lo)/hi),scale=double(hi);
        const double retained=(1-opacity)*scale;
        if (!(opacity>0 && opacity<=1 && retained<scale) || (lo>0 && !(retained>0))) {
          ++representation;
          return Kind::Complex;
        }
        s.x=A;s.y=B;s.b=C;s.opacity=opacity;s.scale=scale;
        return Kind::Line;
      }
    }
    if (ambiguous) { ++precision; return Kind::Uncertain; }
    ++nonlinear;
    return Kind::Complex;
  }

  Kind classify(Step& s,const auto& cells,bool trusted,Anatomy anatomy) {
    if (!trusted || cells.empty()) { ++missing; return Kind::Uncertain; }
    F lo=1,hi=0;
    for (const auto& f:cells) {
      if (!(f.t>=0 && f.t<=1) || (f.t>0 && !double(f.t)) || f.polygon.size()<3) {
        ++invalid;
        return Kind::Uncertain;
      }
      lo=std::min(lo,F(f.t)); hi=std::max(hi,F(f.t));
      vertices+=f.polygon.size();
      bool positive=false;
      for (size_t j=0;j<f.polygon.size();++j) {
        const V p(f.polygon[j]);
        if (!(p.x>=0 && p.x<=1 && p.y>=0 && p.y<=1)) { ++invalid; return Kind::Uncertain; }
        if (j>=2) {
          const Side side=proof::side(V(f.polygon[0]),V(f.polygon[j-1]),p);
          if (side==Side::Minus) { ++invalid; return Kind::Uncertain; }
          positive|=side==Side::Plus;
        }
      }
      if (!positive) { ++invalid; return Kind::Uncertain; }
    }
    if (lo==hi) {
      s.scale=double(hi);
      return hi==0 ? Kind::Zero : Kind::Uniform;
    }
    // No tolerance merging. Near-equal distinct products could be a
    // rounding artifact of multiplying factors in paint order.
    const F guard=16*proof::eps*(1+F(anatomy.draws));
    bool close=hi-lo<=guard*hi;
    for (const auto& f:cells) if (f.t!=lo && f.t!=hi) {
      if (f.t-lo>guard*f.t && hi-f.t>guard*hi) { ++three; return Kind::Complex; }
      close=true;
    }
    if (close) { ++precision; return Kind::Uncertain; }
    return divide(s,cells,lo,hi);
  }

 public:
  // The producer supplies complete positive-area faces including all
  // zero-transmission regions. Failure does not change the raw record,
  // opening owner, original qualification, or the independent polygons.
  void reduce(Step& s,const auto& cells,bool trusted,Anatomy a) {
    s.x=s.y=s.b=s.opacity=0;
    s.scale=1;
    s.kind=classify(s,cells,trusted,a);
    ++submitted;
    faces+=cells.size();
    all.add(s.kind);
    if (s.certified) certified.add(s.kind);
    if (a.draws>1) many.add(s.kind);
    if (a.legs>1) multi.add(s.kind);
    if (a.whole) whole.add(s.kind);
    if (a.whole && a.legs==1) covered.add(s.kind);
    if (s.kind==Kind::Zero && s.raw[3]!=0x3c00) {
      ++zeroConflict;
      zeroPartial+=proof::partial(s);
    }
    if (s.certified) return;
    if (proof::partial(s)) {
      unknown.add(s.kind);
      if (a.draws>1 || a.legs>1) complexInput.add(s.kind);
    } else if (s.raw[3]==0x3c00) opaque.add(s.kind);
    else clear.add(s.kind);
  }

  void report(int first,const std::vector<Site>& sites) const {
    proof::Bin never,mixed,neverPartial,mixedPartial;
    size_t retained=0,untouched=0;
    for (const auto& site:sites) {
      bool ever=false,anyPartial=false;
      for (const auto& s:site.steps) ever|=s.certified;
      for (const auto& s:site.steps) {
        if (s.certified) continue;
        (ever ? mixed : never).add(s.kind);
        if (!proof::partial(s)) continue;
        (ever ? mixedPartial : neverPartial).add(s.kind);
        anyPartial=true;
      }
      if (anyPartial) ++(ever ? retained : untouched);
    }
    std::cout<<"filmReduce first="<<first<<" steps="<<submitted<<" faces="<<faces
             <<" vertices="<<vertices<<" trials="<<trials<<" side_tests="<<tests
             <<" arrangement_failed="<<missing<<" invalid="<<invalid<<" unsure="<<precision
             <<" three_levels="<<three<<" nonseparable="<<nonlinear
             <<" representation="<<representation<<" zero_conflict="<<zeroConflict
             <<" zero_partial="<<zeroPartial<<" ever_partial_sites="<<retained
             <<" never_partial_sites="<<untouched<<'\n';
    all.print(first,"all");
    certified.print(first,"certified");
    unknown.print(first,"unknown_partial");
    opaque.print(first,"unknown_opaque");
    clear.print(first,"unknown_clear");
    many.print(first,"multi_draw");
    multi.print(first,"multi_leg");
    whole.print(first,"with_interior");
    covered.print(first,"interior_one_leg");
    complexInput.print(first,"multi_draw_or_leg_unknown_partial");
    never.print(first,"never_certified");
    mixed.print(first,"uncertified_in_ever");
    neverPartial.print(first,"never_partial");
    mixedPartial.print(first,"retained_partial");
  }
};
} // namespace pqfilm::reduction
