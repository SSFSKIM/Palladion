// Private Hybrid64 motion witness, one TU. Only the oracle and ordinary
// fallback see Frame. Both packet consumers receive immutable streams.
#pragma once
#include "motion.h"
#include "palladion/render/tier0/resolve.h"
#include <cpp/render/regions/tests/no_view_fold.h>

#include <algorithm>
#include <array>
#include <bit>
#include <bitset>
#include <cstdint>
#include <cstring>
#include <ostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace palladion::pq::motion {
namespace shutter {
using namespace render::tier0;
namespace fold=no_view_fold::detail;
using Raw=no_view_fold::Raw;
using Sample=no_view_fold::Sample;
using Word=uint32_t;
constexpr Word cells=cols*rows, pixels=width*height;
static_assert(steps==8 && width==4*cols && height==4*rows && width%64==0);
constexpr Word index(Word id,Word i) {
  return (id/cols*4+i/4)*width+id%cols*4+i%4;
}
inline void check(bool ok,const char* what) {
  if (!ok) throw std::logic_error(what);
}
[[noreturn]] inline void mismatch(const char* what,Word pixel,Word k) {
  throw std::runtime_error(std::string(what)+" x="+std::to_string(pixel%width)+
      " y="+std::to_string(pixel/width)+" step="+std::to_string(k));
}

struct Work {
  size_t emitted=0, restored=0, sites=0, inherited=0, reclassified=0;
  size_t scratch_bytes=0, cell_reads=0, streams=0, joins=0, comparisons=0;
  size_t scans=0, hits=0, coverage=0, applications=0, overflows=0;
  size_t resets=0, skipped=0, held_reads=0;
  size_t raw_comparisons=0, closures=0, pictures=0;
  size_t source_bytes() const {
    // Logical inputs: two contact bytes and two stream descriptors,
    // one header per unique cursor; ordinal, sample bits and Paint
    // only on a hit. This is not a claim about physical traffic.
    return (2+2*sizeof(Stream))*cell_reads+16*streams+8*scans+(8+sizeof(Paint))*hits+8*coverage;
  }
};
struct Result : Work {
  Work serial;
  bool fallback=false;
  size_t class_delta=0, fresh_segments=0, fresh_words=0, fresh_bytes=0, fresh_peak=0;
  size_t wire_bytes=0, receiver_bytes=0, label_bytes=0, label_reads=0;
  struct UndoCost {
    size_t saved=0, restored=0, debt=0, active=0, map_reads=0, map_writes=0, growth=0;
    size_t wire=0, receiver=0, sender=0, source=0, sites=0, map_io=0, copies=0;
    size_t debt_queries=0, debt_updates=0, pending=0, merges=0, resets=0;
    size_t applications=0, held_reads=0, raw_comparisons=0, closures=0, pictures=0;
  } undo;
  friend std::ostream& operator<<(std::ostream& o,const Result& c) {
    o<<"ordinary="<<c.fallback<<" fresh_segments="<<c.fresh_segments<<" fresh_words="<<c.fresh_words
     <<" fresh_B="<<c.fresh_bytes<<" fresh_peak_B="<<c.fresh_peak
     <<" emitted="<<c.emitted<<" restored="<<c.restored<<" cells_reclass="<<c.reclassified
     <<" class_delta="<<c.class_delta<<" sites="<<c.sites<<" inherited="<<c.inherited
     <<" skipped="<<c.skipped<<" applications="<<c.applications<<" overflows="<<c.overflows
     <<" scratch_B="<<c.scratch_bytes<<" receiver_B="<<c.receiver_bytes
     <<" payload_B="<<c.wire_bytes<<" labels_in_payload_B="<<c.label_bytes
     <<" pick_read_B="<<4*c.label_reads;
    if (c.fallback) return o;
    return o<<" cell_queries="<<c.cell_reads<<" schedule_B="<<2*cells
       <<" streams="<<c.streams<<" stream_tests="<<c.joins<<" merge_tests="<<c.comparisons
       <<" cursor_head_read_B="<<4*c.comparisons<<" cursor_head_write_B="<<4*(c.hits+c.streams)
       <<" command_B="<<8*c.scans<<" hits="<<c.hits<<" ordinal_B="<<4*c.hits
       <<" paint_B="<<sizeof(Paint)*c.hits<<" coverage_B="<<8*c.coverage
       <<" source_B="<<c.source_bytes()<<" held_read_B="<<sizeof(Raw)*c.held_reads
       <<" raw_compares="<<c.raw_comparisons<<" run_closures="<<c.closures<<" pictures="<<c.pictures
       <<" reset_B="<<c.resets<<" serial_scratch_B="<<c.serial.scratch_bytes
       <<" serial_streams="<<c.serial.streams<<" serial_merge_tests="<<c.serial.comparisons
       <<" serial_scans="<<c.serial.scans<<" serial_coverage="<<c.serial.coverage
       <<" serial_source_B="<<c.serial.source_bytes()
       <<" undo_saved="<<c.undo.saved<<" undo_local="<<c.undo.restored<<" undo_debt="<<c.undo.debt
       <<" undo_live="<<c.undo.active<<" undo_sites="<<c.undo.sites<<" undo_source_B="<<c.undo.source
       <<" undo_payload_B="<<c.undo.wire<<" undo_sender_extra_B="<<c.undo.sender
       <<" undo_pending="<<c.undo.pending<<" debt_queries="<<c.undo.debt_queries
       <<" debt_updates="<<c.undo.debt_updates<<" undo_merge_tests="<<c.undo.merges
       <<" undo_applications="<<c.undo.applications<<" undo_held_read_B="<<sizeof(Raw)*c.undo.held_reads
       <<" undo_raw_compares="<<c.undo.raw_comparisons<<" undo_run_closures="<<c.undo.closures
       <<" undo_pictures="<<c.undo.pictures<<" undo_reset_B="<<c.undo.resets
       <<" undo_receiver_extra_B="<<c.undo.receiver<<" undo_map_IO_B="<<c.undo.map_io
       <<" undo_copy_IO_B="<<c.undo.copies<<" undo_growth_IO_B="<<c.undo.growth;
  }
};

// Candidate run state. Splits on ANY of the eight packed components.
struct Run {
  Raw raw;
  no_view_fold::RGB closed;
  Word splits;
  void close(Word end) {
    const auto begin=std::bit_width(splits|1u)-1;
    fold::emit(closed,raw,float(end-begin),{});
  }
  void add(Word k,const Raw& next) {
    if (!k) *this={next,{},0};
    else if (raw!=next) {
      close(k);
      raw=next;
      splits|=1u<<k;
    }
  }
  Sample finish(Word p) {
    close(8);
    no_view_fold::Traffic ignored;
    return fold::picture(closed,splits,ignored,p);
  }
};
static_assert(sizeof(Run)==32);

// Independently scan maximal runs of packed stock values. No shared
// state or inference from the candidate masks. Background is black.
using Samples=std::array<Raw,8>;
inline Sample reference(const Samples& data,Word p) {
  no_view_fold::RGB linear{};
  Word splits=0;
  for (Word k=0;k<8;) {
    Word end=k+1;
    while (end<8 && data[k]==data[end]) ++end;
    if (end<8) splits|=1u<<end;
    for (Word c=0;c<3;++c)
      linear[c]+=(float(end-k)/8)*fold::light(data[k],c,0,float(end-k));
    k=end;
  }
  no_view_fold::Traffic ignored;
  return fold::picture(linear,splits,ignored,p);
}

inline size_t capacity(const auto& v) { return v.capacity()*sizeof(v.front()); }
struct Truth {
  std::vector<Samples> raw=std::vector<Samples>(pixels);
  std::vector<Word> owner, pick;
  std::array<std::array<uint8_t,cells>,8> class_bits{};
  std::vector<Sample> result=std::vector<Sample>(pixels);

