// CPU-only handoff. No certificate, selected address list, reduction
// type, polygon or oracle file enters the sender.
#include "beam.h"
#include "beam_stock.h"
#include "source_edges_sample.h"
#include <gtest/gtest.h>
#include <array>
#include <bit>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <tuple>

namespace pqbeam {
namespace {
namespace src=pqfilm::direct;
using palladion::curve::Segment;
using palladion::render::tier0::FillRule;
using palladion::render::tier0::Overlay;

Record pack(const src::Pixel& pixel,const Overlay& stock,size_t i) {
  if (pixel.failure) throw std::runtime_error(pixel.failure);
  Record record;
  switch (pixel.shape) {
    case src::Shape::Unknown: throw std::runtime_error("unfinished source");
    case src::Shape::Zero: record.type=Type::Zero; break;
    case src::Shape::Constant: record.type=Type::Constant; break;
    case src::Shape::Boundary: record.type=Type::Boundary; break;
  }
  if ((record.type==Type::Boundary)!=!pixel.edges.empty())
    throw std::runtime_error("inconsistent source fan packet");
  record.edges.reserve(pixel.edges.size());
  for (const auto& e:pixel.edges)
    record.edges.push_back({{e.a.x,e.a.y},{e.b.x,e.b.y},e.weight});
  // Nothing above depends on these fields, even on alpha saturation.
  const auto half=[](float f){return std::bit_cast<uint16_t>(_Float16(f));};
  for (size_t c=0;c<4;++c) {
    record.raw[c]=half(stock.rgba[4*i+c]);
    record.raw[4+c]=half(stock.alpha_at[4*i+c]);
  }
  record.owner=stock.entity[i];
  return record;
}

TEST(Beam, RadialOnlyJump) {
  // The only interior jump is through the fan anchor. Both positive
  // area fans are on square walls, just like a uniform field. Opposite
  // half-ink layers instead give exactly constant transmission.
  const Segment lo[]={{0,0,1,0},{1,0,1,1},{1,1,0,0}};
  const Segment hi[]={{0,0,1,1},{1,1,0,1},{0,1,0,0}};
  Overlay stock{1,1,{.25f,0,.5f,1},{.125f,.25f,.5f,1},{719}};
  for (bool same:{false,true}) {
    src::Pixel p;
    p.add(lo,.5f,FillRule::NonZero);
    p.add(hi,same ? .5f : .75f,FillRule::NonZero);
    ASSERT_TRUE(p.finish(src::Fans::ChangesOnly))<<p.failure;
    const auto record=pack(p,stock,0);
    const std::array<uint16_t,8> expected{0x3400,0,0x3800,0x3c00,0x3000,0x3400,0x3800,0x3c00};
    EXPECT_EQ(record.raw,expected);
    EXPECT_EQ(record.owner,719u);
    if (same) {
      EXPECT_EQ(record.type,Type::Constant);
      EXPECT_TRUE(record.edges.empty());
    } else {
      EXPECT_EQ(record.type,Type::Boundary);
      ASSERT_EQ(record.edges.size(),2u);
      double area=0;
      for (auto e:record.edges) area+=.5*(e.a.x*e.b.y-e.a.y*e.b.x)*e.weight;
      EXPECT_DOUBLE_EQ(area,.375);
    }
  }
}

TEST(Beam, ZeroAndBuriedSeams) {
  // Same packed clear record, three different transmission types.
  Overlay stock{1,1,{0,0,0,0},{0,0,0,0},{0}};
  const Segment a[]={{-.5f,-1,.5f,-1},{.5f,-1,.5f,2},{.5f,2,-.5f,2},{-.5f,2,-.5f,-1}};
  const Segment b[]={{.5f,-1,2,-1},{2,-1,2,2},{2,2,.5f,2},{.5f,2,.5f,-1}};
  for (int n=0;n<3;++n) {
    src::Pixel p;
    if (n>=1) p.add(a,1,FillRule::NonZero);
    if (n>=2) p.add(b,1,FillRule::NonZero);
    ASSERT_TRUE(p.finish(src::Fans::ChangesOnly))<<p.failure;
    const auto record=pack(p,stock,0);
    EXPECT_EQ(record.type,n==0 ? Type::Constant : n==1 ? Type::Boundary : Type::Zero);
    EXPECT_EQ(record.edges.empty(),n!=1);
  }
  src::Pixel bad;
  bad.add(a,0x1p-100f,FillRule::NonZero);
  ASSERT_FALSE(bad.finish(src::Fans::ChangesOnly));
  EXPECT_THROW(pack(bad,stock,0),std::runtime_error);
}

std::vector<src::Address> addresses() {
  std::vector<src::Address> points;
  uint32_t seed=15485863;
  for (uint32_t p=0;p<1920*1080;p+=128) {
    seed=1664525u*seed+1013904223u;
    const uint32_t i=p+(seed>>25);
    points.push_back({int(i%1920),int(i/1920)});
  }
  std::sort(points.begin(),points.end(),[](auto a,auto b) {
    return std::tie(a.x,a.y)<std::tie(b.x,b.y);
  });
  return points;
}

struct Totals {
  size_t zero=0,constant=0,boundary=0,anchorOnly=0,opaque=0,clear=0;
  size_t rows=0,visits=0,legs=0,stored=0,pairs=0,atoms=0,tests=0,fans=0,peak=0;
  void add(const src::Pixel& p,const Record& r) {
    const auto& c=p.cost;
    rows+=c.rows; visits+=c.visits; legs+=c.legs; stored+=c.stored;
    pairs+=c.pairs; atoms+=c.atoms; tests+=c.tests;
    zero+=r.type==Type::Zero;
    constant+=r.type==Type::Constant;
    if (r.type==Type::Boundary) {
      ++boundary;
      anchorOnly+=c.changes==c.throughAnchor;
      opaque+=r.raw[3]==0x3c00;
      clear+=r.raw[3]==0;
      fans+=r.edges.size();
      peak=std::max(peak,r.edges.size());
    }
  }
};

void export_pair(int first) {
  const auto* dir=std::getenv("PLD_CUT_EXPORT");
  ASSERT_TRUE(dir && *dir);
  const auto path=std::filesystem::path(dir)/("beam"+std::to_string(first));
  ASSERT_FALSE(std::filesystem::exists(path));
  const auto points=addresses();
  ASSERT_EQ(points.size(),16200u);
  std::vector<Site> all(points.size());
  for (size_t i=0;i<points.size();++i) {
    all[i].x=points[i].x;
    all[i].y=points[i].y;
  }
  src::Work work;
  Totals total;
  unsigned next=0;
  stock_pair(first,[&](unsigned k,const auto& list,const Overlay& stock) {
    ASSERT_EQ(k,next++);
    ASSERT_LT(k,16u);
    ASSERT_EQ(stock.width,1920);
    ASSERT_EQ(stock.height,1080);
    const auto pixels=src::sample(list,points,work,src::Fans::ChangesOnly);
    ASSERT_EQ(pixels.size(),points.size());
    for (size_t i=0;i<points.size();++i) {
      const auto& p=pixels[i];
      const auto [x,y]=points[i];
      ASSERT_FALSE(p.failure)<<"source error "<<p.failure<<" step="<<k<<" x="<<x<<" y="<<y;
      auto& r=all[i].steps[k];
      r=pack(p,stock,size_t(y)*stock.width+x);
      total.add(p,r);
    }
  });
  ASSERT_FALSE(::testing::Test::HasFatalFailure());
  ASSERT_EQ(next,16u);
  ASSERT_EQ(total.zero+total.constant+total.boundary,points.size()*16);
  std::cout<<"beamSource first="<<first<<" zero="<<total.zero<<" constant="<<total.constant
           <<" boundary="<<total.boundary<<" only_radial_changes="<<total.anchorOnly
           <<" boundary_opaque="<<total.opaque<<" boundary_clear="<<total.clear
           <<" fans="<<total.fans<<" peak="<<total.peak<<" draws="<<work.draws
           <<" segments="<<work.segments<<" bins="<<work.entries<<" box_tests="<<work.boxTests
           <<" paint_rows="<<total.rows<<" visits="<<total.visits<<" legs="<<total.legs
           <<" stored="<<total.stored<<" pairs="<<total.pairs<<" atoms="<<total.atoms
           <<" ray_tests="<<total.tests<<std::endl;
  pqbeam::save(path.c_str(),first,all);
}
TEST(Beam, Flight) { export_pair(200); }
TEST(Beam, Zoom) { export_pair(535); }
} // namespace
} // namespace pqbeam
