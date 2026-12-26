// How much of each lamp arrives at what a view shows: soft shadows, as products of the frame's graph that the shading
// multiplies each lamp by (shaders/shadows/arrives.slang).
//
//   engine.lamp_shares   reads the view's surfaces (engine.surfaces) and the scenes for rays (engine.scene_rays). Of up to
//                        three lamps that cast, in ten bits each, the share of their light that reaches each surface of
//                        each pixel, averaged over the pixel and over the moments the view shows. A frame with more has more
//                        of these nodes. Lamps' colours and amounts are not in it: one that dims asks nothing again.
//
// What casts: scene-referred surfaces with casts_shadows, translucent ones by what they take. Ink neither casts nor
// receives. What stands in this way of a lamp is in the graph only where a lamp and a surface cast (casts), so any other
// frame has nothing of it.
//
// Its implementations trace rays that neighbours share (shaders/shadows/shared_rays.slang) and need a device with rays: a
// registry for one without holds none (register_shadows is not called), and a frame there is drawn without them, which the
// job says.
//
// The product is the same bytes wherever and beside whatever it is made: it reads this frame alone, and no answer hangs on
// the order of threads. The records of `rest` lie where the surfaces' own do, which is any order; read them by the index.
#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/scene/description.h"

namespace palladion::render::shadows {

inline constexpr char kLampSharesKind[] = "engine.lamp_shares";
/// The same product for the second view of a shutter, at about a quarter of the cost: each surface takes the light of the
/// first view's where it stood there, and only one that finds none asks rays.
inline constexpr char kLampSharesFromFirst[] = "engine.lamp_shares.from_first";
inline constexpr char kCoarser[] = "engine.surfaces.coarser", kJoins[] = "engine.surfaces.joins", kJoinsForm[] = "surface_joins.v1", kLampSharesFromCoarser[] = "engine.lamp_shares.from_coarser";
/// The product's form, and what its reader takes of it, are view3d/lit.h's.
using view3d::casting_lamps, view3d::kLampSharesForm, view3d::kMostNodes, view3d::kNodeLamps;

/// Whether a frame is drawn with shadows, which is a matter of its lamps alone: one has casts_shadows, and a surface is
/// there to be lit. Whether anything is in its light does not count, or the picture would change as the first thing comes.
bool shadowed(const scene::FrameDescription&);
/// Whether anything of a frame is in shadow: a lamp that casts gives light, and a surface casts.
bool casts(const scene::FrameDescription&);

/// How many rays a surface asks for each lamp: those that it shares with neighbours (2 or 4), and those of its own where it
/// has none to share with. It is the preset's choice, by the group that it names for the kind: kRays, the first where a
/// preset names none. Two are as near to many as four where an edge is wide and the filter's window holds 64 pixels; in tiles
/// whose window holds few, every surface asks four whatever is chosen, or dots show along the edge.
struct Rays {
  std::uint32_t shared, own;
};
inline constexpr Rays kRays[] = {{2, 16}, {4, 16}, {4, 32}, {2, 8}};
// The first point of every pixel in a block of 4 x 4 lies on one side of the lamp: one ray alone would darken or lighten a
// whole soft edge.
static_assert([] {
  for (const Rays& r : kRays)
    if (r.shared != 2 && r.shared != 4) return false;
  return true;
}());
/// A Mac's quick look (the preset "preview"; finished files keep the first). Eight of its own instead of sixteen: a few hundred
/// pixels of 1080p more than 8 codes off what many rays find, which no eye told from sixteen.
inline constexpr Rays kQuickRays = kRays[3];
std::string group_of(const Rays&);  // "shared_rays.2.16"

/// The rays::Scenes of one of these nodes as nodes of the graph; neither where nothing is in its lamps' way.
struct CastScenes {
  std::optional<graph::NodeRef> opaque, translucent;
  std::optional<graph::NodeRef> copies;  // of a frame with copies: the view's engine.copies, which says where each one stands
};
CastScenes add_scenes(graph::GraphBuilder&, const rays::Scenes&);
/// What stands in the way of each of a frame's nodes (view3d::share_nodes): of lamps with the same things in their way it
/// is one scene, by the same pointers. One node's at least in a frame that casts(), and all may be empty.
std::vector<rays::Scenes> scenes_of(const std::shared_ptr<const scene::FrameDescription>&, std::uint32_t steps, const rays::Casters::Choice&);

/// Adds the nodes of a frame that casts(), for the view at 3D step `step`, as that step has everything; or, `whole`, the mean
/// over the shutter, of the surfaces that the view shows: each of a surface's rays is of one of kMoments moments, and at that
/// moment the lamp, the surface and what is in its way are where they were then. So a shadow that passes over a floor is
/// drawn out on it, and what a moving thing carries with it stays sharp there. A surface whose shape changes stays as the
/// view has it.
/// By view3d::share_nodes, as `scenes` are: engine.lit3d's list.
/// `opacity`: the most of any of these surfaces, where they are what is translucent (0 to 1): a thin veil asks fewer rays.
/// Throws std::invalid_argument where that cannot be drawn: of a single step, where a shutter has more than kMoments.
std::vector<graph::NodeRef> add_shares(graph::GraphBuilder&, const scene::FrameDescription&, graph::NodeRef surfaces,
                                       std::span<const CastScenes> scenes, std::uint32_t step, bool whole, float opacity = 1, std::uint32_t by = 1);

/// For a second view at `step` whose first, at `from`, has these surfaces and add_shares' `shares` of them, asked `whole`.
/// Both views have the same size, and both products hold the same things: what is seen through as add_shares has it.
std::vector<graph::NodeRef> add_shares_from_first(graph::GraphBuilder&, const scene::FrameDescription&, graph::NodeRef surfaces, std::uint32_t step,
                                                  graph::NodeRef first, std::span<const graph::NodeRef> shares, std::uint32_t from,
                                                  std::span<const CastScenes> scenes, float opacity = 1, std::uint32_t by = 1);

/// The view's surfaces at half its size each way, as a product like theirs, whose shares (add_shares, `by` 2) are then asked
/// at a quarter of the places; and what the view takes of them: each surface the light between the pixels about it there, and
/// by rays of its own what lies on an edge too narrow for them.
/// `answers`: of the view's surfaces those that have their light already (view3d::kLightAnswers), which ask for none.
graph::NodeRef add_coarser(graph::GraphBuilder&, const scene::FrameDescription&, graph::NodeRef surfaces, std::uint32_t step);
graph::NodeRef add_joins(graph::GraphBuilder&, const scene::FrameDescription&, graph::NodeRef surfaces, graph::NodeRef coarser, std::uint32_t step);
std::vector<graph::NodeRef> add_shares_from_coarser(graph::GraphBuilder&, const scene::FrameDescription&, graph::NodeRef surfaces, graph::NodeRef coarser,
                                                    std::span<const graph::NodeRef> shares, std::span<const CastScenes> scenes, std::uint32_t step, bool whole,
                                                    float opacity = 1, std::optional<graph::NodeRef> answers = {});

/// The kinds and their implementations. After view3d::register_lit_kind and rays::register_rays.
void register_shadows(graph::Registry&);

}  // namespace palladion::render::shadows
