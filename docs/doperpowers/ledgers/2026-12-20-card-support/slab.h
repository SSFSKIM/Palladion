#pragma once
// Private CPU discriminator after viewport.h. One solid white display
// glyph over black. The two policies below are deliberately DIFFERENT.
// No native raster, Slug arithmetic, temporally resolved pick or timing.
#include <bit>

namespace slab {
using screen::PlaneBox;
inline void require(bool ok,const char* message) {
  if (!ok) throw std::runtime_error(message);
}
constexpr double threshold=1./16384;
constexpr Matrix identity{{1,0},{0,1}}, mirror{{-1,0},{0,1}};
constexpr P pixel{.5,.5}, small{11./64,11./64};

struct Depth {
  // Reversed z_ndc at the given screen point and its affine gradient.
  P point,slope;
  double value;
  double at(P q) const {return value+dot(slope,q-point);}
  M4 matrix(const Pose& h) const {
    auto m=h.clip();
    // X,Y,W are homogeneous. For the screen conventions of Pose::clip,
    // Z = z_ndc(0) W + half*(slope.x X - slope.y Y).
    for (int k:{0,1,3})
      m.m[2][k]=at({0,0})*m.m[3][k]+half*(slope.x*m.m[0][k]-slope.y*m.m[1][k]);
    return m;
  }
};
using Slabs=std::array<Depth,8>;

struct Vertex {
  double x,y,z,w;
  Vertex operator+(Vertex b) const {return {x+b.x,y+b.y,z+b.z,w+b.w};}
  Vertex operator-(Vertex b) const {return {x-b.x,y-b.y,z-b.z,w-b.w};}
  Vertex operator*(double k) const {return {x*k,y*k,z*k,w*k};}
};
inline Vertex project(const M4& m,P u) {
  auto row=[&](int i){return m.m[i][0]*u.x+m.m[i][1]*u.y+m.m[i][3];};
  return {row(0),row(1),row(2),row(3)};
}

struct Bill {
  long guards=0,rejections=0,triangles=0,planes=0,vertices=0,crossings=0;
  long snaps=0,fan=0,degenerate=0,tests=0,launches=0,fragments=0;
  long missing=0,extra=0,miss0=0;
  void print(const char* name,const char* box) const {
    std::cout<<"slabLaunch case="<<name<<" box="<<box<<" guardCorners="<<guards
             <<" refusedPoses="<<rejections<<" allSlab="<<!rejections
             <<" triangles="<<triangles<<" cuts="<<planes
             <<" clipVertexVisits="<<vertices<<" intersections="<<crossings
             <<" snappedVertices="<<snaps<<" fanTriangles="<<fan<<" degenerate="<<degenerate
             <<" sampleTests="<<tests<<" launchedLanes="<<launches<<" launchedPixels="<<fragments
             <<" missing="<<missing<<" extraOnInk="<<extra<<" miss0="<<miss0<<'\n';
  }
};

// Guard the FINAL shared plane box at EVERY pose, not just the ink
// bounds at each pose. Margins in this normalized fixture only; no
// promise about the GPU's rounded matrix or clipping implementation.
using Quad4=std::array<Vertex,4>;
inline Quad4 proxy(const M4& m,const PlaneBox& box) {
  Quad4 out;
  for (int i=0;i<4;++i) {
    P q=box.corner(i);
    out[i]=project(m,{float(q.x),float(q.y)});
  }
  return out;
}
inline bool inside(const Quad4& box,Bill& b) {
  bool ok=true;
  for (auto v:box) {
    ++b.guards;
    if (!(v.w>0&&std::isfinite(v.x+v.y+v.z+v.w)))
      throw std::domain_error("invalid shared plane projection");
    ok&=v.z>1e-9*v.w&&v.w-v.z>1e-9*v.w;
  }
  b.rejections+=!ok;
  return ok;
}

struct Raster {
  struct Triangle {
    P a,b,c;
    // Top/left inclusive, normalized winding in y-down screen space.
    static bool edge(P p,P q,P u) {
      P e=q-p;
      double v=cross(e,u-p);
      return v>0 || (v==0 && (e.y<0 || (e.y==0 && e.x>0)));
    }
    bool covers(P u) const {return edge(a,b,u)&&edge(b,c,u)&&edge(c,a,u);}
  };
  std::vector<Triangle> fan;
  Bill& bill;

