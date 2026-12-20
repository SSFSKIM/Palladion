#pragma once
// Private CPU revision sampler. Include after geometry_local.h. A
// History sees either a full source or the two independent damage
// domains, never both. No donor, final picture or reference geometry.
#include "beam.h"
#include "source_edges_sample.h"
#include "palladion/render/tier0/resolve.h"
#include <tuple>
#include <type_traits>

namespace pqbeam {
namespace history_detail {
namespace src=pqfilm::direct;
namespace t=palladion::render::tier0;
using Seg=palladion::curve::Segment;
using U=uint32_t;
inline constexpr U W=1920,H=1080,X=W/64,N=W*H/128;

struct Query {
  int x,y;
  U offset;
};
struct Bill {
  src::Work work;
  size_t candidates=0,records=0,tiles=0,boundary=0,fans=0,zero=0;
  size_t visits=0,tests=0,legs=0,pairs=0,atoms=0,peakPixels=0,peakIndex=0,peakBins=0;
  size_t fanBytes=0;
};
template<class Stock>
Record record(const src::Pixel& p,const Stock& image,U at) {
  if (p.failure) throw std::runtime_error(p.failure);
  Record r;
  if (p.shape==src::Shape::Boundary) r.type=Type::Boundary;
  else if (p.shape==src::Shape::Zero) r.type=Type::Zero;
  else if (p.shape==src::Shape::Constant) r.type=Type::Constant;
  else throw std::runtime_error("missing source limits");
  demand((r.type==Type::Boundary)==!p.edges.empty());
  r.edges.reserve(p.edges.size());
  for (const auto& e:p.edges) r.edges.push_back({{e.a.x,e.a.y},{e.b.x,e.b.y},e.weight});
  if constexpr (std::is_same_v<Stock,t::Overlay>) {
    for (U c=0;c<4;++c) {
      r.raw[c]=std::bit_cast<uint16_t>(_Float16(image.rgba[4*at+c]));
      r.raw[4+c]=std::bit_cast<uint16_t>(_Float16(image.alpha_at[4*at+c]));
    }
    r.owner=image.entity[at];
  } else image.gather(at,r);
  return r;
}
template<class T> size_t bytes(const std::vector<T>& v) { return sizeof(T)*v.capacity(); }

// Read only live slots. LocalRows may retain capacity and stale items
// beyond n_items. Its tile commands alone do not contain subpixel T.
// A segment's actual rounded y, not the control-clamped strip bucket,
// selects the ray rows; all lateral crossings of that draw stay live.
template<class Assembly>
std::vector<src::Pixel> selected(const t::DisplayList& list,const Assembly& assembly,
                                 std::span<const Query> q,Bill& bill) {
  const auto& z=assembly.engine;
  std::vector<src::Pixel> out(q.size());
  std::vector<std::vector<U>> rows(H);
  for (U i=0;i<q.size();++i) rows[q[i].y].push_back(i);
  std::array<int,H+1> next{};
  next[H]=H;
  for (int y=int(H)-1;y>=0;--y) next[y]=rows[y].empty() ? next[y+1] : y;
  std::vector<std::vector<Seg>> bins(H);
  auto clamp=[](float y){return int(std::clamp(y,0.f,float(H-1)));};
  size_t slot=0;
  auto& w=bill.work;
  for (const auto& d:list.draws) {
    if (!d.color[3] || d.path->empty()) continue;
    demand(slot<z.n_items);
    const auto& item=z.items.at(slot);
    demand(item.draw==&d && item.paint==slot);
    ++slot;
    ++w.draws;
    const auto& box=item.bb;
    if (q.empty() || item.segs.empty() || box.y1<=0 || box.y0>=H ||
        box.x1<=0 || box.x0>=W) continue;
    int lo=H,hi=-1;
    w.segments+=item.segs.size();
    for (const auto& s:item.segs) {
      const int a=next[clamp(std::min(s.y0,s.y1))],b=clamp(std::max(s.y0,s.y1));
      if (a>b) continue;
      lo=std::min(lo,a); hi=std::max(hi,b);
      for (int y=a;y<=b;y=next[y+1]) {
        bins[y].push_back(s);
        ++w.entries;
      }
    }
    for (int y=lo;y<=hi;y=next[y+1]) {
      auto& bin=bins[y];
      if (bin.empty()) continue;
      for (U i:rows[y]) {
        ++w.boxTests;
        const int x=q[i].x;
        if (x+1<=box.x0 || x>=box.x1) continue;
        out[i].add(bin,d.color[3],d.rule,x,y);
      }
      bin.clear();
    }
  }
  demand(slot==z.n_items);
  size_t storage=sizeof(next)+bytes(rows)+bytes(bins);
  for (U y=0;y<H;++y) storage+=bytes(rows[y])+bytes(bins[y]);
  bill.peakBins=std::max(bill.peakBins,storage);
  for (auto& p:out) p.finish(src::Fans::ChangesOnly);
  return out;
}
} // namespace history_detail

class History {
  friend class StreamHistory;
 public:
  enum class Grid { Strata,Window };
 private:
  using U=uint32_t;
  using List=palladion::render::tier0::DisplayList;
  using Overlay=palladion::render::tier0::Overlay;
  using Query=history_detail::Query;
  enum class Mode { None,Full,Local } mode=Mode::None;
  U next=0;
  Grid grid;
  static constexpr U left=896,top=344,right=1076,bottom=434;
  static_assert((right-left)*(bottom-top)==history_detail::N);
  std::vector<uint8_t> offset;
  std::vector<Query> query;
  std::vector<U> tiles;
  std::vector<Site> all;
  std::array<std::vector<Site>,2> patch;
  history_detail::Bill bill;

