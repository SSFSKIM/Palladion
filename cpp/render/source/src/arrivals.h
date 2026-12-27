// The light that comes to a frame's places other than from their lamps, from the two key instants about it (kept/arrived.h): the graph of
// each that isn't kept, and the frame's reading of both. Which instants those are follows from the scene and the frame, so every frame
// that reads one names the same product.
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/render/kept/arrived.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/source/lights.h"
#include "palladion/render/source/package.h"
#include "palladion/scene/light_scene.h"

namespace palladion::render::source {

class Arrivals final {
 public:
  struct How {
    std::uint32_t cell = 4;     // sky::gather_cell of the frame
    std::uint32_t ways = 64;    // that a key's places have
    std::uint32_t margin = 0;   // how far past the frame the keys see, a side: one number for all of a film's frames
  };
  /// Null where no key serves the frame. Throws as LitScenes::of does.
  static std::unique_ptr<Arrivals> of(const KeySource&, const LitScenes&, const How&, const regions::ResourceFn&, const Brought&);

  /// engine.arrived_kept of a view of `d`, whose opaque surfaces are `surfaces`; once for a view.
  graph::NodeRef kept(graph::GraphBuilder&, const scene::FrameDescription& d, graph::NodeRef surfaces, std::uint32_t step, std::optional<graph::NodeRef> copies);

  /// Once the graph is built: whose data the keys' nodes and the readers of `own` read, and what is to be resident beside the frame's own.
  void give(const graph::Graph&, const regions::FrameContext& own, std::map<ir::Hash, std::shared_ptr<const regions::FrameContext>>& others,
            std::vector<std::shared_ptr<const loop::ResidentSet>>& residents) const;

 private:
  struct Key {
    std::shared_ptr<const LitAt> at;
    std::optional<graph::NodeRef> light;
  };
  graph::NodeRef light(graph::GraphBuilder&, Key&);

  How how_;
  std::vector<Key> keys_;  // data_->keys: two, or one twice
  std::shared_ptr<const kept::FrameData> data_;
  std::optional<Instants> instants_;
  std::map<std::uint32_t, graph::NodeRef> views_;  // by the surfaces' node
};

}  // namespace palladion::render::source