  void clip(Vertex a,Vertex b,Vertex c) {
    ++bill.triangles;
    std::vector<Vertex> poly{a,b,c},out;
    auto cut=[&](auto distance) {
      if (poly.empty()) return;
      ++bill.planes;
      out.clear();
      Vertex prev=poly.back();
      double d=distance(prev);
      for (auto v:poly) {
        ++bill.vertices;
        double e=distance(v);
        if ((d<0&&e>0)||(d>0&&e<0)) {
          ++bill.crossings;
          out.push_back(prev+(v-prev)*(d/(d-e)));
        }
        if (e>=0) out.push_back(v);
        prev=v;d=e;
      }
      out.swap(poly);
    };
    cut([](Vertex v){return v.z;});
    cut([](Vertex v){return v.w-v.z;});
    cut([](Vertex v){return v.w+v.x;});
    cut([](Vertex v){return v.w-v.x;});
    cut([](Vertex v){return v.w+v.y;});
    cut([](Vertex v){return v.w-v.y;});
    auto snap=[](double x){return std::round(256*x)/256;};
    std::vector<P> points;
    for (auto v:poly) {
      ++bill.snaps;
      points.push_back({snap(half*v.x/v.w),snap(-half*v.y/v.w)});
    }
    for (size_t i=2;i<points.size();++i) {
      Triangle t{points[0],points[i-1],points[i]};
      double area=cross(t.b-t.a,t.c-t.a);
      if (area==0) {++bill.degenerate;continue;}
      if (area<0) std::swap(t.b,t.c);
      ++bill.fan;
      fan.push_back(t);
    }
  }

