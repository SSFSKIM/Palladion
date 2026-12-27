// V2's curve operations against analytic fixtures (C3 composite, V2 acceptance: arc-length trim
// and dashing within the flattening bound), and their structural rules.
#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <string>
#include <vector>

#include "palladion/curve/dash.h"
#include "palladion/curve/flatten.h"
#include "palladion/curve/shape_key.h"
#include "palladion/curve/stroke.h"
#include "palladion/curve/trim.h"

using namespace palladion::curve;

namespace {

// The flattening bound: K5 pins strip output at 0.05 px; at 1080p a frame unit is 135 px.
constexpr double kBound = 0.05 / 135;

PathD polyline(std::initializer_list<std::array<double, 2>> pts, bool close = false) {
  PathD p;
  bool first = true;
  for (const auto& q : pts) {
    p.verbs.push_back(std::uint8_t(first ? Verb::Move : Verb::Line));
    p.points.insert(p.points.end(), {q[0], q[1]});
    first = false;
  }
  if (close) p.verbs.push_back(std::uint8_t(Verb::Close));
  return p;
}

// A unit circle of n cubic arcs, counterclockwise from (1, 0), closed by its last arc.
PathD circle(int n) {
  PathD p;
  const double step = 2 * std::numbers::pi / n, h = 4.0 / 3.0 * std::tan(step / 4);
  p.verbs.push_back(std::uint8_t(Verb::Move));
  p.points.insert(p.points.end(), {1, 0});
  for (int i = 0; i < n; ++i) {
    const double a0 = i * step, a1 = (i + 1) * step;
    p.verbs.push_back(std::uint8_t(Verb::Cubic));
    p.points.insert(p.points.end(), {std::cos(a0) - h * std::sin(a0), std::sin(a0) + h * std::cos(a0),
                                     std::cos(a1) + h * std::sin(a1), std::sin(a1) - h * std::cos(a1),
                                     std::cos(a1), std::sin(a1)});
  }
  p.verbs.push_back(std::uint8_t(Verb::Close));
  return p;
}

std::array<double, 2> first_point(const PathD& p) { return {p.points[0], p.points[1]}; }
std::array<double, 2> last_point(const PathD& p) { return {p.points[p.points.size() - 2], p.points.back()}; }

int count(const PathD& p, Verb v) { return int(std::count(p.verbs.begin(), p.verbs.end(), std::uint8_t(v))); }

}  // namespace

TEST(ArcLength, ParabolaMatchesItsClosedForm) {
  Curve q;  // y = x^2 on [0, 1]
  q.degree = 2;
  q.p = {0, 0, 0.5, 0, 1, 1};
  const double exact = std::sqrt(5.0) / 2 + std::asinh(2.0) / 4;
  EXPECT_NEAR(curve_length(q), exact, 1e-13);
  // The parameter at half the length is x there: x sqrt(1 + 4x^2) / 2 + asinh(2x) / 4 = exact / 2.
  const double t = curve_parameter_at_length(q, exact / 2);
  const double x = t;  // x(t) = t for this curve
  EXPECT_NEAR(x * std::sqrt(1 + 4 * x * x) / 2 + std::asinh(2 * x) / 4, exact / 2, 1e-12);
}

TEST(ArcLength, StraightCubicWithUnevenHandles) {
  // A straight cubic parameterised unevenly: length 3, and a fraction of its length is that
  // fraction of the way along, whatever t gives it.
  PathD p;
  p.verbs = {std::uint8_t(Verb::Move), std::uint8_t(Verb::Cubic)};
  p.points = {0, 0, 0.2, 0, 0.4, 0, 3, 0};
  const PathD out = trim(p, 0.25, 0.75, TrimMode::ArcLength);
  EXPECT_NEAR(first_point(out)[0], 0.75, 1e-12);
  EXPECT_NEAR(last_point(out)[0], 2.25, 1e-12);
  // By proportion of curves it is the parameter instead.
  const PathD by_t = trim(p, 0.25, 0.75, TrimMode::Proportion);
  Curve c;
  c.degree = 3;
  c.p = {0, 0, 0.2, 0, 0.4, 0, 3, 0};
  EXPECT_NEAR(first_point(by_t)[0], curve_point(c, 0.25)[0], 1e-15);
}

TEST(Trim, PolylineByArcLength) {
  const PathD p = polyline({{0, 0}, {3, 0}, {3, 4}});  // length 7
  const PathD out = trim(p, 0.2, 0.8, TrimMode::ArcLength);
  EXPECT_NEAR(first_point(out)[0], 1.4, 1e-14);
  EXPECT_NEAR(first_point(out)[1], 0.0, 1e-14);
  EXPECT_NEAR(last_point(out)[0], 3.0, 1e-14);
  EXPECT_NEAR(last_point(out)[1], 2.6, 1e-14);
  EXPECT_EQ(out.verbs, (std::vector<std::uint8_t>{0, 1, 1}));
}

