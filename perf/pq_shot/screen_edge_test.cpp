// Private bridge to the classroom-ink geometry. Eight cases on
// one crop, independent of the camera. Use stock 1080p coordinates: a
// recentered tiny framebuffer could conceal an edge rounding difference.
#include "palladion/render/tier0/resolve.h"
#include "docs/doperpowers/ledgers/2026-12-20-classroom-ink/packed.h"
#include "cpp/render/regions/tests/no_view_fold.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <iostream>

namespace {
using namespace palladion;
namespace t=render::tier0;
using Record=std::array<uint16_t,8>;
constexpr int W=1920,H=1080, X=944,Y=496,C=48,R=24;
constexpr std::array<int,8> offsets{1,1,58,155,287,155,58,1};
constexpr std::array<float,4> colour{.125f,.75f,.9375f,1};
uint16_t pack(float x) { return std::bit_cast<uint16_t>(_Float16(x)); }

// Area of A*u+B*v <= n/32 in a unit square for {A,B}={1,2}.
// Count in 4096ths, including both tiny corner caps.
int units(int n) {
  if (n<=0) return 0;
  if (n>=96) return 4096;
  if (n>64) return 4096-(96-n)*(96-n);
  if (n>32) return 64*n-1024;
  return n*n;
}

TEST(ScreenEdge, PackedRunIdentity) {
  t::ThreadPool pool(1);
  t::StripBuilder builder(pool);
  t::StripBuffer program;
  t::Overlay stock;
  for (int a:{2,1}) for (int side:{-1,1}) for (float opacity:{1.f,.5f}) {
    const int b=3-a;
    std::array<Record,C*R> previous{};
    std::array<int,C*R> old{};
    int changed=0,cut=0,vanish=0,saturate=0,pointErrors=0,ownerErrors=0;
    int actualSplits=0,idealSplits=0,extra=0,lost=0,fallback=0,idealFallback=0,wrong=0;
    double worst=0;
    for (size_t j=0;j<offsets.size();++j) {
      // Intersect with y=-4 and y=1084, sufficiently far beyond the
      // measured patch, then close the other three sides outside it.
      auto edge=[&](float y) { return 962.f+(offsets[j]/32.f-b*(y-500.f))/a; };
      const float far=side<0 ? -4096.f : 4096.f;
      curve::Path path;
      path.move_to({edge(-4),-4}).line_to({edge(H+4),H+4})
          .line_to({far,H+4}).line_to({far,-4}).close();
      t::DisplayList list;
      list.width=W;list.height=H;
      auto paint=colour;
      for (auto& v:paint) v*=opacity;
      list.draws.push_back({&path,{},paint,t::FillRule::NonZero,73});
      builder.build(list,{},program);
      ASSERT_EQ(program.stats.gap_violations,0u);
      t::resolve(program,pool,stock);
      for (int y=Y;y<Y+R;++y) for (int x=X;x<X+C;++x) {
        const int n=offsets[j]+32*(a*(962-x)+b*(500-y));
        const int area=side<0 ? units(n) : 4096-units(n);
        const auto i=(y-Y)*C+x-X,p=y*W+x;
        Record got{},predicted{};
        const float f=area/4096.f;
        // This fixture is a single edge. Tier 0 encodes area as an
        // unsigned byte before paint multiplication and half packing.
        // Sample-position alphas do not use that quantized area.
        const auto packed=room::ink::packedColour(paint,f);
        bool covered=true;
        for (int k=0;k<4;++k) {
          const auto lane=t::standard_4x()[k];
          const bool left=32*(a*lane.x+b*lane.y)<=n;
          const bool in=side<0 ? left : !left;
          covered&=in;
          got[k]=pack(stock.rgba[4*p+k]);
          got[4+k]=pack(stock.alpha_at[4*p+k]);
          predicted[k]=pack(packed[k]);
          predicted[4+k]=pack(in ? opacity : 0);
          pointErrors+=got[4+k]!=predicted[4+k];
          if (!k) ownerErrors+=stock.entity[p]!=(in ? 73u : 0u);
        }
        const float alpha=stock.rgba[4*p+3];
        const double halfAlpha=double(std::bit_cast<_Float16>(got[3]));
        wrong+=predicted!=got;
        changed+=halfAlpha!=double(f*opacity);
        worst=std::max(worst,std::abs(halfAlpha-double(f*opacity)));
        cut+=area>0 && area<4096;
        vanish+=area>0 && alpha==0;
        saturate+=area<4096 && alpha==1;
        fallback+=opacity==1 && covered && alpha<1;
        idealFallback+=opacity==1 && covered && area<4096;
        if (j) {
          // Nested half-planes: equal area means exactly equal analytic
          // states, including all four point tests for these non-ties.
          bool exact=area!=old[i],observed=got!=previous[i];
          idealSplits+=exact;actualSplits+=observed;
          lost+=exact&&!observed;extra+=!exact&&observed;
        }
        old[i]=area;
        previous[i]=got;
      }
    }
    std::cout<<"screen A="<<a<<" B="<<b<<" side="<<side<<" opacity="<<opacity
             <<" sites="<<C*R*8<<" cut="<<cut<<" changed="<<changed<<" peak_alpha="<<worst
             <<" zero="<<vanish<<" full="<<saturate<<" points_wrong="<<pointErrors
             <<" owner_wrong="<<ownerErrors<<" predicted_wrong="<<wrong
             <<" fallback="<<fallback<<" analytic_fallback="<<idealFallback
             <<" splits="<<actualSplits<<" analytic_splits="<<idealSplits
             <<" lost="<<lost<<" extra="<<extra<<'\n';
    EXPECT_EQ(pointErrors,0);
    EXPECT_EQ(ownerErrors,0);
    EXPECT_EQ(wrong,0);
    EXPECT_GT(cut,0);
    EXPECT_EQ(lost,0);
    EXPECT_EQ(extra,0);
    EXPECT_GT(vanish,0);
    if (opacity==1) EXPECT_LT(fallback,idealFallback);
  }
}
} // namespace

