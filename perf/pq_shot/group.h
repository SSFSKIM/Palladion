// Test-only, f73ceabd4. Serial, 1920x1080, eight ordered instants,
// no scene port, fixed black background. No reuse across mixed poses.
#pragma once
#include "gather.h"
#include <cpp/render/regions/tests/no_view_fold.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <ostream>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace palladion::pq::group {
using render::tier0::Overlay;
using render::tier0::ThreadPool;
using U=std::uint32_t;
using Raw=opening::Record;
namespace fold=no_view_fold::detail;
constexpr size_t headers=30*270;
constexpr size_t pixel_bytes=8*sizeof(float)+sizeof(U);

inline void require(bool ok,const char* message) {
  if (!ok) throw std::logic_error(message);
}

struct History {
  std::vector<U> later; // previous exact later OR, not what was sent
  bool valid=false;
};

struct Counts {
  bool partial=false;
  size_t prefix_sites=0, prefix_compares=0;
  size_t calls=0, nominations=0, nominated_union=0, changes=0, changed_union=0;
  size_t sent=0, pixels=0, history_bytes=0, loads=0, resolver_bytes=0, scratch_bytes=0;
  size_t overlay_calls=0, clear_bytes=0, store_bytes=0, read_bytes=0;
  size_t scalar_calls=0, simple_calls=0, tile_reads=0, commands=0, coverage_pairs=0, paints=0;
  size_t paint_color_flags=0, run_writes=0, overflows=0, view_binds=0;
  struct Packet {
    size_t attempts=0, fallback=0, posts=0, max_posts=0, column_updates=0;
    size_t binds=0, uses=0, decode_lanes=0, visits=0;
    size_t mask_pairs=0, mask_uses=0, holes=0;
    size_t slot_reads=0, slot_uses=0, row_checks=0, slot_bytes=0, row_tests=0;
  } packet;
};

// A split at k starts a new run there. No adjacent change => start 0.
// Keep all eight halves (point-only changes also split runs).
struct Run {
  Raw raw;
  no_view_fold::RGB closed;
  U splits;
  void close(U end) {
    const U begin=std::bit_width(splits|1u)-1;
    fold::emit(closed,raw,float(end-begin),{});
  }
};
static_assert(sizeof(Run)==32 && sizeof(Raw)==16);
using Picture=std::array<no_view_fold::Sample,32>;

struct Scratch {
  opening::Page base;
  std::array<Run,32> runs;
  Picture out; // include linear words and split diagnostics in peak
};

// Original 690ac32b2 control. Counters below charge logical activity
// of the three intermediate planes, not the stock pixel's local state.
struct OverlayPages {
  Overlay image;

  size_t capacity() const {
    return sizeof(float)*(image.rgba.capacity()+image.alpha_at.capacity())+
           sizeof(U)*image.entity.capacity();
  }

  // The same SHA-guarded mirror and addressing as Probe. Its zero
  // fill is real work even for a single nominated lane. Do not call
  // it at all when the step has no nominations.
  void begin(retained::View v,ThreadPool& pool,U id,U lanes,Counts& r) {
    v.pages={&id,1};
    v.lanes={&lanes,1};
    v.width=v.wide_w=8;
    v.height=4;
    v.tiles_x=v.tiles_y=1;
    retained::resolve(v,pool,image);
    ++r.overlay_calls;
    r.clear_bytes+=32*pixel_bytes;
    r.store_bytes+=std::popcount(lanes)*pixel_bytes;
    r.resolver_bytes=std::max(r.resolver_bytes,capacity());
    r.overflows+=image.overflows;
  }

  Raw packed(const retained::View&,U lane,Counts& r) const {
    r.read_bytes+=8*sizeof(float);
    Raw raw;
    for (U c=0;c<4;++c) {
      raw[c]=std::bit_cast<uint16_t>(_Float16(image.rgba[4*lane+c]));
      raw[c+4]=std::bit_cast<uint16_t>(_Float16(image.alpha_at[4*lane+c]));
    }
    return raw;
  }
};

namespace scalar {
using namespace render::tier0;
#include "pq-group-state.inc"

// Charge the source words used by a command that hits the pixel:
// color + flags for simple, fixed + alpha + flags for complex.
// No assumed cache lines, repeated operands, entity or remap bytes.
template<class View>
const Paint& lookup(const View& fb,U rank,U op,bool simple,Counts& r) {
  ++r.paints;
  r.paint_color_flags+=simple ? 20 : 24;
  r.coverage_pairs+=(op==kOpAlpha || op==kOpMask);
  if constexpr (requires { fb.paint(rank); }) return fb.paint(rank);
  else return fb.paints[rank];
}

// No float plane, zero-fill pass, worker job or result buffer. All
// seven poses share the same immutable program and header. The paint
// view, in contrast, is borrowed only within this single page-step.
struct DirectLanes {
  U page=UINT32_MAX, first=0, count=0, dbase=0, complex4=0, label=0;
  int sb[4];

