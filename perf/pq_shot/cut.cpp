// Is the change in complexity caused by bin coverage, by the cut, or both?
#define CUT_STUDY
#include "phase.cpp"
struct Frac {
  I num,den;
  bool strict;
  bool operator<(Frac b) const {return num*b.den<b.num*den;}
};
// Exact Liang-Barsky intersection with independent lower and upper openness.
static bool hit(Line l,int x,int y,bool lower,bool upper) {
  Frac lo{0,1,false},hi{1,1,false};
  auto add=[&](int p,int q,bool strict) {
    // p+t*q >= 0 (or > 0)
    if(q==0) return p>0 || (!strict && p==0);
    if(q>0) {
      Frac r{-p,q,strict};
      if(lo<r) lo=r;
      else if(!(r<lo)) lo.strict|=strict;
    } else {
      Frac r{p,-q,strict};
      if(r<hi) hi=r;
      else if(!(hi<r)) hi.strict|=strict;
    }
    return true;
  };
  auto [a,b]=l;
  return add(a.x-x*Q,b.x-a.x,lower) && add(a.y-y*Q,b.y-a.y,lower) &&
         add((x+1)*Q-a.x,a.x-b.x,upper) && add((y+1)*Q-a.y,a.y-b.y,upper) &&
         (lo<hi || (!(hi<lo) && !lo.strict && !hi.strict));
}
struct PathInfo { vector<Line> segments; bool opaque=false,odd=false; };
using Drawing=vector<PathInfo>;
struct History {
  U latest=0,prior=0;
  void put(U draw) { if(draw!=latest) {prior=latest;latest=draw;} }
  bool complex(U floor) const {return prior>floor;}
};
struct Cell {
  History closed,half,open;
  U cut=0;
};
struct RayCrossing {
  int row,col,dir;
  bool operator<(const RayCrossing& b) const {return pair(row,col)<pair(b.row,b.col);}
};
// Visit the intervals with filled centre (pixels) or upper-left corner
// (tiles). Empty-assignment tests are made by the caller. One strict ray
// per nonhorizontal segment per queried row, with a checked return to zero.
template<class Fn> static void spans(const PathInfo& draw,int unit,int sample,
    int w,int h,int dx,int dy,L& charged,Fn visit) {
  vector<RayCrossing> d;
  for(auto [a,b]:draw.segments) {
    if(a.y==b.y) continue;
    int sign=a.y<b.y?1:-1;
    if(sign<0) swap(a,b);
    for(int j=max(0,-down(sample-dy-a.y,unit));j<h && j*unit+sample<b.y+dy;++j) {
      I den=b.y-a.y;
      I x=(a.x+dx-sample)*den+I(j*unit+sample-dy-a.y)*(b.x-a.x);
      d.push_back({j,clamp(1+down(x,unit*den),0,w),sign});
    }
  }
  sort(d.begin(),d.end()); charged+=d.size();
  int acc=0,prior=0,y=-1;
  for(auto [row,col,dir]:d) {
    if(row!=y) { assert(!acc); y=row; }
    if constexpr(is_invocable_v<Fn,int,int,int>) {
      // Some consumers need the actual signed winding, even when an
      // even-odd fill is transparent. Zero is the implicit initial value.
      if(acc) for(int i=prior;i<col;++i) visit(i,row,acc);
    } else if(draw.odd?(acc&1):acc) for(int i=prior;i<col;++i) visit(i,row);
    acc+=dir; prior=col;
  }
  assert(!acc);
}