TEST(Trim, CircleByArcLengthLandsAtTheAngle) {
  const PathD c = circle(8);
  for (double f : {0.1, 0.3, 0.55, 0.9}) {
    const PathD out = trim(c, 0, f, TrimMode::ArcLength);
    const auto e = last_point(out);
    double angle = std::atan2(e[1], e[0]);
    if (angle < 0) angle += 2 * std::numbers::pi;
    EXPECT_NEAR(angle, 2 * std::numbers::pi * f, kBound) << f;  // unit radius: an angle is a length
    EXPECT_NEAR(std::hypot(e[0], e[1]), 1.0, kBound);
  }
}

TEST(Trim, KeepsCloseOnlyForAWholeSubpath) {
  PathD two = polyline({{0, 0}, {1, 0}, {1, 1}}, true);  // a closed triangle: 3 curves with its closing line
  const PathD second = polyline({{5, 0}, {6, 0}, {6, 1}}, true);
  two.verbs.insert(two.verbs.end(), second.verbs.begin(), second.verbs.end());
  two.points.insert(two.points.end(), second.points.begin(), second.points.end());
  ASSERT_EQ(Spline::of(two).size(), 6u);
  // [0, 0.6]: all of the first triangle (its Close kept), a part of the second's first edge.
  const PathD out = trim(two, 0, 0.6, TrimMode::Proportion);
  EXPECT_EQ(out.verbs, (std::vector<std::uint8_t>{0, 1, 1, 4, 0, 1}));
  // [0.1, 0.5]: the first triangle cut, so open, and its closing line drawn as a line; 0.5 is
  // curve 3 at 0, where Manim's partial path ends on a zero-length curve.
  const PathD cut = trim(two, 0.1, 0.5, TrimMode::Proportion);
  EXPECT_EQ(count(cut, Verb::Close), 0);
  EXPECT_EQ(cut.verbs, (std::vector<std::uint8_t>{0, 1, 1, 1, 0, 1}));
  EXPECT_TRUE(trim(two, 0.6, 0.4, TrimMode::Proportion).empty());
  EXPECT_EQ(trim(two, 0, 1, TrimMode::ArcLength), two);
}

TEST(Trim, DegenerateEndStrokesLikeTheCutPath) {
  // Manim's partial path at an integer proportion ends on a zero-length curve; the stroke is
  // that of the path without it.
  const PathD sq = polyline({{0, 0}, {1, 0}, {1, 1}, {0, 1}}, true);
  const PathD half = trim(sq, 0, 0.5, TrimMode::Proportion);
  ASSERT_EQ(half.verbs, (std::vector<std::uint8_t>{0, 1, 1, 1}));
  EXPECT_EQ(last_point(half)[0], 1.0);
  EXPECT_EQ(last_point(half)[1], 1.0);
  const PathD plain = polyline({{0, 0}, {1, 0}, {1, 1}});
  for (Cap cap : {Cap::Butt, Cap::Round}) {
    StrokeStyle style;
    style.width = 0.1f;
    style.cap = cap;
    const Path a = stroke(to_path(half), style, 1e-3f), b = stroke(to_path(plain), style, 1e-3f);
    std::vector<Segment> sa, sb;
    flatten(a, Affine{}, 1e-3f, sa);
    flatten(b, Affine{}, 1e-3f, sb);
    Bounds ba, bb;
    for (const auto& s : sa) ba.add(s.x0, s.y0), ba.add(s.x1, s.y1);
    for (const auto& s : sb) bb.add(s.x0, s.y0), bb.add(s.x1, s.y1);
    EXPECT_NEAR(ba.x0, bb.x0, 1e-6);
    EXPECT_NEAR(ba.x1, bb.x1, 1e-6);
    EXPECT_NEAR(ba.y0, bb.y0, 1e-6);
    EXPECT_NEAR(ba.y1, bb.y1, 1e-6);
  }
}

TEST(Dash, PatternAlongAPolyline) {
  const PathD p = polyline({{0, 0}, {3, 0}, {3, 4}});
  const PathD out = dash(p, DashPattern{{1, 0.5}, 0.25});
  // Dashes at [0, 0.75], [1.25, 2.25], [2.75, 3.75], [4.25, 5.25], [5.75, 6.75].
  const std::vector<double> starts = {0, 1.25, 2.75, 4.25, 5.75}, ends = {0.75, 2.25, 3.75, 5.25, 6.75};
  auto at = [](double s) { return s <= 3 ? std::array<double, 2>{s, 0} : std::array<double, 2>{3, s - 3}; };
  std::vector<std::array<double, 2>> firsts, lasts;
  double x = 0, y = 0;
  std::size_t k = 0;
  for (std::uint8_t v : out.verbs) {
    if (v == std::uint8_t(Verb::Move)) {
      if (!firsts.empty()) lasts.push_back({x, y});
      firsts.push_back({out.points[k], out.points[k + 1]});
    }
    x = out.points[k], y = out.points[k + 1], k += 2;
  }
  lasts.push_back({x, y});
  ASSERT_EQ(firsts.size(), starts.size());
  for (std::size_t i = 0; i < starts.size(); ++i) {
    EXPECT_NEAR(firsts[i][0], at(starts[i])[0], 1e-14);
    EXPECT_NEAR(firsts[i][1], at(starts[i])[1], 1e-14);
    EXPECT_NEAR(lasts[i][0], at(ends[i])[0], 1e-14);
    EXPECT_NEAR(lasts[i][1], at(ends[i])[1], 1e-14);
  }
}

