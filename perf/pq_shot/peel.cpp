// A different numerical contract from the six-slot approximation: exact MASK
// compositing at fixed lanes. The first failed split is not executed twice.
#define PEEL_STUDY
#include "finite.cpp"

struct Counts {
  L classes=0,reads=0,blends=0;
  void add(Counts b,L n) {
    classes+=b.classes*n; reads+=b.reads*n; blends+=b.blends*n;
  }
};
struct Trace {
  Counts spill, restart;
  L opaque=0, pending=0, prefix=0, tail=0, reverse=0, trimmed=0, resumed=0;
};
static Trace t;
static void add(RGBA& sum,RGBA value,L bits) {
  for(int k=0;k<4;++k) sum[k]+=value[k]*popcount(bits);
}
static RGBA avg(RGBA sum) {
  for(auto& x:sum) x=(x+32)/64;
  return sum;
}
// Iterate one representative from each remaining membership class, without
// a variable-size array. All lanes in one seed have the same starting colour.
static void peel(RGBA& sum,L seed,RGBA initial,const Recipe& q,const vector<RGBA>& inks,
                 size_t first,Counts& counts) {
  while(seed) {
    ++counts.classes;
    L lane=seed&-seed, match=seed;
    RGBA c=initial;
    for(size_t j=first;j<q.size();j+=2) {
      ++counts.reads;
      L m=q[j+1];
      if(m&lane) {
        match&=m; ++counts.blends;
        c=blend(c,inks[q[j]>>4]);
      } else match&=~m;
    }
    assert(match&lane);
    seed^=match;
    add(sum,c,match);
  }
}
static Result spill(const Recipe& q,const vector<RGBA>& inks,size_t i,const L* masks,
                    const RGBA* colours,U pending) {
  t.prefix=i/2+1; t.tail=q.size()/2-t.prefix;
  RGBA sum{};
  L m=q[i+1], seen=0;
  auto p=inks[q[i]>>4];
  assert((p[3]==one)==(pending==0));
  if(!pending) {
    t.opaque=1;
    // Opaque failure: the mask has ALREADY been subtracted from all slots.
    seen=m;
    peel(sum,m,p,q,inks,i+2,t.spill);
  }
  for(int j=0;j<6;++j) {
    L seed=masks[j];
    assert(!(seen&seed) && seed); seen|=seed;
    // Pending includes the failed slot and later original slots only, never a
    // slot filled earlier in this command. Recover their two populations in place.
    if(pending>>j&1u) {
      ++t.pending;
      L hit=seed&m;
      if(hit) {
        ++t.resumed;
        peel(sum,hit,blend(colours[j],p),q,inks,i+2,t.spill);
      }
      seed&=~m;
    }
    peel(sum,seed,colours[j],q,inks,i+2,t.spill);
  }
  assert(seen==full);
  // Strong replay control: on the same failure, find the shortest suffix
  // whose opaque commands jointly overwrite all 64 samples, then replay only
  // that suffix. Otherwise every command is potentially necessary.
  L covered=0; size_t first=q.size();
  while(first && covered!=full) {
    ++t.reverse; first-=2;
    if(inks[q[first]>>4][3]==one) covered|=q[first+1];
  }
  t.trimmed=(q.size()-first)/2;
  RGBA fresh{};
  peel(fresh,full,{},q,inks,first,t.restart);
  assert(fresh==sum);
  return {avg(sum),1};
}
// Independent sample-by-sample reference, including the failed command.
static RGBA lanes(const Recipe& q,const vector<RGBA>& inks) {
  bool uniform=true;
  for(size_t j=1;j<q.size();j+=2) uniform&=q[j]==full;
  RGBA result{};
  for(int k=0;k<(uniform?1:64);++k) {
    RGBA c{};
    for(size_t i=0;i<q.size();i+=2)
      if((q[i+1]>>k)&1) c=blend(c,inks[q[i]>>4]);
    if(uniform) return c;
    add(result,c,1);
  }
  return avg(result);
}
static U code(RGBA pixel,RGB bg) {
  U out=0;
  for(int k=0;k<3;++k) {
    L v=pixel[k]+((L(one-pixel[3])*bg[k]+one/2)>>24);
    out|=U((255*v+one/2)/one)<<(8*k);
  }
  return out;
}
struct Experiment {
  Grammar g;
  Counts spillCost,restartCost;
  L active=0,failed=0,opq=0,mid=0,slots=0,reverse=0,trimmed=0,prefix=0,tail=0,extra=0;
  L stale=0,worst=0,worstTemporal=0,changedPairs=0,declined=0,shots=0;
  L groups=0,maxima=0,peak=0,fullGroups=0;
  vector<array<int,3>> previous;
  void frame(const List& l,U f) {
    int w=1920,h=1080;
    Sweep sweep(w,h,g.c);
    Snapshot s=g.prepare(l,f,false,sweep);
    vector<RGBA> inks(g.slots.size());
    for(auto [keys,id]:g.slots) inks[id]=rgba(Grammar::colour(l,keys.first,keys.second,false));
    vector<U> peakReads(w*h/32),occupancy(w*h/32);
    previous.resize(w*h);
    Recipe q;
    Grammar::visit(sweep,[&](int y,int x,int end,const Active& a) {
      q.clear();
      for(auto [d,m]:a) {
        q.push_back((L(s.style[d])<<4)|points(m)); q.push_back(m);
      }
      L n=end-x;
      active+=n*a.size();
      t={};
      Result old=finite6(q,inks);
      Result now=finite6(q,inks,spill);
      auto ref=lanes(q,inks);
      assert(now.colour==ref && bool(now.overflow)==bool(old.overflow));
      if(now.overflow) {
        failed+=n; opq+=n*t.opaque; slots+=n*6; mid+=n*t.pending;
        prefix+=n*t.prefix; tail+=n*t.tail; extra+=n*t.resumed;
        reverse+=n*t.reverse; trimmed+=n*t.trimmed;
        spillCost.add(t.spill,n); restartCost.add(t.restart,n);
        peak=max(peak,t.spill.reads);
        declined+=n*(t.spill.reads>t.restart.reads+t.reverse);
        for(int z=x;z<end;++z) {
          U b=(y*w+z)/32;
          peakReads[b]=max(peakReads[b],U(t.spill.reads));
          ++occupancy[b];
        }
      }
      U original=code(old.colour,s.bg),exact=code(now.colour,s.bg);
      stale+=n*(original!=exact);
      array<int,3> delta{};
      for(int k=0;k<3;++k) {
        delta[k]=int(original>>(k*8)&255)-int(exact>>(k*8)&255);
        worst=max<L>(worst,abs(delta[k]));
      }
      for(int z=x;z<end;++z) {
        auto& prev=previous[y*w+z];
        if(shots && prev!=delta) {
          ++changedPairs;
          for(int k=0;k<3;++k) worstTemporal=max<L>(worstTemporal,abs(prev[k]-delta[k]));
        }
        prev=delta;
      }
    });
    for(size_t b=0;b<peakReads.size();++b) {
      groups+=occupancy[b]!=0; maxima+=peakReads[b]; fullGroups+=occupancy[b]==32;
    }
    ++shots;
  }
  void report(const char* name) const {
    cout<<name<<" frames="<<shots<<" pixels="<<1920*1080*shots<<" activeCmd="<<active
        <<" crossings="<<g.c.crossings<<" overflowPx="<<failed<<" opaque="<<opq
        <<" prefix="<<prefix<<" suffix="<<tail<<" slotTests="<<slots<<" pending="<<mid
        <<" pendingHit="<<extra<<endl;
    cout<<"spillClasses="<<spillCost.classes<<" spillReads="<<spillCost.reads<<" spillOver="<<spillCost.blends
        <<" maxSpillReads="<<peak<<" spillLostPx="<<declined<<" reverse="<<reverse
        <<" trimmed="<<trimmed<<" replayClasses="<<restartCost.classes
        <<" replayReads="<<restartCost.reads<<" replayOver="<<restartCost.blends<<endl;
    cout<<"patched32="<<groups<<" all32="<<fullGroups<<" sumMaxReads32="<<maxima
        <<" rgbChanged="<<stale<<" worst="<<worst<<" temporalChanged="<<changedPairs
        <<" worstTemporal="<<worstTemporal<<endl;
  }
};

