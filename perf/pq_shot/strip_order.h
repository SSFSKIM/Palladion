#pragma once
// Private single-worker Hybrid64 trial. Reuse integer indices only.
// All geometry, Piece fields, contours and paints come from THIS build.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>
#include "palladion/curve/flatten.h"

namespace pqorder {
using U=uint32_t;

struct Bill {
  // One lifetime with the engine: inactive Item/range capacities remain
  // charged. Never reset the bill while retaining any of those plans.
  static constexpr size_t budget=64u<<20;
  bool temporal=true;
  size_t live=0,peak=0,grows=0,moved=0;
  size_t items=0,inactive=0,bucket_hits=0,segs=0,reused_segs=0,reused_slots=0;
  size_t key_reads=0,key_writes=0;
  size_t rows=0,pieces=0,links=0,deltas=0,link_hits=0,delta_hits=0;
  size_t link_checks=0,delta_checks=0,link_writes=0,delta_writes=0;
  size_t link_sorts=0,delta_sorts=0,link_inputs=0,delta_inputs=0;
  size_t saved_link_sorts=0,saved_delta_sorts=0,saved_links=0,saved_deltas=0;

  template<class T> void grow(std::vector<T>& v,size_t n) {
    if (n<=v.capacity()) return;
    // Include old and new storage simultaneously. Reserve explicitly;
    // no implicit growth in the subsequent resize/push operations.
    const auto old=v.capacity()*sizeof(T);
    const auto room=(budget-live)/sizeof(T);
    if (n>room) throw std::length_error("strip order retention budget");
    v.reserve(std::max(n,std::min(room,v.capacity()*2)));
    if (v.capacity()>room) throw std::length_error("strip order allocation budget");
    ++grows;
    moved+=v.size()*sizeof(T);
    live+=v.capacity()*sizeof(T);
    peak=std::max(peak,live);
    live-=old;
  }

  void report(int frame) const {
    // Inputs of nontrivial sorts (not instructions): stock sorts tile
    // indices AND links, plus stable deltas. Fusion alone removes one
    // tile sort; temporal proof can then remove link/delta sorts.
    std::cout<<"stripOrder frame="<<frame<<" items="<<items<<" inactive="<<inactive
             <<" bucket_hits="<<bucket_hits<<" bucket_segs="<<segs
             <<" reused_segs="<<reused_segs<<" reused_bucket_slots="<<reused_slots
             <<" proof_span_tests="<<(temporal?segs:0)<<" stock_span_tests="<<2*segs
             <<" remaining_stock_span_tests="<<2*(segs-reused_segs)
             <<" rows="<<rows<<" pieces="<<pieces<<" links="<<links<<" deltas="<<deltas
             <<" link_hits="<<link_hits<<" delta_hits="<<delta_hits<<'\n';
    std::cout<<"stripOrderSort frame="<<frame<<" stock_sorts="<<2*link_sorts+delta_sorts
             <<" fused_sorts="<<link_sorts+delta_sorts<<" fusion_removed_inputs="<<link_inputs
             <<" fused_link_inputs="<<link_inputs<<" fused_delta_inputs="<<delta_inputs
             <<" reused_link_sorts="<<saved_link_sorts<<" reused_delta_sorts="<<saved_delta_sorts
             <<" reused_link_inputs="<<saved_links<<" reused_delta_inputs="<<saved_deltas
             <<" sorted_links="<<link_inputs-saved_links<<" sorted_deltas="<<delta_inputs-saved_deltas<<'\n';
    // Logical operands. Sort accesses, stock piece fields, vector
    // objects inside Item, allocator overhead and scratch not included.
    std::cout<<"stripOrderCost frame="<<frame<<" key_read_B="<<4*key_reads
             <<" key_write_B="<<4*key_writes<<" piece_census="<<pieces
             <<" link_checks="<<link_checks<<" delta_checks="<<delta_checks
             <<" proof_index_B="<<4*(link_checks+delta_checks)
             <<" link_write_B="<<4*link_writes<<" delta_write_B="<<4*delta_writes
             <<" contact_index_B="<<4*links<<" delta_gather_index_B="<<4*deltas
             <<" grows="<<grows<<" relocated_B="<<moved<<" live_B="<<live<<" peak_B="<<peak<<'\n';
  }
};

// tile:9 | piece index relative to this draw's [pb,pe):23. The sorted
// numerical order is exactly std::pair(tile,absolute piece index).
inline constexpr U shift=23,mask=(1u<<shift)-1;
struct View {
  std::span<const U> links;
  int base=0;
  size_t size() const {return links.size();}
  std::pair<int,int> operator[](size_t i) const {
    U x=links[i];
    return {int(x>>shift),base+int(x&mask)};
  }
};

class Row {
  std::vector<U> links,order;
  bool ready=false;
 public:
  size_t bytes() const {return sizeof(U)*(links.capacity()+order.capacity());}

