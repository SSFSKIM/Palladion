// Private CPU pick study. Input is the current opening overlay's
// validated strips, never the previous frame's colour key.
#include "palladion/render/tier0/resolve.h"
#include "coverage.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#ifdef PQ_STORE
#include <blake3.h>
#endif
#include <deque>
#include <iostream>
#include <random>
#include <stdexcept>
namespace palladion::render::tier0::point {
using U=uint32_t;
using N=uint64_t;
void check(bool b,const char* why) { if(!b) throw std::runtime_error(why); }
struct Cost {
  N queries=0,commands=0,alpha=0,mask=0,paints=0,ids=0,max_scan=0;
  N headers=0,offsets=0,compares=0;
  void print(const char* name,const StripBuffer& b) const {
    N bytes=4*(3*headers+commands+offsets+alpha+mask+paints+ids);
    std::cout<<name<<'\t'<<b.width<<'\t'<<b.height<<'\t'<<b.wide_w<<'\t'<<mode_name(b.mode)
             <<'\t'<<(b.sample_bits&255)<<'\t'<<b.stats.segments<<'\t'<<b.commands.size()/2
             <<'\t'<<b.data.size()<<'\t'<<queries<<'\t'<<commands<<'\t'<<max_scan<<'\t'<<alpha
             <<'\t'<<mask<<'\t'<<paints<<'\t'<<ids<<'\t'<<bytes<<'\t'<<headers<<'\t'<<offsets<<'\t'<<compares<<std::endl;
  }
};
U point_id(const StripBuffer& b,int x,int y,Cost& cost) {
  if(x<0 || x>=b.width || y<0 || y>=b.height) throw std::out_of_range("pick");
  ++cost.queries;
  ++cost.headers;
  const size_t tile=size_t(y/4)*b.tiles_x+x/b.wide_w;
  const U *tw=b.tiles.data()+tile*kTileWords;
  const U first=tw[0],count=tw[1],base=tw[2];
  const U lx=x%b.wide_w,ly=y%4,k=b.sample_bits&255;
  for(U i=count;i>0;--i) {
    const U* cmd=b.commands.data()+2*(size_t(first)+i-1);
    const U w=cmd[0],op=w&15,x0=(w>>4)&63,x1=(w>>10)&63;
    ++cost.commands;
    cost.max_scan=std::max(cost.max_scan,N(count-i+1));
    if(lx<x0 || lx>x1) continue;
    const size_t col=lx-x0;
    if(op==kOpAlpha) {
      ++cost.alpha; ++cost.offsets;
      U bits=b.data[size_t(base)+cmd[1]+2*col+1];
      if(!((bits>>(4*ly))&1)) continue;
    } else if(op==kOpMask) {
      ++cost.mask; ++cost.offsets;
      U bits=b.data[size_t(base)+cmd[1]+2*(4*col+ly)+(k>>5)];
      if(!((bits>>(k&31))&1)) continue;
    } else check(op==kOpFill,"invalid strip command");
    const auto& paint=b.paints[w>>16];
    ++cost.paints;
    if(paint.color[3]>0) {
      ++cost.ids;
      return paint.entity; // Zero is final for the overlay too.
    }
  }
  return 0;
}
struct XY { int x,y; };
std::vector<U> grouped(const StripBuffer& b,std::span<const XY> q,Cost& c) {
  struct Request { size_t tile,index; U lx,ly; };
  std::vector<Request> order;
  order.reserve(q.size());
  for(auto [x,y]:q) {
    if(x<0 || x>=b.width || y<0 || y>=b.height) throw std::out_of_range("pick");
    order.push_back({size_t(y/4)*b.tiles_x+x/b.wide_w,order.size(),U(x%b.wide_w),U(y%4)});
  }
  c.queries+=q.size();
  std::sort(order.begin(),order.end(),[&](const auto& a,const auto& z) {
    ++c.compares;
    return a.tile<z.tile;
  });
  std::vector<U> out(q.size());
  const U k=b.sample_bits&255;
  for(size_t lo=0,hi;lo<order.size();lo=hi) {
    U ids[64][4]{},pending[64]{};
    N active=0;
    const size_t tile=order[lo].tile;
    for(hi=lo;hi<order.size() && order[hi].tile==tile;++hi) {
      auto& r=order[hi];
      pending[r.lx]|=1u<<r.ly;
      active|=N{1}<<r.lx;
    }
    ++c.headers;
    const U *tw=b.tiles.data()+tile*kTileWords;
    const U first=tw[0],count=tw[1],base=tw[2];
    for(U i=count;active && i;--i) {
      const U* cmd=b.commands.data()+2*(size_t(first)+i-1);
      ++c.commands;
      c.max_scan=std::max(c.max_scan,N(count-i+1));
      const U w=cmd[0],op=w&15,x0=(w>>4)&63,x1=(w>>10)&63;
      N cols=active & (~N{0}<<x0) & (~N{0}>>(63-x1));
      if(!cols) continue;
      size_t addr=0;
      if(op!=kOpFill) { addr=size_t(base)+cmd[1]; ++c.offsets; }
      bool read=false;
      U id=0;
      for(;cols;cols&=cols-1) {
        const U x=std::countr_zero(cols);
        const size_t col=x-x0;
        U covered=0;
        if(op==kOpAlpha) {
          ++c.alpha;
          U bits=b.data[addr+2*col+1];
          for(U y=0;y<4;++y) covered|=((bits>>(4*y))&1)<<y;
          covered&=pending[x];
        } else if(op==kOpMask) {
          for(U m=pending[x];m;m&=m-1) {
            const U y=std::countr_zero(m);
            ++c.mask;
            U bits=b.data[addr+2*(4*col+y)+(k>>5)];
            covered|=((bits>>(k&31))&1)<<y;
          }
        } else {
          check(op==kOpFill,"invalid strip command");
          covered=pending[x];
        }
        if(!covered) continue;
        if(!read) {
          const auto& paint=b.paints[w>>16];
          ++c.paints;
          if(!(paint.color[3]>0)) break;
          id=paint.entity;
          ++c.ids;
          read=true;
        }
        for(U m=covered;m;m&=m-1) ids[x][std::countr_zero(m)]=id;
        pending[x]&=~covered;
        if(!pending[x]) active&=~(N{1}<<x);
      }
    }
    for(size_t j=lo;j<hi;++j) {
      auto& r=order[j];
      out[r.index]=ids[r.lx][r.ly];
    }
  }
  return out;
}
curve::Path rect(float x,float y,float w,float h) {
  curve::Path p;
  p.move_to({x,y}).line_to({x+w,y}).line_to({x+w,y+h}).line_to({x,y+h}).close();
  return p;
}
struct Fixture {
  DisplayList list;
  std::deque<curve::Path> paths;
  Fixture(int w,int h):list{w,h,{}} {}
  void add(curve::Path p,U id,float a=1,FillRule r=FillRule::NonZero) {
    paths.push_back(std::move(p));
    list.draws.push_back({&paths.back(),{},{a,0,0,a},r,id});
  }
};
#include "cold.h"
#include "batch.h"
struct Trial {
  ThreadPool pool{1};
  StripBuilder builder{pool};
  StripBuffer b;
  Overlay truth;
  void build(const Fixture& f,Config cfg={}) {
    builder.build(f.list,cfg,b);
    resolve(b,pool,truth);
  }
  U sample(int x,int y,Cost& c) const {
    U id=point_id(b,x,y,c);
    check(id==truth.entity[y*b.width+x],"point differs from resolve");
    return id;
  }
  Cost scan() const {
    Cost c;
    for(int y=0;y<b.height;++y) for(int x=0;x<b.width;++x) sample(x,y,c);
    return c;
  }
  Cost verify(const std::vector<XY>& q) {
    Cost c;
    auto ids=grouped(b,q,c);
    check(ids.size()==q.size(),"lost query");
    for(size_t i=0;i<q.size();++i)
      check(ids[i]==truth.entity[q[i].y*b.width+q[i].x],"grouped pick");
    return c;
  }
  Cold cold(const Fixture& f,Config cfg,std::span<const XY> q={}) {
    Cold c;
    auto test=[&](int x,int y) {
      auto v=c.query(f.list,cfg,pool,x,y);
      check(v==truth.entity[y*b.width+x],"direct winding");
    };
    if(q.empty()) {
      for(int y=0;y<b.height;++y) for(int x=0;x<b.width;++x) test(x,y);
    } else for(auto [x,y]:q) test(x,y);
    return c;
  }
  Batch batch(const Fixture& f,Config cfg,std::span<const XY> q,const char* label=nullptr) {
    Batch bat;
    auto ids=bat.pick(f.list,cfg,pool,q);
    Batch plain{false};
    check(ids==plain.pick(f.list,cfg,pool,q),"occupancy changed winners");
    if(label) plain.print(label,b,q.size());
    check(ids.size()==q.size(),"cold selection length");
    for(size_t i=0;i<q.size();++i) check(ids[i]==truth.entity[q[i].y*b.width+q[i].x],"cold selection ID");
    if(label) bat.print(label,b,q.size());
    if(label && std::strcmp(label,"scatter")==0) check(3*bat.comparisons<plain.comparisons && 2*bat.skipped>bat.rows,"paying for empty bands");
    check(bat.draws<=f.list.draws.size() && bat.segs<=b.stats.segments,"repeated draw work");
    return bat;
  }
  void controls() {
    Fixture f(67,9);
    f.add(rect(0,0,66,9),31);
    f.add(rect(10,0,9,9),0,.5f);
    f.add(rect(20,0,9,9),44,0);
    f.add(rect(30,0,9,9),45,0x1p-30f);
    // At x=40 the left edge goes directly through the standard
    // sample. The next float to its left is inside instead.
    f.add(rect(40.375f,0,8,4),61);
    f.add(rect(std::nextafter(40.375f,0.f),4,8,4),62);
    build(f);
    Cost c;
    check(sample(0,0,c)==31 && sample(11,2,c)==0 && sample(20,1,c)==31 &&
          sample(30,1,c)==45 && sample(40,0,c)==31 && sample(40,4,c)==62,"endpoint semantics");
    cold(f,{});
    Batch repeated;
    const std::array<XY,1> origin{{{0,0}}};
    check(repeated.pick(f.list,{},pool,origin).at(0)==31,"first batch");
    auto prior=truth;
    auto old=b;
    f.list.draws[0].entity=77;
    build(f);
    check(prior.rgba==truth.rgba && prior.alpha_at==truth.alpha_at && prior.entity!=truth.entity,
          "same colour witness");
    check(b.tiles==old.tiles && b.commands==old.commands && b.data==old.data,"changed geometry");
    check(repeated.pick(f.list,{},pool,origin).at(0)==77,"stale batch retirement");
    check(point_id(old,0,0,c)==31 && sample(0,0,c)==77,"stale entity");
    scan();
    verify({{0,0},{66,8},{0,0},{30,1},{40,4},{40,0},{0,0},{11,2}});
    verify({});
    batch(f,{},std::array<XY,8>{{{30,1},{66,8},{0,0},{11,2},{40,0},{40,4},{11,2},{20,1}}});
    batch(f,{},{});
    bool outside=false;
    try { batch(f,{},std::array<XY,1>{{{67,0}}}); } catch(const std::invalid_argument&) { outside=true; }
    check(outside,"invalid selection");
    bool refused=false;
    try { point_id(b,67,0,c); } catch(const std::out_of_range&) { refused=true; }
    check(refused,"outside frame");
    Fixture empty(17,3);
    build(empty);
    check(!scan().ids,"empty");
    cold(empty,{});
    Fixture hard(75,31);
    hard.add(rect(-9000,0,18000,30),72);
    curve::Path p;
    for(int j=0;j<22;++j)
      p.move_to({-12000,3.f}).line_to({12000,3.25f}).line_to({40,27}).close();
    hard.add(std::move(p),98,.25f);
    build(hard);
    auto h=cold(hard,{});
    h.print("steep",b);
    std::vector<XY> steep;
    for(int y=0;y<b.height;++y) for(int x=0;x<b.width;++x) steep.push_back({x,y});
    batch(hard,{},steep,"steep");
    check(h.near && h.far && h.edge && h.gap,"missing winding cases");
  }
  void mixed() {
    Fixture f(259,103);
    std::mt19937 g(8492);
    for(U i=0;i<168;++i) {
      float x=float(g()%282)-30.f,y=float(g()%124)-18.f;
      curve::Path p;
      p.move_to({x+.125f,y}).cubic_to({x+33,y+8},{x-10,y+12},{x+17,y+35})
       .line_to({x+23,y+5}).close();
      if(i%4==0) p.move_to({x+4,y+6}).line_to({x+10,y+22}).line_to({x+16,y+10}).close();
      f.add(std::move(p),i%13==0?0:i+1,i%17==0?0.f:i%7==0?0x1p-30f:.375f,
            i%2==0?FillRule::EvenOdd:FillRule::NonZero);
    }
    auto ps=standard_4x();
    std::array<SamplePosition,4> other{ps[3],ps[1],ps[0],ps[2]};
    auto rotated=make_pattern(other);
    for(auto m:{Mode::Hybrid64,Mode::Analytic,Mode::Mask64})
      for(int w:{8,16,32,64}) for(auto sp:{&standard_pattern(),static_cast<const SamplePattern*>(&rotated)}) {
        build(f,{m,w,sp});
        auto c=scan();
        if((m==Mode::Hybrid64 && w==64) || (m==Mode::Mask64 && w==8))
          cold(f,{m,w,sp}).print("mixed",b);
        std::vector<XY> all;
        for(int x=258;x>=0;--x) for(int y=0;y<103;++y) all.push_back({x,y});
        auto g=verify(all);
        if(m!=Mode::Analytic) batch(f,{m,w,sp},all,w==64?"mixed":nullptr);
        if(w==64 && m==Mode::Hybrid64) g.print("mixed_group",b);
        if(m==Mode::Hybrid64) check(c.alpha && c.mask,"both encodings");
        if(w==64 || (w==8 && m==Mode::Hybrid64)) c.print("mixed",b);
      }
  }
  static void backdrop(Fixture& f) {
    f.add(rect(-1,-1,1930,1090),19);
    for(int i=0;i<2000;++i) {
      float x=float(37*i%1919),y=float(379*i%1079);
      f.add(rect(x+.25f,y+.125f,29.75f,38.25f),i+1,.5f);
    }
    // Deep tile, frontmost commands miss the left edge.
    for(int i=0;i<512;++i) f.add(rect(970.125f,540.125f,3,3),3000+i,.25f);
  }
  void workload() {
    Fixture f(1920,1080);
    backdrop(f);
    build(f);
    Cost click,deep,box,scatter;
    sample(971,541,click);
    sample(960,541,deep);
    std::vector<XY> r,s;
    for(int j=0;j<16;++j) for(int i=0;i<16;++i) {
      sample(960+i,536+j,box);
      r.push_back({960+i,536+j});
    }
    std::mt19937 rng(11);
    for(int i=0;i<4096;++i) {
      int x=rng()%1920,y=rng()%1080;
      sample(x,y,scatter);
      s.push_back({x,y});
    }
    check(click.commands==1 && deep.commands>=512,"need short and long scans");
    click.print("click",b); deep.print("deep",b); box.print("box",b); scatter.print("scatter",b);
    auto u=cold(f,{},std::array<XY,1>{{{971,541}}});
    u.print("click",b);
    check(u.flattened==1,"did not retire");
    cold(f,{},std::array<XY,1>{{{960,541}}}).print("deep",b);
    cold(f,{},r).print("box",b);
    cold(f,{},s).print("scatter",b);
    auto one=batch(f,{},std::array<XY,1>{{{971,541}}},"click");
    check(one.draws==1 && one.flats==1,"failed to retire");
    batch(f,{},std::array<XY,1>{{{960,541}}},"deep");
    auto boxpick=batch(f,{},r,"box");
    auto sparse=batch(f,{},s,"scatter");
    check(boxpick.segs*3<b.stats.segments && sparse.segs<=b.stats.segments,"box or scatter build");
    auto g=verify(r);
    g.print("box_group",b); verify(s).print("scatter_group",b);
    check(g.headers==4 && g.commands*10<box.commands && g.mask<=box.mask,"repeated box search");
  }
};
}
#if defined(PQ_REACH)
#include "reach.h"
#elif defined(PQ_SHEET)
#include "sheet.h"
#else
int main() {
  try {
    std::cout<<"case\tw\th\ttile_w\tmode\tbit\tsegments\tsection_commands\tdata_words\tqueries\tcommands\tmax_scan\talpha\tmask\tpaint_alpha\tids\tlogical_bytes\theaders\toffsets\tcomparisons\n";
    palladion::render::tier0::point::Trial t;
    t.controls(); t.mixed(); t.workload();
  } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
#endif
