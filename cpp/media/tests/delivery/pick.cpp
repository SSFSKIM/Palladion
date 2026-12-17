// Private CPU work model. Deliberately no renderer, queue, or clock.
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <numeric>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

using U=std::uint32_t;
using Q=std::uint64_t;
using List=std::vector<Q>;
using Words=std::vector<U>;
enum Arm { Stock, Dense, Spans, Direct, Unique, Grid };
static const char* name[]={"stock","dense","spans","direct","unique","grid"};
struct Stats {
  Q valid=0, cmp=0, visits=0, gapcmp=0, cuts=0, scatter=0, scratch=0;
  Q up=0, copy=0, clear=0, map=0, loads=0;
  U commands=0, submits=0, waits=0, maps=0, alloc=0, groups=0;
};
struct Buffer {
  Words bytes; // u32 units, despite name
  bool stale=false;
};
struct Slot {
  Words ids;
  bool entity=true;
  unsigned made=5, last=10, failed=0;
};
enum Fault { None, Submission, Map, Upload, OmitClear };
enum class Refusal { Nested, Window, Mapping, Domain };
struct Failure { Refusal reason; };
constexpr Q maxIndex=UINT32_MAX;

#include "pick.inc"

static Slot plane(Q count, U revision=0) {
  Slot f;
  f.ids.resize(count);
  for (U i=0;i<count;++i) f.ids[i]=i%17 ? (i*2654435761u)^revision : 0;
  return f;
}

static Words oracle(const Slot& f,const List& points) {
  Words ans;
  for (auto p:points) ans.push_back(f.ids.at(p));
  return ans;
}

// Independent recurrence for the optimum over all contiguous partitions.
static void optimal() {
  int cases=0;
  for (U mask=1;mask<1024;mask++) {
    List p;
    for (int j=0;j<10;j++) if (mask&(1u<<j)) p.push_back(j);
    int n=int(p.size());
    for (int penalty:{0,1,4}) {
      int a[11][11]={};
      for (int i=1;i<=n;i++) a[0][i]=1000;
      for (int k=1;k<=n;k++) {
        for (int i=1;i<=n;i++) {
          a[k][i]=1000;
          for (int j=0;j<i;j++)
            a[k][i]=std::min(a[k][i],a[k-1][j]+int(p[i-1]-p[j]+1)+penalty);
        }
        auto f=plane(10);
        auto shuffled=p;
        shuffled.push_back(p.front());
        std::rotate(shuffled.begin(),shuffled.begin()+1,shuffled.end());
        Stats s;
        Buffer b;
        auto ans=read(f,shuffled,Spans,k,b,s,None,penalty);
        assert(ans==oracle(f,shuffled));
        assert(s.commands<=U(k) && s.copy+penalty*s.commands==Q(a[k][n]));
        ++cases;
      }
    }
  }
  std::printf("dp %d partitions matched\n",cases);
}

