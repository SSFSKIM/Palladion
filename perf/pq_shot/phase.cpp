// Piece/pixel topology before any opaque cut. No renderer dependencies.
#define LATTICE_STUDY
#include "actors.cpp"

constexpr int Q=1024,T=16*Q;
#ifndef CUT_STUDY
struct Contact {
  U d;
  int x,y;
  bool operator<(const Contact& b) const {return tie(d,y,x)<tie(b.d,b.y,b.x);}
  bool operator==(const Contact&) const=default;
};
#endif
struct Reach { I lo,hi,den; };
static Reach bandX(Line l,int top,int height) {
  auto [a,b]=l;
  if(a.y>b.y) swap(a,b);
  assert(top<=b.y && top+height>=a.y);
  if(a.y==b.y) return {min(a.x,b.x),max(a.x,b.x),1};
  I den=b.y-a.y;
  auto x=[&](int y){return a.x*den+I(y-a.y)*(b.x-a.x);};
  I x0=x(max(a.y,top)),x1=x(min(b.y,top+height));
  return {min(x0,x1),max(x0,x1),den};
}
#ifndef CUT_STUDY
// Control: bin the whole edge with floor/floor, then independently perform
// the closed intersection from endpoints and a separating line test.
static bool meets(Line e,int x,int y) {
  int x0=x*Q,y0=y*Q;
  auto [a,b]=e;
  if(min(a.x,b.x)>x0+Q || min(a.y,b.y)>y0+Q ||
     max(a.x,b.x)<x0 || max(a.y,b.y)<y0) return false;
  auto side=[&](int dx,int dy){
    return I(b.x-a.x)*(y0+dy-a.y)-I(b.y-a.y)*(x0+dx-a.x);
  };
  auto values={side(0,0),side(Q,0),side(0,Q),side(Q,Q)};
  return *min_element(values.begin(),values.end())<=0 && *max_element(values.begin(),values.end())>=0;
}
struct Result {
  L edges=0,visits=0,closed=0,lower=0,right=0,removed=0,removedDraw=0,classes=0;
  L baseChanged=0,changedList=0,tiles=0;
  vector<uint8_t> eligibility;
  vector<pair<U,U>> labels;
};
struct Counters { U last=UINT32_MAX, draws=0; };
static void add(Counters& c,U d) {
  if(c.last!=d) {c.last=d;++c.draws;}
}
static Result classify(const vector<EdgeRef>& edges,int w,int h,int tx,int ty,const Result* baseline) {
  vector<Counters> raw(w*h),exact(w*h);
  Result r;
  r.eligibility.resize(w*h);
  for(auto [line,d]:edges) {
    auto [a,b]=line;
    a.x+=tx*Q; b.x+=tx*Q; a.y+=ty*Q; b.y+=ty*Q;
    if(a.x==b.x && a.y==b.y) continue;
    ++r.edges;
    Line l{a,b};
    int start=min(a.y,b.y),end=max(a.y,b.y);
    vector<pair<int,int>> control,stream;
    // Shift cropped comparison region with the geometry, in an unbounded
    // plane, so no loss of support at one edge can count as a class change.
    int top=ty,bottom=ty+h-1,left=tx,right=tx+w-1;
    for(int j=max(down(start,T),down(top,16));j<=min(down(end,T),down(bottom,16));++j) {
      auto [lo,hi,den]=bandX(l,j*T,T);
      for(int i=max(down(lo,T*den),down(left,16));i<=min(down(hi,T*den),down(right,16));++i) {
        ++r.tiles;
        for(int y=max(j*16,top);y<=min(j*16+15,bottom);++y) {
          if(start>(y+1)*Q || end<y*Q) continue;
          for(int x=max(i*16,left);x<=min(i*16+15,right);++x) {
            ++r.visits;
            if(meets(l,x,y)) control.emplace_back(y,x);
          }
        }
      }
    }
    for(int y=max(top,-down(-start,Q)-1);y<=min(bottom,down(end,Q));++y) {
      auto [lo,hi,den]=bandX(l,y*Q,Q);
      for(int x=max(left,-down(-lo,Q*den)-1);x<=min(right,down(hi,Q*den));++x) {
        ++r.closed;
        U at=U((y-ty)*w+x-tx);
        add(raw[at],d);
        // A closed contact can be unassigned only on the tile's last
        // pixel row or column. The x test must use the WHOLE tile band.
        if((y&15)==15 && start==(y+1)*Q) { ++r.lower; continue; }
        if((x&15)==15 && lo==I(x+1)*Q*den) {
          auto block=bandX(l,(y/16)*T,T);
          if(block.lo==I(x+1)*Q*block.den) { ++r.right; continue; }
        }
        stream.emplace_back(y,x);
        add(exact[at],d);
      }
    }
    sort(control.begin(),control.end());
    assert(control==stream);
  }
  for(size_t i=0;i<exact.size();++i) {
    r.removedDraw+=exact[i].draws!=raw[i].draws;
    r.removed+=(exact[i].draws>=2)!=(raw[i].draws>=2);
    r.classes+=exact[i].draws>=2;
    r.eligibility[i]=uint8_t(exact[i].draws>=2);
    if(baseline) r.baseChanged+=baseline->eligibility[i]!=r.eligibility[i];
  }
  return r;
}
static vector<EdgeRef> rects(int start,int end,int shift) {
  vector<EdgeRef> out;
  auto rect=[&](int a,int b,U id){
    Edge v[]={{a,Q},{b,Q},{b,14*Q},{a,14*Q},{a,Q}};
    for(int j=0;j<4;++j) out.push_back({{v[j],v[j+1]},id});
  };
  rect(Q,15*Q+end,0); rect(start+shift,18*Q,1);
  return out;
}
static void controls() {
  for(int endpoint:{249,263}) {
    auto edges=rects(16*Q,endpoint,0);
    auto base=classify(edges,32,16,0,0,nullptr);
    U hits=0,point=0;
    for(int k=0;k<64;++k) {
      bool hit=xs[k]*8<endpoint;
      hits+=hit;
      if(k%16==8 && hit) point|=1u<<(k/16);
    }
    int analytic=(255*endpoint+512)/Q,mask=(255*int(hits)+32)/64;
    assert(hits==16 && point==4 && analytic!=mask);
    cout<<"edge="<<endpoint<<" hits="<<hits<<" point="<<point<<" analytic="<<analytic<<" mask="<<mask<<" codes=";
    for(int dx=0;dx<=16;++dx) {
      auto r=classify(edges,32,16,dx,0,&base);
      bool complex=r.eligibility[7*32+15];
      assert(complex==(dx%16!=0));
      cout<<(complex?mask:analytic)<<",";
    }
    cout<<endl;
  }
  // Contact at the right edge of one pixel row; the same segment reaches
  // inside the left tile elsewhere, so a row-only rejection would be wrong.
  vector<EdgeRef> slope={{{{15*Q,5*Q},{17*Q,9*Q}},0},
                         {{{15*Q+249,3*Q},{15*Q+249,12*Q}},1}};
  auto r=classify(slope,32,16,0,0,nullptr);
  assert(r.eligibility[7*32+15]);
}
static void check(const List& l,U f,const char* name) {
  int w=1920,h=1080;
  Stats st; Sweep sweep(w,h,st);
  vector<Line> lines; sweep.capture=&lines;
  vector<EdgeRef> edges;
  for(U d=0;d<l.draws.size();++d) {
    auto draw=l.draws[d]; auto g=l.groups.at(f*l.h.ng+draw.group);
    if(draw.alpha*g.alpha==0) continue;
    lines.clear(); sweep.flatten(l,draw,g.m);
    for(auto line:lines) edges.push_back({line,d});
  }
  Result base;
  for(auto [x,y]:vector<pair<int,int>>{{0,0},{1,0},{4,0},{0,1},{7,9},{16,16}}) {
    auto r=classify(edges,w,h,x,y,x||y?&base:nullptr);
    if(x==16 && y==16) assert(!r.baseChanged);
    cout<<name<<" shift="<<x<<","<<y<<" edges="<<r.edges<<" bins="<<r.tiles<<" tests="<<r.visits
        <<" closed="<<r.closed<<" omittedY="<<r.lower<<" omittedX="<<r.right
        <<" countDiff="<<r.removedDraw<<" closedClassDiff="<<r.removed
        <<" complex="<<r.classes<<" changedClass="<<r.baseChanged<<endl;
    if(!x && !y) base=move(r);
  }
}
#include "arc.h"
int main(int argc,char** argv) {
  assert(argc==3);
  controls();
  search();
  check(List(argv[1]),51,"math");
  check(List(argv[2]),51,"parallax");
}
#endif
