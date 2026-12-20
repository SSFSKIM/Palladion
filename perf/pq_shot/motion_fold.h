// Private Hybrid64 motion witness. Only the oracle and ordinary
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
#include <iterator>
#include <ostream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace palladion::pq::motion {
namespace shutter {
using namespace render::tier0;
namespace fold=no_view_fold::detail;
using Raw=no_view_fold::Raw;
using Sample=no_view_fold::Sample;
using Background=no_view_fold::RGB;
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
  size_t proof_words=0, proof_tests=0, proof_builds=0, proof_rejects=0;
  size_t one_pose=0, one_cell=0, folds=0;
  size_t source_bytes() const {
    // Logical inputs: two contact bytes and two stream descriptors,
    // one header per unique cursor; ordinal, sample bits and Paint
    // only on a hit. This is not a claim about physical traffic.
    return (2+2*sizeof(Stream))*cell_reads+16*streams+8*scans+(8+sizeof(Paint))*hits+8*coverage+
           sizeof(Word)*(proof_words+2*proof_builds);
  }
};
struct Result : Work {
  Work serial;
#ifdef PLD_MOTION_1080
  Work interior;
  size_t spatial_payload=0, post_payload=0;
#endif
  bool fallback=false;
  size_t class_delta=0, fresh_segments=0, fresh_words=0, fresh_bytes=0, fresh_peak=0;
  size_t oracle_bytes=0, fresh_overflows=0;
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
#ifdef PLD_MOTION_1080
       <<" uniform_poses="<<c.interior.one_pose<<" uniform_cells="<<c.interior.one_cell
       <<" proof_words="<<c.interior.proof_words<<" proof_tests="<<c.interior.proof_tests
       <<" proof_builds="<<c.interior.proof_builds<<" proof_rejects="<<c.interior.proof_rejects
       <<" proof_input_B="<<sizeof(Word)*(c.interior.proof_words+2*c.interior.proof_builds)
       <<" spatial_sites="<<c.interior.sites<<" spatial_applications="<<c.interior.applications
       <<" spatial_folds="<<c.interior.folds<<" ordinary_folds="<<c.folds
       <<" spatial_reset_B="<<c.interior.resets<<" spatial_source_B="<<c.interior.source_bytes()
       <<" spatial_held_B="<<sizeof(Raw)*c.interior.held_reads
       <<" spatial_scratch_B="<<c.interior.scratch_bytes<<" spatial_payload_B="<<c.spatial_payload
       <<" post_equal_payload_B="<<c.post_payload
#else
       <<" undo_saved="<<c.undo.saved<<" undo_local="<<c.undo.restored<<" undo_debt="<<c.undo.debt
       <<" undo_live="<<c.undo.active<<" undo_sites="<<c.undo.sites<<" undo_source_B="<<c.undo.source
       <<" undo_payload_B="<<c.undo.wire<<" undo_sender_extra_B="<<c.undo.sender
       <<" undo_pending="<<c.undo.pending<<" debt_queries="<<c.undo.debt_queries
       <<" debt_updates="<<c.undo.debt_updates<<" undo_merge_tests="<<c.undo.merges
       <<" undo_applications="<<c.undo.applications<<" undo_held_read_B="<<sizeof(Raw)*c.undo.held_reads
       <<" undo_raw_compares="<<c.undo.raw_comparisons<<" undo_run_closures="<<c.undo.closures
       <<" undo_pictures="<<c.undo.pictures<<" undo_reset_B="<<c.undo.resets
       <<" undo_receiver_extra_B="<<c.undo.receiver<<" undo_map_IO_B="<<c.undo.map_io
       <<" undo_copy_IO_B="<<c.undo.copies<<" undo_growth_IO_B="<<c.undo.growth
#endif
       ;
  }
};

