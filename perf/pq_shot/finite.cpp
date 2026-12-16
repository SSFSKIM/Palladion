// Does the permutation argument survive finite fragments and a palette change?
#define FINITE_STUDY
#include "shot.cpp"
using RGBA=array<U,4>;

static RGBA rgba(Paint p) { return {p.c[0],p.c[1],p.c[2],p.a}; }
static RGBA blend(RGBA back,RGBA front) {
  for(int k=0;k<4;++k) back[k]=front[k]+((L(one-front[3])*back[k]+one/2)>>24);
  return back;
}
static RGBA mean(RGBA a,U n,RGBA b,U m) {
  for(int k=0;k<4;++k) a[k]=(a[k]*n+b[k]*m+(m+n)/2)/(m+n);
  return a;
}
static U distance2(RGBA a,RGBA b) {
  U d=0;
  for(int i=0;i<4;++i) {
    U q=(max(a[i],b[i])-min(a[i],b[i]))>>10;
    d+=q*q;
  }
  return d;
}
struct Result {
  RGBA colour{};
  U overflow=0;
  bool operator==(const Result&) const = default;
};
// Numerical analogue of the six-slot applyMask path. All commands here are MASK,
// even those with full coverage. Transparent base, pre-Y5 arithmetic only.
using Exit=Result(*)(const Recipe&,const vector<RGBA>&,size_t,const L*,const RGBA*,U);
static Result finite6(const Recipe& q,const vector<RGBA>& palette,Exit tail=nullptr) {
  L masks[6]={full};
  RGBA c[6]={};
  Result r;
  for(size_t cmd=0;cmd<q.size();cmd+=2) {
    auto p=palette.at(q[cmd]>>4);
    L m=q[cmd+1];
    if(p[3]==one) {
      int free=-1,same=-1,near=-1;
      U best=UINT32_MAX;
      for(int j=0;j<6;++j) {
        masks[j]&=~m;
        if(!masks[j]) { if(free<0) free=j; }
        else if(same<0 && p==c[j]) same=j;
      }
      if(same>=0) masks[same]|=m;
      else if(free>=0) { masks[free]=m; c[free]=p; }
      else {
        if(tail) return tail(q,palette,cmd,masks,c,0);
        for(int j=0;j<6;++j) {
          U d=distance2(c[j],p);
          if(d<best) { near=j; best=d; }
        }
        assert(near>=0);
        c[near]=mean(c[near],popcount(masks[near]),p,popcount(m));
        masks[near]|=m; ++r.overflow;
      }
    } else {
      U occupied=0;
      for(int j=0;j<6;++j) if(masks[j]) occupied|=1u<<j;
      U free=63^occupied;
      for(int j=0;j<6;++j) if(occupied>>j&1u) {
        L hit=m&masks[j], miss=masks[j]&~m;
        if(!hit) continue;
        auto over=blend(c[j],p);
        if(!miss) c[j]=over;
        else if(free) {
          int k=countr_zero(free); free&=free-1;
          masks[k]=hit; c[k]=over; masks[j]=miss;
        } else {
          if(tail) return tail(q,palette,cmd,masks,c,occupied & (63u<<j));
          c[j]=mean(c[j],popcount(miss),over,popcount(hit)); ++r.overflow;
        }
      }
    }
  }
  for(int j=0;j<6;++j) for(int k=0;k<4;++k) r.colour[k]+=c[j][k]*popcount(masks[j]);
  for(auto& x:r.colour) x=(x+32)/64;
  return r;
}
static U points(L m) {
  U bits=0;
  for(int i=0;i<4;++i) bits|=U(m>>(8+16*i)&1)<<i;
  return bits;
}
#ifndef PEEL_STUDY
using Pair=array<RGBA,2>;
struct Versions {
  vector<RGBA> base,edit;
};
struct Atom { L bits; U stack; };
static L low(int n) { return n==64?full:(L(1)<<n)-1; }

