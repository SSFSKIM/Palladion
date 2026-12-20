// Private authored transfer. Bind to one immutable package/resolver and
// accept only its validated Worker frames (geometry hashes included).
// No Draw2, description, wire image or pointer identity survives a build.
#pragma once
#include "motion.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/leaf4.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace palladion::pq::motion {
class Projector {
  using Draw=scene::Draw2;
  using List=std::vector<const Draw*>;
  using Lists=std::array<List,steps>;
  using Expanded=render::tier0::OverlayLists;
  using U=uint32_t;
  struct Bank {
    scene::Vec2 frame_size;
    std::vector<uint8_t> key,moving;
    std::vector<U> start;
    Expanded stationary,active;
    Frame output;
  };
  render::tier0::PathResource paths;
  std::unique_ptr<Bank> bank;
  std::unique_ptr<Producer> strips;

  static size_t cap(const auto& v) { return v.capacity()*sizeof(v.front()); }
  static size_t payload(const Expanded& list) {
    size_t bytes=list.paths.size()*sizeof(curve::Path)+cap(list.steps);
    for (const auto& p:list.paths) bytes+=cap(p.points())+cap(p.verbs());
    for (const auto& s:list.steps) bytes+=cap(s.draws);
    return bytes;
  }
  // Canonical bytes exclude entity. For a view stroke, both the effective
  // width and the scene map used for coincidence must enter the comparison.
  size_t encode(const Draw& d,const scene::OverlayStep& step,uint8_t* dst) {
    const size_t size=d.place==scene::Place::InView ?
        scene::encode_draw2(scene::composed_draw(d,step.header).value(),dst) :
        scene::encode_draw2(d,dst);
    encoded+=size;
    return size;
  }

  bool classify(const scene::FrameDescription& f,const Lists& visible,Bank& b) {
    const auto n=visible[0].size();
    std::array<uint8_t,scene::kRecordMax> scratch;
    if (cold) {
      b.frame_size=f.view->frame_size;
      b.moving.resize(n);
      b.start.reserve(n+1);
      b.start.push_back(0);
    } else if (b.frame_size!=f.view->frame_size || n!=b.moving.size()) return false;
    // Cold: compare each effective ordinal across all instants. Hot:
    // recheck the static subset directly against the previous value.
    for (size_t i=0;i<n;++i) {
      if (cold) {
        const size_t len=encode(*visible[0][i],*f.overlay[0],scratch.data());
        b.key.insert(b.key.end(),scratch.begin(),scratch.begin()+len);
        b.start.push_back(U(b.key.size()));
      }
      if (b.moving[i]) continue;
      for (U k=cold ? 1 : 0;k<steps;++k) {
        const auto* d=visible[k][i];
        // This pointer shortcut is intra-description only. The same
        // draw under a different view header need not be the same path.
        if (k && d==visible[0][i] && d->place!=scene::Place::InView) {
          ++aliases;
          continue;
        }
        const size_t len=encode(*d,*f.overlay[k],scratch.data());
        compared+=len;
        if (len!=b.start[i+1]-b.start[i] ||
            std::memcmp(b.key.data()+b.start[i],scratch.data(),len)) {
          if (!cold) return false;
          b.moving[i]=1;
          break;
        }
      }
    }
    movers=std::count(b.moving.begin(),b.moving.end(),uint8_t{1});
    return movers && movers<=n/2;
  }

  // Feed the unmodified bridge the original records under the original
  // headers. Only the identity pass above used composed copies.
  bool expand(const scene::FrameDescription& f,const Lists& visible,Bank& b,bool mobile) {
    scene::FrameDescription part;
    part.view=f.view;
    Lists selected;
    const auto count=mobile ? movers : b.moving.size()-movers;
    const U poses=mobile ? steps : 1;
    size_t selected_strokes=0;
    for (U k=0;k<poses;++k) {
      selected[k].reserve(count);
      for (size_t i=0;i<b.moving.size();++i) if (b.moving[i]==mobile) {
        selected[k].push_back(visible[k][i]);
        selected_strokes+=visible[k][i]->stroke.has_value();
      }
      auto step=std::make_shared<scene::OverlayStep>();
      step->header=f.overlay[k]->header;
      step->draws=selected[k];
      part.overlay.push_back(std::move(step));
    }
    const auto data=scene::to_snapshot(part);
    wire+=data.size();
    const auto& snap=*flatbuffers::GetRoot<schema::FrameSnapshot>(data.data());
    if (snap.overlay()->steps()->size()!=poses) return false; // ordinary collapse
    auto& out=mobile ? b.active : b.stationary;
    size_t pointers=0;
    for (const auto& p:selected) pointers+=cap(p);
    peak_subset=std::max(peak_subset,pointers+cap(data));
    render::tier0::overlay_lists(snap,width,height,[&](const auto& h) {
      ++fetches;
      return paths(h);
    },render::tier0::kFlattenTolerance,out);
    strokes+=selected_strokes;
    if (out.steps.size()!=poses) return false;
    for (const auto& result:out.steps) {
      submitted+=result.draws.size();
      if (result.draws.size()!=count) return false;
    }
    return true;
  }

