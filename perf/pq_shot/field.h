// Inside impact. Compile only pixels with at least two edge drawings,
// each cutting the pixel with one chord. Parameterize in local grid units.
struct Plane {
  I a,b,c;
  int x,y; // a point on the boundary
  bool pos,neg;
  I side(int u,int v) const {return a*u+b*v+c;}
  bool at(int u,int v) const {
    I d=side(u,v);
    return (d>0 || (!a && d==0))?pos:neg;
  }
};
struct Chord {
  U id;
  Line l;
  Plane p{};
  L mask=0;
#ifdef SLAB_STUDY
  bool multi=false,odd=false;
  vector<Line> band[3]{};
  int center=0;
#endif
};
struct Site {
  int x,y;
  vector<Chord> e;
  vector<pair<U,L>> paints; // all edge and interior draws in order
  bool reject=false;
};
struct Charge {
  L pairTests=0,events=0,compares=0,fragments=0,updates=0,clipTests=0;
  L atoms=0,sampled=0,paint=0,rawPaint=0,maxAtoms=0,maxDepth=0;
  L packedTies=0,noSide=0,nested=0,overlaps=0,cross=0,identical=0,labels=0,rawPoint=0;
};
using Areas=map<L,double>;
struct Rat {
  I n,d;
  Rat(I num,I den):n(den<0?-num:num),d(abs(den)) {assert(d);}
  bool operator<(Rat b) const {return Exact(n)*b.d<Exact(b.n)*d;}
  long double value() const {return (long double)n/d;}
};
struct Turn { Rat t;L flip; };
static Areas integrate(const Site& s,Charge& cost) {
  Areas out;
  vector<Turn> turns;
  int n=int(s.e.size());
  // For each directed line, positive side is on the left. Include the
  // right border, directed up. Horizontal chords still split other lines.
  for(int i=0;i<=n;++i) {
    Plane h=i<n?s.e[i].p:Plane{-1,0,Q,Q,0,true,false};
    if(!h.a || h.pos==h.neg) continue;
    I dx=h.b,dy=-h.a;
    Rat lo(-h.y,dy),hi(Q-h.y,dy);
    if(hi<lo) swap(lo,hi);
    if(dx) {
      Rat a(-h.x,dx),b(Q-h.x,dx);
      lo=max(lo,min(a,b));hi=min(hi,max(a,b));
    }
    assert(lo<hi);
    L left=0;
    turns.clear();
    for(int j=0;j<n;++j) {
      auto p=s.e[j].p;
      L bit=L(1)<<j;
      if(p.pos==p.neg) {if(p.pos) left|=bit;continue;}
      bool positive=true;
      if(i!=j) {
        ++cost.pairTests;
        I u=p.side(h.x,h.y),v=p.a*dx+p.b*dy;
        if(!v) {
          // All chords use a canonical normal with positive x component
          // (or positive y for horizontal). Use ordinal at exact ties.
          positive=u>0 || (!u && j>i);
          cost.identical+=!u;
        } else {
          Rat t(-u,v);
          positive=v>0?!(lo<t):lo<t;
          if(lo<t && t<hi) {turns.push_back({t,bit});++cost.events;}
        }
      }
      if(positive?p.pos:p.neg) left|=bit;
    }
    sort(turns.begin(),turns.end(),[&](auto a,auto b){++cost.compares;return a.t<b.t;});
    auto give=[&](Rat stop) {
      if(!(lo<stop)) return;
      auto a=lo.value(),b=stop.value();
      double w=double((h.x+dx*(a+b)*.5L)*dy*(b-a)/(Q*Q));
      out[left]+=w; ++cost.updates;
      if(i<n) {out[left^(L(1)<<i)]-=w;++cost.updates;}
      ++cost.fragments;lo=stop;
    };
    for(auto e:turns) {give(e.t);left^=e.flip;}
    give(hi);
  }
  return out;
}
struct XY {double x,y;};
using Polygon=vector<XY>;
static Areas splitPolygons(const Site& s,Charge& cost) {
  Areas out;
  auto visit=[&](auto&& self,size_t i,const Polygon& r,L mask)->void {
    if(r.size()<3) return;
    double twice=0;
    for(size_t k=2;k<r.size();++k) {
      auto a=r[0],b=r[k-1],c=r[k];
      twice+=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
    }
    assert(twice>=-1e-5);
    if(twice<1e-10) return;
    if(i==s.e.size()) {out[mask]+=twice/(2.*Q*Q);return;}
    Plane h=s.e[i].p;
    auto side=[&](XY p){return h.a*p.x+h.b*p.y+h.c;};
    Polygon plus,minus;
    XY prev=r.back();
    double a=side(prev);
    for(auto p:r) {
      ++cost.clipTests;
      double b=side(p);
      if(a*b<0) {
        double t=a/(a-b);
        XY cut{prev.x+(p.x-prev.x)*t,prev.y+(p.y-prev.y)*t};
        plus.push_back(cut);minus.push_back(cut);
      }
      if(b>=0) plus.push_back(p);
      if(b<=0) minus.push_back(p);
      prev=p;a=b;
    }
    self(self,i+1,plus,mask|(L(h.pos)<<i));
    self(self,i+1,minus,mask|(L(h.neg)<<i));
  };
  visit(visit,0,{{0,0},{Q,0},{Q,Q},{0,Q}},0);
  return out;
}
static void validate(Areas& a,Areas& b) {
  double mass=0;
  for(auto [k,w]:a) {assert(w>=-1e-10 && abs(w-b[k])<1e-10);mass+=w;}
  for(auto [k,w]:b) assert(abs(w-a[k])<1e-10);
  assert(abs(mass-1)<1e-10);
  erase_if(a,[](auto v){return abs(v.second)<1e-13;});
}
static void setPlane(Chord& edge,const Site& s,const vector<Line>& row,bool odd,Charge& cost) {
  auto [a,b]=edge.l;
  int x=a.x-s.x*Q,y=a.y-s.y*Q;
  I dx=b.x-a.x,dy=b.y-a.y;
  I A=dy,B=-dx;
  if(A<0 || (!A && B<0)) {A=-A;B=-B;}
  Plane p{A,B,-A*x-B*y,x,y,true,false};
  int delta=dy?(dy>0?1:-1):(dx>0?-1:1);
  for(int k=0;k<64;++k) {
    int u=8*xs[k],v=sy(k),w=0;
    for(auto l:row) w+=winding(l,s.x*Q+u,s.y*Q+v);
    if(!k) {
      int lo=w-(p.at(u,v)?delta:0);
      p.pos=inside(lo+delta,odd);p.neg=inside(lo,odd);
    }
    bool fill=inside(w,odd);
    assert(p.at(u,v)==fill);
    edge.mask|=L(fill)<<k;
  }
  cost.rawPoint+=64*row.size();
  edge.p=p;
}
struct Comparison {
  Four::Hist point,pinned;
  L better=0,worse=0;
  void show(const char* name,int palette) const {
    cout<<name<<" palette="<<palette<<" point=";point.show();
    cout<<" ranked=";pinned.show();cout<<" better="<<better<<" worse="<<worse<<endl;
  }
};
#ifdef SLAB_STUDY
#include "slab.h"
#endif
#ifdef FRACTION_STUDY
#include "fraction.h"
#endif
#ifdef REPLAY_STUDY
#include "replay.h"
#endif
static void compare(const Site& s,const vector<Color>& colors,U bg,Charge& cost,
                    Order& order,Comparison (&cmp)[2]) {
#ifdef SLAB_STUDY
  auto areas=slab::build(s,2,slab::along,true),fresh=slab::build(s,1,slab::across);
  auto local=slab::build(s,2,slab::plain);
  validate(areas,local);
  auto direct=slab::build(s,0,slab::baseline);
  validate(areas,direct);
  if(none_of(s.e.begin(),s.e.end(),[](auto& e){return e.multi;})) {
    auto ref=splitPolygons(s,cost);
    validate(areas,ref);
    ++slab::clipChecks;
  }
#else
  auto areas=integrate(s,cost),fresh=splitPolygons(s,cost);
#endif
  validate(areas,fresh);
  cost.atoms+=areas.size();cost.maxAtoms=max<L>(cost.maxAtoms,areas.size());
  cost.maxDepth=max<L>(cost.maxDepth,s.e.size());
  array<L,64> raw{},rank{};
  for(size_t i=0;i<s.e.size();++i) {
    auto& e=s.e[i];
    double area=0;
    for(auto [word,w]:areas) if((word>>i)&1) area+=w;
    assert(area>=-1e-10 && area<=1+1e-10);
    auto r=Order::Word{e.mask,e.mask,e.mask,false};
#ifdef SLAB_STUDY
    if(!e.multi)
#endif
      r=order.choose(e.l,even(U(floor(clamp(area,0.,1.)*65536+.5))),e.mask);
    cost.noSide+=r.refused;
    cost.labels+=bool((r.raw^r.plain)&named);
    for(int k=0;k<64;++k) {
      raw[k]|=((r.raw>>k)&1)<<i;
      rank[k]|=((r.pinned>>k)&1)<<i;
    }
  }
  Areas points,adjusted;
  for(int k=0;k<64;++k) {points[raw[k]]+=1./64;adjusted[rank[k]]+=1./64;}
  cost.sampled+=points.size();
  for(auto [key,w]:adjusted) if(!areas.count(key)) { ++cost.overlaps;break; }
  for(auto [key,w]:points) if(!areas.count(key)) { ++cost.nested;break; }
  if(s.e.size()==2 && areas.size()==4) ++cost.cross;
#ifdef REPLAY_STUDY
  replay::begin(s,areas,points,raw,colors);
#endif
#ifdef FRACTION_STUDY
  auto fractions=fraction::build(s,areas);
#endif
  for(int edit=0;edit<2;++edit) {
    auto resolveWord=[&](L m,L& blends) {
      Color v{};
      for(auto [d,bits]:s.paints) if(bits==full || (m&bits)) {
        Color src=colors[d-1];
        if(edit) for(int j=0;j<3;++j)
          src[j]=(d>>(j+2))&1?src[3]-src[j]:0;
        v=pq_shot::obs::over(v,src);
        ++blends;
      }
      return v;
    };
    auto result=[&](const Areas& book,L& blends) {
      array<double,4> sum{};
      for(auto [word,w]:book) {
        auto c=resolveWord(word,blends);
        for(int j=0;j<4;++j) sum[j]+=w*c[j];
      }
      Color v{};
      for(int j=0;j<4;++j) v[j]=U(floor(sum[j]+.5));
      return pixel(v,bg);
    };
    L unused=0;
    U ref=result(areas,edit?unused:cost.paint);
    U p=result(points,edit?unused:cost.rawPaint),r=result(adjusted,unused);
#ifdef REPLAY_STUDY
    replay::expect(edit,ref,p);
#endif
    // Fresh packed result uses the reference partition. Test
    // near Q24 half ties separately from geometric weight disagreement.
    cost.packedTies+=result(fresh,unused)!=ref;
    U ep=difference(p,ref),er=difference(r,ref);
#ifdef FRACTION_STUDY
    for(int j=0;j<3;++j) {
      auto& stats=fraction::arm[j];
      auto d=difference(result(fractions[j],edit?unused:stats.blends),ref);
      stats.errors[edit].record(d);
      stats.better[edit]+=d<ep;
      stats.worse[edit]+=d>ep;
    }
#endif
    auto& c=cmp[edit];
    c.point.record(ep);c.pinned.record(er);
    c.better+=er<ep;c.worse+=er>ep;
  }
}
static void evaluate(const Drawing& art,const vector<Color>& colors,U bg,int w,int h,const char* name) {
  Census c(w,h);
  c.build(art);
  vector<Site> sites;
  vector<int> ids(w*h,-1);
  for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
    auto& cell=c.c[y*w+x];
    if(cell.open.prior<=cell.cut) continue;
    ids[y*w+x]=int(sites.size());
    sites.push_back({x,y,{},{},false});
  }
  vector<vector<pair<int,U>>> byDraw(art.size());
  L candidateScans=0,open=0;
  for(U d=1;d<=art.size();++d) for(auto l:art[d-1].segments)
    c.each(l,[&](int x,int y,I,I){
      ++candidateScans;
      int i=ids[y*w+x];
      if(i<0 || d<=c.c[y*w+x].cut || !hit(l,x,y,true,true)) return;
      ++open;
      auto& s=sites[i];
      if(!s.e.empty() && s.e.back().id==d) {
#ifdef SLAB_STUDY
        s.e.back().multi=true;
        s.e.back().band[2].push_back(l);
#else
        s.reject=true;
#endif
        return;
      }
      s.e.push_back({d,l});
#ifdef SLAB_STUDY
      s.e.back().band[2].push_back(l);
#endif
    });
  L admitted=0,depth2=0,edgeCount=0,depthLimit=0;
  for(int i=0;i<int(sites.size());++i) {
    auto& s=sites[i];
    if(s.e.size()>=64) {++depthLimit;s.reject=true;}
    if(s.reject) {ids[s.y*w+s.x]=-1;continue;}
    assert(s.e.size()>=2);++admitted;depth2+=s.e.size()==2;
    for(U j=0;j<s.e.size();++j) {
      auto& e=s.e[j];
      byDraw[e.id-1].push_back({i,j});
      ++edgeCount;
    }
  }
  Charge cost;
  L center=0,fill=0,rowEdges=0;
  vector<vector<Line>> rows(h);