  void begin(const retained::View& v,ThreadPool&,U id,U,Counts& r) {
    if (id==page) return;
    ++r.tile_reads;
    page=id;
    const auto* tw=v.tiles.data()+kTileWords*(id/8);
    first=tw[0]; count=tw[1]; dbase=tw[2]; complex4=tw[3];
    for (U i=0;i<4;++i) sb[i]=int((v.sample_bits>>(8*i))&255);
  }

  Raw packed(const retained::View& fb,U lane,Counts& r) {
    ++r.scalar_calls;
    r.commands+=count;
    const int lx=int((page%8)*8+lane%8), ly=int(lane/8);
    Pixel s;
#include "pq-group-pixel.inc"
    r.simple_calls+=simple;
    label=s.entity;
    r.overflows+=s.overflows;
    Raw raw;
    for (U c=0;c<4;++c) {
      raw[c]=std::bit_cast<uint16_t>(_Float16(acc[c]));
      raw[c+4]=std::bit_cast<uint16_t>(_Float16(1.f-s.t[c]));
    }
    return raw;
  }
  U entity() const { return label; } // diagnostic only; picks still come from opening
};

// Stock reset() explicitly zeros these three arrays even for simple
// pixels. Local work, not bytes crossing the raster/pack boundary.
constexpr size_t zero_arrays=sizeof(Pixel::fm)+sizeof(Pixel::fc)+sizeof(Pixel::sc);
#include "group_packet.inc"
} // namespace scalar
using scalar::DirectLanes;
using scalar::Temporal;
using scalar::Ordinal;

