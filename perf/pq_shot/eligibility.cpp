// Private endpoint eligibility audit for the two pinned PDLs. No interpolation.
#include "coverage.h"
#include <set>
#include <tuple>
using namespace model;
namespace {
using I=__int128_t;
using Z=int64_t;
bool isUnitMatrix(Matrix m) {
  return m.a==1 && m.d==1 && !m.b && !m.c && !m.e && !m.f;
}
Group at(const List& l,U f,U g) { return l.groups.at(f*l.h.ng+g); }
struct Cost {
  L trackReads=0,trackCmp=0,pairReads=0,relativeCmp=0,drawReads=0;
  L pairs=0,verbs=0,controls=0,bases=0,conflicts=0;
  L listCmp=0,edges=0,events=0,peakEvents=0,sortCmp=0,intervals=0,visits=0;
} cost;

// PUSH records were removed in the flat conversion. Revisit original ancestry.
struct Exclusions {
  U n=0,linear=0,radial=0,clip=0,filter=0,layer=0,clean=0,solidFree=0;
  void add(U kind,U mask) {
    ++n; linear+=kind==1; radial+=kind==2; clip+=bool(mask&1);
    filter+=bool(mask&2); layer+=bool(mask); clean+=!kind&&!mask;
    solidFree+=!kind&&!(mask&1);
  }
  void print(const char* what) const {
    cout<<what<<" draws "<<n<<" linear "<<linear<<" radial "<<radial<<" clip "<<clip
        <<" filter "<<filter<<" anyLayer "<<layer<<" solidUnclipped "<<solidFree
        <<" solidNoLayer "<<clean<<'\n';
  }
};
vector<U> ancestry(const List& l,const char* path) {
  ifstream f(path,ios::binary);
  f.seekg(sizeof(Header)+l.verbs.size()+l.points.size()*sizeof(P)+l.paths.size()*sizeof(Path)
          +l.h.ns*sizeof(Stop)+l.inks.size()*sizeof(Ink));
  vector<U> masks,stack{0};
  U pushes=0;
  for(auto n:read<array<U,16>>(f,l.h.nn)){
    if(n[0]==1) {
      ++pushes; stack.push_back(stack.back()|4u|U(n[8]!=~0u)|(U(n[3]!=0)<<1));
    } else if(n[0]==2) {
      assert(stack.size()>1); stack.pop_back();
    } else {
      auto d=l.draws.at(masks.size());
      assert(n[0]==0&&n[1]==d.path&&n[2]==d.paint&&n[4]==d.group);
      masks.push_back(stack.back());
    }
  }
  assert(stack.size()==1 && masks.size()==l.draws.size());
  cout<<"source nodes "<<l.h.nn<<" pushes "<<pushes<<'\n';
  return masks;
}

template<class T,L Cost::*C> struct Less {
  bool operator()(const T& a,const T& b) const { ++(cost.*C); return a<b; }
};
// Refine equivalence classes on each stored pose. In these inputs ALL group
// matrices start at identity, so even allowing different constant base placements
// cannot merge two distinct full matrix trajectories.
vector<U> tracks(const List& l,bool math) {
  using Key=pair<U,array<float,7>>;
  vector<U> label(l.h.ng);
  U initial=0;
  for(U f=0;f<l.h.frames;++f) {
    map<Key,U,Less<Key,&Cost::trackCmp>> ids;
    for(U g=0;g<l.h.ng;++g) {
      Group q=at(l,f,g); ++cost.trackReads;
      Matrix m=q.m;
      assert(m.a>0 && m.a==m.d && m.b==0 && m.c==0);
      assert((!math || isUnitMatrix(m)) && (f || isUnitMatrix(m)));
      assert(q.alpha==1 || (math && q.alpha==0));
      Key k{label[g],{m.a,m.b,m.c,m.d,m.e,m.f,q.alpha}};
      label[g]=ids.emplace(k,ids.size()).first->second;
    }
    if(!f) initial=ids.size();
  }
  cout<<"group slots "<<label.size()<<" initial classes "<<initial
      <<" full classes "<<*max_element(label.begin(),label.end())+1<<'\n';
  return label;
}
struct Runs {
  U n=0,longest=0,beg=0,parts=0,points=0;
  Exclusions ex;
};
struct Order {
  map<U,Runs> table;
  U last=~0u,len=0,total=0;
  void add(U g,U ordinal) {
    auto& t=table[g];
    if(last!=g) { last=g; len=0; ++t.parts; ++total; }
    ++t.n;
    if(++len>t.longest) { t.longest=len; t.beg=ordinal+1-len; }
  }
};
Z fixed(float v,int bits,int bound) {
  double a=ldexp(double(v),bits);
  if(!(abs(a)<ldexp(1.,bound) && trunc(a)==a)) {
    cerr<<"nonrepresentable dyadic: "<<hexfloat<<v<<" bits "<<bits<<" bound "<<bound<<'\n';
    abort();
  }
  return Z(a);
}
I gcdI(I a,I b) {
  if(a<0) a=-a;
  if(b<0) b=-b;
  while(b) { I r=a%b; a=b; b=r; }
  return a;
}
template<size_t N> array<I,N> reduce(array<I,N> x) {
  assert(x[0]);
  I g=0; for(I i:x) g=gcdI(g,i);
  if(x[0]<0) g=-g;
  for(I& i:x) i/=g;
  return x;
}
using Motion=array<I,4>; // denominator, scale numerator, x,y offset numerators
Motion relative(Matrix a,Matrix b) {
  // Include the 4x equivalent-motion control, still below 2^87 per product.
  I s=fixed(a.a,24,27),t=fixed(b.a,24,27);
  return reduce(Motion{s,t,s*fixed(b.e,50,60)-t*fixed(a.e,50,60),
                           s*fixed(b.f,50,60)-t*fixed(a.f,50,60)});
}
void adjacent(const List& l) {
  L live=0,held=0,xOnly=0,xy=0,zoom=0,enter=0,leave=0,runs=0,classes=0;
  U fewest=~0u,most=0,split=0,peak=0;
  double ds=1,maxDX=0,maxDY=0;
  for(U f=1;f<l.h.frames;++f) {
    map<Motion,U,Less<Motion,&Cost::relativeCmp>> keys;
    vector<int> tag;
    for(U g=0;g<l.h.ng;++g) {
      auto a=at(l,f-1,g),b=at(l,f,g); cost.pairReads+=2;
      if(a.alpha&&b.alpha) tag.push_back(keys.emplace(relative(a.m,b.m),keys.size()).first->second);
      else tag.push_back(a.alpha?-1:(b.alpha?-2:-3));
    }
    vector<Motion> byId(keys.size());
    for(auto& [m,v]:keys) byId[v]=m;
    Order o;
    for(U i=0;i<l.draws.size();++i){
      int v=tag[l.draws[i].group]; ++cost.drawReads;
      if(v<0) {
        enter+=v==-2; leave+=v==-1;
        if(v!=-3) o.last=~0u; // never bridge a change in either ordering
        continue;
      }
      o.add(v,i); ++live;
      auto [s,t,x,y]=byId[v];
      if(s!=t) ++zoom;
      else if(y) ++xy;
      else if(x) ++xOnly;
      else ++held;
    }
    runs+=o.total; classes+=o.table.size();
    fewest=min(fewest,U(o.table.size())); most=max(most,U(o.table.size()));
    for(auto& [g,r]:o.table) {
      split+=r.parts>1; peak=max(peak,r.longest);
      auto [D,S,E,F]=byId[g];
      double z=double(S-D)/double(D);
      ds=min(ds,abs(z));
      for(double t:{0.,1.}) {
        maxDX=max(maxDX,abs(ldexp(double(E)/double(D),-50)+1920*t*z));
        maxDY=max(maxDY,abs(ldexp(double(F)/double(D),-50)+1080*t*z));
      }
    }
  }
  cout<<"adjacent viewport maxAbsDX "<<maxDX<<" maxAbsDY "<<maxDY<<" minAbsScaleChange "<<ds<<'\n';
  cout<<"adjacent liveBoth "<<live<<" static "<<held<<" xOnly "<<xOnly<<" otherTranslate "<<xy
      <<" scale "<<zoom<<" enter "<<enter<<" exit "<<leave<<" classes "<<classes
      <<" min/max "<<fewest<<"/"<<most<<" runs "<<runs<<" splitClasses "<<split<<" longest "<<peak<<'\n';
}

// Math bakes changed shapes into different nodes. Recover possible correspondences,
// not object IDs. Same fill and ordered verbs, arbitrary nonsingular affine map.
struct V { Z x,y; };
V operator-(V a,V b){return {a.x-b.x,a.y-b.y};}
I det(V a,V b){return I(a.x)*b.y-I(a.y)*b.x;}
using Aff=array<I,7>; // denominator, a,b,c,d,e,f
Aff fit(const V* p,const V* q,U n) {
  if(!n) return {};
  U j=1;
  while(j<n && p[j].x==p->x && p[j].y==p->y) ++j;
  if(j==n) return {};
  V u=p[j]-*p,r=q[j]-*q;
  for(U k=j+1;k<n;++k) {
    ++cost.bases;
    V v=p[k]-*p,s=q[k]-*q;
    I D=det(u,v);
    if(!D) continue;
    if(!det(r,s)) return {};
    I a=I(r.x)*v.y-I(s.x)*u.y,b=I(r.y)*v.y-I(s.y)*u.y;
    I c=I(u.x)*s.x-I(v.x)*r.x,d=I(u.x)*s.y-I(v.x)*r.y;
    I e=D*q->x-a*p->x-c*p->y,f=D*q->y-b*p->x-d*p->y;
    for(U h=0;h<n;++h) {
      ++cost.controls;
      if(a*p[h].x+c*p[h].y+e!=D*q[h].x || b*p[h].x+d*p[h].y+f!=D*q[h].y) return {};
    }
    return reduce(Aff{D,a,b,c,d,e,f});
  }
  return {};
}
int kind(Aff m) {
  auto [D,a,b,c,d,e,f]=m;
  if(D!=a || D!=d || b || c) return 3;
  return f?2:(e?1:0);
}
struct Match {
  L counts[4]{},steps=0,ambiguous=0;
  U best=0,distinctBest=0,bestFrame=0,source=0,target=0,maxX=0;
  void report(const char* what) const {
    cout<<what<<" same "<<counts[0]<<" x "<<counts[1]<<" otherT "<<counts[2]<<" affine "<<counts[3]
        <<" stepsMoving "<<steps<<" ambiguousMovingEdges "<<ambiguous<<" longestMoving "<<best
        <<" fromFrame "<<bestFrame<<" ordinals "<<source<<"/"<<target<<" maxX "<<maxX
        <<" maxMovingUniqueRun "<<distinctBest<<'\n';
  }
};
struct Link { U i,j; Aff m; };
void score(const vector<Link>& links,const vector<U>& a,const vector<U>& b,U frame,Match& s) {
  vector<U> left(a.size()),right(b.size());
  for(auto& e:links) { ++left[e.i]; ++right[e.j]; ++s.counts[kind(e.m)]; }
  map<pair<U,U>,tuple<Aff,U,U>> dp;
  bool any=false;
  for(auto& [i,j,m]:links) {
    if(!kind(m)) continue;
    any=true;
    U run=1,unique=left[i]==1&&right[j]==1;
    s.ambiguous+=!unique;
    auto it=dp.find({i-1,j-1});
    if(it!=dp.end() && get<0>(it->second)==m) {
      run+=get<1>(it->second);
      if(unique) unique+=get<2>(it->second);
    }
    dp[{i,j}]={m,run,unique};
    if(run>s.best) { s.best=run; s.bestFrame=frame; s.source=a[i+1-run]; s.target=b[j+1-run]; }
    if(kind(m)==1) s.maxX=max(s.maxX,run);
    s.distinctBest=max(s.distinctBest,unique);
  }
  s.steps+=any;
}
template<class Audit> void switches(const List& l,Audit audit) {
  vector<V> points;
  for(P p:l.points) points.push_back({fixed(p.x,27,39),fixed(p.y,27,39)});
  U degenerate=0;
  for(auto d:l.draws) {
    assert(isUnitMatrix(d.local) && !l.inks[d.paint].kind && d.alpha==1);
    auto p=l.paths[d.path];
    auto v=points.data()+p.p;
    degenerate+=!fit(v,v,p.count)[0];
  }
  cout<<"math latticePoints "<<points.size()<<" degenerate "<<degenerate<<" selfControlVisits "<<cost.controls<<'\n';
  Match all,gaps;
  for(U f=1;f<l.h.frames;++f) {
    vector<U> a,b,fence;
    U anchors=0;
    for(U i=0;i<l.draws.size();++i){
      U g=l.draws[i].group;
      bool x=at(l,f-1,g).alpha,y=at(l,f,g).alpha;
      if(x) a.push_back(i);
      if(y) b.push_back(i);
      fence.push_back(anchors); anchors+=x&&y;
    }
    vector<Link> loose,tight;
    for(U i=0;i<a.size();++i) for(U j=0;j<b.size();++j) {
      ++cost.pairs;
      Draw u=l.draws[a[i]],v=l.draws[b[j]];
      if(a[i]==b[j] || u.rule!=v.rule || l.inks[u.paint].rgba!=l.inks[v.paint].rgba) continue;
      Path p=l.paths[u.path],q=l.paths[v.path];
      if(p.count!=q.count || p.n!=q.n) continue;
      U k=0;
      for(;k<p.n;++k){
        ++cost.verbs;
        if(l.verbs[p.v+k]!=l.verbs[q.v+k]) break;
      }
      if(k!=p.n) continue;
      auto m=fit(points.data()+p.p,points.data()+q.p,p.count);
      if(!m[0]) continue;
      loose.push_back({i,j,m});
      if(fence[a[i]]==fence[b[j]] && !at(l,f,u.group).alpha && !at(l,f-1,v.group).alpha)
        tight.push_back({i,j,m});
      else ++cost.conflicts;
    }
    score(loose,a,b,f-1,all); score(tight,a,b,f-1,gaps);
    audit(f-1,a,b,tight);
  }
  all.report("anyDifferentNode"); gaps.report("exitEntrySameGap");
}

// For each maximal interval of constant draw membership, walk actual order
// front-to-back. Count participating classes once, not once per draw.
struct Coverage {
  L raw=0,live=0,alone=0,lower=0,upper=0,both=0;
  L spans=0,visibleSpans=0,aloneSpans=0,fragments=0,rows=0,rawRows=0;
  U peak=0;
  int end=-1,ve=-1,ae=-1;
  U rowParts=0;
  void finishRow() {
    rows+=ve>=0; rawRows+=end>=0; peak=max(peak,rowParts);
    rowParts=0; ve=end=ae=-1;
  }
  void add(int x,int y,bool visible,bool below,bool above) {
    L n=y-x;
    raw+=n; spans+=end!=x; end=y;
    if(!visible) return;
    live+=n;
    if(ve!=x) { ++visibleSpans; ++rowParts; }
    ve=y;
    if(above&&below) both+=n;
    else if(above) upper+=n;
    else if(below) lower+=n;
    else { alone+=n; aloneSpans+=ae!=x; ae=y; }
  }
  void print(U c) const {
    assert(live==alone+upper+lower+both);
    cout<<"class "<<c<<" raw "<<raw<<" live "<<live<<" alone "<<alone<<" below "<<lower<<" above "<<upper
        <<" both "<<both<<" hidden "<<raw-live<<" spans "<<spans<<"/"<<visibleSpans<<"/"<<aloneSpans
        <<" rows "<<rawRows<<"/"<<rows<<" peakPieces "<<peak<<" reentry "<<fragments<<'\n';
  }
};
struct Site {
  U g; bool opaque;
};
struct Totals {
  L blank=0,one=0,multi=0,rawMulti=0,returning=0,cut=0,skyLive=0,skyMixed=0;
  U peak=0;
};
void interval(const set<U,greater<U>>& active,const vector<Site>& site,vector<Coverage>& stats,
              Totals& out,int x,int y,bool sky) {
  ++cost.intervals;
  L n=y-x;
  if(sky) assert(active.count(0));
  // Small ordered lists; bookkeeping comparisons charged explicitly.
  vector<U> raw,live;
  bool stop=false,again=false;
  U last=~0u;
  for(U i:active) {
    ++cost.visits;
    auto [g,solid]=site[i];
    if(sky && i==0) {
      if(!stop) { out.skyLive+=n; if(!live.empty()) out.skyMixed+=n; }
      break;
    }
    bool seen=false;
    for(U h:raw) { ++cost.listCmp; if(h==g) { seen=true; break; } }
    if(!seen) raw.push_back(g);
    if(stop) { out.cut+=n; continue; }
    if(!seen) live.push_back(g);
    else if(last!=g) { stats[g].fragments+=n; again=true; }
    last=g;
    stop=solid;
  }
  out.rawMulti+=n*(raw.size()>1); out.returning+=n*again;
  out.peak=max(out.peak,U(live.size()));
  if(live.empty()) out.blank+=n;
  else if(live.size()>1) out.multi+=n;
  else out.one+=n;

  for(U i=0;i<raw.size();++i)
    stats[raw[i]].add(x,y,i<live.size(),i+1<live.size(),i>0);
}

struct Hit { int x; U i; int sign; };
void visibility(const List& l,const vector<U>& label,const Order& order,bool math,U largest) {
  constexpr int W=1920,H=1080,Q=1024;
  Stats work;
  Sweep s(W,H,work);
  vector<Line> lines;
  s.capture=&lines;
  vector<vector<Hit>> bins(H);
  vector<Site> sites(l.draws.size());
  vector<int> winding(sites.size());
  vector<Coverage> table(l.h.ng);
  L checks=0,poses=0,peakBytes=0;
  Totals totals;
  for(U f=0;f<l.h.frames;++f) {
    // Independent ray test at a varying centre on one row per frame.
    int checkY=(f*53+345)%H,checkX=(f*71+430)%W;
    set<U,greater<U>> oracle;
    L hits=0;
    for(U i=0;i<sites.size();++i) {
      auto d=l.draws[i];
      Group g=at(l,f,d.group);
      auto a=paint(l.inks[d.paint].rgba,d.alpha*g.alpha,false).a;
      if(!a) continue;
      if(i==0 && !math) assert(a==one);
      ++poses;
      sites[i]={label[d.group],a==one};
      lines.clear(); s.flatten(l,d,g.m);
      int direct=0;
      for(auto [p,q]:lines) {
        ++cost.edges;
        int dx=q.x-p.x,dy=q.y-p.y;
        if(!dy) continue;
        int wx=checkX*Q+Q/2,wy=checkY*Q+Q/2;
        Z cross=Z(dx)*(wy-p.y)-Z(dy)*(wx-p.x);
        if(p.y<=wy && wy<q.y && cross<=0) ++direct;
        if(q.y<=wy && wy<p.y && cross>=0) --direct;
        int sign=dy>0?1:-1;
        if(dy<0) { swap(p,q); dy=-dy; dx=-dx; }
        int lo=clamp(p.y,0,H*Q),hi=clamp(q.y,0,H*Q);
        // First centre >= intersection, top included, bottom excluded.
        for(int y=(lo+Q/2-1)/Q;y<(hi+Q/2-1)/Q;++y) {
          Z num=Z(p.x-Q/2)*dy+Z(dx)*(Q*y+Q/2-p.y),den=Z(dy)*Q;
          int x=num<=0?0:int(min<Z>(W,(num+den-1)/den));
          bins[y].push_back({x,i,sign}); ++hits;
        }
      }
      if(d.rule?(direct&1):direct) oracle.insert(i);
    }
    cost.events+=hits; cost.peakEvents=max(cost.peakEvents,hits);
    L bytes=lines.capacity()*sizeof(Line)+bins.capacity()*sizeof(vector<Hit>);
    for(auto& b:bins) bytes+=b.capacity()*sizeof(Hit);
    peakBytes=max(peakBytes,bytes);
    for(int y=0;y<H;++y) {
      auto& row=bins[y];
      sort(row.begin(),row.end(),[](Hit a,Hit b){
        ++cost.sortCmp; return tie(a.x,a.i)<tie(b.x,b.i);
      });
      set<U,greater<U>> active;
      int prev=0;
      auto flush=[&](int x) {
        if(prev<x) {
          if(checkY==y && prev<=checkX && checkX<x) { assert(active==oracle); ++checks; }
          interval(active,sites,table,totals,prev,x,!math);
        }
        prev=x;
      };
      for(U j=0;j<row.size();) {
        auto [x,i,sign]=row[j++];
        flush(x);
        while(j<row.size() && row[j].i==i && row[j].x==x) sign+=row[j++].sign;
        auto& v=winding[i];
        v+=sign;
        if(l.draws[i].rule?(v&1):v) active.insert(i);
        else active.erase(i);
      }
      flush(W); assert(active.empty());
      for(auto& t:table) t.finishRow();
      row.clear();
    }
    assert(all_of(winding.begin(),winding.end(),[](int w){return w==0;}));
  }
  assert(checks==l.h.frames && totals.blank+totals.one+totals.multi==L(W)*H*l.h.frames);
  cout<<"centre blank "<<totals.blank<<" one "<<totals.one<<" mixed "<<totals.multi
      <<" beforeCutMixed "<<totals.rawMulti<<" reentry "<<totals.returning
      <<" peak "<<totals.peak<<" skippedDrawCentres "<<totals.cut
      <<" skyLive "<<totals.skyLive<<" skyWithOthers "<<totals.skyMixed<<'\n';
  U most=largest;
  L totalRaw=0,totalLive=0;
  for(auto& [g,r]:order.table) {
    auto& t=table[g];
    if(t.live>table[most].live) most=g;
    totalRaw+=t.raw; totalLive+=t.live;
  }
  cout<<"centre summedClassArea "<<totalRaw<<" summedLive "<<totalLive<<" mostLive "<<most<<'\n';
  table[largest].print(largest);
  if(most!=largest) table[most].print(most);
  cout<<"diagnostic poses "<<poses<<" lines "<<cost.edges<<" events "<<cost.events
      <<" peakEvents "<<cost.peakEvents<<" peakBinLineCapacityBytes "<<peakBytes
      <<" sortCmp "<<cost.sortCmp<<" intervals "<<cost.intervals<<" activeVisits "<<cost.visits
      <<" listCmp "<<cost.listCmp<<" directSites "<<checks<<'\n';
}

void run(const char* file,bool math) {
  cost={};
  List l(file);
  cout<<(math?"math":"flat")<<" frames "<<l.h.frames<<" fps "<<l.h.fps<<" points "<<l.h.np<<'\n';
  auto mask=ancestry(l,file);
  auto label=tracks(l,math);
  Exclusions all;
  Order order;
  for(U i=0;i<l.draws.size();++i){
    Draw d=l.draws[i]; U c=label[d.group],k=l.inks[d.paint].kind;
    order.add(c,i);
    order.table[c].points+=l.paths[d.path].count;
    order.table[c].ex.add(k,mask[i]); all.add(k,mask[i]);
  }
  all.print("source");
  U split=0,largest=order.table.begin()->first,constant=0,changing=0,moving=0;
  for(auto& [g,t]:order.table) {
    split+=t.parts>1;
    if(t.longest>order.table[largest].longest) largest=g;
    U group=l.draws[t.beg].group;
    bool fixedInk=true,fixedPose=true;
    for(U f=1;f<l.h.frames;++f) {
      auto q=at(l,f,group);
      fixedPose&=isUnitMatrix(q.m);
      fixedInk&=q.alpha==at(l,0,group).alpha;
    }
    if(!fixedInk) changing+=t.n;
    else if(!fixedPose) moving+=t.n;
    else constant+=t.n;
  }
  auto t=order.table[largest];
  cout<<"used "<<order.table.size()<<" wholeRuns "<<order.total<<" split "<<split<<" fixed "<<constant
      <<" switching "<<changing<<" moving "<<moving<<" largestClass "<<largest<<" group "<<l.draws[t.beg].group
      <<" interval ["<<t.beg<<","<<t.beg+t.longest<<") members "<<t.n<<" points "<<t.points<<'\n';
  t.ex.print("largestClassSource");
  adjacent(l);
  cout<<"identification trackReads "<<cost.trackReads<<" trackKeyCmp "<<cost.trackCmp
      <<" drawScan "<<l.draws.size()<<" adjacentGroupReads "<<cost.pairReads
      <<" relativeKeyCmp "<<cost.relativeCmp<<" adjacentDrawReads "<<cost.drawReads<<'\n';
  if(math) {
    switches(l,[](auto&&...){});
    cout<<"search candidatePairs "<<cost.pairs<<" verbChecks "<<cost.verbs
        <<" basisTrials "<<cost.bases<<" controlsInclSelf "<<cost.controls<<" notSameGap "<<cost.conflicts<<'\n';
  }
  visibility(l,label,order,math,largest);
}
void controls() {
  V p[]={{0,0},{2,0},{0,2},{2,2}},q[]={{3,0},{5,0},{3,2},{5,2}};
  assert(kind(fit(p,q,4))==1);
  q[2].x+=2; q[3].x+=2;
  assert(kind(fit(p,q,4))==3);
  ++q[3].x; assert(!fit(p,q,4)[0]);
  vector<U> a{5,6,7},b{9,11,13};
  Aff m{1,1,0,0,1,1,0};
  Match s; score({{0,0,m},{1,1,m},{2,2,m},{2,1,m}},a,b,0,s);
  assert(s.maxX==3 && s.distinctBest==1);
  Matrix x{2,0,0,2,3,5},y{4,0,0,4,7,10},u{1,0,0,1,0,0},v{2,0,0,2,1,0};
  assert(relative(x,y)==relative(u,v));
  v.e=nextafterf(v.e,2); assert(relative(x,y)!=relative(u,v));
  Order o; o.add(1,0); o.add(2,1); o.add(1,2); assert(o.total==3 && o.table[1].parts==2);
  vector<Coverage> c(3);
  Totals t;
  vector<Site> site{{0,true},{1,true},{2,false},{1,false}};
  interval({3,2,1,0},site,c,t,0,4,false);
  assert(t.returning==4 && t.multi==4 && c[0].live==0 && c[1].fragments==4);
  site[3].opaque=true;
  interval({3,2,1,0},site,c,t,4,7,false);
  assert(t.one==3 && c[1].alone==3 && c[2].live==4 && c[1].visibleSpans==1);
  cout<<"controls passed\n";
}
}
#ifndef CHAINS_STUDY
int main(int argc,char** argv) {
  assert(argc==3);
  cout<<unitbuf;
  controls();
  run(argv[1],true); run(argv[2],false);
}
#endif
