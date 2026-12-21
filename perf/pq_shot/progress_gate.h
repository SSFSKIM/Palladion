#pragma once
// One independent pilot or residual SDK batch. No state crosses the
// publication boundary, even if the two streams happen to be equal.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <iterator>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>
#include "palladion/curve/scene_map.h"
#include "palladion/curve/stroke.h"
#include "palladion/render/tier0/strips.h"
#include "perf/c11/pq_incremental/n1/event_pose.h"
#if PQ_STROKE_REPLAY
#include "stroke_replay.h"
#endif

namespace palladion::pq::progress_gate {
using namespace render::tier0;

class Gate {
#if PQ_STROKE_REPLAY
  cubic::Tape tape;
#endif
  pqevent::Proof proof;
  std::array<uint32_t,16> starts{};
  size_t stored=0,runs=0;
  struct {
    size_t stored_draws=0,inputs=0,strokes=0,selected=0,inline_units=0;
    size_t controls=0,fallback=0,skip_stroke=0,skip_fill=0;
    size_t expanded=0,device_points=0,points=0; // charged by motion-decode
    size_t fetches=0,fetched=0,paths=0,desc=0,outline_bytes=0;
  } work;

  // Validated snapshots from holdout_slice, one immutable package,
  // resolver and view. Skip only equal *whole* consecutive steps. The
  // returning A in A,B,A must still be a new event, even if B is blank.
  void plan(const schema::FrameSnapshot& snap,const schema::OverlayStep* previous) {
    if (stored) throw std::logic_error("one stream per progress gate");
    const auto* steps=snap.overlay() ? snap.overlay()->steps() : nullptr;
    if (!steps || (steps->size()!=1 && steps->size()!=8 && steps->size()!=16))
      throw std::invalid_argument("invalid progress stream extent");
    stored=steps->size();
    for (uint32_t j=0;j<stored;++j) {
      const auto* step=steps->Get(j);
      if (!step) throw std::invalid_argument("absent progress step");
      const auto* draws=step->draws();
      const size_t n=draws ? draws->size() : 0;
      // Private five-pair envelope, not a renderer limit. Bound list
      // sizes and inline copies before entering the allocating bridge.
      if (n>4096) throw std::length_error("progress pose draw budget");
      work.stored_draws+=n;
      const auto* prior=j?steps->Get(j-1):previous;
      if (prior && proof.same(*prior,*step)) continue;
      starts[runs++]=j;
      work.inputs+=n;
      for (uint32_t i=0;i<n;++i) {
        if (auto p=draws->Get(i)->geometry_as_InlinePath()) {
          if (p->points()) work.inline_units+=p->points()->size();
          if (p->verbs()) work.inline_units+=p->verbs()->size();
          if (work.inline_units>(2u<<20)) throw std::length_error("progress inline budget");
        }
      }
    }
  }

  // Keep the entire closed draw on contact. The hull includes closing
  // chords, seam snaps and enclosing contours with no on-screen edge.
  // Entirely left of the screen all signed crossings of a closed fill
  // cancel; Hybrid64 reads integer winding on such gaps. Pad also for
  // float rounding and make_pieces' 0.01px contact extension.
  bool miss(const curve::Path& path,const curve::Affine& px,const curve::StrokeStyle* style) {
    auto retain=[&]{++work.fallback; return false;};
    if (path.points().empty()) return retain();
    double pad=1;
    if (style) {
      const auto& s=*style;
      const bool round=s.cap==curve::Cap::Round && s.join==curve::Join::Round;
      const bool miter=s.cap==curve::Cap::Butt && s.join==curve::Join::Miter &&
                       s.miter_limit>=1 && s.miter_limit<=10;
      if (!(round || miter) || !(s.width>0 && s.width<=256)) return retain();
      // Pinned stroke.cpp accepts a miter only when (1+dot)*L^2 >= 2,
      // so its tip is within radius*L; round sweeps stay within radius.
      pad+=0.5*double(s.width)*(miter ? double(s.miter_limit) : 1.0);
    }
    curve::Bounds b;
    for (auto p:path.points()) {
      const auto q=px.apply(p);
      ++work.controls;
      if (!(std::abs(q.x)+pad<=16384 && std::abs(q.y)+pad<=16384)) return retain();
      b.add(q.x,q.y);
      // Growing a box cannot restore disjointness. A hit is always
      // safe: the stock bridge will still process the entire draw.
      if (b.x1+pad>=0 && b.x0-pad<=1920 && b.y1+pad>=0 && b.y0-pad<=1080) return false;
    }
    return true;
  }
  bool drop_fill(const curve::Path& p,const curve::Affine& px) {
    const bool drop=miss(p,px,nullptr);
    work.skip_fill+=drop;
    return drop;
  }
  bool defer(size_t,size_t,const curve::Path& p,const curve::Affine& px,
             const curve::Affine&,const curve::StrokeStyle& style) {
    ++work.strokes;
    const bool drop=miss(p,px,&style);
    work.skip_stroke+=drop;
    return drop;
  }
  static size_t storage(const curve::Path& p) {
    return sizeof(p)+p.points().capacity()*sizeof(curve::Point)+p.verbs().capacity()*sizeof(curve::Verb);
  }
  // Actual output size is only known after each stock stroke. Refuse
  // before decoding another or allowing the strip builder to proceed.
  void charge(const curve::Path& path) {
    work.points+=path.points().size();
    work.outline_bytes+=storage(path);
    if (work.outline_bytes>(48u<<20)) throw std::length_error("progress outline budget");
  }
  void decode(const schema::FrameSnapshot&,int,int,const PathResource&,float,OverlayLists&);

