// The light from all round: how much of a sky's and of a fill's arrives at each surface that a view shows, with what
// stands in its way, by rays over the surface's half sphere (shaders/sky/around.slang).
//
// A sky is three lights, from overhead, from the horizon and from the ground, and a fill is one more that only near things
// darken (Around::reach). What arrives of each is kept apart from their colours, so that these change at no cost.
//
// Where the light comes from. What stands still is lit in key views, a few instants of the scene that follow from the
// scene alone (scene::Around): each is a view of the still things, smaller than the frame, whose light is a product of its
// own (kKeyLight) under a key of its own inputs: what stands still, the camera there, the sides and the rays. A frame
// takes from the one before it and the one after, by plane and normal, and mixes the two by its time; where neither shows
// a surface it asks for itself. What moves asks for itself too, and so do the still surfaces near it, for how much it takes
// from them: in a node of its own (kSkyNow) at every second of a key view's pixels each way, which the second view of a blurred frame takes
// from as well, each thing from where it was in the first. So a frame's light is a function of the frame, whoever draws it and whatever is still kept.
//
//   const Lit lit = Lit::of(description, preset, bytes);  // throws std::invalid_argument for one that cannot be drawn
//   roots.around = [&](GraphBuilder& b, NodeRef surfaces, std::uint32_t step, bool whole, float opacity, bool nearest, const FirstView* first) { return lit.add(b, surfaces, step, whole, opacity, nearest, first); };
//   ... build the graph, make the frame's data, then
//   described.others = lit.contexts(graph, view, resources, formulas, rows, shaders, samples, kept);
//
// The kinds are Vulkan's alone, on a device with rays.
#pragma once
#include <array>
#include <algorithm>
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
#include "palladion/render/shapes/shapes.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/description.h"

namespace palladion::render::exprnodes { class Package; }
namespace palladion::render::package { class FrameData; }

