// Included once after StockPair. Reuse its exact addresses, verified
// package expansion, full-strip comparison and half packing, but never
// its any-cut eligibility filter.
#include "film_source.h"

namespace pqfilm {
void source(int first,std::vector<Site>& sites,const Visit& visit) {
  using namespace palladion::pq::motion;
  using namespace palladion::render::tier0;
  using cut_check::Edge;
  static_assert(width==1920 && height==1080 && steps==8);
  ASSERT_TRUE(first==200 || first==535);
  const bool zoom=first==535;
  const char* path=std::getenv(zoom ? "PLD_MOTION_LINEARITY" : "PLD_MOTION_ILLUSTRATION");
  const char* hash=std::getenv(zoom ? "PLD_LINEARITY_HASH" : "PLD_MOTION_HASH");
  ASSERT_TRUE(path && *path && hash && *hash);
  AuthoredInput input(path,zoom ? Subject::Linearity : Subject::Illustration);
  cut_check::Export original;
  original.sample();
  ASSERT_TRUE(sites.empty());
  sites.reserve(original.rows.size());
  for (const auto& item:original.rows) {
    auto& s=sites.emplace_back();
    s.x=int(item.first.first);
    s.y=int(item.first.second);
  }
  ThreadPool pool{1};
  StripBuilder builder{pool};
  StripBuffer program;
  Overlay image;
  for (unsigned f=0;f<2;++f) {
    const auto& frame=input.expand(first+int(f),nullptr);
    ASSERT_FALSE(input.collapsed());
    for (unsigned j=0;j<steps;++j) {
      const auto& list=frame[j];
      const unsigned k=f*steps+j;
      builder.build(list,{},program);
      resolve(program,pool,image);
      cut_check::RowCheck audit{program};
      cut::wire::Encoder tx;
      auto cost=cut::scan(list,pool,[&](const auto& row) {
        audit.accept(row);
        size_t i=0;
        auto address=cut::wire::decode(tx.encode(row.y,row.edges),[&](const Edge& e) {
          using Bits=std::array<unsigned char,sizeof(Edge)>;
          shutter::check(i<row.edges.size() && std::bit_cast<Bits>(e)==
                         std::bit_cast<Bits>(row.edges[i]),"film wire loss");
          ++i;
          auto it=original.rows.find({e.x,e.y});
          if (it!=original.rows.end()) it->second[k].edge=e;
        });
        shutter::check(i==row.edges.size() && address==row.y,"film wire addressing");
      });
      audit.finish(cost);
      std::vector<double> legacy(sites.size());
      size_t i=0;
      for (const auto& [p,records]:original.rows) {
        const auto index=p.second*width+p.first;
        auto& step=sites[i].steps[k];
        step.raw=cut_check::packed(image,index);
        step.owner=image.entity[index];
        const auto& e=records[k].edge;
        step.certified=e.has_value();
        if (e) legacy[i]=1-e->opacity*cut_check::ink(*e).area();
        ++i;
      }
      visit(k,list,legacy);
      if (::testing::Test::HasFatalFailure()) return;
    }
  }
}
} // namespace pqfilm
