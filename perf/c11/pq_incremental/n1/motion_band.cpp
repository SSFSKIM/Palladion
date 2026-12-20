// Fresh full-motion path. A change to every slot rules out a stationary
// donor, not a shared cell. Lifetime = one exposure; published words live
// for one strip row of that exposure.
#include "motion_band.h"
#include "motion_cut.h"
#include "motion_cut_detail.h"
#include "motion_gate.h"
#include "coverage.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>
#include <ostream>
#include <stdexcept>
#include <string>

namespace palladion::render::tier0::band_sweep {
#include "motion-live.inc"
}

namespace palladion::pq::motion {
struct GatePass {
  Gate* gate;
  size_t k;
  const render::tier0::Draw& draw(size_t i) const { return gate->frame[k].draws[i]; }
  int scheduled(size_t i) const {
    if (!gate) return -2;
    const int row=gate->first_row(k,i);
    gate->work.reads+=sizeof(int)+(row>=0 ? sizeof(int) : 0);
    return row;
  }
  bool deferred(size_t i) const {
    if (!gate) return false;
    gate->work.reads+=sizeof(int);
    return gate->slot[k][i]>=0;
  }
  curve::Path outline(size_t i) const { return gate->outline(k,i); }
  void reschedule() const { ++gate->work.rescheduled; }
  void count(size_t slots,size_t bytes,size_t io) const {
    if (!gate) return;
    gate->work.item_slots+=slots;
    gate->work.item_bytes+=bytes;
    gate->work.slot_io+=io;
  }
};
namespace {
using namespace render::tier0;
using namespace render::tier0::band_sweep;
using U=uint32_t;
constexpr U wides=width/64;
constexpr U stop=UINT32_MAX;
size_t cap(const auto& v) { return v.capacity()*sizeof(v.front()); }
size_t bytes(const Item& i) {
  return cap(i.segs)+cap(i.contours)+cap(i.bucket_off)+cap(i.bucket);
}
void bucket(Item& it) {
  constexpr int HA=height,nrows=rows;
#include "motion-bucket.inc"
}

struct Pose {
  MotionEngine e;
  StripBuffer b;
  std::vector<U> ordinal;
  std::array<U,rows> begin;
  std::vector<U> next;
  std::vector<uint64_t> active;
  std::vector<int> queue;
  // Last command covering this cell, plus one. A zero head is empty.
  std::unique_ptr<U[]> head;
  size_t live=0;
  U vacant=stop;
  size_t slot_io=0;

  explicit Pose(ThreadPool& pool):e(pool) {}
  // A pending event addresses either an unexpanded paint rank or
  // an already bucketed slot waiting for its exact first row. An
  // active rank no longer needs a link, so next then holds its slot.
  void schedule(U i,U y,BandCost& w,U slot=stop) {
    next[i]=begin[y];
    begin[y]=slot==stop ? i : kMaxPaints+slot;
    w.event_words+=3;
  }

  U acquire(U rank,GatePass gate) {
    if (!e.palette_only) return rank;
    U slot=vacant;
    if (slot==stop) {
      slot=U(e.items.size());
      e.items.emplace_back();
    } else {
      vacant=e.items[slot].paint;
      slot_io+=sizeof(U);
    }
    auto& item=e.items[slot];
    item.paint=rank;
    item.draw=&gate.draw(ordinal[rank]);
    item.rule=item.draw->rule==FillRule::EvenOdd ? 1 : 0;
    slot_io+=sizeof(U); // additional rank -> original lookup
    return slot;
  }
  void retire(U slot) {
    auto& item=e.items[slot];
    item=Item{};
    if (e.palette_only) {
      item.paint=vacant;
      vacant=slot;
      slot_io+=sizeof(U);
    }
  }

