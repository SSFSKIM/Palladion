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
// 1. Each contour has a signed area, a bounding box and a parent, the smallest contour of its
//    shape that contains it. When the two shapes' total signed areas differ in sign, every closed
//    contour of the target is reversed: no fill changes, and paired contours turn the same way.
// 2. Pairing goes level by level, top-level contours first, then the children of each matched
//    pair. A pair needs the same role (closed and turning the same way, or open). Its cost is the
//    squared distance between the corners of the two bounding boxes, the source's box first
//    carried by the map that takes its parent's box to the partner's parent's box (the whole
//    shapes' boxes at the top level). Pairs are taken cheapest first.
// 3. A matched pair is cut wherever either contour has an anchor, by fraction of arc length, so
//    both hold the same curves and each keeps its exact shape. For closed contours the target's
//    start is first turned to the one of kStarts evenly spaced starts that minimizes the summed
//    squared travel of kStarts samples, each contour taken about its samples' mean.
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
// The output lists the source's contours in their order, then the target's that have no partner.

constexpr int kStarts = 64;        // candidate starts, and samples, for a closed pair's turn
constexpr int kSteps = 16;         // progress steps a candidate point is checked at
constexpr int kPolySamples = 8;    // polygon vertices per curve, for areas, nesting and distances
constexpr int kMotionSamples = 4;  // polygon vertices per aligned curve, for the check of a candidate
constexpr std::size_t kCandidates = 64;
constexpr double kMerge = 1e-9;  // fractions of a contour's length closer than this are one cut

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

double cross(double ax, double ay, double bx, double by, double cx, double cy) {
  return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
}

// Whether the closed segments ab and cd share a point.
bool segments_meet(const double* a, const double* b, const double* c, const double* d) {
  if (std::max(a[0], b[0]) < std::min(c[0], d[0]) || std::max(c[0], d[0]) < std::min(a[0], b[0]) ||
      std::max(a[1], b[1]) < std::min(c[1], d[1]) || std::max(c[1], d[1]) < std::min(a[1], b[1]))
    return false;
  const double d1 = cross(c[0], c[1], d[0], d[1], a[0], a[1]), d2 = cross(c[0], c[1], d[0], d[1], b[0], b[1]);
  const double d3 = cross(a[0], a[1], b[0], b[1], c[0], c[1]), d4 = cross(a[0], a[1], b[0], b[1], d[0], d[1]);
  if (((d1 > 0 && d2 < 0) || (d1 < 0 && d2 > 0)) && ((d3 > 0 && d4 < 0) || (d3 < 0 && d4 > 0))) return true;
  // A point on the other segment's line touches it when it lies in that segment's box.
  auto within = [](const double* p, const double* q, const double* r) {
    return std::min(p[0], q[0]) <= r[0] && r[0] <= std::max(p[0], q[0]) && std::min(p[1], q[1]) <= r[1] &&
           r[1] <= std::max(p[1], q[1]);
  };
  return (d1 == 0 && within(c, d, a)) || (d2 == 0 && within(c, d, b)) || (d3 == 0 && within(a, b, c)) ||
         (d4 == 0 && within(a, b, d));
}

struct Contour {
  Points pts;           // Manim's layout, without useless end curves
  bool closed = false;  // ends where it began
  double area = 0;      // signed, of its polygon; zero when open
  Box box;
  std::vector<double> poly;  // kPolySamples vertices per curve
  Point2 inner{};            // a point inside it (closed), or on it
  int parent = -1;
  std::vector<int> children;
  int partner = -1;  // in the other shape
  int level = -1;    // the pairing level it was offered at; -1 under a contour with no partner
  int motion = -1;
};

int role(const Contour& c) { return !c.closed ? 2 : c.area > 0 ? 1 : c.area < 0 ? -1 : 0; }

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
  const std::size_t n = c.poly.size() / 2;
  c.closed = points_equal(&c.pts[0], &c.pts[c.pts.size() - 2]);
  c.area = 0;
  c.inner = {c.poly[2 * (n / 2)], c.poly[2 * (n / 2) + 1]};
  if (!c.closed) {
    c.box.add(c.pts[c.pts.size() - 2], c.pts.back());
    return;
  }
  // Area and centroid about the first vertex, so a shape far from the origin loses no digits.
  const double ox = c.poly[0], oy = c.poly[1];
  double twice = 0, mx = 0, my = 0;
  for (std::size_t i = 0; i < n; ++i) {
    const std::size_t j = (i + 1) % n;
    const double xi = c.poly[2 * i] - ox, yi = c.poly[2 * i + 1] - oy, xj = c.poly[2 * j] - ox,
                 yj = c.poly[2 * j + 1] - oy;
    const double w = xi * yj - xj * yi;
    twice = twice + w;
    mx = mx + (xi + xj) * w;
    my = my + (yi + yj) * w;
  }
  c.area = 0.5 * twice;
  if (c.area == 0) return;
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
  double area = 0;
};

