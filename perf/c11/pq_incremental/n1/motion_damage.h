// Private I4 witness: one translating two-colour edge, unchanged view
// transform, samples in standard_4x order. Not a general view-motion bound.
#pragma once
#include "motion.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>

namespace palladion::pq::motion::damage {
namespace detail {
using I=int64_t;
using U=uint32_t;
static_assert(steps==8);
// 8*(x+sx)+y+sy < edge8+5*k. The right side is integral, so
// floor(8*sx+sy) suffices. Keep sample order, not sorted order.
inline constexpr std::array<I,4> phase{3,7,1,5};

inline I first(I d,int edge8) {
  // First k with d < edge8+5*k, or eight if there is no hit.
  return std::clamp<I>(d-edge8+5,0,5*steps)/5;
}
inline bool differs(int old8,int new8,I base,U support) {
  for (U j=0;j<4;++j) if (support&(1u<<j)) {
    const I d=base+phase[j];
    if (first(d,old8)!=first(d,new8)) return true;
  }
  return false;
}
inline I base(U p) { return 8*I(p%width)+p/width; }
} // namespace detail

// Smallest contiguous changed-sample range on a pixel row. Empty =
// [0,0). For a change we need 8*x+y+phase[j]-5*k in [min,max).
// The extrema +7 and -34 give the two bounds. Trim endpoints for
// narrow displacements where not every integer phase is attainable.
inline std::pair<uint32_t,uint32_t> range(int old8,int new8,uint32_t y) {
  using namespace detail;
  if (old8==new8) return {};
  const I a=std::min(old8,new8),b=std::max(old8,new8);
  auto ceil8=[](I n) { return U(std::clamp<I>((n+7)/8,0,width)); };
  U lo=ceil8(a-y-7),hi=ceil8(b-y+34);
  if (b-a<8) {
    while (lo<hi && !differs(old8,new8,8*I(lo)+y,15)) ++lo;
    while (lo<hi && !differs(old8,new8,8*I(hi-1)+y,15)) --hi;
  }
  if (lo==hi) return {};
  return {lo,hi};
}

// Only for a proved unchanged single overlay state at all eight
// instants in BOTH exposures. The exact area-one branch ignores the
// backdrop. Otherwise even area zero uses the correlated weights.
// Packed point records equal to one exclude their samples unless
// all four are one, in which case I4 assigns each a quarter.
inline bool colour(int old8,int new8,uint32_t p,const std::array<uint16_t,8>& held) {
  constexpr uint16_t one=0x3c00;
  if (held[3]==one) return false;
  uint32_t support=0;
  for (uint32_t j=0;j<4;++j) if (held[j+4]!=one) support|=1u<<j;
  return detail::differs(old8,new8,detail::base(p),support ? support : 15u);
}

// The label is the resolved opening overlay ID, NOT its owner rank.
// A zero ID falls through to view sample zero even at area one.
// Rebind labels independently; an ID change is not edge motion.
inline bool pick(int old8,int new8,uint32_t p,uint32_t opening_label) {
  const auto d=detail::base(p)+detail::phase[0];
  return !opening_label && ((d<old8)!=(d<new8));
}
inline bool changed(int old8,int new8,uint32_t p,const std::array<uint16_t,8>& held,
                    uint32_t opening_label) {
  return pick(old8,new8,p,opening_label) || colour(old8,new8,p,held);
}
} // namespace palladion::pq::motion::damage