static void adversarial() {
  vector<RGBA> inks;
  for(U i=0;i<64;++i) inks.push_back({one/2,one/4,i*one/64,one});
  inks.push_back({one/4,0,one/3,one/2});
  auto run=[&](const char* name,const Recipe& q) {
    t={};
    auto exact=finite6(q,inks,spill);
    assert(exact.overflow && exact.colour==lanes(q,inks));
    cout<<name<<" firstOpaque="<<t.opaque<<" pending="<<t.pending<<" pendingHit="<<t.resumed
        <<" spillReads="<<t.spill.reads<<" replayReads="<<t.restart.reads<<" reverse="<<t.reverse<<endl;
  };
  Recipe q;
  for(U i=0;i<64;++i) {
    q.push_back(i<<4); q.push_back(L(1)<<i);
  }
  run("unique",q);
  q.push_back(0); q.push_back(full);
  run("covered",q);
  // Five occupied fragments before a translucent command: one split succeeds
  // and the next split fails. A non-commuting suffix exposes double applications.
  Recipe r;
  for(U i=0;i<4;++i) { r.push_back(i<<4); r.push_back(L(3)<<(2*i)); }
  r.insert(r.end(),{64<<4,0x155,64<<4,0x22});
  run("middle",r);
  assert(!t.opaque && t.pending==4);
  // Stress the adversary where every sample needs a long suffix and regrouping
  // after a late overwrite wins. Also test many small stacks with arbitrary ties.
  mt19937_64 rng(41);
  U failures=0;
  for(int i=0;i<1000;++i) {
    Recipe random;
    for(int j=0;j<16;++j) {
      U slot=(rng()&1)?64:rng()%8;
      random.push_back(slot<<4); random.push_back(rng()|1);
    }
    t={}; auto exact=finite6(random,inks,spill); failures+=exact.overflow;
    assert(exact.colour==lanes(random,inks));
  }
  cout<<"randomFailedOver="<<failures<<endl;
}
int main(int argc,char** argv) {
  assert(argc==3);
  adversarial();
  List math(argv[1]),art(argv[2]);
  Experiment a,b;
  for(U f=0;f<120;++f) a.frame(math,f);
  for(U f=0;f<12;++f) b.frame(art,f);
  a.report("math"); b.report("parallax");
  rusage usage{}; getrusage(RUSAGE_SELF,&usage);
  cout<<"peakKiB="<<usage.ru_maxrss<<endl;
}
