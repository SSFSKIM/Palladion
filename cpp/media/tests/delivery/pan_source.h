#pragma once
// The same SHA-guarded bridge as the cold probe. Hold the narrowed
// originals and stroke recipes, not pointers into the SDK snapshot.
#include <map>
#include "palladion/curve/scene_map.h"
#include "palladion/curve/stroke.h"

namespace palladion::pq::roam {
using namespace render::tier0;
using U=uint32_t;
using pqbeam::history_detail::bytes;
using pqbeam::demand;
struct Work {
  size_t expanded=0,device_points=0,points=0,inputs=0,pens=0,controls=0,corners=0;
  size_t scans=0,posts=0,refined=0,fallback=0,fetch=0;
};
struct Pen {
  curve::Affine scene;
  curve::StrokeStyle style;
};
struct Reach {
  int top=0,end=270;
  U mask=(1u<<30)-1;
  bool tight=false;
};
struct Recipe {
  int pen=-1;
  bool ready=false;
  Reach reach;
};
struct Area {
  std::array<U,270> columns{};
  int top=270,end=0;
  explicit Area(std::span<const U> ids) {
    for (auto id:ids) {
      const int r=int(id/30);
      columns.at(r)|=1u<<(id%30);
      top=std::min(top,r); end=std::max(end,r+1);
    }
  }
  bool hits(Reach b) const {
    for (int r=std::max(b.top,top);r<std::min(b.end,end);++r)
      if (columns[r]&b.mask) return true;
    return false;
  }
};

class Gate {
  OverlayLists lists;
  std::vector<std::vector<Recipe>> slots;
  std::vector<Pen> pens;
  bool defer(size_t k,size_t i,const curve::Path&,const curve::Affine&,
             const curve::Affine& scene,const curve::StrokeStyle& style) {
    slots.at(k).at(i).pen=int(pens.size());
    pens.push_back({scene,style});
    ++work.pens;
    return true;
  }
  void decode(const schema::FrameSnapshot&,int,int,const PathResource&,float,OverlayLists&);
  void expand(Draw&,Recipe&);
  Gate()=default;
  friend void controls();
  friend class PagedGate;
  // Same bounded reach as beam_cold.h. Touch on either boundary
  // participates. Non-admitted styles and domains post everywhere.
  Reach measure(const Draw& draw,const Recipe& desc,const curve::Bounds* local) {
    auto unknown=[&] { ++work.fallback; Reach all; all.tight=true; return all; };
    if (draw.path->points().empty()) return unknown();
    double pad=1;
    if (desc.pen>=0) {
      const auto& s=pens.at(desc.pen).style;
      const bool m=s.cap==curve::Cap::Butt && s.join==curve::Join::Miter &&
                   s.miter_limit>=1 && s.miter_limit<=10;
      const bool round=s.cap==curve::Cap::Round && s.join==curve::Join::Round;
      if ((!m && !round) || !(s.width>0 && s.width<=256)) return unknown();
      pad+=0.5*double(s.width)*(m ? double(s.miter_limit) : 1.0);
    }
    curve::Bounds b;
    auto add=[&](curve::Point p) {
      const auto q=draw.transform.apply(p);
      if (!(std::abs(q.x)+pad<=16384 && std::abs(q.y)+pad<=16384)) return false;
      b.add(q.x,q.y);
      return true;
    };
    if (local) {
      for (auto x:{local->x0,local->x1}) for (auto y:{local->y0,local->y1}) {
        ++work.corners;
        if (!add({x,y})) return unknown();
      }
    } else {
      ++work.refined;
      for (auto p:draw.path->points()) {
        ++work.controls;
        if (!add(p)) return unknown();
      }
    }
    auto lo=[&](double x,int step,int n){return std::clamp(int(std::ceil((x-pad)/step))-1,0,n);};
    auto hi=[&](double x,int step,int n){return std::clamp(int(std::floor((x+pad)/step))+1,0,n);};
    const auto l=lo(b.x0,64,30),r=hi(b.x1,64,30);
    return {lo(b.y0,4,270),hi(b.y1,4,270),(1u<<r)-(1u<<l),!local};
  }
 public:
  Work work;
  Gate(const schema::FrameSnapshot& snap,const PathResource& lookup) {
    const auto& steps=*snap.overlay()->steps();
    slots.resize(steps.size());
    for (size_t k=0;k<steps.size();++k) {
      const size_t n=steps.Get(k)->draws()->size();
      demand(n<=kMaxPaints);
      slots[k].resize(n);
      work.inputs+=n;
    }
    decode(snap,1920,1080,[&](const auto& h){
      const auto blob=lookup(h); work.fetch+=blob.size(); return blob;
    },kFlattenTolerance,lists);
    std::map<const curve::Path*,curve::Bounds> local;
    for (size_t k=0;k<slots.size();++k) {
      const auto& draws=lists.steps.at(k).draws;
      demand(draws.size()==slots[k].size());
      for (size_t i=0;i<draws.size();++i) {
        const auto& d=draws[i];
        auto [it,fresh]=local.try_emplace(d.path);
        if (fresh) for (auto p:d.path->points()) { it->second.add(p.x,p.y); ++work.controls; }
        auto& r=slots[k][i];
        r.reach=measure(d,r,&it->second);
      }
    }
    demand(!work.expanded);
  }
  std::vector<pqbeam::pan::Post> select(size_t k,std::span<const U> ids) {
    std::vector<pqbeam::pan::Post> out;
    if (ids.empty()) return out;
    const Area area(ids);
    auto& draws=lists.steps.at(k).draws;
    for (U i=0;i<draws.size();++i) {
      ++work.scans;
      auto& d=draws[i];
      auto& r=slots[k][i];
      if (!area.hits(r.reach)) continue;
      if (!r.reach.tight) {
        r.reach=measure(d,r,nullptr);
        if (!area.hits(r.reach)) continue;
      }
      if (r.pen>=0 && !r.ready) expand(d,r);
      out.push_back({i,d});
      ++work.posts;
    }
    return out;
  }
  size_t storage(size_t& paths,size_t& desc) const {
    paths=lists.paths.size()*sizeof(curve::Path);
    for (const auto& p:lists.paths) paths+=bytes(p.points())+bytes(p.verbs());
    desc=bytes(slots)+bytes(pens)+bytes(lists.steps);
    for (const auto& d:lists.steps) desc+=bytes(d.draws);
    for (const auto& s:slots) desc+=bytes(s);
    return sizeof(*this)+paths+desc;
  }
  size_t report(const char* role) const {
    size_t paths,desc;
    auto n=storage(paths,desc);
    const auto& c=work;
    std::cout<<"panRecipes role="<<role<<" input="<<c.inputs<<" strokes="<<c.pens
             <<" expanded="<<c.expanded<<" device_points="<<c.device_points
             <<" outline_points="<<c.points<<" controls="<<c.controls<<" corners="<<c.corners
             <<" refined="<<c.refined<<" fallback="<<c.fallback<<" scans="<<c.scans
             <<" posts="<<c.posts<<" resource_B="<<c.fetch<<" descriptor_B="<<desc
             <<" paths_B="<<paths<<" retained_B="<<n<<'\n';
    return n;
  }
};
#include "motion-decode.inc"
inline void Gate::expand(Draw& d,Recipe& r) {
  const auto& pen=pens.at(r.pen);
  work.device_points+=d.path->points().size();
  lists.paths.push_back(curve::stroke_draw(*d.path,pen.scene,transformed(*d.path,d.transform),
                                           pen.style,kFlattenTolerance));
  d.path=&lists.paths.back();
  d.transform={};
  d.rule=FillRule::NonZero;
  ++work.expanded;
  work.points+=d.path->points().size();
  r.ready=true;
}

inline void controls() {
  // Miss, admit on a second tile, then repost the identical outline.
  // A centreline + radius test would drop this acute miter.
  Gate g;
  g.lists.paths.emplace_back().move_to({850,367.5f}).line_to({887,375}).line_to({850,382.5f});
  const auto& spike=g.lists.paths.back();
  g.lists.steps.push_back({1920,1080,{{&spike,{},{0,0,0,1},FillRule::NonZero,19}}});
  g.slots.resize(1); g.slots[0].resize(1);
  const curve::StrokeStyle acute{6,curve::Cap::Butt,curve::Join::Miter,6};
  g.defer(0,0,spike,{},{},acute);
  auto& r=g.slots[0][0];
  const auto& d=g.lists.steps[0].draws[0];
  curve::Bounds local;
  for (auto p:spike.points()) local.add(p.x,p.y);
  r.reach=g.measure(d,r,&local);
  const std::array<U,1> miss{93*30+15},tip{93*30+14},base{93*30+13};
  demand(g.select(0,miss).empty() && !g.work.expanded);
  const auto a=g.select(0,tip),b=g.select(0,base);
  demand(a.size()==1 && b.size()==1 && a[0].draw.path==b[0].draw.path && g.work.expanded==1);
  const auto& pts=a[0].draw.path->points();
  demand(std::any_of(pts.begin(),pts.end(),[](auto p){return p.x>=896;}));
  // The one-pixel guard is closed on both sides of a tile boundary.
  curve::Path line;
  line.move_to({895,372}).line_to({895,374});
  Draw touch{&line,{},{0,0,0,1},FillRule::NonZero,1};
  demand(Area(tip).hits(g.measure(touch,Recipe{},nullptr)));
  touch.transform=curve::Affine::translate(-1,0);
  demand(!Area(tip).hits(g.measure(touch,Recipe{},nullptr)));
  g.pens.front().style.cap=curve::Cap::Square;
  demand(Area(miss).hits(g.measure(touch,r,nullptr)) && g.work.fallback);
  std::cout<<"panGateControls miter=1 re_admit=1 guard=1 fallback=1\n";
}
} // namespace palladion::pq::roam
