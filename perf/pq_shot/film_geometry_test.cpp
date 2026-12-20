// Independent area/firsts controls, not an image-equivalence test.
#include "film_geometry.h"
#include <gtest/gtest.h>

namespace pqfilm::geometry {
namespace {
using palladion::curve::Segment;
using palladion::render::tier0::FillRule;
std::vector<Segment> contour(std::initializer_list<palladion::curve::Point> pts) {
  std::vector<Segment> out;
  auto a=*(pts.end()-1);
  for (auto b:pts) {
    out.push_back({a.x,a.y,b.x,b.y});
    a=b;
  }
  return out;
}
auto box(float l,float t,float r,float b) {
  return contour({{l,t},{r,t},{r,b},{l,b}});
}

TEST(Film, InteriorAndOverlappingPaints) {
  Partition p;
  p.add(box(-3,-3,4,4),.25f,FillRule::NonZero);
  p.add(box(-2,-1,.5f,2),.5f,FillRule::NonZero);
  p.add(box(-2,-1,2,.5f),.75f,FillRule::NonZero);
  Step s;
  ASSERT_TRUE(p.emit(s));
  EXPECT_EQ(p.draws,3u);
  EXPECT_EQ(p.whole,1u);
  EXPECT_EQ(p.legs,2u);
  EXPECT_EQ(s.cells.size(),4u);
  EXPECT_NEAR(p.mass.a,.75*.75*.625,1e-14);
  EXPECT_NEAR(p.mass.x,.75*(.5-.5*.125)*.625,1e-14);
  EXPECT_NEAR(p.mass.y,.75*(.5-.75*.125)*.75,1e-14);
}

TEST(Film, WindingAndHoles) {
  auto rings=box(-3,-3,4,4);
  auto inner=box(.25f,.25f,.75f,.75f);
  rings.insert(rings.end(),inner.begin(),inner.end());
  for (auto rule:{FillRule::NonZero,FillRule::EvenOdd}) {
    Partition p;
    p.add(rings,1,rule);
    Step step;
    ASSERT_TRUE(p.emit(step));
    const double z=rule==FillRule::EvenOdd ? .25 : 0.;
    EXPECT_NEAR(p.mass.a,z,1e-14);
    EXPECT_NEAR(p.mass.x,z*.5,1e-14);
    EXPECT_NEAR(p.mass.y,z*.5,1e-14);
    EXPECT_EQ(p.whole,rule==FillRule::EvenOdd ? 0u : 1u);
  }
}

TEST(Film, TinyOpenCapAndSharedBoundary) {
  // Only the tiny upper-left corner transmits. Never infer it from
  // the packed alpha, which may have saturated already.
  Partition p;
  const float r=1.f/32;
  p.add(contour({{r-2,1},{r+2,-1},{4,-1},{4,2},{-3,2}}),1,FillRule::NonZero);
  Step step;
  ASSERT_TRUE(p.emit(step));
  EXPECT_NEAR(p.mass.a,1./4096,1e-15);
  EXPECT_NEAR(p.mass.x,1./4096/96,1e-15);
  EXPECT_NEAR(p.mass.y,1./4096/192,1e-15);
  Partition q;
  q.add(box(-1,-1,.375f,2),.5f,FillRule::NonZero);
  q.add(box(.375f,-1,2,2),.5f,FillRule::NonZero);
  Step both;
  ASSERT_TRUE(q.emit(both));
  EXPECT_NEAR(q.mass.a,.5,1e-14);
  EXPECT_NEAR(q.mass.x,.25,1e-14);
}

TEST(Film, InteriorHookAndDegenerateLeg) {
  Partition p;
  p.add(contour({{-.5f,.25f},{.75f,.25f},{.75f,.75f},{-.5f,.75f}}),1,FillRule::NonZero);
  p.add(contour({{.875f,0},{.875f,1}}),1,FillRule::NonZero);
  Step step;
  ASSERT_TRUE(p.emit(step));
  EXPECT_EQ(p.draws,1u);
  EXPECT_NEAR(p.mass.a,1-.75*.5,1e-14);
  EXPECT_NEAR(p.mass.x,.5-.75*.5*.375,1e-14);
  EXPECT_NEAR(p.mass.y,.5-.75*.5*.5,1e-14);
}
} // namespace
} // namespace pqfilm::geometry
