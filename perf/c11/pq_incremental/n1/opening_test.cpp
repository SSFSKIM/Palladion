// CPU-only paired probe. Every dense traversal is on the test/oracle side.
#include "opening.h"
#include "prior.h"
#include "paint_boundary.h"
#include "w_math.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstring>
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

// Each byte describes one 8x4 page; bit k-1 means step k might change it.
struct Overlap {
  size_t q=0, i=0, r=0;
  bool operator==(const Overlap&) const = default;
};

constexpr Overlap overlap(std::span<const uint8_t> roles) {
  Overlap result;
  for (auto bits:roles) {
    result.q+=std::popcount(bits);
    const auto late=bits&0x78u;
    if ((bits&7u) && late) {
      ++result.i;
      result.r+=late!=0x78u;
    }
  }
  return result;
}
// All seven, k1+k7, k2 alone, all four late, none: only the second
// overlaps both batches while missing a late step. Counts are pages,
// not individual missing steps.
constexpr std::array<uint8_t,5> example{127,65,2,120,0};
static_assert(overlap(example)==Overlap{14,2,1});

TEST_F(MathPackage, PinnedOpening) {
  ASSERT_EQ(opened->package_hash().hex(),"170712cbeea9e918edbe23770e59c3816608947a789958f52c4c3fa18feac5ac");
  ThreadPool pool(1);
  Probe probe(pool,paths(opened));
  StripBuilder stock(pool);
  StripBuffer strips;
  Overlay image, reference_open;
  std::vector<Record> opening(size_t(width)*height);
  size_t warm=0, reraster=0, changed=0, support=0;
  // Frame zero changes program after opening. No partial opening may be
  // seeded from a later step. Seek through a shorter bypass then return.
  size_t visit=0;
  const std::array<size_t,7> expected_d{0,9507,9436,9384,0,9013,9507};
  for (unsigned frame : {0u,1u,2u,14u,60u,599u,1u}) {
    ASSERT_NO_FATAL_FAILURE(describe(frame));
    OverlayLists fresh;
    ASSERT_NO_FATAL_FAILURE(oracle(frame,fresh));
    std::vector<uint8_t> roles(8100*8);
    size_t q=0, d=0, oracle_d=0, later=0;
    size_t q0=0, live=0, suffix=0, unrounded=0, guarded=0;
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
      std::vector<uint8_t> exact(8100), raw(8100);
      for (U p=0;p<width*height;++p) {
        const U x=p%width, y=p/width;
        const auto r=pack(image,p);
        if (probe.record(x,y)!=r) FAIL()<<"raw mismatch "<<x<<','<<y;
        if (!k && probe.pick(x,y)!=image.entity[p]) FAIL()<<"pick mismatch "<<x<<','<<y;
        if (!w.seed && opening[p]!=r) exact[(y/4)*30+x/64]|=uint8_t(1u<<((x/8)%8));
        if (!w.seed && (std::memcmp(&image.rgba[4*p],&reference_open.rgba[4*p],4*sizeof(float)) ||
                        std::memcmp(&image.alpha_at[4*p],&reference_open.alpha_at[4*p],4*sizeof(float))))
          raw[(y/4)*30+x/64]|=uint8_t(1u<<((x/8)%8));
        if (!k) opening[p]=r;
      }
      if (!k) std::swap(reference_open,image);
      if (!w.seed) {
        ASSERT_TRUE(std::ranges::equal(exact,probe.changed()));
        ASSERT_LE(w.candidates,w.suffix);
        ASSERT_LE(w.suffix,w.live);
        ASSERT_LE(w.live,w.original);
        size_t float_pages=0;
        auto missing=raw;
        for (auto page:probe.candidate_pages()) missing[page/8]&=uint8_t(~(1u<<(page%8)));
        for (size_t t=0;t<raw.size();++t) {
          ASSERT_EQ(missing[t],0)<<"pre-half omission at header "<<t;
          ASSERT_EQ(exact[t]&~raw[t],0);
          float_pages+=std::popcount(raw[t]);
        }
        ASSERT_LE(w.changed,float_pages);
        ASSERT_LE(float_pages,w.candidates);
        if (k) {
          ++later;
          guarded+=w.guarded;
          q0+=w.original;
          live+=w.live;
          suffix+=w.suffix;
          unrounded+=float_pages;
          q+=w.candidates;
          d+=w.changed;
          for (auto page:probe.candidate_pages()) roles.at(page)|=uint8_t(1u<<(k-1));
          for (U t=0;t<exact.size();++t) {
            oracle_d+=std::popcount(exact[t]);
            for (U m=exact[t];m;m&=m-1)
              ASSERT_NE(roles[8*t+std::countr_zero(m)]&(1u<<(k-1)),0u);
          }
        }
        ++warm;
        support+=w.pages;
        reraster+=w.candidates;
        changed+=w.changed;
      }
      std::cout<<"frame="<<frame<<" k="<<k<<" seed="<<w.seed<<" retained_B="<<w.bytes
               <<" support="<<w.pages<<" ranks="<<w.ranks<<" postings="<<w.postings
               <<" guarded="<<w.guarded<<" compiled="<<w.compiled<<" posted="<<w.original
               <<" live="<<w.live<<" suffix="<<w.suffix
               <<" raster="<<w.candidates<<" different="<<w.changed<<" us="<<us<<'\n';
    }
    std::cout<<"batches visit="<<visit++<<" frame="<<frame<<" later="<<later;
    if (later!=7) {
      std::cout<<" unavailable\n";
      continue;
    }
    const auto cost=overlap(roles);
    ASSERT_EQ(cost.q,q);
    ASSERT_EQ(oracle_d,d);
    ASSERT_EQ(q0,frame==599 ? 24542u : 25123u);
    ASSERT_EQ(d,expected_d.at(visit-1));
    std::cout<<" guarded="<<guarded<<" Q0="<<q0<<" empty="<<q0-live
             <<" behind="<<live-suffix<<" over_white="<<suffix-q
             <<" other_equal="<<q-unrounded<<" half_only="<<unrounded-d;
    std::cout<<" Q="<<q<<" D="<<d<<" I="<<cost.i<<" R="<<cost.r
             <<" materialized_B="<<sizeof(Page)*std::min(2*q,q+2*d)
             <<" fused_bound_B="<<sizeof(Page)*(4*cost.i+cost.r)<<'\n';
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

TEST_F(MathPackage, PartialBarriers) {
  StripBuffer b;
  b.tiles={0,3,0,1};
  b.paints.resize(3);
  b.paints[0].flags=b.paints[1].flags=kPaintOpaque;
  b.commands={command_word(kOpMask,0,0,0),0, command_word(kOpMask,0,0,1),8,
              command_word(kOpFill,0,0,2),0};
  for (unsigned half=0;half<2;++half) for (int y=0;y<4;++y) {
    b.data.push_back(half ? 0 : UINT32_MAX);
    b.data.push_back(half ? UINT32_MAX : 0);
  }
  std::array<uint8_t,1> columns{1};
  const retained::View v{b,b.commands,b.data,b.paints,columns,b.tiles,64,4,64,1,1,0x30201000u,{}};
  auto proof=prior::compile(v);
  ASSERT_EQ(proof[2].suffix,1u);
  ASSERT_EQ(proof[2].white,0u); // opaque masks partition the complex pixel
  b.tiles[3]=0;
  ASSERT_EQ(prior::compile(v)[2].white,1u); // same masks only give 3/4 simple area
  b.tiles[1]=1;
  b.commands[0]=command_word(kOpAlpha,0,0,2);
  b.data[0]=0;
  b.data[1]=1;
  ASSERT_EQ(prior::compile(v)[0].white,1u); // q8 zero, point bit live
  b.data[1]=0;
  ASSERT_EQ(prior::compile(v)[0].live,0u);

  prior::Partition partition;
  partition.refine(0x5555555555555555ull);
  partition.refine(0x3333333333333333ull);
  ASSERT_EQ(partition.n,4u);
  partition.refine(0x0f0f0f0f0f0f0f0full);
  ASSERT_GT(partition.n,kFragments);
  prior::Barrier barrier;
  barrier.add({1,1,0});
  ASSERT_TRUE(barrier.needs({1,0,0},false)); // a merge could spread the change
  barrier.add({prior::all,prior::all,0});
  ASSERT_FALSE(barrier.needs({1,0,0},false)); // single reset
}

TEST_F(MathPackage, WhiteBarrier) {
  boundary::Inputs inputs;
  ThreadPool pool(1);
  Probe probe(pool,inputs.paths());
  auto back=inputs.draw(3), front=back;
  auto make=[&] {
    scene::View v;
    v.frame_size={1920,1080};
    v.steps.push_back({{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}});
    scene::DescriptionBuilder b;
    b.view(v);
    b.overlay_step({back,front});
    return b.finish();
  };
  front.opacity=.25f;
  front.entity=17;
  ASSERT_TRUE(probe.build(*make(),0));
  const auto white=probe.record(3,3);
  front.opacity=.75f;
  front.entity=0;
  ASSERT_TRUE(probe.build(*make(),0));
  ASSERT_GT(probe.last().postings,0u);
  ASSERT_EQ(probe.last().candidates,0u) << "white over white was replayed";
  ASSERT_EQ(probe.record(3,3),white);
  ASSERT_EQ(probe.pick(3,3),0u);
  back.opacity=.5f; // Old full-cover witness is no longer opaque.
  ASSERT_TRUE(probe.build(*make(),0));
  ASSERT_GT(probe.last().changed,0u);
  ASSERT_NE(probe.record(3,3),white);
  front.opacity=1.f;
  ASSERT_TRUE(probe.build(*make(),0));
  ASSERT_EQ(probe.record(3,3),white);
  back.opacity=.125f;
  ASSERT_TRUE(probe.build(*make(),0));
  ASSERT_EQ(probe.last().candidates,0u) << "unchanged opaque suffix was replayed";
  back.opacity=1.f;
  front.opacity=.5f;
  ASSERT_TRUE(probe.build(*make(),0));
  front.color={0,1,0,1}; // Same alpha; the white-stack argument no longer holds.
  ASSERT_TRUE(probe.build(*make(),0));
  ASSERT_GT(probe.last().changed,0u);
  ASSERT_NE(probe.record(3,3),white);
}
}  // namespace
}  // namespace palladion::pq::opening

int main(int argc, char** argv) {
  if (!std::getenv("PLD_W_MATH")) return 2;
  testing::InitGoogleTest(&argc,argv);
  return RUN_ALL_TESTS();
}
