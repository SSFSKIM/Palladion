#include "motion_gate.h"
#include <algorithm>
#include <ostream>
#include <stdexcept>

namespace palladion::pq::motion {
using namespace render::tier0;
namespace {
size_t storage(const auto& v) { return v.capacity()*sizeof(v.front()); }
size_t payload(const curve::Path& p) { return storage(p.points())+storage(p.verbs()); }
}

int stroke_row(const curve::Path&,const curve::Affine&,const curve::StrokeStyle&) { return -2; }
int Gate::first_row(size_t,size_t) const { return -2; }

bool Gate::open(const schema::FrameSnapshot& snap,const PathResource& lookup) {
  if (used) throw std::logic_error("one exposure per gate");
  used=true;
  if (!snap.overlay() || !snap.overlay()->steps() || snap.overlay()->steps()->size()!=steps)
    return false;
  overlay_lists(snap,width,height,[&](const auto& h){ ++work.fetches; return lookup(h); },
                kFlattenTolerance,lists);
  for (uint32_t k=0;k<steps;++k) {
    frame[k]=std::move(lists.steps[k]);
    const auto& draws=frame[k].draws;
    const auto* source=snap.overlay()->steps()->Get(k)->draws();
    for (uint32_t i=0;i<draws.size();++i) if (source->Get(i)->stroke()) {
      ++work.strokes;
      ++work.expanded;
      work.points+=draws[i].path->points().size();
    }
    work.retained_bytes+=storage(draws);
  }
  opening.reserve(frame[0].draws.size());
  for (const auto& d:frame[0].draws) opening.push_back(d.entity);
  work.retained_bytes+=sizeof(*this)+storage(opening)+storage(lists.steps);
  for (const auto& p:lists.paths) work.retained_bytes+=sizeof(p)+payload(p);
  ready=true;
  return true;
}

BandCost Gate::roll(ThreadPool& pool,const std::function<void(const Band&)>& consume,BandProof proof) {
  if (!ready) throw std::logic_error("expected a fresh open gate");
  ready=false;
  return motion::roll(frame,pool,consume,proof);
}

std::ostream& operator<<(std::ostream& o,const GateCost& c) {
  return o<<"strokes="<<c.strokes<<" eligible="<<c.eligible<<" culled="<<c.culled
    <<" expanded="<<c.expanded<<" points="<<c.points<<" controls="<<c.controls
    <<" retained_B="<<c.retained_bytes<<" temporary_B="<<c.temporary_bytes
    <<" rescheduled="<<c.rescheduled<<" fetches="<<c.fetches
    <<" recipe_B="<<c.recipes<<" recipe_read_B="<<c.reads;
}
} // namespace palladion::pq::motion