// Precondition: one successful Gather::build, consumed once, in order.
// On bypass the caller revokes history; on error discard the submission.
// The observer only verifies or consumes ordered output, never provides data.
template<class Raster=Temporal,class Observer>
Counts replay(const opening::Gather& g,ThreadPool& pool,History& history,Observer& observer,
              const retained::View* prefix=nullptr) {
  require(g.tail_only()==bool(prefix),"missing or unexpected k0");
  require(!prefix || (g.seed() && prefix->columns.size()==headers),"invalid k0 epoch");
  Counts r;
  r.partial=std::exchange(history.valid,false) && !g.seed();
  const auto& opening=g.opening();
  const auto masks=g.masks();
  require(opening.address.size()==headers && masks.size()==opening.raw.size(),"support");
  if (r.partial) {
    require(g.edits().size()==masks.size() && history.later.size()==masks.size(),"missing opening edits");
  } else {
    history.later.resize(masks.size());
  }
  r.history_bytes=sizeof(History)+history.later.capacity()*sizeof(U);
  Scratch scratch;
  constexpr bool packet=std::is_same_v<Raster,Temporal> || std::is_same_v<Raster,Ordinal>;
  Raster raster=[&]() -> Raster {
    if constexpr (packet) {
      r.view_binds=7;
      r.packet.slot_bytes=Raster::limit*sizeof(typename Raster::Post);
      if constexpr (std::is_same_v<Raster,Ordinal> && Ordinal::supports_offsets) r.packet.row_tests=49;
      return Raster(g);
    }
    else return {};
  }();
  DirectLanes first;
  no_view_fold::Traffic traffic;
  size_t j=0;
  for (U t=0;t<headers;++t) {
    const U address=opening.address[t], support=address&255u;
    require((address>>8)==j,"page order");
    const U initial=prefix ? prefix->columns[t] : 0;
    for (U pages=support|initial;pages;pages&=pages-1) {
      const U b=std::countr_zero(pages), id=8*t+b;
      const bool in_first=initial&(1u<<b);
      const bool in_base=support&(1u<<b);
      if (in_first) {
        first.begin(*prefix,pool,id,UINT32_MAX,r);
        r.prefix_sites+=32;
      }
      // Prefix-only pages consume no compact base ordinal. The rest
      // of their shutter sees transparent black, not a held opening.
      static constexpr opening::Page empty{};
      const auto& opening_page=in_base ? opening.raw.at(j) : empty;
      const auto steps=in_base ? masks[j] : opening::Gather::Masks{};
      U any=0;
      for (auto lanes:steps) any|=lanes;
      r.nominated_union+=std::popcount(any);
      // A mixed exposure always scatters the union in full. k1 is
      // its own reference, so initialize that transition exactly once.
      const U nominated=any;
      if (prefix) {
        require(!steps[0],"k1 differs from its own anchor");
        r.prefix_compares+=32;
        any=UINT32_MAX;
      }
      for (U m=any;m;m&=m-1) {
        const U i=std::countr_zero(m);
        scratch.base[i]=opening_page[i];
        r.loads+=in_base;
        auto& run=scratch.runs[i];
        run={prefix ? (in_first ? first.packed(*prefix,i,r) : Raw{}) : scratch.base[i],{},0};
        if (prefix && run.raw!=scratch.base[i]) {
          run.close(1);
          run.raw=scratch.base[i];
          run.splits=2;
          ++r.run_writes;
        }
      }
      U previous=0, later=0;
      bool handled=false;
      if constexpr (packet) {
        // One ordered stream per nominated lane, not seven page buffers.
        // Observer diagnostics follow this order; the colour sink only
        // consumes page() and never sees a partial submission.
        handled=raster.render(id,steps,nominated,r,[&](U i,U k,const Raw* value,U) {
          const Raw& next=value ? *value : scratch.base[i];
          if constexpr (requires { observer.lane(j,k,i,next); }) observer.lane(j,k,i,next);
          if (next!=scratch.base[i]) {
            later|=1u<<i;
            ++r.changes;
          }
          auto& run=scratch.runs[i];
          if (run.raw==next) return;
          run.close(k);
          run.raw=next;
          ++r.run_writes;
          run.splits|=1u<<k;
        });
      }
      if (!handled) for (U k=1;k<8;++k) {
        const U lanes=steps[k-1];
        U changed=0;
        auto append=[&](U i,const Raw& next) {
          if (next!=scratch.base[i]) changed|=1u<<i;
          auto& run=scratch.runs[i];
          if (run.raw==next) return;
          run.close(k);
          run.raw=next;
          ++r.run_writes;
          run.splits|=1u<<k;
        };
        if (lanes) {
          const auto v=g.view(k);
          ++r.view_binds;
          raster.begin(v,pool,id,lanes,r);
          ++r.calls;
          r.nominations+=std::popcount(lanes);
          for (U m=lanes;m;m&=m-1) {
            const U i=std::countr_zero(m);
            append(i,raster.packed(v,i,r));
          }
        }
        // A hole following a deviation closes it at THIS step. All
        // other inherited lanes can wait until the next real split.
        for (U m=previous&~lanes;m;m&=m-1) {
          const U i=std::countr_zero(m);
          append(i,scratch.base[i]);
        }
        r.changes+=std::popcount(changed);
        later|=changed;
        previous=changed;
        observer.step(j,k,changed,scratch.runs);
      }
      r.changed_union+=std::popcount(later);
      // Restore previous-only lanes from the current opening. History
      // tracks this exposure, not accumulated or already delivered dirt.
      const U send=r.partial ? history.later[j]|g.edits()[j]|later : UINT32_MAX;
      if (in_base) history.later[j]=later;
      if (send) {
        ++r.sent;
        r.pixels+=std::popcount(send);
        for (U m=send;m;m&=m-1) {
          const U i=std::countr_zero(m);
          auto& run=scratch.runs[i];
          if (!(any&(1u<<i))) {
            run={opening_page[i],{},0};
            ++r.loads;
          }
          run.close(8);
          scratch.out[i]=fold::picture(run.closed,run.splits,traffic,32*id+i);
        }
      }
      observer.page(j,id,later,send,scratch.out);
      j+=in_base;
    }
  }
  require(j==opening.raw.size() && traffic.pictures==r.pixels,"output coverage");
  // Working data, not process RSS: include the mirror's per-worker
  // overflow counters. Exclude allocator, thread/stack and oracle.
  r.scratch_bytes=sizeof(Scratch)+sizeof(Raster)+(prefix ? sizeof(first) : 0)+sizeof(opening::Gather::Masks)+r.resolver_bytes+
                  (r.overlay_calls ? sizeof(uint64_t)*size_t(pool.size()) : 0);
  // Charge the entire bank even when a lane uses fewer than seven
  // poses. Slots and borrowed views are already inside sizeof(Raster).
  if constexpr (packet)
    r.scratch_bytes+=7*sizeof(scalar::Pixel)+8*sizeof(U)+4*sizeof(int)+2*sizeof(U);
  history.valid=!prefix;
  return r;
}

inline size_t stage_peak(const auto& cost) {
  if constexpr (requires { cost.stage_peak_bytes; }) return cost.stage_peak_bytes;
  else return cost.temporary_bytes;
}

