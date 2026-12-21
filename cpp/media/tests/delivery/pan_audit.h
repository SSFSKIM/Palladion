// Post-seal only. Full MID lists (no gate, stock builder, independent
// segment walks), and the pinned FRESH1 values for LEFT and opening.
#pragma once
namespace pan_trial {
bool same(const pqbeam::Record& a,const pqbeam::Record& b) {
  if (a.raw!=b.raw || a.owner!=b.owner || a.type!=b.type || a.edges.size()!=b.edges.size())
    return false;
  using Bits=std::array<uint64_t,5>;
  for (size_t i=0;i<a.edges.size();++i)
    if (std::bit_cast<Bits>(a.edges[i])!=std::bit_cast<Bits>(b.edges[i])) return false;
  return true;
}

template<class F> void refuse(F fn) {
  try { fn(); } catch (const std::runtime_error&) { return; }
  throw std::logic_error("invalid pan accepted");
}

void controls() {
  namespace pan=pqbeam::pan;
  pan::controls();
  palladion::pq::roam::controls();
  // Interior with both legs outside the request, zero covering owner,
  // exact tap tie and parity hole, incl a sliver within an old wide tile.
  curve::Path back,hole,zero,tie;
  auto box=[](auto& p,float l,float u,float r,float b){
    p.move_to({l,u}).line_to({r,u}).line_to({r,b}).line_to({l,b}).close();
  };
  box(back,-20,-20,2000,1200);
  box(hole,900,340,1050,488); box(hole,950,360,990,390);
  box(zero,998,342,1001,372);
  box(tie,910,344,920.375f,349);
  using Rule=t::FillRule;
  t::DisplayList list{W,H,{{&back,{},{0,0,0,1},Rule::NonZero,7},
                           {&hole,{},{0,0,0,.5f},Rule::EvenOdd,23},
                           {&zero,{},{0,0,0,0x1p-26f},Rule::NonZero,0},
                           {&tie,{},{0,0,0,.75f},Rule::NonZero,41}}};
  t::ThreadPool pool(1);
  t::StripBuilder builder(pool);
  t::StripBuffer fb;
  t::Overlay full;
  for (int empty=0;empty<2;++empty) {
    if (empty) list.draws.clear();
    builder.build(list,{},fb);
    need(!fb.stats.gap_violations,"opening control gaps");
    t::resolve(fb,pool,full);
    if (!empty) need(full.entity[344*W+920]==41 && full.entity[361*W+955]==7 &&
                     full.entity[350*W+998]==0,"opening control placement");
    Plan plan;
    Direct open;
    for (size_t i=0;i<path.size();++i) {
      auto q=plan.take(path[i]);
      std::vector<pan::Post> posts;
      if (q.virgin.size())
        for (U k=0;k<list.draws.size();++k) posts.push_back({k,list.draws[k]});
      auto got=open.pick(q,posts);
      need(got.size()==counts[i],"opening new count");
      for (size_t k=0;k<got.size();++k) {
        const auto a=q.xy[k];
        need(got[k]==full.entity[a.y*W+a.x],"opening vs dense");
      }
    }
  }
  // Repeating a view, even clear, still has to prove which previous
  // delivery it depends on. A zero owner is data, not an unpaid lane.
  const ir::Hash key=ir::blake3(Bytes{1,2,3});
  auto other=key; other.bytes[0]^=1;
  Receipt seed{key},wrong{other};
  const auto p=path[0];
  Plan plan;
  const auto q=plan.take(p);
  std::vector<Block> blank(q.xy.size());
  std::vector<U> none(blank.size());
  auto a=encode(seed,p,blank,none,true);
  auto b=encode(seed,p,{},{},true);
  Reader receiver(key,true);
  refuse([&]{ Reader r(wrong.chain,true); r.accept(p,a.bytes); });
  refuse([&]{ Reader r(key,false); r.accept(p,a.bytes); });
  refuse([&]{ Reader r(key,true); r.accept(path[1],a.bytes); });
  refuse([&]{ Reader r(key,true); r.accept(p,b.bytes); });
  auto corrupt=a.bytes; corrupt.back()^=1;
  refuse([&]{ Reader r(key,true); r.accept(p,corrupt); });
  corrupt.pop_back();
  refuse([&]{ Reader r(key,true); r.accept(p,corrupt); });
  receiver.accept(p,a.bytes);
  receiver.accept(p,b.bytes);
  need(receiver.at(p.x,p.y).owner==0 && receiver.size()==blank.size(),"opening zero cache");
  refuse([&]{ receiver.accept(p,a.bytes); });
  std::cout<<"panControls wrong_key=1 arm=1 crop=1 skipped=1 corrupt=1 truncated=1 stale=1"
           <<" opening_dense=9492 clear=9492 zero=1 tie=1 parity=1\n";
}

void audit(const eval::SceneEvaluator& e,const ir::Hash& pkg,char** paths) {
  namespace src=pqfilm::direct;
  int first=-1;
  const auto ref=pqbeam::load(paths[2],first);
  need(first==A && ref.size()==16200,"wrong FRESH1");
  t::ThreadPool pool(1);
  t::StripBuilder builder(pool);
  t::StripBuffer stock;
  size_t labels=0,records=0,changed=0,wrong=0;
  for (bool mid:{true,false}) {
    std::ifstream in(paths[mid ? 0 : 1],std::ios::binary);
    for (int f=0;f<N;++f) {
      const int frame=A+f;
      const Schedule s(e,frame,mid);
      auto data=mid ? eval::clock_slice(e,s.ticks) : regular(e,frame,K);
      const auto& snap=root(data);
      const auto keys=identify(snap,pkg,s,mid,mid ? regular(e,frame,1) : Bytes{});
      Reader receiver(keys.join,mid);
      std::cout<<"panDecode frame="<<frame<<" mid="<<mid<<'\n';
      readFrame(in,keys,mid,receiver);
      std::vector<src::Address> xy;
      for (const auto& site:ref) {
        if (!std::any_of(path.begin(),path.end(),[&](auto p){return p.contains(site.x,site.y);}))
          continue;
        xy.push_back({site.x,site.y});
        const auto& got=receiver.at(site.x,site.y);
        const U label=site.steps[f*K].owner;
        need(got.owner==label,"wrong opening owner");
        ++labels;
        if (mid) wrong+=got.block[0].owner!=label;
        for (int j=0;j<K;++j) {
          const bool equal=same(got.block[j],site.steps[f*K+j]);
          if (mid) changed+=!equal;
          else { need(equal,"wrong LEFT record"); ++records; }
        }
      }
      need(xy.size()==9492 && xy.size()==receiver.size(),"union vs receiver");
      if (!mid) continue;
      t::OverlayLists lists;
      size_t fetch=0;
      t::overlay_lists(snap,W,H,lookup(e,fetch),t::kFlattenTolerance,lists);
      src::Work work;
      pqbeam::lane_detail::Cost cost;
      for (int j=0;j<K;++j) {
        const auto& list=lists.steps.at(j);
        builder.build(list,{},stock);
        need(!stock.stats.gap_violations,"dense gap");
        pqbeam::lane_detail::Program program(stock,cost,W/64);
        const auto pixels=src::sample(list,xy,work,src::Fans::ChangesOnly);
        need(pixels.size()==xy.size(),"dense size");
        for (size_t k=0;k<xy.size();++k) {
          const auto [x,y]=xy[k];
          const U at=U(y/4*(W/64)+x/64)*256+(y%4)*64+x%64;
          const auto r=pqbeam::history_detail::record(pixels[k],program,at);
          if (!same(r,receiver.at(x,y).block[j])) {
            std::cerr<<"panMismatch frame="<<frame<<" pose="<<j<<" x="<<x<<" y="<<y<<'\n';
            throw std::runtime_error("wrong MID record");
          }
          ++records;
        }
      }
    }
    need(in.peek()==EOF && !in.bad(),"trailing packet");
  }
  need(records==2*N*K*9492 && labels==2*N*9492,"audit coverage");
  std::cout<<"panMatch records="<<records<<" openings="<<labels<<" mismatches=0 changed="<<changed
           <<" first_mid_wrong="<<wrong<<'\n';
  std::cout<<"panSynthetic begin\n";
  controls();
}
} // namespace pan_trial
