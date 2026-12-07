// align() under MorphRule::Manim ports VMobject.align_points of Manim Community 0.20.1 with its
// helpers (get_subpaths, the null subpath and the dropping of useless end points in its
// get_nth_subpath, insert_n_curves_to_point_list, and manim.utils.bezier's bezier_remap and
// subdivide_bezier with its subdivision matrix); morph_points() its interpolate; and
// path_of_manim_points() the subpath rule of Camera.set_cairo_context_path (MIT licence,
// MANIM_LICENSE beside this file).
#include "palladion/curve/morph.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>

namespace palladion::curve {

namespace {

using Points = std::vector<double>;  // x, y interleaved

// numpy.isclose(a, b) with Manim's tolerance_for_point_equality: relative to b.
bool close(double a, double b) { return std::fabs(a - b) <= 1e-6 + 1e-5 * std::fabs(b); }
// VMobject.consider_points_equals(a, b) on points whose z is zero.
bool points_equal(const double* a, const double* b) { return close(a[0], b[0]) && close(a[1], b[1]); }

struct Range {
  std::size_t begin = 0, end = 0;  // in points
  std::size_t size() const { return end - begin; }
};

// VMobject.get_subpaths: a new subpath begins at each curve that does not start where the last
// one ended.
std::vector<Range> subpaths_of(std::span<const double> p) {
  std::vector<Range> out;
  const std::size_t n = p.size() / 2;
  std::size_t begin = 0;
  for (std::size_t k = 4; k < n; k += 4) {
    if (!points_equal(&p[2 * (k - 1)], &p[2 * k])) {
      out.push_back({begin, k});
      begin = k;
    }
  }
  if (n > begin) out.push_back({begin, n});
  return out;
}

// A subpath without the curves at its end that add nothing (Manim issue 1959): while more than
// one curve is left and the last four points all equal the point before them, they go.
Range without_useless_end(std::span<const double> p, Range r) {
  while (r.size() > 4) {
    const double* before = &p[2 * (r.end - 5)];
    bool useless = true;
    for (std::size_t k = r.end - 4; k < r.end; ++k) useless = useless && points_equal(&p[2 * k], before);
    if (!useless) break;
    r.end -= 4;
  }
  return r;
}

// manim.utils.bezier.subdivide_bezier for a cubic: `divisions` curves of the same shape, cut at
// i / divisions, by the subdivision matrix (integers over divisions cubed) times the points.
//
// A deliberate difference: Manim reaches this with the split factor as a numpy int32, so the
// matrix's integers, cubes of numbers up to `divisions`, are computed in int32 and overflow
// from 1291 parts of one curve (1291^3 > 2^31): its line from x = 1 to 2 cut in 1291 ends at
// -2.0078. Here they are float64, exact below 2^53, so the port equals Manim up to 1290 parts
// and is the subdivision Manim means beyond. bezier_remap's index product, int32 too, is
// likewise in full width in remap() below.
void subdivide(const double* c, std::size_t divisions, Points& out) {
  if (divisions == 1) {
    out.insert(out.end(), c, c + 8);
    return;
  }
  const double n = double(divisions), cube = n * n * n;
  for (std::size_t k = 0; k < divisions; ++k) {
    const double i = double(k), i2 = i * i, i3 = i2 * i, ip1 = i + 1, ip12 = ip1 * ip1, ip13 = ip12 * ip1;
    const double nmi = n - i, nmi2 = nmi * nmi, nmi3 = nmi2 * nmi;
    const double nmim1 = nmi - 1, nmim12 = nmim1 * nmim1, nmim13 = nmim12 * nmim1;
    const double m[16] = {
        nmi3,         3 * nmi2 * i,                       3 * nmi * i2,                     i3,
        nmi2 * nmim1, 2 * nmi * nmim1 * i + nmi2 * ip1,   nmim1 * i2 + 2 * nmi * i * ip1,   i2 * ip1,
        nmi * nmim12, nmim12 * i + 2 * nmi * nmim1 * ip1, 2 * nmim1 * i * ip1 + nmi * ip12, i * ip12,
        nmim13,       3 * nmim12 * ip1,                   3 * nmim1 * ip12,                 ip13};
    for (int r = 0; r < 4; ++r)
      for (int d = 0; d < 2; ++d) {
        double acc = (m[4 * r] / cube) * c[d];
        for (int j = 1; j < 4; ++j) acc = acc + (m[4 * r + j] / cube) * c[2 * j + d];
        out.push_back(acc);
      }
  }
}

// VMobject.insert_n_curves_to_point_list through bezier_remap: the curves of `p` subdivided into
// `total` curves, curve k into as many parts as there are i < total with i * count / total == k.
void remap(std::span<const double> p, std::size_t total, Points& out) {
  const std::size_t count = p.size() / 8;
  std::size_t i = 0;
  for (std::size_t k = 0; k < count; ++k) {
    std::size_t parts = 0;
    while (i < total && i * count / total == k) ++i, ++parts;
    // A part count of zero cannot arise: total >= count gives every curve at least one i.
    subdivide(&p[8 * k], parts, out);
  }
}

Aligned align_manim(std::span<const double> source, std::span<const double> target) {
  Aligned out;
  // "This shortcut can be a bit over eager", as Manim's own comment has it: equal point counts
  // are taken as aligned, whatever the subpaths.
  if (source.size() == target.size()) {
    out.source.assign(source.begin(), source.end());
    out.target.assign(target.begin(), target.end());
    return out;
  }
  // A shape with no points becomes one null curve at its centre, which for no points is the origin.
  const double null_curve[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  const std::span<const double> shape[2] = {source.empty() ? std::span<const double>(null_curve) : source,
                                            target.empty() ? std::span<const double>(null_curve) : target};
  const std::vector<Range> subpaths[2] = {subpaths_of(shape[0]), subpaths_of(shape[1])};
  const std::size_t n = std::max(subpaths[0].size(), subpaths[1].size());
  Points* result[2] = {&out.source, &out.target};
  for (std::size_t k = 0; k < n; ++k) {
    Points sub[2];
    for (int s = 0; s < 2; ++s) {
      const auto& p = shape[s];
      if (k >= subpaths[s].size()) {
        // A null subpath at the very end: the last point of the last subpath, four times.
        const double* last = &p[2 * (subpaths[s].back().end - 1)];
        for (int j = 0; j < 4; ++j) sub[s].insert(sub[s].end(), last, last + 2);
      } else {
        const Range r = without_useless_end(p, subpaths[s][k]);
        sub[s].assign(p.begin() + std::ptrdiff_t(2 * r.begin), p.begin() + std::ptrdiff_t(2 * r.end));
      }
    }
    const std::size_t curves = std::max(sub[0].size(), sub[1].size()) / 8;
    for (int s = 0; s < 2; ++s) remap(sub[s], curves, *result[s]);
  }
  return out;
}

// ---- The topology-aware rule ---------------------------------------------------------------
//
// Contours are Manim's subpaths. The rule pairs them by where they lie and what they hold, cuts
// each pair to the same curves by arc length, and gives a contour with no partner a point to grow
// from or shrink to, chosen so that it crosses no contour already placed:
//
// 1. Each contour is taken as the renderer draws it: a curve that joins the one before within
//    Manim's tolerance starts at that curve's end. It has a signed area (an open one's as it is
//    filled, closed by a line back to its start), a bounding box and a parent, the smallest
//    closed contour of its shape that contains it. When the two shapes' closed contours sum to
//    areas of different sign, every contour of the target is reversed, open ones too: no fill
//    changes, and paired closed contours turn the same way. Nothing is ever reversed alone: an
//    open contour fills what it encloses even where its signed area is nothing.
// 2. Pairing goes level by level, top-level contours first, then the children of each matched
//    pair. A pair needs the same role (closed and turning the same way, or open). Its cost is the
//    squared distance between the corners of the two bounding boxes, the source's box first
//    carried by the map that takes its parent's box to the partner's parent's box (the whole
//    shapes' boxes at the top level). Pairs are taken cheapest first.
// 3. A matched pair is cut wherever either contour has an anchor, by fraction of arc length, so
//    both hold the same curves and each keeps its exact shape: every curve of either contour is
//    there, whole or in parts, however short. An anchor of one and an anchor of the other within
//    kMerge of each other are one cut; two anchors of one contour never are. For closed contours
//    the target's start is first turned to the one of kStarts evenly spaced starts that minimizes
//    the summed squared travel of kStarts samples, each contour taken about its samples' mean
//    (a target that closes only within Manim's tolerance keeps its start). An open pair meets
//    start to start.
// 4. A contour with no partner meets a null contour at a point P, so both ends of the morph are
//    the two shapes exactly. Candidates for P, in order: the contour's own interior point carried
//    by its level's box map; then the anchors of the matched pairs at its level and of its parent
//    pair, nearest the contour first, each taken on the shape where the contour does not exist.
//    The first candidate is kept under which the contour neither crosses a contour already
//    placed nor changes which of them contain it, at progress k / kSteps on coarse polygons; when
//    none passes, the one with the fewest violations. Contours are placed largest first.
// 5. A child of a contour with no partner goes to its parent's point: the same scaling keeps
//    them nested.
//
// 6. The output lists the source's contours in their order, then the target's that have no
//    partner, except where one would then be drawn as one subpath with the next: Manim's layout
//    marks a new subpath only by a curve that does not start at the last one's end. A contour
//    that would join the one before it at some progress waits for a place where it does not;
//    when there is none, a null curve a few tolerances off the joint is put between the two
//    (about 1e-3 of a unit at coordinates near ten: inside the first one's stroke).
//    A null contour may follow whatever ends at its point: its curves add nothing there, as
//    Manim's null subpath adds nothing to the subpath before it.
//
// Subpaths, and whether one is closed, are read with Manim's tolerance, as the renderer reads
// them. Nothing else is: a curve is dropped only when it is a point, and no curve is skipped.

constexpr int kStarts = 64;        // candidate starts, and samples, for a closed pair's turn
constexpr int kSteps = 16;         // progress steps a candidate point is checked at
constexpr int kPolySamples = 8;    // polygon vertices per curve, for areas, nesting and distances
constexpr int kMotionSamples = 4;  // polygon vertices per aligned curve, for the check of a candidate
constexpr std::size_t kCandidates = 64;
constexpr double kMerge = 1e-9;  // anchors of two contours within this fraction of their lengths are one cut

using Point2 = std::array<double, 2>;

Curve cubic_at(const double* p) {
  Curve c;
  c.degree = 3;
  std::copy(p, p + 8, c.p.begin());
  return c;
}

struct Box {
  double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
  void add(double x, double y) {
    x0 = std::min(x0, x), x1 = std::max(x1, x);
    y0 = std::min(y0, y), y1 = std::max(y1, y);
  }
  void add(const Box& o) { add(o.x0, o.y0), add(o.x1, o.y1); }
  bool valid() const { return x0 <= x1 && y0 <= y1; }
  bool overlaps(const Box& o) const { return x0 <= o.x1 && o.x0 <= x1 && y0 <= o.y1 && o.y0 <= y1; }
};

// The map that takes one box onto another, axis by axis; an axis on which either is flat is
// only moved. The identity when either box is empty.
struct BoxMap {
  double from[2] = {0, 0}, to[2] = {0, 0}, scale[2] = {1, 1};
  static BoxMap between(const Box& a, const Box& b) {
    BoxMap m;
    if (!a.valid() || !b.valid()) return m;
    const double a0[2] = {a.x0, a.y0}, a1[2] = {a.x1, a.y1}, b0[2] = {b.x0, b.y0}, b1[2] = {b.x1, b.y1};
    for (int d = 0; d < 2; ++d) {
      m.from[d] = 0.5 * (a0[d] + a1[d]);
      m.to[d] = 0.5 * (b0[d] + b1[d]);
      const double ea = a1[d] - a0[d], eb = b1[d] - b0[d];
      if (ea > 0 && eb > 0 && std::isfinite(eb / ea) && std::isfinite(ea / eb) && eb / ea > 0) m.scale[d] = eb / ea;
    }
    return m;
  }
  Point2 forward(Point2 p) const { return {to[0] + (p[0] - from[0]) * scale[0], to[1] + (p[1] - from[1]) * scale[1]}; }
  Point2 backward(Point2 p) const { return {from[0] + (p[0] - to[0]) / scale[0], from[1] + (p[1] - to[1]) / scale[1]}; }
};

// Whether `p` is inside the closed polygon `poly` (x, y interleaved), by crossings of the ray to
// its right.
bool inside(const std::vector<double>& poly, Point2 p) {
  bool in = false;
  const std::size_t n = poly.size() / 2;
  for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
    const double xi = poly[2 * i], yi = poly[2 * i + 1], xj = poly[2 * j], yj = poly[2 * j + 1];
    if ((yi > p[1]) != (yj > p[1]) && p[0] < xi + (p[1] - yi) / (yj - yi) * (xj - xi)) in = !in;
  }
  return in;
}

// Whether the closed segments ab and cd share a point, exactly (orientation()).
bool segments_meet(const double* a, const double* b, const double* c, const double* d) {
  if (std::max(a[0], b[0]) < std::min(c[0], d[0]) || std::max(c[0], d[0]) < std::min(a[0], b[0]) ||
      std::max(a[1], b[1]) < std::min(c[1], d[1]) || std::max(c[1], d[1]) < std::min(a[1], b[1]))
    return false;
  const int d1 = orientation(c, d, a), d2 = orientation(c, d, b), d3 = orientation(a, b, c), d4 = orientation(a, b, d);
  if (d1 * d2 < 0 && d3 * d4 < 0) return true;
  // A point on the other segment's line touches it when it lies in that segment's box.
  auto within = [](const double* p, const double* q, const double* r) {
    return std::min(p[0], q[0]) <= r[0] && r[0] <= std::max(p[0], q[0]) && std::min(p[1], q[1]) <= r[1] &&
           r[1] <= std::max(p[1], q[1]);
  };
  return (d1 == 0 && within(c, d, a)) || (d2 == 0 && within(c, d, b)) || (d3 == 0 && within(a, b, c)) ||
         (d4 == 0 && within(a, b, d));
}

struct Contour {
  Points pts;           // Manim's layout, without null curves at its end
  bool closed = false;  // ends where it began
  double area = 0;      // signed, of its polygon, an open one closed by a line back to its start
  Box box;
  std::vector<double> poly;  // kPolySamples vertices per curve, and an open contour's last point
  Point2 inner{};            // a point inside it (closed), or on it
  int parent = -1;
  std::vector<int> children;
  int partner = -1;  // in the other shape
  int level = -1;    // the pairing level it was offered at; -1 under a contour with no partner
  int motion = -1;
};

int role(const Contour& c) { return !c.closed ? 2 : c.area > 0 ? 1 : c.area < 0 ? -1 : 0; }

// Whether the contour ends on its start up to the rounding of its own coordinates: 16 units in
// the last place of the largest.
bool closes_exactly(const Contour& c) {
  const double size = std::max({std::fabs(c.box.x0), std::fabs(c.box.x1), std::fabs(c.box.y0), std::fabs(c.box.y1)});
  const double tol = 16 * std::numeric_limits<double>::epsilon() * size;
  const std::size_t n = c.pts.size();
  return std::fabs(c.pts[0] - c.pts[n - 2]) <= tol && std::fabs(c.pts[1] - c.pts[n - 1]) <= tol;
}

void measure(Contour& c) {
  c.poly.clear();
  c.box = Box{};
  const std::size_t curves = c.pts.size() / 8;
  for (std::size_t k = 0; k < curves; ++k) {
    const Curve curve = cubic_at(&c.pts[8 * k]);
    for (int j = 0; j < kPolySamples; ++j) {
      const Point2 q = j == 0 ? curve.start() : curve_point(curve, double(j) / kPolySamples);
      c.poly.insert(c.poly.end(), {q[0], q[1]});
      c.box.add(q[0], q[1]);
    }
  }
  c.closed = points_equal(&c.pts[0], &c.pts[c.pts.size() - 2]);
  if (!c.closed) {
    c.poly.insert(c.poly.end(), {c.pts[c.pts.size() - 2], c.pts.back()});
    c.box.add(c.pts[c.pts.size() - 2], c.pts.back());
  }
  const std::size_t n = c.poly.size() / 2;
  c.inner = {c.poly[2 * (n / 2)], c.poly[2 * (n / 2) + 1]};
  // Area and centroid about the first vertex, so a shape far from the origin loses no digits.
  const double ox = c.poly[0], oy = c.poly[1];
  double twice = 0, mx = 0, my = 0;
  for (std::size_t i = 0; i < n; ++i) {
    const std::size_t j = (i + 1) % n;
    const double xi = c.poly[2 * i] - ox, yi = c.poly[2 * i + 1] - oy;
    const double xj = c.poly[2 * j] - ox, yj = c.poly[2 * j + 1] - oy;
    const double w = xi * yj - xj * yi;
    twice = twice + w;
    mx = mx + (xi + xj) * w;
    my = my + (yi + yj) * w;
  }
  c.area = 0.5 * twice;
  if (!c.closed || c.area == 0) return;
  const Point2 centroid = {ox + mx / (3 * twice), oy + my / (3 * twice)};
  if (inside(c.poly, centroid)) {
    c.inner = centroid;
    return;
  }
  // The middle of the widest stretch of the centroid's row that lies inside.
  std::vector<double> xs;
  for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
    const double xi = c.poly[2 * i], yi = c.poly[2 * i + 1], xj = c.poly[2 * j], yj = c.poly[2 * j + 1];
    if ((yi > centroid[1]) != (yj > centroid[1])) xs.push_back(xi + (centroid[1] - yi) / (yj - yi) * (xj - xi));
  }
  std::sort(xs.begin(), xs.end());
  double widest = -1;
  for (std::size_t i = 0; i + 1 < xs.size(); i += 2) {
    if (xs[i + 1] - xs[i] > widest) {
      widest = xs[i + 1] - xs[i];
      c.inner = {0.5 * (xs[i] + xs[i + 1]), centroid[1]};
    }
  }
}

struct Shape {
  std::vector<Contour> contours;
  std::vector<int> top;  // those with no parent
  Box box;
  double closed_area = 0;  // of its closed contours, signed
};

// A subpath without the curves at its end that are a point: while more than one curve is left
// and the last four points are the point before them, exactly, they go. (Manim's own rule,
// without_useless_end, drops by its tolerance for equal points, which far from the origin is
// wide enough to take a curve one can see.)
Range without_null_end(std::span<const double> p, Range r) {
  while (r.size() > 4) {
    const double* before = &p[2 * (r.end - 5)];
    bool null = true;
    for (std::size_t k = r.end - 4; k < r.end; ++k) null = null && p[2 * k] == before[0] && p[2 * k + 1] == before[1];
    if (!null) break;
    r.end -= 4;
  }
  return r;
}

Shape shape_of(std::span<const double> p) {
  Shape s;
  for (const Range& whole : subpaths_of(p)) {
    const Range r = without_null_end(p, whole);
    Contour c;
    c.pts.assign(p.begin() + std::ptrdiff_t(2 * r.begin), p.begin() + std::ptrdiff_t(2 * r.end));
    // As drawn: the renderer starts each curve at the end of the one before and never reads the
    // start it was given, which may differ within the tolerance. Turned round, that start would
    // become an end and be drawn.
    for (std::size_t k = 8; k + 8 <= c.pts.size(); k += 8) c.pts[k] = c.pts[k - 2], c.pts[k + 1] = c.pts[k - 1];
    measure(c);
    s.box.add(c.box);
    if (c.closed) s.closed_area = s.closed_area + c.area;
    s.contours.push_back(std::move(c));
  }
  return s;
}

Points reversed(const Points& p) {
  Points r(p.size());
  const std::size_t n = p.size() / 2;
  for (std::size_t i = 0; i < n; ++i) r[2 * i] = p[2 * (n - 1 - i)], r[2 * i + 1] = p[2 * (n - 1 - i) + 1];
  return r;
}

// Every contour drawn the other way round. An open contour is filled too, closed by a line back
// to its start, so it turns with the rest and every winding number only changes sign.
void reverse(Shape& s) {
  for (Contour& c : s.contours) {
    c.pts = reversed(c.pts);
    measure(c);
  }
}

void nest(Shape& s) {
  const int n = int(s.contours.size());
  for (int i = 0; i < n; ++i) {
    Contour& c = s.contours[std::size_t(i)];
    const Point2 at = {c.poly[0], c.poly[1]};
    for (int j = 0; j < n; ++j) {
      const Contour& o = s.contours[std::size_t(j)];
      if (j == i || !o.closed || !(std::fabs(o.area) > std::fabs(c.area)) || !inside(o.poly, at)) continue;
      if (c.parent < 0 || std::fabs(o.area) < std::fabs(s.contours[std::size_t(c.parent)].area)) c.parent = j;
    }
  }
  for (int i = 0; i < n; ++i) {
    const int parent = s.contours[std::size_t(i)].parent;
    if (parent < 0)
      s.top.push_back(i);
    else
      s.contours[std::size_t(parent)].children.push_back(i);
  }
}

// A contour moving from `a` to `b` (aligned, in Manim's layout), and the same as polygons whose
// vertices correspond.
struct Motion {
  Points a, b;
  std::vector<double> va, vb;
  bool closed = false;
  int null_side = -1;  // 0 when `a` is a point (a contour only the target has), 1 when `b` is
};

void sample(Motion& m) {
  for (int side = 0; side < 2; ++side) {
    const Points& p = side ? m.b : m.a;
    std::vector<double>& v = side ? m.vb : m.va;
    for (std::size_t k = 0; k + 8 <= p.size(); k += 8) {
      const Curve curve = cubic_at(&p[k]);
      for (int j = 0; j < kMotionSamples; ++j) {
        const Point2 q = j == 0 ? curve.start() : curve_point(curve, double(j) / kMotionSamples);
        v.insert(v.end(), {q[0], q[1]});
      }
    }
    // An open contour's polygon runs to its last point.
    if (!m.closed && p.size() >= 2) v.insert(v.end(), {p[p.size() - 2], p.back()});
  }
}

struct Level {
  BoxMap map;                // source to target
  int parent_motion = -1;    // the motion of the pair these contours are children of
  std::vector<int> motions;  // of the pairs matched at this level
};

// A contour by arc length: its curves and the running sum of their lengths. One without length
// is measured by curve index instead.
struct ByLength {
  std::vector<Curve> curves;
  std::vector<double> cum;  // size() + 1 entries from 0
  double total = 0;
  bool by_index = false;

