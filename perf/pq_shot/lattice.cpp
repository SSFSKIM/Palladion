// A different way to organize a 64-sample winding resolver. Compare all signed
// edge contributions at each incidence, including the corner correction terms.
#define LATTICE_STUDY
#include "actors.cpp"
constexpr int unit=1024;

struct PairMask { L yes,uncertain; };
template<int Q,int S> struct Field {
  PairMask table[4*Q][2048/S]{};
  Field() {
    // m is the minor component over D. normalized center C in [-1024,1024).
    for(int i=0;i<4*Q;++i) for(int j=0;j<2048/S;++j) {
      int m=i<2*Q?i-Q:i%Q;
      for(int k=0;k<64;++k) {
        int a=xs[k]*8-512,b=sy(k)-512;
        int shift=i<2*Q?a:i<3*Q?-b:b;
        int slope=i<2*Q?-b:a;
        int left=(j*S-1024+shift)*Q+m*slope;
        int lo=left+min(0,slope)-Q,hi=left+max(0,slope)+(S+1)*Q;
        if(lo>0) table[i][j].yes|=L(1)<<k;
        else if(hi>0) table[i][j].uncertain|=L(1)<<k;
      }
    }
  }
};
struct LineTest {
  Edge a,b;
  I dx,dy,denom,recip;
  int shift;
  U order;
  int dir;
  LineTest(Line l,Directions& patterns,bool angular=true):a(l.a),b(l.b) {
    dir=a.y<b.y?1:(a.y>b.y?-1:0);
    order=angular?patterns.locate(l):0;
    if(dir<0) swap(a,b);
    dx=b.x-a.x; dy=b.y-a.y;
    denom=max<I>({abs(dx),dy,1});
    assert(denom<(1<<26));
    shift=14+int(bit_width(L(denom)));
    recip=(I(1)<<shift)/denom;
  }
  template<int Q> int cell() const {
    if(dy>=abs(dx)) return min(2*Q-1,Q+down(dx*Q,denom));
    return (dx>0?2:3)*Q+down(dy*Q,denom);
  }
};
// Sign and a row mask. Use the actual y offsets, including the four labelled points.
static L above(int v) {
  int k=clamp(v/16,0,64);
  if(k<64 && sy(k)<v) ++k;
  return ~low(k);
}
struct Summary {
  L pieces=0,eligible=0,lookups=0,retest=0,zero=0,ties=0,angular=0;
  L edgePixels=0,bitAdds=0,carry=0,maxTest=0,maxEdges=0,slow=0;
  L waves=0,issue=0,testIssue=0;
};
struct Prepared {
  const LineTest& e;
  I center;
  L range;
  int X,Y;
  Prepared(const LineTest& line,int x,int y):e(line),X(x),Y(y) {
    center=(X+512-e.a.x)*e.dy-(Y+512-e.a.y)*e.dx;
    range=above(e.a.y-Y)&~above(e.b.y-Y);
  }
  I side(U k) const { return center+(xs[k]*8-512)*e.dy-(sy(k)-512)*e.dx; }
  template<int Q,int S> L field(int cell,const Field<Q,S>& f,Summary& c,int& tested) const {
    tested=0;
    if(!range) return 0;
    c.eligible+=popcount(range);
    if(center>=1024*e.denom) return range;
    if(center<=-1024*e.denom) return 0;
    ++c.lookups;
    int k=(1024+int((center*e.recip)>>e.shift))/S;
    auto [mask,maybe]=f.table[cell][clamp(k,0,2048/S-1)];
    maybe&=range;
    tested=popcount(maybe); c.retest+=tested;
    c.zero+=!tested;
    c.maxTest=max<L>(c.maxTest,tested);
    while(maybe) {
      U j=countr_zero(maybe); maybe&=maybe-1;
      if(side(j)>0) mask|=L(1)<<j;
    }
    return mask&range;
  }
  L angular(const Direction& p,Summary& c) const {
    if(!range) return 0;
    int l=0,r=64;
    while(l<r) {
      int k=(l+r)/2;
      ++c.angular;
      if(side(p.order[k])>0) l=k+1; else r=k;
    }
    return p.prefix[l]&range;
  }
};

