// Standalone private CPU test against bcb086f23. No archive, device or graph.
#include "w_math.h"
#include "opening.h"
#include "split.h"

#include <iostream>

namespace palladion::pq::split {
namespace {
using namespace render::tier0;

// Paired and unavailable visits, in exactly the order of ba62dcf19.
TEST_F(MathPackage, PostedSplit) {
  ASSERT_EQ(opened->package_hash().hex(),"170712cbeea9e918edbe23770e59c3816608947a789958f52c4c3fa18feac5ac");
  ThreadPool pool(1);
  opening::Probe anchor(pool, paths(opened));
  retained::Producer inputs(pool, paths(opened)); // independent source for the posted arms
  StripBuilder stock(pool);
  StripBuffer strips;
  Overlay pixels;
  Program program;
  unsigned visit = 0;
  struct Expected { U frame, pages, different; };
  constexpr Expected visits[] = {{0,0,0}, {1,3589,9507}, {2,3589,9436}, {14,3589,9384},
                                 {60,0,0}, {599,3506,9013}, {1,3589,9507}};
  for (const auto [frame, pages, different] : visits) {
    SCOPED_TRACE(visit);
    ASSERT_NO_FATAL_FAILURE(describe(frame));
    ASSERT_TRUE(description->scene3->lights.empty());
    ASSERT_EQ(description->scene3->environment, scene::Vec3{});
    OverlayLists fresh;
    ASSERT_NO_FATAL_FAILURE(oracle(frame, fresh));
    Input in;
    std::vector<Truth> truth;
    bool paired = true;
    for (U k = 0; k < 8; ++k) {
      const bool served = anchor.build(*description, k);
      const auto v = inputs.build(*description, k);
      if (inputs.last().result == retained::Result::Installed) program = {};
      if (!served) paired = false;
      if (!paired) continue; // still advance both serial owners on subsequent calls
      ASSERT_FALSE(v.temporary);
      if (!k) {
        if (program.starts.empty()) program.project(v);
        in.open(v, anchor);
        truth.resize(in.jobs.size());
      } else {
        ASSERT_EQ(inputs.last().result, retained::Result::Hit);
        ASSERT_FALSE(anchor.last().seed);
        in.add(k, v.paints, anchor.candidate_pages());
      }

      // Oracle only. Check all sites, including everything omitted from support.
      stock.build(fresh.steps.at(k), {}, strips);
      resolve(strips, pool, pixels);
      for (U p=0; p<width*height; ++p) {
        const U x=p%width, y=p/width;
        const auto site=in.index.at((y/4*30+x/64)*8+x%64/8);
        Raw raw;
        for (U c=0; c<4; ++c) {
          raw[c]=pack(pixels.rgba[4*p+c]);
          raw[4+c]=pack(pixels.alpha_at[4*p+c]);
        }
        if (raw != anchor.record(x,y)) FAIL() << "anchor raw " << k << ':' << p;
        if (!k && pixels.entity[p] != anchor.pick(x,y)) FAIL() << "opening pick " << p;
        if (site == missing) {
          if (raw != Raw{} || (!k && pixels.entity[p])) FAIL() << "outside support " << k << ':' << p;
        } else {
          truth.at(site)[k][(y%4)*8+x%8]=raw;
        }
      }
      if (k==7) {
        ASSERT_NE(pages, 0u);
        // v.data is borrowed only inside this call, never past another build.
        const auto result = compare(in, program, v.data, truth, {});
        EXPECT_EQ(result.q, 7*pages);
        EXPECT_EQ(result.i, pages);
        EXPECT_EQ(result.holes, 0u);
        EXPECT_EQ(result.d, different);
        std::cout << "split visit=" << visit << " frame=" << frame << ' ' << result << '\n';
      }
    }
    ASSERT_EQ(paired, pages != 0);
    if (!paired) std::cout << "split visit=" << visit << " frame=" << frame << " unavailable\n";
    ++visit;
  }
}

// Synthetic raw control for carry and reconstruction, including bit 31.
// A run across the 3/4 cut must not close there, even for identical colour.
TEST(PostedSplit, CutHolesAndPointOnly) {
  const Raw a{0x231a,0,0,0x3804,0x3c00,0,0x3c00,0};
  const Raw b{0x231a,0,0,0x3804,0,0x3c00,0,0x3c00};
  const Raw c{0x065e,0,0,0x3c00,0x3c00,0x3c00,0x3c00,0x3c00};
  const RGB bg{0x1p-10f,0,0};
  std::vector<Truth> truth(5);
  for (auto& seq : truth) for (auto& page : seq) page.fill(a);
  for (U k=2;k<=6;++k) truth[0][k][31]=b;
  truth[0][7][31]=c;
  for (U k=1;k<=3;++k) truth[0][k][k]=b; // single early change at each time
  truth[1][1][7]=c;
  truth[1][2][7]=b;
  truth[1][5][7]=c; // crossing with holes
  truth[2][2][9]=c; // early only
  truth[3][6][2]=b; // late only; last page held
  constexpr U roles[]{0xfe,0x26,0x04,0x40,0};
  Input in;
  for (U j=0;j<truth.size();++j) in.jobs.push_back({j,roles[j],truth[j][0]});
  const auto ref=reference(truth[0],31,bg);
  EXPECT_EQ(ref.linear[0],0x3ab3070au);
  EXPECT_EQ(ref.rgba&255u,4u);
  const auto render=[&](U j,U lo,U hi,Batch& out) {
    for (U k=lo;k<hi;++k) if (in.jobs[j].role&bit(k)) out[k-lo]=truth[j][k];
  };
  const auto result=exercise(in,truth,bg,render);
  EXPECT_EQ(result.i,2u);
  EXPECT_EQ(result.holes,1u);
  EXPECT_EQ(result.one,3u);
  EXPECT_EQ(result.many,2u);
  EXPECT_EQ(result.q,12u);
  EXPECT_EQ(result.d,12u);
  EXPECT_EQ(result.all.bytes(),6176u); // 352 opening reads, 12 masks, 14 raw
  EXPECT_EQ(result.early_only.bytes(),3848u);
  EXPECT_EQ(result.full.bytes(),7168u);
  EXPECT_EQ(result.hybrid.bytes(),3832u); // one of two state lanes needs opening again
  // A discarded point-only step must be rejected even on a held-output byte.
  in.jobs[3].role=0;
  EXPECT_THROW((void)exercise(in,truth,bg,render), std::runtime_error);
}
} // namespace
} // namespace palladion::pq::split
