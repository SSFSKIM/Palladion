// Private CPU crossing. Serial; wires outlive the comparison, not the next frame.
#pragma once
#include <chrono>
#include <deque>
#include <numeric>
#include "coverage.h"
namespace palladion::pq::addr {
struct Wire {
  std::vector<curve::Point> points;
  std::vector<uint32_t> starts; // physical start of each contour, measured in points
  curve::Bounds box;
};
struct Stats {
  uint64_t frames{},headers{},strokes{},segments{},contours{},sweeps{},arcs{},accepted{},gets{};
  void finish(const char* side) {
    std::cout<<"A\t"<<side<<'\t'<<frames<<'\t'<<headers<<'\t'<<strokes<<'\t'<<segments
             <<'\t'<<contours<<'\t'<<sweeps<<'\t'<<arcs<<'\t'<<accepted<<'\t'<<gets<<'\n';
    *this={};
  }
};
inline Stats stats;
inline bool replay=false;
inline std::deque<Wire> queue;
inline std::map<unsigned,Wire> current;
inline std::map<const Draw*,const Wire*> linked;
inline void begin() {
  replay=true;
  require(queue.empty(),"unclaimed packet");
  linked.clear(); current.clear();
}
inline void submit(std::vector<curve::Point> pts,std::vector<uint32_t> starts,curve::Bounds box) {
  require(pts.size()<UINT32_MAX,"endpoint address space");
  for (uint32_t i=0;i<starts.size();++i) starts[i]+=i;
  queue.push_back({std::move(pts),std::move(starts),box});
}
inline void record(unsigned i) {
  require(!queue.empty(),"missing packet");
  current[i]=std::move(queue.front());
  queue.pop_front();
}
inline void bind(unsigned i,const Draw& draw,bool stroke) {
  require(current.contains(i)==stroke,"missing active stroke");
  if (stroke) linked.emplace(&draw,&current.at(i));
}

// Fills keep their stock edge storage. Stroke buckets refer to the
// first *point* of each pair, never a logical edge rank.
struct Edges {
  const Wire* wire=nullptr;
  std::vector<curve::Segment> raw;
  void load(const Draw& d,float tol,const curve::Bounds& view,curve::Bounds& box,
            std::vector<uint32_t>& starts) {
    auto it=linked.find(&d);
    wire=it==linked.end()?nullptr:it->second;
    raw.clear(); starts.clear();
    if (!wire) {
      curve::flatten(*d.path,d.transform,tol,raw,{&box,&view,&starts});
      return;
    }
    box=wire->box;
    ++stats.strokes;
    stats.segments+=size();
    stats.contours+=wire->starts.size();
  }
  bool empty() const { return !size(); }
  size_t size() const { return wire ? wire->points.size()-wire->starts.size() : raw.size(); }
  curve::Segment operator[](size_t i) const {
    if (!wire) return raw.at(i);
    ++stats.gets;
    auto a=wire->points.at(i),b=wire->points.at(i+1);
    return {a.x,a.y,b.x,b.y};
  }
  template<class F> void each(F f) const {
    if (!wire) {
      for (uint32_t i=0;i<raw.size();++i) f(i,raw[i]);
      return;
    }
    const auto& starts=wire->starts;
    for (size_t j=0;j<starts.size();++j) {
      uint32_t end=j+1<starts.size()?starts[j+1]:uint32_t(wire->points.size());
      for (uint32_t i=starts[j];i+1<end;++i) f(i,(*this)[i]);
    }
  }
};
using render::tier0::detail::kMaxShortcut;
#include "pq-arc.inc"
inline bool arc(const Edges& e,const std::vector<uint32_t>& offsets,uint32_t* ids,int n,float x,float y) {
  if (!e.wire) return render::tier0::detail::single_arc(e.raw,offsets,ids,n,x,y);
  ++stats.arcs;
  bool yes=single_arc(e,e.wire->starts,ids,n,x,y);
  stats.accepted+=yes;
  return yes;
}
inline void test() {
  Wire w{{{0,0},{1,0},{0,1},{0,0},{1,0},{0,0},{1,1},{1,0}}, {0,4},{}};
  Edges e{&w,{}};
  uint32_t wrap[]={0,2},last[]={6,4},cross[]={1,4},whole[]={2,1,0};
  require(arc(e,{},wrap,2,0,0) && arc(e,{},last,2,0,0),"broken cyclic arc");
  require(arc(e,{},whole,3,0,0) && !arc(e,{},cross,2,0,0),"contour leaked");
  stats={};
  std::cout<<"address controls passed\n";
}
} // namespace palladion::pq::addr

#include "pq-address.inc"

namespace palladion::pq::addr {
inline void compare(const DisplayList& list,const std::vector<unsigned>* dirty) {
  static ThreadPool pool(1);
  static LocalRows reference(pool);
  static PhysicalRows candidate(pool);
  static const auto dense=[] { std::vector<unsigned> v(8100); std::iota(v.begin(),v.end(),0u); return v; }();
  const auto& cells=dirty?*dirty:dense;
  Rows a,b;
  auto before=stats.strokes;
  auto x=reference.assemble(list,cells,a);
  auto y=candidate.assemble(list,cells,b);
  require(x.same_content(y) && x.stats.segments==y.stats.segments && a.sweeps==b.sweeps &&
          stats.strokes-before==linked.size(),"physical-address program mismatch");
  ++stats.frames; stats.sweeps+=a.sweeps; stats.headers+=a.grid;
}
}
