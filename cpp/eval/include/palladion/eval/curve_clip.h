// The clip of a plotted curve to a box about the view (C3 V7, M2): a pole's far
// vertices never reach the strip builder. Owner: C3's V7.
//
// A ParametricCurve's or SampledCurve's complete polyline, in its node's local units,
// is cut to the box of half extents `half` (frame units) about the frame's centre, the
// origin of Screen overlay coordinates (render/tier0/overlay.h), taken through the
// node's world transform's 2D affine (x' = w0 x + w4 y + w12, y' = w1 x + w5 y + w13,
// as the overlay draws it). A world half-plane is a local one, so no inverse is
// taken. Each segment is decided on its ends' world images as the clip computes them
// (binary64, in the order x' = w0 x + w4 y + w12): both in, it is kept as it is; both
// beyond one edge, or both far (beyond 1e18 from the box's centre on an axis), nothing
// of it is drawn. Otherwise the part in the box is found once, Liang–Barsky's way, on
// the original ends' images held in double-double (each product split exactly by a
// fused multiply-add): the largest entering and the smallest leaving crossing, each
// solved from the end nearer its edge and never from an earlier cut, each parameter
// kept relative to that end, and each cut written as the local ends combined at it,
// from that end (curve_clip.cpp `span_in_box`, `at`). No step repeats and none is
// repaired or clamped: a cut is placed to the rounding of its local doubles, and may
// lie that little outside the box, which no float32 the snapshot writes can show (at
// the box, 2^8 frames out, the float32 spacing is about 2^-5 of a pixel). An end the
// decision puts in the box is written as it is. A point float32 cannot hold is not
// written: its segment is dropped, as the snapshot, which narrows local points to
// float32, would leave it out. The 2D camera is the content group's transform, so the
// box follows the view.
//
// A unit, on world axis k at local point (x, y): the spacing of doubles at
// max(|x|, |y|) times |w_k| + |w_(4+k)|, plus the spacing of doubles at
// |w_k x| + |w_(4+k) y| + |w_(12+k)| (the local doubles' spacing through the matrix, and
// the image's own rounding).
//
// Bounds, for every input (any doubles, infinities and NaN included), every written
// point at its own (x, y): it is finite in float32; its exact image lies outside the box
// by at most 1 unit on each axis, and off the exact chord's line by at most 2 units
// (each axis's unit, summed); a cut lies within 1 unit of the edge the exact chord
// crosses there, along that edge's axis (along the chord a grazing crossing is
// ill-conditioned). Measured over ends from the box out to the largest double, the
// worst is half a unit outside (curve_clip_test.cpp, the property
// `outside_by_farther_end`). A chord with both ends within 1e18 that lies wholly
// outside the box by more than the bound writes nothing; one that grazes the box within
// it (with an end farther out, within the double-double rounding of that end's image)
// writes the part its double-double images put in the box, which may be a short piece
// or nothing, and what it writes holds the bounds above.
//
// Domain: a segment is drawn when at least one end's world image lies within 1e18 of
// the box's centre on both axes, both ends and their images are finite doubles, its
// local ends differ by less than a double holds, and every point it would write is one
// float32 holds; any other segment is not drawn. A pole's bridge, sampled across
// it, has both ends far and is not drawn; so is a straight line sampled only at two
// ends both beyond 1e18 (y = 1e20 x at x = -1 and 1): what such a plot shows comes from
// its samples within 1e18. Nothing in view is dropped, where the local doubles can say
// so: while the unit at the box lies under the box's margin over the frame (about
// 1,020 units), the part of the exact chord in the box, less 5 units and twice the
// rounding of its ends' images (where the decision, taken on those images, can put the
// chord) on every side, lies within what is written, in the segment's own direction;
// with both ends within 1e18 that rounding stays under the margin too, so the part in
// the frame is covered exactly. Where the unit at the box exceeds the margin (a node
// whose local origin lies so far off that its doubles are coarser than the margin, as
// at 2^65), no point that a clip can write in local units lies between the frame and
// the box's edge, and the frame's part may not be covered.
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

/// `path` cut to the box. `local_bounds` are `path`'s bounds (held with it): when
/// their corners lie in the box through `world`, `path` itself is returned. An
/// incomplete path (PLOT_UNRESOLVED) is returned as it is: the clip never makes one
/// drawable. A run that leaves the box and comes back becomes two runs.
std::shared_ptr<const EvaluatedPath> clip_curve(const std::shared_ptr<const EvaluatedPath>& path,
                                                const Bounds& local_bounds, const Mat4& world,
                                                const std::array<double, 2>& half);

}  // namespace palladion::eval
