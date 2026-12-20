#pragma once
// Private cold panel, after the unchanged per-pose selection and key.
#include "beam_clock.h"
#include "cpp/media/tests/delivery/geometry_local.h"
#include "../c11/pq_incremental/n1/beam_patch.h"
#include "beam_stream.h"

namespace pqbeam {
class PanelHistory {
  using U=uint32_t;
  using List=palladion::render::tier0::DisplayList;
  static constexpr U x0=918,y0=344,w=16,h=90,col=x0/64;
  static_assert((x0+w-1)/64==col && y0%4==0);
  palladion::render::tier0::ThreadPool pool{1};
  palladion::render::tier0::lift::LocalRows local{pool};
  std::vector<U> tiles;
  std::array<history_detail::Query,w*h> query;
  std::array<Record,w*h> slab;
  lane_detail::Cost lanes;
  history_detail::Bill bill;
  size_t poses=0,submitted=0,bucketed=0,swept=0,segments=0,empty=0;
  size_t emitted=0,emittedBytes=0,commands=0,packedBytes=0;
  size_t peakLocal=0,peakStrip=0,peakSlab=0;

 public:
  PanelHistory() {
    tiles.reserve((h+3)/4);
    for (U y=y0;y<y0+h;y+=4) tiles.push_back((y/4)*30+col);
    size_t i=0;
    // Absolute coordinates for geometry; the same sample in the
    // packed strip is relative to column 14 and strip row 86.
    for (U x=x0;x<x0+w;++x) for (U y=y0;y<y0+h;++y)
      query[i++]={int(x),int(y),64*(y-y0)+x%64};
  }

  // Borrowed until the next gather. The caller has retained complete
  // draws, including enclosing fills and all possible class contacts
  // over [896,960) x [344,436), at the original viewport and scale.
  std::span<const Record> gather(const List& selected) {
    namespace t=palladion::render::tier0;
    using history_detail::bytes;
    demand(selected.width==1920 && selected.height==1080);
    ++poses;
    submitted+=selected.draws.size();
    t::lift::Rows cost;
    const auto fb=local.assemble(selected,tiles,cost);
    demand(cost.strips==tiles.size() && cost.grid==tiles.size());
    bucketed+=cost.total_sweeps;
    swept+=cost.sweeps;
    empty+=cost.clears;
    emitted+=cost.emitted;
    emittedBytes+=cost.emitted_bytes;
    segments+=fb.stats.segments;
    commands+=fb.commands.size()/2;
    packedBytes+=4*(fb.tiles.size()+fb.commands.size()+fb.data.size()+fb.simple.size()+fb.complex.size())
                +fb.paints.size()*sizeof(t::Paint);
    peakLocal=std::max(peakLocal,local.workspace()+cost.temp);
    peakStrip=std::max(peakStrip,bytes(fb.tiles)+bytes(fb.commands)+bytes(fb.data)+
                       bytes(fb.simple)+bytes(fb.complex)+bytes(fb.paints)+bytes(fb.positions));

    // The window is dense, but only 16 columns of each wide tile are
    // requested. Use the unchanged stock lane body at those offsets.
    // Independently consume the SAME active items before reassembly;
    // do not derive transmission or discard contacts from stock alpha.
    const lane_detail::Program program(fb,lanes);
    size_t live=sizeof(slab);
    stream_detail::transpose(selected,local,query,bill,[&](size_t i,const auto& p,U at) {
      if (p.failure) {
        std::cerr<<"panelSourceFailure pose="<<(poses-1)<<" x="<<query[i].x
                 <<" y="<<query[i].y<<" reason="<<p.failure<<std::endl;
        throw std::runtime_error("unresolved panel transmission");
      }
      auto& r=slab[i];
      r=history_detail::record(p,program,at);
      ++bill.records;
      bill.fans+=r.edges.size();
      bill.boundary+=r.type==Type::Boundary;
      bill.zero+=r.type==Type::Zero;
      live+=bytes(r.edges);
    });
    peakSlab=std::max(peakSlab,live);
    demand(lanes.calls==poses*slab.size() && bill.records==lanes.calls);
    return slab;
  }