  void prepare(const DisplayList& source,BandCost& w,GatePass gate,bool tag=true) {
    b.width=width; b.height=4;
    b.tiles_x=wides; b.tiles_y=1; b.wide_w=64;
    b.tiles.resize(4*wides);
    const auto& pattern=standard_pattern();
    b.positions=pattern.positions;
    for (U j=0;j<4;++j) b.sample_bits|=U(pattern.bits[j])<<(8*j);

    e.W=e.WA=width;
    e.H=e.HA=height;
    e.set_pattern(pattern);
    e.palette_only=gate.gate!=nullptr;
    e.prepare(source,b);
    e.row_items.resize(rows);
    ordinal.reserve(e.n_items);
    for (U i=0;i<source.draws.size();++i) {
      const auto& draw=source.draws[i];
      if (draw.color[3]==0 || draw.path->empty()) continue;
      if (tag) b.paints.at(ordinal.size()).entity=i+1;
      ordinal.push_back(i);
    }
    if (ordinal.size()!=e.n_items) throw std::logic_error("active ordinal mismatch");
    w.active+=e.n_items;
    begin.fill(stop);
    next.resize(e.n_items);
    active.resize((e.n_items+63)/64);
    // Same transformed controls as curve::flatten's Bounds::add. They
    // determine row admission, not an approximate raster or a time hull.
    for (U i=0;i<e.n_items;++i) {
      const int first=gate.scheduled(ordinal[i]);
      if (first==-1) { ++w.culled; continue; }
      if (first>=0) { schedule(i,U(first),w); continue; }
      const auto& d=source.draws[ordinal[i]];
      curve::Bounds bounds;
      for (auto p:d.path->points()) {
        const auto q=d.transform.apply(p);
        if (!std::isfinite(q.x) || !std::isfinite(q.y))
          throw std::range_error("nonfinite projected control");
        bounds.add(q.x,q.y);
        ++w.points;
      }
      const int lo=std::max(0,floor_clamped(bounds.y0,-1,height)>>2);
      const int hi=std::min(int(rows)-1,floor_clamped(bounds.y1,-1,height)>>2);
      if (lo>hi) { ++w.culled; continue; }
      schedule(i,U(lo),w);
    }
  }

  // One full draw activation, not a reflatten for each strip. A
  // horizontal piece on a boundary belongs to the following row too.
  void enter(U y,BandCost& w,GatePass gate) {
    constexpr curve::Bounds view{-1,-1,float(width+1),float(height+1)};
    ++w.event_words;
    for (U event=begin[y],following;event!=stop;event=following) {
      const bool pending=event>=kMaxPaints;
      const U slot=pending ? event-kMaxPaints : acquire(event,gate);
      auto& item=e.items[slot];
      const U i=pending ? item.paint : event;
      if (pending) slot_io+=sizeof(U);
      following=next[i];
      ++w.event_words;
      if (!pending) {
        const bool deferred=gate.deferred(ordinal[i]);
        auto flatten=[&](const curve::Path& path,const curve::Affine& transform) {
          curve::flatten(path,transform,e.cfg.tolerance,item.segs,{&item.bb,&view,&item.contours});
        };
        // Stroke expansion already returns device-space coordinates.
        // Its temporary outline dies here, even before bucketing.
        if (deferred) flatten(gate.outline(ordinal[i]),curve::Affine{});
        else flatten(*item.draw->path,item.draw->transform);
        bucket(item);
        w.segments+=item.segs.size();
        w.geometry_total+=bytes(item);
        if (item.row1<0) { retire(slot); continue; }
        live+=bytes(item);
        if (deferred && item.row0>int(y)) {
          // A conservative admission is not actual participation.
          // Retain and charge this geometry while waiting for row0.
          schedule(i,U(item.row0),w,slot);
          gate.reschedule();
          continue;
        }
      }
      if (item.row0!=int(y)) throw std::logic_error("activation disagrees with stock row");
      if (e.palette_only) {
        next[i]=slot;
        slot_io+=sizeof(U);
      }
      active[i/64]|=uint64_t{1}<<(i%64);
      w.bitmap_words+=2;
    }
    queue.clear();
    for (size_t i=0;i<active.size();++i) {
      ++w.bitmap_words;
      for (auto bits=active[i];bits;bits&=bits-1) {
        const U rank=U(i*64)+std::countr_zero(bits);
        queue.push_back(int(e.palette_only ? next[rank] : rank));
      }
    }
    if (e.palette_only) slot_io+=sizeof(U)*queue.size();
    w.sweeps+=queue.size();
  }