TEST(Dash, PatternRestartsOnEachSubpathAndCanBeWhole) {
  PathD two = polyline({{0, 0}, {2, 0}});
  const PathD second = polyline({{0, 1}, {2, 1}});
  two.verbs.insert(two.verbs.end(), second.verbs.begin(), second.verbs.end());
  two.points.insert(two.points.end(), second.points.begin(), second.points.end());
  const PathD out = dash(two, DashPattern{{0.5, 0.5}, 0});
  EXPECT_EQ(count(out, Verb::Move), 4);  // two dashes per unit-spaced subpath of length 2
  EXPECT_EQ(dash(two, DashPattern{{0, 0}, 0}).verbs, (std::vector<std::uint8_t>{0, 1, 0, 1}));
  EXPECT_THROW(dash(two, DashPattern{{1, -1}, 0}), std::invalid_argument);
}

TEST(Dash, CircleDashesHaveEqualArcLengths) {
  const PathD c = circle(8);
  const Spline s = Spline::of(c);
  const ArcLengths lengths(s);
  const auto dashes = manim_dashes(s, &lengths, ManimDash{12, 0.4, 0.3, true});
  ASSERT_EQ(dashes.size(), 12u);
  const double want = 2 * std::numbers::pi * 0.4 / 12;
  for (const Dash& d : dashes) {
    double len = 0;
    for (const Span& part : d.parts) len += lengths.to(s, part.to) - lengths.to(s, part.from);
    EXPECT_NEAR(len, want, kBound);
  }
}

// Manim's DashedLine count: max(2, ceil((chord / dash_length) * ratio)), in that order.
TEST(Dash, ManimsDashedLineCountIsFromTheChord) {
  const auto count = [](const PathD& p, double length, double ratio) {
    return manim_dash_count(Spline::of(p), length, ratio);
  };
  const auto line = [](double x, double y) { return polyline({{0, 0}, {x, y}}); };
  // On a count change exactly: (2 / 0.5) * 0.5 is 2, and the next length up is past it.
  EXPECT_EQ(count(line(2, 0), 0.5, 0.5), 2u);
  EXPECT_EQ(count(line(std::nextafter(2.0, 3.0), 0), 0.5, 0.5), 3u);
  EXPECT_EQ(count(line(3, 0), 0.5, 0.5), 3u);
  EXPECT_EQ(count(line(1.8, 2.4), 0.5, 0.5), 3u);  // a chord of 3 that its squares sum to exactly
  EXPECT_EQ(count(line(5.5, 0), 0.5, 0.5), 6u);
  // The order: (1.5 / 0.3) * 0.8 is 4 exactly; 1.5 * 0.8 / 0.3 and 1.5 / (0.3 / 0.8) are above it.
  EXPECT_EQ(count(line(1.5, 0), 0.3, 0.8), 4u);
  EXPECT_GT(1.5 * 0.8 / 0.3, 4.0);
  EXPECT_GT(1.5 / (0.3 / 0.8), 4.0);
  // The chord, not the arc: a cubic bowed far from its ends' line counts as the line does.
  PathD bowed;
  bowed.verbs = {std::uint8_t(Verb::Move), std::uint8_t(Verb::Cubic)};
  bowed.points = {0, 0, 0, 4, 3, 4, 3, 0};
  EXPECT_GT(ArcLengths(Spline::of(bowed)).total(), 6);
  EXPECT_EQ(count(bowed, 0.5, 0.5), 3u);
  // From the path's first point to its last: across subpaths, and to a trailing move's point.
  PathD two = polyline({{0, 0}, {1, 0}});
  const PathD second = polyline({{0, 1}, {4, 0}});
  two.verbs.insert(two.verbs.end(), second.verbs.begin(), second.verbs.end());
  two.points.insert(two.points.end(), second.points.begin(), second.points.end());
  EXPECT_EQ(count(two, 0.5, 0.5), 4u);
  PathD moved_on = line(1, 0);
  moved_on.verbs.push_back(std::uint8_t(Verb::Move));
  moved_on.points.insert(moved_on.points.end(), {6, 0});
  EXPECT_EQ(count(moved_on, 0.5, 0.5), 6u);
  // Never below two: ends that coincide, a path that closes, a ratio of zero or below.
  EXPECT_EQ(count(polyline({{0, 0}, {3, 0}, {0, 0}}), 0.5, 0.5), 2u);
  EXPECT_EQ(count(polyline({{0, 0}, {3, 0}, {3, 4}}, true), 0.5, 0.5), 2u);
  EXPECT_EQ(count(line(0.1, 0), 0.5, 0.5), 2u);
  EXPECT_EQ(count(line(9, 0), 0.5, 0.0), 2u);
  EXPECT_EQ(count(line(9, 0), 0.5, -0.5), 2u);
  // The limit of manim_dashes: 2^20 is a count, and anything above it is none.
  EXPECT_EQ(count(line(1, 0), 0x1p-21, 0.5), 1u << 20);
  EXPECT_EQ(count(line(1 + 0x1p-20, 0), 0x1p-21, 0.5), std::nullopt);
  EXPECT_EQ(count(line(1, 0), 0x1p-1074, 0.5), std::nullopt);  // the quotient overflows
  EXPECT_EQ(count(line(1, 0), 0x1p-1074, 0.0), 2u);            // and times zero is no number: two
  EXPECT_EQ(count(line(0x1p600, 0), 0.5, 0.5), std::nullopt);  // the chord's square overflows
}

