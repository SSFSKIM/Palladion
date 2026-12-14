// Bounded pre-preparation demand trial, one pinned package and fixed preset
// per run. Real descriptors, graph keys and CPU Tier 0, not a hardware sink.
#include <algorithm>
#include <chrono>
#include <string_view>
#include <cstring>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <vector>
#include "palladion/graph/key.h"
#include "palladion/graph/today.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/frame_program.h"

namespace {
using namespace palladion;
using namespace render::tier0;
using Frame = std::shared_ptr<const scene::FrameDescription>;
using Stack = std::vector<Overlay>;
constexpr int w = 160, h = 90;
struct Work {
  int probes=0, descriptions=0, graph_keys=0, stacks=0, builds=0, positions=0, evictions=0;
};

struct Path {
  std::shared_ptr<const scene::OpenedScene> package;
  scene::Worker worker;
  std::shared_ptr<const graph::RegistrySnapshot> registry;
  ThreadPool pool{1};
  StripBuilder builder{pool};
  Work counts;
  explicit Path(std::shared_ptr<const scene::OpenedScene> opened) : package(opened), worker(opened) {
    graph::Registry r;
    graph::register_today_kinds(r);
    registry=r.freeze();
  }
  Frame describe(int f, int steps) {
    ir::Diagnostics d;
    ++counts.descriptions;
    auto desc=worker.describe(f, steps, d);
    if(!desc) throw std::runtime_error("describe refused");
    return desc;
  }
  ir::Hash key(const Frame& frame) {
    ++counts.graph_keys;
    auto g=graph::build_today(*frame,*registry);
    if(!g.graph) throw std::runtime_error(g.errors.front().to_string());
    return graph::frame_key(*g.graph);
  }
  Stack render(const Frame& frame,bool ordinal=false) {
    ++counts.stacks;
    auto bytes=scene::to_snapshot(*frame);
    OverlayLists lists;
    overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data()),w,h,
      [&](const schema::Hash256& hash) {
        ir::Hash id;
        std::memcpy(id.bytes.data(),hash.bytes()->data(),32);
        return package->evaluator().resource(id).value();
      },kFlattenTolerance,lists);
    Stack out;
    for(auto& l:lists.steps) {
      if(ordinal) {
        for(size_t i=0;i<l.draws.size();++i) l.draws[i].entity=std::uint32_t(i+1);
      }
      StripBuffer s;
      builder.build(l,{},s);
      resolve(s,pool,out.emplace_back());
      ++counts.builds;
    }
    return out;
  }
};

struct Demand {
  Path& path;
  int steps;
  Demand(Path& p,int n) : path(p), steps(n) {}
  Frame desc;
  ir::Hash value;
  // One bookmark plus the current source, both storing draw ordinals,
  // never package entities. The bookmark needn't survive eviction.
  using Source=std::shared_ptr<const Stack>;
  Source source, bookmark;
  ir::Hash bookmark_key{};
  int hits=0;

  // Test sink only. Opening picks in the production loop still use a fresh
  // ID pass. For this 2D probe, independently remap each step so a colour
  // match cannot obscure a stale pick. No copying in the demand path.
  Stack display() const {
    Stack out=*source;
    for(size_t k=0;k<out.size();++k) {
      auto& step=*desc->overlay.at(k);
      std::vector<std::uint32_t> entities{0};
      for(auto draw:step.draws)
        if(draw->place!=scene::Place::InView || scene::composed_shows(*draw,step.header))
          entities.push_back(draw->entity);
      for(auto& e:out[k].entity) e=entities.at(e);
    }
    return out;
  }