// Candidate run state. Splits on ANY of the eight packed components.
struct Run {
  Raw raw;
  no_view_fold::RGB closed;
  Word splits;
  void close(Word end,const Background& bg) {
    const auto begin=std::bit_width(splits|1u)-1;
    fold::emit(closed,raw,float(end-begin),bg);
  }
  void add(Word k,const Raw& next,const Background& bg) {
    if (!k) *this={next,{},0};
    else if (raw!=next) {
      close(k,bg);
      raw=next;
      splits|=1u<<k;
    }
  }
  Sample finish(Word p,const Background& bg,bool single=false) {
    if (single) {
      for (Word c=0;c<3;++c) closed[c]=fold::light(raw,c,bg[c],1.f);
    } else close(8,bg);
    no_view_fold::Traffic ignored;
    return fold::picture(closed,splits,ignored,p);
  }
};
static_assert(sizeof(Run)==32);

// Independently scan maximal runs of packed stock values. No shared
// state or inference from the candidate masks. Keep the exact ordered
// float additions of the uploaded backdrop for each maximal run.
using Samples=std::array<Raw,8>;
inline Sample reference(const Samples& data,Word p,const Background& bg,Word count=8) {
  no_view_fold::RGB linear{};
  Word splits=0;
  for (Word k=0;k<count;) {
    Word end=k+1;
    auto sum=bg;
    while (end<count && data[k]==data[end]) {
      for (Word c=0;c<3;++c) sum[c]+=bg[c];
      ++end;
    }
    if (end<count) splits|=1u<<end;
    const auto half=[&](Word c) { return float(std::bit_cast<_Float16>(data[k][c])); };
    const float n=float(end-k), a=half(3);
    for (Word c=0;c<3;++c) {
      const float b=sum[c]/n;
      const float light=a==1 ? fold::decode(half(c)) : a==0 ? b :
                         fold::decode(half(c)+(1-a)*fold::encode(b));
      linear[c]+=(n/float(count))*light;
    }
    k=end;
  }
  no_view_fold::Traffic ignored;
  return fold::picture(linear,splits,ignored,p);
}

inline size_t capacity(const auto& v) { return v.capacity()*sizeof(v.front()); }
struct Truth {
  std::vector<Samples> raw=std::vector<Samples>(pixels);
  std::vector<Word> owner, pick;
  std::vector<std::array<uint8_t,cells>> class_bits=std::vector<std::array<uint8_t,cells>>(8);
  std::vector<Sample> result=std::vector<Sample>(pixels);

  void build(const Frame& f,ThreadPool& pool,Result& c,const Background& bg,Word count) {
    StripBuilder builder(pool);
    StripBuffer b;
    Overlay image;
    std::vector<Run> dense(c.fallback ? pixels : 0);
    for (Word k=0;k<count;++k) {
      check(f[k].width==int(width) && f[k].height==int(height),"unexpected viewport");
      builder.build(f[k],{},b);
      resolve(b,pool,image);
      c.fresh_overflows+=image.overflows;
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
        if (c.fallback) dense[p].add(k,record,bg);
        raw[p][k]=record;
      }
      if (!k) {
        pick=image.entity;
        // Extra oracle only. Tag before filtering, so empty and
        // transparent draws still occupy their original ordinals.
        auto tagged=f[0];
        for (Word i=0;i<tagged.draws.size();++i) tagged.draws[i].entity=i+1;
        // Reuse the original storage after consuming every stock
        // output, to avoid a second simultaneous 1080p float plane.
        builder.build(tagged,{},b);
        resolve(b,pool,image);
        owner=image.entity;
      }
    }
    for (Word p=0;p<pixels;++p) {
      result[p]=reference(raw[p],p,bg,count);
      if (!c.fallback) continue;
      const Sample s=dense[p].finish(p,bg,count==1);
      const auto& ref=result[p];
      if (s.rgba!=ref.rgba || s.linear!=ref.linear || s.splits!=ref.splits) mismatch("ordinary",p,7);
    }
    if (c.fallback) c.scratch_bytes=c.fresh_peak+capacity(dense);
    c.oracle_bytes=capacity(raw)+capacity(owner)+capacity(pick)+capacity(class_bits)+capacity(result);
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
  Received first{};
  bool constant=false;
  size_t equal_cells=0;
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
    // Stronger wire-only control: inspect final words and owners
    // AFTER all ordinary work. Cannot inform candidate scheduling.
    if (!(written%16)) {
      first={s.rgba,tag};
      constant=true;
    } else constant&=s.rgba==first.rgba && tag==first.owner;
    if (written%16==15) equal_cells+=constant;
    if (receive) canvas[p]={s.rgba,tag};
    ++written;
  }
};

