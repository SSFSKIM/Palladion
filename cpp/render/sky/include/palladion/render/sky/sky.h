// The light from all round: how much of a sky's and of a fill's arrives at each surface that a view shows, with what
// stands in its way, by rays over the surface's half sphere (shaders/sky/around.slang).
//
// A sky is three lights, from overhead, from the horizon and from the ground, and a fill is one more that only near things
// darken (Around::reach). What arrives of each is kept apart from their colours, so that these change at no cost.
//
// Where the light comes from. The scene is lit in key views, a few instants of it that follow from the scene alone
// (scene::Around): each is a view of all that is there then, smaller than a large frame, whose light is a product of its own
// (kKeyLight) under a key of its own inputs: what stands there, the camera, the sides and the rays. A frame takes from the one
// before it and the one after, each at the place on its thing where a surface is now, whether that moves or not, by plane and
// normal, and mixes the two by its time. That is right where what a surface sees goes evenly from the one to the other. Where
// something passes near it in between, or neither view shows it, it asks for itself. What passes near is told by the movers'
// boxes at the three times (boxes_of, frame.h). See-through surfaces are in no key view and ask in a node of their own
// (kSkyNow), at every second of a key view's pixels each way, which the second view of a blurred frame takes from as well.
// So a frame's light is a function of the frame, whoever draws it and whatever is still kept.
//
//   const Lit lit = Lit::of(description, preset, bytes);  // throws std::invalid_argument for one that cannot be drawn
//   roots.around = [&](GraphBuilder& b, NodeRef surfaces, std::uint32_t step, bool whole, float opacity, bool nearest, const FirstView* first) { return lit.add(b, surfaces, step, whole, opacity, nearest, first); };
//   ... build the graph, make the frame's data, then
//   described.others = lit.contexts(graph, view, resources, formulas, rows, kept);
//
// The kinds are Vulkan's alone, on a device with rays.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/registry.h"
#include "palladion/graph/today.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/description.h"

namespace palladion::render::exprnodes { class Package; }

