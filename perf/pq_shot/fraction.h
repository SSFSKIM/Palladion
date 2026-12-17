// One fractional colour lane per drawing. Discrete metadata never uses
// these words. Fold the shared subcoordinate by sorting its breakpoints.
namespace fraction {
struct Arm {
  L distance=0,checks=0,flips=0,splits=0,collisions=0,sorts=0,words=0,blends=0,missing=0;
  double leak=0,maxLeak=0;
  Four::Hist errors[2];
  L better[2]{},worse[2]{};
};
static Arm arm[3];
static Directions table;
static slab::Stats marginal;
struct Entry {
  L start; // colour mask at u=0+
  int k;
  U at; // 0 means no event, 1..1023 is threshold in lane units / 1024
};
static double distance2(const Site& s,const Chord& e,int k,Arm& c) {
  double x=s.x*Q+xs[k]*8,y=s.y*Q+sy(k),best=1e30;
  for(auto [a,b]:e.band[2]) {
    if(a.x==s.x*Q && b.x==a.x) continue; // virtual winding interval
    ++c.distance;
    double dx=b.x-a.x,dy=b.y-a.y,u=x-a.x,v=y-a.y;
    double t=clamp((u*dx+v*dy)/(dx*dx+dy*dy),0.,1.);
    u-=dx*t;v-=dy*t;
    best=min(best,u*u+v*v);
  }
  return best;
}
static Entry encode(const Site& s,const Chord& e,U target,bool near,Arm& c) {
  int need=int(target)-1024*popcount(e.mask);
  L m=e.mask;
  if(!need) return {m,0,0};
  L available=need>0?~m:m;
  int left=abs(need);
  array<double,64> scores;
  if(near) for(L v=available;v;v&=v-1) {
    int k=countr_zero(v);
    scores[k]=distance2(s,e,k,c);
  }
  while(left) {
    assert(available);
    int k=countr_zero(available);
    if(near) for(L v=available&(available-1);v;v&=v-1) {
      int i=countr_zero(v);++c.checks;
      if(scores[i]<scores[k]) k=i;
    }
    L b=L(1)<<k;
    m^=b;available^=b;++c.flips;
    if(left<1024) {++c.splits;return {m,k,U(left)};}
    left-=1024;
  }
  return {m,0,0};
}
// With labels separate, a single chord can use one genuinely nested
// continuum in a fixed direction, even with an empty/full raw mask.
static Entry prefix(const Chord& e,U target,Arm& c) {
  if(e.p.pos==e.p.neg) {
    assert(target==(e.p.pos?65536u:0u));
    return {e.mask,0,0};
  }
  auto& t=table.table[table.locate(e.l)];
  auto first=[&](U count){return !e.p.a?~low(64-count):t.prefix[count];};
  U end=e.p.pos?target:65536-target;
  U n=end/1024,r=end%1024;
  L m=first(n+bool(r));
  if(!e.p.pos) m=~m;
  c.flips+=popcount(m^e.mask);
  c.splits+=r!=0;
  return {m,r?countr_zero(first(n)^first(n+1)):0,r};
}
struct Break {int k;U at;L bit;};
static Areas couple(const vector<Entry>& layers,Arm& c) {
  array<L,64> words{};
  vector<Break> events;
  for(size_t j=0;j<layers.size();++j) {
    auto [m,k,f]=layers[j];
    L bit=L(1)<<j;
    for(;m;m&=m-1) words[countr_zero(m)]|=bit;
    if(f) events.push_back({k,f,bit});
  }
  sort(events.begin(),events.end(),[&](auto a,auto b) {
    ++c.sorts;return pair(a.k,a.at)<pair(b.k,b.at);
  });
  Areas out;
  size_t i=0;
  for(int k=0;k<64;++k) {
    U prev=0;
    while(i<events.size() && events[i].k==k) {
      auto [lane,at,bit]=events[i++];
      c.collisions+=prev!=0;
      if(prev!=at) out[words[k]]+=double(at-prev)/65536;
      words[k]^=bit;prev=at;
    }
    out[words[k]]+=double(1024-prev)/65536;
  }
  assert(i==events.size());
  c.words+=out.size();
  return out;
}
static array<Areas,3> build(const Site& s,const Areas& ref) {
  vector<Entry> layers[3];
  vector<U> targets;
  Site single{s.x,s.y,vector<Chord>(1),{},false};
  for(size_t i=0;i<s.e.size();++i) {
    auto& edge=s.e[i];
    single.e[0].odd=edge.odd;
    single.e[0].band[2]=edge.band[2];
    auto a=slab::build(single,2,marginal);
    double v=0;
    for(auto [word,w]:ref) if(word&(L(1)<<i)) v+=w;
    assert(abs(v-a[1])<1e-10);
    U target=U(nearbyint(clamp(a[1],0.,1.)*65536));
    targets.push_back(target);
    for(int j=0;j<2;++j) layers[j].push_back(encode(s,edge,target,j,arm[j]));
    layers[2].push_back(edge.multi?encode(s,edge,target,true,arm[2]):prefix(edge,target,arm[2]));
  }
  array<Areas,3> out;
  for(int j=0;j<3;++j) {
    auto& c=arm[j];
    auto& book=out[j];
    book=couple(layers[j],c);
    vector<double> sums(targets.size());
    double extra=0,mass=0;
    for(auto [word,w]:book) {
      mass+=w;
      if(!ref.count(word)) extra+=w;
      for(L m=word;m;m&=m-1) sums[countr_zero(m)]+=w;
    }
    assert(mass==1);
    for(size_t i=0;i<sums.size();++i) assert(sums[i]*65536==targets[i]);
    c.missing+=extra!=0;c.leak+=extra;c.maxLeak=max(c.maxLeak,extra);
  }
  return out;
}
static void witnesses() {
  // Abrupt arc-like discrepancy. Compare complete paint outcomes rather
  // than inferring split invariance from fitted marginal counts.
  Arm c;
  Site s{0,0,{},{},false};
  Chord e{};e.mask=low(45);
  U a=34157;
  auto f=encode(s,e,a,false,c);
  e.mask=~e.mask;
  auto opposite=encode(s,e,65536-a,false,c);
  e.mask=low(37);
  auto black=encode(s,e,37000,false,c);
  auto paint=[](const Areas& b,const vector<double>& p){
    double integral=0;
    for(auto [m,w]:b) {
      double v=0;
      for(size_t i=0;i<p.size();++i) if(m&(L(1)<<i)) v+=abs(p[i])*((p[i]>0)-v);
      integral+=v*w;
    }
    return integral;
  };
  auto white=paint(couple({f},c),{1});
  auto invisible=paint(couple({black,f},c),{-1,1});
  auto single=paint(couple({f},c),{.75});
  auto split=paint(couple({f,f},c),{.5,.5});
  auto seam=paint(couple({f,opposite},c),{1,1});
  assert(white==double(a)/65536 && white==invisible && single==split && seam==1);
  // A raw lane crossing with constant target weight can reverse which
  // end of the lane is occupied. Measure the actual non-nesting.
  e.mask=low(12);auto l=encode(s,e,12800,false,c);
  e.mask=low(13);auto r=encode(s,e,12800,false,c);
  auto gaps=couple({l,r},c);
  assert(gaps[1]>0 && gaps[2]>0);
  e.l={{341,0},{682,Q}};e.p={Q,-341,-341*Q,341,0,true,false};
  auto first=prefix(e,65536-32*1023,c);
  e.l={{342,0},{683,Q}};e.p.c=-342*Q;
  auto shifted=prefix(e,65536-32*1025,c);
  auto nested=couple({first,shifted},c);
  assert(nested[2]==0 && nested[1]==1./1024);
  cout<<"fraction white="<<255*white<<" inserted="<<255*invisible<<" single="<<255*single
      <<" split="<<255*split<<" seam="<<255*seam<<" swap="<<255*gaps[1]<<endl;
}
static void reset() {for(auto& a:arm) a={};marginal={};witnesses();table.lookups=0;}
static void report(const char* name) {
  marginal.show(name,"perDraw");
  cout<<name<<" prefixComparisons="<<table.lookups<<endl;
  for(int j=0;j<3;++j) {
    auto& a=arm[j];
    cout<<name<<" near="<<j<<" distance="<<a.distance<<" checks="<<a.checks<<" flips="<<a.flips
        <<" partial="<<a.splits<<" collisions="<<a.collisions<<" comparisons="<<a.sorts
        <<" words="<<a.words<<" blends="<<a.blends<<" missing="<<a.missing
        <<" falseMass="<<a.leak<<" peakFalse="<<a.maxLeak<<endl;
    for(int k=0;k<2;++k) {
      cout<<name<<" near="<<j<<" palette="<<k<<" errors=";a.errors[k].show();
      cout<<" better="<<a.better[k]<<" worse="<<a.worse[k]<<endl;
    }
  }
}
} // namespace fraction
