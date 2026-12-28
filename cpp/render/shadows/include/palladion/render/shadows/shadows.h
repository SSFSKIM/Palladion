// How much of each lamp arrives at what a view shows: soft shadows, as products of the frame's graph that the shading
// multiplies each lamp by (shaders/shadows/arrives.slang).
//
//   engine.lamp_shares   reads the view's surfaces (engine.surfaces) and the scenes for rays (engine.scene_rays). Of up to
//                        three lamps that cast, in ten bits each, the share of their light that reaches each surface of
//                        each pixel, averaged over the pixel and over the moments the view shows. A frame with more has more
//                        of these nodes. Lamps' colours and amounts are not in it: one that dims asks nothing again.
//
//   engine.placed_light  the same for places that are no pixel's (LightPlace), at sixteen bits: the light of a brush mark as a
//                        whole, at the mark's own place.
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
#include "palladion/render/view3d/card_pictures.h"
#include "palladion/graph/registry.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/scene/description.h"

namespace palladion::render::shadows {

inline constexpr char kLampSharesKind[] = "engine.lamp_shares";
/// The same product for the second view of a shutter, at about a quarter of the cost: each surface takes the light of the
/// first view's where it stood there, and only one that finds none asks rays.
inline constexpr char kLampSharesFromFirst[] = "engine.lamp_shares.from_first";
/// How much of each of up to 64 lamps arrives, as one product (view3d/lit.h, kManySharesForm), of a frame that has
/// view3d::many_lamps: at a price that hangs on how many shadows' edges cross at a place, and not on how many lamps there are.
inline constexpr char kManyLampsKind[] = "engine.many_lamps";
/// The same of a second view, which takes it from the first one's where that had the surface.
inline constexpr char kManyLampsFromFirst[] = "engine.many_lamps.from_first";
/// The product's form, and what its reader takes of it, are view3d/lit.h's.
using view3d::casting_lamps, view3d::kLampChangesForm, view3d::kLampSharesForm, view3d::kMostNodes, view3d::kNodeLamps;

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
                                       std::span<const CastScenes> scenes, std::uint32_t step, bool whole, float opacity = 1);

/// For a second view at `step` whose first, at `from`, has these surfaces and add_shares' `shares` of them, asked `whole`.
/// Both views have the same size, and both products hold the same things: what is seen through as add_shares has it.
std::vector<graph::NodeRef> add_shares_from_first(graph::GraphBuilder&, const scene::FrameDescription&, graph::NodeRef surfaces, std::uint32_t step,
                                                  graph::NodeRef first, std::span<const graph::NodeRef> shares, std::uint32_t from,
                                                  std::span<const CastScenes> scenes, float opacity = 1);

/// The same product once the frame's clouds have kept their part of each lamp's light (view3d/cloud_shade.h): the shares times what
/// the clouds let by to each surface, or that alone where nothing else is in the lamps' way. The clouds stand as the step has them.
/// The second is of engine.many_lamps' product.
inline constexpr char kLampSharesClouds[] = "engine.lamp_shares.clouds", kManyLampsClouds[] = "engine.many_lamps.clouds";
/// Whether a frame has clouds that do: a lamp casts, a cloud is lit, and so is a surface that it can be cast on.
bool clouds_cast(const scene::FrameDescription&);
/// Of a view's `shares`, add_shares' or add_shares_from_first's (or none: then a node for each of view3d::share_nodes, or the one of view3d::many_lamps), those that its
/// readers take. A second view takes its light from the first one's as they were, without the clouds.
std::vector<graph::NodeRef> add_clouds(graph::GraphBuilder&, const scene::FrameDescription&, graph::NodeRef surfaces, std::span<const graph::NodeRef> shares,
                                       std::uint32_t step);

/// The least and the greatest share of each lamp within the shutter, for the surfaces that answer light by colours of their own
/// (scene::answers_light), and for how much of it a share goes from the one to the other, in view3d::kLampChangesForm. A colour that steps
/// over the light is then the mean of what it is at each, where the colour of the mean light would be one that was never there.
inline constexpr char kLampChanges[] = "engine.lamp_changes";
/// The nodes of a view of a blurred frame, one for each of its add_shares', asked `whole`; none where no such surface is or nothing moves.
std::vector<graph::NodeRef> add_changes(graph::GraphBuilder&, const scene::FrameDescription&, graph::NodeRef surfaces, std::span<const graph::NodeRef> shares,
                                        std::span<const CastScenes> scenes, std::uint32_t step);

