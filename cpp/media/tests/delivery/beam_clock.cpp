// Private dense Screen clock. No camera, 3D, donor or reference input to send.
// Realize bounded groups of the actual SDK ticks. No 128-step frame key.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/resource.h>
#include <type_traits>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/keys.h"
#include "palladion/ir/snapshot.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "geometry_local.h"
#include "perf/pq_shot/beam_clock.h"
#include "perf/c11/pq_incremental/n1/beam_time.h"
#ifdef PQ_STREAM_CLOCK
#include "palladion/ir/self_check.h"
#include "perf/pq_shot/beam_opening.h"
#include "perf/c11/pq_incremental/n1/beam_open_stream.h"
#include "perf/pq_shot/beam_panel.h"
#include "beam_cold.h"
#endif

namespace palladion::eval {
std::vector<std::uint8_t> clock_slice(const SceneEvaluator&,std::span<const std::int64_t>);
}

#ifdef PQ_STREAM_CLOCK
namespace room::refine {
void verifyPackets(const char* full,const char* centre,const char* side);
}
void streamPlayback(const char* centres,const char* sides,const std::function<void(bool)>& emit);
#endif

namespace {
using namespace palladion;
namespace t=render::tier0;
namespace wire=pqbeam::time;
using pqbeam::Record;
using Tick=std::int64_t;
constexpr int A=200,N=2,K=8,W=1920,H=1080;
#if defined(PQ_CLOCK_48) || defined(PQ_STREAM_CLOCK)
constexpr int S=48;
using ClockReader=wire::Reader48;
#else
constexpr int S=128;
using ClockReader=wire::Reader;
#endif
constexpr int Batch=16;
static_assert(S%Batch==0);
#ifndef PQ_STREAM_CLOCK
constexpr int X=918,Y=344;
#endif
constexpr int Width=16,Height=90,M=Width*Height;
constexpr Tick F=eval::kFlicksPerSecond/60;
static_assert(F==11760000 && F%S==0 && S%K==0);
static_assert(std::endian::native==std::endian::little && sizeof(pqbeam::Edge)==40);
void need(bool ok,const char* what) { if (!ok) throw std::runtime_error(what); }

#ifdef PQ_STREAM_CLOCK
template<int Count> constexpr int slot(int j) {
  static_assert(Count==K || Count==2*K);
  if constexpr (Count==K) return 6*j+3;
  else return 6*(j/2)+(j%2 ? 5 : 1);
}

// Synchronous callback. An exception while writing leaves the packet
// unsealed. Invalid calls are terminal even if playback catches them.
class Delivery {
  enum Stage { Fresh, InCentres, Preview, InSides, Done, Failed } stage=Fresh;
  void expect(bool ok) {
    if (!ok) {
      stage=Failed;
      throw std::logic_error("expected centres then sides once each");
    }
  }
 public:
  void begin(bool sides) {
    expect(stage==(sides ? Preview : Fresh));
    stage=sides ? InSides : InCentres;
  }
  void seal() {
    expect(stage==InCentres || stage==InSides);
    stage=stage==InCentres ? Preview : Done;
  }
  void complete() { expect(stage==Done); }
};

// Check against the independently ordered odd positions in CLOCK48:
// each consecutive triple is left side, centre, right side.
static_assert([] {
  for (int j=0;j<K;++j) {
    if (slot<2*K>(2*j)!=2*(3*j)+1 || slot<K>(j)!=2*(3*j+1)+1 ||
        slot<2*K>(2*j+1)!=2*(3*j+2)+1) return false;
  }
  return 3*K==S/2;
}());

void orderControls() {
  auto rejects=[](auto attempt) {
    Delivery order;
    try { attempt(order); } catch (const std::logic_error&) { return; }
    throw std::runtime_error("invalid stream sequence accepted");
  };
  rejects([](Delivery& d){d.begin(true);});
  rejects([](Delivery& d){d.begin(false); d.begin(true);});
  rejects([](Delivery& d){d.begin(false); d.seal(); d.begin(false);});
  rejects([](Delivery& d){d.begin(false); d.seal(); d.complete();});
  rejects([](Delivery& d){d.begin(false); d.seal(); d.begin(true); d.seal(); d.begin(true);});
  std::cout<<"clockStreamControls partition=1 order=1 reentry=1 duplicate=1 missing=1\n";
}
#endif

std::vector<Tick> clock_for(const eval::SceneEvaluator& e,int frame,int n) {
  auto ticks=e.step_times(frame,n);
  const auto a=e.grid().frame_start(frame),b=e.grid().frame_start(frame+1);
  need(ticks.size()==size_t(n) && a==frame*F && b-a==F,"SDK frame endpoints");
  // Check, do not synthesize, the SDK clock. These are absolute int64
  // ticks (even the first one is beyond signed 32-bit range).
  for (int k=0;k<n;++k)
    need(ticks[k]==a+Tick(k)*(b-a)/n && ticks[k]<b,"SDK left edge");
  return ticks;
}

// Audit-only commitment per exposure over ordered slabs. Hash no
// object padding, vector capacities or addresses. Signed zeros matter.
struct Proof {
  std::vector<uint8_t> slab,hashes;
  size_t bytes=0;
  void append(const void* p,size_t n) {
    auto b=static_cast<const uint8_t*>(p);
    slab.insert(slab.end(),b,b+n);
  }
  template<class At> void add(Tick tick,At at) {
    slab.clear();
    append(&tick,sizeof(tick));
    for (int i=0;i<M;++i) {
      const Record& r=at(i);
      const auto tag=uint8_t(r.type);
      const auto n=uint64_t(r.edges.size());
      append(r.raw.data(),16);
      append(&r.owner,4);
      append(&tag,1);
      append(&n,8);
      if (n) append(r.edges.data(),n*sizeof(pqbeam::Edge));
    }
    auto hash=ir::blake3(slab);
    hashes.insert(hashes.end(),hash.bytes.begin(),hash.bytes.end());
    bytes+=slab.size();
  }
  void report(int frame,int count=S) const {
    need(hashes.size()==32*size_t(count),"incomplete slabs");
    std::cout<<"clockProof frame="<<frame<<" digest="<<ir::blake3(hashes).hex()<<'\n'
             <<"clockAudit hash_input_B="<<bytes+hashes.size()
             <<" scratch_B="<<slab.capacity()+hashes.capacity()<<'\n';
  }
};

// Independent of partition and FlatBuffer layout. Bind each step's
// canonical draws plus the entity words omitted from semantic keys.
template<int Count> struct Steps {
  std::array<ir::Hash,Count> values{};
  ir::Hash view{},tier{};
  size_t groups=0,bytes=0,max_bytes=0,draws=0;
  const schema::FrameSnapshot& accept(const std::vector<uint8_t>& data,
                                     std::span<const Tick> ticks,int start,int stride) {
    const auto& snap=*flatbuffers::GetRoot<schema::FrameSnapshot>(data.data());
    auto any=[](const auto* v){return v && v->size();};
    need(!any(snap.tier1()->draws()) && !any(snap.tier1()->cards()) &&
         snap.overlay()->steps() && snap.overlay()->steps()->size()==ticks.size(),
         "not a moving Screen slice");
    auto v=ir::canonical_hash(*snap.view()),t1=ir::canonical_hash(*snap.tier1());
    if (!groups) { view=v; tier=t1; }
    need(v==view && t1==tier,"changing view or Tier 1");
    for (size_t k=0;k<ticks.size();++k) {
      const auto& step=*snap.overlay()->steps()->Get(k);
      need(any(step.draws()),"empty step");
      auto& value=values.at(start+stride*k);
      need(value.is_zero(),"duplicate step");
      const auto hash=ir::canonical_hash(step);
      std::vector<uint8_t> words(40+4*size_t(step.draws()->size()));
      std::memcpy(words.data(),&ticks[k],8);
      std::memcpy(words.data()+8,hash.bytes.data(),32);
      size_t p=40;
      for (const auto* d:*step.draws()) {
        const uint32_t entity=d->entity();
        std::memcpy(words.data()+p,&entity,4);
        p+=4;
      }
      value=ir::blake3(words);
      draws+=step.draws()->size();
    }
    ++groups;
    bytes+=data.size();
    max_bytes=std::max(max_bytes,data.size());
    return snap;
  }
  void report(int frame,int batch) const {
    need(groups*batch==Count,"incomplete groups");
    std::vector<uint8_t> chain;
    auto push=[&](const ir::Hash& hash) {
      need(!hash.is_zero(),"missing step hash");
      chain.insert(chain.end(),hash.bytes.begin(),hash.bytes.end());
    };
    push(view); push(tier);
    for (const auto& v:values) push(v);
    std::cout<<"clockSteps frame="<<frame<<" digest="<<ir::blake3(chain).hex()<<'\n'
             <<"clockSlices frame="<<frame<<" groups="<<groups<<" poses_per_group="<<batch
             <<" self_checked="<<groups<<" draws="<<draws<<" total_B="<<bytes
             <<" largest_B="<<max_bytes<<'\n';
  }
};

template<int Count,int Group>
size_t send(const eval::SceneEvaluator& e,const char* path,auto schedule,auto bind) {
  static_assert(Count%Group==0 && (Group==8 || Group==16));
  need(!std::filesystem::exists(path),"existing CLOCK");
  wire::ClockWriter<Count> out(path);
  pqbeam::TimeHistory history;
  t::ThreadPool pool(1);
  t::StripBuilder builder(pool);
  t::StripBuffer stock;
  for (int f=0;f<N;++f) {
    const int frame=A+f;
    const auto ticks=schedule(frame);
    need(ticks.size()==Count,"wrong packet schedule");
    size_t fetch=0,draws=0,segments=0,commands=0,points=0;
    auto resource=[&](const schema::Hash256& h) {
      ir::Hash hash;
      std::memcpy(hash.bytes.data(),h.bytes()->data(),32);
      auto value=e.resource(hash).value();
      fetch+=value.size();
      return value;
    };
    Proof proof;
    Steps<Count> steps;
    for (int start=0;start<Count;start+=Group) {
      const auto group=std::span<const Tick>(ticks).subspan(start,Group);
      auto bytes=eval::clock_slice(e,group);
      const auto& snap=steps.accept(bytes,group,start,1);
      bind(f,steps.view,steps.tier);
      t::OverlayLists lists;
      t::overlay_lists(snap,W,H,resource,t::kFlattenTolerance,lists);
      need(lists.steps.size()==Group,"missing expanded steps");
      for (const auto& p:lists.paths) points+=p.points().size();
      for (int k=0;k<Group;++k) {
        const int j=start+k;
        const auto& list=lists.steps[k];
        need(!list.draws.empty() && list.width==W && list.height==H,"display list");
        builder.build(list,{},stock);
        need(stock.width==W && stock.height==H && stock.mode==t::Mode::Hybrid64 &&
             !stock.stats.gap_violations,"stock mode or gap");
        draws+=list.draws.size();
        segments+=stock.stats.segments;
        commands+=stock.commands.size()/2;
        const auto rows=history.gather(list,stock);
        need(rows.size()==M,"wrong slab");
        proof.add(ticks[j],[&](int i)->const Record&{return rows[i];});
        out.add(f,j,ticks[j],rows);
      }
    }
    steps.report(frame,Group);
    std::cout<<"clockFrame frame="<<frame<<" count="<<ticks.size()<<" first="<<ticks.front()
             <<" last="<<ticks.back()<<" end="<<e.grid().frame_start(frame+1)
             <<" resource_B="<<fetch
             <<" expanded_draws="<<draws<<" points="<<points<<" segments="<<segments
             <<" commands="<<commands<<'\n';
    proof.report(frame,Count);
  }
  const auto n=out.finish();
  need(n && n==std::filesystem::file_size(path),"clock file size");
  history.report();
  std::cout<<"clockOutput bytes="<<n<<" records="<<N*Count*M<<'\n';
  return n;
}

#ifdef PQ_STREAM_CLOCK
void stream(const eval::SceneEvaluator& e,const char* centres,const char* sides) {
  namespace fs=std::filesystem;
  auto absent=[](const char* path) {
    need(fs::symlink_status(path).type()==fs::file_type::not_found,"occupied stream output");
  };
  auto target=[&](const char* name) {
    const auto p=fs::absolute(name);
    need(p.has_filename() && fs::is_directory(p.parent_path()),"invalid stream output");
    absent(name);
    return fs::canonical(p.parent_path())/p.filename();
  };
  need(target(centres)!=target(sides),"aliased stream outputs");

  // SDK timestamps only. No snapshot, drawing or complementary packet
  // is prepared before the corresponding playback request.
  std::array<std::vector<Tick>,N> grid;
  for (int f=0;f<N;++f) grid[f]=clock_for(e,A+f,S);
  std::array<ir::Hash,N> views{},tiers{};
  auto produce=[&]<int Count>(const char* path) {
    constexpr bool pilot=Count==K;
    auto schedule=[&](int frame) {
      std::array<Tick,Count> ticks;
      for (int j=0;j<Count;++j) ticks[j]=grid.at(frame-A).at(slot<Count>(j));
      return ticks;
    };
    auto bind=[&](int f,const ir::Hash& view,const ir::Hash& tier) {
      if constexpr (pilot) { views[f]=view; tiers[f]=tier; }
      else need(views[f]==view && tiers[f]==tier,"changed view or Tier 1 across stream");
    };
    std::cout<<"clockStreamBegin packet="<<(pilot?"centres":"sides")
             <<" frames="<<N<<" poses_per_frame="<<Count<<std::endl;
    // One actual, self-checked SDK group per frame per packet.
    return send<Count,Count>(e,path,schedule,bind);
  };

  Delivery order;
  size_t centreBytes=0,sideBytes=0;
  auto present=[](const char* path,size_t bytes) {
    need(fs::symlink_status(path).type()==fs::file_type::regular && bytes && fs::file_size(path)==bytes,
         "absent stream output or wrong size");
  };
  streamPlayback(centres,sides,[&](bool extra) {
    order.begin(extra);
    absent(sides);
    if (!extra) {
      absent(centres);
      centreBytes=produce.template operator()<K>(centres);
      present(centres,centreBytes);
      absent(sides);
    } else {
      present(centres,centreBytes);
      sideBytes=produce.template operator()<2*K>(sides);
      present(sides,sideBytes);
    }
    order.seal();
    std::cout<<"clockStreamSealed packet="<<(extra?"sides":"centres")
             <<" bytes="<<(extra?sideBytes:centreBytes)<<" records="<<N*M*(extra?2*K:K)<<std::endl;
  });
  order.complete();
  present(centres,centreBytes);
  present(sides,sideBytes);
  orderControls();
  std::cout<<"clockStreamTotal groups="<<2*N<<" poses="<<N*3*K<<" records="<<N*3*K*M
           <<" centres_B="<<centreBytes<<" sides_B="<<sideBytes
           <<" grid_capacity_B="<<(grid[0].capacity()+grid[1].capacity())*sizeof(Tick)
           <<" section_hashes_B="<<sizeof(views)+sizeof(tiers)<<'\n';
}
#else
bool same(const Record& a,const Record& b) {
  if (a.raw!=b.raw || a.owner!=b.owner || a.type!=b.type || a.edges.size()!=b.edges.size())
    return false;
  using Bits=std::array<uint64_t,5>;
  for (size_t i=0;i<a.edges.size();++i)
    if (std::bit_cast<Bits>(a.edges[i])!=std::bit_cast<Bits>(b.edges[i])) return false;
  return true;
}

void audit(const eval::SceneEvaluator& e,const char* path,const char* control,char** coarse_keys) {
  int first=-1;
  const auto old=pqbeam::load(control,first);
  need(first==A && old.size()==180*90,"wrong reference");
  const ClockReader src(path);
  size_t checked=0;
  for (int f=0;f<N;++f) {
    const auto ticks=clock_for(e,A+f,S);
    const auto coarse=clock_for(e,A+f,K);
    // Repartition without rendering, in a fresh process. Phase 0
    // contains exactly the prior eight left edges and must reproduce
    // their ordinary SDK frame key, not a putative dense key.
    Steps<S> steps;
    constexpr int stride=S/K;
    for (int phase=stride-1;phase>=0;--phase) {
      std::array<Tick,K> group;
      for (int k=0;k<K;++k) group[k]=ticks[phase+stride*k];
      auto bytes=eval::clock_slice(e,group);
      const auto& snap=steps.accept(bytes,group,phase,stride);
      if (!phase)
        need(std::equal(group.begin(),group.end(),coarse.begin()) &&
             ir::frame_key(snap).hex()==coarse_keys[f],"phase zero vs SDK 8-left");
    }
    steps.report(A+f,K);
    Proof proof;
    for (int j=0;j<S;++j) {
      need(src.tick(f,j)==ticks[j] && src.index(f,ticks[j])==j,"clock lookup");
      proof.add(ticks[j],[&](int i)->const Record&{return src.at(i,f,j);});
    }
    proof.report(A+f);
#ifdef PQ_CLOCK_48
    // All odd positions are 24mid. Independently locate the eight
    // pilot midpoints using the SDK's 16-left clock. Neither this check
    // nor playback needs an interpolated sample or another realization.
    const auto pilotGrid=clock_for(e,A+f,2*K);
    need(src.tick(f,0)==e.grid().frame_start(A+f),"nested opening");
    for (int k=0;k<K;++k) {
      const int j=src.index(f,pilotGrid[2*k+1]);
      need(j==2*(3*k+1)+1 && src.tick(f,j)==pilotGrid[2*k+1],"nested 8mid in 24mid");
    }
    std::cout<<"clockNested frame="<<A+f<<" opening="<<src.tick(f,0)
             <<" pilot="<<K<<" final="<<S/2<<" complement="<<S/2-K<<'\n';
#endif
    for (int k=0;k<K;++k) {
      const int j=src.index(f,coarse[k]);
      need(j==k*(S/K) && src.tick(f,j)==coarse[k],"8-left tick missing");
      for (int i=0;i<M;++i) {
        const int x=X+i/Height,y=Y+i%Height;
        const auto& site=old.at((x-896)*90+y-344);
        need(site.x==x && site.y==y,"wrong FRESH1 coordinates");
        if (!same(site.steps[f*K+k],src.at(i,f,j))) {
          std::cerr<<"clockMismatch frame="<<A+f<<" tick="<<coarse[k]<<" x="<<x<<" y="<<y<<'\n';
          throw std::runtime_error("8-left Screen disagreement");
        }
        ++checked;
      }
    }
  }
  need(checked==N*K*M,"missing reference records");
  std::cout<<"clockMatch ticks="<<N*S<<" records="<<N*S*M<<" coarse_ticks="<<N*K
           <<" coarse_records="<<checked<<" mismatches=0 reader_B="<<src.bytes()<<'\n';
}
#endif
} // namespace

