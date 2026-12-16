// Private producer for delivery experiments. The caller owns the checked
// image, immutable frame, resources and fixed render context (description.md).
#pragma once
#include "palladion/scene/bridge.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/leaf4.h"
#include "support.h"
#include "rows.h"

namespace palladion::direct_rows {
// Borrow only the current immutable description. The book stores neither
// the visible pointer vector nor the description, current or previous.
struct Consumer {
  const scene::FrameDescription& frame;
  std::vector<const scene::Draw2*> visible;
  uint64_t inspected = 0;
  mutable uint64_t encoded = 0, bytes = 0;
  bool supported = false;
  explicit Consumer(const scene::FrameDescription& f) : frame(f) {
    if (!f.view || !f.scene3 || !f.scene3->draws.empty() || !f.scene3->cards.empty() ||
        f.overlay.size()!=1 || !f.overlay.front()) return;
    auto& step = *f.overlay.front();
    if (step.draws.size()>kMaxPaints) return;
    visible.reserve(step.draws.size());
    for (auto d : step.draws) {
      ++inspected;
      if (!d || (d->place==scene::Place::InView && !step.header)) return;
      if (scene::composed_shows(*d,step.header)) visible.push_back(d);
    }
    supported = true;
  }
  bool valid() const { return supported; }
  unsigned size() const { return visible.size(); }
  ir::Hash block(unsigned start, unsigned stride, Charges& c) const {
    return records<true>(start,stride,c);
  }
  template<bool WithEntity>
  ir::Hash records(unsigned start, unsigned stride, Charges& c) const {
    // Private domain. Length-delimit every record. The fixed, strong geometry
    // hash for generated paths is already present; never rewalk its points.
    constexpr std::string_view domain = WithEntity ?
        "pq.composed-draws.v1" : "pq.colour-draws.v1";
    std::array<uint8_t,domain.size()+16*(8+scene::kRecordMax)> buf;
    std::memcpy(buf.data(),domain.data(),domain.size());
    size_t n = domain.size();
    auto put = [&](uint32_t value) {
      for (unsigned k=0; k<4; ++k) buf[n++]=uint8_t(value>>(8*k));
    };
    for (unsigned i=start; i<std::min(start+stride,size()); ++i) {
      auto& d = *visible[i];
      auto out = buf.data()+n+8;
      size_t length = d.place==scene::Place::InView ?
          scene::encode_draw2(scene::composed_draw(d,frame.overlay[0]->header).value(),out) :
          scene::encode_draw2(d,out);
      put(length);
      put(WithEntity ? d.entity : 0u);  // Conservative, still not an ID certificate.
      n += length;
      ++encoded;
    }
    ++c.groups;
    bytes += n;
    return ir::blake3(std::span<const uint8_t>(buf.data(),n));
  }
  // Adapt only the selected current draws to the stock Tier0 input. No
  // hashing, list building or conversion of any old frame in this adapter.
  void expand(const PathResource& get, const std::vector<unsigned>& ids, OverlayLists& lists,
              Charges& c, unsigned w, unsigned h) const {
    if (ids.empty()) return;
    std::vector<const scene::Draw2*> draws;
    draws.reserve(ids.size());
    for (auto i : ids) draws.push_back(visible.at(i));
    auto step = std::make_shared<scene::OverlayStep>();
    step->draws = draws;
    step->header = frame.overlay.front()->header;
    scene::FrameDescription part;
    part.view = frame.view;
    part.overlay.push_back(step);
    auto data = scene::to_snapshot(part);
    c.gathered += data.size();
    overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(data.data()),w,h,get,kFlattenTolerance,lists);
    require(lists.steps.at(0).draws.size()==ids.size(),"composed subset");
  }
};
using ConsumerBook = BasicBook<Consumer>;
}  // namespace palladion::direct_rows