  explicit ByLength(const Points& p) {
    cum.push_back(0);
    for (std::size_t k = 0; k + 8 <= p.size(); k += 8) {
      curves.push_back(cubic_at(&p[k]));
      cum.push_back(cum.back() + curve_length(curves.back()));
    }
    total = cum.back();
    if (!(total > 0) || !std::isfinite(total)) {
      by_index = true;
      for (std::size_t j = 0; j < cum.size(); ++j) cum[j] = double(j);
      total = cum.back();
    }
  }
  std::size_t size() const { return curves.size(); }
  // The curve that holds length s: the last that starts at or before it.
  std::size_t curve_at(double s) const {
    const std::size_t k = std::size_t(std::upper_bound(cum.begin(), cum.end(), s) - cum.begin());
    return std::min(k > 0 ? k - 1 : 0, size() - 1);
  }
  // The parameter on curve k of length s from the contour's start, kept in [0, 1].
  double parameter(std::size_t k, double s) const {
    const double within = s - cum[k], length = cum[k + 1] - cum[k];
    if (!(within > 0) || !(length > 0)) return 0;
    if (within >= length) return 1;
    const double t = by_index ? within : curve_parameter_at_length(curves[k], within);
    return !(t > 0) ? 0 : !(t < 1) ? 1 : t;
  }
  Point2 point(double s) const {
    const std::size_t k = curve_at(s);
    const double t = parameter(k, s);
    return t == 0 ? curves[k].start() : t == 1 ? curves[k].end() : curve_point(curves[k], t);
  }
};

// The part of a curve between two parameters, appended; a point when they are equal.
void part(const Curve& c, double lo, double hi, Points& out) {
  Curve q = lo == 0 && hi == 1 ? c : partial(c, lo, hi);
  if (lo == hi)
    for (int j = 1; j < 4; ++j) q.p[std::size_t(2 * j)] = q.p[0], q.p[std::size_t(2 * j + 1)] = q.p[1];
  out.insert(out.end(), q.p.begin(), q.p.end());
}

// A closed contour started anew at length s0 from its start: the same curves in turn, the one
// that holds s0 in two parts unless s0 is within kMerge of an anchor (starting at that anchor
// skips nothing).
Points turned(const ByLength& c, double s0) {
  const std::size_t n = c.size();
  std::size_t k = c.curve_at(s0);
  double t = c.parameter(k, s0);
  const double tol = kMerge * c.total;
  if (s0 - c.cum[k] <= tol)
    t = 0;
  else if (c.cum[k + 1] - s0 <= tol || t == 1)
    k = (k + 1) % n, t = 0;
  Points out;
  if (t > 0) part(c.curves[k], t, 1, out);
  for (std::size_t i = t > 0 ? 1 : 0; i < n; ++i)
    out.insert(out.end(), c.curves[(k + i) % n].p.begin(), c.curves[(k + i) % n].p.end());
  if (t > 0) {
    part(c.curves[k], 0, t, out);
    out[out.size() - 2] = out[0], out[out.size() - 1] = out[1];
  }
  return out;
}

// The summed squared travel of `count` samples of two contours, each about its samples' mean;
// sample i of `a` meets sample `index(i)` of `b`.
template <class Index>
double travel(const std::vector<double>& a, const std::vector<double>& b, Index index) {
  const std::size_t count = a.size() / 2;
  Point2 ma{}, mb{};
  for (std::size_t i = 0; i < count; ++i) {
    ma = {ma[0] + a[2 * i], ma[1] + a[2 * i + 1]};
    mb = {mb[0] + b[2 * i], mb[1] + b[2 * i + 1]};
  }
  const double dx = ma[0] / double(count) - mb[0] / double(count), dy = ma[1] / double(count) - mb[1] / double(count);
  double sum = 0;
  for (std::size_t i = 0; i < count; ++i) {
    const std::size_t j = index(i);
    const double ex = a[2 * i] - b[2 * j] - dx, ey = a[2 * i + 1] - b[2 * j + 1] - dy;
    sum = sum + (ex * ex + ey * ey);
  }
  return sum;
}

// A cut of a pair: the anchor it is on each contour (-1 where it is the other's alone), and its
// fraction of the length.
struct Cut {
  std::ptrdiff_t anchor[2];
  double fraction;
};

// A contour in the pieces the cuts make of it. Every anchor of the contour is a cut, so a piece
// lies on one curve, and the pieces of a curve are the whole of it.
void cut_into(const ByLength& c, const std::vector<Cut>& cuts, int side, Points& out) {
  std::size_t k = 0;  // this cut is on curve k at parameter t
  double t = 0;
  for (std::size_t i = 0; i < cuts.size(); ++i) {
    std::size_t next_k = c.size();  // after the last cut, the contour's end
    double next_t = 0;
    if (i + 1 < cuts.size()) {
      const Cut& next = cuts[i + 1];
      if (next.anchor[side] >= 0)
        next_k = std::size_t(next.anchor[side]);
      else
        next_k = k, next_t = std::max(t, c.parameter(k, next.fraction * c.total));
    }
    part(c.curves[k], t, next_k == k ? next_t : 1, out);
    k = next_k, t = next_t;
  }
}

// Step 3: one pair cut to the same curves.
Motion align_pair(const Contour& source, const Contour& target) {
  const bool closed = source.closed && target.closed;
  const Points& sp = source.pts;
  Points tp = target.pts;
  if (closed && closes_exactly(target)) {
    const ByLength s(sp), t(tp);
    std::vector<double> ps, pt;
    for (int i = 0; i < kStarts; ++i) {
      const Point2 a = s.point(s.total * (double(i) / kStarts)), b = t.point(t.total * (double(i) / kStarts));
      ps.insert(ps.end(), {a[0], a[1]});
      pt.insert(pt.end(), {b[0], b[1]});
    }
    double least = INFINITY;
    std::size_t turn = 0;
    for (std::size_t k = 0; k < std::size_t(kStarts); ++k) {
      const double sum = travel(ps, pt, [k](std::size_t i) { return (i + k) % std::size_t(kStarts); });
      if (sum < least) least = sum, turn = k;
    }
    if (turn) tp = turned(t, t.total * (double(turn) / kStarts));
  }
  const ByLength s(sp), t(tp);
  // The cuts: both starts, then the anchors of both in the order of their fractions.
  std::vector<Cut> cuts = {{{0, 0}, 0}};
  for (std::size_t i = 1, j = 1; i < s.size() || j < t.size();) {
    const double fs = i < s.size() ? s.cum[i] / s.total : INFINITY, ft = j < t.size() ? t.cum[j] / t.total : INFINITY;
    if (std::fabs(fs - ft) <= kMerge)
      cuts.push_back({{std::ptrdiff_t(i++), std::ptrdiff_t(j++)}, fs});
    else if (fs < ft)
      cuts.push_back({{std::ptrdiff_t(i++), -1}, fs});
    else
      cuts.push_back({{-1, std::ptrdiff_t(j++)}, ft});
  }
  Motion m;
  m.closed = closed;
  cut_into(s, cuts, 0, m.a);
  cut_into(t, cuts, 1, m.b);
  // Each piece starts exactly where the last ended, which is how the renderer draws curves that
  // join within its tolerance.
  for (Points* p : {&m.a, &m.b})
    for (std::size_t k = 8; k + 8 <= p->size(); k += 8) (*p)[k] = (*p)[k - 2], (*p)[k + 1] = (*p)[k - 1];
  sample(m);
  return m;
}

// Manim's tolerance for equal points at the coordinates of a joint, doubled for a margin.
double joint_tolerance(const Motion& before, const Motion& after) {
  double size = 0;
  for (const double* q : {&before.a[before.a.size() - 2], &before.b[before.b.size() - 2], &after.a[0], &after.b[0]})
    size = std::max({size, std::fabs(q[0]), std::fabs(q[1])});
  return 2 * (1e-6 + 1e-5 * size);
}

// Whether the point d0 + t (d1 - d0) is within tol of zero on both axes at some t in [0, 1].
bool passes_zero(Point2 d0, Point2 d1, double tol) {
  double lo = 0, hi = 1;
  for (int k = 0; k < 2; ++k) {
    const double step = d1[std::size_t(k)] - d0[std::size_t(k)];
    if (step == 0) {
      if (std::fabs(d0[std::size_t(k)]) > tol) return false;
      continue;
    }
    const double t0 = (-tol - d0[std::size_t(k)]) / step, t1 = (tol - d0[std::size_t(k)]) / step;
    lo = std::max(lo, std::min(t0, t1));
    hi = std::min(hi, std::max(t0, t1));
  }
  return lo <= hi;
}

// The gap from the end of one contour to the start of the next, at the source and at the target.
std::array<Point2, 2> gap(const Motion& before, const Motion& after) {
  const double* ea = &before.a[before.a.size() - 2];
  const double* eb = &before.b[before.b.size() - 2];
  return {Point2{after.a[0] - ea[0], after.a[1] - ea[1]}, Point2{after.b[0] - eb[0], after.b[1] - eb[1]}};
}

// Whether `after`, emitted next to `before`, would at some progress start where `before` ends
// and so be drawn as one subpath with it. A null contour may follow whatever ends at its point.
bool chains(const Motion& before, const Motion& after) {
  const double tol = joint_tolerance(before, after);
  const auto d = gap(before, after);
  if (!passes_zero(d[0], d[1], tol)) return false;
  const bool at_source = passes_zero(d[0], d[0], tol), at_target = passes_zero(d[1], d[1], tol);
  if (after.null_side == 0 && at_source && !at_target) return false;
  if (after.null_side == 1 && at_target && !at_source) return false;
  return true;
}

// The point of a null curve put between two contours that chain, at the source (x, y) and at
// the target (x, y): four of the doubled tolerances from the end of the first, on the side where
// it never meets the start of the second.
std::array<double, 4> parting(const Motion& before, const Motion& after) {
  const double tol = joint_tolerance(before, after), off = 4 * tol;
  const auto d = gap(before, after);
  Point2 v = {off, off};
  for (const Point2& w : {Point2{off, 0}, Point2{0, off}, Point2{-off, 0}, Point2{0, -off}}) {
    if (passes_zero({d[0][0] - w[0], d[0][1] - w[1]}, {d[1][0] - w[0], d[1][1] - w[1]}, tol)) continue;
    v = w;
    break;
  }
  const double* ea = &before.a[before.a.size() - 2];
  const double* eb = &before.b[before.b.size() - 2];
  return {ea[0] + v[0], ea[1] + v[1], eb[0] + v[0], eb[1] + v[1]};
}

struct Topology {
  Shape shape[2];  // source, target
  std::vector<Level> levels;
  std::vector<Motion> motions;

