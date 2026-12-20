#pragma once
#include "beam_history.h"
#include <cstring>

namespace pqbeam {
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
