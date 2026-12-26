// A path in float64 seen as a sequence of curves (C3 V2, composite AD4 and AD8): the ground that
// trim, dash, warp, morph and the shape key share.
//
// A path's curves are its Line, Quad and Cubic verbs in order, and the line a Close draws when its
// subpath does not end where it began (beyond Manim's tolerance for equal points, atol 1e-6 and
// rtol 1e-5, so a Manim shape that closes up to rounding counts get_num_curves() curves); Moves,
// and a Close at the subpath's start, add none. A
// curve is addressed by its index and a parameter t in [0, 1], which is how Manim addresses the
// curves of a VMobject (four control points per curve, a line or a quadratic being one curve):
// the proportion of curves `a` names curve floor(a·N) at the residue (Manim's integer_interpolate).
//
// Everything here is IEEE float64 arithmetic and square roots, without contraction (root I3), so
// every host computes the same points.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/curve/path.h"

namespace palladion::curve {

// SVG order, in float64: x' = a x + c y + e, y' = b x + d y + f.
struct AffineD {
  double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
  std::array<double, 2> apply(double x, double y) const { return {a * x + c * y + e, b * x + d * y + f}; }
};

// What a path may carry at each of its points, control points included, beside x and y (C2: lines
// whose width varies, and the edge paint, whose page is docs/doperpowers/specs/2026-12-24-c2-edge-
// paint-design.md). They are coordinates of the curve like the other two: what cuts a curve cuts
// them by the same weights, and what bends one leaves them as they are, so a width stays where it
// was drawn on the shape.
enum class Number : std::uint8_t {
  Width = 0,  // the stroke's, as a share of the stroke width
  Soft = 1,   // how soft the edge is, as a share of the paint's softness
  Along = 2,  // the distance along the path at rest
};
constexpr std::uint8_t bit(Number n) { return std::uint8_t(1u << unsigned(n)); }

// A path in float64: Verb values and x, y per point, interleaved (the layout of a PathData
// resource and of the evaluator's paths).
struct PathD {
  std::vector<std::uint8_t> verbs;
  std::vector<double> points;
  std::uint8_t carries = 0;     // the bits of the Numbers it carries
  std::vector<double> numbers;  // for each point those it carries, in the order of Number
  bool empty() const { return verbs.empty(); }
  int each() const { return __builtin_popcount(carries); }  // numbers for a point
  // The place of `n` among a point's numbers; it must carry it.
  int place(Number n) const { return __builtin_popcount(carries & (bit(n) - 1)); }
  friend bool operator==(const PathD&, const PathD&) = default;
};

// Narrowed to float32, for the flattener and the stroker. A coordinate float cannot hold throws
// std::invalid_argument, as Path::from does.
Path to_path(const PathD& path);
PathD to_path_d(const Path& path);

// One curve: degree 1 (line), 2 or 3, its control points x, y (degree + 1 of them).
struct Curve {
  int degree = 1;
  std::array<double, 8> p{};
  std::uint32_t subpath = 0;
  bool closing = false;  // the line a Close draws
  std::array<double, 2> point(int k) const { return {p[2 * k], p[2 * k + 1]}; }
  std::array<double, 2> start() const { return point(0); }
  std::array<double, 2> end() const { return point(degree); }
};

// A position on a path's curves: curve `index` at parameter `t`.
struct CurvePos {
  std::uint32_t index = 0;
  double t = 0;
};

// Whether a subpath's ends are one point, by Manim's consider_points_equals_2d at its default
// tolerance (python/palladion/mobject/vmobject.py, _equal_2d, on the path's own points in
// float64): per coordinate, x then y, |first - last| <= 1e-6 + 1e-5 |last|, relative to the last
// point, so the test is not symmetric. The SDK applied it to a constant path's ends before it
// stopped writing Close (C3 AD4); an expression path's it decided by identity or alias. The one place that test lives in the engine: a Close whose
// subpath's ends meet draws no closing curve (Spline::of), and a subpath whose ends meet is closed
// for dashing (dash.h closed_for_dashing). Never a stroke's: the stroke closes a subpath by its
// own test on scene units (stroke.h stroke_draw, C1 K5.c).
bool ends_meet(const std::array<double, 2>& first, const std::array<double, 2>& last);

class Spline {
 public:
  struct Subpath {
    std::uint32_t first = 0, count = 0;  // its curves
    bool closed = false;                 // it ends with a Close (the source's; what partial emission keeps)
  };

  // Throws std::invalid_argument unless every subpath begins with a move and the points and their
  // numbers match the verbs. A subpath with no curve (a lone move) is kept with count 0. The line
  // a Close draws comes back to the start's numbers, but for its distance along, which goes on.
  // `pieces`, where the path's curves were cut into shorter ones (package.fbs PathVerbs.pieces): how
  // many of its segments, in order, each curve before the cut became, equal parts of its parameter.
  // It changes at_proportion alone. Throws where the counts do not add up to the path's segments, or
  // one is 0 or runs over the end of a subpath.
  static Spline of(const PathD& path, std::span<const std::uint32_t> pieces = {});

