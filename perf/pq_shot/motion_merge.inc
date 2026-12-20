// Included once inside motion::shutter. Each cursor borrows one wide
// source. Never append, concatenate or sort the command/payload arrays.
#include "pq-group-state.inc"
namespace {
struct Cursor {
  Stream stream;
  Word roles, pos, end, base, word, offset, ordinal;

  void advance(Word left,Work& w) {
    const auto& src=*stream.source;
    ordinal=UINT32_MAX;
    while (pos<end) {
      word=src.commands.at(2*pos);
      offset=src.commands.at(2*pos+1);
      ++pos;
      ++w.scans;
      if (((word>>10)&63)<left || ((word>>4)&63)>left+3) continue;
      check((word>>16)<stream.ordinal.size(),"short ordinal map");
      ordinal=stream.ordinal[word>>16];
      check(ordinal!=UINT32_MAX,"invalid draw ordinal");
      return;
    }
  }
};

// A proof per 64x4 header, local to the synchronous traversal. Bits
// mark 4x4 cells that might vary spatially within one pose. Keep no
// result or proof across calls, not even on a hot producer hit.
struct SpanProof {
  struct Entry { const StripBuffer* source; Word varied; };
  Entry cache[16];
  Word tile=UINT32_MAX, size=0;

  bool constant(const Cursor& cursor,Word id,Work& w) {
    if (cursor.ordinal==UINT32_MAX) return true; // no participating span
    const Word t=id/16, bit=1u<<(id%16);
    const auto* src=cursor.stream.source;
    if (tile!=t) { tile=t; size=0; }
    for (Word i=0;i<size;++i) {
      ++w.proof_tests;
      if (cache[i].source==src) return !(cache[i].varied&bit);
    }
    if (size==std::size(cache)) {
      ++w.proof_rejects;
      return false; // unproved, use the ordinary sixteen lanes
    }
    ++w.proof_builds;
    Word varied=0;
    const auto* h=src->tiles.data()+4*t;
    for (Word j=0;j<h[1];++j) {
      const Word word=src->commands.at(2*(h[0]+j));
      ++w.proof_words;
      const Word lo=(word>>4)&63, hi=(word>>10)&63;
      if ((word&15)!=kOpFill) {
        varied|=(65535u<<(lo/4))&(65535u>>(15-hi/4));
      } else {
        if (lo%4) varied|=1u<<(lo/4);
        if (hi%4!=3) varied|=1u<<(hi/4);
      }
    }
    cache[size++]={src,varied};
    return !(varied&bit);
  }
};
struct NoProof {};

// K=1: resolve one selected pose at a time. K=8: share a stream
// across roles only when both the physical program and rank map are
// identical. Each pose has independent fragment, point and owner state.
template<Word K,bool Spatial>
struct Batch {
  [[no_unique_address]] std::conditional_t<Spatial,SpanProof,NoProof> proof;
  Pixel states[K][16];
  bool simple[K];
  Cursor cursors[2*K];
  Word count;

  void add(Stream stream,Word bit,Word id,Work& w) {
    for (Word n=0;n<count;++n) {
      auto& slot=cursors[n];
      ++w.joins;
      if (slot.stream.source!=stream.source ||
          slot.stream.ordinal.data()!=stream.ordinal.data() ||
          slot.stream.ordinal.size()!=stream.ordinal.size()) continue;
      check(!(slot.roles&bit),"duplicate stream in one pose");
      slot.roles|=bit;
      return;
    }
    check(stream.source && stream.source->wide_w==64,"invalid motion source");
    const auto& src=*stream.source;
    const auto* h=src.tiles.data()+4*(id/16);
    auto& slot=cursors[count++];
    slot.stream=stream;
    slot.roles=bit;
    slot.pos=h[0];
    slot.end=h[0]+h[1];
    slot.base=h[2];
    ++w.streams;
    slot.advance(4*(id%16),w);
  }

  template<bool Late=false>
  void apply(const Cursor& slot,Word left,Word shared,auto& w) {
    const auto& fb=*slot.stream.source;
    const Word dbase=slot.base, off=slot.offset, op=slot.word&15;
    const Word x0=(slot.word>>4)&63, x1=(slot.word>>10)&63;
    const Paint p=fb.paints.at(slot.word>>16);
    check(p.entity==slot.ordinal+1,"owner must be tagged before filtering");
    ++w.hits;
    const float* c=p.color;
    const bool opaque=(p.flags&kPaintOpaque)!=0;
    if constexpr (Spatial) if (slot.roles&shared)
      check(op==kOpFill && x0<=left && x1>=left+3,"invalid constant-cell proof");
    int sb[4];
    for (Word i=0;i<4;++i) sb[i]=int((fb.sample_bits>>(8*i))&255);
    const bool single=!(slot.roles&~shared);
    for (Word x=std::max(x0,left);x<=(single ? left : std::min(x1,left+3));++x) {
      const Word col=x-x0;
      for (Word ly=0;ly<(single ? 1u : 4u);++ly) {
        Word pair[2];
        w.coverage+=(op==kOpAlpha || op==kOpMask);
#include "pq-group-coverage.inc"
        // One static stream may serve both constant and detailed poses.
        const Word selected=x==left && !ly ? slot.roles : slot.roles&~shared;
        for (Word roles=selected;roles;roles&=roles-1) {
          ++w.applications;
          const Word t=std::countr_zero(roles);
          auto& s=states[t][4*ly+x-left];
          const bool simple=this->simple[t];
          if constexpr (Late) {
            if (!simple && op==kOpMask && s.kf==1) w.before_mask(s,M);
          }
#include "pq-group-blend.inc"
        }
      }
    }
  }

