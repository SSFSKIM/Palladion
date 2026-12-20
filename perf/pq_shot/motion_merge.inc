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

// K=1: resolve one selected pose at a time. K=8: share a stream
// across roles only when both the physical program and rank map are
// identical. Each pose has independent fragment, point and owner state.
template<Word K>
struct Batch {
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

  void apply(const Cursor& slot,Word left,Work& w) {
    const auto& fb=*slot.stream.source;
    const Word dbase=slot.base, off=slot.offset, op=slot.word&15;
    const Word x0=(slot.word>>4)&63, x1=(slot.word>>10)&63;
    const Paint p=fb.paints.at(slot.word>>16);
    check(p.entity==slot.ordinal+1,"owner must be tagged before filtering");
    ++w.hits;
    const float* c=p.color;
    const bool opaque=(p.flags&kPaintOpaque)!=0;
    int sb[4];
    for (Word i=0;i<4;++i) sb[i]=int((fb.sample_bits>>(8*i))&255);
    for (Word x=std::max(x0,left);x<=std::min(x1,left+3);++x) {
      const Word col=x-x0;
      for (Word ly=0;ly<4;++ly) {
        Word pair[2];
        w.coverage+=(op==kOpAlpha || op==kOpMask);
#include "pq-group-coverage.inc"
        for (Word roles=slot.roles;roles;roles&=roles-1) {
          ++w.applications;
          const Word t=std::countr_zero(roles);
          auto& s=states[t][4*ly+x-left];
          const bool simple=this->simple[t];
#include "pq-group-blend.inc"
        }
      }
    }
  }

  void draw(const Exposure& e,Word id,Word first,Word schedule,Work& w,Observer& sink) {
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
      for (auto& s:states[t]) {
        s.reset(simple[t] ? 1 : kFragments);
        s.overflows=0;
      }
      w.sites+=16;
      w.resets+=16*(sizeof(Pixel::fm)+sizeof(Pixel::fc)+sizeof(Pixel::sc));
      add(cell.streams[0],1u<<t,id,w);
      if (e.current[id]&(1u<<k)) add(cell.streams[1],1u<<t,id,w);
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
      apply(*winner,left,w);
      winner->advance(left,w);
    }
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

template<Word K>
Work merge(const Exposure& e,auto& sink) {
  static_assert(K==1 || K==8);
  Batch<K> batch;
  Raw still[16];
  Run runs[16];
  Word owners[16];
  Work w;
  // Named buffers, including the full bank even on sparse cells.
  // Does not measure allocator, call stack or the oracle.
  w.scratch_bytes=sizeof(batch)+sizeof(still)+sizeof(runs)+sizeof(owners)+
                  sizeof(Cell)+sizeof(Paint)+4*sizeof(int)+2*sizeof(Word);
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
    for (Word k=0;k<8;++k) {
      const Word bit=1u<<k;
      if (!(k%K)) batch.draw(e,id,k,schedule,w,sink);
      for (Word i=0;i<16;++i) {
        Raw raw;
        if (schedule&bit) {
          raw=batch.pack(k%K,i,w);
          if (gap==bit) still[i]=raw;
          if (!k) owners[i]=batch.states[0][i].entity;
        } else {
          raw=still[i];
          ++w.held_reads;
          ++w.inherited;
        }
        w.raw_comparisons+=k!=0;
        runs[i].add(k,raw);
        sink.step(index(id,i),k,raw);
      }
    }
    for (Word i=0;i<16;++i) {
      const Word p=index(id,i);
      // Every split closed a run. finish closes the final one even
      // if all eight records were equal.
      w.closures+=1+std::popcount(runs[i].splits);
      ++w.pictures;
      sink.pixel(p,owners[i],runs[i].finish(p));
    }
  }
  check(w.emitted+w.skipped==cells && w.sites+w.inherited==128*w.emitted,"motion schedule");
  return w;
}
} // namespace
