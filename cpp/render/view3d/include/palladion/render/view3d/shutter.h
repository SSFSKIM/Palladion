// The picture of a frame that moves, from two 3D views instead of one for every shutter step: each pixel's light at several
// instants of the shutter is looked up in the view nearest in time, at the place the surface seen there comes from
// (shaders/regions/shutter.slang; perf/tools/motionblur has the method's study).
//
//   engine.shutter   the background, frame size and look, as engine.composite has them; the view's and the scene's hashes, as
//                    engine.view3d; the steps that the description has. It reads the scene's surfaces given as a formula
//                    and one overlay that holds through the shutter, or none, or one for each step.
//
// The two views are the node's own: it draws each near the middle of its half of the shutter, with a margin round the frame
// for what comes into it, and beside the light keeps each pixel's motion and depth. A tile in which nothing moves is the
// first view's, its samples under the overlay's as in a frame of one step, so that a held part of a shot stays as it is
// when something else begins to move. For the few pixels where something that neither view shows is seen in between, as
// behind a cube that passes, the first view is drawn once more, in their tiles alone, without each pixel's nearest object.
// One case stays wrong: what comes out from behind something still and shows only before the first view's instant or after
// the second's, where both have the background. No pixel there knows of it, and that much of it, at most as wide as
// 5/16 of its motion with eight steps, is missing for one frame.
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
// Its picture is another one than engine.composite's, so it is a kind with keys of its own, and a builder asks for it by
// the frame's description alone (graph::TodayRoots::two_views, shutter_draws).
#pragma once
#include <array>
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
  explicit ShutterData(std::shared_ptr<const FrameData>);
  const std::shared_ptr<const FrameData> view;
  std::uint32_t margin = 0;
  std::vector<DrawMotion> motions[2];
  std::vector<std::uint32_t> changing;  // the draws whose shape changes, ascending: their motion is drawn (shape.slang)
  std::vector<DrawEnds> ends[2];        // theirs
};

/// Whether the node draws the frame at this size: no more draws and cards than kCodedDraws, a picture of no more tiles than
/// one dispatch takes, and under overlays that differ one of at most about 8,000 px a side.
bool shutter_draws(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height);
/// The steps of the two views, of a description with so many.
std::array<std::uint32_t, 2> shutter_steps(std::uint32_t steps);
/// How a view of a step keeps depths in halves: draw_code.slang's `range`. Of one that begins at the eye, as fine as one
/// 10,000 times as long as it is far away.
float depth_range(const scene::View&, std::uint32_t step);

/// The kind and its implementation. After regions::register_composite, whose picture and overlay forms it uses. On
/// VulkanCore alone, until it has been timed on a Mac. `fits`: how many motions a tile is given before it takes them
/// again in an order that does not depend on timing; fewer than the default only in a test. `under`: whether
/// what both views hide is looked up too; false only where a test or a timing asks what that is worth.
/// `cards`: with what draws frames whose cards are read as pictures (after the 2D function's layers).
void register_shutter(graph::Registry&, std::uint32_t fits = 64, bool under = true, bool cards = false);

}  // namespace palladion::render::view3d