 public:
  int index(size_t run) const {
    if (run>=runs) throw std::out_of_range("progress run");
    return int(starts[run]);
  }
  // Only consecutive groups of ONE stream may supply a predecessor.
  // It must remain live through this call; no pointer is retained.
  // An entirely held group emits no list and inherits the last program.
  void gather(const schema::FrameSnapshot& snap,const PathResource& fetch,OverlayLists& out,
              const schema::OverlayStep* previous=nullptr) {
    plan(snap,previous);
    decode(snap,1920,1080,[&](const auto& h) {
      const auto data=fetch(h);
      ++work.fetches;
      if (data.size()>(1u<<20)-work.fetched) throw std::length_error("progress resource budget");
      work.fetched+=data.size();
      return data;
    },kFlattenTolerance,out);
#if PQ_STROKE_REPLAY
    tape.release(work.expanded);
#endif
    work.desc=out.steps.capacity()*sizeof(DisplayList);
    for (const auto& list:out.steps) {
      work.selected+=list.draws.size();
      work.desc+=list.draws.capacity()*sizeof(Draw);
    }
    for (const auto& p:out.paths) work.paths+=storage(p);
    if (out.steps.size()!=runs || work.strokes!=work.expanded+work.skip_stroke ||
        work.inputs!=work.selected+work.skip_fill+work.skip_stroke)
      throw std::logic_error("progress gate accounting");
  }

  void report(int frame,const char* arm) const {
#if PQ_STROKE_REPLAY
    tape.report(frame,arm);
#endif
    const auto& w=work;
    // Proof operands are logical bytes, not cache traffic. lists_B
    // counts caller-owned capacities once; excludes allocator and
    // internal bridge/stroker scratch (see separate process peak).
    std::cout<<"progressGate frame="<<frame<<" arm="<<arm<<" stored="<<stored
             <<" repeats="<<stored-runs<<" runs="<<runs<<" pairs="<<proof.pairs
             <<" ordinal_tests="<<proof.ordinals<<" field_B="<<proof.fields
             <<" vector_B="<<proof.vectors<<" stored_draws="<<w.stored_draws
             <<" inputs="<<w.inputs<<" inline_units="<<w.inline_units
             <<" strokes="<<w.strokes<<" controls="<<w.controls<<" fallback="<<w.fallback
             <<" skipped_strokes="<<w.skip_stroke<<" skipped_fills="<<w.skip_fill
             <<" expanded="<<w.expanded<<" device_points="<<w.device_points
             <<" outline_points="<<w.points<<" selected="<<w.selected
             <<" fetches="<<w.fetches<<" fetched_B="<<w.fetched<<" gate_B="<<sizeof(*this)
             <<" descriptor_B="<<w.desc<<" paths_B="<<w.paths<<" of_which_outline_B="<<w.outline_bytes
             <<" lists_B="<<sizeof(OverlayLists)+w.desc+w.paths<<'\n';
  }
};

#if PQ_STROKE_REPLAY
#include "stroke-decode.inc"
#else
#include "progress-decode.inc"
#endif
} // namespace palladion::pq::progress_gate

namespace pqprogress {
using Gate=palladion::pq::progress_gate::Gate;
}
#include "progress_gate_test.h"