  Raster(const Quad4& v,Bill& b):bill(b) {
    // Same 0-2 diagonal as cardVertex. Clip BEFORE perspective division.
    clip(v[0],v[1],v[2]);clip(v[0],v[2],v[3]);
  }
  unsigned mask(P p) {
    unsigned result=0;
    for (unsigned i=0;i<4;++i) for (auto t:fan) {
      ++bill.tests;
      if (!t.covers(p+offsets[i])) continue;
      require(!(result&(1u<<i)),"slab duplicate lane");
      result|=1u<<i;
      ++bill.launches;
    }
    bill.fragments+=result!=0;
    return result;
  }
  void compare(unsigned actual,unsigned expected) {
    bill.missing+=std::popcount(expected&~actual);
    bill.extra+=std::popcount(actual&~expected);
    bill.miss0+=expected&~actual&1u;
  }
};

// Independent filter-domain oracle. Clip in unit pixel offsets, mapped
// through the centre's first-order parallelogram, not the projected
// proxy. Normalize by the ORIGINAL area (one), not by surviving area.
struct Foot {
  long cuts=0,tests=0,hits=0;
  double worst=0;
  double clipped(const Pose& h,const M4& m,P p,P radius,double full) {
    const P u=h.at(p),x=h.slope(p,{1,0}),y=h.slope(p,{0,1});
    auto plane=[&](P d){return u+x*d.x+y*d.y;};
    std::vector<P> q;
    for (auto corner:corners) q.push_back(corner*.5);
    auto trim=[&](auto f) {
      ++cuts;
      std::vector<P> r;
      for (size_t i=0;i<q.size();++i) {
        ++tests;
        P a=q[i],b=q[(i+1)%q.size()];
        double da=f(plane(a)),db=f(plane(b));
        if (da>=0) r.push_back(a);
        if ((da<0&&db>0)||(da>0&&db<0)) {r.push_back(a+(b-a)*(da/(da-db)));++hits;}
      }
      q.swap(r);
    };
    auto area=[&] {
      double a=0;
      for (size_t k=2;k<q.size();++k) a+=cross(q[k-1]-q[0],q[k]-q[0]);
      return .5*abs(a);
    };
    trim([&](P v){return radius.x-v.x;});
    trim([&](P v){return radius.x+v.x;});
    trim([&](P v){return radius.y-v.y;});
    trim([&](P v){return radius.y+v.y;});
    double before=area();
    worst=max(worst,abs(before-full));
    require(abs(before-full)<1e-10,"slab footprint drift");
    trim([&](P v){return project(m,v).z;});
    trim([&](P v){auto a=project(m,v);return a.w-a.z;});
    double after=area();
    require(after>=0&&after<=before+1e-10,"slab area grew");
    return after;
  }
};

// Ideal area followed by snap and one white display layer. The half
// conversion and grey codes are model predictions, not a native capture.
inline double stored(double a) {
  return a<threshold?0:a>1-threshold?1:double(_Float16(float(a)));
}
inline int grey(double a) {
  return int(std::floor(.5+255*(a<=.0031308?12.92*a:1.055*std::pow(a,1/2.4)-.055)));
}
struct Policy {
  double linear;
  bool pick;
};
inline Policy fullFootprint(double a,unsigned mask) {
  return {double(_Float16(stored(a)*std::popcount(mask)*.25)),stored(a)>0&&bool(mask&1)};
}
inline Policy clippedInk(double a,unsigned mask) {
  // Counterfactual: integrate the slab once. No second lane attenuation.
  // Retain the requirement that sample zero be depth eligible for ID.
  return {stored(a),stored(a)>0&&bool(mask&1)};
}

enum class Expect { Inside,Outside,LastOut,Across,Moving,Sliver };
inline void study(const char* name,const Poses& path,P radius,const Slabs& planes,
                  Expect kind,unsigned witness=0,bool visibleInk=false) {
  const PlaneBox boxes[]{screen::sharedBox(path,radius,true),screen::fastBox(path,radius)};
  Bill bill[2];
  Foot foot;
  long required=0,ink=0,different=0,picks=0,ghosts=0,noSamples=0,partial=0;
  double peak=0;
  for (int j=0;j<8;++j) {
    const auto& h=path[j];
    const auto& depth=planes[j];
    const auto m=depth.matrix(h);
    Quad4 a=proxy(m,boxes[0]),b=proxy(m,boxes[1]);
    inside(a,bill[0]);inside(b,bill[1]);
    Raster shared(a,bill[0]),fast(b,bill[1]);
    for (int y=-half;y<half;++y) for (int x=-half;x<half;++x) {
      P p{x+.5,y+.5};
      unsigned masks[]{shared.mask(p),fast.mask(p)};
      double area=fraction(h,p,radius);
      double clipped=foot.clipped(h,m,p,radius,area);
      if (!stored(area)) {
        require(!stored(clipped),"slab created ink above snap");
        continue;
      }
      ++ink;
      unsigned eligible=0;
      for (unsigned k=0;k<4;++k) {
        double z=depth.at(p+offsets[k]); // unsaturated, no raster input
        if (z>=0&&z<=1) eligible|=1u<<k;
      }
      required+=std::popcount(eligible);
      shared.compare(masks[0],eligible);
      fast.compare(masks[1],eligible);
      auto current=fullFootprint(area,masks[1]),alternate=clippedInk(clipped,eligible);
      int g=grey(current.linear),other=grey(alternate.linear);
      different+=g!=other;picks+=current.pick!=alternate.pick;
      ghosts+=current.linear>0&&!stored(clipped);
      noSamples+=!eligible&&stored(clipped)>0;
      partial+=clipped>1e-10&&clipped<area-1e-10;
      peak=max(peak,abs(current.linear-alternate.linear));
      if (kind==Expect::Across&&x==0&&y==0) {
        require(abs(area-121./1024)<1e-12&&abs(clipped-(visibleInk?area:0.))<1e-12&&eligible==witness&&
                g==69&&other==(visibleInk?96:0)&&current.pick==bool(witness&1)&&
                alternate.pick==(visibleInk&&bool(witness&1)),"slab colour/pick witness");
        if (!j) std::cout<<"slabWitness case="<<name<<" mask="<<eligible
            <<" fullFootprintGrey="<<g<<" fullFootprintPick="<<current.pick
            <<" clippedInkGrey="<<other<<" clippedInkPick="<<alternate.pick
            <<" fullArea="<<area<<" clippedArea="<<clipped<<'\n';
      }
    }
  }
  std::cout<<"slabPolicy case="<<name<<" poses=8 inkPixels="<<ink<<" requiredLanes="<<required
           <<" greyDiff="<<different<<" pickDiff="<<picks<<" peakLinear="<<peak
           <<" fullOnly="<<ghosts<<" clippedNoLane="<<noSamples<<" cutInk="<<partial
           <<" footprintCuts="<<foot.cuts<<" vertexVisits="<<foot.tests
           <<" intersections="<<foot.hits<<" fullAreaGap="<<foot.worst<<'\n';
  bill[0].print(name,"shared");bill[1].print(name,"fast");
  for (auto& c:bill) {
    require(!c.missing&&!c.extra&&ink,"slab raster disagreement");
    require((kind==Expect::Inside)==(c.rejections==0),"slab guard decision");
    if (kind==Expect::Outside) require(!c.launches,"outside proxy launched");
    if (kind==Expect::LastOut) require(c.rejections==1&&required==28,"shared last-pose refusal");
  }
  if (kind==Expect::Inside) require(required==4*ink&&!different&&!picks,"interior policy drift");
  if (kind==Expect::Moving) require(partial&&required&&different,"missing moving crossing");
  if (kind==Expect::Across) require(ink==8&&different==8,"missing isolated witness");
  if (kind==Expect::Sliver) require(noSamples==8&&different==8,"lost no-lane sliver");
}

inline void test() {
  Poses path;
  Slabs planes;
  path.fill({identity,pixel,{}});
  planes.fill({pixel,{.03125,0},.5});
  study("inside",path,small,planes,Expect::Inside);
  // Depth equality is a raster boundary, not a strict guard admission.
  // Also test a shutter-wide rectangle which crosses the forward pole
  // even though the original ink and inverse viewport are well posed.
  auto box=screen::fastBox(path,small);
  Bill guard;
  for (double z:{0.,1.})
    require(!inside(proxy(Depth{pixel,{},z}.matrix(path[0]),box),guard),"slab accepted depth tie");
  Pose tilted{identity,pixel,{1./64,0}};
  (void)screen::filterReach(tilted);
  box.hi.x=65;
  bool refused=false;
  try { (void)inside(proxy(Depth{pixel,{},.5}.matrix(tilted),box),guard); }
  catch (const std::domain_error&) { refused=true; }
  require(refused&&guard.rejections==2,"slab horizon guard");
  std::cout<<"slabGuard tiesRefused=2 horizonRefused=1 sharedInverseSumsPerPose=64 fastScaleDivisionsPerPose=1\n";
  // A single unsafe pose must invalidate a shutter-wide admission.
  planes[7]={pixel,{.125,0},1.25};
  study("lastOut",path,small,planes,Expect::LastOut);
  for (bool near:{false,true}) {
    for (int sign:{1,-1}) {
      // z=1+(sign*x+1/16)/16 at near, -(sign*x+1/16)/16 at far.
      double a=near?1.:-1.;
      planes.fill({pixel,{a*sign/16,0},(near?1.:0.)+a/256});
      for (bool kept:{false,true}) {
        path.fill({sign>0?identity:mirror,pixel+P{(kept?-.25:.25)*sign,0},{}});
        const char* name=near?(sign>0?(kept?"nearIn":"nearOut"):(kept?"nearMirrorIn":"nearMirrorOut"))
                             :(sign>0?(kept?"farIn":"farOut"):(kept?"farMirrorIn":"farMirrorOut"));
        study(name,path,small,planes,Expect::Across,sign>0?5u:10u,kept);
      }
    }
    path.fill({identity,pixel,{}});
    planes.fill({pixel,{0,0},near?1.25:-.25});
    study(near?"allNear":"allFar",path,small,planes,Expect::Outside);

    // A rotating, tilted card crossing the right viewport edge. For
    // perspective near=1, far=2, z=2*w/W0-1; choose W0 at each pose
    // to put the depth edge on a fixed oblique line between samples.
    P pivot{31.5+1./32,.5};
    for (int j=0;j<8;++j) {
      double t=j/7.,angle=.23+.61*t,c=std::cos(angle),s=std::sin(angle);
      P g=near?P{1./256,1./512}:P{-1./256,-1./512};
      path[j]={{{c,s},{-s,c}},{30.75+1.5*t,.5},g};
      double scale=(near?2.:1.)/path[j].w(pivot);
      planes[j]={pivot,g*scale,near?1.:0.};
    }
    study(near?"movingNear":"movingFar",path,{2.5,3.5},planes,Expect::Moving);
  }
  // Positive clipped area, but no standard sample is far enough left.
  path.fill({identity,pixel+P{-29./64,0},{}});
  planes.fill({pixel,{1./16,0},1.+26./1024});
  study("sliver",path,{2./64,11./64},planes,Expect::Sliver);
  std::cout<<"slabPASS model=displayWhiteBlack depth=reversed policies=fullFootprint,clippedInk\n";
}
} // namespace slab