  void build(const Frame& f,ThreadPool& pool,Result& c) {
    StripBuilder builder(pool);
    StripBuffer b;
    Overlay image;
    std::vector<Run> dense(c.fallback ? pixels : 0);
    for (Word k=0;k<8;++k) {
      check(f[k].width==int(width) && f[k].height==int(height),"unexpected viewport");
      builder.build(f[k],{},b);
      resolve(b,pool,image);
      if (c.fallback) c.overflows+=image.overflows;
      const size_t words=b.tiles.size()+b.commands.size()+b.data.size();
      c.fresh_segments+=b.stats.segments;
      c.fresh_words+=words;
      c.fresh_bytes+=4*(words+b.simple.size()+b.complex.size())+sizeof(Paint)*b.paints.size();
      const size_t resident=sizeof(b)+capacity(b.positions)+capacity(b.paints)+capacity(b.tiles)
          +capacity(b.commands)+capacity(b.data)+capacity(b.simple)+capacity(b.complex);
      c.fresh_peak=std::max(c.fresh_peak,resident+sizeof(image)+capacity(image.rgba)
          +capacity(image.alpha_at)+capacity(image.entity));
      for (Word id=0;id<cells;++id) {
        const auto* h=b.tiles.data()+4*(id/16);
        // The stock builder omits the entire header on an empty tile.
        class_bits[k][id]=h[1] ? uint8_t((h[3]>>(id%16))&1) : 2;
      }
      for (Word p=0;p<pixels;++p) {
        Raw record;
        for (Word i=0;i<4;++i) {
          record[i]=std::bit_cast<uint16_t>(_Float16(image.rgba[4*p+i]));
          record[i+4]=std::bit_cast<uint16_t>(_Float16(image.alpha_at[4*p+i]));
        }
        if (c.fallback) dense[p].add(k,record);
        raw[p][k]=record;
      }
      if (!k) {
        pick=image.entity;
        // Extra oracle only. Tag before filtering, so empty and
        // transparent draws still occupy their original ordinals.
        auto tagged=f[0];
        for (Word i=0;i<tagged.draws.size();++i) tagged.draws[i].entity=i+1;
        StripBuffer tags;
        StripBuilder{pool}.build(tagged,{},tags);
        Overlay ids;
        resolve(tags,pool,ids);
        owner=std::move(ids.entity);
      }
    }
    for (Word p=0;p<pixels;++p) {
      result[p]=reference(raw[p],p);
      if (!c.fallback) continue;
      const Sample s=dense[p].finish(p);
      const auto& ref=result[p];
      if (s.rgba!=ref.rgba || s.linear!=ref.linear || s.splits!=ref.splits) mismatch("ordinary",p,7);
    }
    if (c.fallback) c.scratch_bytes=c.fresh_peak+capacity(dense);
  }
};

// Receiver stores only output words and opening owner, never a Y5
// donor. Last opening halves are separate test evidence for skips.
struct Received { Word rgba, owner; };
struct Observer {
  const Truth& truth;
  std::vector<Received>& canvas;
  bool receive;
  size_t class_delta=0, checked=0, written=0;
  bool want_restore(Word) const { return true; }

