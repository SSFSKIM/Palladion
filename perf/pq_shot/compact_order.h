#pragma once
// Private 1920x1080, single-worker order24 arm. No translated floats:
// only integer ranks are allowed across the current Piece boundary.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>
#include "palladion/curve/flatten.h"

namespace pqcompact {
using U=uint32_t;
using B=uint8_t;
using H=uint16_t;
inline void require(bool ok){if(!ok)throw std::runtime_error("compact strip domain");}

// Uniformly typed slabs keep pointers stable across Item growth. All
// blocks, including free blocks and unused tails, die with one exposure.
// No allocator call per row; the free link occupies dead word storage.
template<class T> struct Pool {
  struct Page {std::unique_ptr<T[]> data; size_t size;};
  std::vector<Page> pages;
  std::array<T*,27> free{};
  size_t left=0;

  size_t bytes() const {
    size_t n=pages.capacity()*sizeof(Page);
    for(const auto& p:pages)n+=p.size*sizeof(T);
    return n;
  }
  void release(T* p,U power){
    std::memcpy(p,&free[power],sizeof(T*));
    free[power]=p;
  }
  T* take(U power,auto& bill){
    if(T* p=free[power]){
      std::memcpy(&free[power],p,sizeof(T*));
      ++bill.recycles;
      return p;
    }
    const size_t n=size_t(1)<<power;
    if(left<n){
      bill.grow(pages,pages.size()+1);
      const size_t size=std::max(n,16384/sizeof(T));
      bill.charge(size*sizeof(T));
      pages.push_back({std::make_unique_for_overwrite<T[]>(size),size});
      left=size;
      ++bill.grows;
    }
    left-=n;
    return pages.back().data.get()+left;
  }
};

struct Bill {
  static constexpr size_t budget=64u<<20;
  bool temporal=true;
  Pool<B> small;
  Pool<H> medium;
  Pool<U> large;
  size_t live=0,peak=0,grows=0,moved=0,blocks=0,recycles=0;
  size_t items=0,inactive=0,bucket_hits=0,segs=0,reused_segs=0,reused_slots=0;
  size_t key_reads=0,key_writes=0,key_replay=0,rebased=0;
  size_t rebuilt_slots=0;
  size_t rows=0,pieces=0,links=0,deltas=0,link_hits=0,delta_hits=0,shifted=0;
  size_t link_checks=0,delta_checks=0,link_reads=0,delta_reads=0;
  size_t link_writes=0,delta_writes=0,contact=0,gather=0;
  size_t link_sorts=0,delta_sorts=0,link_inputs=0,delta_inputs=0;
  size_t saved_link_sorts=0,saved_delta_sorts=0,saved_links=0,saved_deltas=0;

  size_t bytes() const {return small.bytes()+medium.bytes()+large.bytes();}
  void charge(size_t n){
    if(n>budget-live)throw std::length_error("compact order budget");
    live+=n;
    peak=std::max(peak,live);
  }
  template<class T> void grow(std::vector<T>& v,size_t n){
    if(n<=v.capacity())return;
    const auto old=v.capacity()*sizeof(T);
    const auto room=(budget-live)/sizeof(T);
    if(n>room)throw std::length_error("compact order growth");
    v.reserve(std::max(n,std::min(room,2*v.capacity())));
    ++grows;
    moved+=v.size()*sizeof(T);
    charge(v.capacity()*sizeof(T)); // simultaneous old and new
    live-=old;
  }

