// Private Direct.* checks. Only the verifier reads film records.
#include "source_edges_sample.h"
#include "film_source.h"
#include <gtest/gtest.h>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <map>
#include <string>

namespace pqfilm::direct {
namespace {
using palladion::curve::Segment;
using palladion::render::tier0::FillRule;
using F=long double;

struct Integral {
  F z=0,x=0,y=0;
  void add(Point a,Point b,F w) {
    const F area=(F(a.x)*b.y-F(a.y)*b.x)*w/2;
    z+=area;
    x+=area*(F(a.x)+b.x)/3;
    y+=area*(F(a.y)+b.y)/3;
  }
  F error(Integral q) const {
    return std::max({std::abs(z-q.z),std::abs(x-q.x),std::abs(y-q.y)});
  }
};
Integral mass(const std::vector<Edge>& edges) {
  Integral m;
  for (const auto& e:edges) m.add(e.a,e.b,e.weight);
  return m;
}

// Evaluate the actual decoded triangles, not just the discontinuity
// segments. Half-open ray winding assigns shared radial seams once.
F at(const std::vector<Edge>& edges,F x,F y) {
  auto ray=[&](Point a,Point b) {
    if ((a.y>y)==(b.y>y)) return 0;
    const F d=(F(b.x)-a.x)*(y-a.y)-(F(b.y)-a.y)*(x-a.x);
    return b.y>a.y ? int(d>0) : -int(d<0);
  };
  F t=0;
  for (const auto& e:edges)
    t+=F(e.weight)*(ray({},e.a)+ray(e.a,e.b)-ray({},e.b));
  return t;
}
auto loop(std::initializer_list<palladion::curve::Point> ps) {
  std::vector<Segment> v;
  auto a=*(ps.end()-1);
  for (auto b:ps) { v.push_back({a.x,a.y,b.x,b.y}); a=b; }
  return v;
}
auto rect(float l,float t,float r,float b) { return loop({{l,t},{r,t},{r,b},{l,b}}); }

TEST(Direct, CrossingsAndInterior) {
  Pixel p;
  p.add(rect(-2,-2,2,2),.25f,FillRule::NonZero);
  p.add(rect(-2,-2,.5f,2),.5f,FillRule::NonZero);
  p.add(rect(-2,-2,2,.5f),.75f,FillRule::NonZero);
  ASSERT_TRUE(p.finish())<<p.failure;
  EXPECT_EQ(p.cost.legs,2u);
  EXPECT_NEAR(at(p.edges,.3L,.3L),.75*.5*.25,1e-15);
  EXPECT_NEAR(at(p.edges,.1L,.9L),.75*.5,1e-15);
  EXPECT_NEAR(at(p.edges,.8L,.1L),.75*.25,1e-15);
  EXPECT_NEAR(at(p.edges,.9L,.9L),.75,1e-15);
  const Integral expected{.75*.75*.625,.75*.4375*.625,.75*.75*.40625};
  EXPECT_LT(mass(p.edges).error(expected),1e-15L);
}

TEST(Direct, CollinearPartialsAndHoles) {
  Pixel p;
  auto v=rect(-1,-1,2,2);
  auto hole=rect(.25f,.25f,.75f,.75f);
  v.insert(v.end(),hole.begin(),hole.end());
  p.add(v,1,FillRule::EvenOdd);
  // The upper half cancels; the left edge is exactly coincident
  // with only part of the inner contour and faces the other way.
  p.add(loop({{.25f,.5f},{1,.5f},{1,0},{.25f,0}}),1,FillRule::NonZero);
  ASSERT_TRUE(p.finish())<<p.failure;
  EXPECT_LT(mass(p.edges).error({.125L,.0625L,.078125L}),1e-15L);
  EXPECT_EQ(at(p.edges,.4L,.6L),1);
  EXPECT_EQ(at(p.edges,.4L,.4L),0);
  EXPECT_EQ(at(p.edges,.1L,.4L),0);
}

TEST(Direct, SharedOppositeInkAndTangencies) {
  Pixel p;
  p.add(loop({{0,0},{1,0},{1,1}}),.5f,FillRule::NonZero);
  p.add(loop({{1,1},{0,1},{0,0}}),.5f,FillRule::NonZero);
  p.add(loop({{-1,1},{0,0},{-1,-1}}),1,FillRule::NonZero);
  ASSERT_TRUE(p.finish())<<p.failure;
  EXPECT_EQ(p.edges.size(),2u);
  EXPECT_LT(mass(p.edges).error({.5,.25,.25}),1e-15L);
}

TEST(Direct, CapAndSelfCrossing) {
  Pixel cap;
  const float h=0x1p-25f;
  cap.add(loop({{0,h},{h,0},{1,0},{1,1},{0,1}}),1,FillRule::NonZero);
  ASSERT_TRUE(cap.finish())<<cap.failure;
  EXPECT_EQ(mass(cap.edges).z,0x1p-51L);
  EXPECT_EQ(at(cap.edges,h/4,h/4),1);
  Pixel bow;
  bow.add(loop({{0,0},{1,1},{0,1},{1,0}}),1,FillRule::NonZero);
  ASSERT_TRUE(bow.finish())<<bow.failure;
  EXPECT_LT(mass(bow.edges).error({.5,.25,.25}),1e-15L);
  EXPECT_EQ(at(bow.edges,.25L,.5L),1);
  EXPECT_EQ(at(bow.edges,.5L,.25L),0);
}

TEST(Direct, NoPhantomIntersections) {
  Pixel p;
  // Finite legs never meet between disconnected tiny islands.
  // Extending them to lines would subdivide the other island.
  p.add(loop({{.125f,.125f},{.25f,.25f},{.125f,.25f}}),1,FillRule::NonZero);
  p.add(rect(.75f,.75f,.875f,.875f),1,FillRule::NonZero);
  ASSERT_TRUE(p.finish())<<p.failure;
  EXPECT_EQ(p.cost.legs,7u);
  EXPECT_EQ(p.cost.atoms,11u); // seven legs plus four walls
  EXPECT_NEAR(mass(p.edges).z,1-3./128,1e-15);
}

// Oracle only: read the previous independent exchange, never used by
// sample(), which takes only a DisplayList and integer coordinates.
std::vector<Site> reference(int first) {
  const auto* dir=std::getenv("PLD_CUT_EXPORT");
  detail::require(dir && *dir);
  std::ifstream in(std::filesystem::path(dir)/("film"+std::to_string(first)),std::ios::binary);
  uint32_t magic=0,n=0;
  int frame=0;
  detail::field(in,magic);
  detail::field(in,frame);
  detail::field(in,n);
  detail::require(magic==detail::magic && frame==first && n==detail::count);
  std::vector<Site> result(n);
  for (auto& site:result) detail::row(in,site);
  detail::require(in.peek()==EOF && !in.bad());
  return result;
}

struct Audit {
  size_t samples=0,bad=0,points=0,inputCells=0,inputVertices=0,edges=0,peak=0;
  size_t peakPairs=0,peakStored=0,peakAtoms=0;
  F worst=0,relative=0,pointwise=0;
  Cost cost{};
  void add(const Pixel& p,const Step& ref) {
    ++samples;
    const auto& c=p.cost;
    cost.rows+=c.rows; cost.visits+=c.visits; cost.legs+=c.legs;
    cost.stored+=c.stored; cost.whole+=c.whole;
    cost.pairs+=c.pairs; cost.events+=c.events; cost.atoms+=c.atoms;
    cost.rays+=c.rays; cost.tests+=c.tests;
    cost.jumps+=c.jumps; cost.radial+=c.radial;
    peakPairs=std::max(peakPairs,c.pairs);
    peakStored=std::max(peakStored,c.stored);
    peakAtoms=std::max(peakAtoms,c.atoms);
    inputCells+=ref.cells.size();
    for (const auto& cell:ref.cells) inputVertices+=cell.polygon.size();
    if (p.failure) { ++bad; return; }
    edges+=p.edges.size();
    peak=std::max(peak,p.edges.size());
    Integral exact;
    for (const auto& cell:ref.cells) {
      F x=0,y=0;
      Point a{cell.polygon.back().x,cell.polygon.back().y};
      for (auto b:cell.polygon) {
        exact.add(a,{b.x,b.y},cell.t);
        x+=b.x; y+=b.y;
        a={b.x,b.y};
      }
      x/=cell.polygon.size(); y/=cell.polygon.size();
      // One strict interior and a probe towards each vertex. These
      // include zero cells and points on internal fan diagonals.
      auto probe=[&](F u,F v) {
        ++points;
        const F delta=std::abs(at(p.edges,u,v)-cell.t);
        pointwise=std::max(pointwise,delta);
      };
      probe(x,y);
      for (auto b:cell.polygon) probe((x+b.x)/2,(y+b.y)/2);
    }
    const Integral got=mass(p.edges);
    const F error=got.error(exact);
    worst=std::max(worst,error);
    if (exact.z>0) relative=std::max(relative,error/exact.z);
    if ((exact.z>0)!=(got.z>0)) ++bad;
  }
  void print(int first,const char* set) const {
    std::cout<<std::setprecision(17)<<"directAudit first="<<first<<" set="<<set
             <<" steps="<<samples<<" declined_or_lost="<<bad<<" points="<<points
             <<" point_gap="<<pointwise<<" moment_gap="<<worst<<" relative="<<relative
             <<" reference_cells="<<inputCells<<" reference_vertices="<<inputVertices
             <<" paint_rows="<<cost.rows<<" row_segments="<<cost.visits
             <<" legs="<<cost.legs<<" kept_crossings="<<cost.stored<<" whole="<<cost.whole
             <<" pairs="<<cost.pairs<<" events="<<cost.events<<" atoms="<<cost.atoms
             <<" rays="<<cost.rays<<" ray_tests="<<cost.tests<<" jumps="<<cost.jumps
             <<" radial="<<cost.radial<<" fans="<<edges<<" peak_fans="<<peak
             <<" peak_pairs="<<peakPairs<<" peak_atoms="<<peakAtoms
             <<" peak_kept_crossings="<<peakStored<<std::endl;
  }
};

void run(int first,size_t expectedHard) {
  const auto ref=reference(first);
  std::vector<Site> sites;
  std::vector<Address> addresses;
  std::map<std::string,size_t> declined;
  Audit all,hard;
  Work work;
  size_t poses=0;
  source(first,sites,[&](unsigned k,const auto& list,const auto&) {
    ASSERT_EQ(k,poses++);
    ASSERT_LT(k,16u);
    ASSERT_EQ(sites.size(),ref.size());
    if (!k) for (const auto& site:sites) addresses.push_back({site.x,site.y});
    const auto pixels=sample(list,addresses,work);
    ASSERT_EQ(pixels.size(),sites.size());
    for (size_t i=0;i<pixels.size();++i) {
      const auto& p=pixels[i];
      const auto& s=sites[i].steps[k];
      const auto& f=ref[i].steps[k];
      ASSERT_TRUE(ref[i].x==sites[i].x && ref[i].y==sites[i].y &&
                  f.raw==s.raw && f.owner==s.owner && f.certified==s.certified);
      ASSERT_FALSE(f.cells.empty());
      if (p.failure && ++declined[p.failure]<=4)
        std::cout<<"directFailure first="<<first<<" k="<<k<<" x="<<sites[i].x
                 <<" y="<<sites[i].y<<" reason="<<p.failure<<'\n';
      const auto error=all.pointwise;
      all.add(p,f);
      if (all.pointwise>error && all.pointwise>1e-10L)
        std::cout<<"directPoint first="<<first<<" k="<<k<<" x="<<sites[i].x
                 <<" y="<<sites[i].y<<" error="<<all.pointwise<<'\n';
      if (f.raw[3]!=0x3c00 && (f.kind==Kind::Complex || f.kind==Kind::Uncertain))
        hard.add(p,f);
    }
  });
  ASSERT_FALSE(::testing::Test::HasFatalFailure());
  all.print(first,"all");
  hard.print(first,"hard");
  std::cout<<"directSource first="<<first<<" draws="<<work.draws<<" segments="<<work.segments
           <<" bin_entries="<<work.entries<<" box_tests="<<work.boxTests;
  for (const auto& [name,n]:declined) std::cout<<" declined_"<<name<<'='<<n;
  std::cout<<std::endl;
  EXPECT_EQ(poses,16u);
  EXPECT_EQ(all.samples,259200u);
  EXPECT_EQ(hard.samples,expectedHard);
  EXPECT_EQ(all.bad,0u);
  EXPECT_LT(all.worst,1e-10L);
  EXPECT_LT(all.pointwise,1e-10L);
}
TEST(Direct, Flight) { run(200,984); }
TEST(Direct, Zoom) { run(535,80); }

} // namespace
} // namespace pqfilm::direct