TEST(Dash, TrimCutsWhatTheDashesLeave) {
  const PathD p = polyline({{0, 0}, {10, 0}});
  const Spline s = Spline::of(p);
  const ArcLengths lengths(s);
  const auto dashes = pattern_dashes(s, lengths, DashPattern{{1, 1}, 0});  // [0,1], [2,3], ... [8,9]
  PathD out;
  const auto span = trim_span(s, &lengths, 0.25, 0.65, TrimMode::ArcLength);
  ASSERT_TRUE(span);
  draw_dashes(s, dashes, &*span, out);
  EXPECT_FALSE(trim_span(s, &lengths, 0.8, 0.2, TrimMode::ArcLength));  // empty: the caller draws nothing
  // [2.5, 3], [4, 5], [6, 6.5]: the pattern stays where it was, cut by the trim.
  EXPECT_EQ(out.points, (std::vector<double>{2.5, 0, 3, 0, 4, 0, 5, 0, 6, 0, 6.5, 0}));
}

TEST(Dash, WrappedManimDashIsOnePiece) {
  const PathD c = circle(8);
  const PathD out = dash(c, ManimDash{5, 0.5, 0.8, false});
  EXPECT_EQ(count(out, Verb::Move), 5);  // the dash across (1, 0) continues through it
}

TEST(ArcLength, HugeCoordinatesAndReversals) {
  Curve big;  // a straight quadratic whose squared differences overflow
  big.degree = 2;
  big.p = {0, 0, 1e155, 0, 2e155, 0};
  EXPECT_NEAR(curve_length(big) / 2e155, 1.0, 1e-13);
  Curve back;  // turns at t = 0.005, x = -0.0025, then runs to 99
  back.degree = 2;
  back.p = {0, 0, -0.5, 0, 99, 0};
  EXPECT_NEAR(curve_length(back), 99.005, 1e-11);
}

TEST(ArcLength, JointsSnapByTheirOwnDistance) {
  const PathD far = polyline({{0, 0}, {1, 0}, {2, 0}, {1e12, 0}});
  const Spline s = Spline::of(far);
  const ArcLengths l(s);
  const CurvePos p = l.at(s, 0.5);
  EXPECT_EQ(p.index, 0u);
  EXPECT_NEAR(p.t, 0.5, 1e-15);
  // A zero-length contour between two unit lines: a length just short of the joint is the joint.
  PathD z = polyline({{0, 0}, {1, 0}});
  const PathD dot = polyline({{999, 0}, {999, 0}});
  const PathD after = polyline({{1, 0}, {2, 0}});
  for (const PathD* q : {&dot, &after}) {
    z.verbs.insert(z.verbs.end(), q->verbs.begin(), q->verbs.end());
    z.points.insert(z.points.end(), q->points.begin(), q->points.end());
  }
  const Spline zs = Spline::of(z);
  const ArcLengths zl(zs);
  EXPECT_EQ(zl.at(zs, 1 - 1e-14).index, zl.at(zs, 1).index);
}

TEST(ArcLength, SnappingStaysInsideAndBesideItsJoint) {
  // A unit line then a zero-length one: just short of the end is the end, inside the array.
  const PathD p = polyline({{0, 0}, {1, 0}, {1, 0}});
  const Spline s = Spline::of(p);
  const ArcLengths l(s);
  const CurvePos end = l.at(s, std::nextafter(1.0, 0.0));
  EXPECT_EQ(end.index, 1u);
  EXPECT_EQ(end.t, 1.0);
  // A long curve before short ones swallows none of them.
  PathD q = polyline({{0, 0}, {1e12, 0}});
  const PathD two = polyline({{0, 5}, {1, 5}, {2, 5}});
  q.verbs.insert(q.verbs.end(), two.verbs.begin(), two.verbs.end());
  q.points.insert(q.points.end(), two.points.begin(), two.points.end());
  const Spline qs = Spline::of(q);
  const ArcLengths ql(qs);
  EXPECT_EQ(ql.at(qs, 1e12).index, 1u);
  EXPECT_NEAR(ql.at(qs, 1e12 + 0.5).t, 0.5, 1e-3);
}