struct Survey {
  Grammar g;
  Versions inks;
  vector<Pair> stacks={Pair{}};
  unordered_map<Recipe,U,Hash> raw,canonical,certified;
  vector<array<Result,2>> answers;
  L rawCmd=0,permCmd=0,hybridCmd=0,terms=0,riskIds=0;
  L px=0, risky=0, unsafeRuns=0, namedLost=0, work=0, stackTries=0;
  L localRaw=0,localCanonical=0,runs=0;
  vector<U> rawSeen,permSeen;
  U stamp=0;
  struct Errors {
    L overflow=0,changes=0,aboveOne=0,merges=0,maxError=0;
  } errors[2];
  L switches=0;
  U stack(U parent,U ink) {
    ++stackTries;
    U id=g.push(parent,ink);
    if(id==stacks.size()) stacks.push_back({
      blend(stacks[parent][0],inks.base.at(ink)),blend(stacks[parent][1],inks.edit.at(ink))});
    return id;
  }
  void interval(const Snapshot& s,const Active& active,U length) {
    Recipe plain,permuted;
    Atom atoms[64]={{full,0}},next[64];
    int n=1;
    ++runs; px+=length;
    // A label identifies the ordered colour operations at the four named points.
    U label[4]={};
    for(auto [d,m]:active) {
      U slot=s.style.at(d),bits=points(m);
      L opcode=(L(slot)<<4)|bits;
      plain.push_back(opcode); plain.push_back(m);
      int out=0,offset=0;
      L rep=0;
      work+=n;
      for(int i=0;i<n;++i) {
        auto [group,parent]=atoms[i];
        L off=group&~m,on=group&m;
        if(off) { next[out++]={off,parent}; offset+=popcount(off); }
        if(on) {
          U id=stack(s.ink[d].a==one?0:parent,slot);
          next[out++]={on,id};
          rep|=low(popcount(on))<<offset;
          offset+=popcount(on);
        }
      }
      assert(offset==64 && out<=64);
      n=out;
      copy_n(next,n,atoms);
      // Labelled point bits travel separately; extracting them from the
      // canonical mask after relabelling is deliberately tested as a mutant.
      namedLost+=points(rep)!=bits;
      permuted.push_back(opcode); permuted.push_back(rep);
    }
    auto [a,newRaw]=raw.try_emplace(plain,U(raw.size()));
    if(newRaw) { rawSeen.push_back(0); rawCmd+=active.size(); }
    if(rawSeen[a->second]!=stamp) { ++localRaw; rawSeen[a->second]=stamp; }
    auto [b,newRep]=canonical.try_emplace(permuted,U(canonical.size()));
    if(newRep) {
      permSeen.push_back(0); permCmd+=active.size();
      answers.push_back({finite6(permuted,inks.base),finite6(permuted,inks.edit)});
    }
    if(permSeen[b->second]!=stamp) { ++localCanonical; permSeen[b->second]=stamp; }
    if(n>6) {
      risky+=length; ++unsafeRuns;
      if(newRep) { ++riskIds; hybridCmd+=active.size(); }
    }
    Recipe weights;
    for(int j=0;j<n;++j) {
      auto [m,id]=atoms[j];
      weights.push_back((L(id)<<8)|U(popcount(m)));
      for(int k=0;k<4;++k) if(m>>(8+16*k)&1) label[k]=id;
    }
    sort(weights.begin(),weights.end());
    size_t end=0;
    for(L z:weights) {
      if(end && weights[end-1]>>8==z>>8) weights[end-1]+=z&255;
      else weights[end++]=z;
    }
    weights.resize(end);
    if(n<=6) {
      Recipe key=weights;
      for(U j:label) key.push_back(j);
      if(certified.try_emplace(move(key),0).second) terms+=end;
    }
    // The reference executes the original ordered masks, not representatives.
    auto aa=finite6(plain,inks.base),bb=finite6(plain,inks.edit);
    assert(aa==answers.at(b->second)[0] && bb==answers.at(b->second)[1]);
    switches+=length*(bool(aa.overflow)!=bool(bb.overflow));
    for(int ver=0;ver<2;++ver) {
      Result original=ver?bb:aa;
      RGBA exact{};
      for(auto z:weights) for(int k=0;k<4;++k) exact[k]+=(z&255)*stacks.at(z>>8)[ver][k];
      L err=0;
      for(int k=0;k<4;++k) {
        exact[k]=(exact[k]+32)/64;
        err=max<L>(err,abs(int(exact[k])-int(original.colour[k])));
      }
      if(n<=6) assert(!original.overflow && !err);
      if(!original.overflow) assert(!err);
      auto& e=errors[ver];
      e.overflow+=length*(original.overflow>0);
      e.merges+=length*original.overflow;
      e.changes+=length*(err!=0); e.aboveOne+=length*(err*255>one);
      e.maxError=max(e.maxError,err);
    }
  }