  // Only probe ahead after observing an adjacent hold. A moving sequence
  // costs at most one failed proof per position, not a binary search.
  int lo=0,hi=0;
  bool holds(int a,int b) {
    ++path.counts.probes;
    return path.package->holds_between(a,b,steps);
  }
  bool covers(int f) {
    if(!desc) return false;
    if(lo<=f && f<=hi) return true;
    int dir=f<lo?-1:1;
    int& edge=dir<0?lo:hi;
    if(f!=edge+dir || !holds(edge,f)) return false;
    edge=f;
    int limit=dir<0?f:int(path.package->duration())-1-f;
    for(int n=std::min(30,limit);n;n/=2) {
      if(holds(f,f+n*dir)) {
        edge=f+n*dir;
        break;
      }
    }
    return true;
  }
  void consume(int position) {
    ++path.counts.positions;
    if(covers(position)) return;
    lo=hi=position;
    serve(path.describe(position,steps));
  }
  void serve(Frame current) {
    desc=std::move(current);
    auto key=path.key(desc);
    if(source && key==value) ++hits;
    else if(bookmark && key==bookmark_key) {
      source=bookmark;
      ++hits;
    } else {
      source=std::make_shared<const Stack>(path.render(desc,true));
      if(!bookmark) {
        bookmark=source;
        bookmark_key=key;
      }
    }
    value=key;
  }
  void evict() {
    desc.reset(); source.reset(); bookmark.reset();
    ++path.counts.evictions;
  }
};

void check(const Stack& a,const Stack& b) {
  auto equal=[](const auto& x,const auto& y) {
    return x.size()==y.size() && !std::memcmp(x.data(),y.data(),x.size()*sizeof(x[0]));
  };
  if(a.size()!=b.size()) throw std::runtime_error("different number of distinct steps");
  for(size_t i=0;i<a.size();++i)
    if(!equal(a[i].rgba,b[i].rgba) || !equal(a[i].alpha_at,b[i].alpha_at) || a[i].entity!=b[i].entity)
      throw std::runtime_error("different display layer or opening ID");
}
// A return to an earlier picture is not a hold. A pick is never
// obtained from a picture key, even within one package.
void same_colour_new_ids(const char* file,int steps) {
  ir::Diagnostics diag;
  auto package=scene::OpenedScene::open_file(file,diag);
  Path path(package);
  auto original=path.describe(0,steps);
  scene::DescriptionBuilder b;
  b.view(*original->view);
  for(auto& step:original->overlay) {
    std::vector<scene::Draw2> draws;
    for(auto p:step->draws) {
      draws.push_back(*p);
      draws.back().entity+=10000;
    }
    b.overlay_step(std::move(draws),step->header);
  }
  auto renumbered=b.finish();
  auto expected=path.render(renumbered);
  auto a=path.key(original);
  if(a!=path.key(renumbered)) throw std::runtime_error("ids entered the colour key");
  Demand d{path,steps};
  d.consume(0);
  if(d.display().front().entity==expected.front().entity)
    throw std::runtime_error("renumber control has no witness");
  int before=path.counts.builds;
  d.serve(renumbered);
  check(expected,d.display());
  if(path.counts.builds!=before) throw std::runtime_error("repeated colour rebuilt strips");
}

void run(const char* file,int steps,bool shuffled) {
  ir::Diagnostics diag;
  auto package=scene::OpenedScene::open_file(file,diag);
  if(!package) throw std::runtime_error("package failed");
  Path oracle(scene::OpenedScene::open_file(file,diag)), probe(package);
  if(!oracle.package || package->duration()!=210) throw std::runtime_error("wrong source");
  Demand d{probe,steps};
  std::vector<int> order(package->duration());
  std::iota(order.begin(),order.end(),0);
  if(shuffled) {
    std::reverse(order.begin(),order.end());
    std::rotate(order.begin(),order.begin()+order.size()/2,order.end());
  }
  unsigned changes=0;
  ir::Hash start{};
  bool varied=false;
  for(auto f:order) {
    if(shuffled && f%37==0) {
      d.evict();
      package->empty_slots();
    }
    auto fresh=oracle.describe(f,steps);
    const auto prior=d.value;
    d.consume(f);
    if(d.value!=oracle.key(fresh)) throw std::runtime_error("wrong frame key at "+std::to_string(f));
    if(scene::to_snapshot(*fresh)!=scene::to_snapshot(*d.desc))
      throw std::runtime_error("wrong canonical values or identities");
    if(!shuffled) {
      if(!f) start=d.value;
      if(start!=d.value) varied=true;
      if(f==order.back() && (start!=d.value || !varied || package->holds_between(0,f,steps)))
        throw std::runtime_error("expected equal endpoints around motion, not a hold");
    }
    changes+=prior!=d.value;
    check(oracle.render(fresh),d.display());
  }
  auto& c=probe.counts;
  std::cout<<"steps="<<steps<<" reverse+evict="<<shuffled<<" positions="<<c.positions<<" changes="<<changes
           <<" probes="<<c.probes<<" described="<<c.descriptions<<" keyed="<<c.graph_keys<<" prepared="<<c.stacks
           <<" hits="<<d.hits<<" strips="<<c.builds<<"/"<<oracle.counts.builds<<" evictions="<<c.evictions<<std::endl;
  if((!shuffled && !d.hits) || changes<20 || c.positions!=int(order.size()) || c.descriptions>=c.positions/2 || c.builds>=oracle.counts.builds)
    throw std::runtime_error("did not skip work across the holds");
}

