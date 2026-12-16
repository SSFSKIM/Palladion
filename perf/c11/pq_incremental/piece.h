// Diagnostic observer for the direct Worker trial only.
#pragma once
#include "palladion/curve/stroke.h"

namespace palladion::curve::single {
using pq::require;
struct Count {
  uint64_t strokes=0, points=0, curves=0, probes=0, passed=0, complete=0;
  void add(const Count& c) {
    strokes+=c.strokes; points+=c.points; curves+=c.curves;
    probes+=c.probes; passed+=c.passed; complete+=c.complete;
  }
  void show(const char* side,const char* name) const {
    std::cout<<"C\t"<<side<<'\t'<<name<<'\t'<<strokes<<'\t'<<points<<'\t'<<curves
             <<'\t'<<probes<<'\t'<<passed<<'\t'<<complete<<'\n';
  }
};
struct Survey {
  Count current,all,recent,bounded,compulsory;
  std::vector<Count> pending;
  size_t next=0;
  bool preset=false;
  void consume(size_t n,bool last,bool lru,bool first) {
    const Count& c=pending.at(next++);
    require(n==c.points,"stroke order");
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
    all=recent=bounded=compulsory={};
  }
};
inline thread_local Survey survey;
Path reduced(const Path&,const StrokeStyle&,float);
// Sufficient conditions for one sample under this exact preset, see
// piece.md. The caller never consumes its final sample and already
// has both endpoint tangents. The proof touches only the four points.
bool skip(const Point* cp,int n) {
  auto& r=survey.current;
  ++r.curves;
  if (n!=4 || !survey.preset) return false;
  ++r.probes;
  for (int i=0;i<4;++i)
    if (!(std::fabs(cp[i].x)<=16384 && std::fabs(cp[i].y)<=16384)) return false;
  const auto flat=[](double a,double b,double c,double d) {
    return std::fabs((b-a)-(c-b))<=1./128 && std::fabs((c-b)-(d-c))<=1./128;
  };
  if (std::max(std::fabs(double(cp[1].x)-cp[0].x),std::fabs(double(cp[1].y)-cp[0].y))<.5 ||
      !flat(cp[0].x,cp[1].x,cp[2].x,cp[3].x) ||
      !flat(cp[0].y,cp[1].y,cp[2].y,cp[3].y)) return false;
  ++r.passed;
  return true;
}
}
#include "pq-piece.inc"
namespace palladion::curve::single {
Path checked(const Path& local,const Affine& map,const Path& device,const StrokeStyle& style,float tolerance) {
  auto& s=survey;
  s.current={};
  s.preset=tolerance==.05f && style.width>0 && style.width<=16;
  auto got=candidate(local,map,device,style,tolerance);
  auto ref=curve::stroke_draw(local,map,device,style,tolerance);
  require(ref.verbs()==got.verbs() && ref.points().size()==got.points().size() &&
          (got.points().empty() || !std::memcmp(ref.points().data(),got.points().data(),
                                               got.points().size()*sizeof(Point))),"changed stroke");
  auto& r=s.current;
  r.points=got.points().size();
  r.strokes=1;
  r.complete=r.curves && r.curves==r.passed;
  s.pending.push_back(r);
  return got;
}
void controls() {
  auto check=[](Path p,float width,float tolerance,bool ok) {
    StrokeStyle style{width,Cap::Round,Join::Miter,4};
    checked(p,{},p,style,tolerance);
    const auto& r=survey.current;
    require(r.curves==1 && r.passed==uint64_t(ok),"wrong single-step decision");
    survey.pending.clear();
  };
  // A bent chord is not a line. Bypassing subdivision may NOT
  // replace the actual tangents by the chord direction.
  Path a;
  a.move_to({0,1}).cubic_to({1,1.003f},{2,1.004f},{3,1}).line_to({4,2});
  check(a,16,.05f,true);
  check(a,17,.05f,false);
  check(a,2,.001f,false);
  Path b;
  b.move_to({0,0}).cubic_to({1,2},{2,-2},{3,0});
  check(b,1,.05f,false);
  Path c;
  c.move_to({0,0}).cubic_to({1,0},{-1,0},{0,0});
  check(c,1,.05f,false);
  Path d;
  d.move_to({0,0}).quad_to({1,0},{2,0});
  check(d,1,.05f,false);
  // One ULP outside each supported domain must take the stock path.
  for (bool outside:{false,true}) {
    float h=outside?std::nextafter(.5f,0.f):.5f;
    Path tiny;
    tiny.move_to({0,0}).cubic_to({h,0},{1,0},{1.5f,0});
    check(tiny,16,.05f,!outside);
    float delta=outside?std::nextafter(1.f/128,1.f):1.f/128;
    Path bound;
    bound.move_to({0,0}).cubic_to({1,0},{2,delta},{3,delta});
    check(bound,16,.05f,!outside);
    float last=outside?std::nextafter(16384.f,20000.f):16384.f;
    Path large;
    large.move_to({16381,0}).cubic_to({16382,0},{16383,0},{last,0});
    check(large,16,.05f,!outside);
  }
  std::cout<<"single-step controls passed\n";
}
}
#include "pq-overlay.inc"