/// A place that is told its light, in kLightPlacesForm: LightPlacesHead and then `count` of these, by whoever has the places
/// (shaders/shadows/placed.slang).
struct LightPlace {
  float at[3];           // in the frame's space, whose origin is Scene3::origin, at the step of the view
  std::uint32_t normal;  // unit, octahedral, 16 bits a side (surfaces.slang's `octahedral`)
  float clear;           // metres along the normal, on the lamp's side, from where its rays start: what is nearer shades nothing. Of a place with
                         // `sides`, which starts on its plane, instead any number of its own (shaders/shadows/light_place.slang)
  std::uint32_t whose;   // what it moves with over the shutter: 0 nothing; 1 + a draw; kPlaceOfCopy | a copy, as engine.copies counts; ~0: not asked;
                         // or a sheet's of a moment (shaders/shadows/light_place.slang)
  std::uint32_t sides[2];  // 0, or the two sides of the piece of a plane that it stands for (shaders/shadows/light_place.slang)
};
static_assert(sizeof(LightPlace) == 32);
struct LightPlacesHead {
  std::uint32_t groups[3];  // of 64 places, a dispatch's arguments: {(count + 63) / 64, 1, 1}
  std::uint32_t count, room;  // those asked for, and how many the list holds: with more the frame is drawn again
  std::uint32_t slots;        // of a table that the list's maker keeps for itself (merge_places.slang)
  std::uint32_t rays, pad;    // `rays`: 0, or how many each place and lamp has at first, and where those disagree << 16, multiples of 32
};
static_assert(sizeof(LightPlacesHead) == 32);
inline constexpr std::uint32_t kPlaceOfCopy = 1u << 30;
using view3d::kLightPlacesForm, view3d::kPlacedLightForm;
inline constexpr char kPlacedLight[] = "engine.placed_light";

/// Adds the nodes that say how much of each lamp arrives at a product's places, in the same order and number as add_shares', for a
/// frame that casts(): two words a place, 16 bits a lamp of the node, 65535 for all of its light. As seen from the lamp's side: a
/// place whose normal looks away from the lamp's middle is asked by the other. `step` and `whole` as add_shares has them, but the
/// place moves with what it is `whose`. Which lamps are for that thing is not asked here: its reader knows (Scene3::draw_lamps). `expected`: how many places there may be, or a guess; a frame with more is drawn again.
///
/// Every place asks the same points of a lamp, whatever its number: the light of one hangs on nothing but itself and what casts.
std::vector<graph::NodeRef> add_placed_light(graph::GraphBuilder&, const scene::FrameDescription&, graph::NodeRef places,
                                             std::span<const CastScenes> scenes, std::uint32_t step, bool whole, std::uint32_t expected);

/// Where the light is asked on the cards of a sharp frame that stand in light and are read as pictures (view3d::CardPictures::sheets), both in
/// kLightPlacesForm: the corners of the frame's tiles of 8 x 8 pixels over which each lies, for a tile's worth of it; and of the tiles that
/// those can't answer for, where a shadow's edge is narrow or passes through, the pixels, with a table that says which (shaders/view3d/sheet.slang).
inline constexpr char kSheetCells[] = "engine.sheet_light.cells", kSheetPixels[] = "engine.sheet_light.pixels";
/// Those two and what add_placed_light says of each: engine.lit3d's last port. `cards`: the pictures' nodes; `seen`: the view's
/// kDrawnSurfaces; `scenes` as add_shares has them. Nothing for a frame whose lamps are too many or too different to be asked at places:
/// all of their light arrives on its cards.
std::vector<graph::Input> add_sheet_light(graph::GraphBuilder&, const scene::FrameDescription&, const view3d::CardPictures& pictures, const std::vector<graph::Input>& cards,
                                          graph::NodeRef seen, std::span<const CastScenes> scenes, std::uint32_t step, bool whole);

/// The same of a frame with a shutter (CardPictures::swept): the places at each of its eight moments, and what the light there makes of paper
/// (view3d::add_sheet_paper), for engine.shutter.lookup's last port: the light at the corners, the pixels' places, and the light at those.
/// `scenes` as add_shares has them, or none; `light`: the step whose lamps shine.
inline constexpr char kSweptCells[] = "engine.sheet_light.swept.cells", kSweptPixels[] = "engine.sheet_light.swept.pixels";
std::vector<graph::Input> add_swept_light(graph::GraphBuilder&, const scene::FrameDescription&, const view3d::CardPictures& pictures, const std::vector<graph::Input>& cards,
                                          std::span<const CastScenes> scenes, std::uint32_t step, std::uint32_t light);

/// The kinds and their implementations. After view3d::register_lit_kind and rays::register_rays.
void register_shadows(graph::Registry&);

}  // namespace palladion::render::shadows
