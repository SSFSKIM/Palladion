// Test-only, ad9c1ae47. Serial, 1920x1080, eight ordered instants,
// no scene port, fixed black background. No reuse across mixed poses.
#pragma once
#include "gather.h"
#include <cpp/render/regions/tests/no_view_fold.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <ostream>
#include <stdexcept>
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
  size_t calls=0, nominations=0, nominated_union=0, changes=0, changed_union=0;
  size_t sent=0, pixels=0, history_bytes=0, loads=0, resolver_bytes=0, scratch_bytes=0;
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
  Overlay image;
  opening::Page base;
  std::array<Run,32> runs;
  Picture out; // include linear words and split diagnostics in peak

  size_t capacity() const {
    return sizeof(float)*(image.rgba.capacity()+image.alpha_at.capacity())+
           sizeof(U)*image.entity.capacity();
  }

  // The same SHA-guarded mirror and addressing as Probe. Its zero
  // fill is real work even for a single nominated lane. Do not call
  // it at all when the step has no nominations.
  void resolve(retained::View v,ThreadPool& pool,U id,U lanes) {
    v.pages={&id,1};
    v.lanes={&lanes,1};
    v.width=v.wide_w=8;
    v.height=4;
    v.tiles_x=v.tiles_y=1;
    retained::resolve(v,pool,image);
  }

  Raw packed(U lane) const {
    Raw raw;
    for (U c=0;c<4;++c) {
      raw[c]=std::bit_cast<uint16_t>(_Float16(image.rgba[4*lane+c]));
      raw[c+4]=std::bit_cast<uint16_t>(_Float16(image.alpha_at[4*lane+c]));
    }
    return raw;
  }
};

// Precondition: one successful Gather::build, consumed once, in order.
// On bypass the caller revokes history; on error discard the submission.
// The observer only verifies or consumes ordered output, never provides data.
template<class Observer>
Counts replay(const opening::Gather& g,ThreadPool& pool,History& history,Observer& observer) {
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
  no_view_fold::Traffic traffic;
  size_t j=0;
  for (U t=0;t<headers;++t) {
    const U address=opening.address[t], support=address&255u;
    require((address>>8)==j,"page order");
    for (U pages=support;pages;pages&=pages-1,++j) {
      const U b=std::countr_zero(pages), id=8*t+b;
      const auto& opening_page=opening.raw.at(j);
      const auto& steps=masks[j];
      U any=0;
      for (auto lanes:steps) any|=lanes;
      r.nominated_union+=std::popcount(any);
      // One read per nominated lane across all seven comparisons.
      for (U m=any;m;m&=m-1) {
        const U i=std::countr_zero(m);
        scratch.base[i]=opening_page[i];
        ++r.loads;
        scratch.runs[i]={scratch.base[i],{},0};
      }
      U previous=0, later=0;
      for (U k=1;k<8;++k) {
        const U lanes=steps[k-1];
        if (lanes) {
          scratch.resolve(g.view(k),pool,id,lanes);
          ++r.calls;
          r.nominations+=std::popcount(lanes);
          r.resolver_bytes=std::max(r.resolver_bytes,scratch.capacity());
        }
        U changed=0;
        // A hole following a deviation closes it at THIS step. All
        // other inherited lanes can wait until the next real split.
        for (U m=lanes|previous;m;m&=m-1) {
          const U i=std::countr_zero(m), bit=1u<<i;
          const auto& base=scratch.base[i];
          const Raw next=(lanes&bit) ? scratch.packed(i) : base;
          if (next!=base) changed|=bit;
          auto& run=scratch.runs[i];
          if (run.raw==next) continue;
          run.close(k);
          run.raw=next;
          run.splits|=1u<<k;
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
      history.later[j]=later;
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
    }
  }
  require(j==opening.raw.size() && traffic.pictures==r.pixels,"output coverage");
  // Working data, not process RSS: include the mirror's per-worker
  // overflow counters. Exclude allocator, thread/stack and oracle.
  r.scratch_bytes=sizeof(Scratch)+r.resolver_bytes+
                  (r.calls ? sizeof(uint64_t)*size_t(pool.size()) : 0);
  history.valid=true;
  return r;
}

inline void report(std::ostream& out,const opening::Gather& g,const Counts& r) {
  const auto& c=g.cost();
  const size_t replay_bytes=c.temporary_bytes+r.scratch_bytes;
  const size_t peak=std::max(c.setup_bytes,replay_bytes);
  out<<" partial="<<r.partial<<" calls="<<r.calls<<" nominations="<<r.nominations
     <<" nominated_union="<<r.nominated_union<<" changed="<<r.changes
     <<" changed_union="<<r.changed_union<<" opening_read_B="<<r.loads*sizeof(Raw)
     <<" pages="<<r.sent<<" wire_B="<<headers+4*(r.pixels+(r.partial ? r.sent : 0))
     <<" palette_B="<<c.palette_bytes<<" masks_B="<<c.mask_bytes<<" staged_B="<<c.staged_bytes
     <<" clear_B="<<32*r.calls*pixel_bytes<<" raster_write_B="<<r.nominations*pixel_bytes
     <<" pack_read_B="<<r.nominations*8*sizeof(float)
     <<" program_B="<<c.program_bytes<<" anchor_B="<<c.anchor_bytes<<" history_B="<<r.history_bytes
     <<" retained_B="<<c.retained_bytes+r.history_bytes
     <<" resolver_B="<<r.resolver_bytes<<" scratch_B="<<r.scratch_bytes
     <<" adapter_B="<<c.temporary_bytes<<" replay_B="<<replay_bytes<<" setup_est_B="<<c.setup_bytes
     <<" temp_est_B="<<peak<<" total_est_B="<<c.retained_bytes+r.history_bytes+peak<<'\n';
}
} // namespace palladion::pq::group