  template<class Piece>
  void bind(const std::vector<Piece>& all,int pb,int pe,int width,
            std::vector<uint8_t>& counts,Bill& bill) {
    if (pb<0 || pe<pb || size_t(pe)>all.size() || width!=1920 || counts.size()!=480)
      throw std::invalid_argument("strip order range");
    if (U(pe-pb)>mask+1) throw std::length_error("strip order local piece index");
    const auto pieces=std::span<const Piece>(all).subspan(size_t(pb),size_t(pe-pb));
    auto active=[&](const Piece& p){return p.j0<width && p.dir!=0;};
    auto lo=[](const Piece& p){return std::max(0,p.j0>>2);};
    auto hi=[&](const Piece& p){return std::min(width/4-1,p.j1>>2);};
    size_t nl=0,nd=0;
    for (const auto& p:pieces) {
      nl+=std::max(0,hi(p)-lo(p)+1);
      nd+=active(p);
    }
    ++bill.rows;
    bill.pieces+=pieces.size(); bill.links+=nl; bill.deltas+=nd;
    if (nl>1) {++bill.link_sorts; bill.link_inputs+=nl;}
    if (nd>1) {++bill.delta_sorts; bill.delta_inputs+=nd;}

    // Old links are sorted and unique by construction. Membership of
    // every old link plus equal cardinality proves the *entire* current
    // set, including horizontal or invisible contacts. No need to
    // assume a translation, an unchanged piece count, or equal ranks.
    bool same=ready && bill.temporal && links.size()==nl;
    if (same) for (U x:links) {
      ++bill.link_checks;
      const U i=x&mask;
      const int t=int(x>>shift);
      if (i>=pieces.size() || t<lo(pieces[i]) || t>hi(pieces[i])) {same=false; break;}
    }
    if (same) {
      ++bill.link_hits;
      if (nl>1) {++bill.saved_link_sorts; bill.saved_links+=nl;}
    } else {
      links.clear();
      bill.grow(links,nl);
      for (U i=0;i<pieces.size();++i)
        for (int t=lo(pieces[i]),end=hi(pieces[i]);t<=end;++t) links.push_back((U(t)<<shift)|i);
      std::sort(links.begin(),links.end());
      bill.link_writes+=nl;
    }
    int last=-1;
    for (U x:links) {
      const int tile=int(x>>shift);
      if (tile==last) continue;
      last=tile;
      if (counts[tile]<255) ++counts[tile];
    }

    // Delta sorting is independent: a piece left of the screen can
    // have no tile links yet affect winding. Sorting by (j1,i) exactly
    // implements stable sorting of the original stream by j1+1.
    auto before=[&](U a,U b) {
      const int x=pieces[a].j1,y=pieces[b].j1;
      return x!=y ? x<y : a<b;
    };
    bool sorted=ready && bill.temporal && order.size()==nd;
    if (sorted) for (size_t k=0;k<nd;++k) {
      ++bill.delta_checks;
      U i=order[k];
      if (i>=pieces.size() || !active(pieces[i]) || (k && !before(order[k-1],i))) {
        sorted=false; break;
      }
    }
    if (sorted) {
      ++bill.delta_hits;
      if (nd>1) {++bill.saved_delta_sorts; bill.saved_deltas+=nd;}
    } else {
      order.clear();
      bill.grow(order,nd);
      for (U i=0;i<pieces.size();++i) if (active(pieces[i])) order.push_back(i);
      std::sort(order.begin(),order.end(),before);
      bill.delta_writes+=nd;
    }
    ready=true;
  }