  // Step 2.
  void pair_level(const std::vector<int>& ls, const std::vector<int>& lt, const BoxMap& map, int parent_motion) {
    const int level = int(levels.size());
    levels.push_back({map, parent_motion, {}});
    struct Candidate {
      double cost;
      int i, j;
    };
    std::vector<Candidate> candidates;
    for (int i : ls) shape[0].contours[std::size_t(i)].level = level;
    for (int j : lt) shape[1].contours[std::size_t(j)].level = level;
    for (int i : ls)
      for (int j : lt) {
        const Contour& a = shape[0].contours[std::size_t(i)];
        const Contour& b = shape[1].contours[std::size_t(j)];
        if (role(a) != role(b)) continue;
        const Point2 lo = map.forward({a.box.x0, a.box.y0}), hi = map.forward({a.box.x1, a.box.y1});
        const double d[4] = {lo[0] - b.box.x0, lo[1] - b.box.y0, hi[0] - b.box.x1, hi[1] - b.box.y1};
        candidates.push_back({d[0] * d[0] + d[1] * d[1] + d[2] * d[2] + d[3] * d[3], i, j});
      }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& x, const Candidate& y) {
      return x.cost != y.cost ? x.cost < y.cost : x.i != y.i ? x.i < y.i : x.j < y.j;
    });
    std::vector<std::array<int, 2>> pairs;
    for (const Candidate& c : candidates) {
      Contour& a = shape[0].contours[std::size_t(c.i)];
      Contour& b = shape[1].contours[std::size_t(c.j)];
      if (a.partner >= 0 || b.partner >= 0) continue;
      a.partner = c.j;
      b.partner = c.i;
      a.motion = b.motion = int(motions.size());
      motions.push_back(align_pair(a, b));
      levels[std::size_t(level)].motions.push_back(a.motion);
      pairs.push_back({c.i, c.j});
    }
    for (const auto& [i, j] : pairs) {
      const Contour& a = shape[0].contours[std::size_t(i)];
      const Contour& b = shape[1].contours[std::size_t(j)];
      if (a.children.empty() && b.children.empty()) continue;
      pair_level(a.children, b.children, BoxMap::between(a.box, b.box), a.motion);
    }
  }

  // The motion of a contour of shape `side` that has no partner, to or from the point `at`.
  static Motion to_point(const Contour& c, int side, Point2 at) {
    Motion m;
    m.closed = c.closed;
    Points null(c.pts.size());
    for (std::size_t i = 0; i < null.size(); i += 2) null[i] = at[0], null[i + 1] = at[1];
    m.a = side == 0 ? c.pts : null;
    m.b = side == 0 ? null : c.pts;
    m.null_side = side == 0 ? 1 : 0;
    sample(m);
    return m;
  }

  static void polygon(const Motion& m, double t, std::vector<double>& out, Box& box) {
    out.resize(m.va.size());
    box = Box{};
    const double s = 1 - t;
    for (std::size_t i = 0; i < out.size(); i += 2) {
      out[i] = s * m.va[i] + t * m.vb[i];
      out[i + 1] = s * m.va[i + 1] + t * m.vb[i + 1];
      box.add(out[i], out[i + 1]);
    }
  }

  static bool polygons_meet(const std::vector<double>& p, bool p_closed, const std::vector<double>& q, bool q_closed) {
    const std::size_t n = p.size() / 2, m = q.size() / 2;
    const std::size_t pn = p_closed ? n : n - 1, qn = q_closed ? m : m - 1;
    for (std::size_t i = 0; i < pn; ++i)
      for (std::size_t j = 0; j < qn; ++j)
        if (segments_meet(&p[2 * i], &p[2 * ((i + 1) % n)], &q[2 * j], &q[2 * ((j + 1) % m)])) return true;
    return false;
  }

  // How often, over the progress steps, the motion `x` crosses a placed motion or changes which
  // of them contain it or lie in it. `end` is the progress at which x is its contour.
  int violations(const Motion& x, const std::vector<int>& placed, double end) const {
    std::vector<double> px, pn;
    Box bx, bn;
    // Containment at the end where the contour exists: 1 = x in n, 2 = n in x.
    std::vector<int> nested(placed.size(), 0);
    auto containment = [&](const Motion& n) {
      if (!bx.overlaps(bn) || px.empty() || pn.empty()) return 0;
      return (n.closed && inside(pn, {px[0], px[1]}) ? 1 : 0) | (x.closed && inside(px, {pn[0], pn[1]}) ? 2 : 0);
    };
    polygon(x, end, px, bx);
    for (std::size_t i = 0; i < placed.size(); ++i) {
      const Motion& n = motions[std::size_t(placed[i])];
      polygon(n, end, pn, bn);
      nested[i] = containment(n);
    }
    int count = 0;
    for (int step = 1; step < kSteps; ++step) {
      const double t = double(step) / kSteps;
      polygon(x, t, px, bx);
      for (std::size_t i = 0; i < placed.size(); ++i) {
        const Motion& n = motions[std::size_t(placed[i])];
        polygon(n, t, pn, bn);
        if (bx.overlaps(bn) && polygons_meet(px, x.closed, pn, n.closed))
          ++count;
        else if (containment(n) != nested[i])
          ++count;
      }
    }
    return count;
  }

  // Steps 4 and 5.
  void place_unmatched() {
    struct Loose {
      double size;
      int side, index;
    };
    std::vector<Loose> loose;
    std::vector<int> placed;
    for (std::size_t i = 0; i < motions.size(); ++i) placed.push_back(int(i));
    for (int side = 0; side < 2; ++side)
      for (std::size_t i = 0; i < shape[side].contours.size(); ++i) {
        const Contour& c = shape[side].contours[i];
        if (c.partner < 0 && c.level >= 0) loose.push_back({std::fabs(c.area), side, int(i)});
      }
    std::sort(loose.begin(), loose.end(), [](const Loose& x, const Loose& y) {
      return x.size != y.size ? x.size > y.size : x.side != y.side ? x.side < y.side : x.index < y.index;
    });
    for (const Loose& l : loose) {
      Contour& c = shape[l.side].contours[std::size_t(l.index)];
      const Level& level = levels[std::size_t(c.level)];
      struct Anchor {
        double distance;
        Point2 at;
      };
      std::vector<Anchor> anchors;
      std::vector<int> near = level.motions;
      if (level.parent_motion >= 0) near.push_back(level.parent_motion);
      for (int index : near) {
        const Motion& m = motions[std::size_t(index)];
        const Points& here = l.side == 0 ? m.a : m.b;
        const Points& there = l.side == 0 ? m.b : m.a;
        auto offer = [&](std::size_t at) {
          double least = INFINITY;
          for (std::size_t v = 0; v + 2 <= c.poly.size(); v += 2) {
            const double dx = c.poly[v] - here[at], dy = c.poly[v + 1] - here[at + 1];
            least = std::min(least, dx * dx + dy * dy);
          }
          anchors.push_back({least, {there[at], there[at + 1]}});
        };
        for (std::size_t k = 0; k + 8 <= here.size(); k += 8) offer(k);
        if (!m.closed && here.size() >= 2) offer(here.size() - 2);  // an open contour's end
      }
      std::stable_sort(anchors.begin(), anchors.end(),
                       [](const Anchor& x, const Anchor& y) { return x.distance < y.distance; });
      if (anchors.size() > kCandidates) anchors.resize(kCandidates);
      std::vector<Point2> candidates = {l.side == 0 ? level.map.forward(c.inner) : level.map.backward(c.inner)};
      for (const Anchor& a : anchors) candidates.push_back(a.at);
      Motion best;
      Point2 chosen = candidates[0];
      int least = -1;
      for (const Point2& at : candidates) {
        Motion m = to_point(c, l.side, at);
        const int v = violations(m, placed, l.side == 0 ? 0.0 : 1.0);
        if (least < 0 || v < least) least = v, best = std::move(m), chosen = at;
        if (least == 0) break;
      }
      c.motion = int(motions.size());
      motions.push_back(std::move(best));
      placed.push_back(c.motion);
      // Its descendants go to the same point.
      std::vector<int> under = c.children;
      while (!under.empty()) {
        Contour& d = shape[l.side].contours[std::size_t(under.back())];
        under.pop_back();
        under.insert(under.end(), d.children.begin(), d.children.end());
        d.motion = int(motions.size());
        motions.push_back(to_point(d, l.side, chosen));
        placed.push_back(d.motion);
      }
    }
  }
};

