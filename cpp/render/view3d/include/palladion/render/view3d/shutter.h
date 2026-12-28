// The picture of a frame that moves, from two 3D views instead of one for every shutter step: each pixel's light at several
// instants of the shutter is looked up in the view nearest in time, at the place the surface seen there comes from
// (shaders/regions/shutter.slang; perf/tools/motionblur has the method's study).
//
//   engine.shutter   the background, frame size and look, as engine.composite has them; the view's and the scene's hashes, as
//                    engine.view3d; the steps that the description has. It reads the scene's surfaces given as a formula
//                    and one overlay that holds through the shutter, or none, or one for each step.
//
// The two views are the node's own: it draws each in the middle of its half of the shutter, or a sixteenth beside it where eight steps are described, with a margin round the frame
// for what comes into it, and beside the light keeps each pixel's motion and depth. The first view sorts the frame's tiles:
//
//   - Nothing that a tile can show within the shutter moves by an eighth of a pixel: it is the first view's, its samples
//     under the overlay's as in a frame of one step, so that a held part of a shot stays as it is when something else begins
//     to move.
//   - All of it moves alike, to a pixel over the whole shutter, and the transparent layer with it: the first view alone is
//     looked up, each pixel along its own motion, what is transparent included as it was finished there.
//   - The others need both views, and the second one is drawn in the tiles that their reads can reach and nowhere else. In
//     the films of perf/c11/unseen/1 they are 0.2 to 25% of a frame.
//
// What the first view shows nowhere, and what moves with its surroundings but uncovers something that does not, is
// therefore seen a frame later. For the few pixels where something that neither view shows is seen in between, as
// behind a cube that passes, the first view is drawn once more, in their tiles alone, without each pixel's nearest object.
// One case stays wrong: what comes out from behind something still and shows only before the first view's instant or after
// the second's, where both have the background. No pixel there knows of it, and that much of it, at most as wide as a
// quarter of its motion (5/16 where the frame is described at eight steps), is missing for one frame.
//
// An overlay that moves or changes has as many steps as the description, and at a pixel where they differ each lies over the
// light looked up for its own part of the shutter, steps in a row that are alike as one run (regions/compose_step.slang's
// classes). Over what stands still that is the picture of plain steps, sample for sample. Over what moves, the light of a
// step is one value a pixel.
//
// Cards that are read as pictures are in no view: where one lies is known at every moment, so the pixels ask them there
// (moment_step.h). Transparent surfaces and cards drawn from their paths are each view's layer of their own (glass_step.h): their light, what they take of the light
// behind them, and the nearest one's motion and nearness, by which the whole layer goes at a pixel. So behind a thin leg of
// a table a faint line may show in glass, and of two panes at one pixel that move differently the farther one's edge is
// blurred as the nearer one is. A surface given as a formula that changes its shape is drawn once more in each view for
// the motion of its corners (shape.slang).
//
// From one view (ShutterOptions::middle, kOneView): a preset's choice, two views are the default. The view stands in the middle of the
// shutter, and each moment asks it where a thing was by that thing's own pose then, three of them over the shutter or as many as a turn
// takes; what changes its shape has a way for each pixel (shaders/regions/shutter_pose.slang). It is lit once, by the mean of what the
// light is over the shutter. Moving copies are in it too. What it can't show as two views do:
//
//   - What the view hides is taken from beside the thing that hides it, also a pane that something solid passes. Where a solid thing
//     passes before the edge of a pane that stands still while something else goes behind the pane, that edge is smeared by a few px
//     (3.8 of 255 beside the edge, as at eight steps; .4 from two views; the shutter's suite, WhatComesOutFromBehindAPaneLeavesItsColour).
//     Under the thing itself the pane is missing in the same way: bars that pass before one leave faint lines in it, a pixel wide, and
//     its edge is off by a bar's width where one hides it.
//   - What is 1 to 3 px thick and goes fast has the four samples of one moment and not eight of two: drops of rain or spray are rougher
//     (in animals_and_people, frame 279, .22 of 255 over the whole frame).
//   - Light that is another one from moment to moment on a surface, as a gleam while the camera turns or the glints of moving water,
//     stands still on it.
//   - A lamp that something hides in the middle of the shutter glows for no other part of it either (glow.h).
//   - Copies that are read softly are a little farther from the long exposure than at eight steps, most at the edges of what moves
//     before or behind them (1.8 of 255 for 1.7, with overlays 2.3 for 1.9).
//   - The shadows of copies that move are where the parabola through their places at the three steps has them, as the copies are.
//   - What turns by more than a quarter turn while the shutter is open, about an axis that points aside of the camera, as a propeller seen
//     aslant, has a place in the view that no depth near its own leads to: such a frame is drawn at every step (render/source, turns_aslant).
//     Copies' turns the GPU alone knows: past about a third of a turn in the shutter they leave patches, as from two views.
//   - Cards read as pictures, lines in space and cards drawn from their paths have no such view: their frames are drawn as without it.
//
// A frame that has no such view is drawn from two, or at every step, and says why (scene::FrameDescription::not_one).
//
// Its picture is another one than engine.composite's, so it is a kind with keys of its own, and a builder asks for it by
// the frame's description alone (graph::TodayRoots::two_views, shutter_draws).
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