static void negatives() {
  for (Arm arm:{Stock,Dense,Spans,Direct,Unique,Grid}) {
    auto f=plane(103);
    List q{7,4,1,7,4,1};
    Buffer b;
    Stats bad;
    assert(read(f,{},arm,8,b,bad).empty());
    assert(!bad.submits && !bad.maps && !bad.alloc);
    try { read(f,{0,0,103},arm,8,b,bad); assert(false); } catch (std::out_of_range&) {}
    assert(!bad.submits && !bad.maps && !bad.alloc && bad.valid==3);
    f.entity=false;
    for (List p:std::array<List,2>{{{}, {999}}}) {
      try { read(f,p,arm,8,b,bad); assert(false); } catch (std::invalid_argument&) {}
      assert(!bad.submits && !bad.maps && !bad.alloc && !bad.valid);
    }
    f.entity=true;
    Stats s;
    auto first=read(f,q,arm,8,b,s);
    assert(first==oracle(f,q));
    // Same RGBA, replaced IDs after retry. A prior ID map isn't an answer.
    auto retry=plane(f.ids.size(),42);
    retry.last=12;
    // Both synthetic planes are paired with the same constant grey.
    // Replaying even this identical query by colour alone would fail.
    assert(first!=oracle(retry,q));
    auto good=[&](Slot& out) {
      Stats st;
      auto got=read(out,q,arm,8,b,st);
      assert(got==oracle(out,q) && st.submits==1 && st.maps==1);
    };
    good(retry);
    auto reject=[&](Fault fault,Refusal reason) {
      Stats st;
      try { read(f,q,arm,8,b,st,fault); assert(false); }
      catch (Failure e) { assert(e.reason==reason); }
      assert(st.submits==1 && st.waits==1 && st.maps==(reason==Refusal::Mapping));
    };
    reject(Submission,Refusal::Nested);
    f.failed=11; // later, unrelated slot. Old slot still owns the requested output.
    good(f);
    f.last=12; // the replacement slot's serial now covers 11
    reject(None,Refusal::Window);
    f.failed=5; // at construction, not newer
    good(f);
    reject(Map,Refusal::Mapping);
    if (arm>=Direct) reject(Upload,Refusal::Nested);
    // A larger earlier mapping suffered a failure. Even a successful copy
    // of the prefix must clear it; an isolated set of writes isn't a whole.
    if (arm!=Stock && arm!=Dense) {
      b.bytes.resize(100);
      b.stale=true;
      reject(OmitClear,Refusal::Mapping);
      good(f);
    }
  }
  auto f=plane(100);
  Buffer b;
  Stats st;
  List two{0,99};
  assert(read(f,two,Spans,2,b,st)==oracle(f,two));
  b.stale=true;
  try { read(f,two,Spans,2,b,st,OmitClear); assert(false); }
  catch (Failure e) { assert(e.reason==Refusal::Mapping); }
  assert(st.copy==2 && st.maps==1 && !st.clear);
  Stats bad;
  try { read(f,{0,1,2,3,7,8,9,12},Grid,8,b,bad); assert(false); }
  catch (Failure e) { assert(e.reason==Refusal::Domain); }
  assert(!bad.submits);
  assert(!compact((Q(1)<<32)+1,9) && !compact(100,maxIndex+1));
  assert(compact(100,100));
  // A failure during a later slot must not invalidate this slot, but
  // passing the copy serial instead of the slot serial would reject.
  f.failed=11;
  assert(f.failed>f.made && f.failed<=12 && f.failed>f.last);
  for (Arm arm:{Stock,Spans,Unique}) {
    Stats one;
    Buffer buf;
    List q{99,0,48,0};
    assert(read(f,q,arm,256,buf,one)==oracle(f,q));
    assert(one.map*4<=1024);
  }
  std::puts("negative controls pass");
}

static void trial(const char* label,const Slot& f,const List& p,U cap) {
  auto want=oracle(f,p);
  auto sorted=p;
  std::sort(sorted.begin(),sorted.end());
  auto u=std::unique(sorted.begin(),sorted.end())-sorted.begin();
  std::printf("case %s plane=%zu n=%zu u=%td cap=%u\n",label,f.ids.size(),p.size(),u,cap);
  for (Arm arm:{Stock,Dense,Spans,Direct,Unique,Grid}) {
    for (U penalty:{0u,256u}) {
      if (penalty && arm!=Spans) continue;
      Stats s;
      Buffer b;
      try {
        auto got=read(f,p,arm,cap,b,s,None,penalty);
        assert(got==want && s.valid==p.size());
        assert(s.commands<=cap && s.maps==1 && s.waits==1 && s.submits==1);
        assert(s.map==b.bytes.size() && s.alloc==1);
      } catch (Failure e) {
        assert(arm==Grid && e.reason==Refusal::Domain && !s.submits);
      }
      std::printf("%s %u %u %llu %llu %llu %llu %llu %u %llu %llu %llu %llu %llu %llu\n",
         name[arm],penalty,s.commands,4ull*s.copy,4ull*s.clear,4ull*s.map,4ull*s.up,4ull*s.loads,s.groups,
         1ull*s.scratch,1ull*s.visits,1ull*s.cmp,1ull*s.gapcmp,1ull*s.cuts,1ull*s.scatter);
    }
  }
}

