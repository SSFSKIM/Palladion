// A direct sink for a single device stroke. No polyline simplification.
#pragma once
#include "palladion/curve/stroke.h"

namespace palladion::curve::single {
using pq::require;
struct Cost {
  uint64_t calls=0,points=0,ends=0,corrected=0,collapses=0,segments=0,contours=0;
  uint64_t multi=0, multi_edges=0, path_capacity=0, edge_capacity=0, packed_capacity=0;
  uint64_t peak_chain=0;
  void add(const Cost& x) {
    calls+=x.calls; points+=x.points; ends+=x.ends; corrected+=x.corrected;
    collapses+=x.collapses; segments+=x.segments; contours+=x.contours;
    multi+=x.multi; multi_edges+=x.multi_edges;
    path_capacity+=x.path_capacity; edge_capacity+=x.edge_capacity;
    packed_capacity+=x.packed_capacity;
    peak_chain=std::max(peak_chain,x.peak_chain);
  }
  void show(const char* phase,const char* bank) const {
    std::cout<<"D\t"<<phase<<'\t'<<bank<<'\t'<<calls<<'\t'<<points<<'\t'<<ends
             <<'\t'<<corrected<<'\t'<<collapses<<'\t'<<segments<<'\t'<<contours
             <<'\t'<<multi<<'\t'<<multi_edges<<'\t'<<path_capacity<<'\t'<<edge_capacity
             <<'\t'<<packed_capacity<<'\t'<<peak_chain<<'\n';
  }
};
struct Survey {
  Cost all,recent,bounded,compulsory,used;
  // Diagnostic only. Sum the outputs of every expansion, even a
  // failed attempt, until the next six-position boundary.
  std::map<unsigned,Cost> by_index;
  unsigned index=0;
  uint64_t path=0,packed=0,max_path=0,max_packed=0;
  void begin(int i) {
    by_index.clear();
    if (i%6==0) path=packed=0;
  }
  void visit(unsigned i,size_t segments) {
    auto found=by_index.find(i);
    if (found==by_index.end()) return; // fill
    require(found->second.segments==segments,"final edge stream");
    used.add(found->second);
    by_index.erase(found);
  }
  std::vector<Cost> pending;
  size_t next=0;
  void consume(size_t n,bool last,bool lru,bool first) {
    auto& c=pending.at(next++);
    require(c.points==n,"stroke mismatch");
    by_index[index]=c;
#ifdef PQ_ADDRESS
    pq::addr::record(index);
#endif
    path+=sizeof(Path)+c.path_capacity;
    packed+=2*sizeof(std::vector<Point>)+sizeof(Bounds)+c.packed_capacity;
    max_path=std::max(max_path,path);
    max_packed=std::max(max_packed,packed);
    all.add(c);
    if (last) recent.add(c);
    if (lru) bounded.add(c);
    if (first) compulsory.add(c);
  }
  void end_list() {
    require(next==pending.size(),"unbilled stroke");
    pending.clear(); next=0;
  }
  void finish(const char* side) {
    end_list();
    all.show(side,"total"); recent.show(side,"recent");
    bounded.show(side,"bounded"); compulsory.show(side,"compulsory");
    used.show(side,"used");
    std::cout<<"B\t"<<side<<'\t'<<max_path<<'\t'<<max_packed<<'\n';
    all=recent=bounded=compulsory=used={};
    max_path=max_packed=0;
  }
};
inline thread_local Survey survey;
template<class T> size_t bytes(const std::vector<T>& xs) { return xs.capacity()*sizeof(T); }
// One immutable pair of adjacent endpoints per edge, with a shared
// endpoint at every connection. Each nonempty contour adds one origin.
// Contour offsets remain in segment units for the ordinary arc predicate.
struct Result {
  std::vector<Point> endpoints;
  std::vector<uint32_t> starts;
  Bounds box;
  Cost cost;
  size_t size() const { return endpoints.size()-starts.size(); }
  size_t capacity() const { return bytes(endpoints)+bytes(starts); }
  Segment at(size_t i) const {
    const size_t j=starts.size()==1 ? i :
        i+size_t(std::upper_bound(starts.begin(),starts.end(),i)-starts.begin())-1;
    auto a=endpoints.at(j), b=endpoints.at(j+1);
    return {a.x,a.y,b.x,b.y};
  }
};
Result reduced(const Path&,const StrokeStyle&,float);
}
#include "pq-drain.inc"
namespace palladion::curve::single {
Path checked(const Path& local,const Affine& map,const Path& device,const StrokeStyle& style,float tolerance) {
  Result product=candidate(local,map,device,style,tolerance);
  Path ref=stroke_draw(local,map,device,style,tolerance);
  std::vector<Segment> edges;
  std::vector<uint32_t> starts;
  Bounds box;
  flatten(ref,{},tolerance,edges,{&box,nullptr,&starts});
  static_assert(sizeof(Segment)==16 && sizeof(Bounds)==16);
  require(!std::memcmp(&box,&product.box,sizeof box) && product.starts==starts &&
          product.size()==edges.size(),"bounds, edge count or contour mismatch");
  for (size_t i=0;i<edges.size();++i) {
    auto got=product.at(i);
    if (std::memcmp(&got,&edges[i],sizeof got)) throw std::runtime_error("edge mismatch");
  }
  auto& c=product.cost;
  require(c.points==ref.points().size(),"outline point count");
  c.calls=1; c.segments=edges.size(); c.contours=starts.size();
  c.multi=starts.size()>1;
  c.multi_edges=c.multi?c.segments:0;
  c.path_capacity=bytes(ref.verbs())+bytes(ref.points());
  c.edge_capacity=bytes(edges)+bytes(starts);
  c.packed_capacity=product.capacity();
#ifdef PQ_ADDRESS
  if (pq::addr::replay) pq::addr::submit(std::move(product.endpoints),std::move(product.starts),product.box);
#endif
  survey.pending.push_back(c);
  return ref; // control continues through the stock Worker replay
}

void controls() {
  Path strip;
  strip.move_to({0,0}).line_to({5,0}).line_to({5,5}).line_to({10,5});
  checked(strip,{},strip,{1,Cap::Butt,Join::Miter,4},.05f);
  auto sharp=survey.pending.back();
  require(sharp.corrected==2 && sharp.ends==1,"both replacement joins and final cap");
  survey.pending.clear();
  Cost total;
  for (int i=0;i<120;++i) {
    float phase=float(i<60?i:119-i)*.05f;
    Path wave;
    wave.move_to({0,std::sin(phase)});
    for (int k=1;k<=600;++k) wave.line_to({2.f*k,100*std::sin(k*.02f+phase)});
    // Both open tips; first and last closed joins; a seam requiring
    // device snap; a degenerate dot; quadratic, cubic and reversal.
    Path mixed;
    mixed.move_to({0,-0.f}).line_to({9,0}).line_to({7,6}).close()
         .move_to({10,2}).quad_to({13,phase},{15,4}).cubic_to({14,8},{10,2},{10.00001f,2})
         .move_to({2,3}).line_to({2,3}).move_to({8,8}).line_to({8,9}).close();
    Path collapsed;
    collapsed.move_to({8192,8192}).line_to({8193,8192}).line_to({8193,8193});
    for (auto cap:{Cap::Round,Cap::Butt,Cap::Square}) for (auto join:{Join::Round,Join::Miter,Join::Bevel}) {
      for (auto p:{&wave,&mixed,&collapsed}) {
        float width=p==&collapsed ? 0.000001f : phase+1;
        checked(*p,{},*p,{width,cap,join,4},.05f);
        total.add(survey.pending.back());
        survey.pending.clear();
      }
    }
  }
  require(total.multi && total.corrected && total.collapses && total.peak_chain>=600 &&
          total.packed_capacity<total.edge_capacity,"no direct stream win");
  total.show("generated","total");
}
}
#include "pq-overlay.inc"
