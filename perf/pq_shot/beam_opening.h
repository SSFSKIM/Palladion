#pragma once
// Private sample-zero pick for the 16 x 90 panel. The caller supplies
// the actual expanded opening pose, never a midpoint or colour record.
#include "beam_clock.h"
#include "cpp/media/tests/delivery/geometry_local.h"

namespace pqbeam {
class OpeningLabels {
  using U=uint32_t;
  using Draw=palladion::render::tier0::Draw;
  static constexpr int X=918,Y=344,W=16,H=90,R=Y/4,N=(Y+H-1)/4-R+1;
  static_assert(Y%4==0 && W==16 && N==23);
  std::array<U,W*H> labels{};
  struct Bill {
    size_t poses=0,draws=0,examined=0,inactive=0,points=0,outside=0,flatten=0;
    size_t segments=0,buckets=0,strips=0,dead=0,pieces=0,crossings=0;
    size_t near=0,far=0,ties=0,prefix=0,tests=0,claims=0,nil=0,peak=0;
  } cost;

  // Reject only whole outlines. Inside the bounded transform domain
  // a pixel covers the vertex evaluation and piece guards. An uncertain
  // bound keeps the entire draw, including its distant winding legs.
  bool outside(const Draw& d) {
    bool l=true,r=true,u=true,b=true;
    for (auto q:d.path->points()) {
      ++cost.points;
      const auto p=d.transform.apply(q);
      if (!(std::abs(p.x)<=16384 && std::abs(p.y)<=16384)) return false;
      l&=p.x<X-1; r&=p.x>X+W+1;
      u&=p.y<Y-1; b&=p.y>Y+H+1;
      if (!(l||r||u||b)) return false;
    }
    return true;
  }

  // For this tap, one stock piece increments a suffix: never to
  // the left of j0, always after j1 (the sweep's winding delta),
  // and exactly where t < column in between. No epsilon tie rule.
  int first(const auto& p,float sx,float sy) {
    if (p.j1<X) return 0;
    const float t=p.near ? (p.x0f+(sy-p.la)*p.slopef)-sx
                         : float(p.x0+(double(sy)-double(p.la))*p.slope)-sx;
    cost.near+=p.near;
    cost.far+=!p.near;
    int hit=X;
    if (t>=X+W) hit=X+W;
    else if (t>=X) {
      hit=int(t)+1;
      cost.ties+=t==float(hit-1);
    } else demand(t<X);
    return std::min(X+W,std::clamp(hit,p.j0,p.j1+1))-X;
  }