  void emit(U y,Scratch& scratch,RowOut& row,BandCost& w,BandProof proof) {
    // Reuse both halves of stock row assembly; a vector swap hands
    // ownership to the consumer without a final copy of any payload.
    row.cmds.swap(b.commands);
    row.data.swap(b.data);
    queue.swap(e.row_items[y]);
    e.process_row(int(y),scratch,row);
    queue.swap(e.row_items[y]);
    if (!queue.empty()) w.pieces+=scratch.pieces.size();
    row.cmds.swap(b.commands);
    row.data.swap(b.data);
    w.command_words+=b.commands.size();
    w.coverage_words+=b.data.size();
    std::ranges::fill(b.tiles,0);
    if (head) {
      std::fill_n(head.get(),cols,0);
      w.head_clears+=cols;
    }
    for (const auto& entry:row.entries) {
      ++w.entries;
      auto* h=b.tiles.data()+4*entry.wt;
      h[0]=entry.start;
      h[1]=entry.count;
      h[3]=entry.complex;
      if (!head) continue;
      for (U ci=entry.start;ci<entry.start+entry.count;++ci) {
        const auto cmd=b.commands[2*ci];
        ++w.command_reads;
        const U lo=(cmd>>6)&15, hi=(cmd>>12)&15;
        U token=ci+1;
        if (proof==BandProof::Terminal) {
          // Zero = empty. Only an opaque fill can replace all earlier
          // contributions. A later edge invalidates that certificate.
          token=stop;
          if (w.common_paints && (cmd&15)==kOpFill) {
            w.paint_bytes+=sizeof(U);
            if (b.paints[cmd>>16].flags&kPaintOpaque) token=(cmd>>16)+1;
          }
        }
        for (U x=lo;x<=hi;++x) head[16*entry.wt+x]=token;
        w.head_writes+=hi-lo+1;
      }
    }
  }