  void frame(const List& list,U pos) {
    Sweep sweep(1920,1080,g.c);
    auto s=g.prepare(list,pos,false,sweep);
    inks.base.resize(g.slots.size()); inks.edit.resize(g.slots.size());
    for(auto [attr,id]:g.slots) {
      inks.base[id]=rgba(Grammar::colour(list,attr.first,attr.second,false));
      inks.edit[id]=rgba(Grammar::colour(list,attr.first,attr.second,true));
    }
    ++stamp;
    Grammar::visit(sweep,[&](int,int x,int end,const Active& a){ interval(s,a,end-x); });
  }
  void report(const char* name) const {
    L overflowIds=0;
    for(auto& [key,id]:canonical) {
      overflowIds+=answers[id][0].overflow!=0 || answers[id][1].overflow!=0;
    }
    cout<<name<<" frames="<<stamp<<" px="<<px<<" intervals="<<runs<<" crossings="<<g.c.crossings
        <<" rawLocal="<<localRaw<<" permLocal="<<localCanonical<<" raw="<<raw.size()
        <<" perm="<<canonical.size()<<" rawCommands="<<rawCmd<<" permCommands="<<permCmd
        <<" partVisits="<<work<<" stackTries="<<stackTries<<" stacks="<<g.links.size()
        <<" labelledBitMutations="<<namedLost<<endl;
    cout<<"riskPx="<<risky<<" riskRuns="<<unsafeRuns<<" riskIds="<<riskIds<<" riskCommands="<<hybridCmd
        <<" safeExpressions="<<certified.size()<<" safeTerms="<<terms
        <<" overflowingExpressionsEitherPalette="<<overflowIds<<" switchedPx="<<switches<<endl;
    for(auto& e:errors)
      cout<<"overflowPx="<<e.overflow<<" merges="<<e.merges<<" nonzeroPx="<<e.changes
          <<" aboveOnePx="<<e.aboveOne<<" maxErrorQ24="<<e.maxError<<endl;
    rusage usage{}; getrusage(RUSAGE_SELF,&usage);
    cout<<"processHighKiB="<<usage.ru_maxrss<<endl;
    assert(px==1920ull*1080*stamp && namedLost);
  }
};
static void stress() {
  Recipe q;
  vector<RGBA> unique,shared;
  for(U i=0;i<7;++i) {
    q.push_back(i<<4); q.push_back(L(1)<<i);
    unique.push_back({i*one/8,0,0,one}); shared.push_back({0,0,0,one});
  }
  assert(finite6(q,unique).overflow && !finite6(q,shared).overflow);
}
int main(int argc,char** argv) {
  assert(argc==3);
  stress();
  {
    List math(argv[1]); Survey a;
    for(U f=0;f<120;++f) a.frame(math,f);
    a.report("math");
  }
  {
    List art(argv[2]); Survey b;
    for(U f:{0u,5u,11u}) b.frame(art,f);
    b.report("parallax");
  }
}
#endif
