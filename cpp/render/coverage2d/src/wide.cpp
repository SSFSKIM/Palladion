// Wide light. A sheet's pictures are made by the ordinary subpicture raster; the transport
// never reads the film. The receiver field is smooth in the drawing even on a receding plane.
#include "wide.h"

#include <algorithm>
#include <bit>
#include <climits>
#include <cmath>
#include <future>
#include <list>
#include <mutex>
#include <numbers>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include "palladion/render/coverage2d/maps.h"
#include "palladion/scene/pictures.h"
#include "palladion/scene/encoder.h"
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
  double area;
  V given, material, sent;
  double alpha, solid;
};
// Solid angle seen by the unseen walls from the room's origin. The familiar
// projected area / distance² breaks down both near that origin and for cells
// reaching a vanishing line. Two spherical triangles stay finite in both limits.
double fraction(const Cell& c) {
  const auto triangle=[](V a,V b,V d) {
    return std::atan2(std::abs(dot(a,cross(b,d))),1+dot(a,b)+dot(b,d)+dot(d,a));
  };
  const auto& q=c.corner;
  V a=unit(q[0]), b=unit(q[1]), d=unit(q[2]), e=unit(q[3]);
  return (triangle(a,b,d)+triangle(a,d,e))/pi;
}
struct Sheet {
  Kind kind;
  V n;
  double r;
  std::array<V,3> map;
  V origin;
  maps::Box box;
  double dx, dy, much, clear, thickness;
  uint32_t index = 0;
  int w, h;
  std::vector<Cell> cells;
  CellsJob direct;
  std::size_t direct_bytes = 0;  // of its content, what was made for this sheet alone
  double power, crisp;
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

double thickness(const Sheet&,const Cells&,int,int,double,double);

// One of a surface's two pictures: every lit form in it, those in the pictures that it paints with too (a drawing that a net
// bends), as `mode` has it. Null: nothing in it is lit. `gives`: how much each draw returns; `within`: of a draw that is painted with
// a picture in which some have shares of their own, those; `alone`: what has none here is left out, for it is no part of this sheet.
using Within = std::vector<std::shared_ptr<const scene::WideShares>>;
std::shared_ptr<const scene::PictureContent> returned(const scene::PictureContent& of, Return mode, const std::vector<double>& gives, const Within& within,
                                                      double peak, bool alone = false) {
  auto draws = of.draws;
  bool lit = false;
  std::vector<bool> shapes(alone ? draws.size() : 0);  // a mask or a clip
  for (const auto& g : alone ? std::span(of.groups) : std::span<const scene::DrawGroup>{}) {
    if (g.clipped) shapes[g.first] = true;
    if (g.mask != scene::MaskKind::None) std::fill(shapes.begin()+g.mask_first, shapes.begin()+g.last, true);
  }
  for (std::size_t j=0; j<draws.size(); ++j) {
    auto& d = draws[j];
    const scene::WideShares* own = j<within.size() ? within[j].get() : nullptr;
    if (gives[j] < 0 && !own) {  // a mask or a clip
      if (alone && !shapes[j]) d.opacity = 0;
      continue;
    }
    if (d.form) {
      auto f = *d.form;
      if (mode == Return::Material) {
        // Its own colours do not depend on the lamps. Keep this picture when the sun moves.
        f.lights.clear(), f.casters.clear();
        f.shade = {1,1,1}, f.shade_sheen = 0;
      }
      f.returning = mode;
      f.gives = mode == Return::Material ? f.wide_gain*std::min(1.,gives[j]) : gives[j]/peak;
      d.form = scene::make_form_use(std::move(f));
      lit = true;
      continue;
    }
    if (d.picture && d.picture->soft && !d.picture->tinted) {
      const auto& inside = *d.picture->soft->content;
      std::vector<double> each = own ? own->gives : std::vector<double>(inside.draws.size(), gives[j]);
      for (const auto& g : inside.groups) {
        if (g.clipped) each[g.first] = -1;
        if (g.mask != scene::MaskKind::None) std::fill(each.begin()+g.mask_first, each.begin()+g.last, -1.);
      }
      if (auto made = returned(inside, mode, each, own ? own->within : Within{}, peak, own!=nullptr)) {
        auto use = std::make_shared<scene::PictureUse>(*d.picture);
        auto soft = *use->soft;
        soft.content = std::move(made);
        use->soft = scene::with_blur(std::move(soft), d.picture->soft->sigma, d.picture->soft->light, d.picture->soft->growth);
        d.picture = std::move(use);
        lit = true;
        continue;
      }
    }
    if (mode == Return::Emission) d.brightness = 0;
  }
  return lit ? scene::make_picture_content(std::move(draws),of.groups,{},true) : nullptr;
}

template <class T> std::size_t taken_by(const std::vector<T>& v) { return sizeof(T)*v.capacity(); }
// What `made` takes beside `of`, which it was made from: a content of `returned`, draw by draw.
std::size_t beside(const scene::PictureContent& made, const scene::PictureContent& of) {
  if (&made == &of) return 0;
  std::size_t n = sizeof made + taken_by(made.draws) + taken_by(made.groups) + taken_by(made.loose) + taken_by(made.by);
  for (std::size_t j=0; j<made.draws.size(); ++j) {
    const auto& a = made.draws[j];
    const auto& b = of.draws[j];
    if (a.form != b.form) n += sizeof *a.form + taken_by(a.form->lights) + taken_by(a.form->casters);
    if (a.picture != b.picture) n += sizeof *a.picture + sizeof *a.picture->soft + beside(*a.picture->soft->content,*b.picture->soft->content);
  }
  return n;
}

std::optional<Sheet> raster(const scene::WideSheet& source, double factor, const CpuResources& resources, SoftStore& store) {
  const auto box = store.box(*source.picture, resources);
  if (!box) return {};
  if (!((*box)[2] > (*box)[0] && (*box)[3] > (*box)[1])) return {};
  const auto& a = source.sheet;
  Sheet s;
  s.kind = source.kind;
  const double of=length({a[0],a[1],a[2]});  // a plane is the same whatever its row is multiplied by
  if (!(of>0 && std::isfinite(of))) return {};
  s.n = V{a[0],a[1],a[2]}*(1/of), s.r = a[3]/of;
  for (std::size_t i=0; i<3; ++i) s.map[i] = {a[4+4*i],a[5+4*i],a[6+4*i]};
  s.origin = {a[7],a[11],a[15]};
  s.much = std::clamp(a[16],0.,1.), s.clear = std::clamp(a[19],0.,1.);
  // The depth of an inverse projection is H/(d - u du - v dv).
  // Align the raster with that vanishing line, then clip its *support*
  // before sampling. Even a fraction of the last row has four front-facing
  // corners; the far two tend to infinity on the correct side. Rotating
  // both maps also handles a horizon oblique to the sides of the drawing.
  const V u=s.map[0], v=s.map[1], z=s.map[2], o=s.origin;
  const double d=dot(s.n,cross(u,v)), du=dot(s.n,cross(z,v)), dv=dot(s.n,cross(u,z));
  const double H=o.z*d-o.x*du-o.y*dv-s.r*dot(z,cross(u,v));
  if (!(std::abs(H)>0)) return {};
  double co=1, sn=0;
  s.box=*box;
  if (const double slope=std::hypot(du,dv); slope>0) {
    co=dv/std::copysign(slope,H), sn=du/std::copysign(slope,H);
    s.map[0]=u*co-v*sn, s.map[1]=u*sn+v*co;
    s.origin={co*o.x-sn*o.y,sn*o.x+co*o.y,o.z};
    s.box=maps::mapped({co,sn,-sn,co,0,0},*box);
    const double limit=((H>0 ? d : -d)-std::max(1.e-7,1.e-6*std::abs(H)))/slope;
    s.box[3]=std::min(s.box[3],limit);
  }
  const double width=s.box[2]-s.box[0], height=s.box[3]-s.box[1];
  if (!(width>0 && height>0)) return {};
  const double scale = 32/std::max(width,height);
  // Preserve resolution along the receding axis of a ground even in a wide frame.
  const int minimum=s.kind==Kind::Surface ? 8 : 1;
  s.w = std::max(minimum,int(std::ceil(width*scale))), s.h = std::max(minimum,int(std::ceil(height*scale)));
  s.dx = width/s.w, s.dy = height/s.h;
  // A physical transition width, independent of how finely this picture is sampled.
  s.thickness = std::max({a[17], .06*std::max(width,height), 1.e-6});
  const double x0 = s.box[0], top = s.box[3];
  const auto most = [](const auto& self,const std::vector<double>& gives,const Within& within)->double {
    double m = 1;
    for (double v:gives) m=std::max(m,v);
    for (const auto& w:within) if (w) m=std::max(m,self(self,w->gives,w->within));
    return m;
  };
  const double peak = most(most,source.gives,source.within);
  const auto picture = [&](Return mode) {
    auto content = source.picture;
    if (mode != Return::None) {
      if (auto made = returned(*content, mode, source.gives, source.within, peak)) content = std::move(made);
      else if (mode == Return::Emission) {  // nothing in it is lit: how much is there, and no light
        auto draws = content->draws;
        for (std::size_t j=0; j<draws.size(); ++j) if (source.gives[j] >= 0) draws[j].brightness = 0;
        content = scene::make_picture_content(std::move(draws),content->groups,{},true);
      }
    }
    CellsJob job{content,{co/s.dx,-sn/s.dy,-sn/s.dx,-co/s.dy,-x0/s.dx,top/s.dy},uint32_t(s.w),uint32_t(s.h),{true,true}};
    job.keep_linear=true;
    if (mode!=Return::Material) s.direct=job, s.direct_bytes=beside(*job.content,*source.picture);
    return store.get(job,resources);
  };
  const bool surface = s.kind == Kind::Surface;
  const auto direct = picture(surface ? Return::Emission : Return::None);
  const auto material = surface ? picture(Return::Material) : nullptr;
  s.power=surface ? factor*peak : source.strength;
  s.crisp=std::max(a[17],1.e-6);
  if (!surface) s.thickness=thickness(s,*direct,s.w,s.h,s.dx,s.dy);
  s.cells.reserve(std::size_t(s.w*s.h));
  for (int j=0; j<s.h; ++j) for (int i=0; i<s.w; ++i) {
    const double x=x0+i*s.dx, y=top-j*s.dy;
    Cell c{};
    c.at = s.point(x+.5*s.dx,y-.5*s.dy);
    c.corner = {s.point(x,y),s.point(x+s.dx,y),s.point(x+s.dx,y-s.dy),s.point(x,y-s.dy)};
    c.area = .5*length(cross(c.corner[2]-c.corner[0],c.corner[3]-c.corner[1]));
    if (s.project(c.at).z > 0 && c.area > 0 && std::isfinite(c.area)) {
      const auto u=uint32_t(i), v=uint32_t(j);
      c.alpha = double(direct->at(u,v,3))/65535;
      c.given = rgb(*direct,u,v)*(surface ? factor*peak : source.strength);
      if (surface) c.material = rgb(*material,u,v);
      c.sent = c.given;
    }
    s.cells.push_back(c);
  }
  return s;
}

// A physical contact width: twice the covered area over the outline.
// Integrate the variation of alpha, so fading the whole drawing doesn't
// change it. The two diagonal directions keep curves close to isotropic.
double thickness(const Sheet& s, const Cells& image, int w, int h, double dx, double dy) {
  auto alpha=[&](int x,int y)->double {
    return x<0 || x>=w || y<0 || y>=h ? 0 : image.at(uint32_t(x),uint32_t(y),3);
  };
  double area=0, edge=0;
  for(int y=-1;y<h;++y) for(int x=-1;x<w;++x) {
    const double a=alpha(x,y), b=alpha(x+1,y), c=alpha(x,y+1), d=alpha(x+1,y+1);
    area+=a;
    edge+=std::hypot((a-b+c-d)*dy,(a-c+b-d)*dx);
  }
  const double bound=.06*std::max(s.dx*s.w,s.dy*s.h);
  return edge>0 ? std::max(s.crisp,std::min(bound,4*area*dx*dy/edge)) : s.thickness;
}

// Only the direct term varies at contact scales. Reuse the coarse return
// from all further exchanges; ask the very same picture for a finer crop.
struct Detail {
  int left=0,top=0,right=0,bottom=0,scale=0;
  int width=0;
  std::unique_ptr<Detail> nested;
  double contact=0;
  std::vector<Cell> cells;
  void include(int x,int y) {
    if (right==0) left=x,top=y;
    left=std::min(left,x); top=std::min(top,y);
    right=std::max(right,x+1); bottom=std::max(bottom,y+1);
  }
  bool contains(int x,int y) const {return x>=left && x<right && y>=top && y<bottom;}
  void draw(const Sheet& s, const CpuResources& resources, SoftStore& store, V normal,V anchor, int level=1) {
    if (right==0) return;
    scale=(s.kind==Kind::Picture || level>1) ? 8 : 4;
    if (s.kind==Kind::Surface && level==1) nested=std::make_unique<Detail>();
    auto job=s.direct;
    for(auto& v:job.to) v*=scale*level;
    job.to[4]-=left*scale; job.to[5]-=top*scale;
    width=(right-left)*scale;
    const int height=(bottom-top)*scale;
    job.width=uint32_t(width); job.height=uint32_t(height);
    auto image=store.get(job,resources);
    const double dx=s.dx/(scale*level), dy=s.dy/(scale*level);
    contact=s.kind==Kind::Picture ? thickness(s,*image,width,height,dx,dy) : s.thickness;
    cells.resize(std::size_t(width*height));
    for(int j=0;j<height;++j) for(int i=0;i<width;++i) {
      auto& c=cells[std::size_t(j*width+i)];
      const auto& parent=s.cells[std::size_t(((top+j/scale)/level)*s.w+(left+i/scale)/level)];
      const double x=s.box[0]+(left*scale+i)*dx, y=s.box[3]-(top*scale+j)*dy;
      const auto u=uint32_t(i),v=uint32_t(j);
      c.alpha=double(image->at(u,v,3))/65535;
      c.at=s.point(x+.5*dx,y-.5*dy);
      c.corner={s.point(x,y),s.point(x+dx,y),s.point(x+dx,y-dy),s.point(x,y-dy)};
      c.area=.5*length(cross(c.corner[2]-c.corner[0],c.corner[3]-c.corner[1]));
      c.given=rgb(*image,u,v)*s.power;
      c.sent=c.given+(parent.sent-parent.given);
      if (nested && dot(c.given,c.given)>0) {
        double lo=1.e30, hi=-1.e30;
        for (auto p:c.corner) {
          const double side=dot(normal,p-anchor);
          lo=std::min(lo,side),hi=std::max(hi,side);
        }
        if (std::max(lo,-hi)<.55*(hi-lo)) nested->include(left*scale+i,top*scale+j);
      }
    }
    if (nested && nested->right>0) {
      if ((nested->right-nested->left)*(nested->bottom-nested->top)<=512)
        nested->draw(s,resources,store,normal,anchor,scale);
    }
  }
};

// The three exchanges work on broad patches. Keep the fine direct light for
// the final gather; only the newly arrived light is interpolated back.
Sheet coarse(const Sheet& s) {
  Sheet out=s;
  const int sx=(s.w+7)/8, sy=(s.h+7)/8;
  out.w=(s.w+sx-1)/sx, out.h=(s.h+sy-1)/sy;
  out.dx=s.dx*sx, out.dy=s.dy*sy;
  out.cells.clear();
  for(int j=0;j<s.h;j+=sy) for(int i=0;i<s.w;i+=sx) {
    Cell c{};
    const int nx=std::min(sx,s.w-i), ny=std::min(sy,s.h-j);
    const auto get=[&](int x,int y)->const Cell& {return s.cells[std::size_t(y*s.w+x)];};
    c.corner={get(i,j).corner[0],get(i+nx-1,j).corner[1],get(i+nx-1,j+ny-1).corner[2],get(i,j+ny-1).corner[3]};
    c.at=s.point(s.box[0]+(i+nx*.5)*s.dx,s.box[3]-(j+ny*.5)*s.dy);
    for(int y=j;y<j+ny;++y) for(int x=i;x<i+nx;++x) {
      const auto& q=get(x,y);
      c.given+=q.given*q.area, c.material+=q.material*q.area, c.alpha+=q.alpha*q.area;
      c.area+=q.area;
    }
    const double inv=c.area>0?1/c.area:0;
    c.given=c.given*inv, c.material=c.material*inv, c.alpha*=inv;
    c.sent=c.given;
    out.cells.push_back(c);
  }
  return out;
}

void prolong(Sheet& fine, const Sheet& broad, const std::vector<V>& arrived) {
  const auto at=[&](int i,int j) { return arrived[std::size_t(std::clamp(j,0,broad.h-1)*broad.w+std::clamp(i,0,broad.w-1))]; };
  for (int j=0;j<fine.h;++j) for(int i=0;i<fine.w;++i) {
    Cell& c=fine.cells[std::size_t(j*fine.w+i)];
    const double u=(i+.5)*fine.dx/broad.dx-.5, v=(j+.5)*fine.dy/broad.dy-.5;
    const int x=int(std::floor(u)),y=int(std::floor(v));
    const double tx=u-x,ty=v-y;
    const V lo=at(x,y)*(1-tx)+at(x+1,y)*tx, hi=at(x,y+1)*(1-tx)+at(x+1,y+1)*tx;
    c.sent=c.given+c.material*(lo*(1-ty)+hi*ty);
  }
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

WideRow row(V v, double w=0) { return {float(v.x),float(v.y),float(v.z),float(w)}; }

// Visibility and projected angles are unchanged when the light moves. A row
// contains the paths to one receiving cell. An oversized room falls back to
// the same calculation row by row, without caching a quadratic allocation.
struct Path {
  uint32_t sheet, cell;
  V weight;
};
using Exchange = std::vector<std::vector<Path>>;
struct GeometryCache {
  std::mutex lock;
  std::unordered_map<ir::Hash,std::shared_ptr<const Exchange>,NameHash> rows;
};

// How many rows of a sheet's tree one probe can visit, wherever it stands. A node is opened from within a distance of its
// centre in proportion to its size, and nodes of one level are disjoint pieces of one plane: those that open lie whole in a
// disc, so no more of them open than their areas fit into it. Counted by octaves of area, since a receding plane's differ.
// The gather holds itself to this (wide_gather.h), so it is the size of a dispatch whatever the numbers are.
struct Reach {
  struct Bin {
    int level, octave;
    double radius=0, least=1.e300;
    uint64_t nodes=0, most=0, below=0;  // `most`: the children of one node; `below`: of them all
  };
  std::vector<Bin> bins;
  std::size_t last=0;
  void open(int level,V centre,const std::array<V,4>& q,double opens2,uint64_t children) {
    const V a=q[2]-q[0], b=q[3]-q[1];
    const double packed=0x1p-23*(std::abs(centre.x)+std::abs(centre.y)+std::abs(centre.z));  // how far off a float has it
    const double area=.5*length(cross(a,b)), radius=1.001*std::sqrt(opens2)+std::max(length(a),length(b))+packed;
    const int octave=area>0 && std::isfinite(area) ? std::ilogb(area) : INT_MAX;
    const auto same=[&](const Bin& v) {return v.level==level && v.octave==octave;};
    if (last>=bins.size() || !same(bins[last])) {
      last=std::size_t(std::ranges::find_if(bins,same)-bins.begin());
      if (last==bins.size()) bins.push_back({level,octave});
    }
    Bin& bin=bins[last];
    bin.radius=std::max(bin.radius,radius), bin.least=std::min(bin.least,area);
    ++bin.nodes, bin.most=std::max(bin.most,children), bin.below+=children;
  }
  uint64_t visits(uint64_t roots) const {
    for (const auto& b:bins) {
      const double fit=b.octave==INT_MAX ? double(b.nodes) : std::min(double(b.nodes),pi*b.radius*b.radius/b.least);
      roots+=std::min(b.below,uint64_t(fit)*b.most);
    }
    return roots;
  }
};

struct Transport {
  struct Packed {
    std::shared_ptr<const std::vector<WideRow>> rows;
    std::vector<uint64_t> most;  // of each sheet's rows, how many a probe visits
  };
  Packed packed;
  std::size_t bytes() const {
    std::size_t n = sizeof(Transport)+taken_by(*packed.rows)+taken_by(packed.most)+taken_by(sheets)+taken_by(sky)+taken_by(skies);
    for (const auto& s:sheets) n += taken_by(s.cells)+s.direct_bytes;
    for (const auto& points:skies) n += taken_by(points);
    return n;
  }
  V origin{};  // that packed places count from, amid what is drawn: a small drawing far from the room's own has floats to spare
  // A draw needs only the sends and the masks, neither materials nor the direct pictures.
  Packed pack(const std::vector<Detail>& details={}) const {
    std::vector<uint64_t> most;
    auto made = std::make_shared<std::vector<WideRow>>(1+6*sheets.size());
    auto& out = *made;
    out[0].x = float(sheets.size());
    out[0].w = float(dot(unseen,unseen)>0);
    out[0].y = float(out.size());
    out.push_back(row(unseen));
    for (const auto& sky:skies) if (!sky.empty()) {
      out.push_back({float(sky.size()),0,0,0});
      for (const auto& point:sky) {
        out.push_back(row(unit({point[0],point[1],point[2]})));
        out.push_back(row(V{point[3],point[4],point[5]}*(1-closed)));
      }
    }
    out[0].z = float(out.size());
    for (std::size_t i=0;i<sheets.size();++i) {
      const auto& s=sheets[i];
      const auto at=1+6*i;
      const Detail* detail=details.empty() || !details[i].scale ? nullptr : &details[i];
      const double width=detail ? detail->contact : s.thickness;
      const auto plane_row=[&](V n,double w) {return row(n,w+dot(n,origin));};
      out[at]=plane_row(s.n,s.r);
      const double x=.5-s.box[0]/s.dx, y=.5+s.box[3]/s.dy;
      out[at+1]=plane_row(s.map[0]*(1/s.dx)+s.map[2]*x,s.origin.x/s.dx+s.origin.z*x);
      out[at+2]=plane_row(s.map[1]*(-1/s.dy)+s.map[2]*y,-s.origin.y/s.dy+s.origin.z*y);
      out[at+3]=plane_row(s.map[2],s.origin.z);
      out[at+4]={float(s.w+2),float(s.h+2),float(out.size()),s.kind==Kind::Surface ? 0.f : float(1/width)};
      const auto start = out.size();
      out.resize(start+std::size_t((s.w+2)*(s.h+2)));
      for (int y=0;y<s.h;++y) for(int x=0;x<s.w;++x) {
        const auto& c=s.cells[std::size_t(y*s.w+x)];
        const V a=white*c.alpha;
        out[start+std::size_t((y+1)*(s.w+2)+x+1)]=row(s.kind==Kind::Stopper ? (a-c.given*s.clear)*s.much : a);
      }
      const auto first=out.size();
      // Preorder: a distant cell skips its children. Place it at the centroid
      // of its energy rather than moving a small light to the nearest grid point.
      Reach reach;
      const auto write=[&](auto&& self,int x,int y,int size,const Detail* fine)->bool {
        if (!fine && (x>=s.w || y>=s.h)) return false;
        const int x1=fine ? x+size : std::min(s.w,x+size), y1=fine ? y+size : std::min(s.h,y+size);
        const auto get=[&](int a,int b)->const Cell& {
          return fine ? fine->cells[std::size_t(b*fine->width+a)] : s.cells[std::size_t(b*s.w+a)];
        };
        V light{}, centre{}, lost{};
        double area=0, weight=0;
        for(int j=y; j<y1; ++j) for(int k=x; k<x1; ++k) {
          const auto& c=get(k,j);
          if (c.alpha<=0) continue;
          const V loss=s.kind==Kind::Stopper ? (white*c.alpha-c.given*s.clear)*s.much : white*c.alpha;
          lost+=loss*c.area;
          const V sent=s.kind==Kind::Stopper ? V{} : c.sent;
          const V delta=s.kind==Kind::Picture ? sent : sent-unseen*loss;
          // A black display still removes the unseen room (at the
          // receiver's angle, so that term cannot be in delta yet).
          const double cover=s.kind==Kind::Picture ? length(unseen*loss) : 0;
          const double w=c.area*(length(delta)+cover+(skies.empty() ? 0 : length(loss)));
          light+=delta*c.area, area+=c.area, centre+=c.at*w, weight+=w;
        }
        if (!(weight>0 && area>0)) return false;
        const auto n=out.size();
        centre=centre*(1/weight)-origin;
        out.push_back(row(centre,area));
        const V removed=lost*(1/area);
        out.push_back(row(light*(1/area),removed.x));
        out.push_back(row(get(x,y).corner[0]-origin));
        out.push_back(row(get(x1-1,y).corner[1]-origin));
        // A picture's three coverages are equal. Its spare lane
        // converts emitted intensity back to the drawn, straight colour.
        const double power=s.power*removed.x;
        out.push_back(row(get(x1-1,y1-1).corner[2]-origin,s.kind==Kind::Picture ? (power>0 ? 1/power : 0) : removed.y));
        out.push_back(row(get(x,y1-1).corner[3]-origin,removed.z));
        const auto* next=fine ? fine->nested.get() : detail;
        const int u=fine ? x+fine->left*fine->scale : x, v=fine ? y+fine->top*fine->scale : y;
        const bool split=next && next->scale && size==1 && next->contains(u,v);
        if(size>1 || split) {
          uint64_t children=0;
          if (split) {
            const int step=next->scale;
            children=self(self,(u-next->left)*step,(v-next->top)*step,step,next);
          } else for(int k=0;k<4;++k) children+=self(self,x+(k&1)*(size/2),y+(k>>1)*(size/2),size/2,fine);
          const double opens2=area*(s.kind==Kind::Picture ? 64 : fine ? 24 : 16);
          out[n+2].w=float(out.size());
          out[n+3].w=float(opens2);
          reach.open((!fine ? 0 : fine==detail ? 16 : 32)+size,centre,
                     {get(x,y).corner[0],get(x1-1,y).corner[1],get(x1-1,y1-1).corner[2],get(x,y1-1).corner[3]},opens2,children);
        }
        return true;
      };
      // Divide a long dependent tree walk among eight workers. Cut only
      // between complete roots; no skip can cross a stripe boundary.
      const int count=((s.w+3)/4)*((s.h+3)/4);
      int index=0;
      uint64_t roots=0, all=0;
      std::array<size_t,9> offsets{};
      std::array<uint64_t,8> visits{};
      for(int lane=0;lane<8;++lane) {
        offsets[size_t(lane)]=out.size();
        if (s.kind!=Kind::Picture) reach={}, roots=0;  // each worker is held to its own
        for(;index<(lane+1)*count/8;++index)
          roots+=write(write,(index%((s.w+3)/4))*4,(index/((s.w+3)/4))*4,4,nullptr);
        visits[size_t(lane)]=reach.visits(roots);
        all=s.kind==Kind::Picture ? visits[size_t(lane)] : all+visits[size_t(lane)];
      }
      offsets.back()=out.size();
      most.push_back(all);
      out[at+5]={float(first),float(out.size()),float(s.kind==Kind::Picture ? 2 : s.kind==Kind::Stopper ? 1 : 0),float(out.size())};
      out.push_back({float(all),float(width*width),float(kWideLooks),0});
      if (s.kind!=Kind::Picture)
        for(size_t lane=0;lane<8;++lane)
          out.push_back({float(offsets[lane]),float(offsets[lane+1]),float(visits[lane]),0});
    }
    if (out.size() >= 1u<<24) throw std::length_error("coverage2d: too many lit sheets");
    return {std::move(made),std::move(most)};
  }
  // The median, that a floor which goes to the horizon doesn't pull away.
  V middle() const {
    std::array<std::vector<double>,3> at;
    for (const auto& s:sheets) for (const auto& c:s.cells) if (c.alpha>0)
      at[0].push_back(c.at.x), at[1].push_back(c.at.y), at[2].push_back(c.at.z);
    if (at[0].empty()) return {};
    for (auto& v:at) std::ranges::nth_element(v,v.begin()+std::ptrdiff_t(v.size()/2));
    const size_t k=at[0].size()/2;
    return {at[0][k],at[1][k],at[2][k]};
  }
  std::vector<Sheet> sheets;
  std::vector<std::vector<std::array<double,6>>> skies;
  double closed;
  V unseen{};
  std::vector<std::pair<V,V>> sky;
  V radiance(V dir) const {
    V sum{};
    for (const auto& ways : skies) {
      V rgb{};
      double all = 0;
      for (const auto& a : ways) {
        const double d = std::max(1.e-6,1-dot(unit({a[0],a[1],a[2]}),dir)), weight = 1/(d*d);
        rgb += V{a[3],a[4],a[5]}*weight, all += weight;
      }
      if (all>0) sum += rgb*((1-closed)/all);
    }
    return sum;
  }

  // Each sheet replaces the open-room radiance over its solid angle. A nearer
  // sheet attenuates that difference, so transparent layers compose in depth
  // order without sorting and opaque surfaces occlude the sky exactly once.
  void paths(V p, V n, std::vector<Path>& row) const {
    row.clear();
    for (const auto& s : sheets) {
      const double side = s.side(p);
      if (std::abs(side)<1.e-7 && s.kind!=Kind::Picture) continue;
      if (s.kind == Kind::Surface && side<0) continue;
      for (const auto& c : s.cells) {
        if (!(c.alpha>0)) continue;
        const V delta = c.at-p;
        if (dot(delta,n)<=0) continue;
        const double r2 = dot(delta,delta);
        V v;
        if (s.kind==Kind::Picture) {
          const double r=std::sqrt(std::max(r2,s.thickness*s.thickness));
          v=delta*(c.area/(pi*r*r*r));
        } else {
          v = r2 < 25*c.area ? projected(c,p) : delta*(std::abs(side)*c.area/(pi*r2*r2));
          if (s.kind==Kind::Stopper) v = v*smooth(std::abs(side)/s.thickness);
        }
        V through = white;
        for (const auto& o : sheets) {
          if (&o == &s) continue;
          const double a = o.side(p), b = o.side(c.at);
          if (!(a*b < 0) || std::abs(a)<1.e-6 || std::abs(b)<1.e-6) continue;
          const auto q = p+delta*(a/(a-b));
          const double fade = o.kind == Kind::Surface ? 1. : smooth(std::abs(a)/o.thickness);
          through = through*(white-o.stops(q)*fade);
        }
        row.push_back({uint32_t(&s-sheets.data()),uint32_t(&c-s.cells.data()),through*std::max(0.,dot(v,n))});
      }
    }
  }

  std::shared_ptr<const Exchange> exchange(GeometryCache& cache) const {
    scene::Encoder key("palladion.wide.visibility.v1");
    size_t count=0;
    for (const auto& s : sheets) {
      count += s.cells.size();
      if (count>384) return {};
      key.u8(uint8_t(s.kind)).u32(uint32_t(s.w)).u32(uint32_t(s.h)).raw(s.box.data(),sizeof s.box)
         .raw(s.map.data(),sizeof s.map).raw(&s.origin,sizeof s.origin).raw(&s.n,sizeof s.n)
         .raw(&s.r,sizeof s.r).raw(&s.much,sizeof s.much).raw(&s.clear,sizeof s.clear).raw(&s.thickness,sizeof s.thickness);
      for (const auto& c : s.cells) {
        key.raw(&c.alpha,sizeof c.alpha).raw(&c.at,sizeof c.at).raw(c.corner.data(),sizeof c.corner);
        if (s.kind==Kind::Stopper && s.clear>0) key.raw(&c.given,sizeof c.given);
      }
    }
    auto name=key.done();
    {
      std::lock_guard lock(cache.lock);
      if (auto it=cache.rows.find(name);it!=cache.rows.end()) return it->second;
    }
    auto made=std::make_shared<Exchange>();
    for (const auto& s:sheets) if (s.kind==Kind::Surface)
      for (const auto& c:s.cells) paths(c.at,s.n,made->emplace_back());
    std::lock_guard lock(cache.lock);
    if (cache.rows.size()>=4) cache.rows.clear();
    cache.rows.try_emplace(name,made);
    return made;
  }

  explicit Transport(const scene::WideRoom& room, const CpuResources& resources, SoftStore& store, GeometryCache& cache) : skies(room.skies), closed(room.closed) {
    for (uint32_t i=0; i<room.sheets.size(); ++i)
      if (auto s = raster(room.sheets[i],room.factor,resources,store)) s->index=i, sheets.push_back(std::move(*s));
    if (!room.skies.empty()) {
      constexpr int N=192;
      for (int i=0; i<N; ++i) {
        const double y=1-2*(i+.5)/N, radius=std::sqrt(1-y*y), a=2.399963229728653*i;
        V d{radius*std::cos(a),y,radius*std::sin(a)};
        sky.emplace_back(d,radiance(d)*(4./N));
      }
    }
    // Jacobi steps: every surface sees the same previous send, never a partial update.
    auto fine=std::move(sheets);
    for (auto& s:fine) {
      if (s.kind==Kind::Surface && room.closed>0 && std::abs(s.r)>1.e-9)
        for (auto& c:s.cells) if (c.alpha>0) c.solid=room.closed*fraction(c);
      sheets.push_back(coarse(s));
    }
    const auto matrix=exchange(cache);
    std::vector<Path> temp;
    std::vector<std::vector<V>> next(sheets.size());
    for (int bounce=0; bounce<=3; ++bounce) {
      // A small hot patch may cover a large angle at the room's origin.
      // Compute this integral on the fine cells even during coarse exchange.
      unseen = {};
      for (const auto& s : fine) if (s.kind == Kind::Surface)
        for (const auto& c : s.cells) unseen += c.sent*c.solid;
      if (bounce == 3) { sheets=std::move(fine), origin=middle(), packed=pack(); break; }
      size_t index=0;
      for (std::size_t k=0;k<sheets.size();++k) {
        const auto& s=sheets[k];
        if(s.kind!=Kind::Surface) continue;
        auto& values=next[k];
        values.clear();
        for (const auto& c:s.cells) {
          if (!matrix) paths(c.at,s.n,temp);
          V incoming=unseen;
          for (auto [d,l]:sky) incoming+=l*std::max(0.,dot(s.n,d));
          for (const auto& path:matrix?(*matrix)[index++]:temp) {
            const auto& src=sheets[path.sheet];
            const auto& q=src.cells[path.cell];
            const V open=sky.empty()?unseen:unseen+radiance(unit(q.at-c.at));
            double blocks=q.alpha;
            if (src.kind==Kind::Picture) {
              const double d=std::abs(src.side(c.at));
              blocks*=smooth(d/src.thickness)*d/std::max(src.thickness,length(q.at-c.at));
            }
            const V change=src.kind==Kind::Stopper ? open*(q.given*src.clear-white*q.alpha)*src.much : q.sent-open*blocks;
            incoming+=change*path.weight;
          }
          values.push_back({std::max(0.,incoming.x),std::max(0.,incoming.y),std::max(0.,incoming.z)});
        }
      }
      for (std::size_t k=0;k<sheets.size();++k) {
        auto& s=sheets[k];
        if(s.kind!=Kind::Surface) continue;
        prolong(fine[k],s,next[k]);
        if (bounce<2) for(std::size_t j=0;j<s.cells.size();++j) {
          auto& c=s.cells[j];
          c.sent=c.given+c.material*next[k][j];
        }
      }
    }
  }
};
}  // namespace

// The cache owns its source pictures. A draw can be asked for several times in
// one frame (visibility, streams, CPU execution), concurrently from several workers.
//
// What was asked for last is kept, up to a size. A body that moves is another room in every step of an open shutter, and a dozen
// frames are laid out at once, so a hundred rooms are in use together: kept by their number, and thrown away all at once when
// they were too many, each was solved again for every part of the body.
template <class T>
struct Recent {
  struct One {
    T of;
    std::size_t bytes;
    std::list<ir::Hash>::iterator used;
  };
  std::size_t limit, held = 0;
  std::unordered_map<ir::Hash,One,NameHash> all = {};
  std::list<ir::Hash> order = {};  // the last asked for first
  T* find(const ir::Hash& name) {
    const auto it = all.find(name);
    if (it == all.end()) return nullptr;
    order.splice(order.begin(),order,it->second.used);
    return &it->second.of;
  }
  void add(const ir::Hash& name,T of,std::size_t bytes) {  // one that isn't in it
    order.push_front(name);
    all.emplace(name,One{std::move(of),bytes,order.begin()}), held += bytes;
  }
  T take(const ir::Hash& name) {
    const auto it = all.find(name);
    T of = std::move(it->second.of);
    held -= it->second.bytes, order.erase(it->second.used), all.erase(it);
    return of;
  }
  bool over() const { return held>limit && all.size()>1; }  // the last asked for stays, whatever it takes
};
// A room is in `working` until it is solved, and only then has a size and an age. Its fields hold its rows, which are counted with
// the room, so they go when it goes: what the two stores hold is what they count.
struct WideCache {
  struct Room {
    std::shared_ptr<const Transport> light;
    std::unordered_set<ir::Hash,NameHash> fields = {};
  };
  struct Field {
    std::shared_ptr<const WideField> of;
    ir::Hash room;
  };
  using Gone = std::vector<std::shared_ptr<const void>>;  // to be freed outside the lock

