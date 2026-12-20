// Private one-step CPU control. The caller owns a writable BGRA frame;
// reset if the previous picture is unavailable (including pool reuse).
#pragma once
#include "palladion/render/tier0/resolve.h"
#include "cpp/render/regions/tests/no_view_fold.h"

#include <bit>
#include <cstring>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace tangent_sparse {
namespace {
using namespace palladion::render::tier0;
using namespace no_view_fold;
#include "pq-group-state.inc"

struct Bill {
  uint64_t headers=0, spans=0, sites=0, visits=0, hits=0, covered=0;
  uint64_t restores=0, clears=0, full=0, overflows=0;
};
const Paint& lookup(const StripBuffer& fb, uint32_t rank, uint32_t, bool, Bill& r) {
  ++r.hits;
  return fb.paints[rank];
}

uint32_t bgra(uint32_t rgba) {
  return (rgba & 0xff00ff00u) | ((rgba & 255u)<<16) | ((rgba>>16)&255u);
}

class Painter {
  Bill r;
  Traffic traffic;
  int width=0, height=0;
  RGB background{};
  std::vector<uint64_t> prior;

 public:
  explicit Painter(size_t = 0) {}
  bool reusable(std::string_view,const RGB&) const { return false; }
  void revisit(std::string_view,const RGB&,uint8_t*,int) {
    throw std::logic_error("no reversal available");
  }
  void paint(const StripBuffer& fb, const RGB& bg, uint8_t* data, int stride, bool reset,
             std::string_view = {}) {
    static_assert(std::endian::native==std::endian::little);
    if (!data || fb.wide_w!=64 || fb.width<=0 || fb.height<=0 ||
        fb.width!=64*fb.tiles_x || fb.height!=4*fb.tiles_y || stride<4*fb.width ||
        fb.tiles.size()!=size_t(fb.tiles_x)*fb.tiles_y*kTileWords)
      throw std::logic_error("expected whole 64x4 tiles in a writable BGRA canvas");
    const uint32_t clear=bgra(detail::picture(bg,0,traffic,0).rgba);
    const bool init=reset || fb.width!=width || fb.height!=height || bg!=background;
    if (init) {
      width=fb.width; height=fb.height; background=bg;
      prior.assign(fb.tiles.size()/kTileWords,0);
      ++r.full;
    }
    int sb[4];
    for (int i=0;i<4;++i) sb[i]=int((fb.sample_bits>>(8*i))&255);
    for (size_t tile=0;tile<prior.size();++tile) {
      const auto* h=fb.tiles.data()+tile*kTileWords;
      const uint32_t first=h[0], count=h[1], dbase=h[2], complex4=h[3];
      ++r.headers;
      r.spans+=count;
      uint64_t support=0;
      for (uint32_t j=0;j<count;++j) {
        const uint32_t word=fb.commands[2*(first+j)];
        const unsigned lo=(word>>4)&63, hi=(word>>10)&63;
        support|=(UINT64_MAX<<lo)&(UINT64_MAX>>(63-hi));
      }
      // A column leaving support still owes four backdrop writes.
      // Inside support even zero-alpha lanes replace the previous pixel.
      uint64_t columns=init ? UINT64_MAX : support | prior[tile];
      prior[tile]=support;
      const int x=int(tile%fb.tiles_x)*64, y=int(tile/fb.tiles_x)*4;
      while (columns) {
        const int lx=std::countr_zero(columns);
        const bool active=(support>>lx)&1u;
        columns&=columns-1;
        for (int ly=0;ly<4;++ly) {
          uint32_t out=clear;
          if (active) {
            ++r.sites;
            r.visits+=count;
            Pixel s;
#include "pq-group-pixel.inc"
            r.overflows+=s.overflows;
            if (acc[3]!=0) {
              ++r.covered;
              Raw raw{};
              for (int c=0;c<4;++c) raw[c]=std::bit_cast<uint16_t>(_Float16(acc[c]));
              RGB light;
              for (int c=0;c<3;++c) light[c]=detail::light(raw,c,bg[c],1.f);
              out=bgra(detail::picture(light,0,traffic,uint32_t((y+ly)*width+x+lx)).rgba);
            }
          } else if (init) ++r.clears;
          else ++r.restores;
          std::memcpy(data+size_t(y+ly)*stride+4*(x+lx),&out,sizeof out);
        }
      }
    }
  }

  void report(std::ostream& o) const {
    o<<"sparse headers="<<r.headers<<" spans="<<r.spans<<" sites="<<r.sites
     <<" visits="<<r.visits<<" paint_hits="<<r.hits<<" covered="<<r.covered
     <<" overflows="<<r.overflows<<" restarts="<<r.full<<" clear_sites="<<r.clears
     <<" restore_sites="<<r.restores<<" written_B="<<4*(r.sites+r.clears+r.restores)
     <<" history_B="<<8*prior.capacity()<<" pixel_B="<<sizeof(Pixel)<<'\n';
  }
};
} // namespace
} // namespace tangent_sparse
