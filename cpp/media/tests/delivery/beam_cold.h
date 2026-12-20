#pragma once
// Test-only cold gate. No prior support. Uses the same SHA-pinned bridge
// hook as motion_gate.cpp, but defers *only* strokes proven unnecessary.
#include <map>
#include "palladion/curve/scene_map.h"
#include "palladion/curve/stroke.h"

namespace palladion::pq::cold {
using namespace render::tier0;

struct Cost {
  size_t inputs=0,paths=0,local_points=0,corners=0,tight_points=0;
  size_t broad=0,tight=0,fallback=0,skip_stroke=0,skip_fill=0;
  size_t expanded=0,device_points=0,points=0; // charged by motion-decode.inc
  size_t selected=0,peak_desc=0,peak_box_payload=0,peak_tags=0;
  void report(const char* role) const {
    std::cout<<"coldGate role="<<role<<" input_draws="<<inputs<<" local_paths="<<paths
             <<" local_points="<<local_points<<" corner_tests="<<corners
             <<" tight_points="<<tight_points<<" broad_miss="<<broad<<" tight_miss="<<tight
             <<" fallback="<<fallback<<" skipped_strokes="<<skip_stroke<<" skipped_fills="<<skip_fill
             <<" expanded_strokes="<<expanded<<" device_points="<<device_points
             <<" outline_points="<<points<<" selected="<<selected
             <<" peak_decoded_draw_B="<<peak_desc<<" peak_box_payload_B="<<peak_box_payload
             <<" peak_tag_B="<<peak_tags<<'\n';
  }
};

class Gate {
  Cost& work;
  // Scoped to one decode. The bridge keeps paths in a deque, including
  // the narrowed PathData shared by multiple poses of this batch.
  std::map<const curve::Path*,curve::Bounds> boxes;
  enum Tag : uint8_t { Fill, KeepStroke, DropStroke };
  std::vector<std::vector<Tag>> tags;

  static bool clear(const curve::Bounds& b,double margin) {
    // All 23 complete 64x4 tiles, not just covered pixels or the panel
    // sample centres. Touching can change another draw's 4x4 Hybrid class.
    return b.x1+margin<896 || b.x0-margin>960 || b.y1+margin<344 || b.y0-margin>436;
  }
  bool miss(const curve::Path& path,const curve::Affine& px,const curve::StrokeStyle* style) {
    auto retain=[&](){ ++work.fallback; return false; };
    if (path.points().empty()) return retain();
    // Pinned stroke.cpp: centre samples and snapped seam controls stay
    // in the hull, including a closing chord. Round offsets reach r;
    // a miter passes only if (1+dot)*L^2 >= 2, hence reaches at most r*L.
    // As in motion_gate.cpp, limit styles, width and miter denominator.
    // Unknowns get the original bridge, including the real scene_map.
    double margin=1; // rounding, flattened endpoints and stock 0.01px piece guards
    if (style) {
      const auto& s=*style;
      const bool round=s.cap==curve::Cap::Round && s.join==curve::Join::Round;
      const bool miter=s.cap==curve::Cap::Butt && s.join==curve::Join::Miter &&
                       s.miter_limit>=1 && s.miter_limit<=10;
      if (!(s.width>0 && s.width<=256) || !(round || miter)) return retain();
      margin+=0.5*double(s.width)*(miter ? double(s.miter_limit) : 1.0);
    }
    auto [it,fresh]=boxes.try_emplace(&path);
    auto& local=it->second;
    if (fresh) {
      ++work.paths;
      const auto p=path.points().front();
      local={p.x,p.y,p.x,p.y};
      for (auto q:path.points()) { local.add(q.x,q.y); ++work.local_points; }
    }
    // Stock float apply is monotone per input axis with a fixed sign.
    // Four corners bound every control, even under reflection or shear.
    curve::Bounds broad;
    for (float x:{local.x0,local.x1}) for (float y:{local.y0,local.y1}) {
      const auto q=px.apply({x,y});
      ++work.corners;
      if (!(std::abs(q.x)+margin<=16384 && std::abs(q.y)+margin<=16384)) return retain();
      broad.add(q.x,q.y);
    }
    if (clear(broad,margin)) { ++work.broad; return true; }
    curve::Bounds tight;
    for (auto p:path.points()) {
      const auto q=px.apply(p);
      ++work.tight_points;
      tight.add(q.x,q.y);
      if (!clear(tight,margin)) return false;
    }
    ++work.tight;
    return true;
  }

