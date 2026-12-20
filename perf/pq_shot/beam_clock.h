#pragma once
// Private time-of-sample probe: consume one original full display
// list at a time. The caller owns the SDK clock and sequence checks.
#include "beam_lanes.h"

namespace pqbeam {
class TimeHistory {
  using U=uint32_t;
  using List=palladion::render::tier0::DisplayList;
  using Buffer=palladion::render::tier0::StripBuffer;
  std::array<pqfilm::direct::Address,1440> xy;
  std::array<Record,1440> slab;
  pqfilm::direct::Work geometry;
  lane_detail::Cost lanes;
  size_t poses=0,stripPeak=0,segments=0,commands=0;
  size_t zero=0,boundaries=0,fans=0,legs=0,pairs=0,tests=0;
  size_t peakPixels=0,peakSlab=0;
 public:
  TimeHistory() {
    size_t i=0;
    for (int x=918;x<934;++x) for (int y=344;y<434;++y) xy.at(i++)={x,y};
    demand(i==xy.size());
  }

  // Synchronous borrow: the next pose replaces the previous slab.
  // The stock program and the original display list must refer to
  // this same pose. Neither field is reconstructed from the other.
  std::span<const Record> gather(const List& list,const Buffer& stock) {
    namespace src=pqfilm::direct;
    using history_detail::bytes;
    demand(list.width==1920 && list.height==1080 &&
           stock.width==list.width && stock.height==list.height);
    lane_detail::Program program(stock,lanes,30);
    stripPeak=std::max(stripPeak,bytes(stock.tiles)+bytes(stock.commands)+bytes(stock.data)+
                       bytes(stock.simple)+bytes(stock.complex)+bytes(stock.paints)+bytes(stock.positions));
    segments+=stock.stats.segments;
    commands+=stock.commands.size()/2;
    const auto pixels=src::sample(list,xy,geometry,src::Fans::ChangesOnly);
    demand(pixels.size()==slab.size());
    size_t pixelStorage=bytes(pixels),slabStorage=sizeof(slab);
    for (size_t i=0;i<slab.size();++i) {
      const auto [x,y]=xy[i];
      const U tile=U(y/4)*30+U(x/64);
      const U at=tile*256+U(y%4)*64+U(x%64);
      const auto& p=pixels[i];
      if (p.failure) {
        std::cerr<<"clockSourceFailure pose="<<poses<<" x="<<x<<" y="<<y
                 <<" reason="<<p.failure<<std::endl;
        throw std::runtime_error("unresolved clock transmission");
      }
      auto& r=slab[i];
      r=history_detail::record(p,program,at);
      zero+=r.type==Type::Zero;
      boundaries+=r.type==Type::Boundary;
      fans+=r.edges.size();
      legs+=p.cost.legs;
      pairs+=p.cost.pairs;
      tests+=p.cost.tests;
      pixelStorage+=p.dynamicBytes();
      slabStorage+=bytes(r.edges);
    }
    peakPixels=std::max(peakPixels,pixelStorage);
    peakSlab=std::max(peakSlab,slabStorage);
    ++poses;
    demand(lanes.calls==poses*slab.size());
    return slab;
  }
  void report() const {
    std::cout<<"clockSource poses="<<poses<<" records="<<lanes.calls
             <<" stock_segments="<<segments
             <<" stock_commands="<<commands<<" stock_peak_B="<<stripPeak
             <<" lane_commands="<<lanes.commands<<" complex="<<lanes.complex
             <<" fill="<<lanes.fill<<" mask="<<lanes.mask<<" alpha="<<lanes.alpha
             <<" overflows="<<lanes.overflows<<" extra_flatten="<<geometry.draws
             <<" segments="<<geometry.segments<<" entries="<<geometry.entries
             <<" box_tests="<<geometry.boxTests<<" legs="<<legs<<" pairs="<<pairs
             <<" ray_tests="<<tests<<" zero="<<zero<<" boundary="<<boundaries
             <<" fans="<<fans<<" peak_pixel_storage_B="<<peakPixels
             <<" peak_slab_B="<<peakSlab<<std::endl;
  }
};

// After the real spool is sealed. Compare a non-tile-aligned slab
// to all stock fields from the independent full-frame resolve.
inline void clockControls() {
  namespace t=palladion::render::tier0;
  t::ThreadPool pool{1};
  t::StripBuilder builder{pool};
  t::StripBuffer fb;
  t::Overlay dense;
  t::DisplayList list{1920,1080,{}};
  palladion::curve::Path first,last,diagonal;
  first.move_to({918.25f,344}).line_to({919,344}).line_to({919,345}).line_to({918.25f,345}).close();
  last.move_to({933.5f,433}).line_to({934,433}).line_to({934,434}).line_to({933.5f,434}).close();
  diagonal.move_to({916,360}).line_to({939,409}).line_to({920,380}).close();
  list.draws.push_back({&first,{},{.5f,0,0,.5f},t::FillRule::NonZero,73});
  list.draws.push_back({&last,{},{0,1,0,1},t::FillRule::NonZero,99});
  list.draws.push_back({&diagonal,{},{0,0,.75f,.75f},t::FillRule::EvenOdd,212});
  builder.build(list,{},fb);
  t::resolve(fb,pool,dense);
  TimeHistory source;
  const auto slab=source.gather(list,fb);
  demand(slab.size()==1440);
  for (int y=344;y<434;++y) for (int x=918;x<934;++x) {
    const size_t i=1920*y+x;
    const auto& r=slab[(x-918)*90+(y-344)];
    for (unsigned c=0;c<4;++c) {
      demand(r.raw[c]==std::bit_cast<uint16_t>(_Float16(dense.rgba[4*i+c])));
      demand(r.raw[c+4]==std::bit_cast<uint16_t>(_Float16(dense.alpha_at[4*i+c])));
    }
    demand(r.owner==dense.entity[i]);
  }
  auto mass=[](const Record& r) {
    demand(r.type==Type::Boundary);
    double sum=0;
    for (auto e:r.edges) sum+=.5*(e.a.x*e.b.y-e.a.y*e.b.x)*e.weight;
    return sum;
  };
  demand(slab.front().owner==73 && mass(slab.front())==.625);
  demand(slab.back().owner==0 && mass(slab.back())==.5);
  // The next pose may erase everything. Neither owners nor geometry
  // from the preceding borrowed slab may survive.
  list.draws.clear();
  builder.build(list,{},fb);
  const auto clear=source.gather(list,fb);
  demand(clear.size()==1440);
  for (const auto& r:clear)
    demand(!r.owner && r.raw==Record{}.raw && r.type==Type::Constant && r.edges.empty());
  std::cout<<"clockControls dense=1440 clear=1440 corners=2 mismatches=0\n";
}
} // namespace pqbeam
