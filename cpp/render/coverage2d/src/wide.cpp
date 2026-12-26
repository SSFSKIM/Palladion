// Wide light. A sheet's pictures are made by the ordinary subpicture raster; the transport
// never reads the film. The receiver field is smooth in the drawing even on a receding plane.
#include "wide.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>
#include <utility>
#include "palladion/render/coverage2d/maps.h"
#include "palladion/scene/pictures.h"
#include "palladion/scene/rest.h"

namespace palladion::render::coverage2d {
namespace {
using Kind = scene::WideSheet::Kind;
using Return = scene::FormUse::Return;
constexpr double pi = std::numbers::pi;
struct V {
  double x = 0, y = 0, z = 0;
  V operator+(V b) const { return {x+b.x,y+b.y,z+b.z}; }
  V operator-(V b) const { return {x-b.x,y-b.y,z-b.z}; }
  V operator*(double b) const { return {x*b,y*b,z*b}; }
  V operator*(V b) const { return {x*b.x,y*b.y,z*b.z}; }
  V& operator+=(V b) { return *this = *this + b; }
};
constexpr V white{1,1,1};
double dot(V a, V b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
V cross(V a, V b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
double length(V a) { return std::sqrt(dot(a,a)); }
V unit(V a) { return a*(1/std::max(1.e-18,length(a))); }
double smooth(double a) { a = std::clamp(a,0.,1.); return a*a*(3-2*a); }

struct Cell {
  V at;
  std::array<V,4> corner;
  double area, width;
  V given, material, sent;
  double alpha;
};
struct Sheet {
  Kind kind;
  V n;
  double r;
  std::array<V,3> map;
  V origin;
  maps::Box box;
  double dx, dy, much, clear;
  int w, h;
  std::vector<Cell> cells;
  double side(V p) const { return dot(n,p)+r; }
  V project(V p) const { return V{dot(map[0],p),dot(map[1],p),dot(map[2],p)} + origin; }

  // Invert the two projective rows on the sheet. At the horizon the cell extends
  // to infinity: homogeneous division is delayed until the sign is known.
  V point(double u, double v) const {
    const V a = map[0]-map[2]*u, b = map[1]-map[2]*v;
    const V c = cross(a,b);
    const double d = dot(n,c);
    return (cross(b,n)*(u*origin.z-origin.x) + cross(n,a)*(v*origin.z-origin.y) - c*r)
           * (1/std::copysign(std::max(std::abs(d),1.e-7),d));
  }
  V stops(V p) const {
    const auto q = project(p);
    if (!(q.z > 1.e-8)) return {};
    const double x = (q.x/q.z-box[0])/dx-.5, y = (box[3]-q.y/q.z)/dy-.5;
    if (!(x > -1 && x < w && y > -1 && y < h)) return {};
    const int ix = int(std::floor(x)), iy = int(std::floor(y));
    const auto sample = [&](int i, int j) {
      if (i<0 || i>=w || j<0 || j>=h) return V{};
      const Cell& c = cells[std::size_t(j*w+i)];
      return kind == Kind::Stopper ? (white*c.alpha-c.given*clear)*much : white*c.alpha;
    };
    const double tx=x-ix, ty=y-iy;
    return (sample(ix,iy)*(1-tx)+sample(ix+1,iy)*tx)*(1-ty) +
           (sample(ix,iy+1)*(1-tx)+sample(ix+1,iy+1)*tx)*ty;
  }
};

V rgb(const Cells& c, uint32_t x, uint32_t y) {
  return V{double(c.at(x,y,0)),double(c.at(x,y,1)),double(c.at(x,y,2))}*(1./65535);
}

std::optional<Sheet> raster(const scene::WideSheet& source, double factor, const CpuResources& resources, SoftStore& store) {
  const auto box = store.box(*source.picture, resources);
  if (!box) return {};
  const double width = (*box)[2]-(*box)[0], height = (*box)[3]-(*box)[1];
  if (!(width > 0 && height > 0)) return {};
  const auto& a = source.sheet;
  Sheet s;
  s.kind = source.kind;
  s.n = {a[0],a[1],a[2]}, s.r = a[3];
  if (!(length(s.n)>0)) return {};
  for (std::size_t i=0; i<3; ++i) s.map[i] = {a[4+4*i],a[5+4*i],a[6+4*i]};
  s.origin = {a[7],a[11],a[15]};
  s.much = std::clamp(a[16],0.,1.), s.clear = std::clamp(a[19],0.,1.);
  const double scale = 32/std::max(width,height);
  s.w = std::max(1,int(std::ceil(width*scale))), s.h = std::max(1,int(std::ceil(height*scale)));
  s.box = *box, s.dx = width/s.w, s.dy = height/s.h;
  const double x0 = s.box[0], top = s.box[3];
  const double peak = std::max(1., source.gives.empty() ? 1. : *std::ranges::max_element(source.gives));
  const auto picture = [&](Return mode) {
    auto content = source.picture;
    if (mode != Return::None) {
      auto draws = content->draws;
      for (std::size_t j=0; j<draws.size(); ++j) {
        if (source.gives[j] < 0) continue;  // a mask or a clip
        auto& d = draws[j];
        if (d.form) {
          auto f = *d.form;
          f.returning = mode;
          f.gives = mode == Return::Material ? std::min(1.,source.gives[j]) : source.gives[j]/peak;
          d.form = scene::make_form_use(std::move(f));
        } else if (mode == Return::Emission) d.brightness = 0;
      }
      content = scene::make_picture_content(std::move(draws),content->groups,{},true);
    }
    return draw_cells({content,{1/s.dx,0,0,-1/s.dy,-x0/s.dx,top/s.dy},uint32_t(s.w),uint32_t(s.h),{true,true}},resources,store);
  };
  const bool surface = s.kind == Kind::Surface;
  const auto direct = picture(surface ? Return::Emission : Return::None);
  const auto material = surface ? picture(Return::Material) : Cells{};
  s.cells.reserve(std::size_t(s.w*s.h));
  for (int j=0; j<s.h; ++j) for (int i=0; i<s.w; ++i) {
    const double x=x0+i*s.dx, y=top-j*s.dy;
    Cell c{};
    c.at = s.point(x+.5*s.dx,y-.5*s.dy);
    c.corner = {s.point(x,y),s.point(x+s.dx,y),s.point(x+s.dx,y-s.dy),s.point(x,y-s.dy)};
    c.area = .5*length(cross(c.corner[2]-c.corner[0],c.corner[3]-c.corner[1]));
    c.width = std::sqrt(c.area);
    if (s.project(c.at).z > 0 && c.area > 0 && std::isfinite(c.area)) {
      const auto u=uint32_t(i), v=uint32_t(j);
      c.alpha = double(direct.at(u,v,3))/65535;
      c.given = rgb(direct,u,v)*(surface ? factor*peak : source.strength);
      if (surface) c.material = rgb(material,u,v);
      c.sent = c.given;
    }
    s.cells.push_back(c);
  }
  return s;
}

// Vector area of a spherical quadrilateral divided by pi. For a nearby cell no
// centre sample can stand for the angle it covers, especially at a wall's foot.
V projected(const Cell& c, V p) {
  V sum{}, a = unit(c.corner.back()-p);
  for (auto corner : c.corner) {
    const V b = unit(corner-p), cross_ = cross(a,b);
    const double l = length(cross_);
    if (l > 1.e-14) sum += cross_*(std::atan2(l,dot(a,b))/l);
    a = b;
  }
  if (dot(sum,c.at-p)<0) sum = sum*(-1);
  return sum*(.5/pi);
}

struct Incident {
  std::array<V,10> terms{};
  // For figures project the clamped cosine on degrees 0,1,2. For a plane
  // retain its positive part exactly, including the stroke-independent normal.
  void add(V light, V v, V n, bool plane) {
    if (plane) { terms[0] += light*std::max(0.,dot(v,n)); return; }
    const double area = length(v);
    if (!(area>0)) return;
    v = v*(1/area);
    light = light*area;
    terms[0] += light*(3./32);
    const V first = light*.5, second = light*(15./32);
    terms[1] += first*v.x, terms[2] += first*v.y, terms[3] += first*v.z;
    terms[4] += second*(v.x*v.x), terms[5] += second*(v.y*v.y), terms[6] += second*(v.z*v.z);
    terms[7] += second*(2*v.x*v.y), terms[8] += second*(2*v.y*v.z), terms[9] += second*(2*v.x*v.z);
  }
};

struct Transport {
  std::vector<Sheet> sheets;
  const scene::WideRoom& room;
  V unseen{};
  std::vector<std::pair<V,V>> sky;
  V radiance(V dir) const {
    V sum{};
    for (const auto& ways : room.skies) {
      V rgb{};
      double all = 0;
      for (const auto& a : ways) {
        const double d = std::max(1.e-6,1-dot(unit({a[0],a[1],a[2]}),dir)), weight = 1/(d*d);
        rgb += V{a[3],a[4],a[5]}*weight, all += weight;
      }
      if (all>0) sum += rgb*((1-room.closed)/all);
    }
    return sum;
  }

  // Each sheet replaces the open-room radiance over its solid angle. A nearer
  // sheet attenuates that difference, so transparent layers compose in depth
  // order without sorting and opaque surfaces occlude the sky exactly once.
  Incident gather(V p, V n, bool plane, V right = {1,0,0}, V up = {0,1,0}) const {
    Incident result;
    result.terms[0] = unseen;
    const auto local = [&](V v) { return plane ? v : V{dot(v,right),dot(v,up),v.z}; };
    for (auto [d,l] : sky) result.add(l,local(d),n,plane);
    for (const auto& s : sheets) {
      const double side = s.side(p);
      if (std::abs(side)<1.e-7) continue;
      if (s.kind == Kind::Surface && side<0) continue;
      for (const auto& c : s.cells) {
        if (!(c.alpha>0)) continue;
        const V delta = c.at-p;
        if (plane && dot(delta,n)<=0) continue;
        const double r2 = dot(delta,delta);
        V v = r2 < 25*c.area ? projected(c,p) : delta*(std::abs(side)*c.area/(pi*r2*r2));
        if (s.kind!=Kind::Surface) v = v*smooth(std::abs(side)/std::max(c.width,1.e-9));
        V through = white;
        for (const auto& o : sheets) {
          if (&o == &s) continue;
          const double a = o.side(p), b = o.side(c.at);
          if (!(a*b < 0) || std::abs(a)<1.e-7) continue;
          const auto q = p+delta*(a/(a-b));
          const double fade = o.kind == Kind::Surface ? 1. : smooth(std::abs(a)/std::max(1.e-9,std::sqrt(o.dx*o.dy)));
          through = through*(white-o.stops(q)*fade);
        }
        const V open = sky.empty() ? unseen : unseen+radiance(unit(delta));
        const V change = s.kind == Kind::Stopper ? open*(c.given*s.clear-white*c.alpha)*s.much : c.sent-open*c.alpha;
        result.add(change*through,local(v),n,plane);
      }
    }
    return result;
  }

  explicit Transport(const scene::WideRoom& r, const CpuResources& resources, SoftStore& store) : room(r) {
    for (const auto& sheet : room.sheets)
      if (auto s = raster(sheet,room.factor,resources,store)) sheets.push_back(std::move(*s));
    if (!room.skies.empty()) {
      constexpr int N=192;
      for (int i=0; i<N; ++i) {
        const double y=1-2*(i+.5)/N, radius=std::sqrt(1-y*y), a=2.399963229728653*i;
        V d{radius*std::cos(a),y,radius*std::sin(a)};
        sky.emplace_back(d,radiance(d)*(4./N));
      }
    }
    // Jacobi steps: every surface sees the same previous send, never a partial update.
    for (int bounce=0; bounce<=3; ++bounce) {
      unseen = {};
      for (const auto& s : sheets) if (s.kind == Kind::Surface) for (const auto& c : s.cells) {
        const double d = length(c.at);
        if (d>1.e-7 && c.alpha>0) unseen += c.sent*(room.closed*std::abs(s.r)*c.area/(2*pi*d*d*d));
      }
      if (bounce == 3) break;
      std::vector<V> next;
      for (const auto& s : sheets) if (s.kind == Kind::Surface) for (const auto& c : s.cells) {
        const auto incoming = c.alpha>0 ? gather(c.at,s.n,true).terms[0] : V{};
        next.push_back(c.given+c.material*V{std::max(0.,incoming.x),std::max(0.,incoming.y),std::max(0.,incoming.z)});
      }
      std::size_t k=0;
      for (auto& s : sheets) if (s.kind == Kind::Surface) for (auto& c : s.cells) c.sent = next[k++];
    }
  }
};
}  // namespace

void wide_field(const scene::FormUse& f, const scene::Affine2d& back, const std::array<double,4>& box,
                const CpuResources& resources, SoftStore& store, std::vector<uint32_t>& words) {
  const auto& u = *f.wide;
  const auto& a = u.drawing;
  const auto& b = u.standing;
  const double scale = std::sqrt(std::abs(a[0]*a[3]-a[1]*a[2]));
  if (!(scale>0)) return;
  const auto& pieces = f.form->pieces;
  const bool plane = !pieces.empty() && pieces[0].shape == scene::FormPiece::Shape::Plane;
  const V right=unit({a[0],a[1],0}), up=unit({a[2],a[3],0});
  const auto place = [&](V p) { return V{a[0]*p.x+a[2]*p.y+a[4],a[1]*p.x+a[3]*p.y+a[5],scale*p.z}; };
  const Transport light(*u.room, resources, store);
  const double width=std::max(1.,box[2]-box[0]), height=std::max(1.,box[3]-box[1]);
  const double step=std::max(1.,std::max(width,height)/(plane ? 112 : 48));
  const auto w=uint32_t(std::ceil(width/step))+1, h=uint32_t(std::ceil(height/step))+1;
  const uint32_t stride=plane?4:40;
  const auto word=[](double v) { return std::bit_cast<uint32_t>(float(v)); };
  words[FORM_WIDE]=uint32_t(words.size());
  words.insert(words.end(), {word(box[0]),word(box[1]),word((w-1)/width),word((h-1)/height),w,h,stride,0});
  for (uint32_t j=0; j<h; ++j) for (uint32_t i=0; i<w; ++i) {
    const double px=box[0]+i*width/(w-1)+.5, py=box[1]+j*height/(h-1)+.5;
    const double x=back[0]*px+back[2]*py+back[4], y=back[1]*px+back[3]*py+back[5];
    V p{b[0]+b[3]*x,b[1]+b[3]*y,b[2]}, normal;
    if (plane) {
      const auto& n=pieces[0].from;
      const auto& e=pieces[0].to;
      const double d=n[2]-e[2]*(n[0]*(x-e[0])+n[1]*(y-e[1]));
      const double z=-(n[0]*x+n[1]*y+n[3])/std::max(1.e-6,d);
      p={x-e[2]*z*(x-e[0]),y-e[2]*z*(y-e[1]),z};
      normal=unit(right*n[0]+up*n[1]+V{0,0,n[2]});
    }
    const auto incident=light.gather(place(p),normal,plane,right,up);
    for (uint32_t k=0; k<stride/4; ++k) {
      const V t=incident.terms[k];
      words.insert(words.end(),{word(t.x),word(t.y),word(t.z),0});
    }
  }
}
}  // namespace palladion::render::coverage2d