  Word draw(const Exposure& e,Word id,Word first,Word schedule,Work& w,auto& sink) {
    count=0;
    for (Word t=0;t<K;++t) {
      const Word k=first+t;
      if (!(schedule&(1u<<k))) continue;
      const auto cell=e.cell(k,id);
      ++w.cell_reads;
      w.reclassified+=cell.reclassified;
      sink.classification(id,k,cell.complex,cell.reclassified,e.current[id]);
      // Both streams use the post-contact class, even if one list
      // contains no actual commands in this cell.
      simple[t]=!cell.complex;
      add(cell.streams[0],1u<<t,id,w);
      if (e.current[id]&(1u<<k)) add(cell.streams[1],1u<<t,id,w);
    }
    Word shared=0;
    if constexpr (Spatial) {
      static_assert(K==8);
      shared=schedule;
      for (Word n=0;n<count;++n) {
        const auto& cur=cursors[n];
        if ((cur.roles&shared) && !proof.constant(cur,id,w)) shared&=~cur.roles;
      }
      w.one_pose+=std::popcount(shared);
    }
    for (Word t=0;t<K;++t) {
      if (!(schedule&(1u<<(first+t)))) continue;
      const Word lanes=(shared&(1u<<t)) ? 1 : 16;
      for (Word i=0;i<lanes;++i) {
        auto& s=states[t][i];
        s.reset(simple[t] ? 1 : kFragments);
        s.overflows=0;
      }
      w.sites+=lanes;
      w.resets+=lanes*(sizeof(Pixel::fm)+sizeof(Pixel::fc)+sizeof(Pixel::sc));
    }
    // Stable original draw order. Equal ordinals from different
    // representations affect disjoint pose sets. Within one stream
    // the original order of fragments of the same draw is untouched.
    for (;;) {
      Cursor* winner=nullptr;
      Word best=UINT32_MAX;
      for (Word n=0;n<count;++n) {
        ++w.comparisons;
        if (cursors[n].ordinal<best) {
          best=cursors[n].ordinal;
          winner=&cursors[n];
        }
      }
      if (!winner) break;
      const Word left=4*(id%16);
      apply(*winner,left,shared,w);
      winner->advance(left,w);
    }
    return shared;
  }

  Raw pack(Word t,Word i,Work& w) const {
    const auto& s=states[t][i];
    const bool simple=this->simple[t];
#include "pq-group-finish.inc"
    w.overflows+=s.overflows;
    Raw raw;
    for (Word j=0;j<4;++j) {
      raw[j]=std::bit_cast<uint16_t>(_Float16(acc[j]));
      raw[4+j]=std::bit_cast<uint16_t>(_Float16(1.f-s.t[j]));
    }
    return raw;
  }
};

template<Word K,bool Spatial=false>
Work merge(const Exposure& e,auto& sink,const Background& bg={}) {
  static_assert(K==1 || K==8);
  Batch<K,Spatial> batch;
  Raw still[16];
  Run runs[16];
  Word owners[16];
  Work w;
  // Named buffers, including the full bank even on sparse cells.
  // Does not measure allocator, call stack or the oracle.
  w.scratch_bytes=sizeof(batch)+sizeof(still)+sizeof(runs)+sizeof(owners)+
                  sizeof(Cell)+sizeof(Paint)+4*sizeof(int)+2*sizeof(Word)+(Spatial ? sizeof(Raw) : 0);
  for (Word id=0;id<cells;++id) {
    const Word roles=e.current[id];
    if (!e.cold && !roles && (!e.previous[id] || !sink.want_restore(id))) {
      ++w.skipped;
      continue;
    }
    ++w.emitted;
    w.restored+=!roles && e.previous[id];
    // Any absent step is the same static cell, including classification.
    // Evaluate the first such step, not an arbitrary adjacent exposure.
    const Word absent=255u^roles;
    const Word gap=absent&-absent;
    const Word schedule=roles|gap;
    Word shared=0;
    bool uniform=false;
    for (Word k=0;k<8;++k) {
      const Word bit=1u<<k;
      if (!(k%K)) {
        shared=batch.draw(e,id,k,schedule,w,sink);
        uniform=shared==schedule; // schedule always includes k0
      }
      const Raw representative=(shared&bit) ? batch.pack(k%K,0,w) : Raw{};
      if (!(schedule&bit)) w.inherited+=16;
      for (Word i=0;i<(uniform ? 1u : 16u);++i) {
        Raw raw;
        if (schedule&bit) {
          raw=(shared&bit) ? representative : batch.pack(k%K,i,w);
          if (gap==bit) still[i]=raw;
          if (!k) owners[i]=batch.states[0][(shared&bit) ? 0 : i].entity;
        } else {
          raw=still[i];
          ++w.held_reads;
        }
        w.raw_comparisons+=k!=0;
        runs[i].add(k,raw,bg);
        sink.step(index(id,i),k,raw);
        if (uniform) for (Word j=1;j<16;++j) sink.step(index(id,j),k,raw);
      }
    }
    w.one_cell+=uniform;
    for (Word i=0;i<(uniform ? 1u : 16u);++i) {
      const Word p=index(id,i);
      w.closures+=1+std::popcount(runs[i].splits);
      ++w.pictures;
      ++w.folds;
      const auto value=runs[i].finish(p,bg);
      if constexpr (requires { sink.constant_pixel(p,owners[i],value); }) {
        if (uniform) {
          sink.constant_pixel(p,owners[i],value);
          continue;
        }
      }
      sink.pixel(p,owners[i],value);
      if (uniform) for (Word j=1;j<16;++j) sink.pixel(index(id,j),owners[i],value);
    }
  }
  check(w.emitted+w.skipped==cells && w.sites+15*w.one_pose+w.inherited==128*w.emitted,"motion schedule");
  return w;
}
} // namespace
