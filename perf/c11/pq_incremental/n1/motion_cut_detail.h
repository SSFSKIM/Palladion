// Private observer of the SHA-pinned stock sweep. Requires only the
// finished device segments and the pre-coverage piece -> tile links.
#pragma once
#include "motion_cut.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace palladion::pq::motion::cut {
class Collector {
  using U=uint32_t;
  using Segment=curve::Segment;
  struct Tile {
    uint16_t occupied,touched,overlap,multiple,endpoint,grazing,winding,uncertain;

    // Call exactly once per contributing draw in a tile. A full
    // interior counts too, irrespective of paint opacity or Z order.
    void claim(U mask) {
      overlap|=occupied&mask;
      occupied|=mask;
    }
  };
  struct Local {
    int wind[16];
    U seg[16]; // initialized only for touched pixels
    U touched=0,multiple=0;
  };
  Cost& cost;
  const render::tier0::DisplayList& list;
  std::array<Tile,cols> tiles;
  std::vector<Edge> edges;
  bool bounded=false;

  static bool ink(int w,int rule) { return rule ? w%2!=0 : w!=0; }

  // Sign in device coordinates. The reference ray goes from minus
  // infinity to (x+.5,y+.5), with symbolic +x then +y at equality.
  // A downward crossing adds one to the negative side. In either
  // direction W_negative = W_positive + 1.
  bool positive(const Segment& g,double u,double v) {
    ++cost.side_tests;
    const double dx=double(g.x1)-g.x0,dy=double(g.y1)-g.y0;
    const double d=dx*(v-g.y0)-dy*(u-g.x0);
    return d>0 || (d==0 && (dy<0 || (dy==0 && dx>0)));
  }
  static bool crosses(const Segment& g,double v) {
    return (g.y0<=v && v<g.y1) || (g.y1<=v && v<g.y0);
  }

  void classify(Tile& tile,U bit,const Segment& g,int x,int y,int w,const auto& it) {
    // A proper cut must continue through the square: no path vertex
    // in its open interior, and a strict straddle of the supporting
    // line. Projected interval overlap also excludes a short segment
    // on a remote part of the same line.
    auto interior=[&](float u,float v) { return x<u && u<x+1 && y<v && v<y+1; };
    if (interior(g.x0,g.y0) || interior(g.x1,g.y1)) { tile.endpoint|=bit; return; }
    if (std::max(g.x0,g.x1)<=x || std::min(g.x0,g.x1)>=x+1 ||
        std::max(g.y0,g.y1)<=y || std::min(g.y0,g.y1)>=y+1) {
      tile.grazing|=bit;
      return;
    }
    const double dx=double(g.x1)-g.x0,dy=double(g.y1)-g.y0;
    const double a=dx*(y+.5-g.y0),b=dy*(x+.5-g.x0);
    const double radius=.5*(std::abs(dx)+std::abs(dy));
    const double margin=radius-std::abs(a-b);
    const double error=16*std::numeric_limits<double>::epsilon()*(std::abs(a)+std::abs(b)+radius);
    if (margin<=error) {
      if (margin < -error || margin==0) tile.grazing|=bit;
      else tile.uncertain|=bit;
      return;
    }
    const int pos=w-!positive(g,x+.5,y+.5);
    const bool keep=ink(pos,it.rule);
    if (keep==ink(pos+1,it.rule)) { tile.winding|=bit; return; }
    Edge cut{uint16_t(x),uint16_t(y),U(it.draw-list.draws.data()),
             g.x0,g.y0,g.x1,g.y1,it.draw->color[3]};
    if (!keep) {
      std::swap(cut.x0,cut.x1);
      std::swap(cut.y0,cut.y1);
    }
    edges.push_back(cut);
    ++cost.provisional;
  }

 public:
  Collector(Cost& c,const render::tier0::DisplayList& frame):cost(c),list(frame) {}
  void begin() {
    tiles.fill({});
    edges.clear();
    bounded=true;
  }