  void classification(Word id,Word k,bool complex,bool promoted,Word roles) {
    const auto expected=truth.class_bits[k][id];
    if (expected!=2 && complex!=bool(expected)) mismatch("classification",index(id,0),k);
    if (!promoted || roles==255) return;
    const auto gap=std::countr_zero((~roles)&255u);
    for (Word i=0;i<16;++i) {
      const auto& data=truth.raw[index(id,i)];
      class_delta+=data[k]!=data[gap];
    }
  }
  void step(Word p,Word k,const Raw& got) {
    if (got!=truth.raw[p][k]) mismatch("packed",p,k);
    ++checked;
  }
  void pixel(Word p,Word tag,const Sample& s) {
    const auto& ref=truth.result[p];
    if (s.rgba!=ref.rgba || s.linear!=ref.linear || s.splits!=ref.splits) mismatch("fold",p,7);
    if (tag!=truth.owner[p]) mismatch("opening owner",p,0);
    if (receive) canvas[p]={s.rgba,tag};
    ++written;
  }
};

#include "motion_merge.inc"
#include "motion_undo.inc"
} // namespace shutter

class Witness {
  shutter::UndoTrial undo;
  std::vector<shutter::Received> canvas;
  std::vector<shutter::Raw> last;
  std::array<uint8_t,shutter::cells> prior{};
  bool valid=false;
 public:
  shutter::Result compare(const Frame& frame,const Exposure* e,render::tier0::ThreadPool& pool) {
    using namespace shutter;
    Result result;
    result.fallback=!e;
    Truth truth;
    truth.build(frame,pool,result);
    if (!e) {
      valid=false;
      undo.invalidate();
      result.emitted=cells;
      result.sites=8*pixels;
      result.wire_bytes=sizeof(Received)*pixels;
      result.receiver_bytes=capacity(canvas);
      for (Word p=0;p<pixels;++p) {
        const Word tag=truth.owner[p];
        if ((tag ? frame[0].draws.at(tag-1).entity : 0)!=truth.pick[p]) mismatch("ordinary pick",p,0);
      }
      return result;
    }
    check(e->cold || valid,"patch without receiver");
    check(e->current.size()==cells && e->previous.size()==cells,"bad role directory");
    check(e->labels.size()==frame[0].draws.size(),"opening label domain");
    canvas.resize(pixels);
    last.resize(pixels);
    Observer serial{truth,canvas,false}, shared{truth,canvas,true};
    result.serial=merge<1>(*e,serial);
    static_cast<Work&>(result)=merge<8>(*e,shared);
    check(result.sites==result.serial.sites && result.applications==result.serial.applications &&
          result.overflows==result.serial.overflows && result.emitted==result.serial.emitted &&
          result.reclassified==result.serial.reclassified,"serial/packet work mismatch");
    check(serial.checked==shared.checked && shared.checked==128*result.emitted &&
          serial.written==shared.written && shared.written==16*result.emitted,"incomplete verification");
    result.class_delta=shared.class_delta;
    // A label-only change is not free: send the entire ordinal map
    // even when every opening winner and colour is already resident.
    result.label_bytes=e->labels.size_bytes();
    result.wire_bytes=(sizeof(Word)+16*sizeof(Received))*result.emitted+result.label_bytes;
    result.receiver_bytes=capacity(canvas);
    undo.visit(*e,truth,canvas,result);
    // Local restoration replaces an all-static fold: the same packed
    // record for eight steps, one run termination, one picture.
    const auto& u=result.undo;
    const size_t local=16*u.restored;
    check(result.pictures==shared.written && result.raw_comparisons==7*shared.written &&
          result.closures>=result.pictures && result.closures<=shared.checked,
          "unaccounted output fold");
    check(u.pictures+local==result.pictures && u.held_reads+7*local==result.held_reads &&
          u.raw_comparisons+7*local==result.raw_comparisons && u.closures+local==result.closures &&
          u.applications<=result.applications,"unaccounted local restore");
    for (Word id=0;id<cells;++id) {
      if (!e->cold) check(e->previous[id]==prior[id],"incorrect old motion support");
      const bool skip=!e->cold && !e->current[id] && !e->previous[id];
      for (Word i=0;i<16;++i) {
        const Word p=index(id,i), tag=canvas[p].owner;
        if (skip) for (Word k=0;k<8;++k)
          if (truth.raw[p][k]!=last[p]) mismatch("unreported change",p,k);
        if (canvas[p].rgba!=truth.result[p].rgba || tag!=truth.owner[p]) mismatch("stale output",p,0);
        check(tag<=e->labels.size(),"bad owner");
        result.label_reads+=tag!=0;
        if ((tag ? e->labels[tag-1] : 0)!=truth.pick[p]) mismatch("live label",p,0);
        last[p]=truth.raw[p][0];
      }
      prior[id]=e->current[id]!=0;
    }
    valid=true;
    return result;
  }
};
} // namespace palladion::pq::motion