namespace palladion::render::sky {

/// A key view's product. Inputs: the key view's surfaces (view3d::key_surfaces) and the structure of what stands still.
///   pixels  words  a pixel's first surface, as engine.surfaces' k, and what arrives there, as view3d::kAroundForm's `rest`
///                  (around.slang, KeyPixel)
///   rest    words  by pixel, where its other surfaces begin; then those, k and all of that, six words each
///   cells   words  by 4 x 4 pixels, what a frame needs of them where the light changes evenly (around.slang, KeyPatch)
inline constexpr char kKeyLight[] = "engine.key_light";
inline constexpr char kKeyForm[] = "key_light.v4";
enum KeyComponent : std::uint32_t { KeyPixels, KeyRest, KeyCells };
/// Of what moves in a view, in view3d::kAroundForm, its raster half a key view's: what it takes from a still surface near it,
/// or what arrives at a moving one, as the part of each light that an open surface there has. Inputs: the view's surfaces,
/// and the structures of all that is in the light's way (rays::Casters), of what moves of it and of what
/// does not.
inline constexpr char kSkyNow[] = "engine.sky_now";
/// A frame's, in view3d::kKnottedForm, for engine.lit3d. Inputs: its surfaces; the structure of all that is in the way; its
/// key views' light; where something moves, a kSkyNow's, and the surfaces that this is of where they are not the first.
/// Or, by another node that has the light of most of the view's places (kept.h), that node's product alone: then it asks for
/// the places that it is told of, and has the rest from there.
inline constexpr char kSkyLight[] = "engine.sky_light";
/// The same for a view that many frames go on from, whose preset is its own.
inline constexpr char kSkyLightOfKey[] = "engine.sky_light.of_key";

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
/// A Mac's quick look (the preset "preview"; finished files keep the others): the key views', what moves in it, and what its
/// frames ask for themselves. On an M2 Pro such a key view costs 60 to 70 ms, where 1080.4.16 costs 170 to 180. A quarter's
/// costs 20 to 30, and leaves so much to the frames, which ask for all that it does not show, that each takes 10 to 15 ms longer.
inline constexpr Quality kQuickKeyQuality = kQualities[3], kQuickNowQuality = kQualities[9], kQuickQuality = kQualities[10];
std::string group_of(const Quality&);  // "1080.4.16"
/// What the frame's sides are divided by under a preset, by `kind`'s lines: kKeyLight's for the key views, kSkyNow's for what
/// moves, which is asked about at every second pixel each way of such a view.
std::uint32_t divide_of(const graph::ResolvedPreset&, const char* kind);

struct KeptViews;

/// What is in the way of a frame's light from all round, each null where it holds nothing; without `all` nothing is.
struct Casting {
  std::shared_ptr<const rays::Casters> all, moving, still;  // where nothing moves, `still` is `all`
  bool moves = false;
  std::vector<std::shared_ptr<const rays::Casters>> keys;  // by Around::keys: what stands in each
  /// `bytes`: rays::Casters::Choice's. As the lamps' scenes have it, so that all of them share the meshes' structures.
  static Casting of(const std::shared_ptr<const scene::FrameDescription>&, std::uint32_t steps, const std::function<std::size_t(const ir::Hash&)>& bytes);
};

class Lit {
 public:
  /// Of a frame with an Around. `bytes`: Casting's.
  static Lit of(std::shared_ptr<const scene::FrameDescription>, const graph::ResolvedPreset&, const std::function<std::size_t(const ir::Hash&)>& bytes);
  struct Goes {
    graph::NodeRef kept;
    std::uint32_t nodes = 0;  // of the lamps' shares, whose sections of what is asked come first in it
    bool key = false;
  };
  /// The node of a view over `surfaces`, an engine.surfaces or one of the like; none where nothing is in any light's way.
  /// `opacity`: the most of any of these surfaces: a thin veil asks fewer rays. `nearest`: they are a view's nearest see-through
  /// ones, which no key view shows: they take nothing from one.
  /// `goes`: what this light goes on from, an engine.light_kept over the same surfaces; then no key view is looked up, and
  /// nothing is asked about what moves by itself. `key`: many frames will read it (kSkyLightOfKey).
  /// `first`: the view of the same frame whose kSkyNow is to be taken from, for the second of a blurred one. `copies`: of a
  /// frame with copies, the view's engine.copies.
  std::optional<graph::NodeRef> add(graph::GraphBuilder&, graph::NodeRef surfaces, std::uint32_t step, bool whole, float opacity = 1, bool nearest = false,
                                    const graph::TodayRoots::FirstView* first = nullptr, std::optional<graph::NodeRef> copies = {}, std::optional<Goes> goes = {});
  bool asks() const { return all_ != nullptr; }  // whether anything is in the way of this light at all
  /// All of the light at `surfaces`, a whole view of a scene that stands still, by a key view's many rays: in kKeyForm. None where
  /// nothing is in any light's way.
  std::optional<graph::NodeRef> whole(graph::GraphBuilder&, graph::NodeRef surfaces);
  /// mirror.h's node, for the opaque surfaces of a view of which `add` made `around`; none where nothing in the frame is polished
  /// enough. `formulas`: the frame's surfaces given as a formula. `shares`: the view's products of its lamps' shares. `light`: the step whose light it is; `whole`: as `add` had it.
  /// `casters`: by view3d::share_nodes, the scenes of what throws these lamps' shadows, opaque and not, where there are. All of a frame's views read the record
  /// that the first one asked for makes, those of another step one of their own before it, and where the preset has a group for graph::kRecord those of the frames beside it.
  std::optional<graph::NodeRef> mirror(graph::GraphBuilder&, const std::vector<graph::Input>& formulas, graph::NodeRef surfaces, const std::vector<graph::Input>& shares, graph::NodeRef around, const std::vector<graph::Input>& materials,
                                       std::uint32_t step, std::uint32_t light, bool whole, std::span<const std::array<std::optional<graph::NodeRef>, 2>> casters = {});
  /// Who finds the light that comes to a view's places (view3d/arrived.h), and what of it is known already.
  struct Arriving {
    std::optional<graph::NodeRef> found;  // another maker's product of these surfaces in view3d::kArrivedForm, of gather_cell's cells; none: kGather finds it
    std::optional<graph::NodeRef> kept;   // an engine.arrived_kept of these surfaces (kept/arrived.h): then only what it leaves is asked, and `found` has no more
  };
  /// How a view's surfaces are lit from their lamps and the sky, which spares rays that meet what the view shows. A view that has none of it is lit anew there.
  struct Lighted {
    std::vector<graph::Input> shares;
    std::optional<graph::NodeRef> around;
    std::vector<graph::Input> materials;
  };
  /// The light that comes to the view's places, whole and joined; none where the preset names no group for kGather and nobody else found it.
  std::optional<graph::NodeRef> places(graph::GraphBuilder&, const std::vector<graph::Input>& formulas, graph::NodeRef surfaces, const Lighted&, std::uint32_t step, std::uint32_t light, bool whole,
                                       std::span<const std::array<std::optional<graph::NodeRef>, 2>> casters, const Arriving&);
  /// gather.h's kArrivedSeen of the same, which engine.lit3d takes beside the mirror's; none where `places` is none.
  std::optional<graph::NodeRef> arrived(graph::GraphBuilder&, const std::vector<graph::Input>& formulas, graph::NodeRef surfaces, const std::vector<graph::Input>& shares, graph::NodeRef around, const std::vector<graph::Input>& materials,
                                        std::uint32_t step, std::uint32_t light, bool whole, std::span<const std::array<std::optional<graph::NodeRef>, 2>> casters = {}, const Arriving& = {});
  /// The data of the nodes that are not made from the frame's own (loop::Described::others), once the graph is built.
  /// `formulas`: the scene's, for the key views' own surfaces; `rows`: the values of the frame's tables, the key views' among them, or none. `kept`: the key views' data by what they are of, for frames near one another to share.
  /// What stands in this light's way, for Producers::around; none where no node of `mirror`'s reads it.
  std::shared_ptr<const rays::FrameData> around(const std::shared_ptr<const view3d::FrameData>& view) const;
  using Contexts = std::map<ir::Hash, std::shared_ptr<const regions::FrameContext>>;
  Contexts contexts(const graph::Graph&, const std::shared_ptr<const view3d::FrameData>& view, const regions::ResourceFn&,
                    const std::shared_ptr<const exprnodes::Package>& formulas, const std::shared_ptr<const rows::FrameData>& rows,
                    const std::shared_ptr<const package::FrameData>& shaders, const std::shared_ptr<const shapes::Residents>& samples, KeptViews&) const;

