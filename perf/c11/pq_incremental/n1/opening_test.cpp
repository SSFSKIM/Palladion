// CPU-only paired probe. Every dense traversal is on the test/oracle side.
#include "opening.h"
#include "paint_boundary.h"
#include "w_math.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <vector>

namespace palladion::pq::opening {
namespace {
using namespace render::tier0;
using U=uint32_t;

Record pack(const Overlay& o, size_t p) {
  Record r{};
  for (unsigned c=0;c<4;++c) {
    r[c]=std::bit_cast<uint16_t>(_Float16(o.rgba[p*4+c]));
    r[c+4]=std::bit_cast<uint16_t>(_Float16(o.alpha_at[p*4+c]));
  }
  return r;
}

TEST_F(MathPackage, PinnedOpening) {
  ASSERT_EQ(opened->package_hash().hex(),"170712cbeea9e918edbe23770e59c3816608947a789958f52c4c3fa18feac5ac");
  ThreadPool pool(1);
  Probe probe(pool,paths(opened));
  StripBuilder stock(pool);
  StripBuffer strips;
  Overlay image;
  std::vector<Record> opening(size_t(width)*height);
  size_t warm=0, reraster=0, changed=0, support=0;
  // Frame zero changes program after opening. No partial opening may be
  // seeded from a later step. Seek through a shorter bypass then return.
  for (unsigned frame : {0u,1u,2u,14u,60u,599u,1u}) {
    ASSERT_NO_FATAL_FAILURE(describe(frame));
    OverlayLists fresh;
    ASSERT_NO_FATAL_FAILURE(oracle(frame,fresh));
    for (unsigned k=0;k<steps;++k) {
      SCOPED_TRACE(frame);
      SCOPED_TRACE(k);
      stock.build(fresh.steps.at(k),{},strips);
      resolve(strips,pool,image);
      auto start=std::chrono::steady_clock::now();
      const bool served=probe.build(*description,k);
      const auto us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
      const auto& w=probe.last();
      ASSERT_EQ(served,frame!=60 && (frame!=0 || k==0));
      if (!served) {
        const auto& v=probe.fallback();
        ASSERT_TRUE(v.program.tiles==strips.tiles && v.commands==strips.commands && v.data==strips.data);
        ASSERT_TRUE(std::ranges::equal(v.paints,strips.paints));
        continue;
      }
      ASSERT_LE(w.bytes,Probe::default_limit);
      std::vector<uint8_t> exact(8100);
      for (U p=0;p<width*height;++p) {
        const U x=p%width, y=p/width;
        const auto r=pack(image,p);
        if (probe.record(x,y)!=r) FAIL()<<"raw mismatch "<<x<<','<<y;
        if (!k && probe.pick(x,y)!=image.entity[p]) FAIL()<<"pick mismatch "<<x<<','<<y;
        if (!w.seed && opening[p]!=r) exact[(y/4)*30+x/64]|=uint8_t(1u<<((x/8)%8));
        if (!k) opening[p]=r;
      }
      if (!w.seed) {
        ASSERT_TRUE(std::ranges::equal(exact,probe.changed()));
        ASSERT_LE(w.changed,w.candidates);
        ++warm;
        support+=w.pages;
        reraster+=w.candidates;
        changed+=w.changed;
      }
      std::cout<<"frame="<<frame<<" k="<<k<<" seed="<<w.seed<<" retained_B="<<w.bytes
               <<" support="<<w.pages<<" ranks="<<w.ranks<<" postings="<<w.postings
               <<" raster="<<w.candidates<<" different="<<w.changed<<" us="<<us<<'\n';
    }
  }
  ASSERT_EQ(warm,39u);
  ASSERT_GT(changed,0u);
  ASSERT_LT(reraster,support);
}

TEST_F(MathPackage, IdentityOcclusionAndReturn) {
  boundary::Inputs inputs;
  ThreadPool pool(1);
  Probe probe(pool,inputs.paths());
  auto back=inputs.draw(3), top=back;
  back.entity=21;
  top.entity=42;
  top.color={0,1,0,1};
  auto make=[&] {
    scene::View view;
    view.frame_size={1920,1080};
    view.steps.push_back({{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}});
    scene::DescriptionBuilder b;
    b.view(view);
    b.overlay_step({back,top});
    return b.finish();
  };
  ASSERT_TRUE(probe.build(*make(),0));
  ASSERT_TRUE(probe.last().seed);
  const auto green=probe.record(3,3);
  ASSERT_EQ(probe.pick(3,3),42u);
  top.entity=0;
  ASSERT_TRUE(probe.build(*make(),0));
  ASSERT_EQ(probe.last().candidates,0u);
  ASSERT_EQ(probe.pick(3,3),0u);
  back.color={1,0,0,1};
  ASSERT_TRUE(probe.build(*make(),0));
  ASSERT_GT(probe.last().candidates,0u);
  ASSERT_EQ(probe.last().changed,0u); // hidden input changed, stored halves did not
  ASSERT_EQ(probe.record(3,3),green);
  top.opacity=0x1p-30f;
  ASSERT_TRUE(probe.build(*make(),0));
  ASSERT_GT(probe.last().changed,0u);
  ASSERT_NE(probe.record(3,3),green);
  ASSERT_EQ(probe.pick(3,3),0u); // positive, despite rounding to zero
  top.opacity=1.f;
  ASSERT_TRUE(probe.build(*make(),0));
  ASSERT_EQ(probe.record(3,3),green);
  // B and then A again as later steps: the base is opening, not the
  // preceding pose. Skipping a new opening must revoke that pairing.
  auto pose=make();
  scene::DescriptionBuilder group;
  group.view(*pose->view);
  group.overlay_step({back,top});
  auto blue=top;
  blue.color={0,0,1,1};
  group.overlay_step({back,blue});
  group.overlay_step({back,top});
  auto three=group.finish();
  ASSERT_TRUE(probe.build(*three,0));
  ASSERT_TRUE(probe.build(*three,1));
  ASSERT_NE(probe.record(3,3),green);
  ASSERT_TRUE(probe.build(*three,2));
  ASSERT_EQ(probe.record(3,3),green);
  ASSERT_EQ(probe.last().candidates,0u);
  probe.skip_opening();
  ASSERT_FALSE(probe.build(*three,1));
  Probe limited(pool,inputs.paths(),0);
  ASSERT_FALSE(limited.build(*make(),0));
  ASSERT_EQ(limited.last().bytes,0u);
}
}  // namespace
}  // namespace palladion::pq::opening

int main(int argc, char** argv) {
  if (!std::getenv("PLD_W_MATH")) return 2;
  testing::InitGoogleTest(&argc,argv);
  return RUN_ALL_TESTS();
}
