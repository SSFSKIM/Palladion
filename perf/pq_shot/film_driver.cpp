// Private, unfiltered census. Independent of the 3D evaluator and its
// eligibility, occlusion, lighting and shutter decisions.
#include "film_source.h"
#include "film_geometry.h"
#include "motion_transmission.h"
#include "palladion/render/tier0/strips.h"
#include <gtest/gtest.h>
#include <cstdlib>
#include <iomanip>
#include <map>
#include <string>

#include "motion_transmission_test.inc"

namespace pqfilm {
namespace {
using List=palladion::render::tier0::DisplayList;

void arrange(const List& list,const std::vector<Site>& sites,
             std::vector<geometry::Partition>& parts) {
  namespace curve=palladion::curve;
  const curve::Bounds view{-1,-1,float(list.width+1),float(list.height+1)};
  std::vector<std::vector<size_t>> rows(list.height);
  for (size_t i=0;i<sites.size();++i) rows.at(sites[i].y).push_back(i);
  std::vector<std::vector<curve::Segment>> bins(list.height);
  std::vector<curve::Segment> segments;
  const auto row=[&](float y){ return int(std::clamp(y,0.f,float(list.height-1))); };
  for (const auto& d:list.draws) {
    if (!d.color[3] || d.path->empty()) continue;
    segments.clear();
    curve::Bounds box;
    curve::flatten(*d.path,d.transform,palladion::render::tier0::kFlattenTolerance,
                   segments,{&box,&view,nullptr});
    if (segments.empty() || box.y1<=0 || box.y0>=list.height ||
        box.x1<=0 || box.x0>=list.width) continue;
    // Include horizontal legs and both off-pixel tails. A draw with
    // no local crossings may still change T across the entire pixel.
    int first=list.height,last=-1;
    for (const auto& s:segments) {
      const int a=row(std::min(s.y0,s.y1)),b=row(std::max(s.y0,s.y1));
      first=std::min(first,a);
      last=std::max(last,b);
      for (int y=a;y<=b;++y) bins[y].push_back(s);
    }
    for (int y=first;y<=last;++y) {
      auto& bin=bins[y];
      if (bin.empty()) continue;
      for (size_t i:rows[y]) {
        const int x=sites[i].x;
        if (x+1<=box.x0 || x>=box.x1) continue;
        parts[i].add(bin,d.color[3],d.rule,x,y);
      }
      bin.clear();
    }
  }
}

TEST(Film, FlattenBeforeSelection) {
  palladion::curve::Path path;
  path.move_to({-10,0}).line_to({30,0}).line_to({30,2}).line_to({-10,2}).close();
  List list{16,8,{}};
  list.draws.push_back({&path,palladion::curve::Affine::translate(0,1.25f),{0,0,0,.5f}});
  std::vector<Site> sites(4);
  for (int i=0;i<4;++i) { sites[i].x=2*i; sites[i].y=i; }
  std::vector<geometry::Partition> parts(sites.size());
  arrange(list,sites,parts);
  const double expected[]={1,.625,.5,.875};
  for (int i=0;i<4;++i) {
    Step s;
    ASSERT_TRUE(parts[i].emit(s));
    EXPECT_DOUBLE_EQ(double(parts[i].mass.a),expected[i]);
  }
}

TEST(Film, RowWindingAndHiddenLegs) {
  // In the same row, the distant right edge makes both pixels inside
  // the opaque base. Geometry behind/over it must still be inventoried.
  geometry::Partition p;
  using S=palladion::curve::Segment;
  using R=palladion::render::tier0::FillRule;
  const S border[]={{-20,30,-20,10},{300,10,300,30}};
  const S seam[]={{99,30,99,10},{100.25f,10,100.25f,30}};
  p.add(border,1,R::EvenOdd,100,20);
  p.add(seam,.5f,R::NonZero,100,20);
  Step s;
  ASSERT_TRUE(p.emit(s));
  reduction::Census c;
  c.reduce(s,p.faces,true,{p.draws,p.legs,p.whole});
  EXPECT_EQ(s.kind,Kind::Zero);
  EXPECT_EQ(p.draws,2u);
  EXPECT_EQ(p.legs,1u);
  EXPECT_EQ(p.whole,1u);
  ASSERT_EQ(s.cells.size(),2u);
  for (const auto& f:s.cells) EXPECT_EQ(f.t,0);
}

TEST(Film, LostAttenuationIsNotUniform) {
  geometry::Partition p;
  using S=palladion::curve::Segment;
  using R=palladion::render::tier0::FillRule;
  const S border[]={{-1,2,-1,-1},{2,-1,2,2}};
  p.add(border,0x1p-100f,R::NonZero);
  Step s;
  ASSERT_FALSE(p.emit(s));
  EXPECT_TRUE(s.cells.empty());
  EXPECT_TRUE(p.faces.empty());
  reduction::Census c;
  c.reduce(s,p.faces,false,{p.draws,p.legs,p.whole});
  EXPECT_EQ(s.kind,Kind::Uncertain);
}

void collect(int first,size_t oldSites,size_t oldCuts,size_t oldPartial,size_t oldMixed) {
  const auto* dir=std::getenv("PLD_CUT_EXPORT");
  ASSERT_TRUE(dir && *dir);
  const auto path=std::filesystem::path(dir)/("film"+std::to_string(first));
  ASSERT_FALSE(std::filesystem::exists(path));
  std::vector<Site> sites;
  reduction::Census census;
  geometry::Moments sum;
  geometry::F defect=0,legacyGap=0;
  std::map<std::string,size_t> failures;
  size_t poses=0,missing=0,peak=0,submitted=0;
  source(first,sites,[&](unsigned k,const List& list,const std::vector<double>& legacy) {
    ASSERT_EQ(k,poses++);
    ASSERT_LT(k,16u);
    ASSERT_EQ(sites.size(),16200u);
    ASSERT_EQ(sites.size(),legacy.size());
    ASSERT_EQ(list.width,1920);
    ASSERT_EQ(list.height,1080);
    std::vector<geometry::Partition> parts(sites.size());
    arrange(list,sites,parts);
    for (size_t i=0;i<sites.size();++i) {
      auto& s=sites[i].steps[k];
      auto& p=parts[i];
      const bool trusted=p.emit(s);
      if (!trusted) {
        if (++failures[p.failure]<=3)
          std::cout<<"filmFailure first="<<first<<" step="<<k<<" x="<<sites[i].x
                   <<" y="<<sites[i].y<<" reason="<<p.failure<<'\n';
        ++missing;
      } else {
        peak=std::max(peak,s.cells.size());
        defect=std::max(defect,p.defect);
        sum.add(p.mass);
        if (s.certified) legacyGap=std::max(legacyGap,std::abs(p.mass.a-legacy[i]));
      }
      census.reduce(s,p.faces,trusted,{p.draws,p.legs,p.whole});
      ++submitted;
    }
  });
  ASSERT_FALSE(::testing::Test::HasFatalFailure());
  ASSERT_EQ(poses,16u);
  ASSERT_EQ(submitted,16200u*16);
  size_t ever=0,cuts=0,partial=0,mixed=0;
  for (const auto& site:sites) {
    bool known=false;
    size_t unknown=0;
    for (const auto& s:site.steps) {
      cuts+=s.certified;
      known|=s.certified;
      unknown+=!s.certified && s.raw[3]>0 && s.raw[3]<0x3c00;
    }
    if (known) { ++ever; partial+=unknown; mixed+=unknown>0; }
  }
  census.report(first,sites);
  std::cout<<std::setprecision(17)<<"filmGeometry first="<<first<<" sites="<<sites.size()
           <<" steps="<<submitted<<" peak_cells="<<peak<<" missing="<<missing
           <<" area_firsts_defect="<<defect<<" legacy_gap="<<legacyGap
           <<" sum_T="<<sum.a<<" sum_xT="<<sum.x<<" sum_yT="<<sum.y;
  for (const auto& [reason,n]:failures) std::cout<<" failed_"<<reason<<'='<<n;
  std::cout<<std::endl;
  ASSERT_LT(legacyGap,1e-10L);
  // On the prior subset only, reproduce the StockPair evidence.
  ASSERT_EQ(ever,oldSites);
  ASSERT_EQ(cuts,oldCuts);
  ASSERT_EQ(partial,oldPartial);
  ASSERT_EQ(mixed,oldMixed);
  pqfilm::write(path.c_str(),first,sites);
  std::cout<<"filmExport first="<<first<<" bytes="<<std::filesystem::file_size(path)<<std::endl;
}
TEST(Film, Flight) { collect(200,396,2052,747,135); }
TEST(Film, Zoom) { collect(535,573,1860,69,55); }
} // namespace
} // namespace pqfilm
