// The clip of a plotted curve to a box about the view (C3 V7, M2): a pole's far
// vertices never reach the strip builder. Owner: C3's V7.
//
// A ParametricCurve's or SampledCurve's complete polyline, in its node's local units,
// is cut to the box of half extents `half` (frame units) about the frame's centre, the
// origin of Screen overlay coordinates (render/tier0/overlay.h), taken through the
// node's world transform's 2D affine (x' = w0 x + w4 y + w12, y' = w1 x + w5 y + w13,
// as the overlay draws it). A world half-plane is a local one, so no inverse is
// taken: each segment's crossings are found on world coordinates computed from its
// local ends, and the cut points are formed in local units at the same parameter. The
// 2D camera is the content group's transform, so the box follows the view.
//
// What the clip reads is the node's world matrix, the cached polyline with its cached
// local bounds, and the half extents (from the composition's frame size): nothing else.
// The result is a function of those, in binary64 with a fixed order of operations.
// Open polylines only (MoveTo and LineTo): a filled region is clamped where it is
// built (python/palladion/plot/graphing.py).
#pragma once
#include <array>
#include <memory>

#include "palladion/eval/scene.h"

namespace palladion::eval {

/// The clip box's half extents for a composition's frame size: 2^7 frames each way, so
/// the box is 2^8 frames wide and high. A frame size that is not positive and finite
/// is taken as the 8-unit-high frame the evaluator's curve tolerance falls back to.
std::array<double, 2> curve_clip_half_extents(const std::array<double, 2>& frame_size);

/// `path` cut to the box. `local_bounds` are `path`'s bounds (held with it): when
/// their corners lie in the box through `world`, `path` itself is returned. An
/// incomplete path (PLOT_UNRESOLVED) is returned as it is: the clip never makes one
/// drawable. A run that leaves the box and comes back becomes two runs.
std::shared_ptr<const EvaluatedPath> clip_curve(const std::shared_ptr<const EvaluatedPath>& path,
                                                const Bounds& local_bounds, const Mat4& world,
                                                const std::array<double, 2>& half);

}  // namespace palladion::eval