Aligned align_topology(std::span<const double> source, std::span<const double> target) {
  for (std::span<const double> p : {source, target})
    for (double v : p)
      if (!std::isfinite(v)) throw std::invalid_argument("morph: a coordinate is not finite");
  Topology t;
  t.shape[0] = shape_of(source);
  t.shape[1] = shape_of(target);
  if ((t.shape[0].closed_area > 0 && t.shape[1].closed_area < 0) ||
      (t.shape[0].closed_area < 0 && t.shape[1].closed_area > 0))
    reverse(t.shape[1]);
  nest(t.shape[0]);
  nest(t.shape[1]);
  t.pair_level(t.shape[0].top, t.shape[1].top, BoxMap::between(t.shape[0].box, t.shape[1].box), -1);
  t.place_unmatched();
  // Step 6: the order of emission, in which no contour is drawn as one subpath with the next.
  std::vector<int> sequence, order, waiting;
  std::vector<char> parted(t.motions.size(), 0);  // a null curve goes before this one
  for (const Contour& c : t.shape[0].contours) sequence.push_back(c.motion);
  for (const Contour& c : t.shape[1].contours)
    if (c.partner < 0) sequence.push_back(c.motion);
  auto joins = [&](int before, int after) {
    return chains(t.motions[std::size_t(before)], t.motions[std::size_t(after)]);
  };
  for (std::size_t next = 0; next < sequence.size() || !waiting.empty();) {
    bool placed = false;
    for (std::size_t i = 0; i < waiting.size() && !placed; ++i) {
      if (!order.empty() && joins(order.back(), waiting[i])) continue;
      order.push_back(waiting[i]);
      waiting.erase(waiting.begin() + std::ptrdiff_t(i));
      placed = true;
    }
    while (!placed && next < sequence.size()) {
      const int m = sequence[next++];
      if (order.empty() || !joins(order.back(), m))
        order.push_back(m), placed = true;
      else
        waiting.push_back(m);
    }
    if (placed) continue;
    // Nothing left can follow the last one: the first waiting goes wherever it joins neither
    // neighbour, or after the last behind a null curve.
    const int m = waiting.front();
    waiting.erase(waiting.begin());
    std::size_t at = 0;
    while (at < order.size() && ((at > 0 && joins(order[at - 1], m)) || joins(m, order[at]))) ++at;
    if (at == order.size())
      parted[std::size_t(m)] = 1;
    else
      parted[std::size_t(order[at])] = 0;  // what stood there now follows `m`, which it does not join
    order.insert(order.begin() + std::ptrdiff_t(at), m);
  }
  Aligned out;
  for (std::size_t i = 0; i < order.size(); ++i) {
    const Motion& m = t.motions[std::size_t(order[i])];
    if (parted[std::size_t(order[i])]) {
      const auto null = parting(t.motions[std::size_t(order[i - 1])], m);
      for (int k = 0; k < 4; ++k) {
        out.source.insert(out.source.end(), {null[0], null[1]});
        out.target.insert(out.target.end(), {null[2], null[3]});
      }
    }
    out.source.insert(out.source.end(), m.a.begin(), m.a.end());
    out.target.insert(out.target.end(), m.b.begin(), m.b.end());
  }
  return out;
}