  // Invoked once per live item AFTER existing stock tile ordering,
  // BEFORE winding, opacity byte quantization, masks or span culling.
  void observe(const auto& it,int pb,int pe,int y0,const auto& s) {
    // Stay well inside the precision envelope of make_pieces' .01px
    // expansion. Decline this whole strip if its link bounds are suspect.
    const auto& bb=it.bb;
    constexpr float limit=0x1p20f;
    bounded&=bb.x0>=-limit && bb.y0>=-limit && bb.x1<=limit && bb.y1<=limit;
    int base[4]={}; // ray winding from pieces ending before this tile
    for (int q=pb;q<pe;++q) {
      const auto& p=s.pieces[q];
      if (p.j1<0 && p.dir && crosses(it.segs[p.seg],y0+p.r+.5)) {
        base[p.r]+=p.dir;
        ++cost.crossings;
      }
    }
    int next=0;
    auto gap=[&](int end) {
      if (end<=next) return;
      U mask=0;
      for (int r=0;r<4;++r) if (ink(base[r],it.rule)) mask|=15u<<(4*r);
      if (mask) {
        cost.gap_tiles+=end-next;
        for (int t=next;t<end;++t) tiles[t].claim(mask);
      }
    };
    for (size_t i=0;i<s.pt.size();) {
      const int t=s.pt[i].first,left=4*t;
      gap(t);
      next=t+1;
      ++cost.tiles;
      auto& tile=tiles[t];
      Local local;
      for (int r=0;r<4;++r) std::fill_n(local.wind+4*r,4,base[r]);
      do {
        const auto& p=s.pieces[s.pt[i++].second];
        ++cost.links;
        const int r=p.r;
        for (int x=std::max(p.j0,left);x<=std::min(p.j1,left+3);++x) {
          const int lane=4*r+x-left;
          const U bit=1u<<lane;
          local.multiple|=local.touched&bit;
          local.touched|=bit;
          local.seg[lane]=p.seg;
          ++cost.contacts;
        }
        const auto& g=it.segs[p.seg];
        const double v=y0+r+.5;
        if (!p.dir || !crosses(g,v)) continue;
        ++cost.crossings;
        // A piece spanning multiple tiles contributes separately
        // within each. Fold into the prefix only after its last tile.
        for (int j=0;j<4;++j) {
          if (positive(g,left+j+.5,v)==(p.dir<0)) local.wind[4*r+j]+=p.dir;
        }
        if (p.j1<left+4) base[r]+=p.dir;
      } while (i<s.pt.size() && s.pt[i].first==t);
      U occupied=local.touched;
      for (int j=0;j<16;++j) if (ink(local.wind[j],it.rule)) occupied|=1u<<j;
      tile.claim(occupied);
      tile.touched|=local.touched;
      tile.multiple|=local.multiple;
      for (U m=local.touched&~(local.multiple|tile.overlap);m;m&=m-1) {
        const int j=std::countr_zero(m);
        classify(tile,1u<<j,it.segs[local.seg[j]],left+j%4,y0+j/4,local.wind[j],it);
      }
    }
    gap(int(cols));
  }

  std::span<const Edge> finish() {
    // A later layer (including a full-screen interior with no local
    // edge) may invalidate an earlier candidate. No new command scan.
    size_t used=0;
    for (const auto& edge:edges) {
      const U lane=4*(edge.y%4)+edge.x%4;
      if (!bounded || (tiles[edge.x/4].overlap&(1u<<lane))) continue;
      if (&edges[used]!=&edge) {
        edges[used]=edge;
        ++cost.relocated;
      }
      ++used;
    }
    edges.resize(used);
    cost.eligible+=used;
    cost.payload_bytes+=used*sizeof(Edge);
    for (const auto& t:tiles) {
      const U mask=t.touched;
      cost.candidates+=std::popcount(mask);
      if (!bounded) { cost.uncertain+=std::popcount(mask); continue; }
      cost.overlap+=std::popcount(mask&t.overlap);
      const U solo=mask&~U(t.overlap);
      cost.multiple+=std::popcount(solo&t.multiple);
      cost.endpoint+=std::popcount(solo&t.endpoint);
      cost.grazing+=std::popcount(solo&t.grazing);
      cost.winding+=std::popcount(solo&t.winding);
      cost.uncertain+=std::popcount(solo&t.uncertain);
    }
    cost.extra_peak_bytes=std::max(cost.extra_peak_bytes,sizeof(*this)+sizeof(Local)+4*sizeof(int)+
                                   edges.capacity()*sizeof(Edge));
    return edges;
  }
};
} // namespace palladion::pq::motion::cut
