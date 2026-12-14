// Local N5 study. Compare the production Tier 0 CPU mirror with a partial
// rebuild of the same fixed-format layer; no timing or production cutover.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/resolve.h"

using namespace palladion;
using namespace render::tier0;
namespace {
constexpr int W = 16, H = kTileRows;
const Config config{.wide_w = W};
ThreadPool pool(1);
StripBuilder build(pool);
struct Result {
  Overlay pixels;
  size_t changed = 0, selected = 0, tiles = 0;
  uint64_t segments = 0;
};
size_t tile_count(const DisplayList& l) { return size_t((l.width+W-1)/W)*((l.height+H-1)/H); }
Result full(const DisplayList& l) {
  StripBuffer strips;
  build.build(l, config, strips);
  Result r;
  r.segments = strips.stats.segments;
  r.selected = r.changed = l.draws.size();
  r.tiles = tile_count(l);
  resolve(strips, pool, r.pixels);
  return r;
}

// This study pins one immutable PDL file. Paths live in it, so pointer
// equality is sufficient (not necessary) for equal geometry. The shipping
// N1 version needs the equivalent content handle and composed placement.
bool same(const Draw& a, const Draw& b) {
  return a.path==b.path && a.transform==b.transform && a.rule==b.rule && a.color==b.color;
}
struct Box { int l=0,t=0,r=0,b=0; };
Box footprint(const Draw& d, const DisplayList& l) {
  if (d.path->empty() || d.color[3]==0) return {};
  curve::Bounds bb;
  for (auto q : d.path->points()) {
    auto p = d.transform.apply(q);
    // Bounded test corpus only: outside it use conservative whole influence.
    if (!(std::abs(p.x)<65536 && std::abs(p.y)<65536))
      return {0,0,(l.width+W-1)/W,(l.height+H-1)/H};
    bb.add(p.x,p.y);
  }
  // Fill control hull, padded for float chord evaluation, then aligned
  // outwards so the 4x4 hybrid edge decision is never split.
  return {std::clamp(int(std::floor(bb.x0))-2,0,l.width)/W,
          std::clamp(int(std::floor(bb.y0))-2,0,l.height)/H,
          (std::clamp(int(std::ceil(bb.x1))+2,0,l.width)+W-1)/W,
          (std::clamp(int(std::ceil(bb.y1))+2,0,l.height)+H-1)/H};
}
// Exact axis-aligned solid rectangle after transformation. A tile strictly
// inside has no edge contribution to the 4x4 mask decision and the same
// full-coverage paint and sample ownership even if the boundary moved.
Box solid(const Draw& d, const DisplayList& layer) {
  using V=curve::Verb;
  static const std::vector<V> rect{V::Move,V::Line,V::Line,V::Line,V::Close};
  if(d.path->verbs()!=rect) return {};
  curve::Point p[4];
  for(int i=0;i<4;++i) {
    p[i]=d.transform.apply(d.path->points()[i]);
    if(!(std::abs(p[i].x)<65536 && std::abs(p[i].y)<65536)) return {};
  }
  auto [a,b,c,e]=p;
  if(!((a.x==b.x && b.y==c.y && c.x==e.x && e.y==a.y) ||
       (a.y==b.y && b.x==c.x && c.y==e.y && e.x==a.x))) return {};
  auto begin=[](float x,int n){return std::max(0,(int(std::floor(x))+1+n-1)/n);};
  auto end=[](float x,int n,int limit){int hi=int(std::ceil(x))-1; return hi>=limit ? (limit+n-1)/n : hi/n;};
  return {begin(std::min(a.x,c.x),W),begin(std::min(a.y,c.y),H),
          end(std::max(a.x,c.x),W,layer.width),end(std::max(a.y,c.y),H,layer.height)};
}
Box common(Box a, Box b) {
  return {std::max(a.l,b.l),std::max(a.t,b.t),std::min(a.r,b.r),std::min(a.b,b.b)};
}
struct Damage {
  int cols;
  std::vector<unsigned char> mask;
  explicit Damage(const DisplayList& l) : cols((l.width+W-1)/W), mask(tile_count(l)) {}
  // Exclude only the interior proven identical for this particular draw.
  // Never unmark a change from another draw above or below it.
  void mark(Box b,Box keep) {
    for(int y=b.t;y<b.b;++y) for(int x=b.l;x<b.r;++x) {
      if (x>=keep.l && x<keep.r && y>=keep.t && y<keep.b) continue;
      mask[y*cols+x]=1;
    }
  }
  bool intersects(Box b) const {
    for(int y=b.t;y<b.b;++y) {
      auto end=mask.begin()+y*cols+b.r;
      if(std::find(mask.begin()+y*cols+b.l,end,1)!=end) return true;
    }
    return false;
  }
};
struct Reference {
  DisplayList list;
  Result saved;
  std::vector<Box> bounds;
  explicit Reference(DisplayList l) : list(std::move(l)) {
    // Retain the contributing paint position, never an entity number.
    for (size_t i=0; i<list.draws.size(); ++i) list.draws[i].entity = uint32_t(i+1);
    for (const auto& d : list.draws) bounds.push_back(footprint(d,list));
    saved = full(list);
  }
};
enum class Influence { Local, Unbounded };
Result reuse(const Reference& ref, const DisplayList& next, Influence influence) {
  const auto& a=ref.list.draws;
  const auto& b=next.draws;
  if(influence!=Influence::Local || next.width!=ref.list.width || next.height!=ref.list.height ||
     b.size()>kMaxPaints) return full(next);
  Damage dirty(next);
  Result out;
  std::vector<Box> boxes(b.size());
  for(size_t i=0;i<std::max(a.size(),b.size());++i) {
    if(i<a.size() && i<b.size() && same(a[i],b[i])) {
      boxes[i]=ref.bounds[i];
      continue;
    }
    ++out.changed;
    Box keep{};
    if(i<a.size() && i<b.size() && a[i].color==b[i].color && a[i].rule==b[i].rule)
      keep=common(solid(a[i],next),solid(b[i],next));
    if(i<a.size()) dirty.mark(ref.bounds[i],keep);
    if(i<b.size()) dirty.mark(boxes[i]=footprint(b[i],next),keep);
  }
  std::vector<size_t> tiles;
  for(size_t t=0;t<dirty.mask.size();++t) if(dirty.mask[t]) tiles.push_back(t);
  out.tiles=tiles.size();
  if(out.tiles==dirty.mask.size()) {
    auto r=full(next);
    r.changed=out.changed;
    return r;
  }
  out.pixels=ref.saved.pixels; // one-hop independent result, not a chain
  if(!tiles.empty()) {
    DisplayList layer{next.width,next.height,{}};
    // Retain ALL overlapping draws in paint order, not just changed ones.
    for(size_t i=0;i<b.size();++i) if(dirty.intersects(boxes[i])) {
      layer.draws.push_back(b[i]);
      layer.draws.back().entity=uint32_t(i+1);
    }
    out.selected=layer.draws.size();
    StripBuffer strips;
    build.build(layer,config,strips);
    out.segments=strips.stats.segments;
    // Resolve only dirty tiles. Commands and coverage are tile-local, so
    // reindex the headers after binning, without translating any geometry.
    auto headers=std::move(strips.tiles);
    strips.tiles.resize(kTileWords*tiles.size());
    for(size_t j=0;j<tiles.size();++j)
      std::copy_n(headers.data()+kTileWords*tiles[j],kTileWords,strips.tiles.data()+kTileWords*j);
    strips.width=W; strips.height=H*int(tiles.size());
    strips.tiles_x=1; strips.tiles_y=int(tiles.size());
    Overlay patch;
    resolve(strips,pool,patch);
    for(size_t j=0;j<tiles.size();++j) {
      const int x=W*int(tiles[j]%dirty.cols), y=H*int(tiles[j]/dirty.cols);
      const int n=std::min(W,next.width-x);
      for(int row=0;row<std::min(H,next.height-y);++row) {
        size_t dst=size_t(y+row)*next.width+x, src=(j*H+row)*W;
        std::copy_n(patch.rgba.data()+4*src,4*n,out.pixels.rgba.data()+4*dst);
        std::copy_n(patch.alpha_at.data()+4*src,4*n,out.pixels.alpha_at.data()+4*dst);
        std::copy_n(patch.entity.data()+src,n,out.pixels.entity.data()+dst);
      }
    }
  }
  // The saved plane is geometry visibility, NOT the old frame's ID plane.
  for(auto& pos:out.pixels.entity) if(pos) pos=b.at(pos-1).entity;
  return out;
}

void require(bool ok, const std::string& why) { if (!ok) throw std::runtime_error(why); }
Result compare(const char* name, const Reference& ref, const DisplayList& next, Influence influence = Influence::Local) {
  auto answer = full(next);
  auto got = reuse(ref, next, influence);
  auto equal = [](const auto& a, const auto& b) {
    return a.size()==b.size() && std::memcmp(a.data(), b.data(), a.size()*sizeof(a[0]))==0;
  };
  require(equal(answer.pixels.rgba, got.pixels.rgba), std::string(name)+": rgba differs");
  require(equal(answer.pixels.alpha_at, got.pixels.alpha_at), std::string(name)+": sample coverage differs");
  require(answer.pixels.entity == got.pixels.entity, std::string(name)+": pick differs");
  std::cout << name << " " << next.width << "x" << next.height << " changed=" << got.changed
            << " draws=" << got.selected << "/" << next.draws.size()
            << " segments=" << got.segments << "/" << answer.segments
            << " tiles=" << got.tiles << "/" << tile_count(next) << " exact" << std::endl;
  return got;
}
void controls() {
  curve::Path square;
  square.move_to({0,0}).line_to({13,0}).line_to({13,11}).line_to({0,11}).close();
  curve::Path shape;
  shape.move_to({0,0}).cubic_to({2,-3},{17,3},{9,14}).line_to({0,12}).close();
  DisplayList a{131,69,{}};
  for (int i=0; i<8; ++i) {
    a.draws.push_back({&square,curve::Affine::translate(16*i+.25f,6.5f),{.5f,.1f,0,.5f},FillRule::NonZero,uint32_t(i+101)});
  }
  a.draws.push_back({&shape,curve::Affine::translate(34,8),{0,.5f,.5f,.6f},FillRule::NonZero,5});
  Reference ref(a);
  for (auto& d : a.draws) d.entity += 1000;
  auto steady = compare("renumber",ref,a);
  require(!steady.tiles && !steady.selected, "a pure entity change must not flatten or shade");
  auto b=a;
  b.draws.back().transform=curve::Affine::translate(123.5f,64.25f);
  auto moved = compare("ragged",ref,b);
  require(moved.selected>1 && moved.selected<a.draws.size() && moved.tiles<tile_count(a), "old footprint or sparse work missing");
  b=a;
  std::swap(b.draws[2], b.draws.back());
  compare("order",ref,b);
  b.draws[2].color={0,0,0,0};
  compare("hide",ref,b);
  b.draws.erase(b.draws.begin()+3);
  compare("delete",ref,b);
  auto background=a;
  background.draws.insert(background.draws.begin(),{&square,{15,0,0,10,-20,-20},{.5,.5,.5,1},FillRule::NonZero,33});
  Reference sky(background);
  background.draws.front().transform.e+=1;
  require(compare("sky",sky,background).tiles==0,"translated uniform interior still fills the frame");
  background.draws.front().transform.e+=44;
  auto border=compare("border",sky,background);
  require(border.tiles && border.tiles<tile_count(a),"keep common solid interior only");
  background.draws.front().color={1,0,0,1};
  require(compare("repaint",sky,background).tiles==tile_count(a),"changed paint invalidates common interior");
  require(compare("global-seed",ref,a,Influence::Unbounded).tiles==tile_count(a), "global dependence must invalidate all");
}
}
int main(int argc, char** argv) try {
  controls();
  for (int i=1; i<argc; ++i) {
    std::cout << argv[i] << std::endl;
    const auto src=perf::pdl::read(argv[i]);
    for (float scale : {1.f,2.f}) {
      auto a=perf::pdl::frame(src,0,scale);
      Reference ref(a);
      for (uint32_t k : {1u,28u,src.frame_count-1}) {
        auto b=perf::pdl::frame(src,k,scale);
        for (auto& draw : b.draws) draw.entity += 25000;
        compare(("frame"+std::to_string(k)).c_str(),ref,b);
      }
      auto pan=a;
      for(auto& d : pan.draws) d.transform.e += 37;
      compare("pan",ref,pan,Influence::Unbounded);
    }
  }
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
