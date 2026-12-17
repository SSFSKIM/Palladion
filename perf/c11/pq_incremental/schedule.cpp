// Bounded U8 scheduling model. No graph or consumer changes.
#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/strips.h"
#include <algorithm>
#include <array>
#include <bit>
#include <iostream>
#include <stdexcept>
#include <tuple>
namespace {
using namespace palladion::render::tier0;
using U=uint32_t;
using N=uint64_t;
using Trace=std::array<U,8>;
using Weights=std::array<N,8>;
void check(bool x,const char* why) { if(!x) throw std::runtime_error(why); }
constexpr Trace returns={0,1,2,2,3,2,0,1}, single={0,1,2,3,4,5,6,3}, nested={0,1,2,3,2,3,1,0};
struct Plan {
  U emit=0,pins=0,planes=0;
  Trace slot{};
};
U bit(U i) { return 1u<<i; }
U firsts(const Trace& t) {
  U seen=0,out=0;
  for(U k=0;k<8;++k) {
    check(t[k]<8,"pose");
    if(!(seen&bit(t[k]))) out|=bit(k);
    seen|=bit(t[k]);
  }
  return out;
}
N tests(const Trace& t,const Weights& w,U emits) {
  N n=0;
  for(U k=0;k<8;++k) if(emits&bit(k)) n+=w[t[k]];
  return n;
}

// An emit at step i starts a whole new value. Carry it through its
// last hit before the next emit, including that hit's entire read.
Plan place(const Trace& t,U emit,U pins) {
  Plan p{emit,pins};
  // Reserve distinct planes throughout for the immutable retry set.
  U dedicated=std::popcount(pins);
  Trace end{}; // exclusive end of a private interval
  Trace owner{};
  p.planes=dedicated;
  for(U i=0;i<8;++i) {
    U v=t[i];
    if(emit&bit(i)) {
      U slot=0;
      if(pins&bit(i)) slot=std::popcount(pins&(bit(i)-1));
      else {
        slot=dedicated;
        while(slot<p.planes && end[slot]>i) ++slot;
        if(slot==p.planes) ++p.planes;
        end[slot]=i+1;
        for(U j=i+1;j<8;++j) if(t[j]==v) {
          if(emit&bit(j)) break;
          end[slot]=j+1;
        }
      }
      owner[v]=slot;
    }
    p.slot[i]=owner[v];
  }
  return p;
}

// A scheduled step's position isn't its pose identity. Verify the
// physical slot owner at each read even when a retry skips a write.
bool replay(const Trace& t,const Plan& p,U carry) {
  Trace owner;
  owner.fill(~0u);
  if(carry&~p.pins) return false;
  for(U i=0;i<8;++i) if(carry&bit(i)) owner[p.slot[i]]=t[i];
  for(U i=0;i<8;++i) {
    U s=p.slot[i];
    if(s>=p.planes) return false;
    if((p.emit&bit(i)) && !(carry&bit(i))) owner[s]=t[i];
    if(owner[s]!=t[i]) return false;
  }
  return true;
}

Plan choose(const Trace& t,const Weights& w,U budget,bool weighted) {
  Plan best{};
  U required=firsts(t);
  // First optimize cold production at the stated capacity. Ties
  // prefer fewer planes, then less re-emission at the latest cut.
  auto score=[&](const Plan& p) {
    N writes=std::popcount(p.emit),work=tests(t,w,p.emit);
    U late=p.emit&~p.pins;
    N retry=std::popcount(late),again=tests(t,w,late);
    return std::tuple{weighted?work:writes,weighted?writes:work,p.planes,
                      weighted?again:retry,weighted?retry:again,p.emit,p.pins};
  };
  for(U emit=required;emit<256;emit=(emit+1)|required) {
    U poses=0;
    for(U k=0;k<8;++k) if((emit&~required)&bit(k)) poses|=bit(t[k]);
    // No carry from an aliased slot. Here, only a first use
    // written once before the last step may have a private pin.
    U eligible=required&127;
    for(U k=0;k<8;++k) if(poses&bit(t[k])) eligible&=~bit(k);
    for(U pins=eligible;;pins=(pins-1)&eligible) {
      auto p=place(t,emit,pins);
      if(p.planes<=budget && (!best.planes || score(p)<score(best))) best=p;
      if(!pins) break;
    }
  }
  check(best.planes && replay(t,best,0),"impossible schedule");
  return best;
}

// Independent cost oracle: enumerate resident sets rather than
// choosing visit gaps. Hits never need a new write. On a miss
// the current plane also has to fit during this step's read.
std::pair<N,N> optimum(const Trace& t,const Weights& w,U budget,bool weighted) {
  using Pair=std::pair<N,N>;
  constexpr Pair inf{~N{},~N{}};
  std::array<Pair,256> a,b;
  a.fill(inf); a[0]={0,0};
  for(auto v:t) {
    b.fill(inf);
    for(U live=0;live<256;++live) if(a[live]!=inf) {
      auto cost=a[live];
      if(live&bit(v)) b[live]=std::min(b[live],cost);
      else {
        cost.first+=weighted?w[v]:1;
        cost.second+=weighted?1:w[v];
        U more=live|bit(v);
        if(U(std::popcount(live))<budget) b[more]=std::min(b[more],cost);
        else for(U m=live;m;m&=m-1) {
          U next=more^bit(std::countr_zero(m));
          b[next]=std::min(b[next],cost);
        }
      }
    }
    a=b;
  }
  return *std::min_element(a.begin(),a.end());
}
void row(const char* label,const Trace& t,const Weights& w,const char* kind,U budget,const Plan& p) {
  std::cout<<label<<'\t'<<kind<<'\t'<<budget<<'\t'<<p.planes<<'\t';
  for(auto s:p.slot) std::cout<<s;
  std::cout<<'\t'<<p.emit<<'\t'<<p.pins<<'\t'<<std::popcount(p.emit)<<'\t'<<tests(t,w,p.emit);
  for(U cut=0;cut<8;++cut) {
    U carried=p.pins&(bit(cut)-1);
    check(replay(t,p,carried),"stale retry");
    U again=p.emit&~carried;
    U peak=p.planes+std::popcount(p.pins&~carried);
    std::cout<<'\t'<<std::popcount(again)<<'\t'<<tests(t,w,again)<<'\t'<<peak;
  }
  std::cout<<'\n';
}
void study(const char* label,const Trace& t,const Weights& w) {
  U first=firsts(t),n=std::popcount(first);
  auto stored=place(t,first,first&127);
  check(stored.planes==n,"stored size");
  row(label,t,w,"store",n,stored);
  for(U budget=1;budget<=n;++budget) for(bool weighted:{false,true}) {
    auto p=choose(t,w,budget,weighted);
    N a=std::popcount(p.emit),b=tests(t,w,p.emit);
    check(optimum(t,w,budget,weighted)==(weighted?std::pair{b,a}:std::pair{a,b}),"not optimal");
    row(label,t,w,weighted?"tests":"writes",budget,p);
  }
}
void controls() {
  Weights w={1,100,1,1,1,1,1,1};
  auto one=choose(returns,w,1,false);
  check(std::popcount(one.emit)==7,"one-slot rematerialization");
  check(std::popcount(choose(returns,w,3,false).emit)==5,"live-through pose");
  check(std::popcount(choose(returns,w,4,false).emit)==4,"retained distinct");
  auto pair=choose(single,w,2,false);
  check(std::popcount(pair.emit)==7 && pair.planes==2,"single repeat interval");
  auto count=choose(nested,w,2,false), weighted=choose(nested,w,2,true);
  check(std::popcount(count.emit)==6 && std::popcount(weighted.emit)==7 &&
        !(weighted.emit&(1u<<6)),"weighted conflict");
  auto stale=pair;
  stale.slot[4]=pair.slot[3]; // overwrite interval [3,7] before its final read
  check(!replay(single,stale,0),"stale slot accepted");
  auto stored=place(single,firsts(single),127);
  check(replay(single,stored,127) && !replay(single,pair,127),"carried recycled contents");
}

N measure(const palladion::perf::pdl::File& f,U frame,const char* label,StripBuilder& builder) {
  auto l=palladion::perf::pdl::frame(f,frame,1);
  check(l.width==1920 && l.height==1080,"extent");
  StripBuffer b;
  builder.build(l,{},b);
  N commands=0,applications=0;
  for(size_t j=0;j<b.tiles.size();j+=4) {
    auto h=b.tiles.data()+j;
    commands+=h[1];
    for(U i=h[0];i<h[0]+h[1];++i) {
      U word=b.commands[2*i];
      applications+=4*(((word>>10)&63)-((word>>4)&63)+1);
    }
  }
  check(commands*2==b.commands.size(),"command coverage");
  auto words=b.commands.size()+b.tiles.size()+b.data.size()+b.simple.size()+b.complex.size()+12*b.paints.size();
  std::cout<<label<<"\tpose\t"<<frame<<'\t'<<b.stats.segments<<'\t'<<words<<'\t'<<commands*256<<'\t'<<applications<<'\n';
  return commands*256;
}
void suite(const char* math,const char* flat) {
  using namespace palladion::perf;
  auto m=pdl::read(math),f=pdl::read(flat);
  check(m.frame_count==120 && f.frame_count==60,"source");
  ThreadPool pool{1};
  StripBuilder builder{pool};
  Weights w;
  for(U i=0;i<8;++i) w[i]=measure(m,i,"math",builder);
  study("distinct",{0,1,2,3,4,5,6,7},w);
  study("single",single,w);
  study("return",returns,w);
  study("nested",nested,w);
  w[1]=measure(f,0,"flat",builder);
  study("heterogeneous",nested,w);
}
}
int main(int argc,char** argv) {
  try {
    controls();
    check(argc==3,"expected math and flat files");
    suite(argv[1],argv[2]);
  } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
