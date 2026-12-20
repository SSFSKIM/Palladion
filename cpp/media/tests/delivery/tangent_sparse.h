// Private one-step CPU control. The caller owns a writable BGRA frame;
// reset if the previous picture is unavailable (including pool reuse).
#pragma once
#include "palladion/render/tier0/resolve.h"
#include "cpp/render/regions/tests/no_view_fold.h"

#include <bit>
#include <cstring>
#include <stdexcept>
#include <string>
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

  // Journal only changed words, in logical coordinates. The writer
  // can receive a new backing and stride on every submission.
  struct Delta { uint32_t pixel, old; };
  struct Edge { std::string from; size_t start; };
  std::vector<Delta> history;
  std::vector<Edge> edges;
  std::string current;
  size_t limit, high=0, logged=0, applied=0, reads=0, stores=0;
  size_t renders=0, holds=0, reversals=0, evictions=0;

  void forget() {
    history.clear();
    edges.clear();
  }

 public:
  explicit Painter(size_t records=0):limit(records) {
    history.reserve(limit);
  }

  bool reusable(std::string_view key,const RGB& bg) const {
    if (!limit || key.empty() || bg!=background) return false;
    return current==key || (!edges.empty() && edges.back().from==key);
  }

  void revisit(std::string_view key,const RGB& bg,uint8_t* data,int stride) {
    if (!reusable(key,bg) || !data || stride<4*width)
      throw std::logic_error("no reversal available");
    if (key==current) {
      ++holds;
      return;
    }
    ++reversals;
    while (history.size()>edges.back().start) {
      const auto [p,color]=history.back();
      history.pop_back();
      const size_t x=p%width,y=p/width;
      std::memcpy(data+y*stride+4*x,&color,4);
      // A future miss must also erase restored ink. Overestimating
      // support is safe; the next forward step replaces this mask.
      prior[(y/4)*(width/64)+x/64]|=uint64_t{1}<<(x%64);
      ++applied;
      ++stores;
    }
    current=std::move(edges.back().from);
    edges.pop_back();
  }
  void paint(const StripBuffer& fb, const RGB& bg, uint8_t* data, int stride, bool reset,
             std::string_view key = {}) {
    static_assert(std::endian::native==std::endian::little);
    if (!data || fb.wide_w!=64 || fb.width<=0 || fb.height<=0 ||
        fb.width!=64*fb.tiles_x || fb.height!=4*fb.tiles_y || stride<4*fb.width ||
        fb.tiles.size()!=size_t(fb.tiles_x)*fb.tiles_y*kTileWords)
      throw std::logic_error("expected whole 64x4 tiles in a writable BGRA canvas");
    const uint32_t clear=bgra(detail::picture(bg,0,traffic,0).rgba);
    const bool init=reset || fb.width!=width || fb.height!=height || bg!=background;
    ++renders;
    bool save=limit && !init && !key.empty() && !current.empty();
    if (save && edges.size()<64) edges.push_back({current,history.size()});
    else {
      if (save) ++evictions;
      forget();
      save=false;
    }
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
          auto* dst=data+size_t(y+ly)*stride+4*(x+lx);
          if (save) {
            uint32_t old;
            std::memcpy(&old,dst,4);
            ++reads;
            if (old==out) continue;
            if (history.size()==limit) {
              // Never expose a partial edge. The rest of this frame
              // still paints normally and can seed the next edge.
              forget();
              ++evictions;
              save=false;
            } else {
              history.push_back({uint32_t((y+ly)*width+x+lx),old});
              high=std::max(high,history.size());
              ++logged;
            }
          }
          std::memcpy(dst,&out,4);
          ++stores;
        }
      }
    }
    current=key;
  }

  void report(std::ostream& o) const {
    if (limit) o<<"journal renders="<<renders<<" holds="<<holds<<" reversals="<<reversals
                <<" evictions="<<evictions<<" canvas_read_B="<<4*reads
                <<" delta_write_B="<<sizeof(Delta)*logged<<" delta_read_B="<<sizeof(Delta)*applied
                <<" peak_delta_B="<<sizeof(Delta)*high<<" reserved_delta_B="<<sizeof(Delta)*history.capacity()
                <<" edge_capacity="<<edges.capacity()<<'\n';
    o<<"sparse headers="<<r.headers<<" spans="<<r.spans<<" sites="<<r.sites
     <<" visits="<<r.visits<<" paint_hits="<<r.hits<<" covered="<<r.covered
     <<" overflows="<<r.overflows<<" restarts="<<r.full<<" clear_sites="<<r.clears
     <<" restore_sites="<<r.restores<<" written_B="<<4*stores
     <<" history_B="<<8*prior.capacity()<<" pixel_B="<<sizeof(Pixel)<<'\n';
  }
};
} // namespace
} // namespace tangent_sparse