inline constexpr const char* kShutter = "engine.shutter";
/// Its implementation of one view, that ShutterOptions::middle adds.
inline constexpr const char* kShutterMiddle = "shutter.middle";
/// The two groups that a preset chooses from, for engine.shutter and engine.shutter.lookup alike: two views of every frame, or one
/// view in the middle of the shutter wherever a frame has one.
inline constexpr const char *kTwoViews = "shutter.lookup", *kOneView = "shutter.middle", *kTwoViewsGiven = "shutter.given", *kOneViewGiven = "shutter.given.middle";
/// A draw's number is a normal half (draw_code.slang's kCodedDraws).
inline constexpr std::uint32_t kCodedDraws = 30720;

struct FrameData;
struct CardPictures;

/// What the node needs beside the frame's view (regions::Producers::shutter): the margin of its two views, the least that
/// holds what comes into the frame, as far as the draws' boxes tell; and each draw's motion in them, in px of such a view.
struct ShutterData {
  /// `wide`: for views that other nodes draw. The margin is then one of two sizes, the usual one or the widest, so that a
  /// shot whose motion changes keeps the memory that it has.
  /// `glows`: a glow starts from the first view (glow.h), so that one shows what the whole shutter brings into the frame.
  /// `more`: px of margin beyond that, for what reads farther than anything goes, as a lens does.
  explicit ShutterData(std::shared_ptr<const FrameData>, bool wide = false, bool glows = false, std::uint32_t more = 0);
  const std::shared_ptr<const FrameData> view;
  std::shared_ptr<const CardPictures> shared_bits;  // only where the views' motions widen shared planes' boxes
  std::uint32_t margin = 0;
  std::vector<DrawMotion> motions[2];
  /// Draws whose shader numbers differ between the views: one bit per draw for opaque and
  /// transparent surfaces separately. Empty where that layer needs no second view for paint.
  std::vector<std::uint32_t> paint[2];
  /// Tiles swept by moving, changing glass in the second half. The first view can see none of it.
  std::vector<std::uint32_t> swept;
  std::vector<std::uint32_t> changing;  // the draws whose shape changes, ascending: their motion is drawn (shape.slang)
  std::vector<DrawEnds> ends[2];        // theirs
  /// Of a frame with a step in the middle of its shutter (scene::with_middle), for one view there: `margin` is what that view
  /// needs, `ends` its own alone, and its draws' ways are these poses and not `motions`. They are in px of the frame.
  Poses poses;
};

/// The same picture from two views that other nodes draw and light, so that light which depends on what is in its way can be
/// asked for at the views' surfaces (graph::TodayRoots::wide):
///
///   the first view: engine.surfaces.wide -> engine.lit3d.wide -> engine.shutter.need
///   the second one, in the tiles that need() names: the same two -> engine.shutter.motion
///   under the first: engine.surfaces.under.wide, in the tiles that motion() names -> engine.lit3d.wide
///   and all of them -> engine.shutter.lookup
///
/// engine.shutter.need and engine.shutter.motion are what the lookup does before it needs light, each for one view. Inputs:
/// the scene's surfaces given as a formula, as engine.view3d has them; the view's surfaces; its engine.shutter.glass where
/// the frame has something transparent; and for the second view the first one's product. Parameters: the view's and the
/// scene's hashes and the steps, as engine.shutter; the views' size, margin and all; and how many overlays there are, 0 for
/// one that holds. The product, in form kShutterForm, of the views' size:
///   tiles          as surfaces.h says: need()'s where the second view is wanted; motion()'s, in ascending order, where
///                  something is wanted of the first one that lies under its nearest surfaces, usually very few
///   near           as surfaces.h says, and in x one over the nearest surface's distance along the view's axis, as a float's
///                  bits; nothing where the view was not drawn
///   motion, glass  of what is solid and of the transparent layer
///   lists, kinds   of the tiles, for the lookup alone, which files them once more by its overlay; queue: motion()'s own, and
///                  need()'s, of a view with a transparent layer, the tiles whose finished picture some tile reads
///
/// With transparent surfaces or cards there is an engine.shutter.glass over each of the two lit views: their layer by itself,
/// lit as engine.lit3d lights what is transparent. Its ports are engine.lit3d's, of which it reads the formulas and the last
/// three, and two more, the lit view and, or not at all, the product that names the tiles it is drawn in; its parameters engine.lit3d.wide's. Its product, in form kGlassForm, of the views' size:
///   light, display  the layer's radiance with the coverage of what has it, and its display-linear light with all that it
///                   takes of the light behind it (`display` holds nothing where all of the layer is lit)
///   near            the nearest surface's depth, as draw_code.slang keeps it, and its draw's code; 0 where there is none;
///                   and at the edge of something solid before the layer -2 with a code
///   tiles           {count, 1, 1, 0}, a dispatch's, then the tiles that have some of it, as their places in the rows;
///                   bit 30: the paint may change, even where the first view lets everything through
///   ow to store     the pixels that have some of it, whole, as a stored view has them; nothing elsewhere
///
/// engine.shutter.lookup: engine.shutter's parameters. Inputs: the formulas; the two products; the two views'
/// light and then, or not at all, the light of the layer under the first; that layer's surfaces; the overlays, as
/// engine.shutter has them; the two views' engine.shutter.glass, or none; engine.lines.drawn for each kind of lines that the frame has
/// (lines_tiles.h), which are in no view; and of a frame of one view in the middle whose copies of flat pictures stand apart,
/// engine.crowd.list, and engine.crowd with engine.crowd.low where there is one (crowd.h). They are parted by the view's
/// engine.shutter.glass, where the frame has it, and lie at each moment over what it shows without them. engine.shutter draws no
/// frame that has lines.
/// Known: the light of a surface is its mean over the shutter and goes with it (rays/shadows). Where something passes under a
/// shadow that stands still, the shadow's edge is drawn out by as much as the thing moves, where the steps have it sharp: at 180
/// degrees by half of its way from one frame to the next, 16 px at 1080p for what crosses the picture in two seconds.
inline constexpr const char *kShutterNeed = "engine.shutter.need", *kShutterMotion = "engine.shutter.motion", *kShutterLookup = "engine.shutter.lookup", *kShutterGlass = "engine.shutter.glass",
                                  *kShutterMaterialGlass = "engine.shutter.glass.materials";