  void report(int frame)const{
    std::cout<<"compactOrder frame="<<frame<<" temporal="<<temporal
             <<" items="<<items<<" inactive="<<inactive<<" bucket_hits="<<bucket_hits
             <<" bucket_segs="<<segs<<" reused_segs="<<reused_segs
             <<" rebased="<<rebased<<" reused_bucket_slots="<<reused_slots
             <<" rebuilt_bucket_slots="<<rebuilt_slots
             <<" stock_span_tests="<<2*segs<<" actual_span_tests="<<segs
             <<" rows="<<rows<<" pieces="<<pieces<<" links="<<links<<" deltas="<<deltas
             <<" link_hits="<<link_hits<<" delta_hits="<<delta_hits<<" shifted="<<shifted<<'\n';
    std::cout<<"compactOrderSort frame="<<frame<<" stock_sorts="<<2*link_sorts+delta_sorts
             <<" fused_sorts="<<link_sorts+delta_sorts<<" fusion_removed_inputs="<<link_inputs
             <<" fused_link_inputs="<<link_inputs<<" fused_delta_inputs="<<delta_inputs
             <<" reused_link_sorts="<<saved_link_sorts<<" reused_delta_sorts="<<saved_delta_sorts
             <<" reused_link_inputs="<<saved_links<<" reused_delta_inputs="<<saved_deltas
             <<" sorted_links="<<link_inputs-saved_links<<" sorted_deltas="<<delta_inputs-saved_deltas<<'\n';
    // Logical payload operands, not sort accesses, vector or allocator
    // metadata traffic, Piece reads, sweep visits or measured bandwidth.
    std::cout<<"compactOrderCost frame="<<frame<<" key_read_B="<<key_reads+key_replay
             <<" key_compare_B="<<key_reads<<" key_replay_B="<<key_replay
             <<" key_write_B="<<key_writes<<" piece_census="<<pieces
             <<" link_checks="<<link_checks<<" delta_checks="<<delta_checks
             <<" proof_index_B="<<link_reads+delta_reads<<" proof_as_u32_B="<<4*(link_checks+delta_checks)
             <<" link_write_B="<<link_writes<<" delta_write_B="<<delta_writes
             <<" contact_index_B="<<contact<<" delta_gather_index_B="<<gather
             <<" block_requests="<<blocks<<" recycled="<<recycles<<" grows="<<grows
             <<" slab_pages="<<small.pages.size()+medium.pages.size()+large.pages.size()
             <<" relocated_B="<<moved<<" arena_B="<<bytes()<<" live_B="<<live<<" peak_B="<<peak<<'\n';
  }
};

inline auto& pool(Bill& b,B*){return b.small;}
inline auto& pool(Bill& b,H*){return b.medium;}
inline auto& pool(Bill& b,U*){return b.large;}
template<class F> void words(U bytes,F run){
  if(bytes==1)run(B{});
  else if(bytes==2)run(H{});
  else run(U{});
}
inline U width(U bits){return bits<=8?1:bits<=16?2:4;}

// A block owns a size-class slot within a single Bill. Consumers get
// a borrow only until the next bind; no payload survives reallocation.
struct Block {
  void* data=nullptr;
  U count=0;
  B stride=0,power=0;
  Block()=default;
  Block(const Block&)=delete;
  Block& operator=(const Block&)=delete;
  Block(Block&&)=default;
  Block& operator=(Block&&)=default;

