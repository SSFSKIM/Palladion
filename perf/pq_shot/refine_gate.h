#pragma once
// Private extra-tick producer only. The pilot, opening and independent
// audits use the ordinary bridge. No retained geometry or previous pose.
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
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/strips.h"

namespace palladion::pq::refine_gate {
using namespace render::tier0;

class Gate {
  // Integral counts of requested 64x4 tiles. Query the actual union,
  // not the bounding box of the mask. At most 30*270 occupied tiles.
  std::array<std::array<uint16_t,31>,271> prefix{};
  enum Tag : uint8_t { Fill, Outline, Rejected };
  std::array<std::vector<Tag>,16> tags;
  struct {
    size_t cells=0,poses=0,inputs=0,strokes=0,controls=0,queries=0,fallback=0;
    size_t skipped_strokes=0,skipped_fills=0,selected=0;
    size_t expanded=0,device_points=0,points=0; // charged inside the stock bridge
    size_t fetches=0,fetched=0,tag_bytes=0,desc_bytes=0,path_bytes=0;
  } work;

  void bind(std::span<const uint8_t> mask) {
    if (mask.size()!=480*270) throw std::invalid_argument("refine gate mask size");
    for (int y=0;y<270;++y) {
      int row=0;
      for (int x=0;x<30;++x) {
        int n=0;
        for (int c=0;c<16;++c) {
          auto bit=mask[y*480+x*16+c];
          if (bit>1) throw std::invalid_argument("refine gate nonbinary mask");
          n+=bit;
        }
        work.cells+=n;
        row+=n!=0;
        prefix[y+1][x+1]=uint16_t(prefix[y][x+1]+row);
      }
    }
  }

  bool miss(const curve::Path& path,const curve::Affine& px,const curve::StrokeStyle* style) {
    auto retain=[&]{++work.fallback; return false;};
    if (path.points().empty()) return retain();
    // Same bounded domain as beam_cold. In the pinned stroke.cpp,
    // samples, endpoint snaps and closing chords stay in the control
    // hull. Round offsets reach r, and the outer miter is emitted only
    // if (1+dot)*limit^2 >= 2, bounding its length by r*limit.
    double pad=1; // device rounding and make_pieces' 0.01 pixel X guard
    if (style) {
      const auto& s=*style;
      const bool round=s.cap==curve::Cap::Round && s.join==curve::Join::Round;
      const bool miter=s.cap==curve::Cap::Butt && s.join==curve::Join::Miter &&
                       s.miter_limit>=1 && s.miter_limit<=10;
      if (!(round || miter) || !(s.width>0 && s.width<=256)) return retain();
      pad+=0.5*double(s.width)*(miter ? double(s.miter_limit) : 1.0);
    }
    curve::Bounds b;
    for (auto p:path.points()) {
      ++work.controls;
      const auto q=px.apply(p);
      if (!(std::abs(q.x)+pad<=16384 && std::abs(q.y)+pad<=16384)) return retain();
      b.add(q.x,q.y);
    }
    // Reject only a whole draw. An enclosing fill can have no local
    // edges, and a silent edge still counts for Hybrid64. Contact at
    // either boundary includes the adjacent tile, even for a line.
    auto lo=[&](double p,int step,int n){return std::clamp(int(std::ceil((p-pad)/step))-1,0,n);};
    auto hi=[&](double p,int step,int n){return std::clamp(int(std::floor((p+pad)/step))+1,0,n);};
    const int l=lo(b.x0,64,30),r=hi(b.x1,64,30),t=lo(b.y0,4,270),e=hi(b.y1,4,270);
    ++work.queries;
    return prefix[e][r]-prefix[e][l]==prefix[t][r]-prefix[t][l];
  }

  // The generated bridge calls this after forming the real device
  // style, before transforming or outlining the centreline. Returning
  // false leaves stroke_draw (including its scene map) untouched.
  bool defer(size_t k,size_t i,const curve::Path& path,const curve::Affine& px,
             const curve::Affine&,const curve::StrokeStyle& style) {
    ++work.strokes;
    const bool skip=miss(path,px,&style);
    tags.at(k).at(i)=skip ? Rejected : Outline;
    work.skipped_strokes+=skip;
    return skip;
  }
  void decode(const schema::FrameSnapshot&,int,int,const PathResource&,float,OverlayLists&);

