#pragma once
#include "source_edges.h"
#include "palladion/render/tier0/strips.h"
#include <stdexcept>

namespace pqfilm::direct {
struct Address { int x,y; };
struct Work { size_t draws=0,segments=0,entries=0,boxTests=0; };

// Sparse query adapter for the CPU measurement. Rescan the original
// flattened paints once per pose, in stock order. Keep distant right
// crossings: occupancy is not a local-contact property.
inline std::vector<Pixel> sample(const palladion::render::tier0::DisplayList& list,
                                 std::span<const Address> sites,Work& work,Fans mode=Fans::All) {
  namespace curve=palladion::curve;
  std::vector<Pixel> result(sites.size());
  std::vector<std::vector<size_t>> rows(list.height);
  for (size_t i=0;i<sites.size();++i) {
    if (sites[i].x<0 || sites[i].x>=list.width) throw std::out_of_range("sample column");
    rows.at(sites[i].y).push_back(i);
  }
  const curve::Bounds view{-1,-1,float(list.width+1),float(list.height+1)};
  std::vector<curve::Segment> segments;
  std::vector<std::vector<curve::Segment>> bins(list.height);
  const auto clamp=[&](float y){ return int(std::clamp(y,0.f,float(list.height-1))); };
  for (const auto& draw:list.draws) {
    if (!draw.color[3] || draw.path->empty()) continue;
    segments.clear();
    curve::Bounds box;
    curve::flatten(*draw.path,draw.transform,palladion::render::tier0::kFlattenTolerance,
                   segments,{&box,&view,nullptr});
    ++work.draws;
    work.segments+=segments.size();
    if (segments.empty() || box.y1<=0 || box.y0>=list.height ||
        box.x1<=0 || box.x0>=list.width) continue;
    int lo=list.height,hi=-1;
    for (const auto& s:segments) {
      const int a=clamp(std::min(s.y0,s.y1)),b=clamp(std::max(s.y0,s.y1));
      lo=std::min(lo,a);
      hi=std::max(hi,b);
      for (int y=a;y<=b;++y) {
        bins[y].push_back(s);
        ++work.entries;
      }
    }
    for (int y=lo;y<=hi;++y) {
      auto& bin=bins[y];
      if (bin.empty()) continue;
      for (size_t i:rows[y]) {
        ++work.boxTests;
        const int x=sites[i].x;
        if (x+1<=box.x0 || x>=box.x1) continue;
        result[i].add(bin,draw.color[3],draw.rule,x,y);
      }
      bin.clear();
    }
  }
  for (auto& p:result) p.finish(mode);
  return result;
}
} // namespace pqfilm::direct
