#pragma once
// Private affine pixel discriminator. Include after stack.h.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>

namespace stack {

// Each test is a closed half-plane a*x+b*y<=c. Retain constants:
// z==0, z==1, a zero block normal and fully coincident depth planes
// can all affect positive area. No proxy, lane, centre alpha or clipper.
class Reference {
  using Real=long double;
  using Mask=std::uint32_t;
  using Count=std::uint64_t;
  struct Line { Real a,b,c; };
  struct Event { Real y; Mask bit; };
  // 2*(4 ink + 2 slab), 3 blocker, 3 ordering, 2 pixel y limits.
  static constexpr int capacity=20;
  static constexpr int maxCuts=2+capacity+capacity*(capacity-1)/2;
  struct Partition {
    std::array<Line,capacity> lines;
    int n=0;
    Mask need[3]{},later[3][3]{},pixel=0;

    Mask add(Real a,Real b,Real c) {
      if (!(std::isfinite(a)&&std::isfinite(b)&&std::isfinite(c)))
        throw std::domain_error("stack reference invalid boundary");
      lines[n]={a,b,c};
      return Mask(1)<<n++;
    }
    explicit Partition(const Scene& s) {
      for (int i=0;i<2;++i) {
        const Ink& m=s.ink[i];
        if (!(m.opacity>=0&&m.opacity<=1&&m.radius.x>=0&&m.radius.y>=0))
          throw std::domain_error("stack reference invalid ink");
        auto axis=[&](P row,Real radius) {
          const Real a=row.x,b=row.y;
          const Real shift=a*m.centre.x+b*m.centre.y;
          need[i]|=add(a,b,shift+radius);
          need[i]|=add(-a,-b,radius-shift);
        };
        axis(m.map.x,m.radius.x);
        axis(m.map.y,m.radius.y);
      }
      need[2]=add(s.normal.x,s.normal.y,s.limit);
      const Plane depth[]{s.ink[0].depth,s.ink[1].depth,s.block};
      for (int i=0;i<3;++i) {
        const Real a=depth[i].slope.x,b=depth[i].slope.y,z=depth[i].z;
        need[i]|=add(-a,-b,z);
        need[i]|=add(a,b,1-z);
        // Subtract coefficients BEFORE evaluation. Comparing two
        // rounded absolute depths can turn a crossing into a tie.
        for (int j=0;j<i;++j)
          later[j][i]=add(Real(depth[j].slope.x)-a,Real(depth[j].slope.y)-b,
                          z-Real(depth[j].z));
      }
      pixel=add(0,-1,.5L);
      pixel|=add(0,1,.5L);
    }
  };

  Count scenes=0,constants=0,verticals=0,pairs=0,parallel=0,cuts=0;
  Count strips=0,events=0,cells=0,comparisons=0,over=0;
  Real worstAreaError=0;

  // Difference of products with the rounding residual of the second
  // product restored. No near-parallel or short-interval cutoff.
  static Real det(Real a,Real b,Real c,Real d) {
    const Real t=b*c;
    return std::fma(a,d,-t)+std::fma(-b,c,t);
  }

  struct Integral { Real red=0,green=0,area=0; };
  void compose(const Partition& p,const Scene& s,Mask yes,Real area,Integral& sum) {
    ++cells;
    // Insert draws in ID order, back to front. When a later draw
    // ties, its <= test is true so it stays after the older draw.
    int order[3],n=0;
    for (int i=0;i<3;++i) if ((yes&p.need[i])==p.need[i]) {
      int k=n++;
      while (k) {
        ++comparisons;
        if (yes&p.later[order[k-1]][i]) break;
        order[k]=order[k-1];
        --k;
      }
      order[k]=i;
    }
    Real r=0,g=0;
    for (int k=0;k<n;++k) {
      ++over;
      const int i=order[k];
      const Real a=i==2?1:s.ink[i].opacity;
      r=(i==0?a:0)+(1-a)*r;
      g=(i==1?a:0)+(1-a)*g;
    }
    sum.red+=area*r;
    sum.green+=area*g;
    sum.area+=area;
  }

public:
  Colour solve(const Scene& s) {
    ++scenes;
    const Partition p(s);
    std::array<Real,maxCuts> xs;
    int nx=0;
    xs[nx++]=-.5L;
    xs[nx++]= .5L;
    auto split=[&](Real x) { if (x>-.5L&&x<.5L) xs[nx++]=x; };
    for (int i=0;i<p.n;++i) {
      const auto u=p.lines[i];
      if (u.b==0) {
        if (u.a==0) ++constants;
        else { ++verticals; split(u.c/u.a); }
        continue;
      }
      for (int j=0;j<i;++j) {
        const auto v=p.lines[j];
        if (v.b==0) continue;
        ++pairs;
        const Real d=det(u.a,u.b,v.a,v.b);
        if (d==0) { ++parallel; continue; }
        split(det(u.c,u.b,v.c,v.b)/d);
      }
    }
    cuts+=nx;
    std::sort(xs.begin(),xs.begin()+nx);
    Integral sum;
    for (int k=1;k<nx;++k) {
      const Real lo=xs[k-1],hi=xs[k];
      if (lo==hi) continue;
      ++strips;
      const Real mid=(lo+hi)*.5L;
      std::array<Event,capacity> ys;
      int ny=0;
      Mask yes=0;
      for (int i=0;i<p.n;++i) {
        const auto u=p.lines[i];
        const Mask bit=Mask(1)<<i;
        if (u.b==0) {
          // A vertical's root cannot be inside this open strip.
          const bool holds=u.a==0 ? u.c>=0 : (u.a>0 ? lo<u.c/u.a : hi>u.c/u.a);
          if (holds) yes|=bit;
        } else {
          if (u.b>0) yes|=bit; // state at y=-infinity
          ys[ny++]={std::fma(-u.a,mid,u.c)/u.b,bit};
        }
      }
      events+=ny;
      std::sort(ys.begin(),ys.begin()+ny,[](Event a,Event b){return a.y<b.y;});
      // Boundaries cannot exchange order in the strip. Each gap is
      // affine in x, so width * midpoint gap is its exact integral
      // in real arithmetic. Coincident events flip together before
      // the next positive gap; no representative point owns an edge.
      for (int i=0;i+1<ny;++i) {
        yes^=ys[i].bit;
        if ((yes&p.pixel)==p.pixel&&ys[i+1].y>ys[i].y)
          compose(p,s,yes,(hi-lo)*(ys[i+1].y-ys[i].y),sum);
      }
    }
    worstAreaError=std::max(worstAreaError,std::abs(sum.area-1));
    return {double(sum.red),double(sum.green)};
  }

