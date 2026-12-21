#pragma once
// Include after the private PagedGate. Neither checker runs in the
// measured sender. Exercise two equal-rank poses and a short last page.
namespace palladion::pq::roam {
inline void PagedGate::checkPages() {
  for (auto mask:{0u,1u,1u<<29,0x3fffffffu,0x0000ff00u}) {
    const auto r=unpack(pack({0,270,mask,true}));
    demand(r.mask==mask && r.top==0 && r.end==270 && r.tight);
  }
  PagedGate cold,paged;
  auto seed=[](PagedGate& g) {
    g.lists.paths.emplace_back().move_to({0,0}).line_to({24,0}).line_to({24,12}).close();
    g.lists.paths.emplace_back().move_to({-37,-8}).line_to({0,0}).line_to({-37,8});
    g.slots.resize(8);
    for (U k=0;k<8;++k) {
      auto& list=g.lists.steps.emplace_back(DisplayList{1920,1080,{}});
      g.slots[k].resize(130);
      for (U i=0;i<130;++i) {
        const bool spike=i==63,unknown=i==64;
        const auto& path=g.lists.paths[spike ? 1 : 0];
        const float x=spike ? 887.f : unknown ? 100.f : i==129 ? 915.f : 4096.f;
        const auto px=curve::Affine::translate(x,375.f+float(k)*4);
        Draw d{&path,px,{-0.f,.25f,.5f,1.f},FillRule::EvenOdd,i==129 ? 0u : i+1};
        if (spike || unknown) {
          curve::StrokeStyle style{6,unknown ? curve::Cap::Square : curve::Cap::Butt,
                                   curve::Join::Miter,6};
          g.defer(k,i,path,px,curve::Affine::scale(.25f),style);
        }
        curve::Bounds local;
        for (auto p:path.points()) local.add(p.x,p.y);
        auto& r=g.slots[k][i];
        r.reach=g.measure(d,r,&local);
        if (i==2) r.reach={}; // deliberately loose, refine once to empty
        list.draws.push_back(d);
        ++g.work.inputs;
      }
    }
  };
  seed(cold); seed(paged);
  paged.freeze();
  auto match=[&](U pose,U id) {
    const std::array<U,1> q{id};
    const auto a=cold.Gate::select(pose,q),b=paged.select(pose,q);
    demand(a.size()==b.size());
    for (size_t i=0;i<a.size();++i) {
      const auto& x=a[i].draw;
      const auto& y=b[i].draw;
      demand(a[i].ordinal==b[i].ordinal && x.rule==y.rule && x.entity==y.entity &&
             std::memcmp(&x.transform,&y.transform,sizeof(x.transform))==0 &&
             std::memcmp(x.color.data(),y.color.data(),sizeof(x.color))==0 &&
             x.path->verbs()==y.path->verbs() && x.path->points()==y.path->points());
    }
    return b;
  };
  demand(paged.select(0,{}).empty() && paged.reads==0);
  const auto miss=match(0,93*30+15);
  demand(miss.size()==1 && miss.front().ordinal==64 && paged.work.expanded==1);
  const auto hit=match(0,93*30+14);
  demand(hit.size()==3 && hit.front().ordinal==63 && hit.back().ordinal==129);
  const auto* outline=hit.front().draw.path;
  const auto other=match(7,100*30+14);
  demand(other.size()==3 && other.front().draw.path!=outline);
  const auto reads=paged.reads,expanded=paged.work.expanded;
  const auto repeated=match(0,93*30+14);
  demand(repeated.front().draw.path==outline && repeated[1].draw.path==miss.front().draw.path);
  demand(paged.reads==reads && paged.work.expanded==expanded && expanded==4);
  demand(paged.lists.steps.empty() && paged.slots.empty() && paged.pens.size()<=1);
  std::cout<<"pageControls empty=1 miss_then_admit=1 short_page=1 stable=1"
           <<" distinct_pose=1 fallback=1 exact=1\n";
}
inline void pageControls() { PagedGate::checkPages(); }
} // namespace palladion::pq::roam
