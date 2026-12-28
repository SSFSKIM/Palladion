// An overlay on its way through the shutter. The film says what it shows at the middle of each of its steps; between them each
// draw lies on a curve through the nearest four. For who draws it at any instant (coverage2d's sweep.h) the shutter is told in equal
// parts, each by three poses: at its begin, its middle and its end. The three have the same draws, and each draw's outline the same verbs.
//
// A draw is told from step to step by its entity. What changes about it besides its outline has to be of one kind (one paint, one
// blend). Of two outlines with other points the one is cut as the other is, by the share of each one's length, contour by contour.
// Whether that is one thing that moves, the step between says: where the outline of step k lies further from what the steps beside it
// foretell than a quarter of a pixel and a sixth of the way, it is another thing (a plot that jumps, a letter that became another).
// Nothing is drawn between two such: each stands in its own part as the film has it.
#pragma once
#include <array>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "palladion/scene/moments.h"

namespace palladion::scene {

struct OverlayPart {
  std::array<std::shared_ptr<const OverlayStep>, 3> pose;
};

/// The fewest of 1, 2, 4 and as many parts as there are steps, such that each point of an outline goes within a sixteenth of a pixel
/// of where every step has it, if it goes evenly slower and faster within a part. None: the steps are all one.
/// `steps`: a frame's overlay, two at least. `frame`: its size in units. `extent`: of a path that is a resource.
std::vector<OverlayPart> overlay_parts(std::span<const std::shared_ptr<const OverlayStep>> steps, double pixels_per_unit,
                                       const Vec2& frame, const PathExtent& extent);

/// Three outlines of one thing at different times, in pixels, all their contours closed: cut into lines, the first and the last as the
/// one in the middle is, by the shares of their lengths. Nothing where they can't be told from each other. `picture`: its size in
/// pixels, from the corner; what lies outside counts for next to nothing. `stroked`: they are a stroke's.
std::optional<std::array<Path32, 3>> cut_alike(const std::array<Path32, 3>& outlines, const Vec2& picture, bool stroked = false);

}  // namespace palladion::scene
