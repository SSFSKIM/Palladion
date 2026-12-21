#pragma once
// Private proof for the stock Tier 0 CPU resolve. Only borrowed
// builder-owned buffers. One output bit per original raster pixel.
#include "palladion/render/tier0/strips.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>

namespace pqskip {
namespace proof_detail {
namespace t=palladion::render::tier0;
using U=std::uint32_t;
using Bits=std::uint64_t;
using Rows=std::array<Bits,4>;
using Buffer=t::StripBuffer;
using std::size_t;
static_assert(t::kTileWords==4&&t::kTileRows==4&&t::kSamples==64);
static_assert(sizeof(t::Paint)==48);
inline void require(bool ok,const char* message) {
  if (!ok) throw std::runtime_error(message);
}
inline Rows broadcast(Bits columns) { return {columns,columns,columns,columns}; }
inline void mark(Rows& d,Bits columns) { for (auto& row:d) row|=columns; }
inline Bits retired(const Rows& d) { return d[0]&d[1]&d[2]&d[3]; }
inline void extent(const Buffer& b,size_t tiles) {
  require(b.width>0&&b.height>0&&b.wide_w==64&&b.width==b.tiles_x*64&&
          b.height==b.tiles_y*4&&tiles==size_t(b.tiles_x)*b.tiles_y&&
          b.tiles.size()==4*tiles&&!b.stats.gap_violations,"invalid proof grid");
}
inline bool supported(const Buffer& b) {
  const auto& pattern=t::standard_pattern();
  if (b.mode!=t::Mode::Hybrid64||b.positions!=pattern.positions) return false;
  for (U i=0;i<4;++i)
    if (((b.sample_bits>>(8*i))&255u)!=U(pattern.bits[i])) return false;
  return true;
}

struct Token {
  Bits columns;
  U word,offset;
  U first() const { return (word>>4)&63u; }
  U op() const { return word&15u; }
};
inline Token load(const Buffer& b,size_t i) {
  const U w=b.commands[2*i],l=(w>>4)&63u,r=(w>>10)&63u;
  return {(~Bits{0}<<l)&(~Bits{0}>>(63-r)),w,b.commands[2*i+1]};
}

// In the common case no token waits. A different split or ordering
// of disjoint spans can put one stream ahead on just some columns.
using Window=std::array<Token,8>;
struct Bill {
  size_t pairs=0,refused=0,tiles=0,blank=0,complexFlips=0;
  size_t oldTokens=0,newTokens=0,queued=0,probed=0,moved=0,peak=0,spills=0;
  size_t matches=0,paints=0,rebound=0,paintDiff=0,opDiff=0,alpha=0,mask=0;
  size_t wide=0,narrow=0,dirty=0,cleared=0,denseWalk=0,wideWalk=0,narrowWalk=0,walk=0;
};

constexpr size_t pairBytes=2*sizeof(t::Paint);
struct Direct {
  void prepare(const Buffer&,const Buffer&) {}
  bool equal(const Buffer& a,const Buffer& b,U i,U j) const {
    return std::memcmp(&a.paints[i],&b.paints[j],sizeof(t::Paint))==0;
  }
  size_t bytes(size_t pairs) const { return pairBytes*pairs; }
  void report(const Bill&,size_t) const {}
};

// Hoist only the diagonal of the current pair's equality matrix.
// Table size and address can repeat across different programs, so
// rewrite every flag. Different ranks still compare both full paints.
struct Rank {
  std::unique_ptr<std::uint8_t[]> flags;
  size_t capacity=0,grows=0,built=0,equalRanks=0,lookups=0,hits=0,direct=0;