 public:
  explicit Projector(render::tier0::PathResource resolver):paths(std::move(resolver)) {}
  Projector(render::tier0::PathResource resolver,render::tier0::ThreadPool& pool,Producer::Repair policy)
      :paths(std::move(resolver)),strips(std::make_unique<Producer>(pool,policy)) {}
  const Producer& producer() const {
    if (!strips) throw std::logic_error("frame-only projection");
    return *strips;
  }
  bool cold=false;
  size_t wire=0,submitted=0,strokes=0,fetches=0,movers=0,encoded=0,compared=0,aliases=0;
  size_t signatures=0,stationary_bytes=0,active_bytes=0,frame_bytes=0;
  size_t peak_subset=0,subset_draw_bytes=0,visible_bytes=0,draw_copies=0,label_writes=0;

  bool build(const scene::FrameDescription& f) {
    if (strips) strips->retire_current();
    try {
      if (prepare(f)) return true;
    } catch (...) {
      if (strips) strips->reset();
      throw;
    }
    // An early refusal never presents the previous output as current.
    // A late refusal already dropped its state; keep that work charged.
    if (strips && strips->cost().route==Route::Unsupported) strips->reset();
    return false;
  }

 private:
  bool prepare(const scene::FrameDescription& f) {
    auto b=std::move(bank); // no stale borrow after rejection or throw
    cold=!b;
    wire=submitted=strokes=fetches=movers=encoded=compared=aliases=0;
    signatures=stationary_bytes=active_bytes=frame_bytes=0;
    peak_subset=subset_draw_bytes=visible_bytes=draw_copies=label_writes=0;
    if (!f.view || f.overlay.size()!=steps) return false;
    Lists visible;
    for (U k=0;k<steps;++k) {
      const auto& s=f.overlay[k];
      if (!s) return false;
      visible[k].reserve(s->draws.size());
      visible_bytes+=cap(visible[k]);
      for (const auto* d:s->draws) {
        if (!d || (d->place==scene::Place::InView && !s->header)) return false;
        if (scene::composed_shows(*d,s->header)) visible[k].push_back(d);
      }
      if (visible[k].empty() || visible[k].size()>render::tier0::kMaxPaints ||
          visible[k].size()!=visible[0].size()) return false;
    }
    if (cold) b=std::make_unique<Bank>();
    if (!classify(f,visible,*b)) return false;
    if (cold && !expand(f,visible,*b,false)) return false;
    if (!expand(f,visible,*b,true)) return false;

    if (strips) {
      // The selected lists are private copies, so tag them in place.
      // Preserve every opening entity, including unpainted slots.
      std::vector<U> labels;
      labels.reserve(b->moving.size());
      size_t fixed=0,active=0;
      for (U i=0;i<b->moving.size();++i) {
        labels.push_back(visible[0][i]->entity);
        if (b->moving[i]) {
          for (auto& list:b->active.steps) list.draws[active].entity=i+1;
          ++active;
        } else if (cold) b->stationary.steps[0].draws[fixed++].entity=i+1;
      }
      label_writes=submitted+labels.size();
      for (auto& list:visible) List().swap(list);
      // These paths and subset lists are temporary, never donor state.
      // Only OnDemand's key owns any geometry needed for future repairs.
      stationary_bytes=payload(b->stationary);
      active_bytes=payload(b->active);
      signatures=cap(b->start)+cap(b->key)+cap(b->moving);
      if (!strips->selected(cold ? &b->stationary.steps[0] : nullptr,b->active.steps,
                            b->moving,std::move(labels))) return false;
      b->stationary={};
      b->active={};
      bank=std::move(b);
      return true;
    }

    for (U k=0;k<steps;++k) {
      auto& out=b->output[k];
      out.width=width;
      out.height=height;
      out.draws.resize(b->moving.size());
      size_t a=0,z=0;
      for (size_t i=0;i<b->moving.size();++i) {
        auto& d=out.draws[i];
        if (b->moving[i]) {
          d=b->active.steps[k].draws[a++];
          ++draw_copies;
        } else if (cold) {
          d=b->stationary.steps[0].draws[z++];
          ++draw_copies;
        }
        if (d.entity!=visible[k][i]->entity) {
          d.entity=visible[k][i]->entity;
          ++label_writes;
        }
      }
      frame_bytes+=cap(out.draws);
    }
    // The DisplayLists refer only to paths owned by the two deques.
    // The downstream strip producer is independent and charged separately.
    auto discard=[&](Expanded& lists) {
      subset_draw_bytes+=cap(lists.steps);
      for (const auto& list:lists.steps) subset_draw_bytes+=cap(list.draws);
      std::vector<render::tier0::DisplayList>().swap(lists.steps);
    };
    discard(b->stationary);
    discard(b->active);
    signatures=cap(b->start)+cap(b->key)+cap(b->moving);
    stationary_bytes=payload(b->stationary);
    active_bytes=payload(b->active);
    bank=std::move(b);
    return true;
  }
 public:
  const Frame& frame() const {
    if (!bank || strips) throw std::logic_error("no projected frame");
    return bank->output;
  }
  const render::tier0::DisplayList& operator[](size_t k) const { return frame().at(k); }
};
} // namespace palladion::pq::motion