  bool defer(size_t k,size_t i,const curve::Path& path,const curve::Affine& px,
             const curve::Affine&,const curve::StrokeStyle& style) {
    const bool skip=miss(path,px,&style);
    tags.at(k).at(i)=skip ? DropStroke : KeepStroke;
    work.skip_stroke+=skip;
    return skip;
  }
  void decode(const schema::FrameSnapshot&,int,int,const PathResource&,float,OverlayLists&);
  friend void controls();
 public:
  explicit Gate(Cost& c):work(c) {}
  void gather(const schema::FrameSnapshot& snap,const PathResource& fetch,OverlayLists& lists) {
    pqbeam::demand(tags.empty());
    const auto& steps=*snap.overlay()->steps();
    tags.resize(steps.size());
    size_t tag_bytes=0;
    for (size_t k=0;k<steps.size();++k) {
      const auto n=steps.Get(k)->draws()->size();
      pqbeam::demand(n<=kMaxPaints);
      tags[k].resize(n,Fill);
      tag_bytes+=tags[k].capacity()*sizeof(Tag);
      work.inputs+=n;
    }
    work.peak_tags=std::max(work.peak_tags,tag_bytes+tags.capacity()*sizeof(tags.front()));
    decode(snap,1920,1080,fetch,kFlattenTolerance,lists);
    pqbeam::demand(lists.steps.size()==tags.size());
    size_t desc=0;
    for (const auto& list:lists.steps) desc+=list.draws.capacity()*sizeof(Draw);
    work.peak_desc=std::max(work.peak_desc,desc);
    for (size_t k=0;k<tags.size();++k) {
      auto& draws=lists.steps[k].draws;
      pqbeam::demand(draws.size()==tags[k].size());
      std::vector<Draw> selected;
      for (size_t i=0;i<draws.size();++i) {
        const auto& d=draws[i];
        if (tags[k][i]==DropStroke) continue; // placeholder is a centreline, never render it
        if (tags[k][i]==Fill && miss(*d.path,d.transform,nullptr)) { ++work.skip_fill; continue; }
        selected.push_back(d);
      }
      work.selected+=selected.size();
      work.peak_desc=std::max(work.peak_desc,desc+selected.capacity()*sizeof(Draw));
      desc-=draws.capacity()*sizeof(Draw);
      desc+=selected.capacity()*sizeof(Draw);
      draws.swap(selected);
    }
    work.peak_box_payload=std::max(work.peak_box_payload,boxes.size()*sizeof(decltype(boxes)::value_type));
    pqbeam::demand(work.inputs==work.selected+work.skip_fill+work.skip_stroke &&
                   work.broad+work.tight==work.skip_fill+work.skip_stroke);
  }
};

#include "motion-decode.inc"

// Standalone post-seal controls. Exercise exact stroke routing with
// geometry that a centreline + radius shortcut would wrongly discard.
inline void controls() {
  using namespace curve;
  using pqbeam::demand;
  Cost bill;
  Gate g(bill);
  Path spike,diagonal,frame,guard,slant;
  spike.move_to({850,367.5f}).line_to({887,375}).line_to({850,382.5f});
  diagonal.move_to({878,360}).line_to({891,373});
  frame.move_to({800,200}).line_to({980,200}).line_to({980,500}).line_to({800,500}).close();
  guard.move_to({895.5f,360}).line_to({895.5f,370});
  slant.move_to({0,0}).line_to({100,100});
  StrokeStyle acute{6,Cap::Butt,Join::Miter,6},square{8,Cap::Square,Join::Bevel,4};
  auto reaches=[&](const Path& p,const StrokeStyle& s) {
    const auto outline=stroke_draw(p,{},p,s,kFlattenTolerance);
    return std::any_of(outline.points().begin(),outline.points().end(),
                       [](Point q){return q.x>=896 && q.y>=344 && q.y<436;});
  };
  demand(reaches(spike,acute) && !g.miss(spike,{},&acute));
  demand(reaches(diagonal,square) && !g.miss(diagonal,{},&square));
  demand(!g.miss(frame,{},nullptr) && !g.miss(guard,{},nullptr));
  demand(g.miss(frame,Affine::translate(-1000,0),nullptr));
  // The transformed local box crosses the panel; the actual controls
  // stay at x=850. Also exercise pointer reuse with a new transform.
  demand(g.miss(slant,{1,0,-1,1,850,350},nullptr) && !g.miss(slant,{-1,0,1,1,928,350},nullptr));
  demand(!g.miss(frame,Affine::translate(20000,0),nullptr));
  acute.miter_limit=11;
  demand(!g.miss(spike,Affine::translate(-500,0),&acute));
  demand(bill.broad && bill.tight && bill.fallback>=3);
  std::cout<<"coldControls acute=1 square=1 winding=1 guard=1 shear=1 reflected=1 fallback=1\n";
}
} // namespace palladion::pq::cold