  // The same relation as Direct's memcmp. Consume all six words
  // including signed zero bits and reserved words, even on a miss.
  static bool same(const t::Paint& a,const t::Paint& b) {
    using Words=std::array<Bits,6>;
    const auto x=std::bit_cast<Words>(a),y=std::bit_cast<Words>(b);
    Bits delta=0;
    for (size_t k=0;k<x.size();++k) delta|=x[k]^y[k];
    return delta==0;
  }
  void prepare(const Buffer& a,const Buffer& b) {
    const size_t n=std::min(a.paints.size(),b.paints.size());
    if (n>capacity) {
      flags.reset();
      flags=std::make_unique_for_overwrite<std::uint8_t[]>(n);
      capacity=n; ++grows;
    }
    built+=n;
    for (size_t i=0;i<n;++i) {
      const bool match=same(a.paints[i],b.paints[i]);
      flags[i]=std::uint8_t(match);
      equalRanks+=match;
    }
  }
  bool equal(const Buffer& a,const Buffer& b,U i,U j) {
    if (i!=j) {
      ++direct;
      return same(a.paints[i],b.paints[j]);
    }
    // Valid same-rank operands necessarily index both tables.
    const bool match=flags[i]!=0;
    ++lookups; hits+=match;
    return match;
  }
  size_t bytes(size_t pairs) const {
    require(pairs==lookups+direct,"missing paint lookup");
    return pairBytes*(built+direct);
  }
  void report(const Bill& v,size_t program) const {
    require(hits+v.rebound+v.paintDiff==v.paints&&v.rebound<=direct,
            "rank proof comparison accounting");
    std::cout<<"skipRank rows="<<built<<" equalRows="<<equalRanks
             <<" lookups="<<lookups<<" equalLookups="<<hits
             <<" offDiagonal="<<direct<<" paintBuild_B="<<pairBytes*built
             <<" paintDirect_B="<<pairBytes*direct<<" flagRead_B="<<lookups
             <<" flagWrite_B="<<built<<" peakFlags_B="<<capacity
             <<" grows="<<grows<<" policy_B="<<sizeof(*this)
             <<" directEquivalent_B="<<program-bytes(v.paints)+pairBytes*v.paints
             <<" includingFlags_B="<<program+built+lookups<<'\n';
  }
};

// Compare the next ordered operation on the columns common to both
// tokens. Rank, tile bases, span endpoints and payload addresses are
// indirections, not operands. Compare both simple and complex paint
// fields, including the owner, flags and bit patterns of float zeros.
inline void compareToken(const Buffer& a,const Buffer& b,U abase,U bbase,
                         Token x,Token y,Bits cols,Rows& d,Bill& bill,auto& paints) {
  ++bill.matches;
  if (x.op()!=y.op()) { ++bill.opDiff; mark(d,cols); return; }
  const U i=x.word>>16,j=y.word>>16;
  ++bill.paints;
  if (!paints.equal(a,b,i,j)) {
    ++bill.paintDiff; mark(d,cols); return;
  }
  bill.rebound+=i!=j;
  if (x.op()==t::kOpFill) return;
  const bool isMask=x.op()==t::kOpMask;
  require(isMask||x.op()==t::kOpAlpha,"invalid proof opcode");
  const size_t stride=isMask?8:2;
  const U* p=a.data.data()+abase+x.offset;
  const U* q=b.data.data()+bbase+y.offset;
  while (cols) {
    const U k=U(std::countr_zero(cols));
    const Bits bit=Bits{1}<<k;
    cols&=cols-1;
    const U* l=p+(k-x.first())*stride;
    const U* r=q+(k-y.first())*stride;
    if (isMask) {
      ++bill.mask;
      for (U row=0;row<4;++row)
        if ((l[2*row]^r[2*row])|(l[2*row+1]^r[2*row+1])) d[row]|=bit;
    } else {
      ++bill.alpha;
      const U area=l[0]^r[0],points=l[1]^r[1];
      if (area|points) for (U row=0;row<4;++row)
        if (((area>>(8*row))&255u)|((points>>(4*row))&15u)) d[row]|=bit;
    }
  }
}

// A clean x must see the same ordered list after filtering each stream
// by its inclusive column ranges. Walk the old commands in order. Match
// each column to the FIRST unconsumed new token covering it, retaining
// other columns for later. Unmatched, refused or evicted columns become
// dirty on all four rows. We never repair an earlier mismatch. Thus
// even a fragment overflow follows the identical branch and tie order
// on a clean lane; equality of final opacity alone cannot prove this.
inline Rows tile(const Buffer& a,const Buffer& b,const U* h,const U* g,Bill& bill,auto& paints) {
  Rows d{};
  U changed=(h[3]^g[3])&65535u;
  while (changed) {
    ++bill.complexFlips;
    mark(d,Bits{15}<<(4*std::countr_zero(changed)));
    changed&=changed-1;
  }
  if (!h[1]&&!g[1]) { ++bill.blank; return d; }
  Window queue;
  size_t count=0,next=g[0],end=next+g[1];
  bill.oldTokens+=h[1]; bill.newTokens+=g[1];
  for (size_t n=0;n<h[1];++n) {
    const auto x=load(a,size_t(h[0])+n);
    Bits need=x.columns&~retired(d);
    if (!need) continue;
    auto consume=[&](Token& y) {
      const Bits common=need&y.columns;
      if (common) {
        compareToken(a,b,h[2],g[2],x,y,common,d,bill,paints);
        need^=common;
        y.columns^=common;
      }
      y.columns&=~retired(d);
    };
    size_t kept=0;
    for (size_t k=0;k<count;++k) {
      ++bill.probed;
      auto& y=queue[k];
      consume(y);
      if (!y.columns) continue;
      if (kept!=k) { queue[kept]=y; ++bill.moved; }
      ++kept;
    }
    count=kept;
    while (need&&next<end) {
      auto y=load(b,next++);
      consume(y);
      if (!y.columns) continue;
      if (count==queue.size()) { mark(d,y.columns); ++bill.spills; }
      else {
        queue[count++]=y;
        ++bill.queued;
        bill.peak=std::max(bill.peak,count);
      }
    }
    if (need) mark(d,need);
  }
  bill.probed+=count;
  for (size_t k=0;k<count;++k) mark(d,queue[k].columns);
  while (next<end) mark(d,load(b,next++).columns);
  return d;
}

template<class Policy> class ProgramProof {
  Bill bill;
  [[no_unique_address]] Policy paints;
public:
  void compare(const Buffer& old,const Buffer& now,std::span<Rows> dirty) {
    extent(old,dirty.size()); extent(now,dirty.size());
    require(old.width==now.width&&old.height==now.height,"different proof extents");
    ++bill.pairs;
    const bool ok=supported(old)&&supported(now);
    bill.refused+=!ok;
    if (ok) paints.prepare(old,now);
    for (size_t i=0;i<dirty.size();++i) {
      // One header read per program even when many spans use its base.
      const U* a=old.tiles.data()+4*i;
      const U* b=now.tiles.data()+4*i;
      const U h[]{a[0],a[1],a[2],a[3]},g[]{b[0],b[1],b[2],b[3]};
      const Rows d=ok?tile(old,now,h,g,bill,paints):broadcast(~Bits{0});
      dirty[i]=d;
      ++bill.tiles;
      bill.denseWalk+=size_t(g[1])*256;
      Bits cols=d[0]|d[1]|d[2]|d[3];
      if (!cols) continue;
      ++bill.wide;
      bill.wideWalk+=size_t(g[1])*256;
      cols|=cols>>1;
      cols|=cols>>2;
      const size_t blocks=std::popcount(cols&0x1111111111111111ULL);
      bill.narrow+=blocks;
      bill.narrowWalk+=blocks*16*g[1];
      size_t lanes=0;
      for (Bits row:d) lanes+=std::popcount(row);
      bill.dirty+=lanes;
      bill.walk+=lanes*g[1];
      if (!g[1]) bill.cleared+=lanes;
    }
  }

  // Logical payloads, not cache misses, instruction counts or timings.
  // The driver owns the two strips, output mask and first-pose work.
  void report() const {
    const auto& v=bill;
    require(v.walk<=v.narrowWalk&&v.narrowWalk<=v.wideWalk&&
            v.wideWalk<=v.denseWalk&&v.dirty<=16*v.narrow&&
            v.narrow<=16*v.wide&&v.wide<=v.tiles,"proof counters");
    std::cout<<"skipProof pairs="<<v.pairs<<" refused="<<v.refused
             <<" tiles="<<v.tiles<<" bothEmpty="<<v.blank<<" complexFlips="<<v.complexFlips
             <<" dirty64x4="<<v.wide<<" dirty4x4="<<v.narrow
             <<" dirtyLanes="<<v.dirty<<" dirtyToEmpty="<<v.cleared
             <<" cleanLanes="<<v.tiles*256-v.dirty
             <<" denseWalk="<<v.denseWalk<<" wideWalk="<<v.wideWalk
             <<" narrowWalk="<<v.narrowWalk<<" dirtyWalk="<<v.walk<<'\n';
    const auto header=2*v.tiles*4*sizeof(U),cmd=(v.oldTokens+v.newTokens)*2*sizeof(U);
    const auto paint=paints.bytes(v.paints),data=2*(2*v.alpha+8*v.mask)*sizeof(U);
    std::cout<<"skipProofReads oldCmd="<<v.oldTokens<<" newCmd="<<v.newTokens
             <<" matchedSpans="<<v.matches<<" differentOp="<<v.opDiff
             <<" paintPairs="<<v.paints<<" changedPaint="<<v.paintDiff
             <<" equalRebind="<<v.rebound<<" alphaCols="<<v.alpha<<" maskCols="<<v.mask
             <<" headers_B="<<header<<" commands_B="<<cmd<<" paints_B="<<paint
             <<" data_B="<<data<<" program_B="<<header+cmd+paint+data
             <<" maskWrite_B="<<v.tiles*sizeof(Rows)<<'\n';
    paints.report(v,header+cmd+paint+data);
    std::cout<<"skipProofWindow queued="<<v.queued<<" probes="<<v.probed
             <<" moves="<<v.moved<<" maxWaiting="<<v.peak<<" spills="<<v.spills
             <<" token_B="<<sizeof(Token)<<" window_B="<<sizeof(Window)
             <<" localMask_B="<<sizeof(Rows)<<" localHeaders_B="<<8*sizeof(U)
             <<" counters_B="<<sizeof(bill)<<'\n';
  }
};

using Proof=ProgramProof<Direct>;
using RankProof=ProgramProof<Rank>;

// Synthetic command programs, independent of the geometry producer.
// Moving a rank/address or swapping disjoint spans must not invalidate
// a lane. Moving an operand between two rows must not get lost.
template<class Policy> inline void checkPrograms() {
  t::StripBuffer a;
  a.width=128; a.height=4; a.tiles_x=2; a.tiles_y=1;
  const auto& pat=t::standard_pattern();
  a.positions=pat.positions;
  for (U i=0;i<4;++i) a.sample_bits|=U(pat.bits[i])<<(8*i);
  a.paints.resize(3);
  for (U i=0;i<3;++i) {
    auto& p=a.paints[i];
    p.entity=i+1; p.color[3]=.5f; p.fixed[3]=t::to_fixed(.5f);
  }
  a.tiles={0,3,0,0x8000, 3,0,0,0};
  a.commands={t::command_word(t::kOpFill,0,63,0),0,
              t::command_word(t::kOpAlpha,0,1,1),0,
              t::command_word(t::kOpMask,62,63,2),4};
  a.data={0x00400080,0x2001,0,0};
  a.data.resize(20,0xaaaaaaaa);
  ProgramProof<Policy> p;
  std::array<Rows,2> m;
  auto expect=[&](const t::StripBuffer& b,Rows want) {
    m.fill(Rows{1,2,3,4});
    p.compare(a,b,m);
    require(m[0]==want&&m[1]==Rows{},"wrong local proof");
    p.compare(b,a,m);
    require(m[0]==want&&m[1]==Rows{},"asymmetric local proof");
  };
  auto b=a;
  std::swap(b.paints[0],b.paints[1]);
  b.data.insert(b.data.begin(),3,99);
  b.tiles={0,4,1,0x8000, 4,0,0,0};
  b.commands={t::command_word(t::kOpFill,0,30,1),0,
              t::command_word(t::kOpFill,31,63,1),0,
              t::command_word(t::kOpMask,62,63,2),6,
              t::command_word(t::kOpAlpha,0,1,0),2};
  expect(b,{});
  b.data[3+3]^=1u<<15;                   // coverage stays zero
  expect(b,{0,0,0,2});
  b.data[3]^=1u<<16;
  b.data[3+4+8+2+1]^=1u<<31;
  expect(b,{0,Bits{1}<<63,1,2});

  // Reuse one proof object across changes in contents AND rank count.
  // The new command can name a rank outside the shared prefix. The
  // payload at its new address decides whether the lane changed.
  b=a;
  b.paints.push_back(a.paints[2]);
  b.commands[4]=t::command_word(t::kOpMask,62,63,3);
  expect(b,{});
  b.paints[3].entity=42;
  expect(b,broadcast(Bits{3}<<62));
  b=a; b.paints.resize(2);
  b.commands[4]=t::command_word(t::kOpMask,62,63,1);
  expect(b,broadcast(Bits{3}<<62));
  b=a; b.paints.clear(); b.commands.clear(); b.tiles.assign(8,0);
  expect(b,broadcast(~Bits{0}));
  expect(a,{});

  b=a; b.tiles[3]^=1u<<2;
  expect(b,broadcast(15u<<8));
  b=a; b.paints[1].entity=8;
  expect(b,broadcast(3));
  b=a; b.paints[1].color[0]=-0.f;
  expect(b,broadcast(3));
  b=a; ++b.paints[2].fixed[1];
  expect(b,broadcast(Bits{3}<<62));
  b=a; b.paints[2].flags=t::kPaintOpaque;
  expect(b,broadcast(Bits{3}<<62));
  b=a; std::swap(b.commands[0],b.commands[2]);
  expect(b,broadcast(3));
  b=a; b.tiles[1]=2; b.commands.resize(4);
  expect(b,broadcast(Bits{3}<<62));

  // A bounded queue may decline to prove a column, never lose the
  // new tail command when the window fills. No reliance on a hash.
  b=a;
  for (U i=0;i<20;++i)
    b.commands.insert(b.commands.begin(),{t::command_word(t::kOpFill,12,12,0),0});
  b.tiles[1]+=20; b.tiles[4]+=20;
  p.compare(a,b,m);
  require(m[0]==broadcast(Bits{1}<<12)&&m[1]==Rows{},"proof frontier spill");
  b=a; b.sample_bits^=1;
  p.compare(a,b,m);
  require(m[0]==broadcast(~Bits{0})&&m[1]==m[0],"proof ignored pattern");
  b=a; b.mode=t::Mode::Mask64;
  p.compare(a,b,m);
  require(m[0]==broadcast(~Bits{0})&&m[1]==m[0],"proof ignored mode");
}
inline void proofControls() {
  checkPrograms<Direct>();
  checkPrograms<Rank>();
  std::cout<<"skipProofControls rebase=1 order=1 erase=1 pointOnly=1 mask=1"
           <<" complex=1 paint=1 spill=1 pattern=1 mode=1 rankReset=1 unequalTables=1\n";
}
} // namespace proof_detail
using proof_detail::Proof;
using proof_detail::RankProof;
using proof_detail::proofControls;
} // namespace pqskip