  template<class T> std::span<T> reset(size_t n,Bill& bill){
    if(n>Bill::budget/sizeof(T))throw std::length_error("compact order range");
    if(n && (!data || stride!=sizeof(T) || n>(size_t(1)<<power))){
      if(data)words(stride,[&](auto tag){
        auto p=static_cast<decltype(tag)*>(data);
        pool(bill,p).release(p,power);
      });
      ++bill.blocks;
      stride=sizeof(T);
      power=B(std::bit_width(std::max(n,sizeof(void*)/sizeof(T))-1));
      data=pool(bill,static_cast<T*>(nullptr)).take(power,bill);
    }
    count=U(n);
    return {static_cast<T*>(n?data:nullptr),n};
  }
  U at(size_t i) const {
    if(stride==1)return static_cast<const B*>(data)[i];
    if(stride==2)return static_cast<const H*>(data)[i];
    return static_cast<const U*>(data)[i];
  }
};

struct View {
  const Block* links=nullptr;
  int base=0,tile=0;
  U shift=0;
  size_t size() const {return links?links->count:0;}
  std::pair<int,int> operator[](size_t i)const{
    const U code=links->at(i);
    return {tile+int(code>>shift),base+int(code&((1u<<shift)-1))};
  }
};

class Row {
  Block links,order;
  int tile=0;
  U shift=0;
  bool ready=false;
 public:
  template<class Piece>
  void bind(const std::vector<Piece>& all,int pb,int pe,int w,
            std::vector<B>& counts,Bill& bill){
    require(pb>=0 && pe>=pb && size_t(pe)<=all.size() && w==1920 && counts.size()==480);
    require(pe-pb<=(1<<23));
    const auto pieces=std::span<const Piece>(all).subspan(size_t(pb),size_t(pe-pb));
    auto active=[&](const Piece& p){return p.j0<w && p.dir!=0;};
    auto lo=[](const Piece& p){return std::max(0,p.j0>>2);};
    auto hi=[](const Piece& p){return std::min(479,p.j1>>2);};
    size_t nl=0,nd=0;
    int first=480,last=-1;
    for(const auto& p:pieces){
      const int l=lo(p),r=hi(p);
      if(l<=r){
        nl+=r-l+1;
        first=std::min(first,l);
        last=std::max(last,r);
      }
      nd+=active(p);
    }
    ++bill.rows;
    bill.pieces+=pieces.size(); bill.links+=nl; bill.deltas+=nd;
    if(nl>1){++bill.link_sorts;bill.link_inputs+=nl;}
    if(nd>1){++bill.delta_sorts;bill.delta_inputs+=nd;}

    // Rank i fits in at most 23 bits, t-first in at most nine. A
    // different origin is allowed: prove every rebased pair belongs
    // to the CURRENT set. Distinct pairs plus cardinality give equality.
    // Check old packing before changing either field width.
    const U bits=pieces.empty()?0u:std::bit_width(U(pieces.size()-1));
    const U breadth=nl?std::bit_width(U(last-first)):0u;
    const bool prior=ready && bill.temporal;
    words(width(bits+breadth),[&](auto tag){
      using T=decltype(tag);
      bool same=prior && links.count==nl && shift==bits && links.stride==sizeof(T);
      auto dst=links.reset<T>(nl,bill);
      if(same)for(U x:dst){
        ++bill.link_checks; bill.link_reads+=sizeof(T);
        const U i=x&((1u<<bits)-1);
        const int t=first+int(x>>bits);
        if(i>=pieces.size() || t<lo(pieces[i]) || t>hi(pieces[i])){same=false;break;}
      }
      if(same){
        ++bill.link_hits;
        bill.shifted+=nl && tile!=first;
        if(nl>1){++bill.saved_link_sorts;bill.saved_links+=nl;}
      }else{
        size_t k=0;
        for(U i=0;i<pieces.size();++i)
          for(int t=lo(pieces[i]),end=hi(pieces[i]);t<=end;++t)
            dst[k++]=T((U(t-first)<<bits)|i);
        if(nl>1)std::sort(dst.begin(),dst.end());
        bill.link_writes+=nl*sizeof(T);
      }
      tile=first;
      shift=bits;
      int prev=-1;
      for(U x:dst){
        const int t=first+int(x>>bits);
        if(t!=prev && counts[t]<255)++counts[t];
        prev=t;
      }
      bill.contact+=nl*sizeof(T);
    });

    // Left-of-screen winding changes remain active even with zero links.
    // Strict lexicographic (column,index) reproduces the original stable sort.
    auto before=[&](U i,U j){
      const int x=pieces[i].j1,y=pieces[j].j1;
      return x!=y?x<y:i<j;
    };
    words(width(bits),[&](auto tag){
      using T=decltype(tag);
      bool same=prior && order.count==nd && order.stride==sizeof(T);
      auto dst=order.reset<T>(nd,bill);
      U previous=0;
      size_t seen=0;
      if(same)for(U i:dst){
        ++bill.delta_checks; bill.delta_reads+=sizeof(T);
        if(i>=pieces.size() || !active(pieces[i]) || (seen && !before(previous,i))){
          same=false;break;
        }
        previous=i;
        ++seen;
      }
      if(same){
        ++bill.delta_hits;
        if(nd>1){++bill.saved_delta_sorts;bill.saved_deltas+=nd;}
      }else{
        size_t k=0;
        for(U i=0;i<pieces.size();++i)if(active(pieces[i]))dst[k++]=T(i);
        if(nd>1)std::sort(dst.begin(),dst.end(),before);
        bill.delta_writes+=nd*sizeof(T);
      }
      bill.gather+=nd*sizeof(T);
    });
    ready=true;
  }