TEST(Dash, ClosingByCloseAndSeamsWhereGeometryMeets) {
  // A square closed by its Close verb is closed for Manim's pattern.
  EXPECT_TRUE(is_closed(Spline::of(polyline({{0, 0}, {1, 0}, {1, 1}, {0, 1}}, true))));
  // A trailing move back to the start makes Manim's test true, but the dash across the start
  // stays two pieces: the geometry does not meet there.
  PathD open = polyline({{0, 0}, {4, 0}});
  open.verbs.push_back(std::uint8_t(Verb::Move));
  open.points.insert(open.points.end(), {0, 0});
  EXPECT_EQ(count(dash(open, ManimDash{2, 0.5, 0.75, false}), Verb::Move), 3);
  // Seam spans with zero-length dots beside them: the painted spans are joined.
  const PathD rect = polyline({{0, 0}, {1, 0}, {1, 0.5}, {0, 0.5}}, true);  // perimeter 3
  // Dots at 0 and 2, and [2, 3] joined to [0, 1] through the start.
  EXPECT_EQ(count(dash(rect, DashPattern{{0, 0, 1, 1}, 0}), Verb::Move), 3);
  // A zero-length contour that starts in a dash is a dot.
  EXPECT_EQ(count(dash(polyline({{3, 3}, {3, 3}}), DashPattern{{1, 1}, 0}), Verb::Move), 1);
}

TEST(Dash, ZeroLengthDashesAreDotsAtTheEndsToo) {
  const PathD p = polyline({{0, 0}, {3, 0}});
  const PathD out = dash(p, DashPattern{{0, 1}, 0});
  EXPECT_EQ(count(out, Verb::Move), 4);  // dots at 0, 1, 2 and 3
}

TEST(Dash, AClosedContourPaintedAcrossItsStartIsOneDash) {
  const PathD sq = polyline({{0, 0}, {1, 0}, {1, 1}, {0, 1}}, true);
  const PathD out = dash(sq, DashPattern{{2, 1}, 0});  // [0, 2] and [3, 4] meet at the start
  EXPECT_EQ(count(out, Verb::Move), 1);
}

TEST(Dash, NonFiniteOffsetIsZeroAndTrailingMoveOpensThePath) {
  const PathD c = circle(8);
  EXPECT_EQ(dash(c, ManimDash{5, 0.5, std::nan(""), false}), dash(c, ManimDash{5, 0.5, 0, false}));
  PathD open = polyline({{0, 0}, {1, 0}, {0, 0}});
  open.verbs.push_back(std::uint8_t(Verb::Move));
  open.points.insert(open.points.end(), {5, 5});
  EXPECT_FALSE(is_closed(Spline::of(open)));
}

// Closure for dashing without a Close (C1 K5.c moved the stroke's closure to the stroker; the SDK
// stops writing Close, and a pattern's seam is decided on the path's own points instead).

namespace {

// A polygon as the SDK writes it: each edge a cubic with handles at a third and two thirds, the
// last anchor the first point exactly; with or without the Close the SDK wrote before K5.c.
PathD sdk_polygon(std::initializer_list<std::array<double, 2>> corners, bool close) {
  PathD p;
  std::vector<std::array<double, 2>> c(corners);
  p.verbs.push_back(std::uint8_t(Verb::Move));
  p.points.insert(p.points.end(), {c[0][0], c[0][1]});
  for (std::size_t i = 0; i < c.size(); ++i) {
    const auto a = c[i], b = c[(i + 1) % c.size()];
    p.verbs.push_back(std::uint8_t(Verb::Cubic));
    p.points.insert(p.points.end(), {a[0] + (b[0] - a[0]) / 3, a[1] + (b[1] - a[1]) / 3, a[0] + 2 * (b[0] - a[0]) / 3,
                                     a[1] + 2 * (b[1] - a[1]) / 3, b[0], b[1]});
  }
  if (close) p.verbs.push_back(std::uint8_t(Verb::Close));
  return p;
}

// circle(8) with its last anchor the first point exactly (as an SDK shape whose ends are equal),
// with or without its Close.
PathD sdk_circle(bool close) {
  PathD p = circle(8);
  p.verbs.pop_back();
  p.points[p.points.size() - 2] = p.points[0];
  p.points.back() = p.points[1];
  if (close) p.verbs.push_back(std::uint8_t(Verb::Close));
  return p;
}

PathD without_close(PathD p) {
  p.verbs.erase(std::remove(p.verbs.begin(), p.verbs.end(), std::uint8_t(Verb::Close)), p.verbs.end());
  return p;
}

PathD scaled(const PathD& p, double k) {
  PathD out = p;
  for (double& v : out.points) v *= k;
  return out;
}

bool same_outline(const Path& a, const Path& b) { return a.verbs() == b.verbs() && a.points() == b.points(); }

}  // namespace

