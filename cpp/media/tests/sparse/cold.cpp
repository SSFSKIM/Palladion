// Private CPU proof of a rolling support book. Packet counts are a model.
#include "worker/study.h"
#include <iostream>
#include <numeric>

namespace palladion::direct_rows {
namespace {
constexpr unsigned cut=6, grid=225, cap=46;
using Book = std::unique_ptr<ConsumerBook>;

void scan(const char* path, unsigned lag) {
  Input src(path);
  auto get=src.resource();
  unsigned count=src.scene->duration();
  ThreadPool pool(1);
  StripBuilder builder(pool);
  LocalRows assembler(pool);
  std::vector<Book> books(lag/cut);
  std::vector<ir::Hash> digests(lag);
  std::vector<StripBuffer> oracle(lag); // oracle only
  std::vector<unsigned> all(8100);
  std::iota(all.begin(),all.end(),0);
  std::cout << "pos,key,digest,reason,slots,cells,normal,patch,gathered,groups,damage_points,seed_points,book,attempted_slots,shape\n";
  for (unsigned base=0;base<count;base+=cut) {
    auto& prior=books[base%lag/cut];
    auto keys=std::span(digests).subspan(base%lag,cut);
    auto reference=std::span(oracle).subspan(base%lag,cut);
    const unsigned len=std::min(cut,count-base);
    Book next=std::make_unique<ConsumerBook>(1920,1080,len,1u<<20,16,true);
    std::array<FramePtr,cut> frames;
    std::array<std::optional<Revision>,cut> batch;
    std::array<Charges,cut> costs{};
    HistoryGrid mask(grid);
    std::string reason=prior?"proved":"start";
    for (unsigned k=0;k<len;++k) {
      auto& f=frames[k];
      f=src.describe(base+k);
      if (reason!="proved") continue;
      auto& r=batch[k];
      r=prior->witness(k,Consumer(*f),get,&keys[k],f->digest,16384,costs[k],false,true,true,next.get());
      if (!r) reason=costs[k].reason;
      else for (auto t:r->dirty) mask.mark(t);
    }
    auto order=mask.order();
    if (reason=="proved" && order.ids.size()>cap) reason="capacity";
    if (prior && reason!="proved") {
      next.reset(); // discard any earlier tentative entries, never mix epochs
      next=std::make_unique<ConsumerBook>(1920,1080,len,1u<<20,16,true);
    }
    const bool full=reason!="proved";
    const auto& cells=full?all:order.screen;
    std::vector<unsigned> clean;
    std::set_difference(all.begin(),all.end(),cells.begin(),cells.end(),std::back_inserter(clean));
    // Exact ordinal list, not a digest, also defines when the previous
    // immediate raw result could serve a hold without gathering it again.
    std::string shape=full?"full":order.ids.empty()?"empty":"";
    if (!full) for (auto id:order.ids) shape+=std::to_string(id)+":";
    for (unsigned k=0;k<len;++k) {
      auto& f=frames[k];
      Consumer consumer(*f);
      auto& cost=costs[k];
      auto& r=batch[k];
      auto bytes=scene::to_snapshot(*f);
      const auto& snap=*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data());
      OverlayLists lists;
      overlay_lists(snap,1920,1080,get,kFlattenTolerance,lists);
      const auto& list=lists.steps.at(0);
      auto control=fresh(builder,list);
      uint64_t segments=control.stats.segments;
      if (full) {
        require(next->add(k,consumer,f->digest,list,cost),"dense support overflow");
      } else {
        require(compact(control,clean).same_content(compact(reference[k],clean)),
                "omitted programs changed at "+std::to_string(base+k));
        segments=0;
        if (!cells.empty()) {
          prior->widen(consumer,get,*r,mask,cost);
          Rows rows;
          auto strip=assembler.assemble(r->selected,cells,rows);
          require(strip.same_content(compact(control,cells)),"selected programs changed");
          segments=strip.stats.segments;
        }
        require(next->same_support(k,f->digest,list),
                "wrong sparse successor at "+std::to_string(base+k));
      }
      require(next->stride(k)==1,"need individual draw identities");
      std::cout << base+k << ',' << ir::frame_key(snap).hex() << ',' << f->digest.hex()
                << ',' << reason << ',' << (full?grid:order.ids.size()) << ',' << cells.size()
                << ',' << control.stats.segments << ',' << segments << ',' << cost.gathered
                << ',' << cost.groups << ',' << cost.points << ',' << cost.seed_points << ',' << next->used() << ',' << order.ids.size() << ',' << shape << '\n';
      reference[k]=std::move(control);
      keys[k]=f->digest;
    }
    prior=std::move(next);
  }
}
}
}
int main(int argc,char** argv) try {
  if (argc!=2 && (argc!=3 || std::string_view(argv[2])!="24")) return 2;
  palladion::direct_rows::scan(argv[1],argc==3?24:6);
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
