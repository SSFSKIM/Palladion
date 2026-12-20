// Direct source witness. Inputs: one row of flattened segments per
// paint. No cells, candidate class, point taps or packed alpha.
#pragma once
#include "palladion/curve/flatten.h"
#include "palladion/render/tier0/display_list.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
#include <utility>
#include <vector>

namespace pqfilm::direct {
using std::size_t;
struct Point { double x,y; };
struct Edge { Point a,b; double weight; };
enum class Fans { All,ChangesOnly };
enum class Shape { Unknown,Zero,Constant,Boundary };
struct Cost {
  size_t rows=0,visits=0,legs=0,stored=0,whole=0,pairs=0,events=0;
  size_t atoms=0,rays=0,tests=0,jumps=0,radial=0;
  size_t changes=0,throughAnchor=0;
};

class Pixel {
  using F=long double;
  using Rule=palladion::render::tier0::FillRule;
  using Seg=palladion::curve::Segment;
  struct V {
    F x,y;
    friend bool operator==(V,V)=default;
  };
  static constexpr size_t none=size_t(-1);
  static constexpr V square[]={{0,0},{1,0},{1,1},{0,1}};
  struct Leg { V a,b; size_t id=none; };
  struct Support {
    Leg line;
    std::vector<Leg> spans;
    std::vector<V> knots;
    bool horizontal() const {
      return std::abs(line.b.x-line.a.x)>=std::abs(line.b.y-line.a.y);
    }
    F key(V p) const {
      if (horizontal()) return line.b.x>line.a.x ? p.x : -p.x;
      return line.b.y>line.a.y ? p.y : -p.y;
    }
    bool covered(V p) const {
      const F v=key(p);
      for (auto s:spans) {
        const F a=key(s.a),b=key(s.b);
        if (std::min(a,b)<v && v<std::max(a,b)) return true;
      }
      return false;
    }
  };
  struct Layer { std::vector<Leg> row; F factor; Rule rule; };
  std::vector<Support> supports;
  std::vector<Layer> layers;
  F base=1;
  F low=1,high=0;

  static F tail(F x,F y,F d) {
    const F q=x-d;
    return (x-(d+q))+(q-y);
  }
  static constexpr F eps=std::numeric_limits<F>::epsilon();
  // Exact ties only. On cancellation, equal rounded products are
  // not proof of coincidence unless their residuals agree too.
  int orient(Leg l,V c) {
    if (l.a==c || l.b==c) return 0;
    const F x=l.b.x-l.a.x,y=l.b.y-l.a.y,u=c.x-l.a.x,v=c.y-l.a.y;
    if ((!x&&!u) || (!y&&!v)) return 0;
    const F a=x*v,b=y*u;
    if (std::abs(a-b)>16*eps*(std::abs(a)+std::abs(b))) return a>b ? 1 : -1;
    if (a==b && a!=0 && !tail(l.b.x,l.a.x,x) && !tail(l.b.y,l.a.y,y) &&
        !tail(c.x,l.a.x,u) && !tail(c.y,l.a.y,v) &&
        std::fma(x,v,-a)==std::fma(y,u,-b)) return 0;
    failure="sign";
    return 0;
  }
  bool open(Leg l) {
    if (l.a==l.b || std::min(l.a.x,l.b.x)>=1 || std::max(l.a.x,l.b.x)<=0 ||
        std::min(l.a.y,l.b.y)>=1 || std::max(l.a.y,l.b.y)<=0) return false;
    bool plus=false,minus=false;
    for (V p:square) {
      const int s=orient(l,p);
      plus|=s>0; minus|=s<0;
    }
    return plus && minus;
  }
  static bool unit(V p) { return p.x>=0 && p.x<=1 && p.y>=0 && p.y<=1; }
  void walls() {
    for (size_t i=0;i<4;++i) {
      Leg l{square[i],square[(i+1)%4],i};
      supports.push_back({l,{l},{l.a,l.b}});
    }
  }
  // Group exact collinears BEFORE splitting, even when their finite
  // extents differ. The active spans, not their hull, determine jumps.
  void insert(Leg& s) {
    if (supports.empty()) walls();
    size_t i=4;
    for (;i<supports.size();++i) {
      const Leg l=supports[i].line;
      if (!orient(l,s.a) && !orient(l,s.b)) break;
    }
    s.id=i;
    if (i==supports.size()) supports.push_back({s,{},{}});
    auto& k=supports[i];
    k.spans.push_back(s);
    for (V p:{s.a,s.b}) if (unit(p)) k.knots.push_back(p);
    ++cost.legs;
  }
  // At most one meeting per pair of different supports. Both finite
  // spans must reach it. Share the computed vertex between both lists.
  void meet(Support& a,Support& b) {
    for (Leg s:a.spans) for (Leg t:b.spans) {
      ++cost.pairs;
      const int u=orient(s,t.a),v=orient(s,t.b);
      if (u*v>0) continue;
      const int r=orient(t,s.a),q=orient(t,s.b);
      if (r*q>0) continue;
      V p{};
      if (!u) p=t.a;
      else if (!v) p=t.b;
      else if (!r) p=s.a;
      else if (!q) p=s.b;
      else {
        const F dx=s.b.x-s.a.x,dy=s.b.y-s.a.y,ex=t.b.x-t.a.x,ey=t.b.y-t.a.y;
        const F d=dx*ey-dy*ex;
        if (!(std::abs(d)>16*eps*(std::abs(dx*ey)+std::abs(dy*ex)))) {
          failure="parallel";
          return;
        }
        const F h=((t.a.x-s.a.x)*ey-(t.a.y-s.a.y)*ex)/d;
        p={ex==0 ? t.a.x : std::fma(h,dx,s.a.x),ey==0 ? t.a.y : std::fma(h,dy,s.a.y)};
      }
      if (unit(p)) {
        a.knots.push_back(p);
        b.knots.push_back(p);
        ++cost.events;
      }
      return;
    }
  }