void require_layout(std::span<const double> p, const char* what) {
  if (p.size() % 8) throw std::invalid_argument(std::string("morph: the ") + what + "'s points are not four per curve");
}

}  // namespace

namespace {

// Error-free sums and products (Dekker, Knuth; Shewchuk's "Adaptive Precision Floating-Point
// Arithmetic and Fast Robust Geometric Predicates"): the product is split by Veltkamp's constant
// since a fused multiply is not allowed here (root I3).
void two_sum(double a, double b, double& sum, double& error) {
  sum = a + b;
  const double b_virtual = sum - a, a_virtual = sum - b_virtual;
  error = (a - a_virtual) + (b - b_virtual);
}

void split(double a, double& hi, double& lo) {
  const double c = 134217729.0 * a;  // 2^27 + 1
  hi = c - (c - a);
  lo = a - hi;
}

void two_product(double a, double b, double& product, double& error) {
  product = a * b;
  double a_hi, a_lo, b_hi, b_lo;
  split(a, a_hi, a_lo);
  split(b, b_hi, b_lo);
  error = a_lo * b_lo - (((product - a_hi * b_hi) - a_lo * b_hi) - a_hi * b_lo);
}

// The sign of a sum of doubles, exactly: the terms are added one by one to an expansion whose
// components do not overlap (Shewchuk's grow-expansion), and its largest component has the
// sum's sign.
int sign_of_sum(const double* terms, int count) {
  double expansion[16];
  int size = 0;
  for (int k = 0; k < count; ++k) {
    double carry = terms[k];
    for (int i = 0; i < size; ++i) two_sum(carry, expansion[i], carry, expansion[i]);
    expansion[size++] = carry;
  }
  for (int i = size - 1; i >= 0; --i)
    if (expansion[i] != 0) return expansion[i] > 0 ? 1 : -1;
  return 0;
}

}  // namespace

