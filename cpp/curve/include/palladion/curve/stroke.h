// Stroke expansion: a stroked path becomes the outline of its stroke, filled with the non-zero
// rule (C1 K5; strokes reach Tier 0 as fills, FD9).
//
// The centre line is flattened within half the tolerance, and finer where needed so that the
// normal turns little enough between points for the offset at half the width to stay within the
// other half; every outline point of a curve lies on a true normal, and caps and joins are built
// on the true tangents. Arcs of round joins and caps are within half the tolerance. An open
// subpath's outline is one contour (left side, end cap, right side back, start cap), a closed
// one's two (each side as a loop), but for a closed one whose centre line is two vertices
// (below). Every part winds the same way, so the non-zero fill of the
// outline is the union of the regions its normals sweep, the joins and the caps wherever they
// overlap; where a curve turns tighter than the half width, the region beyond the centre of
// curvature is wound the same way too. An inner join between lines is cut at the intersection of
// the two offset lines when it lies on both, and routed through the vertex otherwise. Vertices
// where two pieces meet with one tangent take a round join whatever the style says.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "palladion/curve/path.h"

namespace palladion::curve {

enum class Cap : uint8_t { Butt, Square, Round };
enum class Join : uint8_t { Miter, Round, Bevel };

struct StrokeStyle {
  float width = 1;
  Cap cap = Cap::Butt;
  Join join = Join::Miter;
  // SVG's: a miter join whose length over the width exceeds the limit is bevelled; below 1 is 1.
  float miter_limit = 4;
  // The width at each of the path's points, control points included, as a share of `width`; empty:
  // whole everywhere, and the outline is the one it is without this field, bit for bit.
  std::span<const float> widths{};
};

// A line whose width varies is what a round pen draws that is pressed more and less: the union of
// the circles along the centre line, whose diameters go from point to point as the curves of
// `widths` do. Its sides are the circles' common tangent lines, so a side leans where the width
// grows; joins and caps stand on the sides, and a butt or a square cap cuts across at the end. A
// closed subpath whose width at its end is not that at its start is not joined there.

// The outline of `path` stroked with `style`, in the path's own units, made of lines only and
// within `tolerance` of the exact stroke. A subpath whose points all coincide draws a dot with
// round caps; with square caps it draws an axis-aligned square when it is open (SVG's rule) and
// nothing when it is closed, and with butt caps nothing. A closed one is what the pinned Manim's
// Cairo camera strokes (it closes every such subpath, stroke_draw below), and Cairo draws a closed
// degenerate subpath as a dot under round caps and not at all otherwise. A closed subpath whose
// flattened centre line is exactly two distinct vertices runs out and back over the same ground;
// Cairo joins its ends with a half turn's join, which is flat at the end point under Miter (no
// limit lets an exact half turn through) and Bevel and a half disc under Round, the cap playing no
// part. Such a subpath is stroked as one contour, the open subpath's stroke with butt caps (round
// caps under Round), whenever that outline is within the tolerance of the closed stroke Cairo's
// joins give it, and keeps a closed subpath's two loops otherwise. Decided at each of its two
// vertices: the tangents reverse, the tilt from exact reversal moves the end's offset point by at
// most half the tolerance, and under Miter no miter passes the limit. So one line segment, lines
// that come back to the same two points, and a straight curve the flattener takes in one step (its
// handles' float32 rounding included) become one line; a curve bent within the tolerance and closed
// by its chord whose corner would show keeps its loops (C1 K5.f; the pinned Manim's Cairo 1.18.6,
// rendered). A closed centre line of three or more vertices
// keeps its two loops. So does a straight curve whose float32 control points are collinear but
// unevenly spaced, by a second difference beyond about two thirds of the tolerance: the flattener
// takes it in several steps. A Manim Line's handles at thirds reach that once 135 px per unit times
// the magnification times the float ulp of its coordinates passes about 0.03 px (about 460x for a
// line 7 units out), and its two loops' coverage then differs from the open stroke's by up to 8
// codes along its edges (Tier 0's Hybrid64, 4 px wide; C1 K5.f's named limit). Throws
// std::invalid_argument for a negative or non-finite width or a tolerance that is not positive,
// std::length_error for a curve that needs more than 2^22 segments, std::range_error for an
// outline that leaves float's range; every vertex it returns is finite.
Path stroke(const Path& path, const StrokeStyle& style, float tolerance);

// Whether the pinned Manim takes two points for one: Manim CE 0.20.1's
// VMobject.consider_points_equals_2d(p0, p1) with VMobject's default tolerance_for_point_equality.
// Per coordinate, x then y, |p0 - p1| <= 1e-6 + 1e-5 |p1|: the relative term is taken against the
// second point, so the test is not symmetric. The same expressions in double, in Manim's order.
bool manim_points_equal_2d(double x0, double y0, double x1, double y1);

// One subpath of a 2D draw's path that draws something, as stroke_draw decides its closure (Manim's
// camera, below). `first` and `last` index its first and last points in the path's points;
// `controls` counts the last curve's points before `last`; `after_verb` is the verb after which
// stroke_draw puts a Close (the subpath's own Close when `has_close`). `closes`:
// manim_points_equal_2d(first, last), in that order, on the points placed in scene units by
// `to_scene` in double, so the stroker joins the seam, adding a Close where `has_close` is false. A
// subpath with its own Close is stroked closed whatever `closes` says; there `closes` decides only
// stroke_draw's snap of its ends.
struct SubpathClosure {
  size_t first, last;
  size_t controls;
  size_t after_verb;
  bool has_close;
  bool closes;
};

// Every subpath of `local` that draws something, in order, with the closure stroke_draw gives it:
// the decision stroke_draw makes, made here and only here, so that a writer that cuts a path
// (cpp/eval's curve clip) decides closure as the stroker will. A subpath begins at a move, or at a
// drawing verb after a close (at the closed subpath's start).
std::vector<SubpathClosure> stroker_closures(const Path& local, const Affine& to_scene);

// The stroke of a 2D draw, as the pinned Manim's camera strokes it: the one entry through which
// every caller that strokes a draw goes (Tier 0's overlay lists, K9's PDL converter), so that all
// of them join the same subpaths (C1 K5.c).
//
// Manim's camera (camera.py, set_cairo_context_path) closes every subpath whose first and last
// points are one by manim_points_equal_2d(first, last), at every frame, whatever made the path, on
// the points as they lie in the scene before the camera maps them to pixels. Here likewise: each
// subpath of `local` that draws something (a verb other than a move) and whose first and last
// points, placed in scene units by `to_scene` (evaluated in double), pass that test is stroked
// closed: a Close follows it unless one already does, and its corner is joined, not capped. Where
// its ends in `device` lie on one step of Cairo's 1/256 grid (24.8 fixed point, so the same point
// to Cairo), its last point becomes its first exactly and the close adds no segment, whose
// direction rounding would choose; farther apart, its ends stay and the close draws the line
// between them, as Cairo's does. A subpath
// begins at a move, or at a drawing verb after a close (at the closed subpath's start).
//
// `local` is the path in its own units as the package carries it; `to_scene` the map from those
// units to scene units, which a caller takes from curve::scene_map (scene_map.h) and nowhere else:
// today the draw's transform, and with any 2D camera divided out once one exists, since Manim
// tests the points before its camera (the interface ledger's row "The stroke's coincidence test
// reads scene units"); `device` the same path mapped by the caller into output pixels (where the
// outline is wanted, and Cairo's grid lies), with `local`'s verbs and one point per point of `local`. When no subpath is closed
// by the test, the result is stroke(device, style, tolerance) itself. Throws as stroke() does, and std::invalid_argument
// when `device` does not have `local`'s verbs and point count.
//
// A piece the writer cut can pass the test where Manim's uncut line does not: once a
// magnification times a coordinate's distance from the scene origin reaches about 1e6 (a plane's
// lattice line cut to the view, C3 V7), the piece is stroked closed. A piece whose centre line is
// one segment, as a lattice line's is, then strokes as the open segment with its ends joined,
// which is the open stroke wherever its ends are not, so inside the frame. A cut piece of several points that passes
// the test gets a closing chord Manim never draws (about 2e8 out with today's clip box): C1's
// named limit, issue #257, whose cure decides closure where the uncut source is known and carries
// it with the draw.
Path stroke_draw(const Path& local, const Affine& to_scene, const Path& device, const StrokeStyle& style,
                 float tolerance);

// The strokes of N5's 2D function (C12; the design's *Strokes*). There a stroke's outline does not
// depend on where the draw is, so what stroke_draw decides at once comes in two parts, with the
// rest of the work in stroke():
//
// closed_subpaths: which subpaths close, stroker_closures' own decision, one bit per subpath that
// draws something (bit n % 32 of word n / 32). It reads verbs and end points only. Throws
// std::invalid_argument for arrays that are not a path; it does not look for non-finite points.
void closed_subpaths(std::span<const uint8_t> verbs, std::span<const std::array<float, 2>> points,
                     const Affine& to_scene, std::vector<uint32_t>& closed);
// stroke_outline: the outline of `path`, which carries the linear part of its map and no
// translation. A closing subpath's last point, and any control point of its last curve as near,
// moves onto its first when they are at most `closing` apart in each axis. (stroke_draw's test, one
// step of Cairo's 1/256 px grid, depends on where the path lies on that grid; this one does not.)
// Throws as stroke() does, and std::invalid_argument when a subpath has no bit in `closed`.
// `curves`: a curve's sides and an arc are quadratics, each within a fifth of the tolerance and in
// place of several lines. Lines remain where the path has them, where a curve stops, and where it
// turns as tight as half the width or nearly.
Path stroke_outline(const Path& path, std::span<const uint32_t> closed, float closing, const StrokeStyle& style,
                    float tolerance, bool curves = true);

// An outline as it is made: closed contours, the points of contour i up to `ends[i]`. A point with
// `controls` set, never a contour's first or last, is the control point of a quadratic between its
// neighbours; lines join the others, and the last to the first where they differ.
struct Contours {
  std::vector<Point> points;
  std::vector<uint8_t> controls;
  std::vector<uint32_t> ends;
  // From Stroker::sides only. The line to point `end` stands for the side of a cubic of the centre line, or of a part of one:
  // of `curve`, or that turned round where `back`, at distance `half` on its left. Both ends lie on the curve's own normals.
  // In the points' order.
  struct Side {
    uint32_t end, curve;
    bool back;
  };
  // A cubic as the path has it, and which part of it: number `index` of 2^depth equal ones by the parameter. A part's own points
  // are rounded, which a zoom shows, so who draws it takes them after the last map.
  struct Curve {
    std::array<Point, 4> p;
    uint32_t chords;  // equal steps of the parameter that keep the side within the tolerance: two or more
    uint32_t depth = 0, index = 0;
    std::array<Point, 4> part() const;  // the part's points, each rounded once
  };
  std::vector<Side> sides;
  std::vector<Curve> curves;
  float half = 0;
};
// stroke_outline of a path given by its arrays and the linear part (a, b, c, d) of its map, into
// memory kept from one outline to the next: the result holds until then. Of one thread.
class Stroker {
 public:
  Stroker();
  ~Stroker();
  const Contours& outline(std::span<const uint8_t> verbs, std::span<const std::array<float, 2>> points,
                          const std::array<float, 4>& linear, std::span<const uint32_t> closed, float closing,
                          const StrokeStyle& style, float tolerance);
  // The same outline with the sides of its curves left as such, for whoever cuts them into chords himself (N5's front
  // passes). A curve comes in as few pieces as can be cut in equal steps. Where it turns nearly as tight as half the width
  // or stops, and in a line whose width varies, the outline is lines as ever.
  const Contours& sides(std::span<const uint8_t> verbs, std::span<const std::array<float, 2>> points,
                        const std::array<float, 4>& linear, std::span<const uint32_t> closed, float closing,
                        const StrokeStyle& style, float tolerance);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace palladion::curve
