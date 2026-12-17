// Private numeric question: which affine motif evaluations survive
// when the clock changes, even across different emitter identities?
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <numbers>
#include <random>
#include <stdexcept>
#include <vector>

namespace {
using N=uint64_t;
constexpr int coords=50;
using Shape=std::array<float,coords>;
void check(bool ok,const char* why) { if(!ok) throw std::runtime_error(why); }
bool same(const Shape& a,const Shape& b) { return !std::memcmp(a.data(),b.data(),sizeof(Shape)); }
struct Program {
  std::array<double,coords> factor{},offset{};
  Shape evaluate(double r) const {
    Shape out;
    for(int i=0;i<coords;++i) out[i]=float(factor[i]*r+offset[i]);
    return out;
  }
};
Program ring() {
  Program p;
  int i=0;
  auto put=[&](double a,int h) {
    double k=h*(4./3.*std::tan(std::numbers::pi/16));
    p.factor[i++]=std::cos(a)-k*std::sin(a);
    p.offset[i]=-.9;
    p.factor[i++]=std::sin(a)+k*std::cos(a);
  };
  put(0,0);
  for(int j=0;j<8;++j) {
    double a=j*std::numbers::pi/4,b=(j+1)*std::numbers::pi/4;
    put(a,1); put(b,-1); put(b,0);
  }
  return p;
}
// The closed interval between adjacent samples including repeated
// boundary clocks; the sampled operator's segment rule and clamp.
double clock_at(int f,int step,int count) {
  constexpr int n=1110;
  auto sample=[](int i) {
    constexpr int repeats[]={30,76,100,422,443,549,570,600,618,792,813,834,855,875,896};
    int skipped=0;
    for(int k:repeats) skipped+=k<=i;
    return 30.+(i-skipped)/30.;
  };
  double sec=(f+double(step)/count)/30.;
  if(sec>=(n-1)/30.) return sample(n-1);
  double s=sec/((n-1)/30.)*(n-1);
  int i=std::min(n-2,int(s));
  double a=sample(i),b=sample(i+1);
  return std::clamp(a+(s-i)*(b-a),a,b);
}
struct Cost {
  N calls=0,evals=0,exact=0,cert=0,proofs=0,reject=0,probes=0,writes=0,unsafe=0;
};
struct Plan {
  Program prog;
  bool prove=false,stable=false,guard=false;
  Cost cost{};
  static constexpr N ways=4,sets=512,mask=65535;
  struct Slot {
    N key=0,raw=0,last=0;
    bool valid=false,proved=false,split=false;
    Shape shape;
  };
  std::array<std::array<Slot,ways>,sets> slots{};
  Shape get(double r) {
    ++cost.calls;
    check(r>0 && r<13,"out of domain");
    // Stable anchors can't adapt to a new phase after they fill.
    // At the first checkpoint, retire a cold bank for this job.
    if(guard && cost.calls>8192 && cost.exact+cost.cert<128) {
      ++cost.evals;
      return prog.evaluate(r);
    }
    N raw=std::bit_cast<N>(r),key=prove?(raw&~mask):raw;
    N h=key^(key>>31);
    h*=0x9e3779b97f4a7c15ULL;
    auto& row=slots[h>>55];
    Slot* victim=&row[0];
    for(auto& it:row) {
      ++cost.probes;
      if(it.last<victim->last) victim=&it;
      if(!it.valid || it.key!=key) continue;
      it.last=cost.calls;
      if(it.raw==raw) { ++cost.exact; return it.shape; }
      check(prove,"not a cell");
      if(!it.proved && !it.split) {
        ++cost.proofs;
        cost.evals+=2;
        auto lo=prog.evaluate(std::bit_cast<double>(key));
        auto hi=prog.evaluate(std::bit_cast<double>(key|mask));
        it.proved=same(lo,hi);
        it.split=!it.proved;
        if(it.split) ++cost.reject;
      }
      if(it.proved) {
        ++cost.cert;
        // First component is r itself in binary64. This reuse would
        // be incorrect for a double-valued consumer.
        cost.unsafe+=r!=std::bit_cast<double>(it.raw);
        return it.shape;
      }
      ++cost.evals;
      return prog.evaluate(r);
    }
    ++cost.evals;
    if(stable && victim->valid) return prog.evaluate(r);
    ++cost.writes;
    *victim=Slot{key,raw,cost.calls,true,false,false,prog.evaluate(r)};
    return victim->shape;
  }
};
void query(Plan& plan,double r) {
  Shape result=plan.get(r);
  check(same(result,plan.prog.evaluate(r)),"changed control bytes");
}
void controls() {
  auto p=ring();
  Plan plan{p,true};
  // One narrowed radius, two different paths. Some coordinates
  // subtract an offset; one sits at zero at the nominal radius.
  double r=.9,t=std::nextafter(r,1.);
  check(float(r)==float(t) && !same(p.evaluate(r),p.evaluate(t)),"need unsafe radius");
  for(double x:{r,t,r,t}) query(plan,x);
  check(plan.cost.reject,"accepted a split cell");
  Plan ok{p,true};
  double v=3.0625;
  for(int j=0;j<100;++j) {
    query(ok,v);
    v=std::nextafter(v,4.);
  }
  check(ok.cost.cert>90 && ok.cost.evals<=4,"no certified reuse");
}
Cost run(int steps,int mode,bool prove,bool stable,bool guard=false) {
  auto p=std::make_unique<Plan>();
  p->prog=ring(); p->prove=prove; p->stable=stable; p->guard=guard;
  std::mt19937 rng(43);
  for(int i=0;i<1110;++i) for(int j=0;j<steps;++j) {
    double t=clock_at(i,j,steps);
    for(int k=18;k<=83;++k) {
      double r=.74*(t-k*.8);
      if(!(r>.03 && r<12)) continue; // active, un-clamped inputs only
      if(mode==1) r+=1e-7*i;
      if(mode==2) r=.03+11.97*(rng()/4294967296.);
      if(mode==3 && i<450) r+=1e-7*(i+1);
      query(*p,r);
    }
  }
  const auto& c=p->cost;
  std::cout<<steps<<'\t'<<mode<<'\t'<<prove<<'\t'<<stable<<'\t'<<guard;
  for(N n:{c.calls,c.evals,c.exact,c.cert,c.proofs,c.reject,c.probes,c.writes,c.unsafe})
    std::cout<<'\t'<<n;
  std::cout<<'\t'<<sizeof(Plan)<<std::endl;
  check(sizeof(Plan)<=524288,"over budget");
  return c;
}
}
int main() {
  try {
    controls();
    std::cout<<"steps\tmode\tproof\tstable\tguard\tcalls\tevals\texact\tcert\tproofs\treject\tprobes\twrites\tunsafe\tbytes\n";
    for(int n:{1,8}) for(int m:{0,1,2}) {
      auto a=run(n,m,false,false),b=run(n,m,true,false);
      auto x=run(n,m,false,true),y=run(n,m,true,true);
      if(n==1 && !m) {
        // The 4x target is an experiment outcome, not correctness.
        std::cerr<<"one-step 4x: "<<(b.evals*4<a.evals?"yes":"no")<<'\n';
        check(b.cert && b.unsafe==b.cert && b.evals<a.evals,"no reuse");
      }
      if(n==8 && !m) check(y.evals*3<x.evals*2 && y.evals*3<b.evals*2,"shutter scan displaced anchors");
      if(m) check(b.evals*100<=b.calls*101 && y.evals*100<=y.calls*101,"unbounded speculation");
      auto z=run(n,m,true,true,true);
      if(m) check(z.probes*2<y.probes,"paying full scan without reuse");
      else check(z.evals==y.evals,"lost useful anchors");
      check(y.writes<=2048 && x.writes<=2048,"evicted stable anchor");
    }
    run(1,3,true,false);
    run(1,3,true,true);
    run(1,3,true,true,true);
  } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