TEST(DashClosure, EndsMeetIsTheSdksTestRelativeToTheLastPoint) {
  // |first - last| <= 1e-6 + 1e-5 |last| per coordinate: at x = 1.000005e-6 from the origin the
  // ends meet when the far point is last, and not when it is first.
  const double x = 1.000005e-6;
  EXPECT_TRUE(ends_meet({0, 0}, {x, 0}));
  EXPECT_FALSE(ends_meet({x, 0}, {0, 0}));
  EXPECT_TRUE(ends_meet({0, 0}, {0, x}));
  EXPECT_FALSE(ends_meet({0, x}, {0, 0}));
  // The pattern's seam reads it in that order: a contour from the origin ending at x is closed.
  PathD p = sdk_polygon({{0, 0}, {1, 0}, {1, 1}, {0, 1}}, false);
  p.points[p.points.size() - 2] = x;
  EXPECT_TRUE(closed_for_dashing(Spline::of(p), Spline::of(p).subpaths()[0]));
  PathD q = sdk_polygon({{x, 0}, {1, 0}, {1, 1}, {0, 1}}, false);
  q.points[q.points.size() - 2] = 0;
  EXPECT_FALSE(closed_for_dashing(Spline::of(q), Spline::of(q).subpaths()[0]));
  // Drawn: the dash through p's seam is one run (one move), not two capped runs, though its ends
  // fail the joint's test in the other order (previous end, next start); with no trim, and under a
  // trim that leaves the joint whole. Just outside the tolerance, two.
  const DashPattern pattern{{2.5, 1.0}, 0};
  EXPECT_EQ(count(dash(p, pattern), Verb::Move), 1);
  const Spline ps = Spline::of(p);
  const auto dashes = pattern_dashes(ps, ArcLengths(ps), pattern);
  ASSERT_EQ(dashes.size(), 1u);
  const Span whole{{0, 0.0}, {std::uint32_t(ps.size() - 1), 1.0}};
  PathD trimmed;
  draw_dashes(ps, dashes, &whole, trimmed);
  EXPECT_EQ(count(trimmed, Verb::Move), 1);
  EXPECT_EQ(count(dash(q, pattern), Verb::Move), 2);
  // With the source's Close, p is drawn as trunk draws it: the joint's own test, two runs.
  PathD shut = p;
  shut.verbs.push_back(std::uint8_t(Verb::Close));
  for (double offset : {0.0, 0.125, 1.0})
    EXPECT_EQ(count(dash(shut, DashPattern{{2.5, 1.0}, offset}), Verb::Move), 2) << offset;
}

TEST(DashClosure, ASquareWithoutItsCloseIsOneDashThroughItsStartCorner) {
  // V3's case: the unit square as the SDK writes it, no Close, Dash(pattern=(2.5, 1.0)): [0, 2.5],
  // [3.5, 4] meet at the start corner and are one dash, drawn as one run (a join there, no caps),
  // byte for byte what the square with its Close gives.
  const PathD open = sdk_polygon({{0, 0}, {1, 0}, {1, 1}, {0, 1}}, false);
  const PathD closed = sdk_polygon({{0, 0}, {1, 0}, {1, 1}, {0, 1}}, true);
  const DashPattern pattern{{2.5, 1.0}, 0};
  const PathD out = dash(open, pattern);
  EXPECT_EQ(count(out, Verb::Move), 1);
  EXPECT_EQ(out, dash(closed, pattern));
  // Through the stroker, under butt and round caps: the same outline.
  for (Cap cap : {Cap::Butt, Cap::Round}) {
    const StrokeStyle style{0.05f, cap, Join::Miter, 4};
    const Path a = to_path(out), b = to_path(dash(closed, pattern));
    EXPECT_TRUE(same_outline(stroke_draw(a, Affine{}, a, style, 1e-3f), stroke_draw(b, Affine{}, b, style, 1e-3f)));
  }
}

