// Private cold then same-exposure integer pans. One display snapshot
// request per arm/exposure, plus the true opening on MID. Self-check
// also realizes the reference. No camera motion.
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
#include "perf/c11/pq_incremental/n1/beam_patch.h"
#include "perf/pq_shot/beam_pan.h"
#include "pan_source.h"
#include "perf/pq_shot/beam_pages.h"

namespace palladion::eval {
std::vector<std::uint8_t> clock_slice(const SceneEvaluator&,std::span<const std::int64_t>);
}

namespace pan_trial {
using namespace palladion;
namespace t=render::tier0;
using Tick=std::int64_t;
using Bytes=std::vector<uint8_t>;
constexpr int A=200,N=2,K=8,W=1920,H=1080;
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

struct Key {
  Bytes data;
  explicit Key(std::string_view domain):data(domain.begin(),domain.end()) {}
  void hash(const ir::Hash& v) { data.insert(data.end(),v.bytes.begin(),v.bytes.end()); }
  void word(uint64_t v,unsigned n) {
    for (unsigned i=0;i<n;++i) data.push_back(uint8_t(v>>(8*i)));
  }
  ir::Hash finish() const { return ir::blake3(data); }
};

const schema::FrameSnapshot& root(const Bytes& b) {
  return *flatbuffers::GetRoot<schema::FrameSnapshot>(b.data());
}
t::PathResource lookup(const eval::SceneEvaluator& e,size_t& fetched) {
  return [&](const schema::Hash256& h){
    ir::Hash hash;
    std::memcpy(hash.bytes.data(),h.bytes()->data(),32);
    auto blob=e.resource(hash).value();
    fetched+=blob.size();
    return blob;
  };
}
struct Keys {
  Schedule clock;
  ir::Hash frame,display,first,opening,join;
};
Keys identify(const schema::FrameSnapshot& s,const ir::Hash& package,
              const Schedule& clock,bool mid,const Bytes& opening) {
  auto pose=[&](const auto& snap,int j,int count,Tick time){
    auto any=[](const auto* v){return v && v->size();};
    const auto* steps=snap.overlay()->steps();
    need(!any(snap.tier1()->draws()) && !any(snap.tier1()->cards()) &&
         steps && int(steps->size())==count,"wrong Screen step count");
    const auto& step=*steps->Get(j);
    need(any(step.draws()),"empty SDK pose");
    Key k("pq.pan.tap0.v1/1920x1080/Hybrid64/standard");
    k.hash(package); k.hash(ir::canonical_hash(*snap.view())); k.hash(ir::canonical_hash(*snap.tier1()));
    k.word(time,8); k.hash(ir::canonical_hash(step));
    for (const auto* d:*step.draws()) k.word(d->entity(),4);
    return k.finish();
  };
  Keys out{clock,ir::frame_key(s),{},{},{},{}};
  Key colour(mid ? "pq.pan.mid.v1/equal/ChangesOnly" : "pq.pan.left.v1/equal/ChangesOnly");
  for (int j=0;j<K;++j) {
    const auto k=pose(s,j,K,clock.ticks[j]);
    if (!j) out.first=k;
    colour.hash(k);
  }
  colour.hash(out.frame);
  out.display=colour.finish();
  out.opening=mid ? pose(root(opening),0,1,clock.opening) : out.first;
  Key join("pq.pan.exposure.v1/absolute-xy/80x80");
  join.hash(out.display); join.hash(out.opening);
  out.join=join.finish();
  return out;
}
} // namespace pan_trial
#include "pan_wire.h"
#include "pan_open.h"
#include "pan_audit.h"
#include "pan_store.h"

