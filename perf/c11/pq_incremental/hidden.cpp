#include <span>
#include <bitset>
// Hidden motion in Hybrid64: the foreground may still observe a
// prefix through the class of a 4x4 tile, before any compositing.
#include <chrono>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include "coverage.h"
#include "palladion/render/tier0/resolve.h"
namespace palladion::pq::hidden {
using namespace render::tier0;
using curve::Path;
using U=uint32_t;
using N=uint64_t;
void check(bool ok,const char* reason) { if (!ok) throw std::runtime_error(reason); }
constexpr int W=256,H=144,nx=W/4,ny=H/4,Q=32,T=4*Q;
struct Rect { int l,t,r,b; };
struct Track {
  Rect base,velocity;
  Rect at(int k) const {
    auto [x,y,u,v]=velocity;
    return {base.l+x*k,base.t+y*k,base.r+u*k,base.b+v*k};
  }
};
struct Film {
  DisplayList list{W,H,{}};
  std::vector<Path> paths;
  Film(size_t count) { paths.reserve(count+2); }
  void add(Rect z,U id,std::array<float,4> color) {
    auto& p=paths.emplace_back();
    float l=float(z.l)/Q,r=float(z.r)/Q,t=float(z.t)/Q,b=float(z.b)/Q;
    p.move_to({l,t}).line_to({r,t}).line_to({r,b}).line_to({l,b}).close();
    list.draws.push_back({&p,{},color,FillRule::NonZero,id});
  }
  void front(float opacity,int k) {
    add({-T,-T,W*Q+T,H*Q+T},700,{.125f,.25f,.25f,opacity});
    int x=100*Q+11+(k%4);
    add({x,7*Q,x+19*Q,131*Q},701,{.875f,.625f,.75f,1.f});
  }
};
struct Diff {
  N pixels=0,rgb=0,maxcode=0;
  void add(const Overlay& a,const Overlay& b) {
    check(a.alpha_at==b.alpha_at && a.entity==b.entity,"sample alpha or pick mismatch");
    for (size_t k=0;k<a.rgba.size();k+=4) {
      pixels+=std::memcmp(&a.rgba[k],&b.rgba[k],16)!=0;
      int d=0;
      for (int j=0;j<3;++j)
        d=std::max(d,std::abs(int(a.rgba[k+j]*255+.5f)-int(b.rgba[k+j]*255+.5f)));
      rgb+=d!=0;
      maxcode=std::max(maxcode,N(d));
    }
  }
};
using Field=std::array<uint16_t,nx*ny>;
#include "pq-hidden.inc"

// A 96-position linear program in 1/32 px ticks. The output changes
// when a side starts or stops touching a strip or a 4px column.
constexpr int duration=96,limit=512;
struct Cells {
  int l,r,top,base,last,left0,right0;
  explicit Cells(Rect z):l(z.l/T),r(z.r/T),top(z.t/T),base(z.b/T),
      last((z.b-1)/T),left0((z.l-1)/T),right0((z.r-1)/T) {}
  N apply(Field& f,int delta) const {
    N work=0;
    auto add=[&](int j,int i) {
      auto& v=f[j*nx+i];
      check(delta>0?v<limit:v>0,"count range");
      v=uint16_t(v+delta);
      ++work;
    };
    for (int j=top;j<=base;++j) {
      if (j==top || j==base) {
        // The horizontal edge includes both endpoints. A vertical
        // edge ending at the strip top does not enter this strip.
        for (int i=j<=last?left0:l;i<=r;++i) add(j,i);
      } else {
        for (int i=left0;i<=l;++i) add(j,i);
        for (int i=std::max(l+1,right0);i<=r;++i) add(j,i);
      }
    }
    return work;
  }
};

bool valid(Rect r) {
  return r.l>0 && r.l<r.r && r.r<W*Q && r.t>0 && r.t<r.b && r.b<H*Q;
}
struct Calendar {
  Field field{};
  std::array<int,duration> head;
  std::array<int,limit> next,previous;
  N events=0,visits=0,steps=0,divisions=0,cleared=0,restarts=0;
  int expected=-1;
  bool accepted=false;
  std::span<const Track> tracks;
  explicit Calendar(std::span<const Track> paths):tracks(paths) {
    if (paths.empty() || paths.size()>limit) return;
    for (auto& p:paths) {
      auto [l,t,r,b]=p.velocity;
      for (int d:{l,t,r,b}) if (d < -256 || d>256) return;
      if (!valid(p.base) || !valid(p.at(duration-1))) return;
    }
    accepted=true;
  }
  void enter(int i,int k) {
    ++events;
    auto& track=tracks[i];
    Rect z=track.at(k);
    visits+=Cells(z).apply(field,+1);
    previous[i]=k;
    int when=duration;
    auto watch=[&](int x,int step) {
      if (!step) return;
      ++divisions;
      int d=step>0?(T-1-x%T)/step+1:(x%T)/(-step)+1;
      when=std::min(when,k+d);
    };
    Rect v=track.velocity;
    watch(z.l,v.l); watch(z.l-1,v.l);
    watch(z.r,v.r); watch(z.r-1,v.r);
    watch(z.t,v.t); watch(z.b,v.b); watch(z.b-1,v.b);
    if (when<duration) { next[i]=head[when]; head[when]=i; }
  }
  void seek(int k) {
    check(k>=0 && k<duration && accepted,"outside proof");
    ++steps;
    if (expected!=k) {
      ++restarts;
      field.fill(0);
      head.fill(-1);
      cleared+=sizeof(field)+sizeof(head);
      for (int i=0;i<int(tracks.size());++i) enter(i,k);
    } else {
      for (int i=head[k];i>=0;) {
        int j=next[i];
        visits+=Cells(tracks[i].at(previous[i])).apply(field,-1);
        enter(i,k);
        i=j;
      }
    }
    expected=k+1;
  }
};

void same(const StripBuffer& ref,const StripBuffer& got,const Overlay& fresh,ThreadPool& pool) {
  check(ref.tiles.size()==got.tiles.size(),"grid");
  for (size_t i=3;i<ref.tiles.size();i+=4) check(ref.tiles[i]==got.tiles[i],"class change");
  Overlay result;
  resolve(got,pool,result);
  check(!std::memcmp(fresh.rgba.data(),result.rgba.data(),fresh.rgba.size()*4) &&
        !std::memcmp(fresh.alpha_at.data(),result.alpha_at.data(),fresh.alpha_at.size()*4) &&
        fresh.entity==result.entity,"observable mismatch");
}

void trial(const char* name,const std::vector<Track>& paths,int stride=1,bool reveal=false) {
  ThreadPool pool(1);
  StripBuilder builder(pool);
  Shadow after(pool),compiled(pool);
  Calendar plan(paths);
  check(plan.accepted,"invalid program");
  Diff delta;
  N analytic=0,refresh=0,fresh_commands=0,visible_commands=0,fallbacks=0,overflow=0;
  int wrong=0;
  for (int q=0;q<duration;++q) {
    int k=q*stride%duration;
    float opacity=(reveal && k>=32 && k<64)?.75f:1;
    Film full(paths.size()),front(0);
    U id=0;
    for (auto& p:paths) {
      ++id;
      full.add(p.at(k),id,{.5f,.125f,0,.625f});
    }
    full.front(opacity,k); front.front(opacity,k);
    StripBuffer ref;
    Overlay fresh;
    builder.build(full.list,{},ref);
    resolve(ref,pool,fresh);
    fresh_commands+=ref.stats.commands; overflow+=fresh.overflows;
    StripBuffer selected;
    if (opacity!=1) {
      ++fallbacks;
      builder.build(full.list,{},selected);
    } else {
      plan.seek(k);
      Field check_field{};
      for (auto& p:paths) analytic+=Cells(p.at(k)).apply(check_field,+1);
      check(check_field==plan.field,"event mismatch");
      refresh+=paths.size();
      after.erased=unsigned(paths.size());
      StripBuffer late;
      after.build(full.list,{},late);
      same(ref,late,fresh,pool);
      compiled.hidden=&plan.field;
      compiled.build(front.list,{},selected);
      check(late.stats.commands==selected.stats.commands,"different suffix");
      StripBuffer naive;
      Overlay rejected;
      builder.build(front.list,{},naive); resolve(naive,pool,rejected);
      N before=delta.pixels;
      delta.add(fresh,rejected);
      wrong+=delta.pixels!=before;
    }
    same(ref,selected,fresh,pool);
    visible_commands+=selected.stats.commands;
  }
  check(after.prefix_tiles==analytic,"touch accounting");
  if (stride==1 && !reveal && paths.size()>100)
    check(plan.events<refresh,"no temporal skipping");
  std::cout<<name<<'\t'<<paths.size()<<'\t'<<fallbacks<<'\t'<<after.prefix_rows
           <<'\t'<<after.prefix_pieces<<'\t'<<analytic<<'\t'<<refresh<<'\t'<<plan.events
           <<'\t'<<plan.visits<<'\t'<<plan.divisions<<'\t'<<plan.restarts<<'\t'<<plan.cleared
           <<'\t'<<plan.steps*nx*ny<<'\t'<<sizeof(plan)<<'\t'<<fresh_commands<<'\t'<<visible_commands
           <<'\t'<<wrong<<'\t'<<delta.pixels<<'\t'<<delta.rgb<<'\t'<<delta.maxcode<<'\t'<<overflow<<'\n';
}

std::vector<Track> field(bool fast) {
  std::vector<Track> paths;
  for (int i=0;i<192;++i) {
    int x=(i*71%150+20)*Q+i%32, y=(i*19%87+20)*Q+(i*13%32);
    int dx=i%7-3,dy=(i/5)%5-2;
    if (fast) { x=(i%15+4)*Q; dx=64; }
    paths.push_back({{x,y,x+16*Q+(i%5),y+12*Q},{dx,dy,dx+(i%3)-1,dy-(i%2)}});
  }
  return paths;
}
void run() {
  std::cout<<"case\ttracks\tfallback\tprefix_rows\tprefix_pieces\trebuild_touches\trebuild_boxes"
             "\tevents\tupdates\tdivisions\tresets\treset_bytes\tmerges\tstate"
             "\tfull_commands\tselected_commands\twrong_frames\twrong_pixels\trgb8\tworst\toverflows\n";
  trial("witness",{{{102*Q,41*Q,115*Q,109*Q},{}}});
  trial("seams",{{{31*T,4*T,31*T+1,4*T+1},{-1,1,2,2}},
                 {{102*Q,41*Q,115*Q,109*Q},{-4,-1,2,3}}});
  trial("slow",field(false));
  trial("seek",field(false),37);
  trial("reveal",field(false),1,true);
  trial("fast",field(true));
  auto bad=field(false);
  bad[0].velocity.r=-250;
  check(!Calendar(bad).accepted,"inverted deformation");
  const Track legal=bad.at(1);
  bad.assign(limit,legal);
  check(Calendar(bad).accepted,"capacity boundary");
  bad.push_back(legal);
  check(!Calendar(bad).accepted,"budget");
}
using State=std::bitset<128>;
using Times=std::bitset<duration>;
struct Dependence {
  std::array<U,128> cells{};
  std::array<Times,128> active{};
  U n=0;
  N tests=0,planes=0,divisions=0,ranges=0;
  explicit Dependence(Rect front) {
    Field f{};
    Cells(front).apply(f,1);
    for (U i=0;i<f.size();++i) if (f[i]) {
      check(n<cells.size(),"frontier budget");
      cells[n++]=i;
    }
  }
  State query(int k) const {
    State out;
    for (U i=0;i<n;++i) out[i]=active[i][k];
    return out;
  }
  void install(const State& state,Field& field) const {
    for (U i=0;i<n;++i) field[cells[i]]=state[i]?1:0;
  }
  void compile(const std::vector<Track>&);
};
// On a cell containing an edge of the single top rectangle, one
// additional draw switches the arithmetic. Invert each of the four
// edge/cell overlap predicates over the integer clock.
void Dependence::compile(const std::vector<Track>& tracks) {
  for (U j=0;j<n;++j) {
    int x=int(cells[j]%nx)*T,y=int(cells[j]/nx)*T;
    auto& hit=active[j];
    for (const auto& p:tracks) {
      if (hit.all()) break;
      ++tests;
      auto a=p.base,d=p.velocity;
      int lo=0,hi=0;
      auto le=[&](int b,int step,int bound) {
        ++planes;
        if (step>0 && b<=bound) {
          ++divisions;
          hi=std::min(hi,(bound-b)/step);
        } else if (step<0 && b>bound) {
          ++divisions;
          lo=std::max(lo,(b-bound-step-1)/(-step));
        } else if (b>bound) return false;
        return lo<=hi;
      };
      auto mark=[&]() {
        ++ranges;
        Times bits;
        bits.set(); bits>>=(duration-1-hi+lo);
        hit|=bits<<lo;
      };
      auto horizontal=[&](int b,int v) {
        lo=0; hi=duration-1;
        if (le(b,v,y+T-1) && le(-b,-v,-y) && le(a.l,d.l,x+T-1) && le(-a.r,-d.r,-x)) mark();
      };
      auto vertical=[&](int b,int v) {
        lo=0; hi=duration-1;
        if (le(b,v,x+T) && le(-b,-v,-x) && le(a.t,d.t,y+T-1) && le(-a.b,-d.b,-y-1)) mark();
      };
      horizontal(a.t,d.t); horizontal(a.b,d.b);
      vertical(a.l,d.l); vertical(a.r,d.r);
    }
  }
}
void fixed(const char* name,const std::vector<Track>& paths,int stride=1) {
  ThreadPool pool(1);
  StripBuilder builder(pool);
  Shadow candidate(pool);
  Calendar control(paths);
  check(control.accepted,"invalid interval");
  int x=100*Q+11;
  Dependence plan({x,7*Q,x+19*Q,131*Q});
  plan.compile(paths);
  Field hints{};
  candidate.hidden=&hints;
  Overlay retained;
  State previous;
  int repeats=0,actual=0,all_class=0,wrong=0;
  N baseline=0,made=0,calls=0;
  std::vector<U> last_class;
  std::vector<float> last;
  for (int q=0;q<duration;++q) {
    int k=q*stride%duration;
    control.seek(k);
    Film full(paths.size()),visible(0);
    U id=0;
    for (auto& p:paths) full.add(p.at(k),++id,{.5f,.125f,0,.625f});
    full.front(1,0); visible.front(1,0);
    StripBuffer fresh;
    Overlay ref;
    builder.build(full.list,{},fresh);
    resolve(fresh,pool,ref);
    auto key=plan.query(k);
    for (U i=0;i<plan.n;++i)
      check(key[i]==bool(control.field[plan.cells[i]]),"temporal contact error");
    if (q && key==previous) ++repeats;
    else {
      plan.install(key,hints);
      StripBuffer sb;
      candidate.build(visible.list,{},sb);
      resolve(sb,pool,retained);
      ++calls;
      made+=sb.stats.commands;
    }
    previous=key;
    check(!std::memcmp(ref.rgba.data(),retained.rgba.data(),ref.rgba.size()*4) &&
          ref.alpha_at==retained.alpha_at && ref.entity==retained.entity,"wrong reuse");
    baseline+=fresh.stats.commands;
    std::vector<U> mode;
    for (size_t i=3;i<fresh.tiles.size();i+=4) mode.push_back(fresh.tiles[i]);
    all_class+=q && mode==last_class;
    last_class=std::move(mode);
    bool equal=q && !std::memcmp(last.data(),ref.rgba.data(),ref.rgba.size()*4);
    actual+=equal;
    wrong+=!equal && q;
    last=ref.rgba;
  }
  check(repeats<=actual,"false holds");
  std::cout<<name<<'\t'<<paths.size()<<'\t'<<plan.n<<'\t'<<plan.tests
           <<'\t'<<plan.planes<<'\t'<<plan.divisions<<'\t'<<plan.ranges
           <<'\t'<<sizeof(plan)<<'\t'<<all_class<<'\t'<<repeats<<'\t'<<actual
           <<'\t'<<wrong<<'\t'<<baseline<<'\t'<<made<<'\t'<<calls<<'\n';
}

void observe() {
  std::cout<<"case\ttracks\tfrontier\ttrack_tests\tplanes\tdivisions\tranges\tplan_bytes"
             "\tclass_holds\tproved_holds\ttrue_holds\tchanged\tfull_commands\tissued_commands\tissued\n";
  fixed("cross",{{{102*Q,41*Q,115*Q,109*Q},{-3,0,-2,1}}});
  fixed("slow",field(false));
  fixed("seek",field(false),37);
  fixed("fast",field(true));
  auto saturated=field(false);
  saturated.insert(saturated.begin(),Track{{100*Q+2,7*Q,116*Q+20,131*Q},{1,0,1,0}});
  fixed("shield",saturated);
}
}
int main(int argc,char** argv) try {
  if (argc==1) palladion::pq::hidden::run();
  else if (argc==2 && std::string_view(argv[1])=="--fixed") palladion::pq::hidden::observe();
  else return 2;
}
catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
