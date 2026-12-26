// The clip of a plotted curve to a box about the view (C3 V7, M2): a pole's far
// vertices never reach the strip builder. Owner: C3's V7.
//
// A ParametricCurve's or SampledCurve's path, in its node's local units (lines, and the
// cubics of a ParametricCurve or a warp, which are cut as their paragraph below says),
// is cut to the box of half extents `half` (frame units) about the frame's centre, the
// origin of Screen overlay coordinates (render/tier0/overlay.h): 2^7 frames each way,
// grown, when a stroke's reach exceeds it, to the frame plus twice that reach
// (curve_clip_half_extents; frame_snapshot.cpp drawn_half_extents), so a stroke whose
// centerline lies beyond the box but whose width reaches the frame is drawn, and a chord along
// an edge of the box stays off the frame (the closure's guard, below). The box is
// taken through the node's world transform's 2D affine (x' = w0 x + w4 y + w12,
// y' = w1 x + w5 y + w13, as the overlay draws it). A world half-plane is a local one,
// so no inverse is taken. Each segment is decided on its ends' world images as the clip computes them
// (binary64, in the order x' = w0 x + w4 y + w12): both in, it is kept as it is; both
// beyond one edge, both far (beyond 2^48 half extents from the box's centre on an
// axis), or either extreme (beyond 2^1016 half extents), nothing of it is drawn.
// Otherwise the part in the box is found once, Liang–Barsky's way, on the original
// ends' images held in double-double (each product split exactly by a fused
// multiply-add): the largest entering and the smallest leaving crossing, each solved
// from the end nearer its edge and never from an earlier cut, each parameter kept
// relative to that end, and each cut written as the local ends combined at it, from
// that end (curve_clip.cpp `span_in_box`, `at`). No step repeats and none is repaired
// or clamped. Every cut written goes through one comparison: its binary64 image, taken
// as the outcodes take theirs, must lie in the box grown by 2^-10 of its half extents,
// or the segment is not drawn (a clamp would write a point off the chord; a drop keeps
// every written point on it). An end the decision puts in the box is written as it is,
// unless its segment is dropped. A point float32 cannot hold is not written: its
// segment is dropped, as the snapshot, which narrows local points to float32, would
// leave it out. A dropped segment, for any of these reasons, ends the run: the subpath
// before it ends at its last written point and the next one starts after it, and
// nothing joins across the gap (ACutTheArithmeticPutsBeyondTheGrownBoxIsDropped), except
// at a closed subpath's seam (the closure, below). The 2D camera is the content group's
// transform, so the box follows the view.
//
// The closure: a subpath the stroker would close keeps its join through the clip.
// The stroker (curve::stroke_draw) closes a subpath that draws when
// curve::manim_points_equal_2d(first, last) passes on its points as the snapshot narrows
// them (each coordinate to float32), placed in scene units by the draw's scene map
// (curve::scene_map: Draw2D.scene_map where the draw carries one, else its transform) in
// double. That test is not symmetric, and it is taken first then last. Where the clip cuts
// such a subpath, it cuts the stroker's closing edge too, the line from its last point to
// its first, as it cuts an authored segment (none where the two are the same doubles: it
// has no length), so what of that edge the box holds is drawn, whether or not any authored
// segment reaches the box (TheStrokersClosingEdgeIsCutAsAnAuthoredSegmentIs). Then, where
// the run that ends at the first point as given (the closing edge's end, or the last
// segment's when the ends are the same doubles) and the run that starts there are two, the
// first is written before the second and joined to it: one run, the seam a vertex inside
// it, so the stroker draws its join there; the new run's ends are cuts on the box, off
// screen as any cut end is. The stroker tests a run's ends as a subpath's (issue #257), and
// would close such a run with a chord between them: where the run the closed form ends with
// is one the closing made of three points or more (the joined run, or the last run with the
// closing piece after it) and its ends pass that test, the subpath is written open instead, as
// it would be without the closure (AJoinedRunTheStrokerWouldCloseIsNotWritten), unless the chord
// between them stays off the frame as the draw places it: both ends, narrowed to float32 as the
// snapshot writes them and imaged through the float32 transform it writes for the draw, beyond
// three quarters of the box on one side of one axis, with a margin for the renderer's own step to
// device pixels (so a narrowing that moves a cut onto the frame is seen,
// ANarrowedRunEndOnTheFrameIsTested, and so is a coefficient float32 holds only coarsely,
// TheGuardPlacesTheEndsThroughTheTransformAsWritten). The stroker's closure is the scene map's
// question; where the chord lands is the transform's, which under a view group is another map
// (AJoinedRunTheStrokerWouldCloseIsNotWritten). The box is at least the frame
// plus twice the stroke's reach on each axis (curve_clip_half_extents), so three quarters of it is
// the frame's half plus the reach plus a quarter frame or more, and such a chord and its stroke,
// joins and antialiasing included, stay that quarter off the frame
// (AJoinedRunWhoseChordStaysOffTheFrameIsWritten). Past K5.d's switch the stroker receives instead
// what the view cut leaves of that run, so decide_rebase takes the same guard on each run of three
// points or more it leaves, beyond the frame's half plus the reach plus a quarter frame
// (rebased_seam_shows_chord; PastTheSwitchAViewCutRunsChordIsTested). The clip takes the stroker's
// own decision on the values the uncut draw would give it: the subpath narrowed as the snapshot
// narrows it (frame_snapshot.cpp narrowed_path), then curve::stroker_closures through `to_scene`
// (clip_curve). It closes only where the narrowing keeps the subpath as one subpath from its
// first point to its last: an end, or a point between, that float32 cannot hold breaks it, and
// what the stroker then closes is not the authored subpath. A cheap gate, necessary only,
// passes a subpath to that decision (curve_clip.cpp may_close): both ends hold in float32 and
// their test, on their doubles, passes within what narrowing can move them, at the plain draw
// or at a re-based one (K5.d). Both ends are kept, the line between them the one the stroker's
// close draws, unless they are the same doubles (then once). A subpath the clip does not cut is
// written with its verbs and points as they are, so the stroker decides its closure and its
// snap itself (so is one whose ends lie outside only by their images' rounding and are cut to
// themselves: it is written as it is); nothing is joined across subpaths, and no Close is added or dropped (a path
// with one is not cut). Where the closing edge lies outside the box, nothing of it is drawn.
// Limits, named: (1) ends that pass the test but whose device points differ by less than
// one step of Cairo's 1/256 grid are snapped together by the stroker when the subpath is
// whole (stroke_draw), and the clip, which never sees device pixels, keeps the line
// between them, shorter than a step (the stroker's own note: such a line can bevel a
// mitred corner). (2) Past K5.d's switch the stroker tests re-based points: the clip writes
// the plain form's decision and returns each subpath whose decision the re-based values could
// change (a seam, CutSeam), which decide_rebase decides again on them and recuts where it
// differs (scene_impl.h RebaseInput::seams). The points between a seam's ends are taken as the
// plain draw's narrowing holds them. (3) Past K5.d's switch the clip's cut, welded, is cut
// again by the view cut of a re-based draw (view_cut, below), which welds only across an
// explicit Close: a subpath closed by coincident ends that it cuts and the clip did not loses
// its join (issue #2, issuecomment-7667151283; older than the weld). (4) A subpath whose
// closed run (or, past K5.d's switch, a run the view cut leaves of it) has ends that pass the
// stroker's test (above) and a chord that does not stay off the frame is written open, so its
// closing edge and its seam's join are not drawn, as before the weld. That takes a magnification
// times a distance from the scene's origin of about 1e8 (a zoom of 1024 about (32768, 131072)),
// or a frame float32 cannot resolve at the plot's coordinates. A run of the open form whose ends
// pass the test (two cuts, or a cut and the seam's point) is still closed with a chord (issue
// #257), as before the weld; so is a run view_cut leaves of it past K5.d's switch.
// TheWeldClosesWhereTheStrokerClosesTheUncutCurve and the cases beside it.
//
// The far and extreme ratios and the grown box concern a segment that needs cutting,
// and each segment is decided alone: a path whose bounds lie in the box is returned
// whole whatever its size (ends 2e18 out in a box 3e18 wide), and a run elsewhere in the
// polyline changes nothing of what is written for a chord. Far is a ratio to the box,
// not a size: a cut solved from an end r half extents out is held to about 2^-52 r
// units: measured with no far rule, the bounds below hold for a nearer end to 2^49 half
// extents and fail from 2^50, at every frame size (V7 M2's report), so 2^48 keeps a
// margin. Extreme bounds the ends' scale against the box: no box whose half extents are
// 2^8 or more, the default composition's included, can see an end that far, since no
// image exceeds 2^1024. It does not make every crossing's parameter normal (half extent
// 1, ends nextafter(1, 0) and 2^1015: the exit's parameter from the nearer end is about
// 2^-1068); a cut such a parameter misplaces beyond the grown box is not drawn, and one
// inside it holds the bounds below. No half extent exceeds about 2^256
// (curve_clip_half_extents: a frame float32 holds, a stroke the snapshot can emit), so
// the ends' difference a cut is solved on does not overflow: of a segment that reaches
// the cut one end is not far, its image within 2^48 half extents (about 2^304), and its
// difference from any finite image, or the box's edge's, rounds to at most the largest
// double (whose half spacing is 2^970). A crossing's parameter is not covered: on an
// axis the chord barely moves along it can overflow (identity, chord (0, 0) to
// (2^-1022, 2048) at the default box: the x edges), and there both ends lie inside on
// that axis, whose crossings decide no cut.
// A box near 2^1023 would let the ends' difference overflow, and the bounds below fail
// there.
//
// Nothing that reads a clipped plot's geometry sees the cut (reads, captures,
// the ends of an outline or a warp, bounds, layout): only the frame's drawing does. Within a frame, a
// clipped plot whose path, world and box are unchanged between shutter steps is cut once;
// across frames the clip runs on every frame, in constant time for a plot inside the box
// and in one pass over its segments for one that reaches past it.
//
// The total bound: for every well-formed path (verbs and points that agree, a complete
// polyline as the evaluator hands it; any doubles, infinities and NaN included), at
// every frame size, every point the clip writes is finite in float32 and its image, as
// computed in binary64, lies within the box grown by 2^-10 of its half extents; its exact
// image differs from the computed one by the image's own rounding (the spacing of
// doubles at the sum of its terms). Measured, the largest written image over the
// sweeps' ordinary range (below) is 1 + 8.7e-5 half extents, at its hardest corner (a
// frame of half extent 1, a zoom of 2^20, the node's origin 1e6 local units off: the
// image's own rounding of terms near 1e12), eleven times under the margin, and the
// comparison drops nothing there (TheSweepHoldsEveryProperty,
// TheGrownBoxDropsNothingInAnAuthorsRange). The ordinary range, where a clipped plot
// loses no segment to the comparison: ends' images within 1e15 of the box, a frame with
// half extents between 1 and 1e4, local coordinates within 1e6 of the node's origin,
// and a matrix of zoom 2^-20..2^20 (coefficients to 1e6), turned or sheared.
//
// A unit, on world axis k at local point (x, y): the spacing of doubles at
// max(|x|, |y|) times |w_k| + |w_(4+k)|, plus the spacing of doubles at
// |w_k x| + |w_(4+k) y| + |w_(12+k)| (the local doubles' spacing through the matrix, and
// the image's own rounding). A segment's term on axis k: the larger rounding of its
// ends' binary64 images on that axis (the spacing of doubles at the sum of each image's
// terms: the decision is taken on those images, and where the terms cancel it can put
// in the box an end that lies far out), plus 2^-104 of the larger magnitude of its
// local ends' coordinates times |w_k| + |w_(4+k)| (a cut's local coordinates are each
// the ends combined at a double-double parameter, to the rounding of the ends' size,
// and the row multiplies that).
//
// Bounds, of a path the clip builds, for every well-formed path at every frame size,
// every written point at its own (x, y), with its segment's term: its exact image lies
// outside the box by at most 1 unit and the term on each axis, and off the exact
// chord's line by at most 2 units and both axes' terms (summed); a cut lies within 1
// unit and the term of the edge the exact chord crosses there, along that edge's axis
// (along the chord a grazing crossing is ill-conditioned); the written piece runs in
// the segment's direction, or is shorter than a unit and the term (both cuts rounded
// onto about one point). Measured with the comparison off, the largest share of the
// term the points used was about 2^-6; with it on, the worst is about 0.4 units outside,
// at five frame sizes from half extents of 1e-16 to 3e18, ends out to the largest
// double, and mixed-axis matrices with 2^60 and 2^108 coefficients (curve_clip_test.cpp,
// the properties `by_frame_size` and `outside_by_farther_end`). Under the matrices an
// author meets the term is far under a unit at the box; under x' = x / 2 + 2048,
// y' = 2^108 (1.5 x - y) a cut computed as (0, -2^-95) for (0, 0) images 8192 out,
// 2^50 units at the point but within the term, and beyond the grown box, so not drawn.
// A chord with neither end far that lies wholly outside the box by more than the bound
// writes nothing; one that grazes the box within it, or with a far end within the
// double-double rounding of that end's image (2^-54 r units), writes the part its
// double-double images put in the box, which may be a short piece or nothing, and what
// it writes holds the bounds above.
//
// A path the clip returns whole is the caller's own object, its points as given, unread.
// Returned so are: a path whose bounds' corners, through the matrix, lie in the box and
// are held by float32 (its finite points are held by float32 and lie within the bound
// of the box; the bounds skip a point that is not finite, so such a point between
// in-box points comes back as it was given: AReturnedPathIsTheCallersOwnANaNIncluded);
// a path that is not drawable, and one with a quadratic or a Close, of which nothing
// is promised (such a path holding 1e39 is returned with it). The snapshot's
// writer leaves out a segment touching a point float32 does not hold
// (frame_snapshot.cpp `geometry()`; TheSnapshotLeavesOutASegmentFloat32CannotHold). A
// ParametricCurve's sampling and a SampledCurve's resource are written through
// polyline.h's PolylineWriter, which drops a point that is not finite in binary64
// (scene_test.cpp ASampledCurveEvaluatesFromItsResource,
// ASampledPlotReachesTheClipWithFinitePointsOnly); it passes a finite point float32
// cannot hold, which the clip then does not write. A warp writes what its map gives, a
// point that is not finite included: a path whose finite points lie in the box is
// returned whole, its NaN included, and the writer leaves such a point out (AWarpedPlotsPointThatIsNotFiniteIsLeftOutByTheSnapshot).
//
// Domain: a segment is drawn when neither end is extreme, at least one end is not far,
// both ends and their images are finite doubles, its local ends differ by less than a
// double holds, every point it would write is one float32 holds, and every cut's image
// lies in the grown box; any other segment is not drawn. A pole's bridge, sampled
// across it, has both ends far and is not drawn; so is a straight line sampled only at
// two ends both far (y = 1e20 x at x = -1 and 1, at the default frame): what such a
// plot shows comes from its samples within the far ratio. Nothing in view is dropped,
// where the decision and the local doubles can say so: of a segment drawn, the part of
// the exact chord in the box, less 5 units (at the box, each with the segment's term)
// and twice the rounding of its ends' images on every side, lies within what is
// written, in the segment's own direction, while the unit and the term at the box lie
// under the box's margin over the frame and under half the grown box's margin (so a cut
// on the edge to the bound is kept). So the frame's part is covered where, on each axis,
// those fit between the frame and the box; otherwise the decision is taken on images
// that may put the chord elsewhere, and nothing is promised. The size of an image does
// not bound the rounding of the terms that made it: ends 1.5 * 2^64 out under
// x' = (1 + 2^-52) x - y + 2048 image exactly to 2^-40 and in binary64 to 2048, and
// nothing is written (ImagesRoundedPastTheMarginPromiseNoCoverage). Where the unit at
// the box exceeds the margin (a node whose local origin lies so far off that its doubles
// are coarser than the margin, as at 2^65), no point that a clip can write in local
// units lies between the frame and the box's edge, and the frame's part may not be
// covered (LocalDoublesCoarserThanTheMarginCannotCoverTheFrame).
//
// As displayed: the snapshot narrows a path's local points and its transform to
// float32. Reach: the frame's part is covered on screen where float32's rounding of a
// cut's terms through the matrix (about 2^-24 of |w_k x| + |w_(4+k) y| + |w_(12+k)|) is
// also under the box's margin over the frame: terms up to about 3e10 world units at the
// default frame (a local origin 1e10 off at a scale of 1). Beyond that a clipped chord
// can lose what float32 happened to hold unclipped: under a translation of -2^40, the
// chord from local 2^40 to 2^40 + 2^20 reaches world 2^20 unclipped, and clipped at
// 2^40 + 1820 it narrows back to 2^40, both ends at the origin. Position: a cut is a new
// vertex, placed to float32's spacing of the node's local coordinates through the
// matrix, about 1.2e-7 of the local coordinate's size per unit of scale, which is what
// any vertex of that node already has (a sampled point is rounded the same way): at a
// local origin 2^19 off, a chord along y = x / 5, exact in float32, crosses x = 0 at
// y = -1/64 once clipped and narrowed (WhatFloat32HoldsOfALocalCoordinateLimitsCoverage
// pins both). These limits close when the snapshot's writer takes points through the
// transform in binary64 and the clip moves into frame space.
//
// What the clip reads is the node's world matrix, the polyline as displayed (the cached
// sampling, or its warp at this time) with its local bounds, and the half extents (from
// the composition's frame size and the stroke the snapshot writes: its width and its
// join's and cap's reach), and for the closure the draw's scene map (`to_scene`: the
// snapshot's writers pass scene_impl.h's draw_scene_map, the map they write on the draw and
// key every reuse of a cut on); and whether that instant's drawing is a plot that shows no
// fill (scene_impl.h NodePrep::clipped). The result is a function of those, in binary64 with a
// fixed order of operations. The snapshot's writer calls it (frame_snapshot.cpp drawn_path) on
// the evaluated scene's path, after its warp, for each draw: the scene itself keeps the whole
// curve, and every reader of it (a box or point read, a capture, an end of an outline or a warp,
// the node's bounds, layout) reads that. The cut is never stored in the scene or the sampling, and never
// kept past the frame (the writer's reuse within it: frame_snapshot.cpp drawn_once), so a
// curve sampled once at rest is cut afresh under each view.
//
// Cut, at each instant that draws it: Screen content that shows no fill then, and that has no
// dash. A plot whose shape changes (package.fbs OutlineCapture) is cut wherever its own drawing
// is the chosen one, before the change or after one into it; in between, its points are paired
// with the other end's and drawn as they are. The snapshot closes an outline to fill it, so
// a curve keeps its whole polyline while its fill shows: a filled plot with a pole reaches the
// renderer whole, as it did before the clip. Nothing refuses it: through the CPU mirror
// a filled 1/x on default axes draws, its outline closed from its end to its start (V7
// M2's report). A dash is laid along the whole curve, so a dashed curve keeps its whole
// polyline too: cut first, its dashes would be laid along the remainder in the box and
// slide as the view moves (ADashedPoleKeepsItsDashesAsTheViewMoves). A trim is taken on
// the whole curve before the cut (the evaluator trims, the snapshot cuts), so a trimmed
// curve is cut after its trim and its ends do not slide
// (ATrimmedCurveUnderAMovingViewDrawsAsTheSameVisiblePolylineUntrimmed). Left whole,
// then: a curve while it shows a fill, a dashed curve, and an outline between two shapes.
//
// Cubics (a ParametricCurve's own, plot.h CurveForm, and what a warp writes) are cut as
// view_cut (below) cuts a stroke's: a piece whose points' images all lie in the box is kept,
// one whose all lie beyond one edge ends the run, and any other is halved until it spans no more
// than a quarter of the box's half extent on each axis; what then still crosses an edge, over a
// hundred frames from the frame, is cut as its chord. So the bounds above hold of every point
// written. The closure is lines' alone: a path with cubics of which a subpath may close is
// drawn in chords first, within half a curve's tolerance on the frame, and cut as they are; not
// one whose ends both lie beyond one edge (a plot's branch between two poles), whose closing line shows
// nothing. An identity warp (scene_impl.h ClipEval::warp_identity) is its start path in its own
// verbs. A path with a quadratic or a Close passes as it is, and a filled region is clipped where it
// is built (python/palladion/plot/graphing.py).
// A segment with an end that is not finite is dropped and the run starts again at the
// next point, as the snapshot narrows such a point without the clip.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "palladion/curve/path.h"
#include "palladion/eval/scene.h"