#include "motion_merge.inc"
#ifndef PLD_MOTION_1080
#include "motion_undo.inc"
#endif
} // namespace shutter

namespace {
// The generated scalar resolve and its packet merge are TU-local.
class Witness {
#ifndef PLD_MOTION_1080
  shutter::UndoTrial undo;
#endif
  shutter::Background previous_bg{};
  std::vector<shutter::Received> canvas;
  std::vector<shutter::Raw> last;
  std::vector<uint8_t> prior=std::vector<uint8_t>(shutter::cells);
  bool valid=false;
 public:
  shutter::Result compare(const Frame& frame,const Exposure* e,render::tier0::ThreadPool& pool,
                          const shutter::Background& bg={},bool collapsed=false) {
    using namespace shutter;
    Result result;
    result.fallback=!e;
    Truth truth;
    check(!collapsed || !e,"collapsed input was not routed to single-step resolve");
    truth.build(frame,pool,result,bg,collapsed ? 1 : 8);
    if (!e) {
      valid=false;
#ifndef PLD_MOTION_1080
      undo.invalidate();
#endif
      result.emitted=cells;
      result.sites=(collapsed ? 1 : 8)*pixels;
      result.wire_bytes=sizeof(Received)*pixels;
      result.receiver_bytes=capacity(canvas);
      result.oracle_bytes+=capacity(last)+capacity(prior);
      for (Word p=0;p<pixels;++p) {
        const Word tag=truth.owner[p];
        if ((tag ? frame[0].draws.at(tag-1).entity : 0)!=truth.pick[p]) mismatch("ordinary pick",p,0);
      }
      return result;
    }
    check(e->cold || (valid && bg==previous_bg),"patch without matching receiver");
    check(e->current.size()==cells && e->previous.size()==cells,"bad role directory");
    check(e->labels.size()==frame[0].draws.size(),"opening label domain");
    canvas.resize(pixels);
    last.resize(pixels);
    Observer serial{truth,canvas,false}, shared{truth,canvas,true};
    result.serial=merge<1>(*e,serial,bg);
    static_cast<Work&>(result)=merge<8>(*e,shared,bg);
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
    result.oracle_bytes+=capacity(last)+capacity(prior);
#ifdef PLD_MOTION_1080
    Observer spatial{truth,canvas,false};
    result.interior=merge<8,true>(*e,spatial,bg);
    const auto& t=result.interior;
    check(t.emitted==result.emitted && t.restored==result.restored && t.overflows==result.overflows &&
          t.reclassified==result.reclassified && t.hits==result.hits && t.coverage==result.coverage &&
          t.comparisons==result.comparisons && t.scans==result.scans,"spatial discovery mismatch");
    check(t.sites+15*t.one_pose==result.sites && t.applications<=result.applications &&
          t.folds+15*t.one_cell==result.folds,"spatial accounting");
    check(spatial.written==shared.written && spatial.checked==shared.checked &&
          spatial.equal_cells==shared.equal_cells && t.one_cell<=shared.equal_cells,"spatial expansion");
    if (e->cold) check(t.sites<result.sites && t.folds<result.folds,"no cold spatial sharing");
    // Constant-cell payloads replace sixteen words and owners by one
    // pair. Use one free bit in the cell index; receiver still expands.
    result.spatial_payload=result.wire_bytes-15*sizeof(Received)*t.one_cell;
    result.post_payload=result.wire_bytes-15*sizeof(Received)*shared.equal_cells;
#else
    check(bg==Background{},"reversible fixture requires black");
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
#endif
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
    previous_bg=bg;
    valid=true;
    return result;
  }
};
} // namespace
} // namespace palladion::pq::motion