  void check(Mode m,U f,U j) {
    demand(f<2 && j<8 && f*8+j==next && (mode==Mode::None || mode==m));
    mode=m;
  }
  // Transpose only the intersecting tile IDs. The packing stays in
  // original strip order (including off-window dirty tiles), while
  // the output visits absolute x then y without a pixel sort.
  void window() {
    using namespace history_detail;
    constexpr U C=(right-1)/64-left/64+1,R=(bottom-1)/4-top/4+1;
    std::array<std::array<U,R>,C> slot;
    std::array<U,C> count{};
    size_t size=0;
    for (U i=0;i<tiles.size();++i) {
      ++bill.candidates;
      const U id=tiles[i],x=id%X*64,y=id/X*4;
      demand(id<H/4*X && (!i || id>tiles[i-1]));
      if (x>=right || x+64<=left || y>=bottom || y+4<=top) continue;
      const U col=id%X-left/64;
      slot[col][count[col]++]=i;
      size+=(std::min(right,x+64)-std::max(left,x))*(std::min(bottom,y+4)-std::max(top,y));
    }
    query.reserve(size);
    for (U x=left;x<right;++x) {
      const U col=x/64-left/64;
      for (U k=0;k<count[col];++k) {
        const U i=slot[col][k],start=tiles[i]/X*4;
        for (U y=std::max(top,start);y<std::min(bottom,start+4);++y)
          query.push_back({int(x),int(y),i*256+(y-start)*64+x%64});
      }
    }
    demand(query.size()==size);
    bill.peakIndex=std::max(bill.peakIndex,bytes(query)+bytes(tiles)+sizeof(slot)+sizeof(count));
  }
  void order() {
    if (grid==Grid::Strata) std::sort(query.begin(),query.end(),[](auto a,auto b){
      return std::tie(a.x,a.y)<std::tie(b.x,b.y);
    });
    bill.peakIndex=std::max(bill.peakIndex,history_detail::bytes(query)+history_detail::bytes(tiles));
  }
  void index(std::vector<Site>& sites) {
    demand(sites.empty());
    sites.resize(query.size());
    for (size_t i=0;i<query.size();++i) {
      sites[i].x=query[i].x;
      sites[i].y=query[i].y;
    }
  }
  template<class Stock>
  void write(std::vector<Site>& sites,const Stock& image,
             const std::vector<pqfilm::direct::Pixel>& pixels) {
    using history_detail::bytes;
    const size_t n=size_t(image.width)*image.height;
    if constexpr (std::is_same_v<Stock,Overlay>)
      demand(n==image.entity.size() && n*4==image.rgba.size() && n*4==image.alpha_at.size());
    demand(pixels.size()==query.size() && sites.size()==query.size());
    size_t scratch=bytes(pixels);
    for (size_t i=0;i<query.size();++i) {
      const auto& p=pixels[i];
      demand(query[i].offset<n);
      auto& r=sites[i].steps[next];
      r=history_detail::record(p,image,query[i].offset);
      ++bill.records;
      bill.boundary+=r.type==Type::Boundary;
      bill.zero+=r.type==Type::Zero;
      bill.fans+=r.edges.size();
      bill.fanBytes+=bytes(r.edges);
      bill.visits+=p.cost.visits;
      bill.tests+=p.cost.tests;
      bill.legs+=p.cost.legs;
      bill.pairs+=p.cost.pairs;
      bill.atoms+=p.cost.atoms;
      scratch+=p.dynamicBytes();
    }
    bill.peakPixels=std::max(bill.peakPixels,scratch);
    ++next;
  }
  void report() const {
    using history_detail::bytes;
    const auto& w=bill.work;
    std::cout<<"beamHistory mode="<<(mode==Mode::Local ? "local" : "full")
             <<" grid="<<(grid==Grid::Window ? "window" : "strata")
             <<" strata="<<offset.size()<<" tile_probes="<<bill.candidates<<" tiles="<<bill.tiles
             <<" sites="<<all.size()<<" blocks="<<patch[0].size()<<','<<patch[1].size()
             <<" records="<<bill.records<<" zero="<<bill.zero<<" boundary="<<bill.boundary
             <<" fans="<<bill.fans<<" active="<<w.draws<<" segments="<<w.segments
             <<" extra_flatten="<<(mode==Mode::Full ? w.draws : 0)
             <<" entries="<<w.entries<<" box_tests="<<w.boxTests
             <<" visits="<<bill.visits<<" legs="<<bill.legs<<" pairs="<<bill.pairs
             <<" atoms="<<bill.atoms<<" ray_tests="<<bill.tests
             <<" state_B="<<sizeof(*this)+bytes(offset)<<" peak_index_B="<<bill.peakIndex
             <<" peak_local_bins_B="<<bill.peakBins<<" peak_pixel_storage_B="<<bill.peakPixels
             <<" output_B="<<bytes(all)+bytes(patch[0])+bytes(patch[1])+bill.fanBytes<<'\n';
  }