static void warm(const Slot& f,const List& first,const List& second) {
  for (Arm arm:{Spans,Unique}) {
    for (bool trim:{false,true}) {
      Buffer b,tiny;
      Stats s;
      const List few{f.ids.size()-1,0,f.ids.size()/2,0};
      for (auto p:{&first,&second,&few,&first}) {
        // Never map a previous giant batch for a four-point request.
        bool small=p->size()<=8;
        auto got=read(f,*p,small?Stock:arm,8,small?tiny:b,s,None,0,trim);
        assert(got==oracle(f,*p));
        if (small) assert(s.map==8);
        if (trim) assert(s.map<=2*s.copy);
        std::printf("warm %s trim=%d n=%zu alloc=%u copy=%llu clear=%llu map=%llu held=%zu\n",
                    name[arm],int(trim),p->size(),s.alloc,4ull*s.copy,4ull*s.clear,4ull*s.map,
                    4*(tiny.bytes.size()+b.bytes.size()));
      }
    }
  }
}

int main() {
  std::setvbuf(stdout,nullptr,_IOLBF,0);
  optimal();
  negatives();
  std::puts("arm penalty_words commands copy_B clear_B map_B upload_B gather_load_B groups scratch_B visits cmp gapcmp cuts scatter");
  auto f=plane(1920*1080);
  Q n=f.ids.size();
  std::mt19937 rng(11235);
  List line(257),box,reverse,spray,dup,ladder,shuffled;
  std::iota(line.begin(),line.end(),500);
  for (int y=0;y<64;++y)
    for (int x=0;x<96;++x) box.push_back((y+123)*1920+x+71);
  shuffled=box;
  std::shuffle(shuffled.begin(),shuffled.end(),rng);
  for (int i=0;i<4096;i++) {
    spray.push_back(rng()%n);
    dup.push_back((i%3==0) ? 0 : ((i&1)?n-1:n/2));
  }
  for (Q j=0;j<257;j++) ladder.push_back(j*(n-1)/256);
  for (U k:{8,256}) {
    List worst,near;
    for (Q j=0;j<=k;j++) {
      worst.push_back(j*(n-1)/k);
      near.push_back(1000+2*j);
    }
    trial("worst",f,worst,k);
    trial("skip2",f,near,k);
    auto small=plane(11);
    trial("more_than_plane",small,{0,5,3,5,0,3,5,3,0,5,0,0},k);
    trial("at_cap",f,List(line.begin(),line.begin()+k),k);
    trial("over",f,List(line.begin(),line.begin()+k+1),k);
    trial("spread",f,List(ladder.begin(),ladder.begin()+k+1),k);
    trial("duplicates",f,dup,k);
    trial("box",f,box,k);
    trial("shuffled",f,shuffled,k);
    trial("spray",f,spray,k);
    trial("vertical",f,{0,1920,3840,5760,7680,9600,11520,13440,15360},k);
    auto t=plane(331*197);
    reverse.clear();
    for (Q i=0;i<t.ids.size();i+=17) reverse.push_back(t.ids.size()-1-i);
    trial("reverse17",t,reverse,k);
    List almost;
    for (Q i=0;i<t.ids.size();i++) if (i%31) almost.push_back(i);
    trial("dense_holes",t,almost,k);
    trial("tiny",t,{t.ids.size()-1,0,t.ids.size()/2,0},k);
  }
  warm(f,spray,List(line.begin(),line.begin()+9));
  std::puts("pick checks pass");
}
