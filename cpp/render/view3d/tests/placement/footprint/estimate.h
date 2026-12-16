#pragma once
#include "reference.h"

namespace fp {
struct Estimate {
  Film result, centre;
  int edges=0, arctans=0, shade=0;
  const char* method="empty";
};

template<class T> struct P {
  T x,y;
  P operator+(P b) const {return {x+b.x,y+b.y};}
  P operator-(P b) const {return {x-b.x,y-b.y};}
  P operator*(T k) const {return {x*k,y*k};}
  T det(P b) const {return x*b.y-y*b.x;}
  T dot(P b) const {return x*b.x+y*b.y;}
};
template<class T> struct N {
  T x,y,z;
  N operator+(N b) const {return {x+b.x,y+b.y,z+b.z};}
  N operator*(T k) const {return {x*k,y*k,z*k};}
  T dot(N b) const {return x*b.x+y*b.y+z*b.z;}
  N cross(N b) const {return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x};}
  T norm2() const {return dot(*this);}
};

// The domain is a visible convex piece, not a sample mask. At most
// four pixel edges plus the strip's two planes and one shutter edge.
template<class T>
std::vector<P<T>> clip(const Shot& shot, bool wall) {
  std::vector<P<T>> poly{{0,0},{1,0},{1,1},{0,1}}, next;
  auto limits = shot.bounds();
  for (int j=0;j<2+wall && !poly.empty();++j) {
    auto h=limits[j];
    auto side=[&](P<T> p) {return p.dot({T(h.a),T(h.b)})-T(h.edge);};
    next.clear();
    P<T> a=poly.back();
    for (auto b:poly) {
      T f=side(a),g=side(b);
      if ((f<0 && g>0) || (f>0 && g<0)) next.push_back(a+(b-a)*(f/(f-g)));
      if (g>=0) next.push_back(b);
      a=b;
    }
    poly.swap(next);
  }
  return poly;
}

template<class T>
Estimate estimate(const Shot& shot, bool wall) {
  using Point=P<T>;
  using Vec=N<T>;
  Estimate e;
  auto poly=clip<T>(shot,wall);
  if (poly.size()<3) return e;
  e.edges=int(poly.size());
  // Fan about a vertex to avoid subtracting two large terms on slivers.
  Point centre{};
  T twice=0;
  for (int i=2;i<e.edges;++i) {
    Point a=poly[i-1]-poly[0], b=poly[i]-poly[0];
    T mass=a.det(b);
    centre=centre+(a+b)*mass;
    twice+=mass;
  }
  if (twice<=0) return e;
  centre=poly[0]+centre*(1/(3*twice));
  T area=twice/2;
  const auto& s=shot.s;
  // Only endpoint interpolation and affine slopes are available to
  // the estimator; it deliberately cannot see a nonlinear interior.
  Vec du{2*T(s.right-s.left),0,2*T(shot.rz-shot.lz)}, dv{0,T(s.crossSlope),0};
  T co=T(shot.c), si=T(shot.d);
  Vec nx=du*co+dv*(-si), ny=du*si+dv*co;
  Vec base{T(s.left),T(s.crossOffset),T(shot.lz)};
  Vec origin=base+du*T(.25)+nx*T(-.25)+ny*T(-.5);
  auto normal=[&](Point p) {return origin+nx*p.x+ny*p.y;};
  const T alpha=T(s.rough)*T(s.rough), a2=alpha*alpha;
  auto stretch=[&](Vec n) {return Vec{n.x,n.y,alpha*n.z};};
  auto g=[&](Point p) {return stretch(normal(p));};
  auto cosine=[](Vec n){return n.z/std::sqrt(n.norm2());};
  auto numerator=[&](Vec n) {
    T q=cosine(n), n2=n.norm2();
    return T(irradiance*.01/pi)*a2*n2*n2/std::sqrt(q*q*(1-a2)+a2);
  };
  auto nc=normal(centre), gc=stretch(nc);
  T diffuse=area*T(irradiance*.0096/pi)*cosine(nc);
  T qc=gc.norm2();
  e.centre=e.result={area,diffuse+area*numerator(nc)/(qc*qc)};
  e.shade=1;
  e.method="mean";
  T excursion=0, minZ=gc.z;
  for (auto p:poly) {
    Vec gp=g(p);
    excursion=std::max(excursion,(gp+gc*T(-1)).norm2());
    minZ=std::min(minZ,gp.z);
  }
  if (excursion<=T(.0025)*qc) return e;

  // Q(p)=|g(p)|^2=c+(p-o)' H (p-o). Rank one is sufficient:
  // require only that c>0, not that H be invertible.
  Vec gx=stretch(nx), gy=stretch(ny);
  // Near rank-one, a remote 2-D minimizer can magnify roundoff.
  // Keep the stronger variation, matching at the polygon centroid.
  // The discarded affine component is bounded at the vertices.
  Vec axis=gx.norm2()>gy.norm2()?gx:gy;
  if (!(axis.norm2()>0)) return e;
  auto project=[&](Vec v){return axis*(axis.dot(v)/axis.norm2());};
  Vec rx=gx+project(gx)*T(-1), ry=gy+project(gy)*T(-1);
  T residual=0;
  for (auto p:poly) {
    auto offset=p-centre;
    residual=std::max(residual,(rx*offset.x+ry*offset.y).norm2());
  }
  bool line=minZ>0 && residual<=T(1e-6)*minZ*minZ;
  if (line) {
    gx=project(gx);
    gy=project(gy);
    nx={gx.x,gx.y,gx.z/alpha};
    ny={gy.x,gy.y,gy.z/alpha};
    origin=nc+nx*(-centre.x)+ny*(-centre.y);
  }
  T xx=gx.norm2(), xy=gx.dot(gy), yy=gy.norm2(), tr=xx+yy;
  T det=gx.cross(gy).norm2();
  auto solve=[&](Point v) {
    if (line) return Point{xx*v.x+xy*v.y,xy*v.x+yy*v.y}*(1/(tr*tr));
    return Point{yy*v.x-xy*v.y,xx*v.y-xy*v.x}*(1/det);
  };
  e.method="decline";
  if (!(tr>0) || (!line && !(det>0))) return e;
  Point o=centre-solve({gx.dot(gc),gy.dot(gc)});
  T c=g(o).norm2();
  if (!(c>T(1e-12)) || o.dot(o)>T(256*256)) return e;

  // Divergence of (p-o)/Q is 2c/Q². The flux of 1/Q supplies
  // the first moment of 1/Q² in the varying directions as well.
  T total=0;
  Point flux{};
  for (int j=0;j<e.edges;++j) {
    Point a=poly[j], b=poly[(j+1)%e.edges], ab=b-a;
    Vec u=g(a), v=g(b);
    T sine=std::sqrt(u.cross(v).norm2()), dot=u.dot(v);
    T integral;
    if (sine<=T(1e-5)*dot) integral=1/dot;
    else {
      integral=std::atan2(sine,dot)/sine;
      ++e.arctans;
    }
    total+=(a-o).det(b-o)*integral;
    flux=flux+Point{ab.y,-ab.x}*integral;
  }
  T J=total/(2*c);
  if (!(J>0) || !std::isfinite(J)) return e;
  Point moment=o-solve(flux)*(T(.5)/J);
  Vec n=normal(moment);
  T spec=numerator(n)*J;
  if (!std::isfinite(spec) || (stretch(n)+gc*T(-1)).norm2()>T(1.01)*excursion) return e;
  e.method=line?"line":"spot";
  e.shade=2;
  e.result={area,diffuse+spec};
  return e;
}
} // namespace fp