Shape shape_of(std::span<const double> p) {
  Shape s;
  for (const Range& whole : subpaths_of(p)) {
    const Range r = without_useless_end(p, whole);
    Contour c;
    c.pts.assign(p.begin() + std::ptrdiff_t(2 * r.begin), p.begin() + std::ptrdiff_t(2 * r.end));
    measure(c);
    s.box.add(c.box);
    s.area = s.area + c.area;
    s.contours.push_back(std::move(c));
  }
  return s;
}

void reverse_closed(Shape& s) {
  for (Contour& c : s.contours) {
    if (!c.closed) continue;
    Points r(c.pts.size());
    const std::size_t n = c.pts.size() / 2;
    for (std::size_t i = 0; i < n; ++i) r[2 * i] = c.pts[2 * (n - 1 - i)], r[2 * i + 1] = c.pts[2 * (n - 1 - i) + 1];
    c.pts = std::move(r);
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
  std::vector<double> cum;
  double total = 0;
  bool by_index = false, closed = false;

  ByLength(const Points& p, bool is_closed) : closed(is_closed) {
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
  // The length at anchor j of the contour unrolled: a closed one is walked twice.
  double at(std::size_t j) const { return j <= size() ? cum[j] : total + cum[j - size()]; }
  std::size_t last() const { return closed ? 2 * size() : size(); }
};

// A position on an unrolled contour: curve `k` at parameter `t` in [0, 1), at length `s`.
struct Place {
  std::size_t k = 0;
  double t = 0, s = 0;
};

Place locate(const ByLength& c, double s) {
  std::size_t k = 0;
  while (k + 1 < c.last() && c.at(k + 1) <= s) ++k;
  const double tol = kMerge * c.total;
  if (s - c.at(k) <= tol) return {k, 0, s};
  if (c.at(k + 1) - s <= tol) return {k + 1, 0, s};
  const double within = s - c.at(k);
  const double t = c.by_index ? within : curve_parameter_at_length(c.curves[k % c.size()], within);
  if (!(t > 0)) return {k, 0, s};
  if (!(t < 1)) return {k + 1, 0, s};
  return {k, t, s};
}

Point2 point_at(const ByLength& c, const Place& at) {
  if (at.t == 0) return at.k < c.size() || c.closed ? c.curves[at.k % c.size()].start() : c.curves.back().end();
  return curve_point(c.curves[at.k % c.size()], at.t);
}

// The curve from `from` to `to`, which lie on one curve of the contour or at its ends. (Curves
// shorter than the merging tolerance may lie between two cuts; the longest stretch is taken, and
// the caller joins the pieces end to start.)
Curve piece(const ByLength& c, const Place& from, const Place& to) {
  if (to.k < from.k || (to.k == from.k && to.t <= from.t)) {
    const Point2 q = point_at(c, from);
    Curve null;
    null.degree = 3;
    null.p = {q[0], q[1], q[0], q[1], q[0], q[1], q[0], q[1]};
    return null;
  }
  const std::size_t last = to.t > 0 ? to.k : to.k - 1;
  std::size_t best = from.k;
  double covered = -1;
  for (std::size_t k = from.k; k <= last; ++k) {
    const double part = std::min(to.s, c.at(k + 1)) - std::max(from.s, c.at(k));
    if (part > covered) covered = part, best = k;
  }
  const double lo = best == from.k ? from.t : 0, hi = best == to.k ? to.t : 1;
  const Curve& whole = c.curves[best % c.size()];
  return lo == 0 && hi == 1 ? whole : partial(whole, lo, hi);
}

// Step 3: one pair cut to the same curves.
Motion align_pair(const Contour& source, const Contour& target) {
  const bool closed = source.closed && target.closed;
  const ByLength s(source.pts, closed), t(target.pts, closed);
  double start = 0;  // on the target, as a length
  if (closed) {
    std::vector<double> ps, pt;
    Point2 ms{}, mt{};
    for (int i = 0; i < kStarts; ++i) {
      const Point2 a = point_at(s, locate(s, s.total * (double(i) / kStarts)));
      const Point2 b = point_at(t, locate(t, t.total * (double(i) / kStarts)));
      ps.insert(ps.end(), {a[0], a[1]});
      pt.insert(pt.end(), {b[0], b[1]});
      ms = {ms[0] + a[0], ms[1] + a[1]};
      mt = {mt[0] + b[0], mt[1] + b[1]};
    }
    const double dx = ms[0] / kStarts - mt[0] / kStarts, dy = ms[1] / kStarts - mt[1] / kStarts;
    double least = INFINITY;
    int turn = 0;
    for (int k = 0; k < kStarts; ++k) {
      double travel = 0;
      for (int i = 0; i < kStarts; ++i) {
        const std::size_t j = std::size_t((i + k) % kStarts);
        const double ex = ps[std::size_t(2 * i)] - pt[2 * j] - dx, ey = ps[std::size_t(2 * i + 1)] - pt[2 * j + 1] - dy;
        travel = travel + (ex * ex + ey * ey);
      }
      if (travel < least) least = travel, turn = k;
    }
    start = t.total * (double(turn) / kStarts);
  }
  // The cuts, as fractions of each contour's length from its start.
  std::vector<double> cuts = {0};
  for (std::size_t j = 1; j < s.size(); ++j) cuts.push_back(s.cum[j] / s.total);
  for (std::size_t j = 0; j <= t.last(); ++j) {
    const double f = (t.at(j) - start) / t.total;
    if (f > 0 && f < 1) cuts.push_back(f);
  }
  std::sort(cuts.begin(), cuts.end());
  std::vector<double> kept;
  for (double f : cuts)
    if ((kept.empty() || f - kept.back() > kMerge) && 1 - f > kMerge) kept.push_back(f);
  Motion m;
  m.closed = closed;
  for (std::size_t i = 0; i < kept.size(); ++i) {
    const double from = kept[i], to = i + 1 < kept.size() ? kept[i + 1] : 1;
    const Curve a = piece(s, locate(s, s.total * from), locate(s, s.total * to));
    const Curve b = piece(t, locate(t, start + t.total * from), locate(t, start + t.total * to));
    m.a.insert(m.a.end(), a.p.begin(), a.p.end());
    m.b.insert(m.b.end(), b.p.begin(), b.p.end());
  }
  // Each piece starts exactly where the last ended, as the renderer draws it. A closed contour
  // whose start was cut inside a curve ends on that start exactly; one that starts at an anchor
  // keeps the end it had.
  for (Points* p : {&m.a, &m.b}) {
    for (std::size_t k = 8; k + 8 <= p->size(); k += 8) (*p)[k] = (*p)[k - 2], (*p)[k + 1] = (*p)[k - 1];
  }
  if (closed && locate(t, start).t > 0) m.b[m.b.size() - 2] = m.b[0], m.b[m.b.size() - 1] = m.b[1];
  sample(m);
  return m;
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
        for (std::size_t k = 0; k + 8 <= here.size(); k += 8) {
          double least = INFINITY;
          for (std::size_t v = 0; v + 2 <= c.poly.size(); v += 2) {
            const double dx = c.poly[v] - here[k], dy = c.poly[v + 1] - here[k + 1];
            least = std::min(least, dx * dx + dy * dy);
          }
          anchors.push_back({least, {there[k], there[k + 1]}});
        }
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
  if ((t.shape[0].area > 0 && t.shape[1].area < 0) || (t.shape[0].area < 0 && t.shape[1].area > 0))
    reverse_closed(t.shape[1]);
  nest(t.shape[0]);
  nest(t.shape[1]);
  t.pair_level(t.shape[0].top, t.shape[1].top, BoxMap::between(t.shape[0].box, t.shape[1].box), -1);
  t.place_unmatched();
  Aligned out;
  auto emit = [&](const Contour& c) {
    const Motion& m = t.motions[std::size_t(c.motion)];
    out.source.insert(out.source.end(), m.a.begin(), m.a.end());
    out.target.insert(out.target.end(), m.b.begin(), m.b.end());
  };
  for (const Contour& c : t.shape[0].contours) emit(c);
  for (const Contour& c : t.shape[1].contours)
    if (c.partner < 0) emit(c);
  return out;
}

void require_layout(std::span<const double> p, const char* what) {
  if (p.size() % 8) throw std::invalid_argument(std::string("morph: the ") + what + "'s points are not four per curve");
}

}  // namespace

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
