// Single-TU private producer. Serial, 1920x1080, stock Hybrid64/64.
// Input: validated immutable descriptions. No device or cross-job state.
#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "coverage.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/leaf4.h"

namespace palladion::pq::packet {
using namespace render::tier0;

// SHA-guarded extraction in targets.cmake. No change to coverage, winding,
// per-draw validation, row emission, or the final dense assembly.
struct LocalRows { struct Impl; };
#include "pq-rows.inc"

struct Work {
  bool hit=false, collision=false, fallback=false;
  size_t skipped=0, converted=0, points=0, segments=0, sweeps=0, reused_rows=0, row_bytes=0;
};

class Replay : private LocalRows::Impl {
  struct Saved {
    size_t rank;
    Paint value;
  };
  // rows[first,end) in the inherited builder own the reusable packets.
  // The remaining rows are overwritten on every successful hot request.
  int first=0, end=0;
  std::vector<scene::Bytes> prefix;
  std::vector<Saved> saved;
  size_t held_segments=0;
  StripBuilder fallback;

  bool eligible(const scene::FrameDescription& f, const scene::OverlayStep& step) const {
    if (step.header || step.draws.empty() || step.draws.size()>kMaxPaints ||
        f.view->frame_size!=scene::Vec2{1920,1080}) return false;
    for (auto d : step.draws)
      if (d->place!=scene::Place::Direct || d->stroke ||
          d->geometry.kind!=scene::GeometryRef::Kind::Generated || !d->geometry.path ||
          d->geometry.path->verbs.empty() || !(d->color[3]*d->opacity>0.f)) return false;
    return true;
  }

  bool matches(const scene::OverlayStep& step) const {
    if (saved.empty() || prefix.size()>step.draws.size()) return false;
    for (size_t i=0; i<prefix.size(); ++i) {
      uint8_t bytes[scene::kRecordMax];
      size_t n=scene::encode_draw2(*step.draws[i],bytes);
      if (n!=prefix[i].size() || std::memcmp(bytes,prefix[i].data(),n)) return false;
    }
    return true;
  }

  void seed(const scene::OverlayStep& step, const StripBuffer& out) {
    // Choose the last contiguous occupied component, not a known frame
    // or label range. A draw is bucketed through its entire row interval.
    end=int(row_items.size());
    while (end && row_items[end-1].empty()) --end;
    first=end;
    while (first && !row_items[first-1].empty()) --first;
    if (!end) return;
    for (size_t i=0; i<n_items; ++i) {
      const auto& item=items[i];
      if (item.row1<first) continue;
      if (item.row0<first || item.row1>=end) throw std::logic_error("split row component");
      saved.push_back({i,out.paints.at(i)});
      held_segments+=item.segs.size();
    }
    // This deliberately checks even intervening items outside the band:
    // a vacated or inserted paint could shift every subsequent rank.
    if (saved.empty()) throw std::logic_error("occupied band without a source");
    for (size_t i=0; i<=saved.back().rank; ++i)
      prefix.push_back(scene::draw2_encoding(*step.draws[i]));
  }

