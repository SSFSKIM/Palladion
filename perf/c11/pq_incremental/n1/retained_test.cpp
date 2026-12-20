// Private serial control. No packaged input is synthesized in this file.
#include "retained.h"
#include "paint_boundary.h"
#include "w_math.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <stdexcept>
#include <tuple>

namespace palladion::pq::retained {
namespace {
using namespace render::tier0;

auto counts(const StripStats& s) {
  return std::tie(s.segments, s.commands, s.mask_px, s.alpha_px, s.fill_px, s.complex_tiles,
                  s.gap_violations, s.self_mask_px, s.complex_tiles4);
}

struct Retained : MathPackage {
  ThreadPool pool{1};
  StripBuilder stock{pool};
  StripBuffer ref;
  Overlay expected, got;

  void check(View v, const DisplayList& fresh) {
    stock.build(fresh,{},ref);
    const auto& w=v.program;
    ASSERT_EQ(w.width,ref.width);
    ASSERT_EQ(w.height,ref.height);
    ASSERT_EQ(w.wide_w,ref.wide_w);
    ASSERT_EQ(w.tiles_x,ref.tiles_x);
    ASSERT_EQ(w.tiles_y,ref.tiles_y);
    ASSERT_EQ(w.mode,ref.mode);
    ASSERT_EQ(w.sample_bits,ref.sample_bits);
    ASSERT_TRUE(w.positions==ref.positions && w.simple==ref.simple && w.complex==ref.complex);
    ASSERT_TRUE(w.tiles==ref.tiles && w.commands==ref.commands && w.data==ref.data);
    ASSERT_EQ(counts(w.stats),counts(ref.stats));
    ASSERT_EQ(v.paints.size(),ref.paints.size());
    if (!v.paints.empty())
      ASSERT_EQ(0,std::memcmp(v.paints.data(),ref.paints.data(),v.paints.size_bytes()));
    ASSERT_EQ(v.tiles.data(),w.tiles.data());
    ASSERT_EQ(v.commands.data(),w.commands.data());
    ASSERT_EQ(v.data.data(),w.data.data());

    // Unmodified linked oracle vs borrowed-word resolve, including point alphas and IDs.
    resolve(ref,pool,expected);
    resolve(v,pool,got);
    ASSERT_EQ(got.width,expected.width);
    ASSERT_EQ(got.height,expected.height);
    ASSERT_EQ(got.overflows,expected.overflows);
    ASSERT_TRUE(got.entity==expected.entity);
    ASSERT_EQ(got.rgba.size(),expected.rgba.size());
    ASSERT_EQ(got.alpha_at.size(),expected.alpha_at.size());
    ASSERT_EQ(0,std::memcmp(got.rgba.data(),expected.rgba.data(),got.rgba.size()*sizeof(float)));
    ASSERT_EQ(0,std::memcmp(got.alpha_at.data(),expected.alpha_at.data(),got.alpha_at.size()*sizeof(float)));

    // Same header-only remap as the compact grid. Derive the complete byte
    // independently, without opening/held pruning. No command/data copies.
    ASSERT_EQ(v.columns.size(),ref.tiles.size()/4);
    std::vector<uint32_t> headers, source;
    for (uint32_t t=0; t<v.columns.size(); ++t) {
      const auto* h=ref.tiles.data()+4*t;
      uint32_t mask=0;
      for (uint32_t j=0; j<h[1]; ++j) {
        auto word=ref.commands.at(2*(h[0]+j));
        for (unsigned x=(word>>4)&63; x<=((word>>10)&63); ++x) mask|=1u<<(x/8);
      }
      ASSERT_EQ(mask,v.columns[t]);
      if (mask) {
        source.push_back(t);
        headers.insert(headers.end(),v.tiles.begin()+4*t,v.tiles.begin()+4*t+4);
      }
    }
    if (headers.empty()) return;
    v.tiles=headers;
    v.tiles_x=1;
    v.tiles_y=int(source.size());
    v.width=64;
    v.height=4*v.tiles_y;
    resolve(v,pool,got);
    ASSERT_EQ(got.entity.size(),256*source.size());
    for (size_t i=0; i<source.size(); ++i) for (unsigned y=0; y<4; ++y) {
      const size_t src=(source[i]/ref.tiles_x*4+y)*width + source[i]%ref.tiles_x*64;
      const size_t dst=i*256+y*64;
      ASSERT_EQ(0,std::memcmp(&got.rgba[4*dst],&expected.rgba[4*src],256*sizeof(float)));
      ASSERT_EQ(0,std::memcmp(&got.alpha_at[4*dst],&expected.alpha_at[4*src],256*sizeof(float)));
      ASSERT_EQ(0,std::memcmp(&got.entity[dst],&expected.entity[src],64*sizeof(uint32_t)));
    }
  }
};

TEST_F(Retained, EmptyPathAtPaintLimit) {
  boundary::Inputs inputs;
  Producer p(pool,inputs.paths(),16u<<20);
  const auto at=inputs.frame(kMaxPaints-1,true,71);
  const auto stock_at=inputs.stock(*at,pool);
  ASSERT_EQ(stock_at.paints.size(),kMaxPaints);
  ASSERT_FALSE(stock_at.commands.empty());
  ASSERT_EQ(stock_at.commands.front()>>16,kMaxPaints-1);
  const auto v=p.build(*at,0);
  ASSERT_EQ(p.last().result,Result::Installed);
  ASSERT_TRUE(v.commands==stock_at.commands && v.data==stock_at.data);
  ASSERT_TRUE(std::ranges::equal(v.paints,stock_at.paints));
  const auto hot=p.build(*inputs.frame(kMaxPaints-1,true,0),0);
  ASSERT_EQ(p.last().result,Result::Hit);
  ASSERT_EQ(hot.paints.size(),kMaxPaints);
  ASSERT_EQ(hot.paints.back().entity,0u);
  // The empty key was retained: dropping it is not a cache hit.
  p.build(*inputs.frame(kMaxPaints-1,false,20),0);
  ASSERT_EQ(p.last().result,Result::Shorter);
  const auto over=inputs.frame(kMaxPaints,false,1);
  ASSERT_THROW(inputs.stock(*over,pool),std::length_error);
  ASSERT_THROW(p.build(*over,0),std::length_error);
  p.build(*at,0);
  ASSERT_EQ(p.last().result,Result::Hit);
}

TEST_F(Retained, FailedCallReportsResident) {
  boundary::Inputs inputs;
  Producer p(pool,inputs.paths());
  const auto good=inputs.frame(1,false,23);
  p.build(*good,0);
  const auto capacity=p.last().retained_bytes;
  ASSERT_GT(capacity,0u);
  auto failed=[&] {
    const auto& c=p.last();
    EXPECT_NE(c.result,Result::Installed);
    EXPECT_NE(c.result,Result::Hit);
    EXPECT_NE(c.result,Result::Shorter);
    EXPECT_NE(c.result,Result::Oversize);
    EXPECT_EQ(c.retained_bytes,capacity);
    EXPECT_EQ(c.output_bytes,0u);
  };
  ASSERT_THROW(p.build(*good,1),std::out_of_range);
  failed();
  EXPECT_EQ(p.last().fetches,0u);
  const auto over=inputs.frame(kMaxPaints,false,1);
  ASSERT_THROW(p.build(*over,0),std::length_error);
  failed();
  p.build(*good,0);
  EXPECT_EQ(p.last().result,Result::Hit);
  EXPECT_EQ(p.last().retained_bytes,capacity);
}

TEST_F(Retained, UnorderedSeeks) {
  ASSERT_EQ(opened->package_hash().hex(),"170712cbeea9e918edbe23770e59c3816608947a789958f52c4c3fa18feac5ac");
  Producer producer(pool,paths(opened));
  struct Request { unsigned frame,k; Result result; };
  const Request requests[]={
    {0,0,Result::Installed}, {0,1,Result::Installed}, {599,0,Result::Hit},
    {120,0,Result::Shorter}, {60,0,Result::Shorter}, {1,7,Result::Hit},
    {0,0,Result::Shorter}, {60,1,Result::Hit}, {1,0,Result::Hit}
  };
  const StripBuffer* donor=nullptr;
  std::cout<<"frame step result raw fetches retained_B output_B build_us\n";
  for (auto [frame,k,want] : requests) {
    SCOPED_TRACE(frame);
    SCOPED_TRACE(k);
    ASSERT_NO_FATAL_FAILURE(describe(frame));
    OverlayLists fresh;
    ASSERT_NO_FATAL_FAILURE(oracle(frame,fresh));
    const auto start=std::chrono::steady_clock::now();
    auto v=producer.build(*description,k);
    const auto us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
    const auto& c=producer.last();
    ASSERT_EQ(c.result,want);
    ASSERT_LE(c.retained_bytes,Producer::default_limit);
    if (want==Result::Installed) donor=&v.program;
    ASSERT_EQ(bool(v.temporary),want==Result::Shorter);
    if (!v.temporary) ASSERT_TRUE(v.program.paints.empty());
    if (want==Result::Hit) {
      ASSERT_EQ(c.fetches,0u);
      ASSERT_EQ(donor,&v.program);
    } else {
      ASSERT_GT(c.fetches,0u);
      if (want==Result::Shorter) ASSERT_NE(donor,&v.program);
    }
    std::cout<<frame<<' '<<k<<' '<<int(c.result)<<' '<<description->overlay[k]->draws.size()
             <<' '<<c.fetches<<' '<<c.retained_bytes<<' '<<c.output_bytes<<' '<<us<<'\n';
    ASSERT_NO_FATAL_FAILURE(check(v,fresh.steps.at(k)));
  }
}

TEST_F(Retained, ReplacementAndRebinding) {
  ASSERT_NO_FATAL_FAILURE(describe(0));
  OverlayLists fresh;
  ASSERT_NO_FATAL_FAILURE(oracle(0,fresh));
  auto tagged=fresh.steps.front();
  for (size_t i=0; i<tagged.draws.size(); ++i) tagged.draws[i].entity=uint32_t(i+1);
  stock.build(tagged,{},ref);
  resolve(ref,pool,expected);
  const auto it=std::find_if(expected.entity.begin(),expected.entity.end(),[](auto id){return id!=0;});
  ASSERT_NE(it,expected.entity.end());
  const size_t pixel=size_t(it-expected.entity.begin());
  const auto raw=description->overlay.front()->draws;
  auto a=*raw[*it-1], b=*raw[*it%raw.size()];
  ASSERT_NE(a.geometry.hash,b.geometry.hash);
  a.entity=31;
  a.opacity=1.f;
  b.entity=47;
  b.opacity=1.f;
  auto faint=a;
  faint.entity=0;
  faint.opacity=0x1p-30f;
  auto off=b;
  off.opacity=0.f;
  auto edit=[&](Producer& p, std::vector<scene::Draw2> draws, Result want, float scale=1.f) {
    auto view=*description->view;
    view.frame_size[0]*=scale;
    scene::DescriptionBuilder builder;
    builder.view(view);
    builder.overlay_step(std::move(draws));
    auto f=builder.finish();
    auto bytes=scene::to_snapshot(*f);
    OverlayLists lists;
    overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data()),width,height,
                  paths(independent),kFlattenTolerance,lists);
    auto v=p.build(*f,0);
    ASSERT_EQ(p.last().result,want);
    ASSERT_EQ(p.last().fetches==0,want==Result::Hit || f->overlay[0]->draws.empty());
    ASSERT_NO_FATAL_FAILURE(check(v,lists.steps.front()));
  };
  Producer p(pool,paths(opened));
  ASSERT_NO_FATAL_FAILURE(edit(p,{b,a,a},Result::Installed));
  ASSERT_EQ(expected.entity[pixel],31u);
  ASSERT_NO_FATAL_FAILURE(edit(p,{off,b,a,faint},Result::Hit));
  ASSERT_EQ(expected.entity[pixel],0u);
  ASSERT_NO_FATAL_FAILURE(edit(p,{b,a},Result::Shorter));
  ASSERT_NO_FATAL_FAILURE(edit(p,{},Result::Shorter));
  ASSERT_NO_FATAL_FAILURE(edit(p,{b,a,a},Result::Hit));
  ASSERT_EQ(expected.entity[pixel],31u);
  ASSERT_NO_FATAL_FAILURE(edit(p,{a,b,a},Result::Installed)); // same multiset, different order
  ASSERT_NO_FATAL_FAILURE(edit(p,{a,b,a},Result::Installed,1.25f));
  ASSERT_NO_FATAL_FAILURE(edit(p,{a,b,a},Result::Hit,1.25f));

