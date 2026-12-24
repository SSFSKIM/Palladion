// The picture of a frame that moves, from two 3D views instead of one for every shutter step: each pixel's light at several
// instants of the shutter is looked up in the view nearest in time, at the place the surface seen there comes from
// (shaders/regions/shutter.slang; perf/tools/motionblur has the method's study).
//
//   engine.shutter   the background, frame size and look, as engine.composite has them; the view's and the scene's hashes, as
//                    engine.view3d; the steps that the description has. It reads the scene's surfaces given as a formula
//                    and one overlay that holds through the shutter, or none, or one for each step.
//
// The two views are the node's own: it draws each in the middle of its half of the shutter, with a margin round the frame
// for what comes into it, and beside the light keeps each pixel's motion and depth. A tile in which nothing moves is the
// first view's, its samples under the overlay's as in a frame of one step, so that a held part of a shot stays as it is
// when something else begins to move. For the few pixels where something that neither view shows is seen in between, as
// behind a cube that passes, the first view is drawn once more, in their tiles alone, without each pixel's nearest object.
// One case stays wrong: what comes out from behind something still and shows only before the first view's instant or after
// the second's, where both have the background. No pixel there knows of it, and that much of it, at most as wide as a
// quarter of its motion, is missing for one frame.
//
// An overlay that moves or changes has as many steps as the description, and at a pixel where they differ each lies over the
// light looked up for its own part of the shutter, steps in a row that are alike as one run (regions/compose_step.slang's
// classes). Over what stands still that is the picture of plain steps, sample for sample. Over what moves, the light of a
// step is one value a pixel.
//
// Transparent surfaces and cards are each view's layer of their own (glass_step.h): their light, what they take of the light
// behind them, and the nearest one's motion and nearness, by which the whole layer goes at a pixel. So behind a thin leg of
// a table a faint line may show in glass, and of two panes at one pixel that move differently the farther one's edge is
// blurred as the nearer one is. A surface given as a formula that changes its shape is drawn once more in each view for
// the motion of its corners (shape.slang).
//
// Its picture is another one than engine.composite's, so it is a kind with keys of its own, and a builder asks for it by
// the frame's description alone (graph::TodayRoots::two_views, shutter_draws).
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

inline constexpr const char* kShutter = "engine.shutter";
/// A draw's number is a normal half (draw_code.slang's kCodedDraws).
inline constexpr std::uint32_t kCodedDraws = 30720;

struct FrameData;

/// What the node needs beside the frame's view (regions::Producers::shutter): the margin of its two views, the least that
/// holds what comes into the frame, as far as the draws' boxes tell; and each draw's motion in them, in px of such a view.
struct ShutterData {
  /// `wide`: for views that other nodes draw. The margin is then one of two sizes, the usual one or the widest, so that a
  /// shot whose motion changes keeps the memory that it has.
  explicit ShutterData(std::shared_ptr<const FrameData>, bool wide = false);
  const std::shared_ptr<const FrameData> view;
  std::uint32_t margin = 0;
  std::vector<DrawMotion> closes;  // the trial fold's: the first view's, up to the last step
  std::vector<DrawMotion> motions[2];
  std::vector<std::uint32_t> changing;  // the draws whose shape changes, ascending: their motion is drawn (shape.slang)
  std::vector<DrawEnds> ends[2];        // theirs
};

/// The same picture from two views that other nodes draw and light, so that light which depends on what is in its way can be
/// asked for at the views' surfaces (graph::TodayRoots::wide):
///
///   engine.surfaces.wide, twice -> engine.shutter.motion -> engine.surfaces.under.wide -> engine.lit3d.wide, three times
///                                                                                       -> engine.shutter.lookup
///
/// engine.shutter.motion is what the lookup does before it needs light. Inputs: the scene's surfaces given as a formula, as
/// engine.view3d has them, and the two views' surfaces. Parameters: the view's and the scene's hashes and the steps, as
/// engine.shutter; the views' size, margin and all; and how many overlays there are, 0 for one that holds.
/// Its product, in form kOpenForm, of the views' size:
///   tiles, near   as surfaces.h says: the tiles of the first view where something is wanted that lies under its nearest
///                 surfaces, in ascending order, usually very few; and in x of `near` one over the nearest surface's
///                 distance along the view's axis, as a float's bits
///   then for the lookup alone: the second view's `near`, each view's motions, and the lists and kinds of the tiles
///
/// With transparent surfaces or cards there is an engine.shutter.glass over each of the two lit views: their layer by itself,
/// lit as engine.lit3d lights what is transparent. Its ports are engine.lit3d's, of which it reads the formulas and the last
/// three, and one more, the lit view; its parameters engine.lit3d.wide's. Its product, in form kGlassForm, of the views' size:
///   light, display  the layer's radiance with the coverage of what has it, and its display-linear light with all that it
///                   takes of the light behind it (`display` holds nothing where all of the layer is lit)
///   near            the nearest surface's depth, as draw_code.slang keeps it, and its draw's code; 0 where there is none;
///                   and at the edge of something solid before the layer -2 with a code
///   tiles           {count, 1, 1, 0}, a dispatch's, then the tiles that have some of it, as their places in the rows
///   ow to store     the pixels that have some of it, whole, as a stored view has them; nothing elsewhere
///
/// engine.shutter.lookup: engine.shutter's parameters. Inputs: the formulas; engine.shutter.motion's product; the two views'
/// light and then, or not at all, the light of the layer under the first; that layer's surfaces; the overlays, as
/// engine.shutter has them; and the two views' engine.shutter.glass, or none. What stands still is the mean of the two views,
/// which differ there only by a shadow that moves.
inline constexpr const char *kShutterNeed = "engine.shutter.need", *kShutterMotion = "engine.shutter.motion", *kShutterLookup = "engine.shutter.lookup", *kShutterGlass = "engine.shutter.glass";
inline constexpr char kGlassForm[] = "shutter_glass.v1";
enum ShutterGlassComponent : std::uint32_t { GlassLight, GlassDisplay, GlassNear, GlassTiles, GlassOw, GlassS, GlassEdge, GlassStore };
enum ShutterViewComponent : std::uint32_t { ViewTiles, ViewNear, ViewMotion, ViewGlass, ViewLists, ViewKinds, ViewQueue };  // kShutterForm's

/// Whether the node draws the frame at this size: no more draws and cards than kCodedDraws, a picture of no more tiles than
/// one dispatch takes, and under overlays that differ one of at most about 8,000 px a side.
bool shutter_draws(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height);
/// The kind and its implementation. After regions::register_composite, whose picture and overlay forms it uses. On
/// VulkanCore alone, until it has been timed on a Mac. `fits`: how many motions a tile is given before it takes them
/// again in an order that does not depend on timing; fewer than the default only in a test. `under`: whether
/// what both views hide is looked up too; false only where a test or a timing asks what that is worth.
void register_shutter(graph::Registry&, std::uint32_t fits = 64, bool under = true);

/// TRIAL (docs/doperpowers/ledgers/2026-12-24-3d-picture-study-1-fold.md): engine.shutter and engine.out.surface's linear plane
/// in one form, whose tiles go by their class from the raster to the codes (shaders/regions/shutter_fold.slang). After
/// register_shutter and the output kinds.
void register_shutter_fold(graph::Registry&);
/// The three other kinds and engine.surfaces.under.wide with the form it reads; after register_shutter, register_surfaces and
/// register_lit. The same `fits`.
void register_shutter_lookup(graph::Registry&, std::uint32_t fits = 64);

}  // namespace palladion::render::view3d
