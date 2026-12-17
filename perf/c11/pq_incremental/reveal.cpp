// Private CPU test: can two trimmed ends address the stock stroke by spans?
#include "palladion/curve/trim.h"
#include "palladion/curve/stroke.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <random>

#include "reveal.inc"

// Static Linux link only; still call the real allocator.
struct Traffic { uint64_t calls{},bytes{}; };
static Traffic* traffic=nullptr;
extern "C" void* __real__Znwm(size_t);
extern "C" void* __wrap__Znwm(size_t n) {
  if(traffic) { ++traffic->calls; traffic->bytes+=n; }
  return __real__Znwm(n);
}

namespace palladion::curve::reveal {
using N=uint64_t;
constexpr float tol=.05f;
void check(bool ok,const char* msg) { if (!ok) throw std::runtime_error(msg); }
struct Cost {
  N fresh=0, points=0, work=0, made=0, borrowed=0, hits=0, bytes=0, builds=0, closed=0;
  N scans=0, refused=0, spans=0, probes=0;
  Traffic stock{},candidate{};
};
Path reference(const Spline& s,Span cut,StrokeStyle style) {
  PathD d;
  s.extract(cut.from,cut.to,d);
  auto p=to_path(d);
  return stroke_draw(p,{},p,style,tol);
}
Point narrow(std::array<double,2> a) { return {float(a[0]),float(a[1])}; }
void append(Path& p,const Curve& c) {
  if (p.empty()) p.move_to(narrow(c.start()));
  if (c.degree==1) p.line_to(narrow(c.end()));
  if (c.degree==2) p.quad_to(narrow(c.point(1)),narrow(c.end()));
  if (c.degree==3) p.cubic_to(narrow(c.point(1)),narrow(c.point(2)),narrow(c.end()));
}

// Offset just BEFORE a step: after the preceding vertex has made
// any retraction, before the next step has emitted anything. Index by
// underlying curve, not by flattening sample count across different cuts.
struct Tape {
  struct Mark { size_t f,r; };
  std::vector<Mark> marks;
  std::vector<Point> pts;
  Tape()=default;
  Tape(const Path& p,StrokeStyle style,Cost& c) {
    const double r=.5*style.width,e=.5*tol;
    std::vector<size_t> knots;
    const auto polys=polylines(p,CurveFlattener(r,e),knots);
    check(polys.size()==1 && !polys.front().closed,"not open");
    const Poly& line=polys.front();
    const auto n=line.p.size();
    check(n>=2 && knots.size()+1==p.verbs().size(),"bad curve map");
    knots.push_back(n-1);
    Outline o(style,e);
    o.side(line);
    o.side(Outline::reversed(line));
    check(o.cuts.size()==2*n,"bad step map");
    marks.reserve(knots.size()-1);
    for(size_t i=0;i+1<knots.size();++i)
      marks.push_back({o.cuts[knots[i]],o.cuts[n+(n-1-knots[i+1])]});
    pts.reserve(o.pts_.size());
    for(auto q:o.pts_) {
      check(std::isfinite(float(q.x)) && std::isfinite(float(q.y)),"range");
      pts.push_back({float(q.x),float(q.y)});
    }
    c.work+=marks.size();
    c.made+=pts.size();
  }
};
// Entry i owns all forward steps of curve i (including their final
// join to i+1) and all reverse steps of i+1 (including the join to i).
// Append runs in discovery order. Store the reverse side backwards so
// extending a reveal doesn't need a second copy or split the run.
struct Book {
  using I=uint32_t;
  struct Entry { I f,fe,r,re; };
  struct Run { I lo,hi; }; // half-open, sorted by first pair
  std::vector<Entry> entries;
  std::vector<Run> runs;
  std::vector<Point> forward,back;
  I last=0;
  size_t bytes() const {
    return sizeof(Book)+entries.capacity()*sizeof(Entry)+runs.capacity()*sizeof(Run)
      +(forward.capacity()+back.capacity())*sizeof(Point);
  }
  size_t find(I i, Cost& cost) const {
    return std::lower_bound(runs.begin(),runs.end(),i,[&](Run r,I k) {
      ++cost.probes;
      return r.hi<=k;
    })-runs.begin();
  }
  bool ensure(I i,I stop,const Spline& s,StrokeStyle style,Cost& cost) {
    size_t pos=find(i,cost);
    while(i<stop) {
      ++cost.probes;
      if(pos<runs.size() && runs[pos].lo<=i) {
        i=runs[pos++].hi;
        continue;
      }
      I end=pos==runs.size()?stop:std::min(stop,runs[pos].lo);
      Path whole;
      for(I k=i;k<=end;++k) append(whole,s.curves()[k]);
      Tape t(whole,style,cost);
      ++cost.builds;
      if(t.pts.size()>1048576/sizeof(Point)) return false;
      const auto& m=t.marks;
      for(I k=0;k<end-i;++k) {
        Entry& w=entries[i+k];
        w.f=I(forward.size());
        forward.insert(forward.end(),t.pts.begin()+m[k].f,t.pts.begin()+m[k+1].f);
        w.fe=I(forward.size());
        w.r=I(back.size());
        for(auto q=m[k].r;q>m[k+1].r;--q) back.push_back(t.pts[q-1]);
        w.re=I(back.size());
      }
      if(pos && last==i && runs[pos-1].hi==i) runs[pos-1].hi=end;
      else {
        runs.insert(runs.begin()+pos,Run{i,end});
        ++pos;
      }
      last=end;
      if(bytes()>1048576) return false;
      cost.bytes=bytes();
      i=end;
    }
    return true;
  }
  template<class Put>
  void visit(I i,I stop,bool reverse,Cost& cost,Put put) const {
    size_t pos=find(reverse?stop-1:i,cost);
    while(i<stop) {
      Run r=runs.at(pos);
      ++cost.probes;
      I lo=std::max(i,r.lo),hi=std::min(stop,r.hi);
      check(lo<hi,"missing pair");
      auto x=entries[lo],y=entries[hi-1];
      if(reverse) {
        put(back,x.r,y.re,true);
        stop=lo;
        if(i<stop) --pos;
      } else {
        put(forward,x.f,y.fe,false);
        i=hi;
        ++pos;
      }
    }
  }
};
struct Job {
  Spline s;
  StrokeStyle style;
  Cost cost{};
  Book plan{};
  N seen=0, visits=0;
  bool tried=false,lazy=true;
  void prepare() {
    tried=true;
    if(!(style.width>0) || !std::isfinite(style.width) || s.size()>4096 ||
       s.subpaths().size()!=1 || s.subpaths()[0].closed) return;
    for(const auto& c:s.curves()) {
      ++cost.scans;
      auto p=narrow(c.end());
      // Each interior curve contributes at least one step. The first
      // is never in the requested pair range: the trail's doubled
      // starting point can live in the head window. Exclude signed
      // zero substitutions when points merge.
      if((narrow(c.start())==p && (!lazy || &c!=s.curves().data())) || !p.x || !p.y) return;
    }
    plan.entries.resize(s.size()-1);
    cost.bytes=plan.bytes();
  }
  Path next(Span cut) {
    const auto a=cut.from.index,b=cut.to.index;
    if(b-a>=5) {
      if(!tried && seen>=s.size() && visits>=2) prepare();
      seen+=b-a+1;
      ++visits;
      if(!plan.entries.empty()) {
        const auto& src=s.curves();
        auto first=partial(src[a],cut.from.t,1), last=partial(src[b],0,cut.to.t);
        auto p=narrow(first.start()),q=narrow(last.end());
        if(manim_points_equal_2d(p.x,p.y,q.x,q.y)) ++cost.closed;
        else if(narrow(first.end())!=narrow(src[a].end())) ++cost.refused;
        else if(!plan.ensure(lazy?a+1:0,lazy?b-1:uint32_t(s.size()-1),s,style,cost)) {
          plan=Book{};
          ++cost.refused;
        } else {
          Path head,tail;
          append(head,first); append(head,src[a+1]);
          append(tail,src[b-1]); append(tail,last);
          Tape h(head,style,cost),t(tail,style,cost);
          Path result;
          auto put=[&](const std::vector<Point>& x,size_t l,size_t r,bool reverse=false) {
            check(l<=r && r<=x.size(),"span bounds");
            ++cost.spans;
            if(&x==&plan.forward || &x==&plan.back) cost.borrowed+=r-l;
            while(l<r) {
              auto p=x[reverse?--r:l++];
              if(result.empty()) result.move_to(p);
              else result.line_to(p);
            }
          };
          // Forward seam at first step of a+1, then b-1. Backward
          // seam before the first reversed step of b-1, then a+1.
          put(h.pts,0,h.marks[1].f);
          plan.visit(a+1,b-1,false,cost,put);
          put(t.pts,t.marks[0].f,t.marks[0].r);
          plan.visit(a+1,b-1,true,cost,put);
          put(h.pts,h.marks[1].r,h.pts.size());
          check(result.points().size()>=3,"short outline");
          result.close();
          ++cost.hits;
          return result;
        }
      }
    }
    auto out=reference(s,cut,style);
    cost.work+=cut.to.index-cut.from.index+1;
    cost.made+=out.points().size();
    return out;
  }
  void sample(Span cut) {
    traffic=&cost.candidate;
    auto p=next(cut);
    traffic=&cost.stock;
    auto truth=reference(s,cut,style);
    traffic=nullptr;
    cost.fresh+=cut.to.index-cut.from.index+1;
    cost.points+=truth.points().size();
    check(p.verbs()==truth.verbs() && p.points().size()==truth.points().size() &&
          (p.points().empty() || !std::memcmp(p.points().data(),truth.points().data(),p.points().size()*sizeof(Point))),
          "stroke bytes");
  }
  void print(std::string_view name) const {
    auto c=cost;
    std::cout<<name<<'\t'<<c.fresh<<'\t'<<c.work<<'\t'<<c.points<<'\t'<<c.made<<'\t'<<c.borrowed
             <<'\t'<<c.hits<<'\t'<<c.bytes<<'\t'<<c.builds<<'\t'<<c.closed<<'\t'<<c.scans<<'\t'<<c.refused<<'\t'<<c.spans<<'\t'<<c.probes
             <<'\t'<<c.stock.calls<<'\t'<<c.stock.bytes<<'\t'<<c.candidate.calls<<'\t'<<c.candidate.bytes<<std::endl;
    check(c.stock.calls && c.candidate.calls,"ordinary allocation capture");
  }
};
Path course(int n,int kind) {
  Path p;
  Point a{12,40};
  p.move_to(a);
  for(int i=1;i<=n;++i) {
    float x=i*3+12,y=float(40+std::sin(i*.037)*16);
    if(kind==0) { // moving graph trace, cubic corners
      Point b{x,y};
      p.cubic_to({a.x+1,(a.y*2+y)/3},{x-1,(y*2+a.y)/3},b);
      a=b;
    } else if(kind==1) { // alternating turns and internal reversals
      if(i%4==0) p.line_to({x,y});
      if(i%4==1) p.quad_to({x-2,y+4},{x,y});
      if(i%4==2) p.cubic_to({x-6,y+5},{x+5,y-5},{x,y});
      if(i%4==3) p.cubic_to({x-3,y+1},{x+2,y},{x,y});
    } else if(kind==2) { // cusp, return to start every 8 steps
      float u=12+float(i%8)*3;
      p.cubic_to({u+10,40},{u-10,40},{u,40});
    } else if(kind==3) p.line_to({x,40+float(i%2)});
    else p.line_to({x+float(i%2==0)*3,40});
  }
  return p;
}
void trial(std::string_view name,int kind,int mode,int length,int frames,StrokeStyle style) {
  Job j{Spline::of(to_path_d(course(length,kind))),style};
  std::mt19937 rng(2701);
  for(int i=0;i<frames;++i) {
    double end=double(i+1)/(frames+1);
    if(mode==1) end=.4+.6*(rng()%10000)/10000.;
    double start=mode==1?.35*(rng()%10000)/10000.:mode==2?std::max(0.,end-2./length):0.;
    j.sample(*trim_span(j.s,nullptr,start,end,TrimMode::Proportion));
  }
  j.print(name);
  if(mode==2 || frames<=2 || kind==4) check(!j.cost.hits && j.cost.work==j.cost.fresh,"bad admission");
  else {
    check(j.cost.hits>N(frames/2) && j.cost.borrowed>j.cost.points/2,"missing immutable stroke interior");
    check(j.cost.work*6<j.cost.fresh && j.cost.made*4<j.cost.points,"expensive end windows");
    check(j.cost.bytes<=1048576 && j.cost.builds>=1 && j.cost.builds<=N(length),"plan retention");
  }
}
void adversaries() {
  { // Reverse and disconnected seeks, then bridge across the runs.
    Job j{Spline::of(to_path_d(course(576,0))),{2,Cap::Round,Join::Miter}};
    j.sample({{0,.05},{301,.6}});
    j.sample({{102,.05},{432,.6}});
    for(unsigned i=0;i<57;++i) {
      unsigned a=(i*23%57)*10;
      j.sample({{a,.1},{a+7,.9}});
    }
    for(unsigned i=0;i<7;++i) j.sample({{i,.15},{575-i,.6}});
    j.print("fragmented");
    check(j.cost.hits==64 && j.cost.spans>1000,"fragmented seeks");
  }
  { // Oversized result: charge one attempted build and all fallbacks.
    Job j{Spline::of(to_path_d(course(2400,1))),{3,Cap::Butt,Join::Round}};
    for(unsigned i=0;i<5;++i) j.sample({{i,.1},{2399-i,.6}});
    j.print("overflow");
    check(!j.cost.hits && j.cost.builds==1 && j.cost.refused==1 && j.plan.entries.empty(),"retrying overflow");
  }
  { // Baked-trail shaped: first point doubled, expiry and a moving
    // last segment. Explicit Span input, not the StepTrail evaluator.
    auto d=to_path_d(course(576,3));
    d.points[0]=d.points[2]; d.points[1]=d.points[3];
    Job j{Spline::of(d),{2,Cap::Round,Join::Miter}};
    for(unsigned i=1;i<576;++i)
      for(double t:{0.,.25,.5,.75})
        j.sample({{i>96?i-96:0,0},{i,t}});
    j.print("doubled");
    check(j.cost.hits>2000,"lost doubled endpoint");
  }
  { // Zero width has no output, including caps.
    Job j{Spline::of(to_path_d(course(20,1))),{0,Cap::Round,Join::Miter}};
    for(unsigned k=0;k<6;++k) j.sample({{k,.2},{19,.7}});
    check(!j.cost.hits && !j.cost.made,"zero width");
  }
  { // partial(line,0,1) computes p0 + (p1-p0), not necessarily p1.
    auto d=to_path_d(course(72,3));
    d.points[0]=1e6; d.points[2]=1e-12;
    Job j{Spline::of(d),{1,Cap::Round,Join::Round}};
    for(unsigned k=20;k<65;++k) j.sample({{k%2,0.1},{k,.5}});
    check(j.cost.refused && j.cost.hits,"rounded seam");
  }
  { // The first and last pieces change shape, not just length.
    auto d=to_path_d(course(72,1));
    for(size_t i=0;i<d.points.size();++i) d.points[i]+=double(i%7)*1e-7;
    Job j{Spline::of(d),{2,Cap::Round,Join::Bevel}};
    ArcLengths lengths(j.s);
    for(unsigned i=0;i<101;++i)
      j.sample(*trim_span(j.s,&lengths,i*.003,.31+i*.006,TrimMode::ArcLength));
    check(j.cost.hits>80,"arc cuts");
  }
  for(auto cap:{Cap::Butt,Cap::Round,Cap::Square}) for(auto join:{Join::Bevel,Join::Round,Join::Miter}) {
    for(int kind:{1,2,3}) {
      Job j{Spline::of(to_path_d(course(72,kind))),{kind==3?.5f:5.f,cap,join,4}};
      for(unsigned i=0;i<64;++i) {
        for(double a:{0.,.5,std::nextafter(1.,0.),1.})
          for(double b:{0.,1e-15,.63,1.}) j.sample({{i,a},{i+7,b}});
      }
      check(j.cost.hits>500,"insufficient adversary exercise");
      if(kind==2) check(j.cost.closed,"implicit closure missed");
    }
  }
}
int test() {
  std::cout<<"input\tfresh_curves\tcurves\tfresh_points\tgenerated\tborrowed\tsplices\tbytes\tbuilds\tclosed\tscanned\trefused\tspans\tprobes\tstock_calls\tstock_bytes\tcalls\trequested_bytes\n";
  trial("trace",0,0,576,576,{2,Cap::Round,Join::Round});
  trial("seek",1,1,576,384,{3,Cap::Square,Join::Miter});
  trial("short",0,2,576,576,{2});
  trial("brief",1,1,576,2,{2});
  trial("repeat",4,0,576,384,{1});
  // Only cuts on the small straight front. Even a huge and twisty
  // tail must not be expanded (and not just refused once expanded).
  Path hidden=course(576,1);
  auto d=to_path_d(hidden);
  for(size_t k=1;k<190;++k) d.points[k]=1+k;
  for(bool lazy:{false,true}) {
    Job j{Spline::of(d),{3,Cap::Round,Join::Round}};
    j.lazy=lazy;
    for(unsigned i=0;i<150;++i) j.sample({{i%6,.1},{25+i%12,i/150.}});
    j.print(lazy?"limited":"speculate");
    if(lazy) {
      check(j.cost.made<j.cost.points,"expanded unused tail");
      check(j.cost.hits>90 && j.cost.spans<j.cost.hits*10,"poor demand plan");
    }
  }
  adversaries();
  return 0;
}
}
int main() {
  try { return palladion::curve::reveal::test(); }
  catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
