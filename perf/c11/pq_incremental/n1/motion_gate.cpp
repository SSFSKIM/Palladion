#include "motion_gate.h"
#include "palladion/curve/scene_map.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <ostream>
#include <stdexcept>
#include <string>

namespace palladion::pq::motion {
using namespace render::tier0;
#include "motion-decode.inc"

namespace {
size_t storage(const auto& v) { return v.capacity()*sizeof(v.front()); }
size_t payload(const curve::Path& p) { return storage(p.points())+storage(p.verbs()); }

// Centre samples are Bezier convex combinations, including end snaps
// (which select another control). In the pinned stroker a crossing is
// on a normal and an inner straight cut lies on the offset segment.
// Even on a miter stroke, smooth vertices turn round, cusps bevel,
// and a there-and-back reversal uses flat ends. These stay within r.
// For an outer miter let k=dot(u,v) for unit tangents. transition()
// emits r*(normal(u)+normal(v))/(1+k) only if (1+k)*L^2 >= 2.
// Its norm is r*sqrt(2/(1+k)) <= r*L. L<=10 also keeps the accepted
// denominator >= 0.02. Keep the extra pixel for rounding and contact.
int earliest(const curve::Path& path,const curve::Affine& px,const curve::StrokeStyle& style,
             size_t& tested,size_t& side) {
  const bool round=style.cap==curve::Cap::Round && style.join==curve::Join::Round;
  const bool miter=style.cap==curve::Cap::Butt && style.join==curve::Join::Miter &&
                   style.miter_limit>=1 && style.miter_limit<=10;
  if ((!round && !miter) || !(style.width>0 && style.width<=256) || path.points().empty())
    return -2;
  double lo=65536,hi=-65536,left=65536,right=-65536;
  for (const auto p:path.points()) {
    const auto q=px.apply(p);
    ++tested;
    if (!(std::abs(q.x)<=65536 && std::abs(q.y)<=65536)) return -2;
    lo=std::min(lo,double(q.y));
    hi=std::max(hi,double(q.y));
    left=std::min(left,double(q.x));
    right=std::max(right,double(q.x));
  }
  const double reach=0.5*style.width*(miter ? style.miter_limit : 1.0)+1;
  if (hi+reach<0 || lo-reach>=height) return -1;
  // The guard also exceeds make_pieces' 0.01px x expansion. Entirely
  // right: no tiles touched, sweep ignores every piece. Entirely left:
  // all deltas apply at x=0, and every stroke contour is closed. For
  // each half-open sample row the signed crossings therefore sum to
  // zero. Hybrid64's empty-tile gap reads integer Wm, not float Wa.
  // This argument would fail for a single leg of a crossing contour.
  if (right+reach<0 || left-reach>=width) {
    ++side;
    return -1;
  }
  return int(std::max(0.0,lo-reach))/4;
}
}

int stroke_row(const curve::Path& path,const curve::Affine& px,const curve::StrokeStyle& style) {
  size_t tested=0,side=0;
  return earliest(path,px,style,tested,side);
}

int Gate::first_row(size_t k,size_t i) const {
  const auto id=slot.at(k).at(i);
  return id<0 ? id : pens.at(id).row;
}

bool Gate::defer(size_t k,size_t i,const curve::Path& local,const curve::Affine& px,
                 const curve::Affine& scene,const curve::StrokeStyle& style) {
  ++work.strokes;
  const int row=earliest(local,px,style,work.controls,work.side_culled);
  if (row==-2) return false;
  ++work.eligible;
  if (row<0) {
    ++work.culled;
    slot[k][i]=-1;
  } else {
    slot[k][i]=int(pens.size());
    pens.push_back({scene,style,row});
  }
  return true;
}

curve::Path Gate::outline(size_t k,size_t i) {
  const auto& d=frame[k].draws[i];
  const auto& recipe=pens.at(slot[k][i]);
  work.reads+=sizeof(int)+sizeof(Recipe);
  const auto device=transformed(*d.path,d.transform);
  work.device_points+=device.points().size();
  auto path=curve::stroke_draw(*d.path,recipe.scene,device,recipe.style,kFlattenTolerance);
  ++work.expanded;
  work.points+=path.points().size();
  // Named paths only, not internal stroker or allocator scratch.
  work.temporary_bytes=std::max(work.temporary_bytes,sizeof(device)+payload(device)+
      std::max(sizeof(path)+payload(path),device.points().size()*sizeof(curve::Point)));
  return path;
}

bool Gate::open(const schema::FrameSnapshot& snap,const PathResource& lookup) {
  if (used) throw std::logic_error("one exposure per gate");
  used=true;
  if (!snap.overlay() || !snap.overlay()->steps() || snap.overlay()->steps()->size()!=steps)
    return false;
  for (uint32_t k=0;k<steps;++k) {
    const auto* step=snap.overlay()->steps()->Get(k);
    if (!step || (step->draws() && step->draws()->size()>kMaxPaints)) return false;
    slot[k].assign(step->draws() ? step->draws()->size() : 0,-2);
  }
  decode(snap,width,height,[&](const auto& h){ ++work.fetches; return lookup(h); },
         kFlattenTolerance,lists);
  work.recipes=storage(pens);
  for (uint32_t k=0;k<steps;++k) {
    frame[k]=std::move(lists.steps[k]);
    const auto& draws=frame[k].draws;
    work.recipes+=storage(slot[k]);
    work.retained_bytes+=storage(draws);
  }
  opening.reserve(frame[0].draws.size());
  for (const auto& d:frame[0].draws) opening.push_back(d.entity);
  work.retained_bytes+=sizeof(*this)+storage(opening)+storage(lists.steps)+work.recipes;
  for (const auto& p:lists.paths) work.retained_bytes+=sizeof(p)+payload(p);
  ready=true;
  return true;
}

std::ostream& operator<<(std::ostream& o,const GateCost& c) {
  return o<<"strokes="<<c.strokes<<" eligible="<<c.eligible<<" culled="<<c.culled
    <<" side_culled="<<c.side_culled
    <<" expanded="<<c.expanded<<" points="<<c.points<<" controls="<<c.controls
    <<" retained_B="<<c.retained_bytes<<" temporary_B="<<c.temporary_bytes
    <<" rescheduled="<<c.rescheduled<<" fetches="<<c.fetches
    <<" recipe_B="<<c.recipes<<" recipe_read_B="<<c.reads<<" device_points="<<c.device_points
    <<" item_slots="<<c.item_slots<<" item_B="<<c.item_bytes<<" slot_IO_B="<<c.slot_io;
}
} // namespace palladion::pq::motion
