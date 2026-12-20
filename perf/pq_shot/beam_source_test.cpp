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

Record pack(const src::Pixel& pixel,const Overlay& stock,size_t i);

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

void export_pair(int first);
TEST(Beam, Flight) { export_pair(200); }
TEST(Beam, Zoom) { export_pair(535); }
} // namespace
} // namespace pqbeam