  template<class Scratch> void emit(Scratch& s,int pb) const {
    s.pt=View{&links,pb,tile,shift};
    s.deltas.clear();
    for(size_t k=0;k<order.count;++k){
      const auto& p=s.pieces[size_t(pb)+order.at(k)];
      s.deltas.push_back({p.j1+1,p.r,p.dir,p.k0,p.k1,p.k40,p.k41,p.lb-p.la});
    }
  }
};

class Plan {
  Block spans;
  mutable std::vector<Row> rows;
  int base=0,end=-1;

  static int strip(float y,int h){
    if(!(y>=-1.f))return -1;
    if(!(y<=float(h)))return h>>2;
    return int(std::floor(y))>>2;
  }

 public:
  // Only row descriptors are per-item heap. Payload lives in Bill.
  size_t bytes() const {return rows.capacity()*sizeof(Row);}

  // Called before the stock bucket clear. On an inactive item leave
  // reset to stock. Otherwise provide either the old arrays, proven by
  // relative membership, or the identical stable scatter from fresh keys.
  template<class Item> bool bucket(Item& it,int h,Bill& bill){
    require(h==1080);
    ++bill.items;
    const int a=std::max(0,strip(it.bb.y0,h)),b=std::min(h/4-1,strip(it.bb.y1,h));
    if(it.segs.empty() || b<a){
      ++bill.inactive;end=-1;return false;
    }
    const size_t nr=size_t(b-a+1),n=it.segs.size();
    bill.segs+=n;
    bill.grow(rows,nr);
    if(nr>rows.size())rows.resize(nr);
    auto& off=it.bucket_off;
    auto& refs=it.bucket;
    words(width(2*std::bit_width(U(nr-1))),[&](auto tag){
      using T=decltype(tag);
      constexpr U shift=4*sizeof(T),mask=(1u<<shift)-1;
      bool same=bill.temporal && end>=base && b-a==end-base && spans.count==n &&
                spans.stride==sizeof(T) && it.row0==base && it.row1==end &&
                off.size()==nr+1 && off.back()==refs.size();
      auto keys=spans.reset<T>(n,bill);
      for(size_t i=0;i<n;++i){
        const auto& g=it.segs[i];
        const int l=std::max(a,strip(std::min(g.y0,g.y1),h));
        const int r=std::min(b,strip(std::max(g.y0,g.y1),h));
        // Empty interval uses (1,0), impossible for a nonempty span.
        const auto key=T(l>r ? 1u<<shift : (U(l-a)<<shift)|U(r-a));
        if(same){
          bill.key_reads+=sizeof(T);
          if(keys[i]==key)continue;
          same=false;
        }
        keys[i]=key;
        bill.key_writes+=sizeof(T);
      }
      if(same){
        ++bill.bucket_hits;
        bill.rebased+=base!=a;
        bill.reused_segs+=n;
        bill.reused_slots+=refs.size();
        return;
      }

      // A miss never repeats the floating endpoint/strip tests. Both
      // scatter passes consume the same compact integer intervals. Use
      // cumulative ends as reverse cursors to avoid a fill allocation.
      off.assign(nr+1,0);
      for(U key:keys)
        for(U r=key>>shift;r<=(key&mask);++r)++off[r];
      for(size_t r=1;r<=nr;++r){
        require(off[r]<=UINT32_MAX-off[r-1]);
        off[r]+=off[r-1];
      }
      refs.resize(off[nr]);
      bill.rebuilt_slots+=refs.size();
      for(U i=U(n);i;--i){
        const U key=keys[i-1];
        for(U r=key>>shift;r<=(key&mask);++r)refs[--off[r]]=i-1;
      }
      bill.key_replay+=2*n*sizeof(T);
    });
    it.row0=base=a; it.row1=end=b;
    return true;
  }

  Row& row(int r) const {
    require(r>=base && r<=end);
    return rows[size_t(r-base)];
  }
};
} // namespace pqcompact

#include "compact_order_test.h"
