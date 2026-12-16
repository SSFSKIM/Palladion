#pragma once
#include "consumer.h"
#include "palladion/scene/frame_program.h"

namespace palladion::direct_rows {
using FramePtr = std::shared_ptr<const scene::FrameDescription>;
struct Input {
  ir::Diagnostics diag;
  std::shared_ptr<const scene::OpenedScene> scene;
  std::unique_ptr<scene::Worker> worker;

  explicit Input(const char* path) {
    scene = scene::OpenedScene::open_file(path, diag);
    require(bool(scene), "failed to open");
    worker = std::make_unique<scene::Worker>(scene);
  }
  FramePtr describe(unsigned i) {
    auto f = worker->describe(i, 1, diag);
    require(bool(f), "describe");
    return f;
  }
  PathResource resource() const {
    return [this](const schema::Hash256& hash) {
      ir::Hash h;
      for (int k=0; k<32; ++k) h.bytes[k]=hash.bytes()->Get(k);
      return scene->evaluator().resource(h).value();
    };
  }
};
}  // namespace palladion::direct_rows