  OverlayLists convert(const scene::FrameDescription& f, const scene::OverlayStep& step,
                       const PathResource& resources) {
    std::vector<const scene::Draw2*> keep;
    keep.reserve(step.draws.size()-saved.size());
    size_t j=0;
    for (size_t i=0; i<step.draws.size(); ++i) {
      if (j<saved.size() && saved[j].rank==i) { ++j; continue; }
      const auto* draw=step.draws[i];
      keep.push_back(draw);
      if (draw->geometry.path) last.points+=draw->geometry.path->points.size();
    }
    last.converted+=keep.size();
    OverlayLists result;
    if (keep.empty()) {
      result.steps.push_back({1920,1080,{}});
      return result;
    }
    // One transient view for the standard bridge, as in consumer.h. Never
    // convert, stroke, or flatten a saved path to check its admission.
    auto current=std::make_shared<scene::OverlayStep>();
    current->draws=keep;
    current->header=step.header;
    scene::FrameDescription part;
    part.view=f.view;
    part.overlay.push_back(current);
    auto bytes=scene::to_snapshot(part);
    overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data()),1920,1080,
                  resources,kFlattenTolerance,result);
    return result;
  }

  void restore(const scene::OverlayStep& step, StripBuffer& o) {
    if (n_items+saved.size()!=step.draws.size()) throw std::logic_error("active rank mismatch");
    if (saved.empty()) return;
    // Reverse scatter leaves not-yet-consumed paints intact. Rewrite each
    // remaining Item's command rank before it enters process_row.
    o.paints.resize(step.draws.size());
    size_t j=saved.size(), k=n_items;
    for (size_t i=o.paints.size(); i--;) {
      if (j && saved[j-1].rank==i) {
        o.paints[i]=saved[--j].value;
        o.paints[i].entity=step.draws[i]->entity;
      } else {
        --k;
        o.paints[i]=o.paints[k];
        items[k].paint=uint32_t(i);
      }
    }
  }

  void assemble(StripBuffer& o) {
    const int nrows=HA/kTileRows;
    // Assembly assigns new absolute bases even to reused rows. Do not
    // copy those fields from a previous StripBuffer.
#include "pq-packet-assembly.inc"
    o.stats.segments+=held_segments;
  }

 public:
  Work last;
  explicit Replay(ThreadPool& workers) : LocalRows::Impl(workers), fallback(workers) {
    if (workers.size()!=1) throw std::invalid_argument("packet trial requires one worker");
    cfg={};
    set_pattern(standard_pattern());
    W=WA=1920;
    H=HA=1080;
    ww=64;
    rows.resize(HA/kTileRows);
    scratch.resize(1);
  }
  void reset() {
    first=end=0;
    prefix.clear();
    saved.clear();
    held_segments=0;
  }

  StripBuffer build(const scene::FrameDescription& f, size_t index, const PathResource& resources={}) {
    last={};
    if (!f.view || index>=f.overlay.size() || !f.overlay[index]) {
      reset();
      throw std::invalid_argument("missing overlay input");
    }
    const auto& step=*f.overlay[index];
    const auto cold=[&]() {
      reset();
      last.fallback=true;
      auto full=convert(f,step,resources);
      StripBuffer ref;
      fallback.build(full.steps.front(),{},ref);
      last.segments+=ref.stats.segments;
      return ref;
    };
    try {
      if (!eligible(f,step)) return cold();
      if (!matches(step)) reset();
      auto live=convert(f,step,resources);
      StripBuffer out;
      prepare(live.steps.front(),out);
      restore(step,out);
      flatten_all();
      for (size_t i=0; i<n_items; ++i) {
        last.segments+=items[i].segs.size();
        items[i].draw=nullptr;  // no later stage dereferences the list
      }
      bucket_all();
      for (int r=first; r<end; ++r) {
        if (!row_items[r].empty()) {
          // Even a non-emitting edge could change classification. No
          // cached row has been consumed yet. Pay both attempts.
          last.collision=true;
          return cold();
        }
      }
      out.width=W;
      out.height=H;
      out.wide_w=ww;
      out.tiles_x=WA/ww;
      out.tiles_y=HA/kTileRows;
      out.mode=cfg.mode;
      const auto& pattern=standard_pattern();
      out.positions=pattern.positions;
      for (int i=0; i<4; ++i) out.sample_bits|=uint32_t(pattern.bits[i])<<(8*i);
      for (int r=0; r<out.tiles_y; ++r) {
        if (first<=r && r<end) {
          ++last.reused_rows;
          last.row_bytes+=4*(rows[r].cmds.size()+rows[r].data.size())+
                          sizeof(RowOut::Entry)*rows[r].entries.size();
        } else {
          last.sweeps+=row_items[r].size();
          process_row(r,scratch.front(),rows[r]);
        }
      }
      assemble(out);
      last.hit=!saved.empty();
      last.skipped=saved.size();
      if (!last.hit) seed(step,out);
      return out;
    } catch (...) {
      for (auto& item:items) item.draw=nullptr;
      reset();
      throw;
    }
  }
};
}  // namespace palladion::pq::packet
