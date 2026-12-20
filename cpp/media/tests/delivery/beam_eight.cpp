// Private eight-pose producer. MID and LEFT run in separate processes;
// opening is a point label, never a ninth display contribution.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/resource.h>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/keys.h"
#include "palladion/ir/self_check.h"
#include "palladion/ir/snapshot.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "geometry_local.h"
#include "perf/pq_shot/beam_clock.h"
#include "perf/pq_shot/beam_opening.h"
#include "perf/c11/pq_incremental/n1/beam_eight.h"
#include "perf/pq_shot/beam_panel.h"
#include "beam_cold.h"

namespace palladion::eval {
std::vector<std::uint8_t> clock_slice(const SceneEvaluator&,std::span<const std::int64_t>);
}

namespace {
using namespace palladion;
namespace t=render::tier0;
namespace wire=pqbeam::eight;
using Tick=std::int64_t;
using Bytes=std::vector<uint8_t>;
constexpr int A=200,N=2,K=8,W=1920,H=1080,M=16*90;
constexpr Tick F=eval::kFlicksPerSecond/60;
static_assert(F==11760000 && F%(2*K)==0 && std::endian::native==std::endian::little);
void need(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }

struct Schedule {
  Tick opening;
  std::array<Tick,K> ticks;
  Schedule(const eval::SceneEvaluator& e,int frame,bool mid) {
    opening=e.grid().frame_start(frame);
    need(opening==frame*F && e.grid().frame_start(frame+1)==opening+F,"frame boundaries");
    // Timestamp arithmetic only: there is no evaluation at the discarded ticks.
    const auto grid=e.step_times(frame,mid ? 2*K : K);
    need(grid.size()==(mid ? 2*K : K) && grid.front()==opening,"clock extent");
    for (int j=0;j<K;++j) {
      ticks[j]=grid[mid ? 2*j+1 : j];
      need(ticks[j]==opening+(2*j+int(mid))*(F/(2*K)),"display phase");
    }
  }
};

Bytes regular(const eval::SceneEvaluator& e,int frame,int poses) {
  ir::Diagnostics diag;
  auto data=e.snapshot(frame,poses,diag);
  need(data && !diag.has_errors(),"SDK snapshot");
  return std::move(*data);
}

struct Bill {
  pq::cold::Cost cold;
  size_t poses=0,snapshots=0,fetch=0,draws=0,strokes=0,paths=0,points=0,expanded=0,entities=0;
  void report(const char* role) const {
    std::cout<<"eightBatch role="<<role<<" poses="<<poses<<" snapshot_B="<<snapshots
             <<" resource_B="<<fetch<<" expanded_draws="<<draws<<" strokes="<<strokes
             <<" paths="<<paths<<" points="<<points<<" expanded_B="<<expanded
             <<" key_entity_B="<<entities*4<<'\n';
  }
};

// Private domain keys, not production render keys. Keep the ordered owner
// words even if a future schema excludes them from canonical step identity.
struct Key {
  Bytes data;
  explicit Key(std::string_view domain):data(domain.begin(),domain.end()) {}
  void hash(const ir::Hash& v) { data.insert(data.end(),v.bytes.begin(),v.bytes.end()); }
  void word(uint64_t v,unsigned n) {
    for (unsigned i=0;i<n;++i) data.push_back(uint8_t(v>>(8*i)));
  }
  ir::Hash finish() const { return ir::blake3(data); }
};
struct Batch {
  t::OverlayLists lists;
  ir::Hash first,display,frame_key;
  Batch(const eval::SceneEvaluator& e,const ir::Hash& package,const Bytes& data,
        std::span<const Tick> ticks,bool mid,Bill& b,bool panel) {
    const auto& s=*flatbuffers::GetRoot<schema::FrameSnapshot>(data.data());
    auto any=[](const auto* v){return v && v->size();};
    need(!any(s.tier1()->draws()) && !any(s.tier1()->cards()) &&
         s.overlay()->steps() && s.overlay()->steps()->size()==ticks.size(),"not moving Screen");
    const auto view=ir::canonical_hash(*s.view()),tier=ir::canonical_hash(*s.tier1());
    Key colour(mid ? "pq.mid8.v1/equal/ChangesOnly" : "pq.left8.v1/equal/ChangesOnly");
    for (size_t j=0;j<ticks.size();++j) {
      const auto& step=*s.overlay()->steps()->Get(j);
      need(any(step.draws()),"empty display list");
      Key pose("pq.tap0.v1/1920x1080/918:934,344:434/xy/Hybrid64/standard");
      pose.hash(package);
      pose.hash(view);
      pose.hash(tier);
      pose.word(ticks[j],8);
      pose.hash(ir::canonical_hash(step));
      for (const auto* d:*step.draws()) {
        pose.word(d->entity(),4);
        ++b.entities;
        b.strokes+=d->stroke()!=nullptr;
      }
      const auto key=pose.finish();
      if (!j) first=key;
      if (ticks.size()==K) colour.hash(key);
    }
    if (ticks.size()==K) {
      // Equal weights, stock raw and point words, direct ChangesOnly edges.
      frame_key=ir::frame_key(ir::SectionHashes{view,tier,ir::canonical_hash(*s.overlay())});
      colour.hash(frame_key);
      display=colour.finish();
    }
    t::PathResource fetch=[&](const schema::Hash256& h) {
      ir::Hash hash;
      std::memcpy(hash.bytes.data(),h.bytes()->data(),32);
      auto value=e.resource(hash).value();
      b.fetch+=value.size();
      return value;
    };
    // The keys and original step counts above are intentionally unchanged.
    if (panel) pq::cold::Gate(b.cold).gather(s,fetch,lists);
    else t::overlay_lists(s,W,H,fetch,t::kFlattenTolerance,lists);
    need(lists.steps.size()==ticks.size(),"expanded pose count");
    b.poses+=ticks.size();
    b.snapshots+=data.size();
    b.paths+=lists.paths.size();
    for (const auto& path:lists.paths) {
      b.points+=path.points().size();
      b.expanded+=path.points().size()*sizeof(curve::Point)+path.verbs().size()*sizeof(curve::Verb);
    }
    for (const auto& list:lists.steps) {
      b.draws+=list.draws.size();
      b.expanded+=list.draws.size()*sizeof(t::Draw);
    }
  }
};

struct Dense {
  pqbeam::TimeHistory history;
  t::ThreadPool pool{1};
  t::StripBuilder builder{pool};
  t::StripBuffer stock;
  std::span<const pqbeam::Record> gather(const t::DisplayList& list) {
    builder.build(list,{},stock);
    need(stock.width==W && stock.height==H && stock.mode==t::Mode::Hybrid64 &&
         !stock.stats.gap_violations,"stock mode or gap");
    return history.gather(list,stock);
  }
};

void send(const eval::SceneEvaluator& e,const ir::Hash& package,const char* path,bool mid,bool panel) {
  need(!std::filesystem::exists(path),"existing packet");
  wire::Writer out(path,mid);
  Bill opening,display;
  std::unique_ptr<pqbeam::OpeningLabels> picks;
  if (mid) picks=std::make_unique<pqbeam::OpeningLabels>();
  std::unique_ptr<Dense> dense;
  std::unique_ptr<pqbeam::PanelHistory> local;
  if (panel) local=std::make_unique<pqbeam::PanelHistory>();
  else dense=std::make_unique<Dense>();
  for (int f=0;f<N;++f) {
    const int frame=A+f;
    const Schedule s(e,frame,mid);
    ir::Hash open_key;
    if (mid) {
      // Pay for the one real opening evaluation and stroke expansion.
      // No opening colours, edge fans, stock strips or midpoint proxies.
      Batch tap(e,package,regular(e,frame,1),std::span<const Tick>(&s.opening,1),false,opening,panel);
      const auto labels=picks->gather(tap.lists.steps.front());
      need(labels.size()==M,"opening extent");
      out.open(f,s.opening,labels);
      open_key=tap.first;
    }
    Batch batch(e,package,mid ? eval::clock_slice(e,s.ticks) : regular(e,frame,K),
                s.ticks,mid,display,panel);
    if (!mid) open_key=batch.first;
    for (int j=0;j<K;++j) {
      const auto& list=batch.lists.steps[j];
      const auto rows=panel ? local->gather(list) : dense->gather(list);
      need(rows.size()==M,"display extent");
      out.add(f,j,s.ticks[j],rows);
    }
    std::cout<<"eightKeys frame="<<frame<<" frame_key="<<batch.frame_key.hex()
             <<" display="<<batch.display.hex()<<" first="<<batch.first.hex()
             <<" opening="<<open_key.hex()<<" open_tick="<<s.opening
             <<" first_tick="<<s.ticks.front()<<" last_tick="<<s.ticks.back()<<'\n';
  }
  need(display.poses==N*K && opening.poses==(mid ? N : 0),"unexpected evaluation count");
  const auto n=out.finish();
  need(n && n==std::filesystem::file_size(path),"packet length");
  display.report("display");
  opening.report("opening");
  if (panel) {
    for (const auto* b:{&display,&opening})
      need(b->cold.inputs==b->entities && b->cold.expanded+b->cold.skip_stroke==b->strokes &&
           b->cold.selected==b->draws,"unbilled panel selection");
    display.cold.report("display");
    opening.cold.report("opening");
    local->report();
  } else dense->history.report();
  if (picks) picks->report();
}

bool same(const pqbeam::Record& a,const pqbeam::Record& b) {
  if (a.raw!=b.raw || a.owner!=b.owner || a.type!=b.type || a.edges.size()!=b.edges.size())
    return false;
  using Bits=std::array<uint64_t,5>;
  for (size_t i=0;i<a.edges.size();++i)
    if (std::bit_cast<Bits>(a.edges[i])!=std::bit_cast<Bits>(b.edges[i])) return false;
  return true;
}

void audit(const eval::SceneEvaluator& e,char** paths) {
  const wire::Reader mid(paths[0]),left(paths[1]);
  need(mid.midpoint() && !left.midpoint(),"wrong packet order");
  int first=-1;
  const auto ref=pqbeam::load(paths[2],first);
  need(first==A && ref.size()==180*90,"wrong dense control");
  size_t changed=0,wrong=0,miss=0,spurious=0;
  for (int f=0;f<N;++f) {
    const Schedule m(e,A+f,true),l(e,A+f,false);
    need(mid.opening(f)==l.opening && left.opening(f)==l.opening,"wrong opening clock");
    for (int j=0;j<K;++j)
      need(mid.tick(f,j)==m.ticks[j] && mid.index(f,m.ticks[j])==j &&
           left.tick(f,j)==l.ticks[j] && left.index(f,l.ticks[j])==j,"wrong display clock");
    for (int i=0;i<M;++i) {
      const int x=918+i/90,y=344+i%90;
      const auto& site=ref.at((x-896)*90+y-344);
      need(site.x==x && site.y==y,"wrong dense coordinates");
      for (int j=0;j<K;++j) {
        need(same(left.at(i,f,j),site.steps[f*K+j]),"left fields vs dense");
        changed+=!same(left.at(i,f,j),mid.at(i,f,j));
      }
      const auto owner=site.steps[f*K].owner,proxy=mid.at(i,f,0).owner;
      if (left.label(i,f)!=owner || mid.label(i,f)!=owner) {
        std::cerr<<"eightMismatch frame="<<A+f<<" x="<<x<<" y="<<y<<" ref="<<owner
                 <<" left="<<left.label(i,f)<<" mid="<<mid.label(i,f)<<'\n';
        throw std::runtime_error("opening mismatch");
      }
      wrong+=proxy!=owner;
      miss+=owner && !proxy;
      spurious+=!owner && proxy;
    }
  }
  std::cout<<"eightMatch left_records="<<N*K*M<<" changed_records="<<changed
           <<" openings="<<N*M<<" mismatches=0 first_mid_wrong="<<wrong
           <<" lost_screen="<<miss<<" extra_screen="<<spurious
           <<" mid_decoded_B="<<mid.bytes()<<" left_decoded_B="<<left.bytes()<<'\n';
}

} // namespace