namespace palladion::eval {

/// The clip box's half extents for a composition's frame size: 2^7 frames each way, so
/// the box is 2^8 frames wide and high. A frame size that is not positive, or that the
/// snapshot cannot write as a finite float32, is taken as the 8-unit-high frame the
/// evaluator's curve tolerance falls back to.
std::array<double, 2> curve_clip_half_extents(const std::array<double, 2>& frame_size);

/// The same box for a stroke that reaches `reach` frame units from its centerline (half
/// its width times its join's or cap's factor): on each axis the larger of 2^7 frames and
/// the frame plus twice `reach` (twice the region the stroke can paint the frame from), so it
/// grows only when the reach exceeds 63.5 frame sizes on an axis, and a chord along an edge of
/// the box stays half a frame and more off the frame, stroke and all (the closure's guard). A
/// `reach` that is not positive (NaN included) leaves the box as it is; one beyond the largest
/// the snapshot can emit (a width and a miter limit of float32's largest: about 2^255) is taken
/// as that, so no half extent exceeds about 2^256.
std::array<double, 2> curve_clip_half_extents(const std::array<double, 2>& frame_size, double reach);

/// A seam of a cut (clip_curve's `seams`): a subpath the clip cut whose closure the stroker may
/// decide either way, at the plain draw or a re-based one (K5.d): it passed the closure's gate
/// and its narrowing keeps it whole (the closure, above). Indices are into the cut as written.
/// The record holds both its forms: the open one (its runs as cut, nothing of its closing edge)
/// and the closed one (the closing edge's piece added, the seam joined where it can be), the
/// written one by `joined`, so that recut_seams writes the other without the source.
struct CutSeam {
  std::uint32_t begin = 0, end = 0;       // its verbs in the cut as written: [begin, end)
  std::array<double, 2> first{}, last{};  // its first and last points, as given
  bool joined = false;                    // written closed: the stroker closes the plain draw's
  std::uint32_t open_verbs = 0;           // the open form's verb count, from `begin`
  std::uint32_t open_last_run = 0;        // the open form's last run, its MoveTo, from `begin`
  std::uint32_t open_runs = 0;            // the open form's runs
  bool from_first = false;                // its first run starts at `first` as given
  bool pen = false;                       // its last run ends at `last` as given
  // The closing edge, last -> first, cut as an authored segment is: none where the two are the
  // same doubles (`closing_tried` false), else its piece in the box if any (`has_closing`),
  // which starts a run (`closing_move`: its start is a cut, or the pen is not at `last`), and
  // whose end is a cut (`closing_cut1`, so the pen is not at `first` after it).
  bool closing_tried = false, has_closing = false, closing_move = false, closing_cut1 = false;
  // Whether the plain draw's stroker test is taken on closed_run0 and closed_run1 (below): there is
  // such a run, and the chord between its ends, narrowed and imaged through the transform the
  // snapshot writes, does not stay off the frame (the closure, above).
  bool closed_run_tested = false;
  std::array<double, 2> closing0{}, closing1{};
  // The ends of the run the closed form ends with, where the closing makes one of three points or
  // more (the joined run, or the last run with the closing piece after it): cuts on the box, which
  // the stroker tests as a subpath's ends (issue #257). Where `closed_run_tested`, the plain draw's
  // closed form is written only where they do not pass (a re-based draw tests what the view cut
  // leaves of the run instead: rebased_seam_shows_chord). Zero where there is no such run.
  std::array<double, 2> closed_run0{}, closed_run1{};
};

/// Whether two lists of seams are the same, field by field, doubles by their bits (CutSeam has
/// padding, so it is never compared as bytes): for a memo's self-check of a kept cut's seams.
bool same_seams(std::span<const CutSeam> a, std::span<const CutSeam> b);

/// `path` cut to the box. `local_bounds` are `path`'s bounds (held with it): when
/// their corners lie in the box through `world`, `path` itself is returned. A path that is
/// not drawable (scene.h EvaluatedPath) is returned as it is: the clip never makes one so. A run that leaves the box and comes back becomes two runs, except across a
/// closed subpath's seam (the closure, above). Where
/// `grown_box_drops` is given, it counts the segments dropped because a cut imaged beyond
/// the grown box (for the sweep, which asserts there are none in the ordinary range).
/// Where `cut_bounds` is given, it receives the bounds of what is returned, as the snapshot's
/// K5.d switch reads them (RebaseInput::bounds): `local_bounds` when `path` itself is
/// returned, else the bounds of the cut's points, taken as each is written (every point the
/// clip writes is finite), in a z of 0; an empty cut's are empty.
/// Where `seams` is given, it receives the cut's seams (CutSeam), in the cut's order; none when
/// `path` itself is returned.
/// The scene map is the draw's (`to_scene`, below); this overload takes it as a draw not under the
/// view group carries it, its transform: narrowed_transform(world).
std::shared_ptr<const EvaluatedPath> clip_curve(const std::shared_ptr<const EvaluatedPath>& path,
                                                const Bounds& local_bounds, const Mat4& world,
                                                const std::array<double, 2>& half,
                                                std::size_t* grown_box_drops = nullptr,
                                                Bounds* cut_bounds = nullptr, std::vector<CutSeam>* seams = nullptr);
/// `to_scene`: the map the stroker's coincidence test reads for the draw of `path`
/// (curve::stroke_draw, through curve::scene_map: Draw2D.scene_map where the draw carries one,
/// else Draw2D.transform), as the snapshot writes it, float32. The weld (above) tests a cut
/// subpath's ends through it.
std::shared_ptr<const EvaluatedPath> clip_curve(const std::shared_ptr<const EvaluatedPath>& path,
                                                const Bounds& local_bounds, const Mat4& world,
                                                const curve::Affine& to_scene, const std::array<double, 2>& half,
                                                std::size_t* grown_box_drops = nullptr,
                                                Bounds* cut_bounds = nullptr, std::vector<CutSeam>* seams = nullptr);

/// `cut` (clip_curve's) with each seam's subpath written in the form `close[k]` names (closed, or
/// open), the other subpaths as they are. For decide_rebase, where a re-based draw's stroker
/// decides a seam otherwise than the plain draw's.
EvaluatedPath recut_seams(const EvaluatedPath& cut, std::span<const CutSeam> seams, const std::vector<bool>& close);

/// Whether the stroker closes seam `s`'s subpath at a draw re-based about `q0` (K5.d): its ends
/// less q0, narrowed to float32 as the snapshot narrows them, pass curve::stroker_closures through
/// `scene_map`, the re-based draw's (its scene map composed with T(q0), narrowed). False where an
/// end less q0 does not hold in float32. The points between are taken as the plain draw's narrowing
/// holds them (a seam's narrowing keeps it whole). decide_rebase writes the seam closed where this
/// passes and rebased_seam_shows_chord does not.
bool rebased_seam_closes(const CutSeam& s, const curve::Affine& scene_map, const std::array<double, 2>& q0);

/// Whether seam `s`'s closed form gives a draw re-based about `q0` a chord that can reach the frame
/// (the closure's guard, past K5.d's switch, on what that draw's stroker receives): of the run the
/// closed form ends with (CutSeam::closed_run0, where the closing makes one of three points or
/// more), the view cut through `world` to the stroke's box `box` (view_cut) leaves a run of three
/// points or more whose ends the stroker closes (tested as rebased_seam_closes tests the seam's)
/// and whose chord does not stay beyond `beyond` on one side of one axis as the draw places it:
/// both ends less q0, narrowed to float32, through the transform the writer writes for the draw
/// (`world` composed with T(q0) by rebased_affine, narrowed), with the margin the plain draw's guard
/// takes for the renderer's step to device pixels (the closure, above). `cut` holds the seam as
/// written (`s.joined` its form, at verbs [s.begin, s.end)). decide_rebase passes the frame's half
/// plus the stroke's reach plus a quarter frame as `beyond`.
bool rebased_seam_shows_chord(const EvaluatedPath& cut, const CutSeam& s, const Mat4& world,
                              const std::array<double, 2>& box, const std::array<double, 2>& beyond,
                              const curve::Affine& scene_map, const std::array<double, 2>& q0);

/// The transform the snapshot writes for an overlay draw through `world` (Draw2D.transform,
/// frame_snapshot.cpp draws): the world's 2D affine, each coefficient narrowed to float32. It is
/// the scene map of a draw not under the view group.
curve::Affine narrowed_transform(const Mat4& world);

// -- The view cut of a re-based overlay draw (C3 V7, K5.d) ------------------------------
// A draw under the view group whose magnitude passes the switch (frame_snapshot.cpp, the
// re-based form) is cut to a box about the view in double, then re-based and narrowed. Its
// fill and its stroke are cut apart: a fill closes each subpath and a stroke does not, so one
// shared cut would stroke a closing chord across the view or leave a fill open.
//
// - Stroke: each line segment is decided and cut as clip_curve decides and cuts a polyline's
//   (the same function, the same domain and bounds). A curve (QuadTo, CubicTo) is split by de
//   Casteljau in double: a piece whose control points' images all lie beyond one edge is
//   dropped and ends the run; one whose images all lie in the box is kept as it is; one whose
//   images span no more than a quarter of the box's half extent on each axis is kept as it is
//   (so it reaches at most a quarter past the box); any other is split at its middle. A closed
//   subpath cut anywhere becomes open runs whose ends lie beyond the box, its closing line cut
//   as a segment; the run that ends at the close and the run that starts at its first point
//   are welded into one, so a first point in the box keeps its join (no two caps there). A
//   closed subpath nothing of which is cut keeps its verbs and its Close.
// - Fill: each subpath is closed; a curve piece is split as above, a piece wholly beyond an
//   edge or small and spanning an edge replaced by its chord, a piece wholly inside kept;
//   then Sutherland-Hodgman against the box, the four half-planes in turn, tested on images.
//   Replacing a run outside a half-plane by the segment of its edge between its exit and its
//   entry adds a loop lying wholly outside, of winding 0 about any point inside, so the
//   winding number of every point inside the box is unchanged, nonzero and even-odd alike.
//   A crossing is placed as clip_curve places a cut, in its domain: one solved from two ends both
//   far, or with an end extreme, is not placed, nor is a point the arithmetic puts beyond the box
//   grown by 2^-10. The cut refuses such a subpath (`refused`), and the writer keeps the whole
//   draw in the plain form: a far fill (a rectangle past 4e15 frame units about the view among
//   them) draws today's bytes, its edges where trunk puts them. A far subpath outside the box is
//   refused too when the cut meets a crossing it will not place before it has emptied the ring
//   (x is clipped before y), and the draw then keeps the plain form. A subpath with a point or
//   image that is not finite is left out whole.
// - Total: for any doubles, infinities and NaN included, it terminates. A coordinate or image
//   that is not finite is decided before any comparison that steers the split (a NaN hull
//   fails every comparison); a stroke's segment with one is dropped, as clip_curve drops one.
//   A curve segment's split visits at most kViewCutPieces pieces and goes no deeper than
//   kViewCutDepth; a piece at either limit is written as its chord, cut as a line. Over the
//   ordinary range a segment takes at most 93 pieces measured (widest x (deepest + 1) at most
//   176), so the cap binds only beyond it, where image rounding exceeds the box: what such a
//   cut draws lies beyond float64's own limit already. Every point written is finite in binary64
//   and its image lies within the box grown by a quarter of its half extents (and 2^-10 of them
//   for a line's cut). The anchor q0 lies in the bounds of the cut and of its seams' closing
//   pieces (scene_impl.h rebase_anchor), inside the input's (a closing piece lies between two
//   input points), so a written
//   p - q0 overflows float32 only where an input coordinate exceeds half of float32's largest
//   value; below that, a segment the narrowing drops (narrowed_path) is one the plain form drops
//   too, whose input float32 cannot hold. Past it the re-based form can drop what the plain form
//   draws (a line from -3e38 to 3e38 under a world that scales x by 4e-38).
//   An incomplete path comes back empty.
enum class ViewCut : std::uint8_t { Fill, Stroke };
inline constexpr std::size_t kViewCutPieces = 4096;
inline constexpr int kViewCutDepth = 2100;
/// The most pieces of one curve segment the split visited at any one depth: a measured maximum, not
/// a derived bound, over the property sweep's population (20,000 paths of lines, quads and cubics,
/// each cut as a fill and as a stroke, in identity, zoomed, turned, singular, zero-scale and
/// extreme worlds, coordinates from 1e-300 to 1e300). The sweep holds every cut to it, and a
/// segment then to kViewCutWidest x (its depth + 1) pieces.
inline constexpr std::size_t kViewCutWidest = 12;
/// What one cut did, for tests: the pieces its curves' splits visited, the most any one curve
/// segment visited, the most one segment visited at any one depth, and the deepest a split went.
struct ViewCutStats {
  std::size_t pieces = 0, most = 0, widest = 0;
  int deepest = 0;
};
/// `refused`, when given, counts the fill subpaths the cut refused to place: a crossing it would
/// solve from two far ends or an extreme one, or a point it would write beyond the grown box. A far
/// subpath outside the box is refused too when the cut meets a crossing it will not place before it
/// has emptied the ring (x is clipped before y). The writer keeps a draw whose fill cut refuses
/// anything in the plain form (frame_snapshot.cpp).
EvaluatedPath view_cut(const EvaluatedPath& path, const Mat4& world, const std::array<double, 2>& half, ViewCut what,
                       ViewCutStats* stats = nullptr, std::size_t* refused = nullptr);

}  // namespace palladion::eval