 public:
  void gather(const schema::FrameSnapshot& snap,const PathResource& fetch,
              std::span<const uint8_t> mask,OverlayLists& out) {
    if (work.poses) throw std::logic_error("one refinement batch per gate");
    bind(mask);
    const auto* steps=snap.overlay() ? snap.overlay()->steps() : nullptr;
    if (!steps || (steps->size()!=1 && steps->size()!=16))
      throw std::invalid_argument("refine gate expects missing ticks or SDK collapse");
    work.poses=steps->size();
    for (size_t k=0;k<work.poses;++k) {
      const auto* step=steps->Get(k);
      if (!step) throw std::invalid_argument("absent refinement step");
      const size_t n=step->draws() ? step->draws()->size() : 0;
      if (n>kMaxPaints) throw std::length_error("refinement draw count");
      work.inputs+=n;
      tags[k].resize(n,Fill);
      work.tag_bytes+=tags[k].capacity()*sizeof(Tag);
    }
    decode(snap,1920,1080,[&](const auto& h) {
      const auto data=fetch(h);
      ++work.fetches;
      work.fetched+=data.size();
      return data;
    },kFlattenTolerance,out);

    // Stable compaction in place. Never pass a rejected centreline to
    // the builder. Keep all backing capacities in the storage charge.
    work.desc_bytes=out.steps.capacity()*sizeof(DisplayList);
    for (size_t k=0;k<work.poses;++k) {
      auto& draws=out.steps.at(k).draws;
      if (draws.size()!=tags[k].size()) throw std::logic_error("refinement draw order");
      size_t n=0;
      for (size_t i=0;i<draws.size();++i) {
        if (tags[k][i]==Rejected) continue;
        const auto& d=draws[i];
        if (tags[k][i]==Fill && miss(*d.path,d.transform,nullptr)) {
          ++work.skipped_fills;
          continue;
        }
        if (n!=i) draws[n]=d;
        ++n;
      }
      draws.resize(n);
      work.selected+=n;
      work.desc_bytes+=draws.capacity()*sizeof(Draw);
    }
    for (const auto& p:out.paths)
      work.path_bytes+=sizeof(p)+p.points().capacity()*sizeof(curve::Point)+p.verbs().capacity()*sizeof(curve::Verb);
    if (work.strokes!=work.expanded+work.skipped_strokes ||
        work.inputs!=work.queries+work.fallback ||
        work.inputs!=work.selected+work.skipped_fills+work.skipped_strokes)
      throw std::logic_error("refinement gate accounting");
  }

  void report(int frame) const {
    const auto& w=work;
    // Named capacities, not allocator overhead, bridge/stroker internals
    // or process RSS. lists_B belongs to the caller, not a second copy.
    std::cout<<"refineGate frame="<<frame<<" cells="<<w.cells<<" tiles="<<prefix[270][30]
             <<" mask_reads_B="<<480*270<<" prefix_B="<<sizeof(prefix)
             <<" poses="<<w.poses<<" inputs="<<w.inputs<<" strokes="<<w.strokes
             <<" controls="<<w.controls<<" box_queries="<<w.queries<<" fallback="<<w.fallback
             <<" skipped_strokes="<<w.skipped_strokes<<" skipped_fills="<<w.skipped_fills
             <<" expanded="<<w.expanded<<" device_points="<<w.device_points
             <<" outline_points="<<w.points<<" selected="<<w.selected
             <<" fetches="<<w.fetches<<" fetched_B="<<w.fetched
             <<" gate_B="<<sizeof(*this)+w.tag_bytes<<" descriptor_B="<<w.desc_bytes
             <<" paths_B="<<w.path_bytes<<" lists_B="<<sizeof(OverlayLists)+w.desc_bytes+w.path_bytes<<'\n';
  }
};

#include "motion-decode.inc"
} // namespace palladion::pq::refine_gate

namespace pqrefine {
using Gate=palladion::pq::refine_gate::Gate;
}
#include "refine_gate_test.h"