 private:
  struct Key {
    std::shared_ptr<const scene::FrameDescription> seen;
    std::shared_ptr<const rays::Casters> casters;
    std::vector<graph::Input> formulas;
    std::optional<graph::NodeRef> surfaces, scene, light;
  };
  struct Moving {
    graph::NodeRef light, surfaces;
    std::uint32_t step = 0;
  };
  std::shared_ptr<const scene::FrameDescription> d_;
  schema::PresetSettingsT settings_;
  std::uint32_t divide_ = 1, by_ = 2;  // a pixel of a key view and of what moves, in the frame's
  std::shared_ptr<const rays::Casters> all_, moving_, still_;  // Casting's
  bool moved_ = false;
  std::vector<Key> keys_;
  std::map<std::uint32_t, Moving> now_;  // by the surfaces' node
  std::optional<graph::NodeRef> all_at_, moving_at_, still_at_;
  std::optional<std::pair<graph::NodeRef, std::uint32_t>> record_;  // mirror's, and the step that it is of
  bool beside_ = false, gathers_ = false, gathered_ = false;  // `gathers_`: the preset has a group for kGather; `gathered_`: some node of it was asked for
};

/// The last key views' data. Thread-safe.
struct KeptViews {
  std::shared_ptr<const regions::FrameContext> get(const ir::Hash&, const std::function<std::shared_ptr<const regions::FrameContext>()>& make);
  void beside(std::size_t scenes) {  // a frame shows so many, each with key views of its own
    const std::lock_guard lock(m_);
    most_ = std::max(most_, kKept * scenes);
  }

 private:
  static constexpr std::size_t kKept = 6;
  std::size_t most_ = kKept;
  struct Entry {
    ir::Hash what;
    std::shared_ptr<const regions::FrameContext> data;
  };
  std::mutex m_;
  std::vector<Entry> last_;  // the last used last
};

/// The kinds and their implementation, and engine.light_kept's form; after register_lit_kind and register_rays.
void register_sky(graph::Registry&);

}  // namespace palladion::render::sky