int orientation(const double* a, const double* b, const double* c) {
  // The filter: the determinant in plain arithmetic, trusted when it is larger than the bound
  // on its rounding error (Shewchuk's ccwerrboundA, with epsilon = 2^-53). The bound holds
  // where the products neither overflow nor underflow, so it is used only well inside.
  const double left = (a[0] - c[0]) * (b[1] - c[1]), right = (a[1] - c[1]) * (b[0] - c[0]);
  const double det = left - right, size = std::fabs(left) + std::fabs(right);
  const double epsilon = 0x1p-53;
  if (size >= 0x1p-900 && size <= 0x1p900 && std::fabs(det) > (3 + 16 * epsilon) * epsilon * size)
    return det > 0 ? 1 : -1;
  // Exactly, on the points scaled by a power of two so the largest coordinate is near one (the
  // sign does not change, and no product overflows):
  // ax by - ax cy + bx cy - bx ay + cx ay - cx by, each product in two doubles.
  const double largest =
      std::max({std::fabs(a[0]), std::fabs(a[1]), std::fabs(b[0]), std::fabs(b[1]), std::fabs(c[0]), std::fabs(c[1])});
  if (!(largest > 0) || !std::isfinite(largest)) return 0;
  int exponent = 0;
  std::frexp(largest, &exponent);
  const double ax = std::ldexp(a[0], -exponent), ay = std::ldexp(a[1], -exponent);
  const double bx = std::ldexp(b[0], -exponent), by = std::ldexp(b[1], -exponent);
  const double cx = std::ldexp(c[0], -exponent), cy = std::ldexp(c[1], -exponent);
  double terms[12];
  two_product(ax, by, terms[0], terms[1]);
  two_product(-ax, cy, terms[2], terms[3]);
  two_product(bx, cy, terms[4], terms[5]);
  two_product(-bx, ay, terms[6], terms[7]);
  two_product(cx, ay, terms[8], terms[9]);
  two_product(-cx, by, terms[10], terms[11]);
  return sign_of_sum(terms, 12);
}

