// Counts only. Scratch keys and independent oracle payloads are not proposed storage.
#include "worker_input.h"
#include "realization.h"
#include "histories.h"
#ifdef PQ_ADDRESS
#include "address.h"
#endif
#ifdef PQ_DRAIN
#include "drain.h"
#elif defined(PQ_PIECE)
#include "piece.h"
#endif

namespace palladion::pq {
struct Stats {
  std::unique_ptr<Histories> worker_strokes,worker_edges;
  Stage strokes, edges;
  uint64_t frames{}, expansions{}, loads{}, key_bytes{}, flat_keys{}, active{}, wire{};
  uint64_t misses{}, locals{}, same{}, inactive{}, tiles{}, holds{}, unchanged{};
  void begin(unsigned worker) {
    ++frames; strokes.frame(); edges.frame();
    if (worker_strokes) {
      worker_strokes->frame(worker);
      worker_edges->frame(worker);
    }
  }
  void reset() {
    strokes.reset(); edges.reset();
    frames=expansions=loads=key_bytes=flat_keys=active=wire=0;
    misses=locals=same=inactive=tiles=holds=unchanged=0;
  }
  void print(const char* phase,const char* policy) const {
    for (bool stroke : {true,false}) {
      std::cout<<phase<<'\t'<<policy<<'\t'<<(stroke?"stroke":"flat")
               <<'\t'<<frames<<'\t'<<expansions<<'\t'<<loads<<'\t'<<key_bytes<<'\t'<<flat_keys
               <<'\t'<<active<<'\t'<<wire<<'\t'<<misses<<'\t'<<locals<<'\t'<<same<<'\t'<<inactive
               <<'\t'<<tiles<<'\t'<<holds<<'\t'<<unchanged;
      (stroke?strokes:edges).print();
      std::cout<<'\n';
    }
  }
};
Blob original_path(const Draw& draw) {
  Blob v;
  sequence(v,draw.path->verbs()); sequence(v,draw.path->points());
  return v;
}
struct Observed : Consumer {
  using Consumer::Consumer;
  Stats* on[2]{};
  mutable std::vector<unsigned> selected;
  mutable std::vector<Key> identities;
  void record(const DisplayList& list,const std::vector<unsigned>* ids) const {
    if (ids) selected.insert(selected.end(),ids->begin(),ids->end());
    if (identities.empty()) identities.resize(size());
    float scale=1920.f/frame.view->frame_size[0];
    for (unsigned j=0;j<list.draws.size();++j) {
      unsigned i=ids?ids->at(j):j;
      auto& draw=list.draws[j];
      auto d=scene::composed_draw(*visible.at(i),frame.overlay[0]->header).value();
      size_t bytes=0;
      auto key=placed(d,scale,&bytes);
      identities.at(i)=key;
      Blob path;
      if (d.stroke) path=original_path(draw);
      for (auto s:on) if (s) {
        ++s->expansions;
        s->key_bytes+=bytes;
        if (d.geometry.kind==scene::GeometryRef::Kind::Resource) ++s->loads;
        if (d.stroke) {
#if defined(PQ_PIECE) || defined(PQ_DRAIN)
          auto r=s->strokes.recent.calls, b=s->strokes.bounded.made.calls, c=s->strokes.compulsory.calls;
#endif
          s->strokes.access(i,key,key,path,draw.path->points().size());
#ifdef PQ_DRAIN
          curve::single::survey.index=i;
#endif
#if defined(PQ_PIECE) || defined(PQ_DRAIN)
          if (s==on[0]) curve::single::survey.consume(draw.path->points().size(),
              s->strokes.recent.calls!=r,s->strokes.bounded.made.calls!=b,s->strokes.compulsory.calls!=c);
#endif
          if (s->worker_strokes) s->worker_strokes->observe(i,key,key,path,draw.path->points().size());
        }
      }
    }
#if defined(PQ_PIECE) || defined(PQ_DRAIN)
    curve::single::survey.end_list();
#endif
  }
  // Runs on every expanded list, even if gather subsequently refuses it.
  void expand(const PathResource& get,const std::vector<unsigned>& ids,OverlayLists& lists,
              Charges& c,unsigned w,unsigned h) const {
    Consumer::expand(get,ids,lists,c,w,h);
    if (!ids.empty()) record(lists.steps.front(),&ids);
  }
  void flatten(const DisplayList& list,bool subset) const {
    if (subset) {
      std::sort(selected.begin(),selected.end());
      require(selected.size()==list.draws.size(),"selection order");
    }
    const curve::Bounds view{-1,-1,1921,1081};
    for (unsigned j=0;j<list.draws.size();++j) {
      unsigned i=subset ? selected[j] : j;
      auto& draw=list.draws[j];
      if (!active(draw)) { for (auto s:on) if (s) ++s->inactive; continue; }
      auto input=identities.at(i);
      // Optimistic C0+ comparator obtains post-expansion identity for free.
      auto post=original_path(draw);
      put(post,draw.transform);
      auto geom=ir::blake3(post);
      curve::Bounds box;
      std::vector<curve::Segment> segments;
      std::vector<uint32_t> contours;
      curve::flatten(*draw.path,draw.transform,kFlattenTolerance,segments,{&box,&view,&contours});
#ifdef PQ_DRAIN
      curve::single::survey.visit(i,segments.size());
#endif
#ifdef PQ_ADDRESS
      addr::bind(i,draw,visible.at(i)->stroke.has_value());
#endif
      Blob v;
      put(v,box); sequence(v,segments); sequence(v,contours);
      for (auto s:on) if (s) {
        ++s->active; s->wire+=v.size(); ++s->flat_keys;
        s->edges.access(i,input,geom,v,segments.size(),j);
        if (s->worker_edges) s->worker_edges->observe(i,input,geom,v,segments.size(),j);
      }
    }
  }
};
void heading() {
  std::cout<<"phase\tpolicy\tstage\tframes\texpanded\tresources\tkey_bytes\tflat_keys\tactive\tflat_bytes"
             "\tmisses\tlocal\tsame\tinactive\ttiles\tholds\tunchanged";
  for (auto f : {"total","slot","recent","compulsory","lifetime","outputs","intra","gain","loss"})
    std::cout<<'\t'<<f<<"_calls\t"<<f<<"_units";
  for (auto m : {"small","bounded","carried"})
    for (auto field : {"calls","units","copies","evictions","bypass","peak","live"})
      std::cout<<'\t'<<m<<'_'<<field;
  std::cout<<'\n';
}

void trial(const char* original,const char* edit,int first,int n,unsigned block=0) {
  auto before=std::make_unique<Source>(original);
  require(first>=0 && first<before->opened->duration(),"range");
  if (!n) n=int(before->opened->duration())-first;
  require(n>0 && int64_t(first)+n<=before->opened->duration(),"duration");
  BasicBook<Observed> book(1920,1080,n,4194304,16,true);
  std::vector<Key> keys(n);
  std::set<Key> history;
  Stats direct, pruned;
  heading();
  for (bool revision : {false,true}) {
    auto src=revision?std::make_unique<Source>(edit):std::move(before);
    std::optional<Key> previous;
    if (revision) { direct.reset(); pruned.reset(); }
    if (block) {
      direct.worker_strokes=std::make_unique<Histories>();
      direct.worker_edges=std::make_unique<Histories>();
    }
    for (int i=0;i<n;++i) {
#ifdef PQ_DRAIN
      curve::single::survey.begin(i);
#endif
#ifdef PQ_ADDRESS
      addr::begin();
#endif
      auto f=src->describe(first+i);
      bool hit=revision && f->digest==keys[i];
      bool hold=!hit && previous==f->digest;
      bool novel=history.insert(f->digest).second;
      previous=f->digest;
      if (!revision) keys[i]=f->digest;
      Charges c;
      std::optional<Observed> observed;
      std::optional<Revision> patch;
      if (!hit && !hold) {
        auto& input=observed.emplace(*f);
        require(input.valid(),"outside one-step overlay");
        input.on[0]=&direct;
        if (novel) input.on[1]=&pruned;
        for (auto s:input.on) if(s) s->begin(block ? (i/block)%16 : 0);
        if (revision) patch=book.witness(i,input,src->get(),&keys[i],f->digest,16384,c,false,true);
      }
      // Full projection for the independent IR stream check. The spatial
      // selector above has already finished; no verifier work is credited.
      auto data=scene::to_snapshot(*f);
      const auto& current=snap(data);
      std::cout<<"K\t"<<(revision?"edit":"seed")<<'\t'<<first+i<<'\t'<<ir::frame_key(current).hex()<<'\n';
      if (hit || hold) {
        if (!revision) book.hold(i,f->digest,c);
        if (hit) ++direct.unchanged; else ++direct.holds;
        continue;
      }
      auto& input=*observed;
      if (patch) {
        if (patch->dirty.empty()) { for(auto s:input.on) if (s) ++s->same; }
        else {
          for (auto s:input.on) if (s) { ++s->locals; s->tiles+=patch->dirty.size(); }
          input.flatten(patch->selected,true);
#ifdef PQ_ADDRESS
          addr::compare(patch->selected,&patch->dirty);
#endif
        }
      } else {
        OverlayLists out;
        overlay_lists(current,1920,1080,src->get(),kFlattenTolerance,out);
        auto& list=out.steps.at(0);
        require(input.size()==list.draws.size(),"active positions");
        if (!revision) require(book.add(i,input,f->digest,list,c),"missing seed");
        for (auto s:input.on) if (s) { s->misses+=revision; s->tiles+=8100; }
        input.record(list,nullptr);
        input.flatten(list,false);
#ifdef PQ_ADDRESS
        addr::compare(list,nullptr);
#endif
      }
    }
    auto phase=revision?"revision":"cold";
    direct.print(phase,"direct");
#ifdef PQ_ADDRESS
    addr::stats.finish(phase);
#endif
#if defined(PQ_PIECE) || defined(PQ_DRAIN)
    curve::single::survey.finish(phase);
#endif
    pruned.print(phase,"unique");
    if (block) {
      direct.worker_strokes->print(phase,"stroke",block);
      direct.worker_edges->print(phase,"flat",block);
      direct.worker_strokes.reset();
      direct.worker_edges.reset();
    }
  }
}

void novelty_controls() {
#ifdef PQ_ADDRESS
  addr::test();
#endif
#if defined(PQ_PIECE) || defined(PQ_DRAIN)
  curve::single::controls();
#endif
  scene::Draw2 d;
  d.transform={1,0,0,1,0,0};
  d.stroke.emplace();
  d.stroke->width=.1f;
  auto a=placed(d,120);
  d.entity=11; d.opacity=.5f; d.color={1,0,1,1};
  require(placed(d,120)==a,"paint and entity changed geometry");
  d.scene_map=scene::Affine2{2,0,0,1,0,0};
  require(placed(d,120)!=a,"stroke coincidence map omitted");
  d.scene_map.reset();
  d.stroke->width=.2f;
  require(placed(d,120)!=a,"stroke width omitted");
  d.stroke->width=.1f;
  require(placed(d,240)!=a,"device scale omitted");
  d.stroke.reset();
  auto fill=placed(d,120);
  d.transform[4]=.00001f;
  require(placed(d,120)!=fill,"subpixel fill placement omitted");
  scene::Draw2 view;
  view.place=scene::Place::InView;
  view.placement={1,0,0,1,0,0};
  view.stroke.emplace();
  view.width_in_view=.01;
  scene::OverlayHeader h{{1,0,0,1,0,0},1};
  Key first=placed(scene::composed_draw(view,h).value(),120);
  h.stroke_scale=2;
  require(placed(scene::composed_draw(view,h).value(),120)!=first,"header width");
  h.stroke_scale=1; h.transform[4]=.25;
  require(placed(scene::composed_draw(view,h).value(),120)!=first,"header movement");
  Owned cache(1536);
  Blob original(640,3), input=original;
  auto k=ir::blake3(input);
  require(!cache.read(k,input,3),"cold counted warm");
  input.front()=5;
  require(cache.read(k,original,3),"lost owned copy");
  Blob other(850,7);
  require(!cache.read(ir::blake3(other),other,7) && cache.evictions==1,"byte bound");
  require(!cache.read(k,original,3),"evicted entry hit");
  require(!cache.read(Key{},Blob(2048),0) && cache.bypass==1,"oversize did not bypass");

  Stage shift;
  Key x=ir::blake3(original), y=ir::blake3(other);
  shift.access(0,x,x,original,3);
  shift.frame();
  shift.access(0,y,y,other,7);
  shift.frame();
  shift.access(1,x,x,original,3);
  require(shift.recent.units==13 && shift.bounded.made.units==10 &&
          shift.gain.units==3 && shift.compulsory.units==10,"shifted A/B/A");
  shift.reset();
  shift.access(0,x,x,original,3);
  require(shift.carried.made.units==0 && shift.bounded.made.units==3 &&
          shift.lifetime.units==0,"cold edit incorrectly inherited cache");
  std::cout<<"novelty controls passed\n";
}
}  // namespace palladion::pq

int main(int argc,char** argv) try {
  if (argc==2 && !std::strcmp(argv[1],"--controls")) palladion::pq::novelty_controls();
  else if (argc==5 && !std::strcmp(argv[1],"--workers")) {
    unsigned block=std::stoul(argv[2]);
    palladion::pq::require(block==1 || block==6,"block");
    palladion::pq::trial(argv[3],argv[4],0,0,block);
  }
  else if (argc==3) palladion::pq::trial(argv[1],argv[2],0,0);
  else throw std::runtime_error("pass --controls or ORIGINAL EDIT");
}
catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