#ifdef SLAB_STUDY
  slab::reset();
  vector<vector<Line>> columns(w);
  vector<int> active;
#endif
  for(U d=1;d<=art.size();++d) {
    auto& path=art[d-1];
    vector<int> touched;
    if(!byDraw[d-1].empty()) for(auto l:path.segments) {
#ifdef SLAB_STUDY
      for(int x=max(0,down(min(l.a.x,l.b.x),Q));x<w && x*Q<max(l.a.x,l.b.x);++x) {
        if(columns[x].empty()) active.push_back(x);
        columns[x].push_back({{l.a.y,l.a.x},{l.b.y,l.b.x}});
      }
#endif
      for(int y=max(0,down(min(l.a.y,l.b.y),Q));y<h && y*Q<max(l.a.y,l.b.y);++y) {
        if(rows[y].empty()) touched.push_back(y);
        rows[y].push_back(l); ++rowEdges;
      }
    }
    for(auto [i,j]:byDraw[d-1]) {
      auto& s=sites[i];
#ifdef SLAB_STUDY
      slab::capture(s.e[j],s,rows[s.y],columns[s.x],path.odd,cost);
#else
      setPlane(s.e[j],s,rows[s.y],path.odd,cost);
#endif
      s.paints.push_back({d,L(1)<<j});
    }
    for(int y:touched) rows[y].clear();
#ifdef SLAB_STUDY
    for(int x:active) columns[x].clear();
    active.clear();
#endif
    spans(path,Q,512,w,h,0,0,center,[&](int x,int y,int acc){
      int i=ids[y*w+x];
      if(i<0 || d<c.c[y*w+x].cut) return;
      auto& p=sites[i].paints;
      if(!p.empty() && p.back().first==d) {
#ifdef SLAB_STUDY
        auto& e=sites[i].e[countr_zero(p.back().second)];
        assert(e.id==d);
        e.center=acc;
#endif
      } else if(inside(acc,path.odd)) {p.push_back({d,full});++fill;}
    });
  }
  cout<<name<<" multi="<<sites.size()<<" admitted="<<admitted<<" depth2="<<depth2
      <<" depthLimit="<<depthLimit<<" edges="<<edgeCount<<" uniform="<<fill
      <<" discovery="<<c.closed<<" centerOpaque="<<c.centerCross<<" rescan="<<candidateScans
      <<" open="<<open<<" centerAll="<<center<<" rowEdges="<<rowEdges<<" rayTerms="<<cost.rawPoint<<endl;
  Order order;
  Comparison cmp[2];