 public:
  explicit History(Grid g=Grid::Strata):grid(g) {
    if (grid==Grid::Window) return;
    offset.resize(history_detail::N);
    U seed=15485863;
    for (auto& x:offset) {
      seed=1664525u*seed+1013904223u;
      x=uint8_t(seed>>25);
    }
  }
  void full(U f,U j,const List& list,const Overlay& image) {
    using namespace history_detail;
    check(Mode::Full,f,j);
    demand(list.width==W && list.height==H && image.width==W && image.height==H);
    if (!next) {
      query.reserve(N);
      if (grid==Grid::Window) {
        for (U x=left;x<right;++x) for (U y=top;y<bottom;++y)
          query.push_back({int(x),int(y),y*W+x});
      } else for (U i=0;i<N;++i) {
        const U pos=i*128+offset[i];
        query.push_back({int(pos%W),int(pos/W),pos});
      }
      order();
      index(all);
    }
    std::vector<src::Address> xy;
    xy.reserve(N);
    for (auto p:query) xy.push_back({p.x,p.y});
    bill.peakIndex=std::max(bill.peakIndex,bytes(query)+bytes(xy));
    write(all,image,src::sample(list,xy,bill.work,src::Fans::ChangesOnly));
  }

 private:
  template<class Stock>
  void locate(U f,U j,const List& list,std::span<const U> dirty,const Stock& image) {
    using namespace history_detail;
    check(Mode::Local,f,j);
    demand(list.width==W && list.height==H && !dirty.empty() && dirty.size()<=H/4*X &&
           image.width==64 && image.height==int(4*dirty.size()));
    if (!j) {
      query.clear();
      tiles.assign(dirty.begin(),dirty.end());
      bill.tiles+=dirty.size();
      if (grid==Grid::Window) window();
      else for (U i=0;i<tiles.size();++i) {
        // A packed tile intersects exactly one horizontal stratum per
        // row, but the stratum's point may fall in the other half.
        const U id=tiles[i];
        demand(id<H/4*X && (!i || id>tiles[i-1]));
        const U col=id%X;
        for (U r=0;r<4;++r) {
          ++bill.candidates;
          const U y=4*(id/X)+r;
          const U dx=offset[y*(W/128)+col/2];
          if (dx/64==col%2)
            query.push_back({int(col*64+dx%64),int(y),i*256+64*r+dx%64});
        }
      }
      order();
    } else demand(std::equal(tiles.begin(),tiles.end(),dirty.begin(),dirty.end()));
  }
 public:
  template<class Assembly,class Stock>
  void local(U f,U j,const List& list,std::span<const U> dirty,const Stock& image,
             const Assembly& assembly) {
    locate(f,j,list,dirty,image);
    if (!j) index(patch[f]);
    write(patch[f],image,history_detail::selected(list,assembly,query,bill));
  }
  void empty(U f) {
    check(Mode::Local,f,0);
    next+=8;
  }
  const std::vector<Site>& complete() const {
    demand(next==16 && mode==Mode::Full);
    report();
    return all;
  }
  const std::array<std::vector<Site>,2>& sparse() const {
    demand(next==16 && mode==Mode::Local);
    report();
    return patch;
  }
};
} // namespace pqbeam