  void leave(U y,BandCost& w) {
    for (int slot:queue) if (e.items[slot].row1==int(y)) {
      auto& item=e.items[slot];
      const U i=item.paint;
      if (e.palette_only) slot_io+=sizeof(U);
      live-=bytes(item);
      retire(U(slot));
      active[i/64]&=~(uint64_t{1}<<(i%64));
      w.bitmap_words+=2;
    }
  }
  size_t descriptor_bytes() const {
    return sizeof(*this)+(head ? cols*sizeof(U) : 0)+cap(e.items)+cap(e.row_items)+
           cap(ordinal)+cap(next)+cap(active)+cap(queue)+cap(b.paints)+cap(b.positions);
  }
  size_t row_bytes() const { return cap(b.tiles)+cap(b.commands)+cap(b.data); }
};

// Scan only predecessors intersecting this four-column interval. Heads
// and positions are local to the current row; no guessed spatial offset.
U previous(const StripBuffer& b,U ci,U x,BandCost& w) {
  ++w.previous_headers;
  const U first=b.tiles[4*(x/16)];
  const U local=x%16;
  while (ci>first) {
    const U cmd=b.commands[2*--ci];
    ++w.command_reads;
    if (((cmd>>6)&15)<=local && local<=((cmd>>12)&15)) return ci+1;
  }
  return 0;
}

bool equivalent(const Pose& a,const Pose& b,U x,BandCost& w,bool early=false) {
  ++w.probes;
  const U field=4*(x/16)+3;
  w.class_reads+=2;
  if (((a.b.tiles[field]^b.b.tiles[field])>>(x%16))&1) return false;
  U i=a.head[x],j=b.head[x];
  w.head_reads+=2;
  if (!i || !j) {
    w.empty+=i==j;
    return i==j;
  }
  for (;;) {
    const U lhs=a.b.commands[2*(i-1)], rhs=b.b.commands[2*(j-1)];
    w.command_reads+=2;
    const U op=lhs&15;
    if (op!=(rhs&15)) return false;
    const auto& p=a.b.paints[lhs>>16];
    if (w.common_paints) {
      if ((lhs>>16)!=(rhs>>16)) return false;
    } else {
      w.paint_bytes+=2*sizeof(Paint);
      if (p!=b.b.paints[rhs>>16]) return false;
    }
    if (op==kOpFill) {
      w.paint_bytes+=sizeof(U);
      if (p.flags&kPaintOpaque) {
        // Full reset of area, four point transmittances and owner.
        // The global complexity check was deliberately BEFORE culling:
        // a hidden edge may change the arithmetic at a visible one.
        ++w.solid;
        return true;
      }
    } else {
      // Tile origins and command span starts can differ. Compare only
      // this aligned cell, including every ALPHA point bit or MASK bit.
      // Row-local data bases are zero in both streams.
      const U stride=op==kOpMask ? 8 : 2;
      const U left=4*(x%16);
      const auto start=[&](const StripBuffer& src,U cursor,U word) {
        const size_t offset=src.commands[2*(cursor-1)+1];
        return src.data.data()+offset+stride*(left-((word>>4)&63));
      };
      const size_t bytes=4*stride*sizeof(U);
      w.data_offsets+=2;
      w.requested_coverage+=2*bytes;
      const auto *pa=start(a.b,i,lhs), *pb=start(b.b,j,rhs);
      if (early) {
        // Charge word pairs through the first mismatch. A hit still
        // compares all four columns including point bits.
        for (U n=0;n<4*stride;++n) {
          w.coverage_bytes+=2*sizeof(U);
          if (pa[n]!=pb[n]) return false;
        }
      } else {
        w.coverage_bytes+=2*bytes;
        if (std::memcmp(pa,pb,bytes)) return false;
      }
    }
    ++w.suffix;
    i=previous(a.b,i-1,x,w);
    j=previous(b.b,j-1,x,w);
    if (!i || !j) {
      w.equal+=i==j;
      return i==j;
    }
  }
}

// Each stock draw contributes disjoint, increasing, cell-aligned spans
// within a wide header. Visit them in reverse (draw, column) order.
// Unmatched portions can be rejected without inspecting earlier
// commands; an opaque reset also retires its columns permanently.
struct Reverse {
  const StripBuffer& src;
  U begin,pos,word=0,rank=0,bits=0;
  Reverse(const StripBuffer& b,U t):src(b),begin(b.tiles[4*t]),pos(begin+b.tiles[4*t+1]) {}
  const Paint& paint() const { return src.paints[word>>16]; }
  U lo() const { return (word>>6)&15; }
  void seek(U live,BandCost& w) {
    bits&=live;
    while (!bits && pos>begin) {
      word=src.commands[2*--pos];
      ++w.command_reads;
      const U hi=(word>>12)&15;
      bits=live&(0xffffu<<lo())&(0xffffu>>(15-hi));
      if (!bits) continue;
      // Paint indices can shift if an earlier draw is inactive. In
      // that case compare original one-based ordinals, then all paint.
      if (w.common_paints) rank=(word>>16)+1;
      else {
        w.paint_bytes+=sizeof(U);
        rank=paint().entity;
      }
    }
    if (!bits) rank=0;
  }
  const U* payload() const { return src.data.data()+src.commands[2*pos+1]; }
};

U wide_difference(const StripBuffer& lhs,const StripBuffer& rhs,U t,BandCost& w) {
  U replay=(lhs.tiles[4*t+3]^rhs.tiles[4*t+3])&0xffffu;
  U live=0xffffu^replay, touched=0;
  w.class_reads+=2;
  w.probes+=16;
  if (!live) return replay;
  Reverse a(lhs,t),b(rhs,t);
  w.previous_headers+=4;
  while (live) {
    a.seek(live,w);
    b.seek(live,w);
    if (a.rank!=b.rank) {
      const U absent=a.rank>b.rank ? a.bits : b.bits;
      replay|=absent;
      live&=~absent;
      continue;
    }
    if (!a.rank) break;
    // Compare only the common right-hand interval. A longer left
    // remainder might match another span of this same draw.
    const U right=0xffffu<<std::max(a.lo(),b.lo());
    U mismatch=(a.bits^b.bits)&right;
    const U match=a.bits&b.bits;
    a.bits&=~right;
    b.bits&=~right;
    if (match) {
      const U op=a.word&15;
      bool same=op==(b.word&15);
      if (same && !w.common_paints) {
        w.paint_bytes+=2*sizeof(Paint);
        same=a.paint()==b.paint();
      }
      if (!same) mismatch|=match;
      else if (op==kOpFill) {
        w.paint_bytes+=sizeof(U);
        if (a.paint().flags&kPaintOpaque) {
          live&=~match;
          w.solid+=std::popcount(match);
        }
      } else {
        const U stride=op==kOpMask ? 32 : 8;
        const auto *pa=a.payload(), *pb=b.payload();
        w.data_offsets+=2;
        w.requested_coverage+=2*sizeof(U)*stride*std::popcount(match);
        for (U m=match;m;m&=m-1) {
          const U x=std::countr_zero(m);
          const auto *p=pa+(x-a.lo())*stride, *q=pb+(x-b.lo())*stride;
          for (U i=0;i<stride;++i) {
            w.coverage_bytes+=2*sizeof(U);
            if (p[i]!=q[i]) { mismatch|=1u<<x; break; }
          }
        }
      }
    }
    replay|=mismatch;
    live&=~mismatch;
    touched|=match;
    w.suffix+=std::popcount(match&live);
  }
  w.empty+=std::popcount(live&~touched);
  w.equal+=std::popcount(live&touched);
  return replay;
}

struct Window {
  std::array<std::unique_ptr<Pose>,steps> poses;
  using Leaders=std::array<Roles,cols>;
  using Masks=std::array<std::array<uint16_t,wides>,steps>;
  std::unique_ptr<Leaders> roles;
  std::unique_ptr<Masks> masks;
  Scratch scratch;
  RowOut out;
  Band band{};
  void schedule(BandProof proof) {
    if (proof==BandProof::Wide) {
      masks=std::make_unique_for_overwrite<Masks>();
      for (U k=0;k<steps;++k) band.needed[k]=(*masks)[k];
    } else {
      for (auto& p:poses) p->head=std::make_unique_for_overwrite<U[]>(cols);
      roles=std::make_unique_for_overwrite<Leaders>();
      band.first=*roles;
    }
  }
  void price(BandCost& w) const {
    size_t geometry=0, row=0, fixed=sizeof(*this);
    fixed+=masks ? sizeof(Masks) : sizeof(Leaders);
    for (const auto& p:poses) {
      fixed+=p->descriptor_bytes();
      row+=p->row_bytes();
      geometry+=p->live;
    }
    const auto& s=scratch;
    row+=cap(s.pieces)+cap(s.ranges)+cap(s.deltas)+cap(s.pt)+cap(s.tiles)+cap(s.spans)+
        cap(s.counts)+cap(s.wt_cmds)+cap(out.entries)+cap(out.cmds)+cap(out.data);
    for (const auto& list:s.wt_cmds) row+=cap(list);
    w.geometry_peak=std::max(w.geometry_peak,geometry);
    w.row_peak=std::max(w.row_peak,row);
    w.peak_bytes=std::max(w.peak_bytes,fixed+geometry+row);
  }
  void classify(BandCost& w,BandProof proof) {
    if (masks) {
      w.mask_bytes+=sizeof(Masks);
      for (U t=0;t<wides;++t) {
        U changed=0;
        (*masks)[0][t]=0xffff;
        w.representatives+=16;
        for (U k=1;k<steps;++k) {
          const U replay=wide_difference(poses[k]->b,poses[k-1]->b,t,w);
          (*masks)[k][t]=uint16_t(replay);
          changed|=replay;
          w.rejected+=std::popcount(replay);
          w.representatives+=std::popcount(replay);
        }
        w.classes+=16-std::popcount(changed);
      }
      return;
    }
    w.role_bytes+=sizeof(Leaders);
    // Terminal uses no second command walk. Read each head once,
    // combining its rank with the actual post-contact complexity.
    std::array<U,steps> tokens;
    for (U x=0;x<cols;++x) {
      auto& rep=(*roles)[x];
      U groups=0;
      for (U k=0;k<steps;++k) {
        uint8_t leader=uint8_t(k);
        if (proof==BandProof::Terminal) {
          const auto& p=*poses[k];
          const U last=p.head[x];
          const U flag=(p.b.tiles[4*(x/16)+3]>>(x%16))&1;
          ++w.head_reads;
          ++w.class_reads;
          // kMaxPaints may be 65536. Bit 17 is outside rank+1.
          const U code=last==stop ? stop : last|(flag<<17);
          tokens[k]=code;
          ++w.token_writes;
          if (code!=stop) for (U j=0;j<k;++j) {
            ++w.probes;
            ++w.token_reads;
            if (code==tokens[j]) {
              leader=uint8_t(j);
              if (last) ++w.solid;
              else ++w.empty;
              break;
            }
            ++w.rejected;
          }
        } else if (proof==BandProof::Adjacent) {
          if (k && equivalent(*poses[k],*poses[k-1],x,w,true)) {
            leader=rep[k-1];
            ++w.role_reads;
          } else if (k) ++w.rejected;
        } else {
          for (U j=0;j<k;++j) {
            ++w.role_reads;
            if (rep[j]!=j) continue;
            if (equivalent(*poses[k],*poses[j],x,w,proof==BandProof::ExactWords)) {
              leader=uint8_t(j);
              break;
            }
            ++w.rejected;
          }
        }
        rep[k]=leader;
        groups+=leader==k;
        if (leader!=k && proof!=BandProof::Adjacent) {
          ++w.role_reads;
          w.repeats+=leader!=rep[k-1];
        }
      }
      w.classes+=groups==1;
      w.representatives+=groups;
    }
  }
};
BandCost run(const Frame& frame,ThreadPool& pool,const std::function<void(const Band&)>& consume,
             BandProof proof,Gate* gate) {
  BandCost w;
  for (const auto& list:frame)
    if (list.width!=int(width) || list.height!=int(height) || list.draws.size()>kMaxPaints) return w;
  Window window;
  w.common_paints=true;
  for (U k=0;k<steps;++k) {
    auto& p=window.poses[k];
    p=std::make_unique<Pose>(pool);
    p->prepare(frame[k],w,{gate,k});
    if (k && w.common_paints) {
      const auto& base=window.poses[0]->b.paints;
      if (p->b.paints.size()==base.size()) w.paint_bytes+=2*base.size()*sizeof(Paint);
      w.common_paints=p->b.paints==base;
    }
    window.band.streams[k]={&p->b,p->ordinal};
  }
  window.schedule(proof);
  for (U y=0;y<rows;++y) {
    window.band.y=y;
    for (U k=0;k<steps;++k) {
      auto& p=window.poses[k];
      p->enter(y,w,{gate,k});
      p->emit(y,window.scratch,window.out,w,proof);
    }
    window.price(w);
    for (auto& p:window.poses) p->leave(y,w);
    window.classify(w,proof);
    consume(window.band);
  }
  if (proof==BandProof::Terminal) w.peak_bytes+=sizeof(std::array<U,steps>);
  if (proof==BandProof::Wide) w.peak_bytes+=2*sizeof(Reverse);
  for (U k=0;k<steps;++k) {
    const auto& items=window.poses[k]->e.items;
    GatePass{gate,k}.count(items.size(),cap(items),window.poses[k]->slot_io);
  }
  w.accepted=true;
  return w;
}
} // namespace

cut::Cost cut::scan(const DisplayList& frame,ThreadPool& pool,
                    const std::function<void(const Row&)>& consume) {
  Cost c;
  if (frame.width!=int(width) || frame.height!=int(height) || frame.draws.size()>kMaxPaints)
    return c;
  Pose pose(pool);
  BandCost w;
  Scratch s;
  RowOut out;
  pose.prepare(frame,w,{},false);
  Collector cuts(c,frame);
  pose.e.cuts=&cuts;
  for (U y=0;y<rows;++y) {
    cuts.begin();
    pose.enter(y,w,{});
    pose.emit(y,s,out,w,BandProof::Wide);
    consume({y,pose.b,cuts.finish()});
    size_t scratch=sizeof(s)+sizeof(out)+cap(s.pieces)+cap(s.ranges)+cap(s.deltas)+cap(s.pt)+
        cap(s.tiles)+cap(s.spans)+cap(s.counts)+cap(s.wt_cmds)+cap(out.entries)+cap(out.cmds)+cap(out.data);
    for (const auto& list:s.wt_cmds) scratch+=cap(list);
    const size_t common=pose.descriptor_bytes()+pose.row_bytes()+pose.live+scratch;
    c.peak_bytes=std::max(c.peak_bytes,common+c.extra_peak_bytes);
    pose.leave(y,w);
  }
  c.segments=w.segments;
  c.pieces=w.pieces;
  c.draw_rows=w.sweeps;
  if (c.candidates!=c.eligible+c.overlap+c.multiple+c.endpoint+c.grazing+c.winding+c.uncertain)
    throw std::logic_error("cut decision accounting mismatch");
  c.accepted=true;
  return c;
}

std::ostream& cut::operator<<(std::ostream& o,const Cost& c) {
  return o<<"accepted="<<c.accepted<<" candidates="<<c.candidates<<" eligible="<<c.eligible
    <<" overlap="<<c.overlap<<" multiple="<<c.multiple<<" endpoint="<<c.endpoint
    <<" grazing="<<c.grazing<<" winding="<<c.winding<<" uncertain="<<c.uncertain
    <<" pieces="<<c.pieces<<" segments="<<c.segments<<" draw_rows="<<c.draw_rows
    <<" links="<<c.links<<" contacts="<<c.contacts<<" crossings="<<c.crossings
    <<" side_tests="<<c.side_tests<<" gap_tiles="<<c.gap_tiles<<" tiles="<<c.tiles
    <<" provisional="<<c.provisional<<" relocated="<<c.relocated<<" payload_B="<<c.payload_bytes
    <<" peak_B="<<c.peak_bytes<<" extra_peak_B="<<c.extra_peak_bytes;
}

BandCost roll(const Frame& frame,ThreadPool& pool,const std::function<void(const Band&)>& consume,
              BandProof proof) {
  return run(frame,pool,consume,proof,nullptr);
}

BandCost Gate::roll(ThreadPool& pool,const std::function<void(const Band&)>& consume,BandProof proof) {
  if (!ready) throw std::logic_error("expected a fresh open gate");
  ready=false;
  return run(frame,pool,consume,proof,this);
}

std::ostream& operator<<(std::ostream& out,const BandCost& w) {
  return out<<"accepted="<<w.accepted<<" common_paints="<<w.common_paints
    <<" active="<<w.active<<" culled="<<w.culled<<" hull_points="<<w.points
    <<" event_B="<<4*w.event_words<<" bitmap_B="<<8*w.bitmap_words
    <<" segments="<<w.segments<<" sweeps="<<w.sweeps<<" pieces="<<w.pieces
    <<" entries="<<w.entries<<" cmd_u32="<<w.command_words<<" data_u32="<<w.coverage_words
    <<" header_B="<<16*rows*wides*steps<<" row_copy_B="<<4*w.command_words
    <<" pose_cells="<<size_t(cols)*rows*steps<<" reps="<<w.representatives
    <<" one="<<w.classes<<" repeats="<<w.repeats<<" probes="<<w.probes
    <<" empty="<<w.empty<<" solid="<<w.solid<<" whole="<<w.equal
    <<" suffix="<<w.suffix<<" rejected="<<w.rejected
    <<" heads_B="<<4*(w.head_clears+w.head_reads+w.head_writes)
    <<" cmd_read_B="<<4*w.command_reads<<" class_read_B="<<4*w.class_reads
    <<" token_local_B="<<4*(w.token_reads+w.token_writes)
    <<" prev_header_B="<<4*w.previous_headers<<" role_read_B="<<w.role_reads
    <<" cov_requested_B="<<w.requested_coverage<<" proof_B="<<w.proof_bytes()
    <<" paint_check_B="<<w.paint_bytes<<" offsets_B="<<4*w.data_offsets
    <<" cov_compare_B="<<w.coverage_bytes<<" role_B="<<w.role_bytes<<" mask_B="<<w.mask_bytes
    <<" geometry_peak_B="<<w.geometry_peak<<" geometry_all_B="<<w.geometry_total
    <<" row_peak_B="<<w.row_peak<<" producer_peak_B="<<w.peak_bytes;
}
} // namespace palladion::pq::motion
