// Test-only compile pass. Geometry and all-white/opaque classification are
// fixed across uses. No Y5 record, frame position or future pose is read.
#pragma once
#include "retained.h"
#include <array>
#include <cstdint>
#include <vector>

namespace palladion::pq::opening::prior {
using namespace render::tier0;
using Bits=uint64_t;
using U=uint32_t;
constexpr Bits all=~Bits{0};

inline bool compatible(const Paint& a,const Paint& b) {
  auto white=[](const Paint& p) {
    return p.color[0]==p.color[3] && p.color[1]==p.color[3] && p.color[2]==p.color[3];
  };
  return white(a) && white(b) && !((a.flags^b.flags)&kPaintOpaque);
}

// When the common refinement of all sample masks fits in kFragments,
// every intermediate fragment is a union of its classes. Splitting cannot
// run out of slots. Otherwise only a single full reset proves saturation.
struct Partition {
  std::array<Bits,kFragments> classes{all};
  unsigned n=1;
  void refine(Bits mask) {
    if (mask==0 || mask==all || n>kFragments) return;
    const unsigned before=n;
    for (unsigned i=0;i<before;++i) {
      const Bits in=classes[i]&mask;
      if (!in || in==classes[i]) continue;
      if (n==kFragments) { ++n; return; }
      classes[i]^=in;
      classes[n++]=in;
    }
  }
};

struct Effect {
  Bits ink, block; // samples potentially affected; reset if paint opaque
  U points;        // point tests are independent of reconstructed coverage
};
struct Barrier {
  Bits covered=0;
  U points=0;
  bool reset=false;
  void add(Effect e) {
    covered|=e.block;
    points|=e.points;
    reset|=e.block==all;
  }
  bool needs(Effect e,bool exact) const {
    return (e.points&~points) || (e.ink && !reset && (!exact || (e.ink&~covered)));
  }
};

struct Cell {
  Partition partition;
  Barrier anywhere, later;
};

struct Proof {
  uint8_t live=0, suffix=0, white=0;
  std::array<U,8> lanes{};
};

// Interpret only the addressing and zero/full/point predicates of the
// pinned Hybrid64 commands. A simple pixel is ONE blended area accumulator:
// masks in it do not partition colour into independent samples.
template<class F>
void visit(const retained::View& s,const U* h,size_t ci,F consume) {
  const U w=s.commands[2*ci], op=w&15, x0=(w>>4)&63, x1=(w>>10)&63;
  const size_t base=size_t(h[2])+s.commands[2*ci+1];
  const bool opaque=(s.paints[w>>16].flags&kPaintOpaque)!=0;
  for (U x=x0;x<=x1;++x) {
    const bool complex=(h[3]>>(x/4))&1;
    const U col=x-x0;
    for (U y=0;y<4;++y) {
      Effect e{all,all,15};
      if (op==kOpMask) {
        const size_t p=base+col*8+2*y;
        const Bits m=Bits(s.data[p])|(Bits(s.data[p+1])<<32);
        if (!m) continue;
        e.ink=complex ? m : all;
        e.block=complex || m==all ? m : 0;
        e.points=0;
        for (U i=0;i<4;++i)
          e.points|=U((m>>((s.sample_bits>>(8*i))&255))&1)<<i;
      } else if (op==kOpAlpha) {
        const U cov=(s.data[base+2*col]>>(8*y))&255;
        e.ink=cov ? all : 0;
        e.block=cov==255 ? all : 0;
        e.points=(s.data[base+2*col+1]>>(4*y))&15;
        if (!cov && !e.points) continue;
      }
      consume(4*x+y,uint8_t(1u<<(x/8)),e,opaque);
    }
  }
}

// Transient proofs use eight masks per command. The retained index
// needs masks only for groups intersected by the command span.
inline std::vector<Proof> compile(const retained::View& s) {
  std::vector<Proof> result(s.commands.size()/2);
  for (size_t t=0;t<s.columns.size();++t) {
    const U* h=s.tiles.data()+4*t;
    if (!h[1]) continue;
    std::array<Cell,256> cells{};
    const size_t end=size_t(h[0])+h[1];
    for (size_t ci=h[0];ci<end;++ci)
      visit(s,h,ci,[&](U lane,uint8_t,Effect e,bool opaque) {
        auto& cell=cells[lane];
        cell.partition.refine(e.ink);
        if (opaque) cell.anywhere.add(e);
      });
    for (size_t ci=end;ci>h[0];) {
      auto& proof=result[--ci];
      visit(s,h,ci,[&](U lane,uint8_t bit,Effect e,bool opaque) {
        auto& cell=cells[lane];
        const bool exact=cell.partition.n<=kFragments;
        proof.live|=bit;
        if (cell.later.needs(e,exact)) proof.suffix|=bit;
        if (cell.anywhere.needs(e,exact)) {
          proof.white|=bit;
          // Scratch is column-major across 64 columns; packed pages are row-major.
          const U x=lane/4, y=lane%4;
          proof.lanes[x/8]|=1u<<(8*y+x%8);
        }
        if (opaque) cell.later.add(e);
      });
    }
  }
  return result;
}
}  // namespace palladion::pq::opening::prior