TEST(DashClosure, WithoutItsCloseAClosedShapeDashesAndStrokesAsWithIt) {
  // C1's property for SDK shapes whose ends are equal: a corner-seamed polygon and a smooth
  // contour (Manim's cubic circle), under a pattern whose seam joins and one whose single dash
  // covers the whole contour. The dash geometry differs only by the Close the source carried,
  // written where a whole closed subpath is emitted; the stroked outlines are the same bytes.
  struct Case {
    const char* name;
    PathD open, closed;
  };
  const Case cases[] = {{"polygon", sdk_polygon({{0, 0}, {2, 0}, {2, 1}, {0, 1}}, false),
                         sdk_polygon({{0, 0}, {2, 0}, {2, 1}, {0, 1}}, true)},
                        {"circle", sdk_circle(false), sdk_circle(true)}};
  struct Pattern {
    DashPattern pattern;
    int closes;  // Close verbs the closed source's dashes carry: one dash covers it all
  };
  const Pattern patterns[] = {{{{2.5, 1.0}, 0}, 0}, {{{1.0, 0.5}, 0.25}, 0}, {{{100, 1}, 0}, 1}};
  for (const Case& c : cases)
    for (const Pattern& p : patterns) {
      const PathD a = dash(c.open, p.pattern), b = dash(c.closed, p.pattern);
      EXPECT_EQ(count(b, Verb::Close), p.closes) << c.name;
      EXPECT_EQ(count(a, Verb::Close), 0) << c.name;
      EXPECT_EQ(a, without_close(b)) << c.name;
      for (Cap cap : {Cap::Butt, Cap::Round}) {
        const StrokeStyle style{0.05f, cap, Join::Miter, 4};
        const Path pa = to_path(scaled(a, 100)), pb = to_path(scaled(b, 100));
        const Affine to_scene{0.01f, 0, 0, 0.01f, 0, 0};
        EXPECT_TRUE(same_outline(stroke_draw(pa, to_scene, pa, style, 0.05f), stroke_draw(pb, to_scene, pb, style, 0.05f)))
            << c.name << " cap " << int(cap);
      }
    }
}

TEST(DashClosure, ClosedForDashingNeverClosesAStroke) {
  // Ends 5e-7 apart near the origin meet by the local test; drawn at a scale of 1e3 they are 5e-4
  // apart in scene units, which the stroker's test (K5.c) keeps open. Nothing path operations
  // write closes the stroke: no Close where the source had none, so the outline is the open
  // stroke (stroke_draw with no subpath closed is stroke() of the device path).
  PathD square = sdk_polygon({{0, 0}, {1e-3, 0}, {1e-3, 1e-3}, {0, 1e-3}}, false);
  square.points[square.points.size() - 2] = 5e-7;
  ASSERT_TRUE(closed_for_dashing(Spline::of(square), Spline::of(square).subpaths()[0]));
  PathD two = square;  // and a second subpath beside it, so a trim can show the square whole
  two.verbs.push_back(std::uint8_t(Verb::Move));
  two.points.insert(two.points.end(), {0.01, 0});
  two.verbs.push_back(std::uint8_t(Verb::Line));
  two.points.insert(two.points.end(), {0.02, 0});
  const PathD shown[] = {
      trim(two, 0, 0.9, TrimMode::Proportion),             // the square whole, the line cut
      dash(square, DashPattern{{1, 1}, 0}),                // one dash covers the whole contour
      dash(square, DashPattern{{2.5e-3, 1e-3}, 0}),        // a dash through the seam
  };
  const Affine to_scene{1000, 0, 0, 1000, 0, 0};
  for (const PathD& p : shown) {
    EXPECT_EQ(count(p, Verb::Close), 0);
    for (Cap cap : {Cap::Butt, Cap::Round}) {
      const StrokeStyle style{2, cap, Join::Miter, 4};
      const Path local = to_path(p), device = to_path(scaled(p, 1000));
      const Path drawn = stroke_draw(local, to_scene, device, style, 0.05f);
      EXPECT_TRUE(same_outline(drawn, stroke(device, style, 0.05f))) << int(cap);
      PathD shut = scaled(p, 1000);  // the same, closed: a different outline
      shut.verbs.insert(shut.verbs.begin() + std::ptrdiff_t(1 + 4), std::uint8_t(Verb::Close));
      if (count(p, Verb::Move) == 2)  // the trimmed path: its square is curves 1 to 4
        EXPECT_FALSE(same_outline(drawn, stroke(to_path(shut), style, 0.05f))) << int(cap);
    }
  }
  // The dash through the seam is one open run.
  EXPECT_EQ(count(shown[2], Verb::Move), 1);
}

TEST(DashClosure, EndsThatDoNotMeetStayOpenAtTheStart) {
  PathD p = sdk_polygon({{0, 0}, {1, 0}, {1, 1}, {0, 1}}, false);
  p.points[p.points.size() - 2] = 0.01;  // the last anchor short of the start
  EXPECT_FALSE(closed_for_dashing(Spline::of(p), Spline::of(p).subpaths()[0]));
  EXPECT_EQ(count(dash(p, DashPattern{{2.5, 1.0}, 0}), Verb::Move), 2);
}

