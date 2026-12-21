// Private centre-footprint test. Keep depth, near/far clipping,
// interpolators and finite-precision raster rules out of this count.
namespace screen {
struct Support {
  P low,high;
  std::array<P,4> projected;
  double reach;
  struct Limit { P n; double hi; };
  std::array<Limit,4> edges;
  bool box(P x) const {
    return low.x<x.x && x.x<high.x && low.y<x.y && x.y<high.y;
  }
  bool covers(P x) const {
    if (!box(x)) return false;
    for (auto edge:edges) if (!(dot(x,edge.n)<edge.hi)) return false;
    return true;
  }
};

double filterReach(const Pose& h) {
  // For a centre p and filter offset d, the exact image of
  // p + s*d equals F(p) + DF(p)*d at s = w(p)/(w(p)-g.d).
  // Bound s before rejecting ANY offscreen corner. Required samples
  // may straddle the viewport edge even when the ink does not.
  double least=std::numeric_limits<double>::infinity();
  for (P v:corners) least=min(least,h.w(v*half));
  const double change=.5*(abs(h.g.x)+abs(h.g.y));
  if (!(least>change)) throw std::domain_error("inverse horizon or footprint pole");
  return .5*least/(least-change);
}

Support make(const Pose& h, P radius) {
  auto m=h.clip();
  std::array<P,4> proj;
  for (int i=0;i<4;++i) {
    P u{radius.x*corners[i].x,radius.y*corners[i].y};
    auto row=[&](int r) {return m.m[r][0]*u.x+m.m[r][1]*u.y+m.m[r][3];};
    double w=row(3);
    if (!(w>0)) throw std::domain_error("forward horizon");
    proj[i]={half*row(0)/w,-half*row(1)/w};
  }
  const double reach=filterReach(h);
  Support out;
  out.projected=proj;
  out.reach=reach;
  auto bound=[&](P n) {
    double value=-std::numeric_limits<double>::infinity();
    for (auto q:proj) value=max(value,dot(q,n));
    double sample=0;
    for (auto offset:offsets) sample=max(sample,dot(n,offset));
    // 1/8 pixel slack on top of the actual sample support. Neither
    // this nor the CPU census bounds floating point error in a shader.
    return value+sample+(reach+.125)*(abs(n.x)+abs(n.y));
  };
  out.low={-bound({-1,0}),-bound({0,-1})};
  out.high={bound({1,0}),bound({0,1})};
  for (int i=0;i<4;++i) {
    P edge=proj[(i+1)%4]-proj[i];
    P n={edge.y,-edge.x};
    if (dot(n,h.centre-proj[i])>0) n=n*(-1);
    out.edges[i]={n,bound(n)};
  }
  return out;
}

// The existing glyph descriptor stores one axis-aligned plane
// rectangle across the shutter, not four unrelated vertices per pose.
struct PlaneBox {
  P lo{INFINITY,INFINITY},hi{-INFINITY,-INFINITY};
  void include(P v){
    lo={min(lo.x,v.x),min(lo.y,v.y)};
    hi={max(hi.x,v.x),max(hi.y,v.y)};
  }
  P corner(int i) const {
    return {corners[i].x<0?lo.x:hi.x,corners[i].y<0?lo.y:hi.y};
  }
};

PlaneBox outward(PlaneBox out) {
  auto low=[](double x){return std::nextafter(float(x),-INFINITY);};
  auto high=[](double x){return std::nextafter(float(x),INFINITY);};
  out.lo={low(out.lo.x),low(out.lo.y)};
  out.hi={high(out.hi.x),high(out.hi.y)};
  return out;
}

// One reciprocal per pose and glyph, given the plane transform,
// inverse map and viewport reach. Avoid projecting and inverting
// all 64 vertex sums. The fixture's sample pattern is symmetric.
PlaneBox fastBox(const Poses& path,P r) {
  PlaneBox out;
  for (const auto& h:path) {
    const double radius=filterReach(h)+.125;
    auto support=[&](P n) {
      return radius*(abs(n.x)+abs(n.y))+max(abs(dot(n,offsets[0])),abs(dot(n,offsets[1])));
    };
    const auto m=h.clip();
    const double delta=abs(m.m[3][0])*r.x+abs(m.m[3][1])*r.y;
    if (!(delta<1)) throw std::domain_error("forward horizon");
    // F(q)=u, W=1/w(q). Then F(q+v)=(u+W*A*v)/(1+W*g.v).
    // For signed plane row a with extent R, subtract R first:
    // the numerator is at most W*(a-R*g).v. Bound the denominator
    // separately. Never divide before checking the expanded support.
    const double high=1+delta;
    const double den=1-high*support(h.g);
    if (!(den>0)) throw std::domain_error("expanded support crossed horizon");
    const double scale=high/den;
    auto extent=[&](P a,double R){return R+scale*support(a-h.g*R);};
    out.include({extent(h.a.x,r.x),extent(h.a.y,r.y)});
    out.include({-extent(h.a.x*(-1),r.x),-extent(h.a.y*(-1),r.y)});
  }
  return outward(out);
}

PlaneBox sharedBox(const Poses& path,P radius,bool expand) {
  PlaneBox out;
  for (const auto& h:path) {
    const auto support=make(h,radius);
    for (P q:support.projected) {
      if (!expand) {out.include(h.at(q));continue;}
      // The enclosing region is the convex hull of these vertex
      // sums. With positive denominator on them all, every inverse
      // image is a convex combination of their inverse images.
      for (P offset:offsets) for (P d:corners) {
        const P p=q+offset+d*(support.reach+.125);
        if (!(h.w(p)>0)) throw std::domain_error("expanded support crossed horizon");
        out.include(h.at(p));
      }
    }
  }
  return outward(out);
}

// Use just the four edge bounds, not the intersection with the
// screen-aligned box. Invert each adjacent intersection onto the
// physical plane, narrow it to a float pair, then project it back.
// Snap to a fixed 1/256 pixel grid for this control only.
struct Launch {
  std::array<P,4> screen;
  Launch(const Pose& h,const Support& proxy,const PlaneBox* shared=nullptr) {
    auto m=h.clip();
    const double winding=cross(h.a.x,h.a.y)>0?1:-1;
    for (int i=0;i<4;++i) {
      P v;
      if (shared) v=shared->corner(i);
      else {
        const auto a=proxy.edges[(i+3)%4], b=proxy.edges[i];
        const Matrix axes{a.n,b.n};
        const P q=axes.inverse()({a.hi,b.hi});
        if (!(h.w(q)>0)) throw std::domain_error("quad crossed inverse horizon");
        v=h.at(q);
      }
      const P u{float(v.x),float(v.y)};
      auto row=[&](int j){return m.m[j][0]*u.x+m.m[j][1]*u.y+m.m[j][3];};
      if (!(row(3)>0)) throw std::domain_error("rounded quad crossed forward horizon");
      auto snap=[](double x){return std::round(256*x)/256;};
      screen[i]={snap(half*row(0)/row(3)),snap(-half*row(1)/row(3))};
    }
    // A snapped quad must remain convex, including for a reflection.
    for (int i=0;i<4;++i) {
      const P p=screen[i], e=screen[(i+1)%4]-p, n{e.y,-e.x};
      if (!shared && !(winding*dot(n,proxy.edges[i].n)>0)) throw std::domain_error("reversed edge");
      if (!(cross(e,screen[(i+2)%4]-p)*cross(e,screen[(i+3)%4]-p)>0))
        throw std::domain_error("nonconvex launch");
    }
  }
  bool covers(P q) const {
    bool left=true,right=true;
    for (int i=0;i<4;++i) {
      const P p=screen[i];
      const double d=cross(screen[(i+1)%4]-p,q-p);
      left&=d>0;right&=d<0;
    }
    return left||right;
  }
};

int test() {
  const Matrix identity{{1,0},{0,1}};
  int missed=0;
  for (int scene=0;scene<5;++scene) {
    int required=0,boxes=0,tight=0,holes=0,zero=0,old=0,refused=0,off=0;
    int four=0,fourMissing=0,ordinary=0,shared=0,lost=0,bare=0,fast=0,fastLost=0;
    Poses path;
    for (int j=0;j<8;++j) {
      double t=j/7., angle=.18+1.04*t;
      double c=cos(angle),s=sin(angle);
      P centre=scene==0 ? P{.5+t,.5-t} :
               scene==1 ? P{27.25+10*t,4+t} :
               scene==2 ? P{-28-7*t,28+6*t} :
               scene==3 ? P{.5-2*t,-26-8*t} : P{-36+9*t,-33+4*t};
      Matrix map=scene==4 ? Matrix{{-c,-s},{-s,c}} : Matrix{{c,s},{-s,c}};
      path[j]={map,centre,scene==0 ? P{} : P{.004+.003*t,-.004}};
    }
    for (P radius:{P{11./64,11./64},P{.09,5.25},P{2.5,3.5}}) {
      auto normal=stock(identity,radius,path);
      const auto padded=sharedBox(path,radius,true),raw=sharedBox(path,radius,false);
      const auto cheap=fastBox(path,radius);
      if (cheap.lo.x>padded.lo.x || cheap.lo.y>padded.lo.y ||
          cheap.hi.x<padded.hi.x || cheap.hi.y<padded.hi.y) return 7;
      try { (void)candidate(identity,radius,path); }
      catch (const std::domain_error&) { ++refused; }
      for (auto h:path) {
        const auto proxy=make(h,radius);
        const Launch launch(h,proxy),common(h,proxy,&padded),unexpanded(h,proxy,&raw);
        const Launch bound(h,proxy,&cheap);
        int hits=0;
        for (int y=-half;y<half;++y) for (int x=-half;x<half;++x) {
          P p{x+.5,y+.5};
          const bool ink=fraction(h,p,radius)>=1./16384;
          for (int k=0;k<4;++k) {
            const P q=p+offsets[k];
            const bool launched=proxy.covers(q);
            hits+=launched;boxes+=proxy.box(q);tight+=launched;
            const bool plane=launch.covers(q);
            four+=plane;
            const bool sample=common.covers(q);
            shared+=sample;
            const bool quick=bound.covers(q);
            fast+=quick;
            const bool legacy=normal.covers(h.at(q));
            ordinary+=legacy;
            if (!ink) continue;
            fourMissing+=!plane;
            lost+=!sample;bare+=!unexpanded.covers(q);fastLost+=!quick;
            ++required;
            old+=!legacy;
            holes+=!launched;zero+=!launched&&k==0;
          }
        }
        off+=!hits;
      }
    }
    std::cout<<"viewport case="<<scene<<" required="<<required<<" oldMissing="<<old
             <<" previousDeclines="<<refused<<" box="<<boxes<<" tight="<<tight
             <<" ordinary="<<ordinary<<" quad="<<four<<" quadMissing="<<fourMissing
             <<" holes="<<holes<<" missingSample0="<<zero<<" empty="<<off<<'\n';
    if (!required || (scene&&refused!=3) || tight>=boxes) return 3;
    std::cout<<"sharedBox case="<<scene<<" launches="<<shared<<" missing="<<lost
             <<" fast="<<fast<<" fastMissing="<<fastLost<<" unexpandedMissing="<<bare<<'\n';
    if (!bare) return 6;
    missed+=holes+fourMissing+lost+fastLost;
  }
  if (missed) return 4;
  auto rejects=[](Pose h,P r) {
    try { (void)make(h,r); } catch (const std::domain_error&) { return true; }
    return false;
  };
  if (!rejects({identity,{0,0},{.04,0}},{1,1}) ||
      !rejects({identity,{0,0},{.031,0}},{1,1}) ||
      !rejects({identity,{0,0},{.01,0}},{101,1})) return 5;
  // The viewport denominator is positive and exceeds the filter
  // variation. The expanded support can still cross its own pole.
  Poses steep;
  steep.fill({identity,{0,0},{.03076,0}});
  (void)filterReach(steep[0]);
  bool rejected=false;
  try { (void)fastBox(steep,{10,1}); }
  catch (const std::domain_error&) { rejected=true; }
  if (!rejected) return 8;
  std::cout<<"PASS viewport inverse=1 footprintPole=1 forward=1 expandedPole=1\n";
  return 0;
}
} // namespace screen