namespace palladion::render::sky {

/// A key view's product. Inputs: the key view's surfaces (view3d::key_surfaces) and the structure of what is there.
///   pixels  words  a pixel's first surface, as engine.surfaces' k, and what arrives there, as view3d::kAroundForm's `rest`
///                  (around.slang, KeyPixel)
///   rest    words  by pixel, where its other surfaces begin; then those, k and all of that, six words each
///   cells   words  by 4 x 4 pixels, what a frame needs of them where the light changes evenly (around.slang, KeyPatch)
inline constexpr char kKeyLight[] = "engine.key_light";
inline constexpr char kKeyForm[] = "key_light.v4";
enum KeyComponent : std::uint32_t { KeyPixels, KeyRest, KeyCells };
/// Of a view's nearest see-through surfaces, in view3d::kAroundForm, its raster half a key view's: what arrives at them, as the
/// part of each light that an open surface there has. Inputs: those surfaces, and the structure of all that is in the
/// light's way (rays::Casters), twice, by which this kind of node is told from a key view's.
inline constexpr char kSkyNow[] = "engine.sky_now";
/// A frame's, in view3d::kKnottedForm, for engine.lit3d. Inputs: its surfaces; the structure of all that is in the way; its
/// key views' light; of see-through ones, a kSkyNow's instead, and the surfaces that this is of where they are not the node's own; of a scene
/// with copies, where they stand, and the rows they stand by in the key views (rows::kKind).
inline constexpr char kSkyLight[] = "engine.sky_light";

/// How fine: a key view has the frame's sides divided by the whole number that brings its height nearest to `lines` (0: the
/// frame's own); a surface asks `shared` rays, which its neighbours use too,
/// or `own` where it has none to share with. The preset's choice, by the groups that it names for the three kinds: kKeyQuality
/// for the key views' and kQualities' first for the others where it names none. `lines` is nothing to kSkyLight.
struct Quality {
  std::uint32_t lines, shared, own;
};
inline constexpr Quality kQualities[] = {{1080, 4, 16}, {1080, 4, 32}, {0, 4, 16}, {540, 4, 16}, {1080, 8, 64}, {1080, 2, 16}, {1080, 8, 256}, {1080, 16, 256}, {1080, 32, 256}, {270, 2, 8}, {1080, 2, 8}};
/// A key view serves the many frames about it, and is worth more rays than what a frame asks for itself.
inline constexpr Quality kKeyQuality = kQualities[6];
/// A Mac's quick look (the preset "preview"; finished files keep the others): the key views', what see-through surfaces have, and what its
/// frames ask for themselves. On an M2 Pro such a key view costs 60 to 70 ms, where 1080.4.16 costs 170 to 180. A quarter's
/// costs 20 to 30, and leaves so much to the frames, which ask for all that it does not show, that each takes 10 to 15 ms longer.
inline constexpr Quality kQuickKeyQuality = kQualities[3], kQuickNowQuality = kQualities[9], kQuickQuality = kQualities[10];
std::string group_of(const Quality&);  // "1080.4.16"
/// What the frame's sides are divided by under a preset, by `kind`'s lines: kKeyLight's for the key views, kSkyNow's for
/// see-through surfaces, which are asked about at every second pixel each way of such a view.
std::uint32_t divide_of(const graph::ResolvedPreset&, const char* kind);

struct KeptViews;

/// What is in the way of a frame's light from all round, each null where it holds nothing; without `all` nothing is.
struct Casting {
  std::shared_ptr<const rays::Casters> all;
  std::vector<std::shared_ptr<const rays::Casters>> keys;  // by Around::keys: what stands in each; none where one holds nothing
  /// `bytes`: rays::Casters::Choice's. As the lamps' scenes have it, so that all of them share the meshes' structures.
  static Casting of(const std::shared_ptr<const scene::FrameDescription>&, std::uint32_t steps, const std::function<std::size_t(const ir::Hash&)>& bytes);
};

class Lit {
 public:
  /// Of a frame with an Around. `bytes`: Casting's.
  static Lit of(std::shared_ptr<const scene::FrameDescription>, const graph::ResolvedPreset&, const std::function<std::size_t(const ir::Hash&)>& bytes);
  /// The node of a view over `surfaces`, an engine.surfaces or one of the like; none where nothing is in any light's way.
  /// `opacity`: the most of any of these surfaces: a thin veil asks fewer rays. `nearest`: they are a view's nearest see-through
  /// ones, which no key view shows: they take nothing from one.
  /// `first`: the view of the same frame whose kSkyNow is to be taken from, for the second of a blurred one. `copies`: of a
  /// frame with copies, the view's engine.copies.
  std::optional<graph::NodeRef> add(graph::GraphBuilder&, graph::NodeRef surfaces, std::uint32_t step, bool whole, float opacity = 1, bool nearest = false,
                                    const graph::TodayRoots::FirstView* first = nullptr, std::optional<graph::NodeRef> copies = {});
  /// The data of the nodes that are not made from the frame's own (loop::Described::others), once the graph is built.
  /// `formulas`: the scene's, for the key views' own surfaces; `rows`: the values of the frame's tables, the key views' among them, or none. `kept`: the key views' data by what they are of, for frames near one another to share.
  using Contexts = std::map<ir::Hash, std::shared_ptr<const regions::FrameContext>>;
  Contexts contexts(const graph::Graph&, const std::shared_ptr<const view3d::FrameData>& view, const regions::ResourceFn&,
                    const std::shared_ptr<const exprnodes::Package>& formulas, const std::shared_ptr<const rows::FrameData>& rows, KeptViews&) const;

 private:
  struct Key {
    std::shared_ptr<const scene::FrameDescription> seen;
    std::shared_ptr<const rays::Casters> casters;
    std::vector<graph::Input> formulas;
    std::optional<graph::NodeRef> surfaces, scene, light;
  };
  struct Front {
    graph::NodeRef light, surfaces;
    std::uint32_t step = 0;
  };
  std::shared_ptr<const scene::FrameDescription> d_;
  schema::PresetSettingsT settings_;
  std::uint32_t divide_ = 1, by_ = 2;  // a pixel of a key view and of a kSkyNow's, in the frame's
  std::shared_ptr<const rays::Casters> all_;  // Casting's
  std::vector<Key> keys_;
  std::map<std::uint32_t, Front> now_;  // by the surfaces' node
  std::optional<graph::NodeRef> all_at_;
};

/// The last key views' data. Thread-safe.
struct KeptViews {
  std::shared_ptr<const regions::FrameContext> get(const ir::Hash&, const std::function<std::shared_ptr<const regions::FrameContext>()>& make);

 private:
  struct Entry {
    ir::Hash what;
    std::shared_ptr<const regions::FrameContext> data;
  };
  std::mutex m_;
  std::vector<Entry> last_;  // the last used last
};

/// The kinds and their implementation; after register_lit_kind and register_rays.
void register_sky(graph::Registry&);

}  // namespace palladion::render::sky
