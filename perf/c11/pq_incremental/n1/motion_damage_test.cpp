// Evidence only: evaluate the actual sample coordinates, not the
// candidate's integer edge thresholds or its row envelope.
#include "motion_damage.h"
#include "palladion/render/tier0/pattern.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>

namespace palladion::pq::motion {
namespace {
using U=uint32_t;
using Packed=std::array<uint16_t,8>;
constexpr uint16_t one=0x3c00;
constexpr int a=8*1320+540,b=8*1420+540;

struct Edge {
  std::array<U,4> hits{};
  Edge(int e,U x,U y) {
    const auto positions=render::tier0::standard_4x();
    for (U j=0;j<4;++j) {
      const auto [sx,sy]=positions[j];
      for (U k=0;k<steps;++k)
        if (8*(x+sx)+(y+sy)<e+5*int(k)) hits[j]|=1u<<k;
    }
  }
};

TEST(Damage, TightRowEnvelope) {
  // Include single-unit shifts (holes in the projection), both frame
  // edges, all eight row phases, a reverse seek and an unchanged view.
  for (U y:{0u,1u,2u,3u,4u,5u,6u,7u,540u,height-1}) {
    for (int start:{-100,-32,0,9,a,b,int(8*width)-10,int(8*width)+4}) {
      for (int delta:{0,1,2,7,8,41,b-a}) {
        U lo=width,hi=0;
        for (U x=0;x<width;++x) {
          if (Edge(start,x,y).hits==Edge(start+delta,x,y).hits) continue;
          lo=std::min(lo,x);
          hi=x+1;
        }
        const auto want=std::pair{hi ? lo : 0u,hi};
        ASSERT_EQ(damage::range(start,start+delta,y),want)<<y<<':'<<start<<':'<<delta;
        ASSERT_EQ(damage::range(start+delta,start,y),want);
      }
    }
  }
}

TEST(Damage, StaticSupportAndPickAreDistinct) {
  // Every possible point support, including the normalized zero-sum
  // fallback, partial transmission and packed alpha just below one.
  constexpr U x=1320,y=540,p=y*width+x;
  for (int phase=-40;phase<=10;++phase) {
    const int before=a+phase,after=before+1;
    const auto old=Edge(before,x,y).hits,now=Edge(after,x,y).hits;
    for (U mask=0;mask<16;++mask) {
      Packed raw{};
      bool affected=false;
      for (U j=0;j<4;++j) {
        const bool open=mask&(1u<<j);
        raw[4+j]=open ? one-1 : one;
        affected|=(open || !mask) && old[j]!=now[j];
      }
      for (U alpha:{0u,0x3800u,0x3bffu,0x3c00u}) {
        raw[3]=uint16_t(alpha);
        const bool light=alpha!=one && affected;
        ASSERT_EQ(damage::colour(before,after,p,raw),light);
        for (U label:{0u,17u}) {
          const bool id=!label && ((old[0]^now[0])&1u);
          ASSERT_EQ(damage::pick(before,after,p,label),id);
          ASSERT_EQ(damage::changed(after,before,p,raw,label),light || id);
        }
      }
    }
  }
}

TEST(Damage, OverlayAloneCannotCertifyThePicture) {
  // Same empty overlay in an untouched 4x4 cell. Carrying its old
  // scene weight is stale. Replicating the new left lane horizontally
  // also changes the number of bright samples in the shutter.
  constexpr U x=1420,y=540,p=y*width+x;
  auto count=[](const Edge& edge) {
    U sum=0;
    for (U bits:edge.hits) sum+=std::popcount(bits);
    return sum;
  };
  const auto stale=count(Edge(a,x,y)),left=count(Edge(b,x,y)),right=count(Edge(b,x+3,y));
  EXPECT_EQ(stale,0u);
  EXPECT_GT(left,right);
  EXPECT_GT(right,stale);
  const Packed clear{};
  EXPECT_TRUE(damage::changed(a,b,p,clear,0));
  EXPECT_TRUE(damage::changed(a,b,p+3,clear,0));

  // The opening sample can change underneath an opaque, unlabelled
  // overlay. Conversely all four point alphas may be one while area
  // is still translucent: then the backdrop uses four equal weights.
  constexpr U q=y*width+1320;
  Packed covered{0,0,0,one,one,one,one,one};
  EXPECT_FALSE(damage::colour(a,b,q,covered));
  EXPECT_TRUE(damage::changed(a,b,q,covered,0));
  EXPECT_FALSE(damage::changed(a,b,q,covered,42));
  covered[3]=0x3800;
  EXPECT_TRUE(damage::changed(a,b,q,covered,42));
}
} // namespace
} // namespace palladion::pq::motion
