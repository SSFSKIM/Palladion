// The clip of a plotted curve to a box about the view (C3 V7, M2): a pole's far
// vertices never reach the strip builder. Owner: C3's V7.
//
// A ParametricCurve's or SampledCurve's complete polyline, in its node's local units,
// is cut to the box of half extents `half` (frame units) about the frame's centre, the
// origin of Screen overlay coordinates (render/tier0/overlay.h), taken through the
// node's world transform's 2D affine (x' = w0 x + w4 y + w12, y' = w1 x + w5 y + w13,
// as the overlay draws it). A world half-plane is a local one, so no inverse is
// taken. Each segment is clipped Cohen–Sutherland's way on its ends' world images:
// every decision (both ends in, both beyond one edge, which edge an end is cut on) is
// an exact comparison of world coordinates, and arithmetic only places a cut, on an
// edge that separates the two ends, as a point of the segment in local units
// (curve_clip.cpp `place`, `cut`). Nothing with an end in the box, or that crosses it,
// is dropped. "In the box" is as the clip computes world images (binary64, in the
// order x' = w0 x + w4 y + w12), with no slack; the exact image differs from that by
// the product's rounding. The 2D camera is the content group's transform, so the box
// follows the view.
//
// Domain: a cut lies on its chord to the rounding of a point near the box, and where
// along the chord it falls is exact to the spacing of doubles at the chord's world ends
// (2^-52 of the coordinate). While the ends lie within about 1e18 units of the box's
// centre, that spacing stays under the box's margin over the frame (about 1,020 units),
// so the part of the chord in the frame is covered exactly. A chord whose local ends
// differ by more than a double holds is not drawn. Everywhere, for any finite input,
// every point the clip writes is finite and lies in the closed box (world coordinates,
// to the rounding of the matrix product); beyond the domain a chord may be drawn or
// dropped where the doubles of its ends put it.
//
// Displacement: a cut's exact image lies within 4 units of the edge it is cut on,
// measured along that edge's axis k, where a unit at local point (x, y) is the spacing
// of doubles at max(|x|, |y|) times |w_k| + |w_(4+k)|, plus the spacing of doubles at
// |w_k x| + |w_(4+k) y| + |w_(12+k)| (the local doubles' spacing through the matrix, and
// the image's own rounding). Measured along the edge's axis because along the chord a
// grazing crossing is ill-conditioned. Nothing in view is dropped: the part of the exact
// chord in the box, less 5 such units and twice the rounding of its ends' images (where
// the clip's decisions, taken on those images, can put the chord) on every side, lies
// within what is written; the box's edge is 128 frames out of view (curve_clip_test's
// sweep states both on every input).
//
// What the clip reads is the node's world matrix, the polyline as displayed (the cached
// sampling, or its warp at this time) with its local bounds, and the half extents (from
// the composition's frame size); and one fact fixed at preparation, whether the node
// can show a fill (scene.cpp `clips_curve`). The result is a function of those, in
// binary64 with a fixed order of operations. The evaluator calls it after the warp and
// before trim and dash, in the display pass only: a warp's capture sees the source
// whole.
//
// Cut: Screen content whose FillOpacity is a constant not above 0 with no track. The
// snapshot closes an outline to fill it, so a curve that can show a fill keeps its
// whole polyline: a filled plot with a pole reaches the renderer whole, as it did
// before the clip. Nothing refuses it: through the CPU mirror a filled 1/x on default
// axes draws, its outline closed from its end to its start (V7 M2's report).
//
// Open polylines only (MoveTo and LineTo): a path with any other verb passes as it is,
// and a filled region is clipped where it is built (python/palladion/plot/graphing.py).
// A warp writes its result as cubics (path_ops.h apply_warp), so a warped curve is not
// clipped: it reaches the renderer whole, as it did before the clip. Nothing refuses
// it: through the CPU mirror a warped 1/x on default axes, its cubics reaching 2.3e8
// units, draws (V7 M2's report). Clipping cubic outlines (warped and filled plots,
// expression paths) is on the Phase 1 backlog (issue #2).
// A segment with an end that is not finite is dropped and the run starts again at the
// next point, as the snapshot narrows such a point without the clip.
#pragma once
#include <array>
#include <memory>

#include "palladion/eval/scene.h"

namespace palladion::eval {

/// The clip box's half extents for a composition's frame size: 2^7 frames each way, so
/// the box is 2^8 frames wide and high. A frame size that is not positive and finite
/// is taken as the 8-unit-high frame the evaluator's curve tolerance falls back to.
std::array<double, 2> curve_clip_half_extents(const std::array<double, 2>& frame_size);

/// What a clip did, for tests: the most Cohen–Sutherland rounds any segment took.
struct CurveClipStats {
  int max_rounds = 0;
};

/// `path` cut to the box. `local_bounds` are `path`'s bounds (held with it): when
/// their corners lie in the box through `world`, `path` itself is returned. An
/// incomplete path (PLOT_UNRESOLVED) is returned as it is: the clip never makes one
/// drawable. A run that leaves the box and comes back becomes two runs.
std::shared_ptr<const EvaluatedPath> clip_curve(const std::shared_ptr<const EvaluatedPath>& path,
                                                const Bounds& local_bounds, const Mat4& world,
                                                const std::array<double, 2>& half, CurveClipStats* stats = nullptr);

}  // namespace palladion::eval