  const std::vector<Curve>& curves() const { return curves_; }
  const std::vector<Subpath>& subpaths() const { return subpaths_; }
  // The path's first point, and its last in drawing order: a trailing move's, or the start a
  // Close returns to.
  std::array<double, 2> first_point() const { return first_; }
  std::array<double, 2> last_point() const { return last_; }
  std::size_t size() const { return curves_.size(); }
  std::uint8_t carries() const { return carries_; }
  // The numbers of curve `i`, those of its control points one after another; null without any.
  const double* numbers(std::size_t i) const { return each_ ? &numbers_[i * 4 * std::size_t(each_)] : nullptr; }

  // Manim's integer_interpolate(0, N, a): (N - 1, 1) for a >= 1, (0, 0) for a <= 0 or NaN, else
  // (floor(a·N), a·N mod 1). Requires at least one curve. With pieces, N counts the curves before
  // the cut, and the position is on the piece that holds that parameter of its curve.
  CurvePos at_proportion(double a) const;

  // The part of the path between `from` and `to` (from <= to), as Manim's
  // pointwise_become_partial builds it: the first curve from its residue to 1, the curves
  // between whole, the last from 0 to its residue, or one curve between both residues when they
  // name the same curve. Curves keep their degree. A new subpath starts wherever the source's
  // does; a subpath's Close is kept when the part holds all of it. Appends to `out`, and with `pieces` how many of its
  // segments each curve before the cut now is.
  void extract(CurvePos from, CurvePos to, PathD& out, std::vector<std::uint32_t>* pieces = nullptr) const;

 private:
  void carry(const PathD& path);
  std::vector<Curve> curves_;
  std::vector<Subpath> subpaths_;
  std::vector<std::uint32_t> uncut_;  // with pieces: the first of each uncut curve's, else empty
  std::array<double, 2> first_{}, last_{};
  std::uint8_t carries_ = 0;
  int each_ = 0;
  std::vector<double> numbers_;  // 4 * each_ a curve
};

// The arc length of each curve of a spline as a running sum: N + 1 entries from 0.
struct ArcLengths {
  std::vector<double> lengths;     // per curve
  std::vector<double> cumulative;  // running sum from 0
  explicit ArcLengths(const Spline& spline);
  double total() const { return cumulative.back(); }
  // The position at arc length `s` from the start: (0, 0) for s <= 0, (N - 1, 1) at or beyond
  // the end, else on the first curve whose span [start, end) holds s, at the parameter whose
  // length from the curve's start is the remainder; a length within 1e-12 of the shorter curve
  // beside a joint is the joint. Requires at least one curve.
  CurvePos at(const Spline& spline, double s) const;
  // The arc length from the path's start to `pos`.
  double to(const Spline& spline, CurvePos pos) const;
};

// The position at arc length `s` within the curves [first, first + lengths.size()), given their
// lengths and running sum (lengths.size() + 1 entries from 0), by ArcLengths::at's rule.
CurvePos at_length_in(const Spline& spline, std::span<const double> cumulative, std::span<const double> lengths,
                      std::uint32_t first, double s);

// Manim's partial_bezier_points: the part of the curve with parameter in [a, b] (0 <= a <= b <=
// 1), by its portion matrix for degrees 1 to 3; a == 1 gives the end point repeated, b == 0 the
// start point.
Curve partial(const Curve& c, double a, double b);
// The same for whatever stands at a curve's `degree` + 1 control points, `each` numbers at every one,
// x and y being two such: the one function that cuts a curve with what it carries. `out` as `in`,
// and not the same memory.
void partial(const double* in, int degree, int each, double a, double b, double* out);

// The path with its distances along (Number::Along) at every point: 0 at each subpath's start, and
// between a curve's ends such that they grow at its ends as fast as the curve does.
PathD with_distances(PathD path);

// The point and the derivative of a curve at t.
std::array<double, 2> curve_point(const Curve& c, double t);
std::array<double, 2> curve_derivative(const Curve& c, double t);

// Arc length of a curve over [0, t], to a relative accuracy near 1e-13 of the curve's length:
// adaptive Gauss–Legendre on the speed, split where a coordinate of the derivative vanishes,
// on a copy scaled by a power of two so no square overflows; exact for a line.
double curve_length(const Curve& c, double t = 1);
// The parameter at which a curve's arc length from its start is s (0 <= s <= its length).
double curve_parameter_at_length(const Curve& c, double s);

}  // namespace palladion::curve