namespace pan_trial {
template<class Gate>
void frame(const eval::SceneEvaluator& e,const ir::Hash& package,int f,bool mid,bool retain,
           std::ofstream& out) {
  std::unique_ptr<Gate> display,opening;
  size_t fetched=0,snapshot=0;
  const auto keys=[&]{
    const Schedule schedule(e,f,mid);
    const auto data=mid ? eval::clock_slice(e,schedule.ticks) : regular(e,f,K);
    const auto tap=mid ? regular(e,f,1) : Bytes{};
    snapshot=data.size()+tap.size();
    const auto id=identify(root(data),package,schedule,mid,tap);
    display=std::make_unique<Gate>(root(data),lookup(e,fetched));
    if (mid) opening=std::make_unique<Gate>(root(tap),lookup(e,fetched));
    return id;
  }(); // no snapshot or source table retained
  need(fetched==display->work.fetch+(mid ? opening->work.fetch : 0),"resource ledger");
  const auto h=header(keys,mid);
  write(out,h);
  std::cout<<"panKeys frame="<<f<<" frame_key="<<keys.frame.hex()<<" first="<<keys.first.hex()
           <<" display="<<keys.display.hex()<<" opening="<<keys.opening.hex()<<" join="<<keys.join.hex()
           <<" snapshot_B="<<snapshot<<" resource_B="<<fetched<<" header_B="<<h.size()+4<<'\n';
  Plan plan;
  Receipt receipt{keys.join};
  std::array<std::unique_ptr<pn::Pose>,K> bank;
  for (auto& p:bank) p=std::make_unique<pn::Pose>(retain);
  std::unique_ptr<Direct> picks;
  if (mid) picks=std::make_unique<Direct>();
  size_t total=0;
  for (size_t i=0;i<path.size();++i) {
    const auto crop=path[i];
    auto q=plan.take(crop);
    need(q.xy.size()==counts[i] && q.virgin.size()==tiles[i],"request plan");
    total+=q.xy.size();
    const auto old=display->work;
    const auto before=mid ? opening->work : pq::roam::Work{};
    const auto tested=mid ? picks->tests : 0;
    std::vector<U> labels;
    size_t posting=0,submitted=0;
    std::vector<Block> delta(q.xy.size());
    if (!delta.empty()) {
      if (mid) {
        const auto fresh=opening->select(0,q.virgin);
        posting=bytes(fresh);
        labels=picks->pick(q,fresh);
      }
      std::array<int,side*side> index;
      index.fill(-1);
      for (size_t k=0;k<q.xy.size();++k) index[crop.index(q.xy[k].x,q.xy[k].y)]=int(k);
      for (int j=0;j<K;++j) {
        auto& pose=*bank[j];
        for (const auto& m:q.missing)
          need(pose.known(m.id)!=std::binary_search(q.virgin.begin(),q.virgin.end(),m.id),
               "sender and stock disagree on virgin tiles");
        const auto fresh=display->select(j,q.virgin);
        posting=std::max(posting,bytes(fresh));
        std::array<bool,side*side> seen{};
        pose.gather(q.missing,fresh,[&](int x,int y,const pqbeam::Record& r) {
          const int k=index[crop.index(x,y)];
          need(k>=0 && !seen[k],"resolved overlap or duplicate");
          seen[k]=true;
          delta[k][j]=r;
          ++submitted;
        });
        need(submitted==(j+1)*delta.size(),"short gather");
      }
    }
    const auto wire=encode(receipt,crop,delta,labels,mid);
    write(out,wire.bytes);
    size_t scratch=q.scratch()+posting+bytes(delta)+bytes(labels)+wire.peak;
    if (!delta.empty()) scratch+=side*side*(sizeof(int)+sizeof(bool));
    for (const auto& b:delta) for (const auto& rec:b) scratch+=bytes(rec.edges);
    size_t geometry=0;
    for (auto& p:bank) geometry+=p->bytes();
    size_t tmp,desc;
    size_t recipes=display->storage(tmp,desc);
    if (mid) recipes+=opening->storage(tmp,desc);
    const size_t direct=mid ? picks->report() : 0;
    const size_t base=sizeof(plan)+bytes(plan.paid)+sizeof(receipt)+sizeof(keys)+
                      sizeof(bank)+sizeof(picks)+sizeof(display)+sizeof(opening)+sizeof(h)+bytes(h);
    const auto& c=display->work;
    const auto o=mid ? opening->work : pq::roam::Work{};
    if (q.virgin.empty())
      need(c.scans==old.scans && c.expanded==old.expanded && o.scans==before.scans &&
           o.expanded==before.expanded,"revisited source");
    std::cout<<"panSend frame="<<f<<" seq="<<i<<" retain="<<retain
             <<" new_sites="<<delta.size()<<" hit_sites="<<side*side-delta.size()
             <<" new_tiles="<<q.virgin.size()<<" query_tiles="<<q.missing.size()
             <<" display_records="<<submitted<<" scans="<<c.scans-old.scans
             <<" posts="<<c.posts-old.posts<<" strokes="<<c.expanded-old.expanded
             <<" opening_labels="<<labels.size()<<" opening_scans="<<o.scans-before.scans
             <<" opening_posts="<<o.posts-before.posts<<" opening_strokes="<<o.expanded-before.expanded
             <<" opening_tests="<<(mid ? picks->tests-tested : 0)
             <<" wire_B="<<wire.bytes.size()+4<<" opening_B="<<wire.labels<<" display_B="<<wire.blocks
             <<" recipes_B="<<recipes<<" display_cache_B="<<geometry<<" direct_cache_B="<<direct
             <<" base_B="<<base<<" retained_B="<<base+recipes+geometry+direct
             <<" delta_staging_capacity_B="<<scratch<<std::endl;
  }
  need(total==9492 && plan.paid.size()==63,"exposure extent");
  display->report("display");
  if (mid) opening->report("opening");
  for (auto& p:bank) p->report();
}

void send(const eval::SceneEvaluator& e,const ir::Hash& pkg,const char* file,bool mid,bool retain,bool paged) {
  need(!std::filesystem::exists(file),"existing pan output");
  std::ofstream out(file,std::ios::binary);
  need(bool(out),"cannot create pan stream");
  for (int f=A;f<A+N;++f) {
    if (paged) frame<pq::roam::PagedGate>(e,pkg,f,mid,retain,out);
    else frame<pq::roam::Gate>(e,pkg,f,mid,retain,out);
  }
  out.close();
  need(bool(out),"close pan stream");
}
} // namespace pan_trial