TEST(DashClosure, ManimsDashesAndCountDoNotReadIt) {
  // ManimDash keeps Manim's is_closed on the path's first and last points: for an SDK shape with
  // equal ends, its dashes and its DashedLine count are those of the shape with its Close, up to
  // that Close where a dash holds the whole contour.
  for (const PathD& open : {sdk_polygon({{0, 0}, {2, 0}, {2, 1}, {0, 1}}, false), sdk_circle(false)}) {
    PathD closed = open;
    closed.verbs.push_back(std::uint8_t(Verb::Close));
    for (const ManimDash& d : {ManimDash{15, 0.5, 0, true}, ManimDash{7, 0.3, 0.4, false}, ManimDash{1, 1, 0, true}})
      EXPECT_EQ(dash(open, d), without_close(dash(closed, d)));
    EXPECT_EQ(manim_dash_count(Spline::of(open), 0.1, 0.5), manim_dash_count(Spline::of(closed), 0.1, 0.5));
    EXPECT_EQ(is_closed(Spline::of(open)), is_closed(Spline::of(closed)));
  }
}

TEST(DashClosure, ManimsDashesKeepManimsWholePathClosure) {
  // Where the two rules disagree: a square whose ends meet, then a distant trailing move. The
  // square is closed for a pattern's dashes; Manim's is_closed compares the path's first point
  // with the trailing move and is false, so ManimDash lays the open path's dashes (the last one
  // ending at the curves' end) and the DashedLine count is from the chord to (5, 5).
  PathD p = sdk_polygon({{0, 0}, {1, 0}, {1, 1}, {0, 1}}, false);
  p.verbs.push_back(std::uint8_t(Verb::Move));
  p.points.insert(p.points.end(), {5, 5});
  const Spline s = Spline::of(p);
  EXPECT_TRUE(closed_for_dashing(s, s.subpaths()[0]));
  EXPECT_FALSE(is_closed(s));
  const auto dashes = manim_dashes(s, nullptr, ManimDash{4, 0.5, 0, false});
  ASSERT_EQ(dashes.size(), 4u);
  EXPECT_EQ(dashes.back().parts.size(), 1u);
  EXPECT_EQ(dashes.back().parts.back().to.index, 3u);
  EXPECT_NEAR(dashes.back().parts.back().to.t, 1.0, 1e-12);  // closed, it would end an eighth short
  EXPECT_EQ(manim_dash_count(s, 0.1, 0.5), std::optional<std::uint32_t>(36));  // ceil(sqrt(50) / 0.1 * 0.5)
}

TEST(DashClosure, AMorphEndpointWithoutItsCloseHasTheSamePoints) {
  // The morph bake takes an endpoint by manim_points, which reads a Close only to add Manim's
  // closing line where the ends lie more than 1e-4 apart. For an SDK shape whose ends are equal
  // the Close adds nothing, so its points are the same without it. (Ends within the SDK's
  // tolerance but more than 1e-4 apart, possible only at coordinates beyond about 7, lose that
  // line without the Close: the SDK's change, not this one's.)
  for (const PathD& open : {sdk_polygon({{0, 0}, {2, 0}, {2, 1}, {0, 1}}, false), sdk_circle(false)}) {
    PathD closed = open;
    closed.verbs.push_back(std::uint8_t(Verb::Close));
    EXPECT_EQ(manim_points(open), manim_points(closed));
  }
}

TEST(ShapeKey, Sha256Vectors) {
  auto hex = [](std::string s) {
    return to_hex(sha256(std::span(reinterpret_cast<const std::uint8_t*>(s.data()), s.size())));
  };
  EXPECT_EQ(hex(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  EXPECT_EQ(hex("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  EXPECT_EQ(hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
            "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  EXPECT_EQ(hex(std::string(1000000, 'a')), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
  EXPECT_EQ(hex(std::string(119, 'b')), "68297a9eb141ce16bbc0847da1c0c48e2858704feaa13993bde29f87a198a6e1");
}

TEST(ShapeKey, TransformInvariance) {
  const PathD tri = polyline({{0, 0}, {1, 0}, {0.3, 0.8}}, true);
  const ShapeKey base = shape_key(tri, AffineD{});
  EXPECT_EQ(shape_key(tri, AffineD{2.5, 0, 0, 2.5, 3, -1}), base);   // a move and an even scale
  EXPECT_NE(shape_key(tri, AffineD{2, 0, 0, 1, 0, 0}), base);        // a stretch
  const double c = std::cos(0.4), s = std::sin(0.4);
  EXPECT_NE(shape_key(tri, AffineD{c, s, -s, c, 0, 0}), base);       // a turn
  const std::vector<double> edge = {1e308, 0, 1.5e308, 0.3, 1.6e308, 0.6, 1.7e308, 1};  // its anchors sum past float64
  EXPECT_THROW(shape_key(edge), std::invalid_argument);
  // A shape nearly flat: its normalised points leave int64's range, and the key is still defined.
  const std::vector<double> flat = {0, 0, 1.0 / 3, 1e-17 / 3, 2.0 / 3, 2e-17 / 3, 1, 1e-17};
  EXPECT_EQ(shape_key(flat), shape_key(flat));
}