struct Census {
  int w,h;
  vector<Cell> c;
  L closed=0,half=0,open=0,centerCross=0,centerFill=0,centerCut=0;
  Census(int width,int height):w(width),h(height),c(w*h){}
  template<class Fn> void each(Line line,Fn fn) const {
    auto [a,b]=line;
    int start=min(a.y,b.y),end=max(a.y,b.y);
    for(int y=max(0,-down(-start,Q)-1);y<=min(h-1,down(end,Q));++y) {
      auto [lo,hi,den]=bandX(line,y*Q,Q);
      for(int x=max(0,-down(-lo,Q*den)-1);x<=min(w-1,down(hi,Q*den));++x) fn(x,y,lo,den);
    }
  }
  void build(const Drawing& art) {
    for(U id=1;id<=art.size();++id) {
      auto& shape=art[id-1];
      for(auto l:shape.segments) each(l,[&](int x,int y,I,I){
        assert(hit(l,x,y,false,false));
        auto& v=c[y*w+x];
        ++closed; v.closed.put(id);
        if(hit(l,x,y,false,true)) { ++half; v.half.put(id); }
        if(hit(l,x,y,true,true)) { ++open; v.open.put(id); }
      });
      if(shape.opaque) spans(shape,Q,512,w,h,0,0,centerCross,[&](int x,int y) {
        ++centerFill;
        auto& v=c[y*w+x];
        if(v.open.latest!=id) { v.cut=id; ++centerCut; }
      });
    }
  }
  struct State {
    vector<uint8_t> bits;
    L bins=0,expanded=0,tileCross=0,tileFill=0,g2=0,withClosed=0,withHalf=0,withOpen=0;
    L pixelClosed=0,pixelHalf=0,pixelOpen=0,closedOnly=0,cutOnly=0,halfOnly=0,openOnly=0;
    L pixelChanged=0,raw=0;
  };
  State phase(const Drawing& art,int tx,int ty) const {
    State s;
    int nx=(w+tx+15)/16,ny=(h+ty+15)/16;
    vector<U> original(nx*ny),expanded(nx*ny),cut(nx*ny),wide(nx*ny);
    vector<History> local(w*h);
    for(U id=1;id<=art.size();++id) {
      auto& draw=art[id-1];
      for(auto l:draw.segments) {
        auto [a,b]=l;
        int ymin=min(a.y,b.y),ymax=max(a.y,b.y);
        int y0=ymin+ty*Q,y1=ymax+ty*Q;
        for(int y=max(0,-down(-y0,T)-1);y<=min(ny-1,down(y1,T));++y) {
          auto [lo,hi,den]=bandX(l,y*T-ty*Q,T);
          lo+=I(tx)*Q*den; hi+=I(tx)*Q*den;
          for(int x=max(0,-down(-lo,T*den)-1);x<=min(nx-1,down(hi,T*den));++x) {
            expanded[y*nx+x]=id; ++s.expanded;
            if(y>=down(y0,T) && x>=down(lo,T*den)) {
              original[y*nx+x]=id; ++s.bins;
            }
          }
        }
        each(l,[&](int x,int y,I lo,I den){
          int px=x+tx,py=y+ty;
          if((py&15)==15 && ymin==(y+1)*Q) return;
          if((px&15)==15 && lo==I(x+1)*Q*den) {
            auto block=bandX(l,(py/16)*T-ty*Q,T);
            if(block.lo==I(x+1)*Q*block.den) return;
          }
          assert(original[py/16*nx+px/16]==id);
          local[y*w+x].put(id);
        });
      }
      if(draw.opaque) spans(draw,T,0,nx,ny,tx*Q,ty*Q,s.tileCross,[&](int x,int y) {
        ++s.tileFill; U at=y*nx+x;
        if(original[at]!=id) cut[at]=id;
        if(expanded[at]!=id) wide[at]=id;
      });
    }
    s.bits.resize(w*h);
    for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
      U p=y*w+x,j=(y+ty)/16*nx+(x+tx)/16;
      auto& v=c[p];
      bool old=local[p].complex(cut[j]),full=v.closed.complex(wide[j]),
        half=v.half.complex(cut[j]),open=v.open.complex(cut[j]);
      // Open-interior test makes an opaque centre with no interior
      // crossing a provably uniform reset. A tile cut must imply it.
      assert(v.cut>=cut[j] && wide[j]<=cut[j]);
      bool postClosed=v.closed.complex(v.cut),postHalf=v.half.complex(v.cut),
           postOpen=v.open.complex(v.cut);
      s.g2+=old; s.withClosed+=full; s.withHalf+=half; s.withOpen+=open;
      s.pixelClosed+=postClosed; s.pixelHalf+=postHalf; s.pixelOpen+=postOpen;
      s.closedOnly+=full!=old; s.halfOnly+=half!=old; s.openOnly+=open!=old;
      s.cutOnly+=postOpen!=open; s.pixelChanged+=postOpen!=old;
      s.raw+=local[p].complex(0);
      s.bits[p]=U(old)+2*U(full)+4*U(half)+8*U(open)+16*U(postOpen);
    }
    return s;
  }
};
#ifndef IMPACT_STUDY
static void runCase(const Drawing& art,int w,int h,const char* name) {
  Census c(w,h);
  c.build(art);
  cout<<name<<" contacts="<<c.closed<<"/"<<c.half<<"/"<<c.open
      <<" centerCross="<<c.centerCross<<" centerFill="<<c.centerFill<<" centersCut="<<c.centerCut<<endl;
  vector<uint8_t> prev;
  for(auto [x,y]:vector<pair<int,int>>{{0,0},{1,0},{4,0},{0,1},{7,9},{16,16}}) {
    auto r=c.phase(art,x,y);
    if(prev.empty()) prev=r.bits;
    L diff[5]={};
    for(U i=0;i<prev.size();++i) for(int k=0;k<5;++k) diff[k]+=((r.bits[i]^prev[i])>>k)&1;
    assert(!diff[4]);
    if(x==16 && y==16) assert(r.bits==prev);
    cout<<name<<" shift="<<x<<","<<y<<" bins="<<r.bins<<"/"<<r.expanded
        <<" tileCross="<<r.tileCross<<" tileFill="<<r.tileFill<<" pre="<<r.raw
        <<" post="<<r.g2<<"/"<<r.withClosed<<"/"<<r.withHalf<<"/"<<r.withOpen
        <<" pixel="<<r.pixelClosed<<"/"<<r.pixelHalf<<"/"<<r.pixelOpen
        <<" vsG2="<<r.closedOnly<<"/"<<r.halfOnly<<"/"<<r.openOnly<<"/"<<r.pixelChanged
        <<" extraPixelCut="<<r.cutOnly<<" phase="<<diff[0]<<"/"<<diff[1]<<"/"<<diff[2]<<"/"<<diff[3]<<"/"<<diff[4]<<endl;
  }
}
static void shot(const List& l,const char* name) {
  Drawing art;
  Stats st; Sweep s(1920,1080,st);
  vector<Line> lines; s.capture=&lines;
  for(auto d:l.draws) {
    auto g=l.groups.at(51*l.h.ng+d.group);
    if(!d.alpha || !g.alpha) continue;
    auto& a=art.emplace_back();
    lines.clear(); s.flatten(l,d,g.m);
    for(auto e:lines) if(e.a.x!=e.b.x || e.a.y!=e.b.y) a.segments.push_back(e);
    a.opaque=(l.inks[d.paint].rgba>>24)==255 && d.alpha*g.alpha==1;
    a.odd=d.rule;
  }
  runCase(art,1920,1080,name);
}
static void controls() {
  auto test=[](Line l,bool half,bool open) {
    assert(hit(l,0,0,false,false) && hit(l,0,0,false,true)==half && hit(l,0,0,true,true)==open);
  };
  test({{Q,0},{Q,Q}},false,false); test({{0,0},{0,Q}},true,false);
  test({{0,-1},{0,0}},true,false); test({{Q,-1},{Q,0}},false,false);
  test({{Q,1},{1,Q}},true,true); test({{-1,1},{1,-1}},true,false);
  test({{Q/2,Q},{Q,Q/2}},true,true); test({{0,Q},{-1,Q+1}},false,false);
  auto rect=[](int x,int y,int u,int v) {
    Edge p[]={{x,y},{u,y},{u,v},{x,v},{x,y}};
    PathInfo r; r.opaque=true;
    for(int i=0;i<4;++i) r.segments.push_back({p[i],p[i+1]});
    return r;
  };
  Drawing art={rect(22*Q+512,2*Q,38*Q,14*Q),rect(15*Q+512,-2*Q,34*Q,18*Q),{}};
  auto& arc=art[2]; arc.opaque=true;
  Edge p[]={{937,-1},{71,200},{695,376},{183,440},{985,535},{231,584},
            {745,745},{199,872},{881,1025},{2048,1025},{2048,-1},{937,-1}};
  for(int i=0;i<11;++i) {
    auto a=p[i],b=p[i+1]; a.x+=22*Q; a.y+=7*Q; b.x+=22*Q; b.y+=7*Q;
    arc.segments.push_back({a,b});
  }
  Census c(48,24); c.build(art);
  auto a=c.phase(art,0,0),b=c.phase(art,1,0);
  auto id=7*48+22;
  cout<<"hidden flags="<<int(a.bits[id])<<"/"<<int(b.bits[id])<<endl;
  assert(a.bits[id]==0 && b.bits[id]==15);
}
int main(int argc,char** argv) {
  assert(argc==3);
  controls();
  shot(List(argv[1]),"math"); shot(List(argv[2]),"parallax");
}
#endif