  void print() const {
    std::cout<<"stackReference scenes="<<scenes<<" constants="<<constants
             <<" verticals="<<verticals<<" nonverticalPairs="<<pairs
             <<" parallel="<<parallel<<" xCuts="<<cuts<<" strips="<<strips
             <<" yEvents="<<events<<" cells="<<cells<<" orderTests="<<comparisons
             <<" over="<<over<<" worstAreaError="<<worstAreaError<<'\n';
  }
};

inline void referenceControls() {
  Reference oracle;
  unsigned cases=0;
  auto expect=[&](const Scene& s,double red,double green,const char* why) {
    const auto c=oracle.solve(s);
    // The answers here are exactly representable, including the sliver.
    if (c.red!=red||c.green!=green) throw std::runtime_error(why);
    ++cases;
  };
  const Matrix unit{{1,0},{0,1}};
  const Ink mark{unit,{0,0},{.5,.5},{{0,0},.5},1};
  const Scene pair{{mark,mark},{{0,0},.5},{0,0},-1};
  Scene s=pair;
  auto& r=s.ink[0];
  auto& g=s.ink[1];
  r.opacity=.5; g.opacity=.25;
  r.depth.slope=g.depth.slope={.25,-.25};
  expect(s,.375,.25,"stack reference equal ink planes");
  s.block=g.depth;
  s.limit=0;
  expect(s,0,0,"stack reference equal block plane");

  // The red mark wins only in x+y>.5, a triangle of area 1/8.
  s=pair;
  r.opacity=.5; g.opacity=.25;
  r.depth.slope={.25,.25}; g.depth.z=.625;
  expect(s,25./64,15./64,"stack reference triangular order swap");
  // Right half: both inks. Upper left quarter: green alone.
  r.depth={{0,0},.25}; g.depth.z=.5;
  s.block={{0,.5},.5}; s.normal={1,0}; s.limit=0;
  expect(s,3./16,3./16,"stack reference partial blocker");

  s=pair;
  r.map={{-1,0},{0,1}};
  r.radius.x=g.radius.x=.25;
  r.centre.x=-.25; g.centre.x=.25;
  expect(s,.5,.5,"stack reference disjoint halves");
  g.centre=r.centre;
  expect(s,0,.5,"stack reference coincident halves");
  s=pair;
  r.map={{1,1},{1,-1}}; g.opacity=0;
  s.normal={1,0}; s.limit=0;
  expect(s,.25,0,"stack reference mirrored diamond");

  // Two oblique bands of area 1-(7/8)^2 each. Their common diamond
  // has area 1/32; none of its corners is on the pixel boundary.
  s=pair;
  r.map={{1,1},{0,1}}; g.map={{1,-1},{0,1}};
  r.radius.x=g.radius.x=.125;
  expect(s,13./64,15./64,"stack reference interior crossings");

  // Perpendicular, slab-limited strips each occupy half the pixel;
  // their quarter-pixel intersection splits evenly along x=y.
  s=pair;
  r.depth.slope={2,0}; g.depth.slope={0,2};
  expect(s,.375,.375,"stack reference two slab clips");
  s=pair;
  r.depth.z=0; g.depth.z=1; g.opacity=.5;
  s.limit=0; s.block.slope={2,0};
  expect(s,.25,.5,"stack reference closed slab and clipped block");

  s=pair;
  r.depth.slope={0x1p-80,0};
  expect(s,.5,.5,"stack reference sub-ulp depth split");
  r.depth.z=1; g.opacity=0;
  expect(s,.5,0,"stack reference sub-ulp slab split");
  s=pair;
  g.opacity=0; r.centre.x=.25; r.radius.x=0x1p-40;
  expect(s,0x1p-39,0,"stack reference sliver");
  std::cout<<"stackReferenceControls cases="<<cases
           <<" coincident=1 block=1 mirror=1 slab=1 sliver=1 exact=1\n";
}

} // namespace stack
