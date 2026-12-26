// The light of one frame from the key instants about it (scene/light_keys.h, render/kept): the graph of each key that it
// reads and is not kept, the spans between them, and the frame's own reading of both. Which instants those are follows from
// the scene and the frame, so every frame that reads one names the same product.
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/render/kept/nodes.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/sky/sky.h"
#include "palladion/render/source/lights.h"
#include "palladion/render/source/package.h"
#include "palladion/scene/light_scene.h"

namespace palladion::render::source {

/// shadows::add_shares over a view of which `kept` has most of it.
/// TODO: until that takes what is kept, no lamp goes on from a key (kLampsGoOn).
inline constexpr bool kLampsGoOn = false;
inline std::vector<graph::NodeRef> lamps_going_on(graph::GraphBuilder& b, const scene::FrameDescription& d, graph::NodeRef surfaces, std::span<const shadows::CastScenes> scenes, std::uint32_t step,
                                                  bool whole, float opacity, std::optional<graph::NodeRef> /*kept*/) {
  return shadows::add_shares(b, d, surfaces, scenes, step, whole, opacity);
}

class Keyed final {
 public:
  /// Null where no key serves the frame, or none has light that is found by rays. `margin`: how far past the frame the keys see,
  /// a side: one number for all of a film's frames, since it is in the keys' names. `levels`: how many it reads at most, the
  /// coarsest first (levels_for). Throws as LitScenes::of does.
  static std::unique_ptr<Keyed> of(const KeySource&, const LitScenes&, std::uint32_t margin, std::uint32_t levels, const regions::ResourceFn&, const Brought&);
  /// What one key of `nodes` lamps' nodes holds, of a frame of that size with that margin.
  static std::uint64_t bytes_of(std::uint32_t width, std::uint32_t height, std::uint32_t margin, std::uint32_t nodes);
  /// How many levels the products that frames share have room for on a device (loop::ResidentStore::shared_limit), for frames being
  /// drawn together that stand on both sides of a key: with less a key would be made again for each of them, unseen. 0: not even one.
  static std::uint32_t levels_for(std::uint64_t key_bytes, std::uint64_t shared_limit);

  bool lamps = false, round = false;  // which of the light all of its keys tell; a caller that asks for less says so before kept()
  /// The kept light of a view of `d`, whose opaque surfaces are `surfaces`, for the nodes that find the light over the same ones;
  /// made once for a view.
  graph::NodeRef kept(graph::GraphBuilder&, const scene::FrameDescription& d, graph::NodeRef surfaces, std::uint32_t step,
                      std::optional<graph::NodeRef> copies);

  /// For Producers::kept of the frame's own context, whose nodes read the keys.
  const std::shared_ptr<const kept::FrameData>& data() const { return of_.data; }
  /// Once the graph is built: whose data the keys' nodes read, and what is to be resident beside the frame's own.
  void give(const graph::Graph&, std::map<ir::Hash, std::shared_ptr<const regions::FrameContext>>& others,
            std::vector<std::shared_ptr<const loop::ResidentSet>>& residents, sky::KeptViews&) const;

 private:
  struct Of {
    std::shared_ptr<const kept::FrameData> data;
    std::vector<std::size_t> keys;  // data->keys, in `keys_`
    bool lamps = false, round = false;  // whether all of them tell it
  };
  struct Key {
    std::int64_t frame = 0;
    std::shared_ptr<const LitAt> at;
    std::uint32_t coarser = 0;     // the pairs that it is found from
    std::optional<Of> of;          // those; none: it asks for all
    std::optional<sky::Lit> sky;                  // LitAt::sky, of this graph
    std::optional<graph::NodeRef> light;
  };
  struct Reading {
    std::vector<graph::NodeRef> lights;
    std::vector<std::optional<graph::NodeRef>> spans;
  };
  std::size_t add(std::int64_t frame, const LitScenes&, std::uint32_t margin, const regions::ResourceFn&, const Brought&);
  Of data_of(const scene::LightKeysOf&, const LitScenes&, std::uint32_t margin, const regions::ResourceFn&, const Brought&);
  Reading read(graph::GraphBuilder&, const Of&);
  /// Whether the span of a pair is told in the picture of the second: of the finer one, or the later of two alike.
  bool in_second(std::size_t before, std::size_t after) const { return keys_[after].coarser >= keys_[before].coarser; }
  graph::NodeRef light(graph::GraphBuilder&, std::size_t key);
  graph::NodeRef span(graph::GraphBuilder&, std::size_t before, std::size_t after);
  Instants& instants(graph::GraphBuilder&);

  /// The instants between two keys at which their span asks whether something goes by: none where nothing goes farther than the closing reaches.
  const std::vector<std::shared_ptr<const LitAt>>& between(std::int64_t before, std::int64_t after, const LitScenes&, std::uint32_t margin, const regions::ResourceFn&, const Brought&);

  std::shared_ptr<const scene::LightScenes> scenes_;
  std::map<std::pair<std::int64_t, std::int64_t>, std::vector<std::shared_ptr<const LitAt>>> between_;
  std::vector<Key> keys_;       // all that the frame's graph names, a finer one after those that it is found from
  Of of_;                        // the frame's own
  std::optional<Instants> instants_;
  std::map<std::pair<std::size_t, std::size_t>, graph::NodeRef> spans_;
  std::map<std::uint32_t, graph::NodeRef> views_;  // by the surfaces' node
  /// The nodes that read keys, of an instant's picture: they need that instant's data with the keys in it.
  struct Reads {
    graph::NodeRef node;
    std::shared_ptr<const LitAt> at;
    std::shared_ptr<const kept::FrameData> data;
  };
  std::vector<Reads> reads_;
};

}  // namespace palladion::render::source
