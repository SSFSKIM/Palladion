#pragma once
#include "consumer.h"
#include "palladion/scene/frame_program.h"

namespace palladion::pq {
using FramePtr = std::shared_ptr<const scene::FrameDescription>;
using Snapshot = schema::FrameSnapshot;
inline const Snapshot& snap(const std::vector<uint8_t>& data) {
  return *flatbuffers::GetRoot<Snapshot>(data.data());
}
struct Source {
  ir::Diagnostics diag;
  std::shared_ptr<const scene::OpenedScene> opened;
  std::unique_ptr<scene::Worker> worker;
  explicit Source(const char* name) {
    opened=scene::OpenedScene::open_file(name,diag);
    require(bool(opened),"cannot open package");
    worker=std::make_unique<scene::Worker>(opened);
  }
  FramePtr describe(int pos) {
    auto f=worker->describe(pos,1,diag);
    require(bool(f),"worker refusal");
    return f;
  }
  PathResource get() const {
    return [this](const schema::Hash256& hash) {
      ir::Hash h;
      for (int k=0;k<32;++k) h.bytes[k]=hash.bytes()->Get(k);
      return opened->evaluator().resource(h).value();
    };
  }
};
}  // namespace palladion::pq