 public:
  std::span<const U> gather(const palladion::render::tier0::DisplayList& list) {
    namespace t=palladion::render::tier0;
    namespace l=t::lift;
    namespace curve=palladion::curve;
    demand(list.width==1920 && list.height==1080);
    ++cost.poses;
    cost.draws+=list.draws.size();
    labels.fill(0);
    std::array<uint16_t,N*4> live{};
    std::fill_n(live.begin(),H,UINT16_MAX);
    size_t remaining=labels.size();

    t::ThreadPool pool(1);
    l::MotionEngine engine(pool);
    const auto& pattern=t::standard_pattern();
    engine.set_pattern(pattern);
    engine.WA=engine.W=list.width;
    engine.HA=engine.H=list.height;
    const int bit=pattern.bits[0];
    const float sx=engine.pat.sx[bit],sy=engine.pat.sy[bit];
    const curve::Bounds view{-1,-1,float(list.width+1),float(list.height+1)};
    l::Item item;
    l::Scratch scratch;
    std::array<std::vector<U>,N> buckets;
    std::array<std::array<int,W>,4> delta{};
    auto strip=[](float y){return int(std::clamp(y,0.f,1080.f))/4;};
    for (auto i=list.draws.rbegin();remaining && i!=list.draws.rend();++i) {
      const auto& d=*i;
      ++cost.examined;
      if (!d.color[3] || d.path->empty()) { ++cost.inactive; continue; }
      if (outside(d)) { ++cost.outside; continue; }
      ++cost.flatten;
      item.bb={};
      item.segs.clear();
      curve::flatten(*d.path,d.transform,t::kFlattenTolerance,item.segs,{&item.bb,&view,nullptr});
      cost.segments+=item.segs.size();
      if (item.segs.empty()) continue;
      const int lo=std::max(R,strip(item.bb.y0)),hi=std::min(R+N-1,strip(item.bb.y1));
      for (int y=lo;y<=hi;++y) buckets[y-R].clear();
      for (U k=0;k<item.segs.size();++k) {
        const auto& s=item.segs[k];
        const int a=std::max(lo,strip(std::min(s.y0,s.y1)));
        const int b=std::min(hi,strip(std::max(s.y0,s.y1)));
        for (int y=a;y<=b;++y) {
          buckets[y-R].push_back(k);
          ++cost.buckets;
        }
      }
      for (int y=lo;y<=hi;++y) {
        auto& row=buckets[y-R];
        if (row.empty()) continue;
        const int base=4*(y-R);
        if (!(live[base]|live[base+1]|live[base+2]|live[base+3])) {
          ++cost.dead;
          continue;
        }
        // The generated make_pieces sees one original row bucket.
        // It preserves the canonical endpoints, row clipping, near/far
        // arithmetic, guarded x interval and half-open y masks.
        item.row0=item.row1=y;
        item.bucket_off={0,U(row.size())};
        item.bucket.swap(row);
        scratch.pieces.clear();
        engine.make_pieces(item,y,scratch);
        item.bucket.swap(row);
        ++cost.strips;
        cost.pieces+=scratch.pieces.size();
        delta={};
        for (const auto& p:scratch.pieces) {
          if (!p.dir || !live[base+p.r] || p.j0>=X+W || bit<p.k0 || bit>=p.k1) continue;
          ++cost.crossings;
          const int j=first(p,sx,sy);
          if (j<W) delta[p.r][j]+=p.dir;
        }
        for (int r=0;r<4;++r) {
          auto& pending=live[base+r];
          int winding=0;
          for (int x=0;x<W && pending;++x) {
            ++cost.prefix;
            winding+=delta[r][x];
            if (!(pending&(1u<<x))) continue;
            ++cost.tests;
            const bool inside=d.rule==t::FillRule::EvenOdd ? winding%2!=0 : winding!=0;
            if (!inside) continue;
            // point_update overwrites on positive alpha even when
            // the entity is zero. A label is not a liveness mask.
            labels[x*H+base+r]=d.entity;
            pending&=uint16_t(~(1u<<x));
            --remaining;
            ++cost.claims;
            cost.nil+=d.entity==0;
          }
        }
      }
    }
    using history_detail::bytes;
    size_t storage=sizeof(pool)+sizeof(engine)+sizeof(item)+sizeof(scratch)+sizeof(buckets)
                  +sizeof(live)+sizeof(delta)+bytes(item.segs)+bytes(item.bucket_off)
                  +bytes(scratch.pieces);
    for (const auto& v:buckets) storage+=bytes(v);
    cost.peak=std::max(cost.peak,storage);
    return labels;
  }
  void report() const {
    const auto& c=cost;
    std::cout<<"openingLabels poses="<<c.poses<<" draws="<<c.draws<<" examined="<<c.examined
             <<" inactive="<<c.inactive<<" controls="<<c.points<<" outside="<<c.outside
             <<" flattened="<<c.flatten<<" segments="<<c.segments<<" bucket_links="<<c.buckets
             <<" strips="<<c.strips<<" dead_strips="<<c.dead<<" pieces="<<c.pieces
             <<" active_crossings="<<c.crossings<<" near="<<c.near<<" far="<<c.far
             <<" column_ties="<<c.ties<<" prefix="<<c.prefix<<" tests="<<c.tests
             <<" claimed="<<c.claims<<" claimed_zero="<<c.nil
             <<" label_B="<<c.poses*sizeof(labels)<<" scratch_capacity_B="<<c.peak<<std::endl;
  }
};

// Independent dense stock check, never used for the measured pick.
inline void openingControls() {
  namespace t=palladion::render::tier0;
  using Path=palladion::curve::Path;
  using Rule=t::FillRule;
  auto ring=[](Path& p,float x0,float y0,float x1,float y1) {
    p.move_to({x0,y0}).line_to({x1,y0}).line_to({x1,y1}).line_to({x0,y1}).close();
  };
  Path back,left,hole,none,steep,wide;
  ring(back,-100,-100,2200,1300); // neither vertical leg inside the panel
  const float tie=920.375f;
  ring(left,-1,344,tie,350);
  ring(left,-1,350,std::nextafter(tie,0.f),354);
  ring(hole,919,360.125f,933,372.125f);
  ring(hole,923,363.125f,929,369.125f);
  ring(none,926,380,931,390); // a covering entity zero is not a miss
  steep.move_to({-500,373}).line_to({2000,373.25f}).line_to({2000,374}).close();
  for (int i=0;i<16;++i) ring(wide,919,430,934,434);
  t::DisplayList list{1920,1080,{}};
  auto paint=[&](const Path& p,float a,uint32_t id,Rule rule=Rule::NonZero) {
    list.draws.push_back({&p,{},{0,0,0,a},rule,id});
  };
  paint(back,1,7);
  paint(left,.25f,41);
  paint(hole,1,29,Rule::EvenOdd);
  paint(none,0x1p-26f,0);
  paint(steep,.75f,83);
  paint(wide,1,104);
  paint(back,0,999);
  t::ThreadPool pool{1};
  t::StripBuilder builder{pool};
  t::StripBuffer stock;
  t::Overlay full;
  OpeningLabels picks;
  auto verify=[&] {
    const auto labels=picks.gather(list);
    builder.build(list,{},stock);
    demand(!stock.stats.gap_violations);
    t::resolve(stock,pool,full);
    demand(labels.size()==1440);
    for (int y=344;y<434;++y) for (int x=918;x<934;++x)
      demand(labels[(x-918)*90+y-344]==full.entity[1920*y+x]);
    return labels;
  };
  const auto labels=verify();
  auto at=[&](int x,int y) { return labels[(x-918)*90+y-344]; };
  demand(at(920,344)==41 && at(920,351)==7);
  demand(at(925,360)==29 && at(925,363)==7 && at(925,369)==29 && at(925,372)==7);
  demand(at(929,385)==0 && at(925,385)==7 && at(933,433)==104);
  list.draws.clear();
  for (auto id:verify()) demand(!id);
  std::cout<<"openingControls stock=1440 clear=1440 ties=1 parity=1 zero_owner=1 wide=1\n";
}
} // namespace pqbeam