  // Borrowed only for this sweep. Never replay a previous location,
  // winding, ordinate, sample interval, coverage or paint.
  template<class Scratch> void emit(Scratch& s,int pb) const {
    s.pt=View{std::span<const U>(links),pb};
    s.deltas.clear();
    for (U i:order) {
      const auto& p=s.pieces[size_t(pb)+i];
      s.deltas.push_back({p.j1+1,p.r,p.dir,p.k0,p.k1,p.k40,p.k41,p.lb-p.la});
    }
  }
};

class Plan {
  std::vector<U> spans;
  mutable std::vector<Row> rows;
  int base=0,end=-1;
  // Same clamp and floor as strips.cpp::floor_clamped,
  // including -1 for a point just above the top of the screen.
  static int strip(float y,int h) {
    if (!(y>=-1.f)) return -1;
    if (!(y<=float(h))) return h>>2;
    return int(std::floor(y))>>2;
  }

 public:
  size_t bytes() const {
    size_t n=spans.capacity()*sizeof(U)+rows.capacity()*sizeof(Row);
    for (const auto& row:rows) n+=row.bytes();
    return n;
  }

  // Before clearing Item::bucket*. On a miss the unmodified stock
  // builder must finish this item before the next use of its plan.
  template<class Item> bool bucket(const Item& it,int height,Bill& bill) {
    if (height!=1080) throw std::invalid_argument("strip order height");
    ++bill.items;
    const int a=std::max(0,strip(it.bb.y0,height)),b=std::min(height/4-1,strip(it.bb.y1,height));
    if (it.segs.empty() || b<a) {
      ++bill.inactive;
      end=-1;
      return false;
    }
    const auto nr=size_t(b-a+1),n=it.segs.size();
    bill.segs+=n;
    bill.grow(rows,nr);
    if (nr>rows.size()) rows.resize(nr); // retain and charge high-water slots
    bool same=bill.temporal && base==a && end==b && spans.size()==n &&
              it.row0==a && it.row1==b && it.bucket_off.size()==nr+1 &&
              it.bucket_off.back()==it.bucket.size();
    base=a; end=b;
    if (!bill.temporal) {spans.clear(); return false;}

    // Equality of each segment's clipped inclusive strip interval
    // gives the same counts, prefix offsets and per-row index order.
    // Zero is canonical for an empty interval. The bb clamp is from
    // transformed controls, not necessarily the segment extrema.
    if (!same) {spans.clear(); bill.grow(spans,n);}
    for (size_t i=0;i<n;++i) {
      const auto& s=it.segs[i];
      const int l=std::max(a,strip(std::min(s.y0,s.y1),height));
      const int r=std::min(b,strip(std::max(s.y0,s.y1),height));
      const U key=l>r ? 0 : (U(l)<<16)|U(r+1);
      if (i<spans.size()) {
        if (same) {
          ++bill.key_reads;
          if (spans[i]==key) continue;
          same=false;
        }
        spans[i]=key;
      } else spans.push_back(key);
      ++bill.key_writes;
    }
    if (same) {
      ++bill.bucket_hits;
      bill.reused_segs+=n;
      bill.reused_slots+=it.bucket.size();
    }
    return same;
  }

  Row& row(int r) const {
    if (r<base || r>end) throw std::out_of_range("strip order row");
    return rows[size_t(r-base)];
  }
};

} // namespace pqorder

#include "strip_order_test.h"