  // Fail after a matching prefix has already rebound rank zero. The
  // partially written palette must never be treated as a complete hit.
  bool fail=false;
  Producer guarded(pool,[&](const schema::Hash256& key) {
    if (fail) throw std::runtime_error("forced resource failure");
    return paths(opened)(key);
  });
  ASSERT_NO_FATAL_FAILURE(edit(guarded,{a,b,a},Result::Installed));
  scene::DescriptionBuilder bad;
  bad.view(*description->view);
  bad.overlay_step({faint,b,b});
  fail=true;
  ASSERT_THROW(guarded.build(*bad.finish(),0),std::runtime_error);
  ASSERT_NO_FATAL_FAILURE(edit(guarded,{a,b,a},Result::Hit));
  ASSERT_EQ(expected.entity[pixel],31u);

  Producer none(pool,paths(opened),0);
  ASSERT_NO_FATAL_FAILURE(edit(none,{a},Result::Oversize));
  ASSERT_NO_FATAL_FAILURE(edit(none,{a},Result::Oversize));
  ASSERT_EQ(none.last().retained_bytes,0u);
}
}  // namespace
}  // namespace palladion::pq::retained

int main(int argc, char** argv) {
  if (!std::getenv("PLD_W_MATH")) return 2;
  testing::InitGoogleTest(&argc,argv);
  return RUN_ALL_TESTS();
}