int main(int argc,char** argv) try {
  using namespace pan_trial;
  if (argc>1 && std::string_view(argv[1])=="--store") {
    need(argc==8,"--store MID LEFT plus four exposure keys");
    need(ir::self_check(),"self-check required");
    pq::roam::pageControls();
    packed::audit(argv+2);
    return 0;
  }
  const auto paged=argc>1 && std::string_view(argv[1])=="--paged";
  const auto replay=argc>1 && std::string_view(argv[1])=="--replay";
  if (replay || paged) { --argc; ++argv; }
  const std::string_view mode=argc>1 ? argv[1] : "";
  const bool test=mode=="audit";
  need((test && !replay && !paged && argc==7) || ((mode=="MID" || mode=="LEFT") && argc==5),
       "[--replay|--paged] MID|LEFT package hash output OR audit package hash MID LEFT FRESH1");
  need(ir::self_check(),"self-check required");
  std::string error;
  auto data=ir::read_file(argv[2],error);
  need(data.has_value(),"package read");
  ir::Diagnostics diag;
  auto pkg=ir::parse_container(*data,ir::Verify::Full,diag);
  need(pkg && pkg->built() && pkg->package_hash.hex()==argv[3],"wrong package");
  auto e=eval::SceneEvaluator::create(*pkg,diag);
  need(e && e->duration()==360 && e->grid().num()==60*e->grid().den(),"wrong timeline");
  if (test) audit(*e,pkg->package_hash,argv+4);
  else send(*e,pkg->package_hash,argv[4],mode=="MID",!replay,paged);
  struct rusage ru{};
  need(!getrusage(RUSAGE_SELF,&ru),"usage");
  std::cout<<"panChild replay="<<replay<<" peak_KiB="<<ru.ru_maxrss<<"\nPASS pan "<<mode<<'\n';
  return 0;
} catch (const std::exception& e) {
  std::cerr<<"beam_pan: "<<e.what()<<'\n';
  return 1;
}
