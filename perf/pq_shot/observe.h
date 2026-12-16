// Private numerical observer of complete, already built Tier 0 strips.
// Only the 4x4 tiles flagged complex. No renderer headers or side effects.
// Optional argument: CPU mirror's contiguous float32 premultiplied RGBA.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <ostream>
#include <stdexcept>
#include <vector>

namespace pq_shot {
struct Observation {
  std::uint64_t complex_pixels{}, checked{}, merges{}, spill_pixels{}, opaque_first{};
  std::uint64_t changed{}, gt1{}, gt4{}, max_q24{}, peak_x{}, peak_y{};
  std::uint64_t seed_tests{}, pending_tests{}, resumed_blends{}, classes{}, active_reads{}, tile_reads{};
  std::uint64_t max_active{}, max_tile{};
  friend std::ostream& operator<<(std::ostream& o, const Observation& r) {
    return o << "complex=" << r.complex_pixels << " checked=" << r.checked
             << " merges=" << r.merges << " spillPx=" << r.spill_pixels
             << " firstOpaque=" << r.opaque_first << " changedQ24=" << r.changed
             << " gt1=" << r.gt1 << " gt4=" << r.gt4 << " maxQ24=" << r.max_q24
             << " xy=" << r.peak_x << ',' << r.peak_y << " seedTests=" << r.seed_tests
             << " pending=" << r.pending_tests << " resumed=" << r.resumed_blends
             << " classes=" << r.classes << " activeReads=" << r.active_reads
             << " tileReads=" << r.tile_reads << " maxActive=" << r.max_active
             << " maxTile=" << r.max_tile;
  }
};
namespace obs {
using U=std::uint32_t;
using L=std::uint64_t;
using C=std::array<U,4>;
constexpr U one=1u<<24;
constexpr L all=~L(0);
struct Step { C paint; L m; U ordinal; bool opaque; };
using Program=std::vector<Step>;
inline C over(C back,const C& p) {
  for(U k=0;k<4;++k) back[k]=p[k]+U((L(back[k])*(one-p[3])+one/2)>>24);
  return back;
}
inline C mix(C a,U n,const C& b,U m) {
  for(U k=0;k<4;++k) a[k]=(a[k]*n+b[k]*m+(n+m)/2)/(n+m);
  return a;
}
inline U dist(const C& a,const C& b) {
  U sum=0;
  for(U k=0;k<4;++k) {
    U d=(std::max(a[k],b[k])-std::min(a[k],b[k]))>>10;
    sum+=d*d;
  }
  return sum;
}
inline void add(C& sum,const C& value,L m) {
  for(U k=0;k<4;++k) sum[k]+=value[k]*U(std::popcount(m));
}
inline C average(C v) {
  for(auto& a:v) a=(a+32)>>6;
  return v;
}
inline C oracle(const Program& q) {
  C sum{};
  for(U k=0;k<64;++k) {
    C c{};
    for(const auto& cmd:q) if((cmd.m>>k)&1u) c=over(c,cmd.paint);
    for(U j=0;j<4;++j) sum[j]+=c[j];
  }
  return average(sum);
}

struct Six {
  L masks[6]={all};
  C colours[6]{};
  // At the first failure, before any merge. Zero pending means opaque:
  // M was already subtracted. Otherwise only original slots >= j are pending.
  C finish(const Program& q,std::size_t i,U count,U pending,Observation& r) const {
    const auto& f=q[i];
    L seen=0;
    C sum{};
    auto peel=[&](L seed,const C& value) {
      if(seed&seen) throw std::logic_error("overlapping spill seeds");
      seen|=seed;
      while(seed) {
        L bit=seed&-seed,agree=seed;
        C colour=value;
        for(std::size_t j=i+1;j<q.size();++j) {
          const auto& cmd=q[j];
          if(cmd.m&bit) { colour=over(colour,cmd.paint); agree&=cmd.m; }
          else agree&=~cmd.m;
        }
        add(sum,colour,agree);
        seed^=agree;
        ++r.classes;
        r.active_reads+=q.size()-1-i;
        r.tile_reads+=count-1-f.ordinal;
      }
    };
    if(!pending) { ++r.opaque_first; peel(f.m,f.paint); }
    for(U j=0;j<6;++j) {
      ++r.seed_tests;
      L m=masks[j];
      if((pending>>j)&1u) {
        ++r.pending_tests;
        if(m&f.m) { ++r.resumed_blends; peel(m&f.m,over(colours[j],f.paint)); }
        m&=~f.m;
      }
      peel(m,colours[j]);
    }
    if(seen!=all) throw std::logic_error("spill lost lanes");
    return average(sum);
  }
  C run(const Program& q,U count,U x,U y,Observation& r,bool check_all) {
    bool spilled=false;
    C repaired{};
    auto fail=[&](std::size_t i,U pending) {
      ++r.merges;
      if(spilled) return;
      spilled=true;
      ++r.spill_pixels;
      L a=r.active_reads,b=r.tile_reads;
      repaired=finish(q,i,count,pending,r);
      r.max_active=std::max(r.max_active,r.active_reads-a);
      r.max_tile=std::max(r.max_tile,r.tile_reads-b);
    };
    for(std::size_t i=0;i<q.size();++i) {
      const auto& f=q[i];
      if(f.opaque) {
        int same=-1,empty=-1;
        for(int j=0;j<6;++j) {
          masks[j]&=~f.m;
          if(!masks[j]) { if(empty<0) empty=j; }
          else if(same<0 && colours[j]==f.paint) same=j;
        }
        if(same>=0) masks[same]|=f.m;
        else if(empty>=0) { colours[empty]=f.paint; masks[empty]=f.m; }
        else {
          fail(i,0);
          U best=UINT32_MAX,at=0;
          for(U j=0;j<6;++j) {
            U d=dist(colours[j],f.paint);
            if(d<best) { best=d; at=j; }
          }
          colours[at]=mix(colours[at],U(std::popcount(masks[at])),f.paint,U(std::popcount(f.m)));
          masks[at]|=f.m;
        }
      } else {
        U live=0;
        for(U j=0;j<6;++j) if(masks[j]) live|=1u<<j;
        U free=63u^live;
        for(U j=0;j<6;++j) if((live>>j)&1u) {
          L hit=masks[j]&f.m,miss=masks[j]&~f.m;
          if(!hit) continue;
          C nc=over(colours[j],f.paint);
          if(!miss) colours[j]=nc;
          else if(free) {
            int e=std::countr_zero(free); free&=free-1;
            masks[e]=hit; colours[e]=nc; masks[j]=miss;
          } else {
            fail(i,live&(63u<<j));
            colours[j]=mix(colours[j],U(std::popcount(miss)),nc,U(std::popcount(hit)));
          }
        }
      }
    }
    C sum{};
    for(U j=0;j<6;++j) add(sum,colours[j],masks[j]);
    C capped=average(sum);
    if(spilled || check_all) {
      ++r.checked;
      auto ref=oracle(q);
      if((spilled?repaired:capped)!=ref) throw std::logic_error("spill disagrees with 64 lanes");
      L error=0;
      for(U j=0;j<4;++j)
        error=std::max(error,L(std::max(capped[j],ref[j])-std::min(capped[j],ref[j])));
      r.changed+=error!=0;
      r.gt1+=error*255>one; r.gt4+=error*255>4*one;
      if(error>r.max_q24) { r.max_q24=error; r.peak_x=x; r.peak_y=y; }
    }
    return capped;
  }
};
} // namespace obs

template<class Buffer>
Observation observe(const Buffer& s,const float* mirror=nullptr,bool check_all=false) {
  using namespace obs;
  Observation r;
  Program q;
  for(int ty=0;ty<s.tiles_y;++ty) for(int tx=0;tx<s.tiles_x;++tx) {
    std::size_t tile=4*(std::size_t(ty)*std::size_t(s.tiles_x)+std::size_t(tx));
    U bits=s.tiles.at(tile+3);
    if(!bits) continue;
    U start=s.tiles.at(tile),count=s.tiles.at(tile+1),base=s.tiles.at(tile+2);
    for(int ly=0;ly<4;++ly) for(int lx=0;lx<s.wide_w;++lx) {
      int x=tx*s.wide_w+lx,y=ty*4+ly;
      if(x>=s.width || y>=s.height || !((bits>>(lx/4))&1u)) continue;
      ++r.complex_pixels; q.clear();
      for(U j=0;j<count;++j) {
        std::size_t at=2*(std::size_t(start)+j);
        U head=s.commands.at(at),op=head&15u,x0=(head>>4)&63u,x1=(head>>10)&63u;
        if(U(lx)<x0 || U(lx)>x1) continue;
        const auto& p=s.paints.at(head>>16);
        std::size_t d=std::size_t(base)+s.commands.at(at+1),col=U(lx)-x0;
        L mask=all;
        U cov=255;
        if(op==2) {
          d+=2*(4*col+U(ly));
          mask=L(s.data.at(d))|(L(s.data.at(d+1))<<32);
          if(!mask) continue;
        } else if(op==3) cov=(s.data.at(d+2*col)>>(8*ly))&255u;
        else if(op!=1) throw std::logic_error("unexpected strip opcode");
        C colour{};
        for(U k=0;k<4;++k) colour[k]=(p.fixed[k]*cov+127u)/255u;
        bool opaque=(p.flags&256u)!=0 && cov==255;
        if(opaque && colour[3]!=one) throw std::logic_error("opaque flag mismatch");
        q.push_back({colour,mask,j,opaque});
      }
      // FILL / scaled ALPHA act on all lanes. Full-mask replacement with a
      // source paint is equivalent on live slots; empty-slot colours are dead.
      auto capped=Six{}.run(q,count,U(x),U(y),r,check_all);
      if(mirror) {
        auto off=4*(std::size_t(y)*std::size_t(s.width)+U(x));
        for(U k=0;k<4;++k) if(mirror[off+k]!=float(capped[k])/float(one))
          throw std::logic_error("six-slot result differs from CPU mirror");
      }
    }
  }
  return r;
}
} // namespace pq_shot
