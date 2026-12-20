// Private dense Screen clock. No camera, 3D, donor or reference input to send.
// One complete 128-step SDK frame at a time; all coordinates stay absolute.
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

namespace {
using namespace palladion;
namespace t=render::tier0;
namespace wire=pqbeam::time;
using pqbeam::Record;
using Tick=std::int64_t;
constexpr int A=200,N=2,S=128,K=8,W=1920,H=1080;
constexpr int X=918,Y=344,Width=16,Height=90,M=Width*Height;
constexpr Tick F=eval::kFlicksPerSecond/60;
static_assert(F==11760000 && F%S==0 && S%K==0);
static_assert(std::endian::native==std::endian::little && sizeof(pqbeam::Edge)==40);
void need(bool ok,const char* what) { if (!ok) throw std::runtime_error(what); }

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
  void report(int frame) const {
    need(hashes.size()==32*S,"incomplete slabs");
    std::cout<<"clockProof frame="<<frame<<" digest="<<ir::blake3(hashes).hex()<<'\n'
             <<"clockAudit hash_input_B="<<bytes+hashes.size()
             <<" scratch_B="<<slab.capacity()+hashes.capacity()<<'\n';
  }
};

void send(const eval::SceneEvaluator& e,const char* path,char** keys) {
  need(!std::filesystem::exists(path),"existing CLOCK");
  wire::Writer out(path);
  pqbeam::TimeHistory history;
  t::ThreadPool pool(1);
  t::StripBuilder builder(pool);
  t::StripBuffer stock;
  for (int f=0;f<N;++f) {
    const int frame=A+f;
    auto ticks=clock_for(e,frame,S);
    ir::Diagnostics diag;
    auto bytes=e.snapshot(frame,S,diag);
    need(bytes && !diag.has_errors() && !ir::validate_snapshot(*bytes,S).has_errors(),"128 snapshot");
    const auto& snap=*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes->data());
    auto key=ir::frame_key(snap).hex();
    need(key==keys[2*f] && ir::blake3(*bytes).hex()==keys[2*f+1],"128 snapshot vs reversed pld-ir keys");
    auto any=[](const auto* v){return v && v->size();};
    need(!any(snap.tier1()->draws()) && !any(snap.tier1()->cards()) &&
         snap.overlay()->steps() && snap.overlay()->steps()->size()==S,"not 128 real Screen steps");
    size_t fetch=0,draws=0,segments=0,commands=0,points=0;
    t::OverlayLists lists;
    t::overlay_lists(snap,W,H,[&](const schema::Hash256& h) {
      ir::Hash hash;
      std::memcpy(hash.bytes.data(),h.bytes()->data(),32);
      auto value=e.resource(hash).value();
      fetch+=value.size();
      return value;
    },t::kFlattenTolerance,lists);
    need(lists.steps.size()==S,"missing expanded steps");
    for (const auto& p:lists.paths) points+=p.points().size();
    Proof proof;
    for (int j=0;j<S;++j) {
      const auto& list=lists.steps[j];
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
    std::cout<<"clockFrame frame="<<frame<<" count="<<ticks.size()<<" first="<<ticks.front()
             <<" last="<<ticks.back()<<" end="<<e.grid().frame_start(frame+1)
             <<" key="<<key<<" snapshot_B="<<bytes->size()<<" resource_B="<<fetch
             <<" expanded_draws="<<draws<<" points="<<points<<" segments="<<segments
             <<" commands="<<commands<<'\n';
    proof.report(frame);
  }
  const auto n=out.finish();
  need(n && n==std::filesystem::file_size(path),"clock file size");
  history.report();
  std::cout<<"clockOutput bytes="<<n<<" records="<<N*S*M<<'\n';
}

bool same(const Record& a,const Record& b) {
  if (a.raw!=b.raw || a.owner!=b.owner || a.type!=b.type || a.edges.size()!=b.edges.size())
    return false;
  using Bits=std::array<uint64_t,5>;
  for (size_t i=0;i<a.edges.size();++i)
    if (std::bit_cast<Bits>(a.edges[i])!=std::bit_cast<Bits>(b.edges[i])) return false;
  return true;
}

void audit(const eval::SceneEvaluator& e,const char* path,const char* control) {
  int first=-1;
  const auto old=pqbeam::load(control,first);
  need(first==A && old.size()==180*90,"wrong reference");
  const wire::Reader src(path);
  size_t checked=0;
  for (int f=0;f<N;++f) {
    const auto ticks=clock_for(e,A+f,S);
    const auto coarse=clock_for(e,A+f,K);
    Proof proof;
    for (int j=0;j<S;++j) {
      need(src.tick(f,j)==ticks[j] && src.index(f,ticks[j])==j,"clock lookup");
      proof.add(ticks[j],[&](int i)->const Record&{return src.at(i,f,j);});
    }
    proof.report(A+f);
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
} // namespace

int main(int argc,char** argv) try {
  const bool produce=argc==9 && std::string_view(argv[1])=="send";
  need(produce || (argc==6 && std::string_view(argv[1])=="audit"),
       "send|audit package hash CLOCK [key snapshot key snapshot | FRESH1]");
  std::string error;
  auto bytes=palladion::ir::read_file(argv[2],error);
  if (!bytes) throw std::runtime_error(error);
  palladion::ir::Diagnostics diag;
  auto pkg=palladion::ir::parse_container(*bytes,palladion::ir::Verify::Full,diag);
  need(pkg && pkg->built() && pkg->package_hash.hex()==argv[3],"wrong package");
  auto e=palladion::eval::SceneEvaluator::create(*pkg,diag);
  need(e && e->duration()==360 && e->grid().num()==60*e->grid().den(),"wrong grid");
  if (produce) send(*e,argv[4],argv+5);
  else {
    audit(*e,argv[4],argv[5]);
    pqbeam::time::controls();
    pqbeam::clockControls();
  }
  struct rusage ru{};
  need(!getrusage(RUSAGE_SELF,&ru),"usage");
  std::cout<<"clockChild peak_KiB="<<ru.ru_maxrss<<"\nPASS clock "<<argv[1]<<'\n';
  return 0;
} catch (const std::exception& e) {
  std::cerr<<"beam_clock: "<<e.what()<<'\n';
  return 1;
}