inline constexpr char kGlassForm[] = "shutter_glass.v1";
void ensure_glass_form(graph::Registry&);
enum ShutterGlassComponent : std::uint32_t { GlassLight, GlassDisplay, GlassNear, GlassTiles, GlassOw, GlassS, GlassEdge, GlassStore };
enum ShutterViewComponent : std::uint32_t { ViewTiles, ViewNear, ViewMotion, ViewGlass, ViewLists, ViewKinds, ViewQueue };  // kShutterForm's

/// Whether the node draws the frame at this size: no more draws and cards than kCodedDraws, a picture of no more tiles than
/// one dispatch takes, and under overlays that differ one of at most about 8,000 px a side.
bool shutter_draws(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height);
/// What of it the node does not draw, to a person; empty where it does.
std::string shutter_refuses(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height);
/// The steps of the two views, of a description with so many.
std::array<std::uint32_t, 2> shutter_steps(std::uint32_t steps);
/// How a view of a step keeps depths in halves: draw_code.slang's `range`. Of one that begins at the eye, as fine as one
/// 10,000 times as long as it is far away.
float depth_range(const scene::View&, std::uint32_t step);

/// What a test or a timing asks of the nodes otherwise; an engine takes the defaults.
struct ShutterOptions {
  std::uint32_t fits = 64;  // how many motions a tile is given before it takes them again in an order that does not depend on timing
  bool under = true;        // whether what both views hide is looked up too
  /// Whether the empty background goes along with whatever else a tile has, so that far more tiles need one view alone
  /// (`kirchhoff` 28% to 47% in one frame, 20% to 82% in another). Off while a frame has two views: a thin edge over the
  /// background then has its four sample places and not the eight of both, and the worst hundredth of the pixels begins at
  /// 1.65 and not at 1.13 (OKLab times 100, against 64 steps).
  bool follows = false;
  /// Whether a frame that is described with the middle of its shutter (scene::with_middle, source::Blur::middle) is drawn from
  /// one view there, the others from two: kOneView, which the default preset then names, beside kTwoViews. The head of this
  /// file has its limits.
  bool middle = false;
  /// Whether the given views' nodes draw frames whose copies of flat pictures stand apart (crowd.h, scene::with_crowds): from one
  /// view in the middle then, whatever `middle` says of the others. The copies' own nodes are not registered here.
  bool crowds = false;
  bool given_middle() const { return middle || crowds; }
  bool cards = false;  // with what draws frames whose cards are read as pictures (after the 2D function's layers)
};
/// The kind and its implementation. After regions::register_composite, whose picture and overlay forms it uses. On
/// VulkanCore alone, until it has been timed on a Mac.
void register_shutter(graph::Registry&, const ShutterOptions& = {});
/// The most pixels past the picture's edges that a view of a moving shutter reaches.
std::uint32_t most_margin(std::uint32_t height);
/// The four other kinds and engine.surfaces.under.wide; after register_shutter, register_surfaces and
/// register_lit. The same options.
void register_shutter_lookup(graph::Registry&, const ShutterOptions& = {});
/// Either node and engine.out.surface's linear plane, of 8 or 10 bits, in one form each: the tiles that need one read at a
/// time and have no overlay are written as an encoder's samples at once. The samples are the chain's, to a code. After the nodes, with
/// the same options, and the output kinds; without those kinds it adds nothing.
void register_shutter_codes(graph::Registry&, const ShutterOptions& = {});
std::vector<graph::FusedForm> shutter_codes(const graph::Registry&, const ShutterOptions& = {});  // those that it adds

}  // namespace palladion::render::view3d
