#include "retained.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "binding.h"
#include "palladion/scene/bridge.h"

namespace palladion::pq::retained {
using namespace render::tier0;
using resource::Binding;

struct Producer::Entry {
  resource::Signature signature;
  // Indices in the positive-alpha list; an empty path has no paint.
  std::vector<uint32_t> sources;
  StripBuffer words;
  std::vector<uint8_t> columns;

  void index_columns() {
    columns.resize(words.tiles.size()/kTileWords);
    for (size_t t=0; t<columns.size(); ++t) {
      const auto* h=words.tiles.data()+t*kTileWords;
      uint32_t bits=0;
      for (uint32_t j=0; j<h[1] && bits!=255; ++j) {
        const auto w=words.commands.at(2*(size_t(h[0])+j));
        const auto first=(w>>7)&7u, last=(w>>13)&7u;
        bits|=(255u<<first)&(255u>>(7-last));
      }
      columns[t]=uint8_t(bits);
    }
  }

  size_t bytes(size_t palette_capacity) const {
    auto cap=[](const auto& v){return v.capacity()*sizeof(v.front());};
    return sizeof(Entry)+cap(signature.order)+cap(sources)+cap(columns)+cap(words.positions)
           +cap(words.tiles)+cap(words.commands)+cap(words.data)+cap(words.simple)+cap(words.complex)
           +palette_capacity*sizeof(Paint);
  }

  View view(std::span<const Paint> current) const {
    return {words,words.commands,words.data,current,columns,words.tiles,
            words.width,words.height,words.wide_w,words.tiles_x,words.tiles_y,words.sample_bits,{}};
  }
};

Producer::Producer(ThreadPool& p, PathResource paths, size_t bound)
    : pool(p), fetch(std::move(paths)), limit(bound) {}
Producer::~Producer() = default;

Producer::Slots Producer::recycle() {
  if (cost.result!=Result::Hit && cost.result!=Result::Installed)
    throw std::logic_error("no resident binding to recycle");
  return {resident->sources,palette};
}

bool Producer::bind(const scene::OverlayStep& step) {
  const auto& order=resident->signature.order;
  const auto& sources=resident->sources;
  size_t i=0, rank=0;
  for (const auto* d : step.draws) {
    if (!Binding::active(d)) continue;
    if (i==order.size() || order[i]!=Binding::key(*d)) return false;
    if (rank<sources.size() && sources[rank]==i) palette[rank++]=Binding::paint(*d);
    ++i;
  }
  // On mismatch the partially rebound palette is never returned. Every hit
  // writes all ranks, including zero labels, even after a failed miss.
  return i==order.size() && rank==sources.size();
}

View Producer::build(const scene::FrameDescription& f, size_t k) {
  cost={};
  if (resident) cost.retained_bytes=resident->bytes(palette.capacity());
  if (!f.view || !f.overlay.at(k) || f.overlay[k]->header)
    throw std::invalid_argument("expected headerless Resource overlay");
  const auto& step=*f.overlay[k];
  if (resident && f.view->frame_size==resident->signature.frame_size && bind(step)) {
    cost.result=Result::Hit;
    cost.output_bytes=palette.size()*sizeof(Paint);
    return resident->view(palette);
  }

  // One disposable stock builder per miss: its ordinary high-water
  // segment/bucket/row vectors must NOT turn into a second resident cache.
  auto next=std::make_unique<Entry>();
  auto& sig=next->signature;
  sig.frame_size=f.view->frame_size;
  std::vector<const scene::Draw2*> keep;
  const size_t reserve=std::min<size_t>(step.draws.size(),kMaxPaints);
  keep.reserve(reserve);
  sig.order.reserve(reserve);
  for (const auto* d : step.draws) {
    if (!Binding::active(d)) continue;
    // Keep even empty paths in the key. Only stock prepare, after resolving
    // resources, knows which positive occurrences consume a paint rank.
    sig.order.push_back(Binding::key(*d));
    keep.push_back(d);
  }

  auto subset=std::make_shared<scene::OverlayStep>();
  subset->draws=keep;
  scene::FrameDescription part;
  part.view=f.view;
  part.overlay.push_back(subset);
  const auto snapshot=scene::to_snapshot(part);
  OverlayLists lists;
  overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(snapshot.data()),1920,1080,
                [&](const schema::Hash256& key){ ++cost.fetches; return fetch(key); },
                kFlattenTolerance,lists);
  const auto& list=lists.steps.at(0);
  if (list.draws.size()!=keep.size()) throw std::logic_error("bridge changed Direct draw count");
  next->sources.reserve(std::min<size_t>(keep.size(),kMaxPaints));
  for (size_t i=0; i<list.draws.size(); ++i)
    if (!list.draws[i].path->empty()) next->sources.push_back(uint32_t(i));
  auto& w=next->words;
  StripBuilder{pool}.build(list,{},w);
  if (w.paints.size()!=next->sources.size()) throw std::logic_error("active rank disagreement");
  next->index_columns();
  const auto candidate=next->bytes(w.paints.capacity());
  const size_t output_bytes=sizeof(Paint)*w.paints.size()+
      4*(w.tiles.size()+w.commands.size()+w.data.size()+w.simple.size()+w.complex.size());

  // Length is replacement policy only. Reuse is always the complete
  // ordered comparison above. Budget refusals don't displace a donor.
  if (candidate>limit || (resident && sig.order.size()<resident->signature.order.size())) {
    cost.temporary_bytes=candidate;
    auto result=next->view(w.paints);
    result.temporary=std::shared_ptr<const Entry>(std::move(next));
    cost.output_bytes=output_bytes;
    cost.result=candidate>limit ? Result::Oversize : Result::Shorter;
    return result;
  }
  // Leave no old palette capacity or values in the immutable object.
  std::vector<Paint>().swap(palette);
  palette.swap(w.paints);
  resident=std::move(next);
  cost.retained_bytes=candidate;
  cost.output_bytes=output_bytes;
  cost.result=Result::Installed;
  return resident->view(palette);
}

}  // namespace palladion::pq::retained

// SHA-guarded stock CPU pixel arithmetic; only the namespace and borrowed
// input type differ. The independent oracle still links ordinary resolve.
#include "pq-retained-resolve.inc"
