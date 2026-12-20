// Empty PathData takes a place in the ordered Resource key but no paint.
// Move-only is deliberately different: a paint, even though no edge emits.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/scene/bridge.h"

namespace palladion::pq::boundary {
struct Inputs {
  using Bytes = std::vector<uint8_t>;
  static Bytes pack(std::vector<uint8_t> verbs, std::vector<double> points) {
    schema::PathDataT path;
    path.verbs=std::move(verbs);
    path.points=std::move(points);
    flatbuffers::FlatBufferBuilder b;
    b.Finish(schema::PathData::Pack(b,&path));
    return {b.GetBufferPointer(),b.GetBufferPointer()+b.GetSize()};
  }
  std::array<Bytes,3> blobs{pack({},{}),pack({0},{0,0}),
                           pack({0,1,1,1,4},{0,0,8,0,8,8,0,8})};

  render::tier0::PathResource paths() const {
    return [this](const schema::Hash256& h)->std::span<const uint8_t> {
      return blobs.at(h.bytes()->Get(0)-1);
    };
  }
  static scene::Draw2 draw(uint8_t id) {
    ir::Hash hash;
    hash.bytes[0]=id;
    scene::Draw2 d;
    d.geometry=scene::GeometryRef::resource(hash);
    d.transform={1,0,0,-1,-960,540};
    d.color={1,1,1,1};
    d.opacity=1;
    return d;
  }
  static std::shared_ptr<const scene::FrameDescription> frame(size_t moves, bool include_empty, uint32_t label) {
    std::vector<scene::Draw2> draws(moves,draw(2));
    if (include_empty) draws.push_back(draw(1));
    draws.push_back(draw(3));
    draws.back().entity=label;
    scene::View view;
    view.frame_size={1920,1080};
    view.steps.push_back({{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}});
    scene::DescriptionBuilder builder;
    builder.view(view);
    builder.overlay_step(std::move(draws));
    return builder.finish();
  }
  render::tier0::StripBuffer stock(const scene::FrameDescription& f, render::tier0::ThreadPool& pool) const {
    using namespace render::tier0;
    const auto bytes=scene::to_snapshot(f);
    OverlayLists lists;
    overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data()),1920,1080,
                  paths(),kFlattenTolerance,lists);
    StripBuffer out;
    StripBuilder{pool}.build(lists.steps.at(0),{},out);
    return out;
  }
};
}  // namespace palladion::pq::boundary
