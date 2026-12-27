// Another instant of a scene in a frame's graph, for the light that is kept from it (scene/light_scene.h): the surfaces a
// camera saw then, and what stood in its lamps' way. Which nodes ask for the light, and how a frame reads it, is their own.
//
//   std::shared_ptr<const LitAt> key = scenes.of(light_scenes.at(frame), margin, resources, brought);
//   Instants instants(b);                                  // of one frame's graph
//   const NodeRef seen = instants.surfaces(key);
//   const auto shares = instants.within(key, [&] {         // whatever is added in here is of that instant's data and size
//     return shadows::add_shares(b, *key->description, seen, instants.scenes(key), 0, false); });
//   ...                                                    // once the graph is built:
//   instants.give(graph, described.others, residents);
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/preset.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/loop/residency.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/sky/sky.h"
#include "palladion/render/source/package.h"
#include "palladion/render/traced/traced.h"
#include "palladion/scene/light_scene.h"

namespace palladion::render::source {

/// One instant, prepared for the GPU once for all the frames that read it. It holds what it reads in resident memory by a
/// set of its own.
struct LitAt {
  std::shared_ptr<const scene::FrameDescription> description;  // LightScene::seen, wider by the margin, and what cuts leave filled
  scene::Vec3d origin{};                                       // LightScene::origin
  std::uint32_t margin = 0;
  std::array<std::uint32_t, 2> size{};                       // the frame's, and the margin on each side
  std::shared_ptr<const graph::ResolvedPreset> preset;       // the job's, at that size and sharp
  std::vector<rays::Scenes> casters;                         // by view3d::share_nodes; none: nothing is in any lamp's way
  /// What its light from all round is asked by, to be copied for each graph; none: no such light falls on it, or nothing is in its way.
  std::optional<sky::Lit> sky;
  /// Of a scene for the light that arrives (scene::LightOf::Arriving), in place of both: what that is followed through; none: it shows no surface.
  std::optional<traced::Things> things;
  std::shared_ptr<const exprnodes::Package> formulas;        // Brought::formulas
  std::shared_ptr<const shapes::Residents> samples;          // of its shapes over time; none without
  std::shared_ptr<const regions::FrameContext> context;      // of every node of it
  std::shared_ptr<const loop::ResidentSet> residents;
};

/// Makes them, for frames of one size. Any thread.
class LitScenes final {
 public:
  LitScenes(std::shared_ptr<const graph::RegistrySnapshot> registry, std::shared_ptr<const graph::ResolvedPreset> preset,
            std::shared_ptr<loop::ResidentStore> store, std::shared_ptr<cuts::Faced> cuts);
  ~LitScenes();
  /// The last ones are kept, by what they show: a scene that comes again is not made again. Null for a null scene. Throws what
  /// the frame itself would be refused for, by std::invalid_argument or std::runtime_error.
  std::shared_ptr<const LitAt> of(const std::shared_ptr<const scene::LightScene>& scene, std::uint32_t margin,
                                  const regions::ResourceFn& resources, const Brought& brought, scene::LightOf what = scene::LightOf::Shares) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> i_;
};

/// The other instants in the graph of one frame. `b` outlives it.
class Instants final {
 public:
  explicit Instants(graph::GraphBuilder& b) : b_(b) {}

  /// Its surfaces given as a formula, its copies, and what its camera sees of all: each once in the graph.
  std::span<const graph::Input> formulas(const std::shared_ptr<const LitAt>&);
  graph::NodeRef surfaces(const std::shared_ptr<const LitAt>&);
  std::optional<graph::NodeRef> copies(const std::shared_ptr<const LitAt>&);  // its engine.copies, where it has some
  /// By view3d::share_nodes, for shadows::add_shares.
  std::span<const shadows::CastScenes> scenes(const std::shared_ptr<const LitAt>&);

  /// What `add` adds is of that instant's data and has its picture's size. One may stand in another: the inner one's are its own.
  template <class F>
  auto within(const std::shared_ptr<const LitAt>& at, F&& add) {
    const graph::Sized sized(b_, at->size);
    const Mark mark(*this, at);
    return add();
  }

  /// Once the graph is built: whose data each node reads, and what is to be resident beside the frame's own.
  void give(const graph::Graph&, std::map<ir::Hash, std::shared_ptr<const regions::FrameContext>>& others,
            std::vector<std::shared_ptr<const loop::ResidentSet>>& residents) const;
  bool any() const { return !of_.empty(); }

 private:
  struct Of {
    std::optional<std::vector<graph::Input>> formulas;
    std::optional<graph::NodeRef> copies, surfaces;
    std::optional<std::vector<shadows::CastScenes>> scenes;
  };
  struct Mark {
    Mark(Instants& all, const std::shared_ptr<const LitAt>& of) : all(all), of(of), first(all.b_.count()) {}
    ~Mark() {
      for (std::uint32_t n = first; n < all.b_.count(); ++n) all.of_.emplace(n, of);
    }
    Instants& all;
    const std::shared_ptr<const LitAt>& of;
    const std::uint32_t first;
  };
  graph::GraphBuilder& b_;
  std::map<std::uint32_t, std::shared_ptr<const LitAt>> of_;  // by what was added
  std::map<std::shared_ptr<const LitAt>, Of> made_;
};

}  // namespace palladion::render::source