Aligned align(std::span<const double> source, std::span<const double> target, MorphRule rule) {
  require_layout(source, "source");
  require_layout(target, "target");
  switch (rule) {
    case MorphRule::Manim:
      return align_manim(source, target);
    case MorphRule::Topology:
      return align_topology(source, target);
    default:
      throw std::invalid_argument("morph: an unknown rule");
  }
}

std::vector<double> morph_points(const Aligned& aligned, double t) {
  if (aligned.source.size() != aligned.target.size())
    throw std::invalid_argument("morph: the aligned arrays differ in length");
  std::vector<double> out(aligned.source.size());
  const double s = 1 - t;
  for (std::size_t i = 0; i < out.size(); ++i) out[i] = s * aligned.source[i] + t * aligned.target[i];
  return out;
}

PathD path_of_manim_points(std::span<const double> p) {
  require_layout(p, "path");
  PathD out;
  const std::size_t n = p.size() / 2;
  std::size_t begin = 0;
  auto subpath = [&](std::size_t from, std::size_t to) {
    out.verbs.push_back(std::uint8_t(Verb::Move));
    out.points.insert(out.points.end(), {p[2 * from], p[2 * from + 1]});
    for (std::size_t k = from; k < to; k += 4) {
      out.verbs.push_back(std::uint8_t(Verb::Cubic));
      out.points.insert(out.points.end(), p.begin() + std::ptrdiff_t(2 * k + 2), p.begin() + std::ptrdiff_t(2 * k + 8));
    }
    if (points_equal(&p[2 * from], &p[2 * (to - 1)])) out.verbs.push_back(std::uint8_t(Verb::Close));
  };
  for (std::size_t k = 4; k < n; k += 4) {
    if (!points_equal(&p[2 * (k - 1)], &p[2 * k])) {
      subpath(begin, k);
      begin = k;
    }
  }
  if (n > begin) subpath(begin, n);
  return out;
}

}  // namespace palladion::curve