#ifdef REPLAY_STUDY
  replay::reset();
#endif
#ifdef FRACTION_STUDY
  fraction::reset();
#endif
#ifdef SLAB_STUDY
  slab::stress();
  for(auto& s:sites) if(!s.reject) for(auto& e:s.e) slab::reduce(e,s.x*Q,s.y*Q,slab::trace);
#endif
  for(auto& s:sites) if(!s.reject) compare(s,colors,bg,cost,order,cmp);
#ifdef SLAB_STUDY
  slab::show(name);
#endif
  cout<<name<<" pairs="<<cost.pairTests<<" events="<<cost.events<<" sort="<<cost.compares
      <<" fragments="<<cost.fragments<<" updates="<<cost.updates<<" clipTests="<<cost.clipTests
      <<" words="<<cost.atoms<<"/"<<cost.sampled<<" blends="<<cost.paint<<"/"<<cost.rawPaint
      <<" maxAtoms="<<cost.maxAtoms<<" maxDepth="<<cost.maxDepth<<" depth2Cross="<<cost.cross
      <<" coincidentTests="<<cost.identical<<" packedTie="<<cost.packedTies<<endl;
  cout<<name<<" rankRefused="<<cost.noSide<<" plainLabelChange="<<cost.labels
      <<" absentPoint="<<cost.nested<<" absentRank="<<cost.overlaps<<endl;
  for(int j=0;j<2;++j) cmp[j].show(name,j);
#ifdef REPLAY_STUDY
  replay::check(name,colors,bg);
#endif
#ifdef FRACTION_STUDY
  fraction::report(name);
#endif
}
