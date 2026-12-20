#pragma once
// Private Screen-only holdout. Borrow the true SDK opening strip
// program; retain one row-major entity plane, no colour or masks.
#include "palladion/render/tier0/resolve.h"
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace palladion::pq::holdout {
namespace opening_detail {
namespace t=render::tier0;
using U=std::uint32_t;
using Bits=std::uint64_t;
using Tick=std::int64_t;
using std::size_t;
inline void require(bool ok,const char* message) {
  if (!ok) throw std::runtime_error(message);
}

// The driver separately binds the shot's frame rate and absolute grid.
inline bool midpoint(Tick start,Tick first) {
  if (start<0||first<=start) return false;
  const Tick delta=first-start;
  return (delta==735000||delta==1470000)&&start%(16*delta)==0;
}

struct Delta {
  size_t lost=0,gained=0,retagged=0,first=0;
  size_t changed() const { return lost+gained+retagged; }
};
inline Delta compare(const std::vector<U>& opening,const std::vector<U>& other) {
  require(opening.size()==other.size(),"opening plane size");
  Delta d;
  for (size_t i=0;i<opening.size();++i) {
    if (opening[i]==other[i]) continue;
    if (!d.changed()) d.first=i;
    if (!opening[i]) ++d.gained;
    else if (!other[i]) ++d.lost;
    else ++d.retagged;
  }
  return d;
}

struct Plane {
  std::vector<U> owners;
  size_t commands=0,visited=0,culled=0,empty=0,complete=0,occupied=0;
  size_t fill=0,mask=0,alpha=0,wins=0,nil=0;

  void gather(const t::StripBuffer& fb) {
    static_assert(t::kTileRows==4&&t::kTileWords==4&&t::kSamples==64);
    const auto& pattern=t::standard_pattern();
    const U bit=fb.sample_bits&255u;
    require(owners.empty()&&fb.mode==t::Mode::Hybrid64&&!fb.stats.gap_violations&&
            fb.width>0&&fb.height>0&&fb.wide_w==64&&fb.width==fb.tiles_x*64&&
            fb.height==fb.tiles_y*4&&fb.tiles.size()==size_t(fb.tiles_x)*fb.tiles_y*4&&
            fb.positions==pattern.positions&&bit==U(pattern.bits[0])&&bit<64,
            "opening needs whole standard 64x4 Hybrid64 tiles");
    owners.assign(size_t(fb.width)*fb.height,0);
    for (size_t tile=0;tile<fb.tiles.size()/4;++tile) {
      const auto* h=fb.tiles.data()+4*tile;
      commands+=h[1];
      if (!h[1]) { ++empty; continue; }
      const size_t base=tile/fb.tiles_x*4*fb.width+tile%fb.tiles_x*64;
      const auto before=wins;
      // resolve.cpp overwrites the entity on each lane-zero hit with
      // positive *paint* alpha. In reverse order the first such hit
      // retires the pixel even for ID zero. No transmittance threshold.
      std::array<Bits,4> live;
      live.fill(~Bits{0});
      for (size_t n=h[1];n;--n) {
        if (!(live[0]|live[1]|live[2]|live[3])) break;
        ++visited;
        const auto* cmd=fb.commands.data()+2*(size_t(h[0])+n-1);
        const U w=cmd[0],op=w&15u,l=(w>>4)&63u,r=(w>>10)&63u;
        const Bits range=(~Bits{0}<<l)&(~Bits{0}>>(63-r));
        if (!((live[0]|live[1]|live[2]|live[3])&range)) { ++culled; continue; }
        const auto& p=fb.paints[w>>16];
        if (!(p.color[3]>0)) continue;
        const size_t data=size_t(h[2])+cmd[1];
        require(op==t::kOpFill||op==t::kOpMask||op==t::kOpAlpha,"unknown opening op");
        for (U y=0;y<4;++y) {
          Bits pending=range&live[y];
          while (pending) {
            const U x=U(std::countr_zero(pending));
            pending&=pending-1;
            const size_t col=x-l;
            if (op==t::kOpMask) {
              ++mask;
              const U word=fb.data[data+8*col+2*y+bit/32];
              if (!((word>>(bit%32))&1u)) continue;
            } else if (op==t::kOpAlpha) {
              ++alpha;
              const U bits=fb.data[data+2*col+1];
              if (!((bits>>(4*y))&1u)) continue;
            } else ++fill;
            owners[base+size_t(y)*fb.width+x]=p.entity;
            live[y]&=~(Bits{1}<<x);
            ++wins;
            nil+=p.entity==0;
          }
        }
      }
      complete+=wins-before==256;
      occupied+=wins!=before;
    }
    require(visited<=commands&&wins<=owners.size()&&wins<=fill+mask+alpha,
            "opening accounting");
  }
};
} // namespace opening_detail

class Opening {
  using Tick=std::int64_t;
  static constexpr int width=1920,height=1080;
  opening_detail::Plane tap;
  opening_detail::Delta diff;
  Tick start=-1,proxyTime=-1;
  bool finished=false;
  static void checkOverlay(const render::tier0::Overlay& o) {
    opening_detail::require(o.width==width&&o.height==height&&
                            o.entity.size()==size_t(width)*height,"opening overlay dimensions");
  }
 public:
  void capture(Tick tick,const render::tier0::StripBuffer& fb) {
    opening_detail::require(start<0&&tick>=0&&fb.width==width&&fb.height==height,
                            "wrong or repeated opening");
    tap.gather(fb);
    start=tick;
    std::cout<<"holdOpenCapture tick="<<start<<" pixels="<<tap.owners.size()
             <<" plane_B="<<tap.owners.capacity()*sizeof(std::uint32_t)
             <<" tiles="<<fb.tiles.size()/4<<" empty="<<tap.empty
             <<" claimedTiles="<<tap.occupied<<" completeTiles="<<tap.complete
             <<" commands="<<tap.commands<<" visited="<<tap.visited
             <<" deadSpans="<<tap.culled<<" fill="<<tap.fill
             <<" mask="<<tap.mask<<" alpha="<<tap.alpha<<" claimed="<<tap.wins
             <<" claimedZero="<<tap.nil<<" uncovered="<<tap.owners.size()-tap.wins
             <<" nonzero="<<tap.wins-tap.nil<<'\n';
  }
  void proxy(Tick tick,const render::tier0::Overlay& firstMid) {
    opening_detail::require(proxyTime<0&&opening_detail::midpoint(start,tick),
                            "expected first eight-step midpoint");
    checkOverlay(firstMid);
    diff=opening_detail::compare(tap.owners,firstMid.entity);
    proxyTime=tick;
  }
  void verify(Tick tick,const render::tier0::Overlay& firstLeft) {
    opening_detail::require(!finished&&proxyTime>=0&&tick==start,"expected opening after midpoint");
    checkOverlay(firstLeft);
    const auto d=opening_detail::compare(tap.owners,firstLeft.entity);
    if (d.changed()) {
      std::cerr<<"holdOpenMismatch tick="<<tick<<" x="<<d.first%width<<" y="<<d.first/width
               <<" opening="<<tap.owners[d.first]<<" left="<<firstLeft.entity[d.first]
               <<" changed="<<d.changed()<<std::endl;
      throw std::runtime_error("wrong opening selection");
    }
    std::cout<<"holdOpenExact tick="<<tick<<" checked="<<tap.owners.size()
             <<" mismatches=0 proxyTick="<<proxyTime<<" firstMidWrong="<<diff.changed()
             <<" lost="<<diff.lost<<" gained="<<diff.gained<<" retagged="<<diff.retagged
             <<std::endl;
    finished=true;
  }
};

// A frontmost zero ID must erase the back ID even at tiny positive
// alpha. An analytic area byte may disagree with the point at either
// extreme. Compare the entire plane to the ordinary forward resolve.
inline void openingControls() {
  namespace d=opening_detail;
  namespace t=render::tier0;
  using U=std::uint32_t;
  t::StripBuffer fb;
  fb.width=128; fb.height=8; fb.tiles_x=2; fb.tiles_y=2;
  const auto& pattern=t::standard_pattern();
  fb.positions=pattern.positions;
  for (U k=0;k<4;++k) fb.sample_bits|=U(pattern.bits[k])<<(8*k);
  auto paint=[&](U id,float a) {
    auto& p=fb.paints.emplace_back();
    p.entity=id; p.color[3]=a; p.fixed[3]=t::to_fixed(a);
    if (a==1) p.flags=t::kPaintOpaque;
  };
  paint(7,1); paint(31,.5f); paint(53,0x1p-26f);
  paint(0,0x1p-26f); paint(UINT32_MAX,.5f); paint(82,0);
  fb.tiles={0,0,0,0, 0,6,2,2, 6,2,0,0, 0,0,0,0};
  fb.commands={t::command_word(t::kOpFill,0,63,0),0,
               t::command_word(t::kOpAlpha,0,1,1),0,
               t::command_word(t::kOpMask,4,4,2),4,
               t::command_word(t::kOpFill,5,5,3),0,
               t::command_word(t::kOpFill,63,63,4),0,
               t::command_word(t::kOpFill,6,6,5),0,
               t::command_word(t::kOpFill,0,63,1),0,
               t::command_word(t::kOpFill,0,63,0),0};
  fb.data={0,0, 0,0x0121, UINT32_MAX,0xeeee};
  fb.data.resize(14);
  const U bit=U(pattern.bits[0]);
  fb.data[6+2+bit/32]=1u<<(bit%32); // MASK row 1 only
  t::ThreadPool pool{1};
  t::Overlay ref;
  t::resolve(fb,pool,ref);
  d::Plane result;
  result.gather(fb);
  auto& v=result.owners;
  d::require(v==ref.entity&&v[0]==0&&v[64]==31&&v[65]==7&&v[128+64]==7&&
             v[128+68]==53&&v[69]==0&&v[70]==7&&v[127]==UINT32_MAX&&
             v[4*128]==7&&v.back()==0&&result.nil==4,"opening tap controls");
  ref.entity[0]=7;
  ref.entity[64]=0;
  ref.entity[65]=31;
  const auto delta=d::compare(v,ref.entity);
  d::require(delta.gained==1&&delta.lost==1&&delta.retagged==1&&
             d::midpoint(0,735000)&&d::midpoint(23520000,23520000+1470000)&&
             !d::midpoint(0,0)&&!d::midpoint(0,735001),"opening error controls");
  std::cout<<"holdOpenControls pixels="<<v.size()
           <<" areaPoint=1 tiny=1 zeroID=1 empty=1 mask=1 wrongTime=1 changes=3\n";
}
} // namespace palladion::pq::holdout
