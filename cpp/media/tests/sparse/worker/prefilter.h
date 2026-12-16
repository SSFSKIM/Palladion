// Experimental stage before overlay_lists. A retained object owns its
// expanded paths; a transient candidate may borrow only from that one object.
#pragma once
#include <memory>
#include <unordered_map>
#include "palladion/render/tier0/overlay.h"
#include "plan.h"

namespace palladion::direct_rows {
struct Expanded {
  std::vector<uint8_t> source;
  OverlayLists lists;
  Frame frame;
  size_t reused{}, stroke_count{}, strokes_reused{}, copied{};
  size_t gathered_bytes{}, comparisons{};
  std::vector<unsigned> borrow;

  const schema::FrameSnapshot& snapshot() const {
    return *flatbuffers::GetRoot<schema::FrameSnapshot>(source.data());
  }

  template<class T> static bool same(const T* a, const T* b) {
    return a == b || (a && b && !std::memcmp(a,b,sizeof(T)));
  }
  template<class V> static bool equal_array(const V* a, const V* b, size_t stride) {
    return a == b || (a && b && a->size() == b->size() &&
                      !std::memcmp(a->Data(), b->Data(), stride*a->size()));
  }

  // Reuse the local path of a fill, but only the device outline of a
  // stroke. Coincident endpoint welding also depends on the scene map.
  static bool compatible(const schema::Draw2D& a, const schema::Draw2D& b) {
    static_assert(schema::Geometry2D::MAX == schema::Geometry2D::InlinePath);
    static_assert(schema::Paint2D::MAX == schema::Paint2D::SolidPaint);
    if (a.geometry_type() != b.geometry_type() || !!a.stroke() != !!b.stroke()) return false;
    if (auto x = a.stroke()) {
      auto y = b.stroke();
      if (!same(a.transform(),b.transform()) || !same(a.scene_map(),b.scene_map()) ||
          x->width() != y->width() || x->miter_limit() != y->miter_limit() ||
          x->cap() != y->cap() || x->join() != y->join()) return false;
    }
    // Verified package resource identity, not an entity or a draw key.
    if (auto x = a.geometry_as_PathGeometry())
      return same(x->path(), b.geometry_as_PathGeometry()->path());
    auto x = a.geometry_as_InlinePath(), y = b.geometry_as_InlinePath();
    return x && y && equal_array(x->verbs(),y->verbs(),1) &&
           equal_array(x->points(),y->points(),sizeof(schema::Vec2f));
  }

  static Draw bind(const curve::Path* path, const schema::Draw2D& d, const Affine& view) {
    // Same operations and rounding as stock overlay.cpp, no contraction.
    Draw out;
    out.path = path;
    out.entity = d.entity();
    const auto& c = *d.paint_as_SolidPaint()->color();
    float a = c.w()*d.opacity();
    out.color = {c.x()*a,c.y()*a,c.z()*a,a};
    if (!d.stroke()) {
      const auto& m = *d.transform()->m();
      out.transform = view*Affine{m.Get(0),m.Get(1),m.Get(2),m.Get(3),m.Get(4),m.Get(5)};
      out.rule = d.fill_rule() == schema::FillRule::EvenOdd ? FillRule::EvenOdd : FillRule::NonZero;
    }
    return out;
  }

  void make(std::vector<uint8_t> bytes, const PathResource& get, int h, const Expanded* base) {
    source = std::move(bytes);
    const auto& s = snapshot();
    auto t = s.tier1();
    require(!t || ((!t->draws() || !t->draws()->size()) && (!t->cards() || !t->cards()->size())), "Tier1");
    require(s.overlay()->steps()->size() == 1, "multi-step");
    const int w = h*16/9;
    const auto* draws = s.overlay()->steps()->Get(0)->draws();
    unsigned n = draws ? draws->size() : 0;
    for (unsigned i=0; i<n; ++i) stroke_count += draws->Get(i)->stroke() != nullptr;
    float fw = s.view()->frame_size()->x();
    frame.camera = Affine::scale(fw);
    auto full = [&]() {
      overlay_lists(s,w,h,get,kFlattenTolerance,lists);
      frame.list = std::move(lists.steps.front());
    };
    if (!base || !n || base->frame.camera != frame.camera ||
        base->frame.list.width != w || base->frame.list.height != h ||
        base->frame.list.draws.size() != n) return full();
    require(base->borrow.empty(), "chained expansion");
    auto before = base->snapshot().overlay()->steps()->Get(0)->draws();
    std::vector<unsigned> changed;
    for (unsigned i=0; i<n; ++i) {
      ++comparisons;
      if (!compatible(*before->Get(i), *draws->Get(i))) {
        changed.push_back(i);
        if (changed.size() > n/4) return full();
      }
    }
    // Exercise stock expansion on just the missing subset; no edits to
    // either source snapshot and no new stroker in this trial.
    if (!changed.empty()) {
      schema::FrameSnapshotT part;
      part.view.reset(s.view()->UnPack());
      part.overlay = std::make_unique<schema::OverlaySectionT>();
      auto& subset = part.overlay->steps.emplace_back(std::make_unique<schema::OverlayStepT>());
      for (auto i : changed) subset->draws.emplace_back(draws->Get(i)->UnPack());
      flatbuffers::FlatBufferBuilder fbb;
      fbb.ForceDefaults(true);
      fbb.Finish(schema::FrameSnapshot::Pack(fbb,&part));
      gathered_bytes = fbb.GetSize();
      overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(fbb.GetBufferPointer()),
                    w,h,get,kFlattenTolerance,lists);
    }
    float scale = float(w)/fw;
    Affine view{scale,0,0,-scale,float(w)*.5f,float(h)*.5f};
    frame.list = {w,h,{}};
    frame.list.draws.reserve(n);
    borrow.reserve(n-changed.size());
    size_t j = 0;
    for (unsigned i=0; i<n; ++i) {
      if (j < changed.size() && changed[j] == i) {
        frame.list.draws.push_back(lists.steps.front().draws.at(j++));
      } else {
        borrow.push_back(i);
        auto& d = *draws->Get(i);
        strokes_reused += d.stroke() != nullptr;
        frame.list.draws.push_back(bind(base->frame.list.draws[i].path,d,view));
      }
    }
    // The combined list now owns the draw records. Destroy the gathered
    // subset's duplicate vector; the paths remain in the independent deque.
    lists.steps.clear();
    reused = borrow.size();
  }

  void detach() {
    // A rebase copies each distinct borrowed path once. Never retain
    // the old frame or keep a dependent view across a base replacement.
    std::unordered_map<const curve::Path*,const curve::Path*> owned;
    for (auto i : borrow) {
      auto& path = frame.list.draws.at(i).path;
      auto& dst = owned[path];
      if (!dst) {
        dst = &lists.paths.emplace_back(*path);
        ++copied;
      }
      path = dst;
    }
    borrow.clear();
  }
};
}  // namespace palladion::direct_rows
