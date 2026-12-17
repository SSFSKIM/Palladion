// Private CPU proof of a rolling support book. Packet counts are a model.
#include "worker/study.h"
#include <iostream>
#include <numeric>

namespace palladion::direct_rows {
namespace {
constexpr unsigned cut=6, grid=225, cap=46;
// Only the experimental colour comparator may match a replacement
// entity. Keep the ordinary ConsumerBook as a distinct type and domain.
struct ColourOnly : Consumer {
  using Consumer::Consumer;
  ir::Hash block(unsigned start, unsigned stride, Charges& c) const {
    return records<false>(start,stride,c);
  }
};

template<class Reader>
void scan(const char* path, unsigned lag, bool choose=false) {
  using Book = std::unique_ptr<BasicBook<Reader>>;
  Input src(path);
  auto get=src.resource();
  unsigned count=src.scene->duration();
  ThreadPool pool(1);
  StripBuilder builder(pool);
  LocalRows assembler(pool);
  std::vector<Book> books(lag/cut);
  std::vector<std::vector<ir::Hash>> signatures(lag/cut);
  std::vector<unsigned> starts(lag/cut);
  std::vector<ir::Hash> digests(lag);
  std::vector<StripBuffer> oracle(lag); // oracle only
  std::vector<unsigned> all(8100);
  std::iota(all.begin(),all.end(),0);
  std::cout << "pos,key,digest,reason,slots,cells,normal,patch,gathered,groups,damage_points,seed_points,book,attempted_slots,shape,chooser,chosen,signatures,compares,inspected,encoded_bytes,identity,donor,dominated,hint\n";
  for (unsigned base=0;base<count;base+=cut) {
    const unsigned dst=base%lag, at=dst/cut;
    auto first=src.describe(base);
    unsigned distance=base>=lag?lag:0;
    unsigned comparisons=0,dominated=0;
    uint64_t inspected=0,encodedBytes=0;
    std::vector<ir::Hash> signature;
    if (choose) {
      // The hint can only select which proof to try, never certify a hit.
      // No knowledge of the shot, expected period or future phases.
      Reader reader(*first);
      Charges probe;
      if (reader.valid()) {
        for (unsigned j=0;j<std::min(reader.size(),16u);++j)
          signature.push_back(reader.block(j,1,probe));
      }
      inspected=reader.inspected;
      encodedBytes=reader.bytes;
      unsigned best=0;
      for (unsigned d=cut;d<=std::min(base,lag);d+=cut) {
        const auto& old=signatures[(base-d)%lag/cut];
        unsigned score=0;
        for (size_t j=0;j<std::min(signature.size(),old.size());++j) {
          ++comparisons;
          score+=old[j]==signature[j];
        }
        // A prefix can only tie or lose to the newer hint from now on.
        // This does not prevent it from supplying the current part.
        if (score==old.size()) dominated|=1u<<(d/cut-1);
        if (d==cut || score>best) {
          distance=d;
          best=score;
        }
      }
    }
    const auto from=(base-distance)%lag;
    const auto& prior=books[from/cut];
    if (distance) require(prior && starts[from/cut]==base-distance,"stale ring slot");
    else require(!prior,"unseeded slot");
    const auto donor=std::span(digests).subspan(from,cut);
    const auto reference=std::span(oracle).subspan(from,cut);
    const unsigned len=std::min(cut,count-base);
    Book next=std::make_unique<BasicBook<Reader>>(1920,1080,len,1u<<20,16,true);
    std::array<FramePtr,cut> frames;
    std::array<std::optional<Revision>,cut> batch;
    std::array<Charges,cut> costs{};
    HistoryGrid mask(grid);
    std::string reason=prior?"proved":"start";
    for (unsigned k=0;k<len;++k) {
      auto& f=frames[k];
      f=k?src.describe(base+k):std::move(first);
      if (reason!="proved") continue;
      auto& r=batch[k];
      r=prior->witness(k,Reader(*f),get,&donor[k],f->digest,16384,costs[k],false,true,true,next.get());
      if (!r) reason=costs[k].reason;
      else for (auto t:r->dirty) mask.mark(t);
    }
    auto order=mask.order();
    if (reason=="proved" && order.ids.size()>cap) reason="capacity";
    if (prior && reason!="proved") {
      next.reset(); // discard any earlier tentative entries, never mix epochs
      next=std::make_unique<BasicBook<Reader>>(1920,1080,len,1u<<20,16,true);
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
      Reader consumer(*f);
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
        auto current=compact(control,clean);
        auto previous=compact(reference[k],clean);
        if constexpr (std::is_same_v<Reader,ColourOnly>) {
          // Never mask a changed selection or modify the original
          // controls. Ignore exactly the non-colour member on omissions.
          for (auto& paint:current.paints) paint.entity=0;
          for (auto& paint:previous.paints) paint.entity=0;
        }
        require(current.same_content(previous),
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
                << ',' << cost.groups << ',' << cost.points << ',' << cost.seed_points << ',' << next->used() << ',' << order.ids.size() << ',' << shape
                << ',' << (choose?"prefix":"fixed") << ',' << distance
                << ',' << (k?0:signature.size()) << ',' << (k?0:comparisons)
                << ',' << (k?0:inspected) << ',' << (k?0:encodedBytes)
                << ',' << (std::is_same_v<Reader,ColourOnly>?"colour":"entity")
                << ',' << (distance?donor[k].hex():"-") << ',' << (k?0:dominated) << ',';
      if (!k) for (size_t i=0;i<signature.size();++i)
        std::cout << (i?":":"") << signature[i].hex();
      std::cout << '\n';
      // If reading the oldest part we overwrite just the consumed phase.
      oracle[dst+k]=std::move(control);
      digests[dst+k]=f->digest;
    }
    books[at]=std::move(next);
    signatures[at]=std::move(signature);
    starts[at]=base;
  }
}
}
}
int main(int argc,char** argv) try {
  using namespace palladion::direct_rows;
  if (argc==2) scan<Consumer>(argv[1],6);
  else if (argc==3 && std::string_view(argv[2])=="24") scan<Consumer>(argv[1],24);
  else if (argc==3 && std::string_view(argv[2])=="colour24") scan<ColourOnly>(argv[1],24);
  else if (argc==3 && std::string_view(argv[2])=="colour6") scan<ColourOnly>(argv[1],6);
  else if (argc==3 && std::string_view(argv[2])=="auto") scan<ColourOnly>(argv[1],24,true);
  else return 2;
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