// Addition is modulo 2^n, with n chosen so the magnitude cannot reach 2^n.
// Pixel-corner baseline can be arbitrary: increment fields alone are checked.
struct Planes {
  L b[32]={};
  int n;
  explicit Planes(int bound):n(bit_width(U(bound))){}
  void add(L mask,int dir,Summary& s) {
    if(!mask) return;
    ++s.bitAdds;
    for(int j=0;mask && j<n;++j) {
      ++s.carry;
      L carry=mask&(dir>0?b[j]:~b[j]); b[j]^=mask; mask=carry;
    }
  }
  void check(const int* ref) {
    for(U k=0;k<64;++k) {
      U value=0; for(int j=0;j<n;++j) value|=U(b[j]>>k&1)<<j;
      assert(value==(U(ref[k])&((1u<<n)-1)));
    }
  }
};

#ifndef WIND_STUDY
template<int Q,int S> struct Trial {
  Directions ranks;
  Field<Q,S> table;
  Summary s;
  L edges=0,draws=0;
  struct Site { int x,y; U edge; };
  vector<Site> sites;
  vector<LineTest> lines;
  vector<int> cells;
  vector<Line> original;
  vector<int> maxPerIteration;
  int n=0;
  void group() {
    if(!n) return;
    ++s.waves;
    s.issue+=maxPerIteration.size();
    for(int v:maxPerIteration) s.testIssue+=v;
    n=0; maxPerIteration.clear();
  }
  void pixel(U from,U to) {
    int ref[64]={};
    int x=sites[from].x*unit,y=sites[from].y*unit;
    ++s.edgePixels;
    s.maxEdges=max<L>(s.maxEdges,to-from);
    s.slow+=to-from>8;
    Planes p(4*(to-from));
    if(to-from>maxPerIteration.size()) maxPerIteration.resize(to-from);
    for(U i=from;i<to;++i) {
      ++s.pieces;
      U id=sites[i].edge;
      auto l=original[id];
      auto& e=lines[id];
      Prepared v(e,x,y);
      int tested;
      L m=v.field(cells[id],table,s,tested);
      assert(m==v.angular(ranks.table[e.order],s));
      maxPerIteration[i-from]=max(maxPerIteration[i-from],tested);
      // Independent exact sample control, using the directed input itself.
      L check=0;
      int corner=0;
      if(e.a.y<=y && y<e.b.y && (x-e.a.x)*e.dy>(y-e.a.y)*e.dx) corner=e.dir;
      for(int k=0;k<64;++k) {
        int X=x+8*xs[k],Y=y+sy(k);
        I cross=I(X-l.a.x)*(l.b.y-l.a.y)-I(Y-l.a.y)*(l.b.x-l.a.x);
        bool inside=min(l.a.y,l.b.y)<=Y && Y<max(l.a.y,l.b.y);
        s.ties+=inside && !cross;
        int d=inside?(l.b.y>l.a.y?int(cross>0):-int(cross<0)):0;
        if(d) check|=L(1)<<k;
        if(l.a.x<x && l.a.y>y && l.a.y<=Y) --d;
        if(l.b.x<x && l.b.y>y && l.b.y<=Y) ++d;
        ref[k]+=d-corner;
      }
      assert(check==m);
      if(e.dir) p.add(m,e.dir,s);
      if(corner) p.add(full,-corner,s);
      if(l.a.x<x && l.a.y>y) p.add(above(l.a.y-y),-1,s);
      if(l.b.x<x && l.b.y>y) p.add(above(l.b.y-y),1,s);
    }
    p.check(ref);
    if(++n==32) group();
  }
  // Enumerate the inclusive segment-pixel incidences (also horizontal edges).
  // This deliberately bypasses the upstream analytic/complex and visibility
  // decisions; the probe is conditional on a request for all 64 points.
  static int first(I a,I b){return -down(-a,b)-1;}
  void probe(List& dl,int w,U f) {
    Stats stats;
    int h=w*9/16;
    Sweep sw(w,h,stats); sw.capture=&original;
    for(auto d:dl.draws) {
      auto g=dl.groups[f*dl.h.ng+d.group];
      if(d.alpha*g.alpha==0) continue;
      ++draws;
      original.clear(); lines.clear(); sites.clear(); cells.clear();
      sw.flatten(dl,d,g.m);
      for(auto l:original) {
        ++edges;
        U id=lines.size();
        auto& e=lines.emplace_back(l,ranks);
        cells.push_back(e.template cell<Q>());
        auto a=e.a,b=e.b;
        for(int y=max(0,first(a.y,unit));y<h && y*unit<=b.y;++y) {
          I den=max<I>(1,e.dy),lo=a.x,hi=b.x;
          if(e.dy) {
            lo=a.x*den+(max(a.y,y*unit)-a.y)*e.dx;
            hi=a.x*den+(min(b.y,(y+1)*unit)-a.y)*e.dx;
          }
          if(lo>hi) swap(lo,hi);
          int x0=max(0,first(lo,den*unit)),x1=min(w-1,down(hi,den*unit));
          for(int x=x0;x<=x1;++x) sites.push_back({x,y,id});
        }
      }
      sort(sites.begin(),sites.end(),[](Site a,Site b){return tie(a.y,a.x)<tie(b.y,b.x);});
      for(U i=0;i<sites.size();) {
        U j=i+1; while(j<sites.size() && sites[i].x==sites[j].x && sites[i].y==sites[j].y) ++j;
        pixel(i,j); i=j;
      }
    }
    group();
    cout<<"w="<<w<<" f="<<f<<" draws="<<draws<<" segments="<<edges<<" cells="<<s.edgePixels
        <<" incidences="<<s.pieces<<" over8="<<s.slow<<" maxEdges="<<s.maxEdges
        <<" full="<<s.pieces*64<<" eligible="<<s.eligible<<" ties="<<s.ties<<endl;
    cout<<"fieldB="<<sizeof(table)<<" lookups="<<s.lookups<<" zero="<<s.zero
        <<" retests="<<s.retest<<" maxRetests="<<s.maxTest<<" angular="<<s.angular
        <<" angleSetup="<<ranks.lookups<<" adds="<<s.bitAdds<<" carries="<<s.carry<<endl;
    cout<<"waves="<<s.waves<<" iterations="<<s.issue<<" retestIterations="<<s.testIssue
        <<" unoccupiedSlots="<<32*s.issue-s.pieces<<" retestSlots="<<32*s.testIssue<<endl;
  }
};
static void boundary() {
  Trial<8,32> t;
  // Hit each sample exactly, including diagonal chart boundaries, large
  // coordinate differences, and the neighboring integer offsets.
  for(int k=0;k<64;++k) for(int ax:{-16777215,-1024,-1,0,1,1024,16777215})
    for(int ay:{1,1024,16777215}) for(int delta=-1;delta<=1;++delta) {
      int x=8*xs[k]+delta,y=sy(k);
      Line l{{x-ax,y-ay},{x+ax,y+ay}};
      t.original={l}; t.sites={{0,0,0}};
      t.lines.clear();
      auto& e=t.lines.emplace_back(l,t.ranks);
      t.cells={e.cell<8>()};
      t.pixel(0,1);
    }
  assert(t.s.ties>=64*7*3);
  cout<<"boundary="<<t.s.pieces<<" exactTies="<<t.s.ties<<endl;
}
int main(int argc,char** argv) {
  assert(argc==3);
  boundary();
  List math(argv[1]),art(argv[2]);
  Trial<8,32>().probe(math,1920,51);
  Trial<8,32>().probe(art,1920,51);
  Trial<8,32>().probe(art,320,17);
  Trial<8,32>().probe(art,3840,17);
  rusage usage{}; getrusage(RUSAGE_SELF,&usage);
  cout<<"peakKiB="<<usage.ru_maxrss<<endl;
}
#endif