  // Evaluate both one-sided limits at an open atom midpoint. A
  // symbolic displacement +/-epsilon*(-dy,dx) cannot walk over a
  // narrower layer. Vertex ties use the same half-open ray on both.
  bool filled(const Layer& layer,V p,size_t id,int sign) {
    ++cost.rays;
    int winding=0;
    const Leg l=sign ? supports[id].line : Leg{};
    const F nx=sign*(l.a.y-l.b.y),ny=sign*(l.b.x-l.a.x);
    auto above=[&](F y){return y>p.y || (y==p.y && ny<0);};
    for (Leg s:layer.row) {
      ++cost.tests;
      if (above(s.a.y)==above(s.b.y)) continue;
      int side=sign && s.id==id ? 0 : orient(s,p);
      if (!side) {
        const F delta=(s.b.x-s.a.x)*ny-(s.b.y-s.a.y)*nx;
        if (!delta) { failure="ray"; return false; }
        side=delta>0 ? 1 : -1;
      }
      if ((side>0)==(s.b.y>s.a.y)) winding+=side;
    }
    return layer.rule==Rule::NonZero ? winding!=0 : winding%2!=0;
  }
  F attenuate(F t,F factor) {
    const F v=t*factor;
    if (t>0 && factor>0 && (!(v>0) || !(v<t))) failure="level";
    return v;
  }
  F limit(V p,size_t id,int sign) {
    F t=base;
    for (const auto& paint:layers) {
      if (filled(paint,p,id,sign)) t=attenuate(t,paint.factor);
      if (!t) break;
    }
    return t;
  }
  void emit(V a,V b,F w,int orientation) {
    ++cost.jumps;
    if (!orientation) { ++cost.radial; return; }
    if (orientation<0) { std::swap(a,b); w=-w; }
    Edge e{{double(a.x),double(a.y)},{double(b.x),double(b.y)},double(w)};
    const F cross=F(e.a.x)*e.b.y-F(e.a.y)*e.b.x;
    if (!(cross>0) || !e.weight || !double(cross*w/2)) { failure="narrow"; return; }
    edges.push_back(e);
  }
  void sweep(size_t id) {
    auto& k=supports[id];
    auto& v=k.knots;
    std::sort(v.begin(),v.end(),[&](V a,V b){return k.key(a)<k.key(b);});
    v.erase(std::unique(v.begin(),v.end()),v.end());
    if (v.size()<2) { failure="clip"; return; }
    const int orientation=orient(k.line,{0,0});
    V start=v.front();
    F prev=0;
    for (size_t i=1;i<v.size();++i) {
      const V a=v[i-1],b=v[i],mid{(a.x+b.x)/2,(a.y+b.y)/2};
      if (!(k.key(a)<k.key(mid) && k.key(mid)<k.key(b))) { failure="order"; return; }
      F w=0;
      if (k.covered(mid)) {
        ++cost.atoms;
        const F left=limit(mid,id,1),right=id<4 ? 0 : limit(mid,id,-1);
        w=left-right;
        if (id>=4) {
          low=std::min({low,left,right});
          high=std::max({high,left,right});
          if (w) {
            ++cost.changes;
            if (!orientation) ++cost.throughAnchor;
          }
        }
        if (w && std::abs(w)<=16*eps*(1+layers.size())*std::max(left,right)) failure="jump";
      }
      if (prev!=w) {
        if (prev) emit(start,a,prev,orientation);
        start=a; prev=w;
      }
    }
    if (prev) emit(start,v.back(),prev,orientation);
  }

