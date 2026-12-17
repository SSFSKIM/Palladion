// Shared scanline events: fold identical segment equations and support,
// not inks. Every contribution still changes its own winding counter.
namespace slab {
using Real=long double;
struct Stats {
  L input=0,kept=0,inside=0,shared=0,comparisons=0,rawPairs=0,pairs=0,cuts=0,
    slabs=0,scans=0,sorts=0,terms=0,changed=0,peak=0,peakSlabs=0;
  void show(const char* name,const char* axis) const {
    cout<<name<<" "<<axis<<" input="<<input<<" kept="<<kept<<" internal="<<inside
        <<" grouped="<<shared<<" keyComparisons="<<comparisons<<" rawPairs="<<rawPairs
        <<" pairs="<<pairs<<" breaks="<<cuts<<" slabs="<<slabs<<" scans="<<scans
        <<" sort="<<sorts<<" weighted="<<terms<<" winding="<<changed
        <<" peak="<<peak<<" peakSlabs="<<peakSlabs<<endl;
  }
};
static Stats along,across,baseline,plain;
#include "trace.h"
static L clipChecks;
static void reset() {along={};across={};baseline={};plain={};trace={};clipChecks=0;}
static void show(const char* name) {
  along.show(name,"localGrouped");plain.show(name,"local");baseline.show(name,"directY");across.show(name,"directX");
  trace.show(name);
  cout<<name<<" clipChecks="<<clipChecks<<endl;
}
static void capture(Chord& e,const Site& s,const vector<Line>& row,const vector<Line>& col,
                    bool odd,Charge& cost) {
  e.odd=odd;
  e.band[0]=row;e.band[1]=col;
  if(!e.multi) {setPlane(e,s,row,odd,cost);return;}
  for(int k=0;k<64;++k) {
    int w=0;
    for(auto l:row) w+=winding(l,s.x*Q+8*xs[k],s.y*Q+sy(k));
    if(inside(w,odd)) e.mask|=L(1)<<k;
  }
  cost.rawPoint+=64*row.size();
}
struct Segment {
  int lo,hi;
  I a,b,c; // x=(by+c)/a over [lo,hi); a>0
  bool operator==(const Segment&) const=default;
  Real x(Real y) const {return (b*y+c)/a;}
};
struct Group {
  Segment line;
  vector<pair<int,int>> update;
};
static Areas build(const Site& s,int axis,Stats& z,bool group=false) {
  int X=(axis==1?s.y:s.x)*Q,Y=(axis==1?s.x:s.y)*Q;
  vector<Group> lines;
  L distinct=0,raw=0;
  for(int i=0;i<int(s.e.size());++i) for(auto [a,b]:s.e[i].band[axis]) {
    ++z.input;
    int d=a.y<b.y?1:-1;
    if(d<0) swap(a,b);
    int lo=max(0,a.y-Y),hi=min(Q,b.y-Y);
    if(hi<=lo) continue;
    I A=b.y-a.y,B=b.x-a.x,C=(a.x-X)*A+(Y-a.y)*B;
    I u=B*lo+C,v=B*hi+C;
    if(min(u,v)>=A*Q) continue;
    ++z.kept;
    if(max(u,v)<=0) {A=1;B=0;C=0;}
    else {
      ++raw;
      if(group) { I g=gcd(gcd(A,B),C);A/=g;B/=g;C/=g; }
    }
    Segment key{lo,hi,A,B,C};
    auto pos=lines.end();
    if(group) pos=find_if(lines.begin(),lines.end(),[&](auto& l){
      ++z.comparisons;return l.line==key;
    });
    if(pos==lines.end()) {
      lines.push_back({key,{}});
      pos=prev(lines.end());
      distinct+=B!=0 || C!=0;
    }
    pos->update.push_back({i,d});
  }
  z.inside+=raw;z.shared+=lines.size();
  z.peak=max<L>(z.peak,lines.size());
  z.rawPairs+=raw*(raw-1)/2;
  vector<Real> cuts{0,Q};
  vector<Segment> active;
  for(auto& g:lines) {
    auto a=g.line;
    cuts.push_back(a.lo);cuts.push_back(a.hi);
    if(!a.b && !a.c) continue;
    if(a.b) for(int x:{0,Q}) {
      Real y=Real(a.a*x-a.c)/a.b;
      if(a.lo<y && y<a.hi) cuts.push_back(y);
    }
    for(auto b:active) {
      ++z.pairs;
      auto lo=max(a.lo,b.lo),hi=min(a.hi,b.hi);
      if(lo>=hi) continue;
      I den=a.b*b.a-b.b*a.a;
      if(!den) continue;
      Real y=(Real(b.c)*a.a-Real(a.c)*b.a)/den;
      if(lo<y && y<hi && a.x(y)>0 && a.x(y)<Q) cuts.push_back(y);
    }
    active.push_back(a);
  }
  assert(active.size()==distinct);
  z.cuts+=cuts.size();
  sort(cuts.begin(),cuts.end(),[&](Real a,Real b){++z.sorts;return a<b;});
  cuts.erase(unique(cuts.begin(),cuts.end()),cuts.end());
  z.slabs+=cuts.size()-1;z.peakSlabs=max<L>(z.peakSlabs,cuts.size()-1);
  Areas out;
  vector<pair<Real,int>> crossings;
  for(size_t k=1;k<cuts.size();++k) {
    Real y=(cuts[k]+cuts[k-1])/2,scale=(cuts[k]-cuts[k-1])/(Q*Q);
    crossings.clear();
    for(int i=0;i<int(lines.size());++i) {
      ++z.scans;
      auto a=lines[i].line;
      if(a.lo<=y && y<a.hi) crossings.push_back({clamp<Real>(a.x(y),0,Q),i});
    }
    sort(crossings.begin(),crossings.end(),[&](auto a,auto b){++z.sorts;return a<b;});
    int w[64]={};
    L mask=0;
    Real last=0;
    auto piece=[&](Real x) {
      if(x>last) {out[mask]+=double((x-last)*scale);++z.terms;}
      last=x;
    };
    for(auto [x,i]:crossings) {
      piece(x);
      for(auto [j,d]:lines[i].update) {
        ++z.changed;
        w[j]+=d;
        L bit=L(1)<<j;
        if(inside(w[j],s.e[j].odd)) mask|=bit;
        else mask&=~bit;
      }
    }
    piece(Q);
  }
  return out;
}
} // namespace slab
