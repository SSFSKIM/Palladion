#pragma once
#include "beam_history.h"
#include <cstring>

namespace pqbeam {
namespace lane_detail {
using namespace palladion::render::tier0;
using U=uint32_t;

// group.cmake checks the stock resolve.cpp SHA and generates the
// unchanged scalar body except for a counted paint table lookup.
#include "pq-group-state.inc"

struct Cost {
  size_t available=0,calls=0,empty=0,complex=0,commands=0;
  size_t fill=0,mask=0,alpha=0,overflows=0;
};
inline const Paint& lookup(const StripBuffer& fb,U rank,U op,bool,Cost& r) {
  r.fill+=op==kOpFill;
  r.mask+=op==kOpMask;
  r.alpha+=op==kOpAlpha;
  return fb.paints[rank];
}

// Offsets are always tile-major, then row-major inside a 64x4 tile.
// LocalRows packs one tile across. Full-screen callers supply the
// original tile-column count and convert raster coordinates first.
struct Program {
  const StripBuffer& fb;
  Cost& r;
  int width,height,sb[4];
  Program(const StripBuffer& buffer,Cost& cost,int columns=1)
      :fb(buffer),r(cost),width(fb.width),height(fb.height) {
    demand(columns>0 && width==64*columns && fb.wide_w==64 && fb.tiles_x==columns && fb.tiles_y>0 &&
           height==fb.tiles_y*4 && fb.tiles.size()==size_t(fb.tiles_y)*columns*kTileWords &&
           fb.mode==Mode::Hybrid64 && !fb.stats.gap_violations);
    for (int k=0;k<4;++k) {
      sb[k]=int((fb.sample_bits>>(8*k))&255);
      demand(sb[k]<kSamples);
    }
    r.available+=size_t(width)*height;
  }
  void gather(U at,Record& out) const {
    const int lx=int(at%64),ly=int((at/64)%4);
    const auto* tw=fb.tiles.data()+size_t(at/256)*kTileWords;
    const U first=tw[0],count=tw[1],dbase=tw[2],complex4=tw[3];
    ++r.calls;
    r.empty+=!count;
    r.commands+=count;
    Pixel s;
#include "pq-group-pixel.inc"
    r.complex+=!simple;
    r.overflows+=s.overflows;
    for (U c=0;c<4;++c) {
      out.raw[c]=std::bit_cast<uint16_t>(_Float16(acc[c]));
      out.raw[c+4]=std::bit_cast<uint16_t>(_Float16(1.f-s.t[c]));
    }
    out.owner=s.entity;
  }
};
} // namespace lane_detail

class Lanes {
  lane_detail::Cost cost;
 public:
  template<class Sink,class Assembly>
  size_t add(Sink& h,unsigned f,unsigned j,const palladion::render::tier0::DisplayList& list,
             std::span<const uint32_t> dirty,const palladion::render::tier0::StripBuffer& fb,
             const Assembly& assembly) {
    const auto before=cost.calls;
    const lane_detail::Program program(fb,cost);
    h.local(f,j,list,dirty,program,assembly);
    return cost.calls-before;
  }
  void report() const {
    const auto& r=cost;
    // Logical operand reads, not memory traffic. No float image is
    // written, zero-filled, or read back by this arm.
    std::cout<<"beamLanes available="<<r.available<<" requested="<<r.calls
             <<" empty="<<r.empty<<" complex="<<r.complex<<" commands="<<r.commands
             <<" fill="<<r.fill<<" mask="<<r.mask<<" alpha="<<r.alpha
             <<" overflows="<<r.overflows<<" header_B="<<16*r.calls
             <<" command_B="<<8*r.commands<<" coverage_B="<<8*(r.mask+r.alpha)
             <<" packed_B="<<20*r.calls<<" full_planes_B="<<36*r.available
             <<" pixel_state_B="<<sizeof(lane_detail::Pixel)
             <<" program_B="<<sizeof(lane_detail::Program)<<" counters_B="<<sizeof(cost)<<'\n';
  }
};

// Run only in the independent control process. Exercise both paths on
// the same 64x4-packed stream, not just a colour or exposure checksum.
inline void laneControls() {
  namespace t=palladion::render::tier0;
  using U=uint32_t;
  t::StripBuffer fb;
  fb.width=64; fb.height=12; fb.tiles_x=1; fb.tiles_y=3;
  const auto& pattern=t::standard_pattern();
  fb.positions=pattern.positions;
  for (U k=0;k<4;++k) fb.sample_bits|=U(pattern.bits[k])<<(8*k);
  auto paint=[&](U owner,float alpha) {
    auto& p=fb.paints.emplace_back();
    p.flags=alpha==1 ? t::kPaintOpaque : 0u;
    p.entity=owner;
    p.color[0]=alpha*.25f;
    p.color[1]=alpha*.625f;
    p.color[2]=alpha*.875f;
    p.color[3]=alpha;
    for (U c=0;c<4;++c) p.fixed[c]=t::to_fixed(p.color[c]);
  };
  paint(17,.375f); paint(91,1); paint(123,.5f);
  // Empty tile; seven disjoint translucent masks in a complex lane
  // force fragment overflow. Other columns carry a simple mask, an
  // ALPHA span with independent point bits, and untouched pixels.
  fb.tiles={0,0,0,0, 0,9,0,1, 9,2,68,0};
  for (U i=0;i<7;++i) {
    fb.commands.insert(fb.commands.end(),{t::command_word(t::kOpMask,1,1,0),8*i});
    for (U y=0;y<4;++y) fb.data.insert(fb.data.end(),{1u<<(i+y),0});
  }
  fb.commands.insert(fb.commands.end(),{t::command_word(t::kOpMask,7,7,1),56,
                                        t::command_word(t::kOpAlpha,8,9,2),64,
                                        t::command_word(t::kOpFill,0,63,0),0,
                                        t::command_word(t::kOpAlpha,63,63,1),0});
  fb.data.insert(fb.data.end(),{~0u,~0u,0,0,0x55555555,0xaaaaaaaa,0,~0u,
                                  0x007f80ff,0x1248,0xfe4000bf,0x8360,0x008040ff,0x1e0f});
  t::ThreadPool pool{1};
  t::Overlay dense;
  t::resolve(fb,pool,dense);
  lane_detail::Cost cost;
  const lane_detail::Program program(fb,cost);
  // Non-raster order, coprime stride visits each address once.
  for (U i=0;i<768;++i) {
    const U at=(i*173+29)%768;
    Record r;
    program.gather(at,r);
    for (U c=0;c<4;++c) {
      demand(r.raw[c]==std::bit_cast<uint16_t>(_Float16(dense.rgba[4*at+c])));
      demand(r.raw[4+c]==std::bit_cast<uint16_t>(_Float16(dense.alpha_at[4*at+c])));
    }
    demand(r.owner==dense.entity[at]);
  }
  demand(cost.calls==768 && cost.overflows>0 && cost.overflows==dense.overflows);
  demand(cost.mask && cost.alpha && cost.fill && cost.empty==256 && cost.complex==16);
  std::cout<<"laneControls pixels="<<cost.calls<<" overflow="<<cost.overflows
           <<" complex="<<cost.complex<<" empty="<<cost.empty<<" mismatches=0\n";
}
} // namespace pqbeam