int main(int argc,char** argv) try {
#ifdef PQ_STREAM_CLOCK
  if(argc==5 && std::string_view(argv[1])=="check-split"){
    // Only in the post-seal process: challenge the producer's cold
    // rejection, class contacts and label-only query against stock.
    palladion::pq::cold::controls();
    pqbeam::panelControls();
    pqbeam::openingControls();
    room::refine::verifyPackets(argv[2],argv[3],argv[4]);
    return 0;
  }
  need(argc==6 && std::string_view(argv[1])=="stream","stream package hash CENTRES SIDES");
#else
  const bool produce=argc==5 && std::string_view(argv[1])=="send";
  need(produce || (argc==8 && std::string_view(argv[1])=="audit"),
       "send|audit package hash CLOCK [FRESH1 coarse_key200 coarse_key201]");
#endif
  std::string error;
  auto bytes=palladion::ir::read_file(argv[2],error);
  if (!bytes) throw std::runtime_error(error);
  palladion::ir::Diagnostics diag;
  auto pkg=palladion::ir::parse_container(*bytes,palladion::ir::Verify::Full,diag);
  need(pkg && pkg->built() && pkg->package_hash.hex()==argv[3],"wrong package");
  auto e=palladion::eval::SceneEvaluator::create(*pkg,diag);
  need(e && e->duration()==360 && e->grid().num()==60*e->grid().den(),"wrong grid");
#ifdef PQ_STREAM_CLOCK
  stream(*e,argv[4],argv[5]);
#else
  if (produce) send<S,Batch>(*e,argv[4],[&](int frame){return clock_for(*e,frame,S);},
                            [](int,const auto&,const auto&){});
  else {
    audit(*e,argv[4],argv[5],argv+6);
#ifdef PQ_CLOCK_48
    pqbeam::time::controls48();
#else
    pqbeam::time::controls();
#endif
    pqbeam::clockControls();
  }
#endif
  struct rusage ru{};
  need(!getrusage(RUSAGE_SELF,&ru),"usage");
  std::cout<<"clockChild peak_KiB="<<ru.ru_maxrss<<"\nPASS clock "<<argv[1]<<'\n';
  return 0;
} catch (const std::exception& e) {
  std::cerr<<"beam_clock: "<<e.what()<<'\n';
  return 1;
}