inline void lookup_cost(std::ostream& out,const auto& c,const Counts& r) {
  if constexpr (requires { c.schedule_bytes; c.nomination_bytes; c.base_bytes; c.lookup_bytes; })
    out<<" lookup_operands_B="<<c.schedule_bytes+c.nomination_bytes+
        c.base_bytes*r.view_binds+c.lookup_bytes*r.paints+sizeof(uint16_t)*r.packet.slot_reads;
}

inline void report(std::ostream& out,const opening::Gather& g,const Counts& r) {
  const auto& c=g.cost();
  const size_t replay_bytes=c.temporary_bytes+r.scratch_bytes;
  const size_t peak=std::max({c.setup_bytes,stage_peak(c),replay_bytes});
  const auto& p=r.packet;
  // Count logical local staging explicitly, not as new source reads.
  // Columns: eight zero words per attempt, one RMW per span column,
  // one read per nominated spatial lane. Include rejected prefixes.
  const size_t list_io=sizeof(U)*(8*p.attempts+2*p.column_updates+p.decode_lanes);
  const size_t post_io=8*(p.posts+p.visits);
  const size_t ptr_io=p.binds ? sizeof(const render::tier0::Paint*)*(p.binds+p.uses) : 0;
  // One local MASK pair write, one decode and one pair per complex
  // application. Count distinct words per use, not repeated operands.
  const size_t pair_io=8*(2*p.mask_pairs+p.mask_uses);
  lookup_cost(out,c,r);
  out<<" partial="<<r.partial<<" calls="<<r.calls<<" nominations="<<r.nominations
     <<" nominated_union="<<r.nominated_union<<" changed="<<r.changes
     <<" changed_union="<<r.changed_union<<" opening_read_B="<<r.loads*sizeof(Raw)
     <<" pages="<<r.sent<<" wire_B="<<headers+4*(r.pixels+(r.partial ? r.sent : 0))
     <<" palette_B="<<c.palette_bytes<<" masks_B="<<c.mask_bytes<<" staged_B="<<c.staged_bytes
     <<" overlay_calls="<<r.overlay_calls<<" clear_B="<<r.clear_bytes
     <<" raster_write_B="<<r.store_bytes<<" pack_read_B="<<r.read_bytes
     <<" scalar_calls="<<r.scalar_calls<<" simple_calls="<<r.simple_calls
     <<" header_B="<<16*r.tile_reads
     <<" commands_B="<<8*r.commands<<" coverage_B="<<8*r.coverage_pairs
     <<" paint_refs="<<r.paints<<" paint_color_flags_B="<<r.paint_color_flags
     <<" packets="<<p.attempts<<" fallback="<<p.fallback<<" posts="<<p.posts
     <<" max_posts="<<p.max_posts<<" decode_lanes="<<p.decode_lanes<<" visits="<<p.visits
     <<" view_binds="<<r.view_binds<<" bindings="<<p.binds<<" applications="<<p.uses
     <<" row_tests="<<p.row_tests<<" row_mask_reads="<<p.row_checks
     <<" slot_reads="<<p.slot_reads<<" slot_uses="<<p.slot_uses
     <<" packet_holes="<<p.holes<<" role_tests="<<7*(p.posts+p.decode_lanes)
     <<" local_list_IO_B="<<list_io<<" local_post_IO_B="<<post_io<<" local_ptr_IO_B="<<ptr_io
     <<" local_mask_IO_B="<<pair_io<<" packet_local_IO_B="<<list_io+post_io+ptr_io+pair_io+p.row_checks
     <<" packet_state_B="<<7*sizeof(scalar::Pixel)<<" packet_views_B="<<sizeof(Temporal::Views)
     <<" packet_slots_B="<<p.slot_bytes
     <<" local_zero_arrays_B="<<scalar::zero_arrays*r.scalar_calls
     <<" local_raw_B="<<sizeof(Raw)*r.scalar_calls<<" overflows="<<r.overflows
     <<" raw_transition_write_B="<<sizeof(Raw)*r.run_writes
     <<" program_B="<<c.program_bytes<<" anchor_B="<<c.anchor_bytes<<" history_B="<<r.history_bytes
     <<" retained_B="<<c.retained_bytes+r.history_bytes
     <<" resolver_B="<<r.resolver_bytes<<" scratch_B="<<r.scratch_bytes
     <<" adapter_B="<<c.temporary_bytes<<" replay_B="<<replay_bytes<<" setup_est_B="<<c.setup_bytes
     <<" stage_peak_B="<<stage_peak(c)
     <<" temp_est_B="<<peak<<" total_est_B="<<c.retained_bytes+r.history_bytes+peak<<'\n';
}
} // namespace palladion::pq::group