  GeometryCache geometry;
  std::mutex lock;
  std::unordered_map<ir::Hash,std::shared_future<std::shared_ptr<const Transport>>,NameHash> working;
  Recent<Room> solved{std::size_t(256)<<20};
  Recent<Field> fields{std::size_t(128)<<20};
  uint64_t solves = 0;

  std::shared_ptr<const WideField> known(const ir::Hash& name) {
    const Field* field = fields.find(name);
    if (!field) return nullptr;
    solved.find(field->room);  // is in use too
    return field->of;
  }
  void keep(const ir::Hash& name,std::shared_ptr<const Transport> light,Gone& gone) {
    const auto bytes = light->bytes();
    solved.add(name,{std::move(light)},bytes), ++solves;
    while (solved.over()) {
      Room old = solved.take(ir::Hash(solved.order.back()));
      for (const auto& field:old.fields) gone.push_back(fields.take(field).of);
      gone.push_back(std::move(old.light));
    }
  }
  void keep(const ir::Hash& name,std::shared_ptr<const WideField> field,const ir::Hash& of,const Transport& light,Gone& gone) {
    Room* room = solved.find(of);
    if (!room || room->light.get()!=&light || !room->fields.insert(name).second) return;  // its room went meanwhile, or another made it too
    std::size_t bytes = sizeof(WideField)+4*field->words()+taken_by(field->input)+taken_by(field->most);
    if (field->room!=light.packed.rows) bytes += taken_by(*field->room);
    fields.add(name,{std::move(field),of},bytes);
    while (fields.over()) {
      const ir::Hash last = fields.order.back();
      Field old = fields.take(last);
      solved.all.at(old.room).of.fields.erase(last);
      gone.push_back(std::move(old.of));
    }
  }
};
// The first that asks for a room solves it, and the others wait. Where that fails it is his failure, and one of them tries.
std::shared_ptr<const Transport> solved_room(const scene::WideRoom& room, const CpuResources& resources, SoftStore& store, WideCache& cache) {
  const auto solve = [&] { return std::make_shared<const Transport>(room,resources,store,cache.geometry); };
  if (room.hash.is_zero()) return solve();
  std::promise<std::shared_ptr<const Transport>> made;
  for (;;) {
    std::shared_future<std::shared_ptr<const Transport>> other;
    {
      std::lock_guard lock(cache.lock);
      if (const auto* known = cache.solved.find(room.hash)) return known->light;
      if (const auto it = cache.working.find(room.hash); it != cache.working.end()) other = it->second;
      else cache.working.emplace(room.hash,made.get_future().share());
    }
    if (!other.valid()) break;
    if (auto light = other.get()) return light;
  }
  std::shared_ptr<const Transport> light;
  const auto end = [&](bool keep) {
    WideCache::Gone gone;
    {
      std::lock_guard lock(cache.lock);
      if (keep) cache.keep(room.hash,light,gone);
      cache.working.erase(room.hash);
    }
    made.set_value(light);
  };
  try {
    light = solve();
  } catch (...) {
    end(false);
    throw;
  }
  end(true);
  return light;
}
WideKept wide_kept(SoftStore& store) {
  WideCache& cache = store.wide();
  std::lock_guard lock(cache.lock);
  return {cache.solves,cache.working.size(),cache.solved.all.size(),cache.solved.held,cache.fields.all.size(),cache.fields.held};
}
void wide_limits(SoftStore& store, std::size_t rooms, std::size_t fields) {
  WideCache& cache = store.wide();
  std::lock_guard lock(cache.lock);
  cache.solved.limit = rooms, cache.fields.limit = fields;
}
std::shared_ptr<WideCache> make_wide_cache() { return std::make_shared<WideCache>(); }

std::shared_ptr<const WideField> wide_field(const scene::FormUse& f, const scene::Affine2d& back, const std::array<double,4>& box,
                const CpuResources& resources, SoftStore& store) {
  const auto& u = *f.wide;
  const auto& a = u.drawing;
  const auto& b = u.standing;
  const double scale = std::sqrt(std::abs(a[0]*a[3]-a[1]*a[2]));
  if (!(scale>0)) return {};
  const auto& pieces = f.form->pieces;
  const bool plane = !pieces.empty() && pieces[0].shape == scene::FormPiece::Shape::Plane;
  const V right=unit({a[0],a[1],0}), up=unit({a[2],a[3],0});
  const auto place = [&](V p) { return V{a[0]*p.x+a[2]*p.y+a[4],a[1]*p.x+a[3]*p.y+a[5],scale*p.z}; };
  WideCache& cache = store.wide();
  scene::Encoder key("palladion.wide.field.v1");
  key.hash(u.room->hash).raw(a.data(),sizeof a).raw(b.data(),sizeof b).raw(back.data(),sizeof back).raw(box.data(),sizeof box).u8(plane);
  if (plane) key.raw(pieces.front().from.data(),sizeof pieces.front().from).raw(pieces.front().to.data(),sizeof pieces.front().to);
  key.raw(&f.wide_gain,sizeof(double));
  const bool pictures=std::ranges::any_of(u.room->sheets,[](const auto& s){return s.kind==Kind::Picture;});
  const bool plain=f.surface && f.surface->paint==scene::PaintKind::Solid;
  if (pictures) {
    key.u8(plain).raw(f.shade.data(),sizeof f.shade).raw(&f.shade_sheen,sizeof f.shade_sheen);
    if (plain) key.raw(f.surface->color.data(),sizeof f.surface->color);
  }
  key.count(u.omit).raw(u.omit.data(),u.omit.size()*sizeof(uint32_t));
  const auto name = key.done();
  const bool keep = !u.room->hash.is_zero();
  if (keep) {
    std::lock_guard lock(cache.lock);
    if (auto known = cache.known(name)) return known;
  }
  const auto solved = solved_room(*u.room,resources,store,cache);
  const Transport& light = *solved;
  const double left=box[0], top=box[1];
  const double width=std::max(.01,box[2]-left), height=std::max(.01,box[3]-top);
  const double step=std::max(1.,std::max(width,height)/(plane ? 112 : 24));
  const auto w=uint32_t(std::ceil(width/step))+1, h=uint32_t(std::ceil(height/step))+1;
  const uint32_t stride=plane?4:40;
  const auto word=[](double v) { return std::bit_cast<uint32_t>(float(v)); };
  auto field = std::make_shared<WideField>();
  field->name=keep ? name : ir::Hash{};
  field->room = light.packed.rows, field->most = light.packed.most;
  field->header = {word(left),word(top),word((w-1)/width),word((h-1)/height),w,h,stride,0};
  auto& input = field->input;
  input.reserve(13+w*h);
  input.resize(13);
  // A screen-aligned box can extend through a crease even though the
  // receiver ends there. Interpolate the one-sided limit, not a probe
  // from underneath the floor. Work in the common room, not pixel rows.
  struct Fold { const Sheet* other; V along; };
  std::vector<Fold> folds;
  const auto probe=[&](double i,double j) {
    const double px=left+i*width/(w-1)+.5, py=top+j*height/(h-1)+.5;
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
    if (!i && !j) {
      input[0]=row(normal,stride/4);
      input[1]=row(right),input[2]=row(up,f.wide_gain);
      Incident open;
      open.terms[0]=light.unseen;
      for (auto [d,l]:light.sky) open.add(l,plane ? d : V{dot(d,right),dot(d,up),d.z},normal,plane);
      for (uint32_t k=0;k<stride/4;++k) input[3+k]=row(open.terms[k]);
    }
    V here=place(p);
    for (const auto& fold:folds) {
      const double side=fold.other->side(here);
      if (side<.0001) here+=fold.along*(.0001-side);
    }
    return row(here-light.origin);
  };
  if (plane) {
    probe(0,0);
    const auto mid=probe(.5*(w-1),.5*(h-1));
    const V point=V{mid.x,mid.y,mid.z}+light.origin, normal{input[0].x,input[0].y,input[0].z};
    for (const auto& self:light.sheets) {
      if (self.kind!=Kind::Surface || std::abs(self.side(point))>1.e-4 || dot(self.n,normal)<.99999) continue;
      for (const auto& other:light.sheets) {
        const double cos=dot(normal,other.n);
        if (other.kind!=Kind::Surface || std::abs(cos)>.99999) continue;
        double least=1.e30;
        for (const auto& cell:self.cells) if (cell.alpha>0)
          for (const auto& q:cell.corner) least=std::min(least,other.side(q));
        if (std::abs(least)<1.e-4) folds.push_back({&other,(other.n-normal*cos)*(1/(1-cos*cos))});
      }
      break;
    }
  }
  for (uint32_t j=0; j<h; ++j) for (uint32_t i=0; i<w; ++i) input.push_back(probe(i,j));
  const auto world=[&](uint32_t k) {
    const auto& p=input[13+k];
    return V{p.x,p.y,p.z}+light.origin;
  };
  std::vector<uint32_t> level(w*h);
  std::vector<Detail> detail(light.sheets.size());
  bool finer=false;
  for (std::size_t k=0;k<light.sheets.size();++k) {
    const auto& s=light.sheets[k];
    if (s.kind==Kind::Stopper || std::ranges::find(u.omit,s.index)!=u.omit.end()) continue;
    const bool sign=s.kind==Kind::Picture;
    if (std::ranges::none_of(s.cells,[](const Cell& c){return dot(c.given,c.given)>0;})) continue;
    // A change narrower than a base receiver square is visible only in
    // the neighbourhood of its source. Find that band in room coordinates.
    auto& crop=detail[k];
    std::vector<uint32_t> wanted(w*h);
    // The local footprint can span many cells of a small sign. Culling
    // by a fixed number of its rows cuts steps into oblique halos.
    struct Hot { V p; double radius; };
    std::vector<Hot> hot;
    double reach=0;
    V bottom{1.e30,1.e30,1.e30}, upper=bottom*(-1);
    if (sign) for (const auto& cell:s.cells) if (dot(cell.given,cell.given)>0) {
      double radius=0;
      for (V p:cell.corner) {
        bottom={std::min(bottom.x,p.x),std::min(bottom.y,p.y),std::min(bottom.z,p.z)};
        upper={std::max(upper.x,p.x),std::max(upper.y,p.y),std::max(upper.z,p.z)};
        radius=std::max(radius,length(p-cell.at));
      }
      hot.push_back({cell.at,radius});
      reach=std::max(reach,6*radius);
    }
    for (uint32_t j=0;j+1<h;++j) for (uint32_t i=0;i+1<w;++i) {
      const uint32_t id=j*w+i;
      const V a=world(id), b=world(id+1), c=world(id+w), d=world(id+w+1);
      const double low=std::min({s.side(a),s.side(b),s.side(c),s.side(d)});
      const double high=std::max({s.side(a),s.side(b),s.side(c),s.side(d)});
      if (!sign && high<=1.e-5) continue;
      const double distance=std::max({0.,low,-high});
      const double span=std::max(length(a-d),length(b-c));
      // A receiver can already have fine probes and still be looking
      // at a coarse source. Only its own subdivision depends on span.
      const V centre=(a+b+c+d)*.25;
      if (sign) {
        const double margin=std::max(reach,3*span)+.5*span;
        if (centre.x<bottom.x-margin || centre.x>upper.x+margin ||
            centre.y<bottom.y-margin || centre.y>upper.y+margin ||
            centre.z<bottom.z-margin || centre.z>upper.z+margin) continue;
        double near=1.e30;
        for (const auto& point:hot) {
          const double away=std::max(distance,length(centre-point.p)-point.radius-.5*span);
          near=std::min(near,away);
          if (away<6*point.radius) crop.include(0,0);
        }
        if (near<=3*span) {
          const double target=std::min(step,4*span/std::max(1.e-7,near));
          while (wanted[id]<4 && double(1u<<wanted[id])<target) ++wanted[id];
        }
        continue;
      }
      const V q=s.project(centre-s.n*s.side(centre));
      if (!(q.z>1.e-7)) continue;
      const double x=(q.x/q.z-s.box[0])/s.dx, y=(s.box[3]-q.y/q.z)/s.dy;
      if (!(x>=-32 && y>=-32 && x<s.w+32 && y<s.h+32)) continue;
      double near=1.e30;
      const int left=std::clamp(int(std::floor(x)),0,s.w-1), top=std::clamp(int(std::floor(y)),0,s.h-1);
      for (int cy=std::max(0,top-2);cy<std::min(s.h,top+3);++cy)
        for (int cx=std::max(0,left-2);cx<std::min(s.w,left+3);++cx) {
          const auto& cell=s.cells[std::size_t(cy*s.w+cx)];
          if (!(dot(cell.given,cell.given)>0)) continue;
          const double radius=.5*std::max(length(cell.corner[0]-cell.corner[2]),length(cell.corner[1]-cell.corner[3]));
          const double away=std::max(distance,length(cell.at-centre)-radius-.5*span);
          if (away<radius*1.5) crop.include(cx,cy);
          near=std::min(near,away);
        }
      if (near>3*span) continue;
      const double target=std::min(step,2*span/std::max(1.e-7,near));
      uint32_t depth=0;
      while (depth<4 && double(1u<<depth)<target) ++depth;
      wanted[id]=depth;
    }
    if (crop.right>0) {
      if (sign) crop.include(0,0),crop.include(s.w-1,s.h-1);
      const auto n=input[0];
      crop.draw(s,resources,store,plane ? V{n.x,n.y,n.z} : V{0,0,1},world(0));
      finer=true;
    }
    // If the finer crop is dark at contact, its variation is at least a
    // subcell away. Don't fill the crease with near-singular probes.
    const uint32_t limit=sign || (crop.nested && crop.nested->scale) ? 4u : 1u;
    for (size_t index=0;index<wanted.size();++index)
      level[index]=std::max(level[index],std::min(limit,wanted[index]));
  }
  if (finer) {
    auto made=light.pack(detail);
    field->room=std::move(made.rows), field->most=std::move(made.most);
  }

  // Conform the outermost row of each nested grid to its neighbours.
  // Its negative tags index two probe positions and a mixing weight.
  // A dispatch has at most 65535 groups of 32. The packed subgrid
  // offset must also fit in the 21 exact high bits of a float integer.
  uint32_t count=w*h;
  for (uint32_t l:level) if (l) count+=((1u<<l)+1)*((1u<<l)+1);
  if (count>65535u*32u) {
    for (auto& l:level) l=std::min(l,3u);
    count=w*h*82;
  }
  input.reserve(13+count+light.sheets.size());
  std::vector<WideRow> links;
  for (uint32_t j=0;j+1<h;++j) for (uint32_t i=0;i+1<w;++i) {
    const uint32_t id=j*w+i;
    if (!level[id]) continue;
    const uint32_t first=uint32_t(input.size()-13), n=1u<<level[id];
    input[13+id].w=float((first<<3)|level[id]);
    for (uint32_t y=0;y<=n;++y) for (uint32_t x=0;x<=n;++x) {
      auto p=probe(i+double(x)/n,j+double(y)/n);
      const auto join=[&](uint32_t neighbour,uint32_t offset,uint32_t stride_) {
        const uint32_t step_=n>>level[neighbour];
        if (step_<=1 || offset%step_==0) return;
        const uint32_t start=uint32_t(input.size()-13)-(offset%step_)*stride_;
        p.w=-float(links.size()+1);
        links.push_back({float(start),float(start+step_*stride_),float(offset%step_)/float(step_),0});
      };
      if (x==0 && i) join(id-1,y,n+1);
      if (x==n && i+2<w) join(id+1,y,n+1);
      if (y==0 && j) join(id-w,x,1);
      if (y==n && j+2<h) join(id+w,x,1);
      input.push_back(p);
    }
  }
  field->header[7]=uint32_t(input.size()-13);
  if (!links.empty()) {
    for (std::size_t i=13+w*h;i<input.size();++i) if (input[i].w<0) input[i].w-=float(input.size()-1);
    input.insert(input.end(),links.begin(),links.end());
  }
  if (pictures) {
    // Estimate the available headroom on the painted receiver. A plain
    // paint is known exactly; for a pattern take its sheet's mean return.
    V paint=white;
    if (plain) {
      const auto linear=[](double x){return x<=.04045 ? x/12.92 : std::pow((x+.055)/1.055,2.4);};
      const auto& c=f.surface->color;
      paint={linear(c[0]),linear(c[1]),linear(c[2])};
    } else {
      for (const auto& s:light.sheets) if (s.kind==Kind::Surface && std::abs(s.side(world(0)))<1.e-4) {
        V sum{};
        double weight=0;
        for (const auto& c:s.cells) sum+=c.material,weight+=c.alpha;
        if (weight>0 && dot(sum,sum)>0) { paint=sum*(1/weight); break; }
      }
    }
    const double y=std::min(1.,20*dot(paint,{.2126,.7152,.0722}));
    const V shade=(paint+white*(f.shade_sheen*y*y))*V{f.shade[0],f.shade[1],f.shade[2]};
    input[3].w=float(paint.x),input[4].w=float(paint.y),input[5].w=float(paint.z);
    input[6].w=float(shade.x),input[7].w=float(shade.y),input[8].w=float(shade.z);
    input[9].w=1;
  }
  input[1].w = float(input.size());
  for (const auto& sheet:light.sheets)
    input.push_back({float(std::ranges::find(u.omit,sheet.index)!=u.omit.end()),0,0,0});
  if (keep) {
    WideCache::Gone gone;
    std::lock_guard lock(cache.lock);
    cache.keep(name,field,u.room->hash,light,gone);
  }
  return field;
}
}  // namespace palladion::render::coverage2d