int main(int argc,char** argv) try {
  const bool panel=argc>1 && std::string_view(argv[1])=="--panel";
  if (panel) { --argc; ++argv; }
  const std::string_view mode=argc>1 ? argv[1] : "";
  const bool test=mode=="audit";
  need((test && argc==7) || ((mode=="MID" || mode=="LEFT") && argc==5),
       "MID|LEFT package hash output OR audit package hash MID LEFT FRESH1");
  need(palladion::ir::self_check(),"self-check required");
  std::string error;
  auto bytes=palladion::ir::read_file(argv[2],error);
  if (!bytes) throw std::runtime_error(error);
  palladion::ir::Diagnostics diag;
  auto pkg=palladion::ir::parse_container(*bytes,palladion::ir::Verify::Full,diag);
  need(pkg && pkg->built() && pkg->package_hash.hex()==argv[3],"wrong package");
  auto e=palladion::eval::SceneEvaluator::create(*pkg,diag);
  need(e && e->duration()==360 && e->grid().num()==60*e->grid().den(),"wrong grid");
  if (test) {
    audit(*e,argv+4);
    pqbeam::eight::controls();
    pqbeam::openingControls();
    if (panel) {
      palladion::pq::cold::controls();
      pqbeam::panelControls();
      std::cout<<"PASS coldControls\n";
    }
  } else send(*e,pkg->package_hash,argv[4],mode=="MID",panel);
  struct rusage ru{};
  need(!getrusage(RUSAGE_SELF,&ru),"usage");
  std::cout<<"eightChild peak_KiB="<<ru.ru_maxrss<<"\nPASS eight "<<mode<<'\n';
  return 0;
} catch (const std::exception& e) {
  std::cerr<<"beam_eight: "<<e.what()<<'\n';
  return 1;
}