  void report() const {
    const auto& a=bill.work;
    std::cout<<"panelSource poses="<<poses<<" records="<<bill.records
             <<" submitted="<<submitted<<" active="<<a.draws
             <<" stock_segments="<<segments<<" extra_flatten=0"
             <<" bucketed_rows="<<bucketed<<" swept_rows="<<swept
             <<" emitted_commands="<<emitted<<" emitted_cmd_data_B="<<emittedBytes
             <<" packed_tiles="<<poses*tiles.size()<<" empty_tiles="<<empty
             <<" packed_commands="<<commands<<" packed_B="<<packedBytes
             <<" available="<<lanes.available<<" lane_commands="<<lanes.commands
             <<" complex="<<lanes.complex<<" fill="<<lanes.fill<<" mask="<<lanes.mask
             <<" alpha="<<lanes.alpha<<" overflows="<<lanes.overflows
             <<" reused_segments="<<a.segments<<" entries="<<a.entries<<" box_tests="<<a.boxTests
             <<" visits="<<bill.visits<<" legs="<<bill.legs<<" pairs="<<bill.pairs
             <<" atoms="<<bill.atoms<<" ray_tests="<<bill.tests<<" zero="<<bill.zero
             <<" boundary="<<bill.boundary<<" fans="<<bill.fans
             <<" peak_local_B="<<peakLocal<<" peak_strip_B="<<peakStrip
             <<" peak_bins_B="<<bill.peakBins<<" peak_pixel_B="<<bill.peakPixels
             <<" index_B="<<sizeof(query)+history_detail::bytes(tiles)
             <<" peak_slab_B="<<peakSlab<<std::endl;
  }
};

// Executed separately after sealing. Compare every field, including
// the exact order and bits of the fans, with the full display path.
inline void panelControls() {
  namespace t=palladion::render::tier0;
  using Path=palladion::curve::Path;
  using Rule=t::FillRule;
  auto box=[](Path& p,float l,float top,float r,float bottom) {
    p.move_to({l,top}).line_to({r,top}).line_to({r,bottom}).line_to({l,bottom}).close();
  };
  Path outer,ink,silent,remote,stroke,ring;
  box(outer,-50,-50,2048,1300); // inside without any local edges
  box(ink,900,340,918.5f,440);
  silent.move_to({917,340}).line_to({917,440}).close();
  box(remote,700,330,760,450);
  box(stroke,931.25f,430,935,440);
  box(ring,899,331,956,480);
  box(ring,922.5f,347.25f,932.5f,433.25f);
  t::DisplayList selected{1920,1080,{}};
  t::Draw far{&remote,{},{0,1,0,1},Rule::NonZero,55};
  PanelHistory panel;
  TimeHistory reference;
  t::ThreadPool pool{1};
  t::StripBuilder builder(pool);
  t::StripBuffer full;
  size_t checked=0;
  auto verify=[&] {
    auto unfiltered=selected;
    unfiltered.draws.insert(unfiltered.draws.begin(),far);
    const auto got=panel.gather(selected);
    builder.build(unfiltered,{},full);
    const auto expected=reference.gather(unfiltered,full);
    demand(got.size()==1440 && got.size()==expected.size());
    for (size_t i=0;i<got.size();++i) {
      const auto& a=got[i];
      const auto& b=expected[i];
      demand(a.raw==b.raw && a.owner==b.owner && a.type==b.type && a.edges.size()==b.edges.size());
      for (size_t k=0;k<a.edges.size();++k) {
        using Bits=std::array<uint64_t,5>;
        demand(std::bit_cast<Bits>(a.edges[k])==std::bit_cast<Bits>(b.edges[k]));
      }
      ++checked;
    }
    return got;
  };
  selected.draws.push_back({&outer,{},{0,0,1,1},Rule::NonZero,7});
  selected.draws.push_back({&ink,{},{1,0,0,1},Rule::NonZero,27});
  const auto alone=verify().front();
  // No paint at any tap. Removing this draw changes a neighbouring
  // half pixel from MASK to byte alpha in the original 4x4 tile.
  selected.draws.push_back({&silent,{},{0,1,0,1},Rule::NonZero,99});
  const auto paired=verify().front();
  demand(alone.raw!=paired.raw && alone.owner==27 && paired.owner==27);
  demand(alone.type==Type::Zero && paired.type==Type::Zero);
  selected.draws={{&outer,{},{},Rule::NonZero,50},
                  {&ring,{},{0,0,.5f,.5f},Rule::EvenOdd,42},
                  {&stroke,{},{.25f,0,0,.25f},Rule::NonZero,0}};
  const auto detail=verify();
  demand(detail.front().owner==42 && detail.back().owner==0);
  demand(detail[14*90+89].type==Type::Boundary);
  selected.draws.clear();
  for (const auto& r:verify()) demand(!r.owner && r.type==Type::Constant && r.edges.empty());
  std::cout<<"panelControls exact="<<checked<<" class_flip=1 remote=1 zero_owner=1 clear=1\n";
}
} // namespace pqbeam