 public:
  std::vector<Edge> edges;
  Cost cost;
  Shape shape=Shape::Unknown;
  const char* failure=nullptr;

  // Resident capacities at observation, not transient allocator peaks.
  size_t dynamicBytes() const {
    size_t n=edges.capacity()*sizeof(Edge)+supports.capacity()*sizeof(Support)
            +layers.capacity()*sizeof(Layer);
    for (const auto& s:supports) n+=s.spans.capacity()*sizeof(Leg)+s.knots.capacity()*sizeof(V);
    for (const auto& l:layers) n+=l.row.capacity()*sizeof(Leg);
    return n;
  }

  void add(std::span<const Seg> row,float alpha,Rule rule,int x=0,int y=0) {
    if (failure || !base || !alpha) return;
    if (!(alpha>0 && alpha<=1)) { failure="paint"; return; }
    ++cost.rows;
    const size_t before=cost.legs;
    Layer layer{{},1-F(alpha),rule};
    for (const auto& s:row) {
      ++cost.visits;
      Leg l{{F(s.x0)-x,F(s.y0)-y},{F(s.x1)-x,F(s.y1)-y}};
      if (open(l)) insert(l);
      if (std::max(l.a.x,l.b.x)>=0 && l.a.y!=l.b.y) layer.row.push_back(l);
    }
    if (cost.legs==before) {
      if (filled(layer,{.5L,.5L},none,0)) {
        base=attenuate(base,layer.factor);
        ++cost.whole;
      }
    } else {
      cost.stored+=layer.row.size();
      layers.push_back(std::move(layer));
    }
  }
  bool finish(Fans mode=Fans::All) {
    if (!failure && base) {
      if (supports.empty() && mode==Fans::All) walls();
      for (size_t i=4;i<supports.size() && !failure;++i)
        for (size_t j=0;j<i && !failure;++j) meet(supports[j],supports[i]);
      // Interior limits on every open atom suffice: any two faces
      // can be joined by a path avoiding the finite vertex set.
      // A radial atom may not emit a fan but still separates faces.
      if (mode==Fans::All)
        for (size_t i=0;i<4 && !failure;++i) sweep(i);
      for (size_t i=4;i<supports.size() && !failure;++i) sweep(i);
      if (mode==Fans::ChangesOnly && cost.changes)
        for (size_t i=0;i<4 && !failure;++i) sweep(i);
      if (!failure && cost.legs && !cost.changes && low!=high) failure="inconsistent";
      if (!failure && cost.changes && edges.empty()) failure="empty";
    }
    if (failure) edges.clear();
    else if (cost.changes) shape=Shape::Boundary;
    else shape=(cost.legs ? high : base)>0 ? Shape::Constant : Shape::Zero;
    return !failure;
  }
};
} // namespace pqfilm::direct