namespace {
// Same packed Screen record, same view and owners, different spatial
// correlation. No all-points-covered fallback, no shallow sliver, and
// no dependence on motion or on reduced coverage precision.
TEST(ScreenEdge, EqualRecordsDoNotDetermineConditionalLight) {
  t::ThreadPool pool(1);
  t::StripBuilder builder(pool);
  t::StripBuffer program;
  t::Overlay overlay;
  Record first{};
  std::array<int,2> conditioned{};
  int pointCode=-1;
  for (int a:{1,2}) {
    // At (962,500) the black half-plane is a*u+(3-a)*v <= 1.5.
    const auto x=[a](float y) { return 962.f+(1.5f-(3-a)*(y-500.f))/a; };
    curve::Path path;
    path.move_to({x(-4),-4}).line_to({x(H+4),H+4})
        .line_to({-4096,H+4}).line_to({-4096,-4}).close();
    t::DisplayList list;
    list.width=W; list.height=H;
    list.draws.push_back({&path,{},{0,0,0,1},t::FillRule::NonZero,73});
    builder.build(list,{},program);
    t::resolve(program,pool,overlay);
    constexpr int p=500*W+962;
    Record raw;
    unsigned mask=0,visible=0,white=0;
    for(int j=0;j<4;++j) {
      raw[j]=pack(overlay.rgba[p*4+j]);
      raw[j+4]=pack(overlay.alpha_at[p*4+j]);
      const auto lane=t::standard_4x()[j];
      if(raw[j+4]) mask|=1u<<j;
      else {
        ++visible;
        white+=lane.x>lane.y; // fixed display-linear white triangle u>v
      }
    }
    ASSERT_EQ(mask,5u);
    ASSERT_EQ(visible,2u);
    ASSERT_EQ(overlay.entity[p],73u);
    if(a==1) first=raw;
    else ASSERT_EQ(raw,first);
    auto code=[&](float light) {
      namespace f=no_view_fold::detail;
      return int(std::lround(255*f::encode(f::light(raw,0,light,1))));
    };
    const int point=code(float(white)/visible);
    if(a==1) pointCode=point;
    else EXPECT_EQ(point,pointCode);
    // u+2v or 2u+v cuts the diagonal at (.5,.5). For 2u+v,
    // the covered white triangle has base .75 on v=0 and height
    // .5. The open half thus has white fraction (.5-.1875)/.5.
    // Swapping axes preserves ink area and exchanges white/black.
    conditioned[a-1]=code(a==2 ? .625f : .375f);
  }
  EXPECT_LT(conditioned[0],pointCode);
  EXPECT_GT(conditioned[1],pointCode);
  std::cout<<"screen_alias alpha16="<<first[3]<<" point_mask=5 point="<<pointCode
           <<" open_white_3_8="<<conditioned[0]<<" open_white_5_8="<<conditioned[1]<<'\n';
}
} // namespace