// Fresh process, no registry, scene or worker carried across openings.
// The second demand repeats a value on the same worker, not a cache lookup.
void cold(const char* file,int f,int steps) {
  using Clock=std::chrono::steady_clock;
  const auto ms=[](auto start,auto end){return std::chrono::duration<double,std::milli>(end-start).count();};
  ir::Diagnostics d;
  auto t0=Clock::now();
  auto package=scene::OpenedScene::open_file(file,d);
  auto opened=Clock::now();
  if(!package || f<0 || f>=package->duration()) throw std::runtime_error("invalid package or frame");
  graph::Registry r;
  graph::register_today_kinds(r);
  auto registry=r.freeze();
  scene::Worker worker(package);
  auto ready=Clock::now();
  auto describe=[&]{
    auto frame=worker.describe(f,steps,d);
    if(!frame) throw std::runtime_error("description failed");
    return frame;
  };
  auto key=[&](const auto& frame){
    auto g=graph::build_today(*frame,*registry);
    if(!g.graph) throw std::runtime_error(g.errors.front().to_string());
    return graph::frame_key(*g.graph);
  };
  auto frame=describe();
  auto described=Clock::now();
  auto value=key(frame);
  auto keyed=Clock::now();
  auto again=describe();
  auto described_again=Clock::now();
  auto next=key(again);
  auto end=Clock::now();
  if(scene::to_snapshot(*again)!=scene::to_snapshot(*frame)) throw std::runtime_error("unstable frame");
  const auto& st=package->stages();
  std::cout<<"{\"position\":"<<f<<",\"steps\":"<<steps
           <<",\"open\":"<<ms(t0,opened)<<",\"read\":"<<st.read_ms
           <<",\"verify\":"<<st.verify_ms<<",\"create\":"<<st.create_ms<<",\"analysis\":"<<st.analysis_ms
           <<",\"resident\":"<<st.resident_ms<<",\"records\":"<<st.records_ms
           <<",\"setup\":"<<ms(opened,ready)<<",\"describe\":"<<ms(ready,described)
           <<",\"graph\":"<<ms(described,keyed)<<",\"to_key\":"<<ms(t0,keyed)
           <<",\"repeat_describe\":"<<ms(keyed,described_again)<<",\"repeat_graph\":"<<ms(described_again,end)
           <<",\"key\":\""<<value.hex()<<"\",\"again_key\":\""<<next.hex()<<"\"}\n";
}
}
int main(int argc,char** argv) try {
  if(argc==5 && std::string_view(argv[1])=="--cold") {
    cold(argv[2],std::stoi(argv[3]),std::stoi(argv[4]));
    return 0;
  }
  if(argc!=2) return 2;
  for(int steps:{1,8}) same_colour_new_ids(argv[1],steps);
  for(int steps:{1,8}) for(bool shuffled:{false,true}) run(argv[1],steps,shuffled);
} catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
