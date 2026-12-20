// Private Direct.* checks. Only the verifier reads film records.
#include "source_edges.h"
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
    t+=F(e.weight)*(ray({},e.a)+ray(e.a,e.b)+ray(e.b,{}));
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

} // namespace
} // namespace pqfilm::direct
