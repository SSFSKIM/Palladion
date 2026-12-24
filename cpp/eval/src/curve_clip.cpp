// The clip of a plotted curve to a box about the view (C3 V7, M2): curve_clip.h.
#include "palladion/eval/curve_clip.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <vector>

#include "palladion/curve/stroke.h"
#include "scene_impl.h"

namespace palladion::eval {
namespace {

namespace S = palladion::schema;

constexpr double kBoxFrames = 0x1p7;  // half the box, in frames

/// The world x and y of local (x, y) through the 2D affine of `m`.
struct Affine {
  double a, b, c, d, e, f;  // x' = a x + c y + e, y' = b x + d y + f
  explicit Affine(const Mat4& m) : a(m[0]), b(m[1]), c(m[4]), d(m[5]), e(m[12]), f(m[13]) {}
  double x(double px, double py) const { return a * px + c * py + e; }
  double y(double px, double py) const { return b * px + d * py + f; }
};

bool inside(double x, double y, const std::array<double, 2>& half) {
  return x >= -half[0] && x <= half[0] && y >= -half[1] && y <= half[1];
}

bool finite(double x, double y) { return std::isfinite(x) && std::isfinite(y); }

/// Whether float32, which the snapshot narrows a path's local points to, holds (x, y):
/// below the midpoint between float32's largest value and 2^128, which rounds to infinity.
bool f32(double x, double y) {
  constexpr double kLimit = 0x1.ffffffp127;
  return std::abs(x) < kLimit && std::abs(y) < kLimit;
}

/// How many half extents from the box's centre, on an axis, a world image lies past
/// which its end is far: a segment that needs cutting with both ends far is not drawn
/// (curve_clip.h). A cut solved from an end r half extents out is held to about 2^-52 r
/// units, so the ratio, not the size, sets the bound. A power of two, so r h is exact.
constexpr double kFarRatio = 0x1p48;
bool far(double x, double y, const std::array<double, 2>& half) {
  return !(std::abs(x) <= kFarRatio * half[0] && std::abs(y) <= kFarRatio * half[1]);
}

/// Past 2^1016 half extents an end is beyond what a cut's parameter holds: solved from the
/// nearer end, a parameter is about that end's ratio over this one's, which can then fall
/// into a double's subnormal range, where it loses its bits. Only a box with a half
/// extent under 2^8 can see such an end (an image is under 2^1024); a segment with one is
/// not drawn (curve_clip.h).
constexpr double kExtremeRatio = 0x1p1016;
bool extreme(double x, double y, const std::array<double, 2>& half) {
  return !(std::abs(x) <= kExtremeRatio * half[0] && std::abs(y) <= kExtremeRatio * half[1]);
}

/// The box grown by 2^-10 of its half extents: a segment with a cut whose binary64 world
/// image, taken as the outcodes take it, lies beyond is not written, so every written
/// point lies in it by construction (curve_clip.h: over the ordinary range the largest
/// written image measured is 1 + 8.7e-5 half extents, and nothing there is dropped).
constexpr double kGrown = 1 + 0x1p-10;
bool within_grown(const Affine& m, const std::array<double, 2>& p, const std::array<double, 2>& half) {
  return std::abs(m.x(p[0], p[1])) <= kGrown * half[0] && std::abs(m.y(p[0], p[1])) <= kGrown * half[1];
}

/// Cohen–Sutherland's outcode of a world point: which of the box's four edges it lies
/// beyond, by exact comparisons (1: x < -half, 2: x > half, 4: y < -half, 8: y > half).
/// A coordinate that is not a number is beyond both of its axis's edges: it is never
/// inside, and two such ends share a side.
int outcode(double x, double y, const std::array<double, 2>& half) {
  return (!(x >= -half[0]) ? 1 : 0) | (!(x <= half[0]) ? 2 : 0) | (!(y >= -half[1]) ? 4 : 0) |
         (!(y <= half[1]) ? 8 : 0);
}

/// A double-double, hi + lo (about 106 bits): the arithmetic that places a cut.
struct DD {
  double hi = 0, lo = 0;
};

DD two_sum(double a, double b) {
  const double s = a + b, bb = s - a;
  return {s, (a - (s - bb)) + (b - bb)};
}
DD add(DD a, DD b) {
  const DD s = two_sum(a.hi, b.hi);
  return two_sum(s.hi, s.lo + a.lo + b.lo);
}
DD sub(DD a, DD b) { return add(a, {-b.hi, -b.lo}); }
DD prod(double a, double b) {
  const double p = a * b;
  return {p, std::fma(a, b, -p)};
}
DD mul(DD a, double b) {
  const double p = a.hi * b;
  return two_sum(p, std::fma(a.hi, b, -p) + a.lo * b);
}
DD div(DD a, DD b) {
  const double q1 = a.hi / b.hi;
  const DD r = sub(a, add(mul({b.hi, 0}, q1), mul({b.lo, 0}, q1)));
  return two_sum(q1, r.hi / b.hi);
}
bool less(DD a, DD b) {
  const DD d = sub(a, b);
  return d.hi + d.lo < 0;
}

/// The image of local (x, y) on world axis `axis`, to about 2^-104 of its largest term:
/// each product split exactly by a fused multiply-add.
DD image(const Affine& m, int axis, double x, double y) {
  return axis == 0 ? add(add(prod(m.a, x), prod(m.c, y)), {m.e, 0}) : add(add(prod(m.b, x), prod(m.d, y)), {m.f, 0});
}

/// A point of the segment a -> b, as a parameter from the end it was solved from: `p`
/// from a where !from_b, from b otherwise (the point a + p (b - a), or b + p (a - b)).
/// Kept from its own end, a parameter of 1e-145 keeps its own 106 bits, which 1 - p
/// would not.
struct Param {
  bool from_b = false;
  DD p;
};

/// Whether x lies before y along a -> b.
bool before(const Param& x, const Param& y) {
  if (x.from_b == y.from_b) return x.from_b ? less(y.p, x.p) : less(x.p, y.p);
  const DD sum = add(x.p, y.p);  // x from a, y from b: x < 1 - y; or the other way round
  return x.from_b ? less({1, 0}, sum) : less(sum, {1, 0});
}

/// The point at `t`: its end plus t.p times (the other end - its end), with that
/// difference exact (a two-sum) and the first product fused with the add, so it lies on
/// the segment to the rounding of a point of its own size.
std::array<double, 2> at(const std::array<double, 2>& a, const std::array<double, 2>& b, const Param& t) {
  const std::array<double, 2>& base = t.from_b ? b : a;
  const std::array<double, 2>& other = t.from_b ? a : b;
  std::array<double, 2> out;
  for (std::size_t k = 0; k < 2; ++k) {
    const DD span = two_sum(other[k], -base[k]);
    out[k] = std::fma(t.p.hi, span.hi, base[k]) + (t.p.lo * span.hi + t.p.hi * span.lo);
  }
  return out;
}

/// The part of the segment a -> b in the box, as the points [t_in, t_out] of its ends
/// along it (Liang–Barsky): each edge's crossing solved once, on the original ends'
/// images in double-double, from the end nearer that edge; the last entering and the
/// first leaving crossing kept. An end whose outcode is 0 is kept as it is, whatever the
/// double-double image says of it. False where they cross and no end is in the box:
/// nothing of the segment lies in it.
bool span_in_box(const Affine& m, const std::array<double, 2>& half, const std::array<double, 2>& a,
                 const std::array<double, 2>& b, int code_a, int code_b, Param& t_in, Param& t_out) {
  const Param start{false, {0, 0}}, end{true, {0, 0}};
  t_in = start, t_out = end;
  for (int k = 0; k < 2; ++k) {
    const DD ia = image(m, k, a[0], a[1]), ib = image(m, k, b[0], b[1]), d = sub(ib, ia);
    const double h = half[std::size_t(k)];
    if (d.hi == 0) {  // parallel to this axis's edges: in the box on this axis wholly, or not at all
      if (!less(ia, {-h, 0}) && !less({h, 0}, ia)) continue;
      if (!code_a) return t_in = t_out = start, true;  // only an end the outcodes put in the box
      if (!code_b) return t_in = t_out = end, true;
      return false;
    }
    // The crossing of the edge at `v`, solved from the end nearer it: that end's image is
    // held to the rounding of its own terms, where the far end's (1e300 out) is held only
    // to 2^-104 of its own.
    auto at_edge = [&](double v) {
      const DD na = sub({v, 0}, ia), nb = sub({v, 0}, ib);
      return std::abs(na.hi) <= std::abs(nb.hi) ? Param{false, div(na, d)} : Param{true, div(nb, {-d.hi, -d.lo})};
    };
    Param enter = at_edge(-h), leave = at_edge(h);
    if (before(leave, enter)) std::swap(enter, leave);
    if (code_a && before(t_in, enter)) t_in = enter;
    if (code_b && before(leave, t_out)) t_out = leave;
  }
  // An end the outcodes put in the box is drawn even where its exact image lies outside
  // (by its image's rounding): the interval is kept to reach it.
  if (!code_a && before(t_out, t_in)) t_out = t_in;
  if (!code_b && before(t_out, t_in)) t_in = t_out;
  return !before(t_out, t_in);
}

/// A segment's part in the box, as clip_curve decides and writes it (curve_clip.h): its written
/// ends, and whether each is a cut. Nothing where no part of it is drawn: an end or an image that
/// is not finite, ends farther apart than a double holds, both ends beyond one edge, both far or
/// either extreme, no crossing in the box, a written point float32 cannot hold, or a cut imaged
/// beyond the grown box (counted in `grown_box_drops`).
struct LineCut {
  std::array<double, 2> p0, p1;
  bool cut0 = false, cut1 = false;
};
std::optional<LineCut> cut_line(const Affine& m, const std::array<double, 2>& half, double x0, double y0, double x1,
                                double y1, std::size_t* grown_box_drops) {
  if (!finite(x0, y0) || !finite(x1, y1)) return std::nullopt;
  if (!finite(m.x(x0, y0), m.y(x0, y0)) || !finite(m.x(x1, y1), m.y(x1, y1)) || !finite(x1 - x0, y1 - y0))
    return std::nullopt;  // beyond binary64 through the matrix, or ends farther apart than a double holds
  const int c0 = outcode(m.x(x0, y0), m.y(x0, y0), half), c1 = outcode(m.x(x1, y1), m.y(x1, y1), half);
  if ((c0 & c1) || (far(m.x(x0, y0), m.y(x0, y0), half) && far(m.x(x1, y1), m.y(x1, y1), half)) ||
      extreme(m.x(x0, y0), m.y(x0, y0), half) || extreme(m.x(x1, y1), m.y(x1, y1), half))
    return std::nullopt;  // beyond one edge; both far (a cut held only to 2^-104 of its size); a parameter would lose bits
  const std::array<double, 2> a{x0, y0}, b{x1, y1};
  Param t_in, t_out;
  if ((c0 | c1) && !span_in_box(m, half, a, b, c0, c1, t_in, t_out)) return std::nullopt;
  LineCut out{c0 ? at(a, b, t_in) : a, c1 ? at(a, b, t_out) : b, c0 != 0, c1 != 0};
  if (!f32(out.p0[0], out.p0[1]) || !f32(out.p1[0], out.p1[1])) return std::nullopt;  // the snapshot would leave it out
  if ((c0 && !within_grown(m, out.p0, half)) || (c1 && !within_grown(m, out.p1, half))) {
    if (grown_box_drops) ++*grown_box_drops;  // a cut the arithmetic put beyond the grown box
    return std::nullopt;
  }
  return out;
}

/// The closure's gate (curve_clip.h), necessary only: false only where the stroker cannot close a
/// subpath from local `first` to local `last` at any draw of this cut, the plain one (its points
/// narrowed to float32, placed by `s` in double) or one re-based about an anchor q0 with every
/// coordinate within `reach` of 0 (K5.d; decide_rebase clamps q0 into the bounds of what is cut,
/// which lie within the input's). Where it passes, the decision is the stroker's own
/// (uncut_closes, rebased_seam_closes). Both ends must hold in float32: a narrowing that keeps
/// the subpath whole keeps them. Then per axis, from the row's linear terms g and translation t
/// (as double): the ends' scene values from their doubles, dF and dL, lie within
///   e = g (2^-24 (M + reach) + 2^-149)
/// of what either draw tests (M: the ends' largest coordinate; narrowing a coordinate moves it by
/// at most 2^-24 of itself, or 2^-149 below float32's normal range, and a re-based coordinate is
/// p - q0), and a re-based draw's translation, narrowed once with q0 in it, moves both ends
/// together by at most off = 2^-23 (g reach + |t|) + 2^-149 (reach + 1): two float32 roundings,
/// of t and of the re-based translation, which is composed from the scene map's coefficients in
/// double; where `s` holds one only below float32's normal range (or as 0), the two differ by up to
/// 2^-150, times a coordinate of q0. So the stroker's test can pass only if it passes on ends brought
/// together by 2e, the last moved out by e + off; a slack of 2^-40 of the magnitudes covers the
/// double arithmetic on both sides. A bound that is not finite passes.
bool may_close(const curve::Affine& s, double fx, double fy, double lx, double ly, double reach) {
  if (!f32(fx, fy) || !f32(lx, ly)) return false;
  const double big = std::max({std::abs(fx), std::abs(fy), std::abs(lx), std::abs(ly)}) + reach;
  const double rows[2][3] = {{s.a, s.c, s.e}, {s.b, s.d, s.f}};
  double moved_first[2], moved_last[2];
  for (int k = 0; k < 2; ++k) {
    const double r0 = rows[k][0], r1 = rows[k][1], t = rows[k][2];
    const double df = r0 * fx + r1 * fy + t, dl = r0 * lx + r1 * ly + t;
    const double g = std::abs(r0) + std::abs(r1);
    const double e = g * (0x1p-24 * big + 0x1p-149);
    const double off = 0x1p-23 * (g * reach + std::abs(t)) + 0x1p-149 * (reach + 1);
    const double slack = 0x1p-40 * (g * big + std::abs(t) + std::abs(df) + std::abs(dl)) + 0x1p-1000;
    const double last = std::abs(dl) + e + off + slack;
    const double gap = std::max(0.0, std::abs(df - dl) - 2 * e - slack);
    if (!std::isfinite(last) || !std::isfinite(gap)) return true;
    moved_last[k] = last;
    moved_first[k] = last - gap;
  }
  return curve::manim_points_equal_2d(moved_first[0], moved_first[1], moved_last[0], moved_last[1]);
}

/// Whether the stroker closes an open run from `a` to `b` at a draw that writes each point less `q0`
/// narrowed to float32, through `map`: curve::stroker_closures on the two ends alone, which is all
/// its test reads of an open run. False where an end less q0 does not hold in float32 (the draw
/// would leave it out).
bool ends_close(const std::array<double, 2>& a, const std::array<double, 2>& b, const curve::Affine& map,
                const std::array<double, 2>& q0) {
  const double ax = a[0] - q0[0], ay = a[1] - q0[1], bx = b[0] - q0[0], by = b[1] - q0[1];
  if (!f32(ax, ay) || !f32(bx, by)) return false;
  const curve::Verb verbs[2] = {curve::Verb::Move, curve::Verb::Line};
  const curve::Point points[2] = {{float(ax), float(ay)}, {float(bx), float(by)}};
  const std::vector<curve::SubpathClosure> r = curve::stroker_closures(curve::Path::from(verbs, points), map);
  return r.size() == 1 && r[0].closes;
}

/// Whether the straight chord the stroker would close from local `a` to local `b` stays off the
/// frame at a draw the writer writes with each point less `q0` narrowed to float32 (narrowed_path)
/// and with the float32 transform `transform` (Draw2D.transform: narrowed_transform(world) for the
/// plain draw; for a re-based one, its world composed with T(q0) by rebased_affine, narrowed):
/// both ends, so narrowed and imaged through `transform` in double, lie beyond `beyond` on one side
/// of one axis, and so does the line between them. Those images are taken from the writer's values
/// as it writes them (each product of two floats is exact in double, and the sums round by 2^-53),
/// so a coefficient float32 holds only coarsely, or an end's rounding, is taken as the renderer gets
/// it. Which of them the stroker
/// closes is the scene map's question (ends_close); where the chord lands is this transform's. What
/// is not replicated is the renderer's step to device pixels, which depends on the output's size,
/// unknown to the snapshot: render/tier0 overlay.cpp composes its frame-to-pixel map with the
/// transform in float32 (`to_px`) and places each point in float32, and daemon/lint
/// overlay_pdl.cpp does both in double. That step is the one margin: 2^-20 of the magnitudes each
/// image sums. The step's error is a few float32 roundings (2^-24 each) of those magnitudes and of
/// the frame's half (the device origin's offset), and an image beyond `beyond` sums at least that
/// half; at the largest output, 16384x16384 (3840x2160 the largest built-in), the read of
/// 6a4a9b8fb puts it under 0.0069 px against the margin's 0.0234 px. A draw in view in N1's
/// description is placed by the view group's world times its placement, in binary64 and narrowed
/// once (scene/compose.h), not by narrowed_transform(world); a chain below the group that cancels
/// can put that frames away from it. So N1 writes a plot whose cut holds a seam own, as the snapshot
/// writes it, wherever the two differ in any bit (scene/writer.cpp, weld_placed_apart): every chord
/// a weld keeps is placed through exactly the transform tested here. A margin of `beyond` too
/// would open a weld whose chord lies just beyond it, which the stroker then draws as two chords
/// through the frame (TheMarginIsTheImagesMagnitudesAlone). The guard assumes the output's aspect
/// matches the frame's, enforced by #360. The caller's
/// `beyond` is the frame's half plus the stroke's reach plus a quarter frame or more, so the chord's
/// stroke, joins and antialiasing included, stays that quarter off the frame. False where an end
/// less q0 does not hold in float32, where an image's magnitudes are not finite or exceed float32's
/// range (the renderer's placement would not hold it), or on an axis where `beyond` is not finite.
bool chord_stays_off(const curve::Affine& transform, const std::array<double, 2>& a, const std::array<double, 2>& b,
                     const std::array<double, 2>& q0, const std::array<double, 2>& beyond) {
  const double ax = a[0] - q0[0], ay = a[1] - q0[1], bx = b[0] - q0[0], by = b[1] - q0[1];
  if (!f32(ax, ay) || !f32(bx, by)) return false;
  const double na[2] = {double(float(ax)), double(float(ay))}, nb[2] = {double(float(bx)), double(float(by))};
  const double row[2][3] = {{double(transform.a), double(transform.c), double(transform.e)},
                            {double(transform.b), double(transform.d), double(transform.f)}};
  constexpr double kFloatMax = std::numeric_limits<float>::max();
  bool off = false;
  for (int k = 0; k < 2; ++k) {
    // An image and the magnitudes it sums.
    const auto image = [&](const double* n, double& sum) {
      const double x = row[k][0] * n[0], y = row[k][1] * n[1];
      sum = std::abs(x) + std::abs(y) + std::abs(row[k][2]);
      return x + y + row[k][2];
    };
    double sa = 0, sb = 0;
    const double ia = image(na, sa), ib = image(nb, sb);
    if (!(sa <= kFloatMax && sb <= kFloatMax)) return false;  // NaN included
    if (!std::isfinite(beyond[k])) continue;
    const double ta = beyond[k] + 0x1p-20 * sa, tb = beyond[k] + 0x1p-20 * sb;
    off = off || (ia >= ta && ib >= tb) || (ia <= -ta && ib <= -tb);
  }
  return off;
}

/// The stroker's closure of the subpath of `path` from point `sub` to point `end` (exclusive) as the
/// uncut draw reaches it: narrowed as the snapshot narrows it (narrowed_path), then
/// curve::stroker_closures through `to_scene`. Nothing where the narrowing does not keep it as one
/// subpath from its first point to its last.
std::optional<bool> uncut_closes(const EvaluatedPath& path, std::size_t sub, std::size_t end,
                                 const curve::Affine& to_scene) {
  EvaluatedPath range;
  range.verbs.assign(path.verbs.begin() + std::ptrdiff_t(sub), path.verbs.begin() + std::ptrdiff_t(end));
  range.points.assign(path.points.begin() + std::ptrdiff_t(2 * sub), path.points.begin() + std::ptrdiff_t(2 * end));
  const S::InlinePathT g = narrowed_path(range);
  if (g.points.size() != end - sub ||
      std::count(g.verbs.begin(), g.verbs.end(), std::uint8_t(S::PathVerb::MoveTo)) != 1)
    return std::nullopt;
  std::vector<curve::Verb> verbs(g.verbs.size());
  std::vector<curve::Point> points(g.points.size());
  for (std::size_t k = 0; k < verbs.size(); ++k) verbs[k] = curve::Verb(g.verbs[k]);  // the same codes
  for (std::size_t k = 0; k < points.size(); ++k) points[k] = {g.points[k].x(), g.points[k].y()};
  const std::vector<curve::SubpathClosure> r = curve::stroker_closures(curve::Path::from(verbs, points), to_scene);
  if (r.size() != 1) return std::nullopt;
  return r[0].closes;  // an open polyline: no Close of its own
}

/// How seam `s`'s closed form is made from its open form: the closing piece's verbs (0, 1 or 2), the
/// run that then ends the subpath (its MoveTo, from `begin`), and whether that run is moved before
/// the first and joined to it (the clip's weld: two runs or more, the first from `first` as given,
/// the last ending there).
struct SeamClosing {
  std::uint32_t added = 0, last_run = 0;
  bool welded = false;
  /// The run the closed form ends with is one the closing made of three points or more: the
  /// joined run (welded), or the open form's last run with the closing piece after it (one verb
  /// added). The stroker tests its ends as a subpath's (issue #257), so the closed form is written
  /// only where they do not pass (CutSeam::closed_run0).
  bool run_tested() const { return welded || added == 1; }
};
SeamClosing seam_closing(const CutSeam& s) {
  SeamClosing c{0, s.open_last_run, false};
  std::uint32_t runs = s.open_runs;
  bool pen = s.pen;
  if (s.closing_tried) {
    pen = false;  // a closing edge not kept ends the run
    if (s.has_closing) {
      if (s.closing_move) c.last_run = s.open_verbs, ++runs, ++c.added;
      ++c.added;
      pen = !s.closing_cut1;
    }
  }
  c.welded = runs >= 2 && s.from_first && pen;
  return c;
}

/// Seam `s`'s closed form from its open form, which ends `v` and `q` from verb `begin` (one point a
/// verb: a cut has MoveTo and LineTo only).
void close_seam(std::vector<std::uint8_t>& v, std::vector<double>& q, std::size_t begin, const CutSeam& s) {
  const SeamClosing c = seam_closing(s);
  if (c.added == 2) {
    v.push_back(std::uint8_t(S::PathVerb::MoveTo));
    q.insert(q.end(), s.closing0.begin(), s.closing0.end());
  }
  if (c.added >= 1) {
    v.push_back(std::uint8_t(S::PathVerb::LineTo));
    q.insert(q.end(), s.closing1.begin(), s.closing1.end());
  }
  if (!c.welded) return;
  const std::size_t last_run = begin + c.last_run;
  const std::size_t seam = begin + (v.size() - last_run);  // the first run's MoveTo, once moved
  std::rotate(v.begin() + std::ptrdiff_t(begin), v.begin() + std::ptrdiff_t(last_run), v.end());
  std::rotate(q.begin() + std::ptrdiff_t(2 * begin), q.begin() + std::ptrdiff_t(2 * last_run), q.end());
  v.erase(v.begin() + std::ptrdiff_t(seam));
  q.erase(q.begin() + std::ptrdiff_t(2 * seam), q.begin() + std::ptrdiff_t(2 * seam + 2));
}

/// Seam `s`'s open form, from its closed form at verbs [s.begin, s.end) of `cut`, appended to `v`, `q`.
void open_seam(const EvaluatedPath& cut, const CutSeam& s, std::vector<std::uint8_t>& v, std::vector<double>& q) {
  const SeamClosing c = seam_closing(s);
  auto copy = [&](std::size_t from, std::size_t to) {  // the cut's verbs [from, to), one point a verb
    v.insert(v.end(), cut.verbs.begin() + std::ptrdiff_t(from), cut.verbs.begin() + std::ptrdiff_t(to));
    q.insert(q.end(), cut.points.begin() + std::ptrdiff_t(2 * from), cut.points.begin() + std::ptrdiff_t(2 * to));
  };
  if (!c.welded) {  // the closing piece, if any, ends it
    copy(s.begin, s.begin + s.open_verbs);
    return;
  }
  // Welded: the run that ended the closed form (the open form's last run and the closing piece),
  // then the first run less its MoveTo, then the runs between. Undone: the first run's MoveTo at
  // `first`, the runs after it, then the last run less the closing piece.
  const std::size_t moved = s.open_verbs + c.added - c.last_run;  // the verbs moved to the front
  v.push_back(std::uint8_t(S::PathVerb::MoveTo));
  q.insert(q.end(), s.first.begin(), s.first.end());
  copy(s.begin + moved, s.end);
  copy(s.begin, s.begin + moved - c.added);
}

}  // namespace

std::array<double, 2> curve_clip_half_extents(const std::array<double, 2>& frame_size) {
  return curve_clip_half_extents(frame_size, 0);
}

std::array<double, 2> curve_clip_half_extents(const std::array<double, 2>& frame_size, double reach) {
  // A frame size the snapshot writes as a finite float32, as f32 decides it; a reach no
  // larger than the largest the writer can emit (a width and a miter limit of float32's
  // largest). So no half extent exceeds about 2^256 (curve_clip.h).
  const bool ok = frame_size[0] > 0 && f32(frame_size[0], frame_size[1]) && frame_size[1] > 0;
  const double w = ok ? frame_size[0] : 8.0 * 16 / 9, h = ok ? frame_size[1] : 8.0;
  constexpr double kFloatMax = std::numeric_limits<float>::max();
  constexpr double kMaxReach = kFloatMax / 2 * kFloatMax;
  if (!(reach > 0)) return {kBoxFrames * w, kBoxFrames * h};  // NaN included
  const double r = std::min(reach, kMaxReach);
  return {std::max(kBoxFrames * w, w + 2 * r), std::max(kBoxFrames * h, h + 2 * r)};
}

curve::Affine narrowed_transform(const Mat4& world) {
  return {float(world[0]), float(world[1]), float(world[4]), float(world[5]), float(world[12]), float(world[13])};
}

std::shared_ptr<const EvaluatedPath> clip_curve(const std::shared_ptr<const EvaluatedPath>& path,
                                                const Bounds& local_bounds, const Mat4& world,
                                                const std::array<double, 2>& half, std::size_t* grown_box_drops,
                                                Bounds* cut_bounds, std::vector<CutSeam>* seams) {
  return clip_curve(path, local_bounds, world, narrowed_transform(world), half, grown_box_drops, cut_bounds, seams);
}

namespace {

Bounds hull(const std::vector<double>& points) {
  Bounds b;
  if (points.empty()) return b;
  b.min = b.max = {points[0], points[1], 0};
  for (std::size_t k = 2; k < points.size(); k += 2)
    for (int j = 0; j < 2; ++j) b.min[j] = std::min(b.min[j], points[k + j]), b.max[j] = std::max(b.max[j], points[k + j]);
  return b;
}

/// A cubic, x and y of its four points.
using Cubic = std::array<double, 8>;
std::array<Cubic, 2> halved(const Cubic& p) {
  std::array<Cubic, 2> out;
  for (int k = 0; k < 2; ++k) {
    const double a = 0.5 * (p[k] + p[2 + k]), b = 0.5 * (p[2 + k] + p[4 + k]), c = 0.5 * (p[4 + k] + p[6 + k]);
    const double d = 0.5 * (a + b), e = 0.5 * (b + c), m = 0.5 * (d + e);
    out[0][k] = p[k], out[0][2 + k] = a, out[0][4 + k] = d, out[0][6 + k] = m;
    out[1][k] = m, out[1][2 + k] = e, out[1][4 + k] = c, out[1][6 + k] = p[6 + k];
  }
  return out;
}

/// Where a cubic lies against the box: its points' outcodes together, whether all are in it (and float32
/// holds them), and whether they span no more than a quarter of the box's half extent on either axis.
struct Lies {
  int beyond = ~0;
  bool in = true, small = true;
  Lies(const Affine& m, const std::array<double, 2>& half, const Cubic& p) {
    double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
    for (int k = 0; k < 8; k += 2) {
      const double x = m.x(p[k], p[k + 1]), y = m.y(p[k], p[k + 1]);
      const int code = outcode(x, y, half);
      beyond &= code;
      in = in && !code && f32(p[k], p[k + 1]);
      lo[0] = std::min(lo[0], x), hi[0] = std::max(hi[0], x), lo[1] = std::min(lo[1], y), hi[1] = std::max(hi[1], y);
      if (!finite(x, y)) beyond = 15;  // nothing of it is drawn, as the snapshot leaves it out
      if (beyond == 15) break;
    }
    small = hi[0] - lo[0] <= half[0] / 4 && hi[1] - lo[1] <= half[1] / 4;
  }
};
constexpr int kHalvings = 64;  // of a cubic: from any that float32 holds to one within the box

/// `path` with its cubics as chords, those that can show within `tolerance` world units of them.
EvaluatedPath in_chords(const EvaluatedPath& path, const Affine& m, const std::array<double, 2>& half, double tolerance) {
  EvaluatedPath out;
  out.complete = path.complete, out.loose = path.loose;
  const auto line = [&](double x, double y) {
    out.verbs.push_back(std::uint8_t(S::PathVerb::LineTo));
    out.points.insert(out.points.end(), {x, y});
  };
  const auto chords = [&](auto&& self, const Cubic& p, int left) -> void {
    const auto turn = [&](int k) {  // the length of the second difference at control point k, in the world
      const double x = p[2 * k - 2] - 2 * p[2 * k] + p[2 * k + 2], y = p[2 * k - 1] - 2 * p[2 * k + 1] + p[2 * k + 3];
      return std::hypot(m.a * x + m.c * y, m.b * x + m.d * y);
    };
    if (Lies(m, half, p).beyond) return line(p[6], p[7]);
    const double steps = std::ceil(std::sqrt(0.75 * std::max(turn(1), turn(2)) / tolerance));
    if (!(steps <= 256) && left > 0) {
      const auto [a, b] = halved(p);
      self(self, a, left - 1);
      return self(self, b, left - 1);
    }
    const int n = steps >= 1 ? int(std::min(steps, 256.0)) : 1;
    for (int i = 1; i < n; ++i) {
      const double t = double(i) / n, u = 1 - t;
      const auto at = [&](int k) { return u * u * u * p[k] + 3 * u * u * t * p[2 + k] + 3 * u * t * t * p[4 + k] + t * t * t * p[6 + k]; };
      line(at(0), at(1));
    }
    line(p[6], p[7]);
  };
  const double* q = path.points.data();
  for (std::uint8_t v : path.verbs) {
    if (v == std::uint8_t(S::PathVerb::CubicTo)) {
      Cubic p;
      std::copy_n(q - 2, 8, p.begin());
      chords(chords, p, kHalvings);
      q += 6;
    } else {
      out.verbs.push_back(v);
      out.points.insert(out.points.end(), q, q + 2);
      q += 2;
    }
  }
  return out;
}

/// clip_curve of a path with cubics that is not wholly in the box, each cut as view_cut cuts one: a piece
/// in the box is kept, one beyond an edge ends the run, and any other is halved until it spans no more
/// than a quarter of the box's half extent: then it is over the frame's reach, and cut as its chord. A
/// path the stroker may close, whose seam is the closure's business (curve_clip.h), is drawn in chords
/// first; but none whose ends both lie beyond one edge (a plot's branch from pole to pole), where the line
/// that closes it shows nothing.
std::shared_ptr<const EvaluatedPath> clip_cubics(const std::shared_ptr<const EvaluatedPath>& path, const Mat4& world,
                                                 const curve::Affine& to_scene, const std::array<double, 2>& half,
                                                 std::size_t* grown_box_drops, Bounds* cut_bounds,
                                                 std::vector<CutSeam>* seams, double reach) {
  const Affine m(world);
  const auto &verbs = path->verbs;
  const auto &pts = path->points;
  const auto code = [&](std::size_t at) { return outcode(m.x(pts[at], pts[at + 1]), m.y(pts[at], pts[at + 1]), half); };
  bool closes = false;
  for (std::size_t i = 0, at = 0, first = 0; i < verbs.size(); ++i) {  // `at`: the point verb i ends at
    if (i) at += verbs[i] == std::uint8_t(S::PathVerb::CubicTo) ? 6 : 2;
    if (verbs[i] == std::uint8_t(S::PathVerb::MoveTo)) first = at;
    else if (i + 1 == verbs.size() || verbs[i + 1] == std::uint8_t(S::PathVerb::MoveTo))
      closes |= !(code(first) & code(at)) && may_close(to_scene, pts[first], pts[first + 1], pts[at], pts[at + 1], reach);
  }
  if (closes) {
    const auto lines = std::make_shared<const EvaluatedPath>(in_chords(*path, m, half, half[1] / kBoxFrames * 0x1p-17));
    return clip_curve(lines, hull(lines->points), world, to_scene, half, grown_box_drops, cut_bounds, seams);
  }
  auto out = std::make_shared<EvaluatedPath>();
  out->complete = path->complete, out->loose = path->loose;
  bool pen = false;
  const auto put = [&](S::PathVerb verb, std::initializer_list<double> xy) {
    out->verbs.push_back(std::uint8_t(verb));
    out->points.insert(out->points.end(), xy);
  };
  const auto line = [&](const double* a, const double* b) {
    const auto c = cut_line(m, half, a[0], a[1], b[0], b[1], grown_box_drops);
    if (c && (!pen || c->cut0)) put(S::PathVerb::MoveTo, {c->p0[0], c->p0[1]});
    if (c) put(S::PathVerb::LineTo, {c->p1[0], c->p1[1]});
    pen = c && !c->cut1;
  };
  const auto cubic = [&](auto&& self, const Cubic& p, int left) -> void {
    const Lies lies(m, half, p);
    if (lies.beyond) {
      pen = false;
    } else if (lies.in) {
      if (!pen) put(S::PathVerb::MoveTo, {p[0], p[1]});
      put(S::PathVerb::CubicTo, {p[2], p[3], p[4], p[5], p[6], p[7]});
      pen = true;
    } else if (lies.small || left == 0) {
      line(&p[0], &p[6]);
    } else {
      const auto [a, b] = halved(p);
      self(self, a, left - 1);
      self(self, b, left - 1);
    }
  };
  const double* q = pts.data();
  for (std::size_t i = 0; i < verbs.size(); ++i) {
    if (verbs[i] == std::uint8_t(S::PathVerb::MoveTo)) {
      pen = false;
      const bool alone = i + 1 == verbs.size() || verbs[i + 1] == std::uint8_t(S::PathVerb::MoveTo);
      if (alone && f32(q[0], q[1]) && inside(m.x(q[0], q[1]), m.y(q[0], q[1]), half)) put(S::PathVerb::MoveTo, {q[0], q[1]});
      q += 2;
    } else if (verbs[i] == std::uint8_t(S::PathVerb::CubicTo)) {
      Cubic p;
      std::copy_n(q - 2, 8, p.begin());
      cubic(cubic, p, kHalvings);
      q += 6;
    } else {
      line(q - 2, q);
      q += 2;
    }
  }
  if (cut_bounds) *cut_bounds = hull(out->points);
  return out;
}

}  // namespace

std::shared_ptr<const EvaluatedPath> clip_curve(const std::shared_ptr<const EvaluatedPath>& path,
                                                const Bounds& local_bounds, const Mat4& world,
                                                const curve::Affine& to_scene, const std::array<double, 2>& half,
                                                std::size_t* grown_box_drops, Bounds* cut_bounds,
                                                std::vector<CutSeam>* seams) {
  if (cut_bounds) *cut_bounds = local_bounds;  // until a cut is made
  if (seams) seams->clear();
  if (!path || !path->drawable() || local_bounds.empty()) return path;
  const Affine m(world);
  // Wholly inside, in constant time (a static plot in view, every frame): an affine map
  // takes the box of the points into the parallelogram of its corners' images, which
  // holds every image.
  // Its points float32 holds, as the snapshot narrows them.
  bool all_in = f32(local_bounds.min[0], local_bounds.min[1]) && f32(local_bounds.max[0], local_bounds.max[1]);
  for (double x : {local_bounds.min[0], local_bounds.max[0]})
    for (double y : {local_bounds.min[1], local_bounds.max[1]}) all_in = all_in && inside(m.x(x, y), m.y(x, y), half);
  if (all_in) return path;
  bool curved = false;
  for (std::uint8_t v : path->verbs) {  // open paths of lines and cubics: anything else passes as it is
    if (v == std::uint8_t(S::PathVerb::CubicTo)) curved = true;
    else if (v != std::uint8_t(S::PathVerb::MoveTo) && v != std::uint8_t(S::PathVerb::LineTo)) return path;
  }
  // The gate's reach (may_close): where a re-based draw's anchor can lie, within the input's
  // bounds; 0 where no seam is asked for, so the gate passes only what the plain draw can close.
  const double reach =
      seams ? std::max({std::abs(local_bounds.min[0]), std::abs(local_bounds.min[1]), std::abs(local_bounds.max[0]),
                        std::abs(local_bounds.max[1])})
            : 0.0;
  if (curved) return clip_cubics(path, world, to_scene, half, grown_box_drops, cut_bounds, seams, reach);

  auto out = std::make_shared<EvaluatedPath>();
  out->complete = path->complete, out->loose = path->loose;
  const auto& pts = path->points;
  bool pen = false;  // the last point written ends the run being drawn
  // The cut's bounds, in the order its points are written, as a pass over the cut would take them
  // (std::min and std::max: minsd and maxsd, which keep the first on a tie as the pass does). put is
  // inlined: left to the compiler, the accumulation outlined it, a call a point.
  constexpr double kInf = std::numeric_limits<double>::infinity();
  double lo_x = kInf, lo_y = kInf, hi_x = -kInf, hi_y = -kInf;
  auto put = [&](S::PathVerb verb, double x, double y) __attribute__((always_inline)) {
    out->verbs.push_back(std::uint8_t(verb));
    out->points.push_back(x);
    out->points.push_back(y);
    lo_x = std::min(lo_x, x);
    lo_y = std::min(lo_y, y);
    hi_x = std::max(hi_x, x);
    hi_y = std::max(hi_y, y);
  };
  // Each point's outcode, taken once and carried to the segment it starts. A segment wholly beyond
  // one edge, or wholly in a finite box, is decided here as cut_line decides it (an outcode of 0
  // in a finite box is a finite image in it, so neither end is far or extreme); any other segment
  // is passed to cut_line, so the loop's common case is no call.
  const int box_bit = finite(half[0], half[1]) ? 0 : 16;  // folded into the outcodes' test: one branch
  // One segment of the subpath being written, decided alone: a segment not drawn ends the run, and
  // the next starts after it. `first`: the subpath's first segment. A segment dropped or cut marks
  // the subpath cut.
  // The closure (curve_clip.h): the subpath being written starts at input point `sub` (its outcode
  // `code_first`) and at output verb `sub_out`; its last run starts at output verb `last_run`;
  // `runs` it has; `from_first`, its first run starts at its first point as given; `cut`, a segment
  // of it was dropped or cut, so it is not written as it is.
  std::size_t sub = 0, sub_out = 0, last_run = 0, runs = 0;
  bool from_first = false, cut = false, rebound = false;
  int code_first = 0;
  // How a segment is drawn, decided alone: its piece in the box, or none.
  auto decide = [&](double x0, double y0, int code0, double x1, double y1, int code1,
                    std::size_t* drops) __attribute__((always_inline)) {
    std::optional<LineCut> c;  // none for a segment beyond one edge (code0 & code1)
    if (!(code0 | code1 | box_bit)) {
      if (finite(x0, y0) && finite(x1, y1) && finite(x1 - x0, y1 - y0) && f32(x0, y0) && f32(x1, y1))
        c = LineCut{{x0, y0}, {x1, y1}, false, false};
    } else if (!(code0 & code1)) {
      c = cut_line(m, half, x0, y0, x1, y1, drops);
    }
    return c;
  };
  auto segment = [&](double x0, double y0, int code0, double x1, double y1, int code1,
                     bool first) __attribute__((always_inline)) {
    const std::optional<LineCut> c = decide(x0, y0, code0, x1, y1, code1, grown_box_drops);
    if (!c) {
      pen = false;
      cut = true;
      return;
    }
    const auto& [p0, p1, c0, c1] = *c;
    cut = cut || c0 || c1;
    if (!pen || c0) {
      if (!runs) from_first = first && !c0;
      last_run = out->verbs.size();
      ++runs;
      put(S::PathVerb::MoveTo, p0[0], p0[1]);
    }
    put(S::PathVerb::LineTo, p1[0], p1[1]);
    pen = !c1;
  };
  // When a subpath that draws ends (before input point `end`, its last point's outcode `code_last`):
  // one the clip cut that passes the closure's gate and whose narrowing keeps it whole is a seam
  // (curve_clip.h CutSeam). Where the stroker closes the uncut draw's, its closed form is written:
  // its closing edge, from its last point to its first, cut as an authored segment is (none where
  // the two are the same doubles: it has no length); then, where its last run ends at its first
  // point as given and its first run starts there, the last run is moved before the first and
  // joined to it: one run, the seam inside it, written once (the last run's last point is the
  // first point's own doubles).
  auto end_subpath = [&](std::size_t end, int code_last) {
    if (!cut || end - sub < 2) return;
    const double fx = pts[2 * sub], fy = pts[2 * sub + 1], lx = pts[2 * end - 2], ly = pts[2 * end - 1];
    if (!may_close(to_scene, fx, fy, lx, ly, reach)) return;
    // Written as it is (an end its image's rounding put outside, cut to itself): it reaches the
    // stroker as it is, which decides its closure (curve_clip.h: a subpath the clip does not cut).
    const std::size_t written = out->verbs.size() - sub_out;
    if (runs == 1 && written == end - sub &&
        std::memcmp(&out->points[2 * sub_out], &pts[2 * sub], 2 * written * sizeof(double)) == 0)
      return;
    const std::optional<bool> closes = uncut_closes(*path, sub, end, to_scene);
    if (!closes || (!*closes && !seams)) return;
    CutSeam r;
    r.begin = std::uint32_t(sub_out);
    r.first = {fx, fy};
    r.last = {lx, ly};
    r.joined = *closes;
    r.open_verbs = std::uint32_t(out->verbs.size() - sub_out);
    r.open_last_run = std::uint32_t(last_run - sub_out);
    r.open_runs = std::uint32_t(runs);
    r.from_first = runs && from_first;
    r.pen = pen;
    r.closing_tried = std::memcmp(&pts[2 * sub], &pts[2 * end - 2], 2 * sizeof(double)) != 0;
    std::size_t closing_drops = 0;  // the closing piece's, counted where it is written
    if (r.closing_tried)
      if (const auto c = decide(lx, ly, code_last, fx, fy, code_first, grown_box_drops ? &closing_drops : nullptr)) {
        r.has_closing = true;
        r.closing_move = !pen || c->cut0;
        r.closing_cut1 = c->cut1;
        r.closing0 = c->p0;
        r.closing1 = c->p1;
      }
    // The run the closed form ends with, where the closing makes it (SeamClosing::run_tested): its
    // start (the closing piece's, where that starts a run, else the open form's last run's) and its
    // end (the first run's, where it is joined to it, else the closing piece's). Where the stroker
    // closes it, it would draw a chord between its ends: unless that chord stays off the frame as
    // the plain draw places it (chord_stays_off: beyond three quarters of the box, which is the
    // frame's half plus the reach plus a quarter frame or more, curve_clip_half_extents), the
    // subpath is written open.
    const SeamClosing sc = seam_closing(r);
    if (sc.run_tested()) {
      const auto at = [&](std::size_t k) { return std::array<double, 2>{out->points[2 * k], out->points[2 * k + 1]}; };
      r.closed_run0 = sc.last_run == r.open_verbs ? r.closing0 : at(sub_out + r.open_last_run);
      if (sc.welded) {
        std::size_t k = sub_out + 1, open_end = sub_out + r.open_verbs;
        while (k < open_end && out->verbs[k] != std::uint8_t(S::PathVerb::MoveTo)) ++k;
        r.closed_run1 = at(k - 1);
      } else {
        r.closed_run1 = r.closing1;
      }
      r.closed_run_tested = !chord_stays_off(narrowed_transform(world), r.closed_run0, r.closed_run1, {0, 0},
                                             {0.75 * half[0], 0.75 * half[1]});
      if (r.joined && r.closed_run_tested && ends_close(r.closed_run0, r.closed_run1, to_scene, {0, 0}))
        r.joined = false;
    }
    if (r.joined && grown_box_drops) *grown_box_drops += closing_drops;
    if (r.joined) {
      close_seam(out->verbs, out->points, sub_out, r);
      rebound = true;
    }
    r.end = std::uint32_t(out->verbs.size());
    if (seams) seams->push_back(r);
  };
  int code = 0;
  for (std::size_t i = 0; i < path->verbs.size(); ++i) {
    const double x1 = pts[2 * i], y1 = pts[2 * i + 1];
    const int code0 = code;
    code = outcode(m.x(x1, y1), m.y(x1, y1), half);
    if (path->verbs[i] != std::uint8_t(S::PathVerb::LineTo) || i == 0) {
      if (i) end_subpath(i, code0);
      sub = i, sub_out = out->verbs.size(), runs = 0, from_first = false, cut = false, code_first = code;
      // A run's first point: kept alone only where it stays alone and inside.
      pen = false;
      const bool alone = i + 1 == path->verbs.size() || path->verbs[i + 1] != std::uint8_t(S::PathVerb::LineTo);
      if (alone && !code && f32(x1, y1)) put(S::PathVerb::MoveTo, x1, y1);
      continue;
    }
    segment(pts[2 * i - 2], pts[2 * i - 1], code0, x1, y1, code, i == sub + 1);
  }
  end_subpath(path->verbs.size(), code);
  if (rebound) {  // a closed form written past put(): the bounds again, as a pass over what is returned takes them
    lo_x = lo_y = kInf, hi_x = hi_y = -kInf;
    for (std::size_t k = 0; k < out->points.size(); k += 2) {
      lo_x = std::min(lo_x, out->points[k]);
      lo_y = std::min(lo_y, out->points[k + 1]);
      hi_x = std::max(hi_x, out->points[k]);
      hi_y = std::max(hi_y, out->points[k + 1]);
    }
  }
  if (cut_bounds) {
    *cut_bounds = Bounds{};
    if (!out->points.empty()) {
      cut_bounds->min = {lo_x, lo_y, 0};
      cut_bounds->max = {hi_x, hi_y, 0};
    }
  }
  return out;
}

EvaluatedPath recut_seams(const EvaluatedPath& cut, std::span<const CutSeam> seams, const std::vector<bool>& close) {
  EvaluatedPath out;
  out.complete = cut.complete;
  out.verbs.reserve(cut.verbs.size() + 2 * seams.size());
  out.points.reserve(cut.points.size() + 4 * seams.size());
  std::size_t at = 0;  // the cut's next verb to copy
  auto copy = [&](std::size_t to) {
    out.verbs.insert(out.verbs.end(), cut.verbs.begin() + std::ptrdiff_t(at), cut.verbs.begin() + std::ptrdiff_t(to));
    out.points.insert(out.points.end(), cut.points.begin() + std::ptrdiff_t(2 * at),
                      cut.points.begin() + std::ptrdiff_t(2 * to));
    at = to;
  };
  for (std::size_t k = 0; k < seams.size(); ++k) {
    const CutSeam& s = seams[k];
    if (close[k] == s.joined) continue;
    copy(s.begin);
    if (s.joined) {
      open_seam(cut, s, out.verbs, out.points);
    } else {
      const std::size_t begin = out.verbs.size();
      copy(s.end);
      close_seam(out.verbs, out.points, begin, s);
    }
    at = s.end;
  }
  copy(cut.verbs.size());
  return out;
}

bool rebased_seam_closes(const CutSeam& s, const curve::Affine& scene_map, const std::array<double, 2>& q0) {
  return ends_close(s.first, s.last, scene_map, q0);
}

bool rebased_seam_shows_chord(const EvaluatedPath& cut, const CutSeam& s, const Mat4& world,
                              const std::array<double, 2>& box, const std::array<double, 2>& beyond,
                              const curve::Affine& scene_map, const std::array<double, 2>& q0) {
  const SeamClosing c = seam_closing(s);
  if (!c.run_tested()) return false;
  // The seam's closed form, from its form as written; then its tested run: the joined run, which
  // the weld moves to the front, else the last run with the closing piece after it.
  const auto b = std::ptrdiff_t(s.begin), e = std::ptrdiff_t(s.end);
  std::vector<std::uint8_t> v(cut.verbs.begin() + b, cut.verbs.begin() + e);
  std::vector<double> q(cut.points.begin() + 2 * b, cut.points.begin() + 2 * e);
  if (!s.joined) close_seam(v, q, 0, s);
  std::size_t from = c.welded ? 0 : c.last_run, to = v.size();
  if (c.welded)
    for (to = 1; to < v.size() && v[to] != std::uint8_t(S::PathVerb::MoveTo);) ++to;
  EvaluatedPath run;
  run.verbs.assign(v.begin() + std::ptrdiff_t(from), v.begin() + std::ptrdiff_t(to));
  run.points.assign(q.begin() + std::ptrdiff_t(2 * from), q.begin() + std::ptrdiff_t(2 * to));
  // The view cut decides each segment alone and each subpath apart, so what it leaves of this run is
  // what it leaves of it within the closed form; the stroker tests each run it leaves by its ends.
  const EvaluatedPath left = view_cut(run, world, box, ViewCut::Stroke);
  const std::array<double, 6> t = rebased_affine(affine2(world), q0);  // the transform the writer writes
  const curve::Affine transform{float(t[0]), float(t[1]), float(t[2]), float(t[3]), float(t[4]), float(t[5])};
  const auto at = [&](std::size_t k) { return std::array<double, 2>{left.points[2 * k], left.points[2 * k + 1]}; };
  for (std::size_t k = 1, start = 0; k <= left.verbs.size(); ++k) {
    if (k < left.verbs.size() && left.verbs[k] != std::uint8_t(S::PathVerb::MoveTo)) continue;
    if (k - start >= 3 && ends_close(at(start), at(k - 1), scene_map, q0) &&
        !chord_stays_off(transform, at(start), at(k - 1), q0, beyond))
      return true;
    start = k;
  }
  return false;
}

static_assert(sizeof(CutSeam) == 128, "same_seams compares every field of CutSeam: add a new one there");
bool same_seams(std::span<const CutSeam> a, std::span<const CutSeam> b) {
  if (a.size() != b.size()) return false;
  const auto bits = [](const std::array<double, 2>& x, const std::array<double, 2>& y) {
    return std::memcmp(x.data(), y.data(), sizeof x) == 0;  // two doubles, no padding
  };
  for (std::size_t k = 0; k < a.size(); ++k) {
    const CutSeam &x = a[k], &y = b[k];
    if (x.begin != y.begin || x.end != y.end || !bits(x.first, y.first) || !bits(x.last, y.last) ||
        x.joined != y.joined || x.open_verbs != y.open_verbs || x.open_last_run != y.open_last_run ||
        x.open_runs != y.open_runs || x.from_first != y.from_first || x.pen != y.pen ||
        x.closing_tried != y.closing_tried || x.has_closing != y.has_closing || x.closing_move != y.closing_move ||
        x.closing_cut1 != y.closing_cut1 || x.closed_run_tested != y.closed_run_tested ||
        !bits(x.closing0, y.closing0) || !bits(x.closing1, y.closing1) ||
        !bits(x.closed_run0, y.closed_run0) || !bits(x.closed_run1, y.closed_run1))
      return false;
  }
  return true;
}

namespace {

using Pt = std::array<double, 2>;

/// One segment of a subpath: its verb (LineTo, QuadTo, CubicTo) and its points, the start first.
struct Seg {
  S::PathVerb verb = S::PathVerb::LineTo;
  std::array<Pt, 4> p{};
  std::size_t n = 2;  // points held, the start included
  bool closing = false;  // the line a Close draws back to the subpath's start
};
struct Subpath {
  Pt start{};
  std::vector<Seg> segs;
  bool closed = false;
};

std::vector<Subpath> subpaths(const EvaluatedPath& path) {
  std::vector<Subpath> out;
  std::size_t at = 0;
  std::optional<Pt> pen;
  for (std::uint8_t v : path.verbs) {
    const auto verb = S::PathVerb(v);
    const std::size_t count = verb == S::PathVerb::Close     ? 0
                              : verb == S::PathVerb::QuadTo  ? 2
                              : verb == S::PathVerb::CubicTo ? 3
                                                             : 1;
    if (2 * (at + count) > path.points.size()) break;  // a malformed tail draws nothing
    auto point = [&](std::size_t k) { return Pt{path.points[2 * (at + k)], path.points[2 * (at + k) + 1]}; };
    if (verb == S::PathVerb::MoveTo) {
      out.push_back({point(0), {}, false});
      pen = point(0);
    } else if (verb == S::PathVerb::Close) {
      if (!out.empty() && !out.back().closed) {
        out.back().closed = true;
        pen = out.back().start;
      }
    } else if (pen) {
      if (out.empty() || out.back().closed) out.push_back({*pen, {}, false});  // drawing on after a Close
      Seg sg;
      sg.verb = verb;
      sg.n = count + 1;
      sg.p[0] = *pen;
      for (std::size_t k = 0; k < count; ++k) sg.p[k + 1] = point(k);
      out.back().segs.push_back(sg);
      pen = sg.p[count];
    }
    at += count;
  }
  for (Subpath& sp : out)  // a closed subpath's closing line, where its last point is not its start
    if (sp.closed && !sp.segs.empty() && sp.segs.back().p[sp.segs.back().n - 1] != sp.start) {
      Seg sg;
      sg.p[0] = sp.segs.back().p[sp.segs.back().n - 1];
      sg.p[1] = sp.start;
      sg.closing = true;
      sp.segs.push_back(sg);
    }
  return out;
}

/// The midpoint, without overflow.
Pt mid(const Pt& a, const Pt& b) { return {a[0] / 2 + b[0] / 2, a[1] / 2 + b[1] / 2}; }

/// De Casteljau at 1/2.
std::pair<Seg, Seg> halve(const Seg& s) {
  Seg l = s, r = s;
  l.closing = r.closing = false;
  if (s.n == 3) {
    const Pt a = mid(s.p[0], s.p[1]), b = mid(s.p[1], s.p[2]), c = mid(a, b);
    l.p = {s.p[0], a, c, {}};
    r.p = {c, b, s.p[2], {}};
  } else {
    const Pt a = mid(s.p[0], s.p[1]), b = mid(s.p[1], s.p[2]), c = mid(s.p[2], s.p[3]);
    const Pt d = mid(a, b), e = mid(b, c), f = mid(d, e);
    l.p = {s.p[0], a, d, f};
    r.p = {f, e, c, s.p[3]};
  }
  return {l, r};
}

enum class Kept { Beyond, Inside, Small, Split, NotFinite };

/// Where a curve piece lies, by its control points' images: wholly beyond one edge, wholly in
/// the box, spanning no more than a quarter of the half extents on each axis, or none of these.
/// An image that is not finite is decided first, so a NaN steers nothing.
Kept place(const Affine& m, const std::array<double, 2>& half, const Seg& s) {
  int all = ~0, any = 0;
  double x0 = 0, x1 = 0, y0 = 0, y1 = 0;
  for (std::size_t k = 0; k < s.n; ++k) {
    const double x = m.x(s.p[k][0], s.p[k][1]), y = m.y(s.p[k][0], s.p[k][1]);
    if (!finite(s.p[k][0], s.p[k][1]) || !finite(x, y)) return Kept::NotFinite;
    const int c = outcode(x, y, half);
    all &= c;
    any |= c;
    if (k == 0) x0 = x1 = x, y0 = y1 = y;
    x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
  }
  if (all) return Kept::Beyond;
  if (!any) return Kept::Inside;
  if (x1 - x0 <= half[0] / 4 && y1 - y0 <= half[1] / 4) return Kept::Small;
  return Kept::Split;
}

/// A curve segment's pieces in order, each with how it lies; a piece at the depth or the budget
/// comes back as Split, which the caller writes as its chord.
template <class F>
void pieces(const Affine& m, const std::array<double, 2>& half, const Seg& s, ViewCutStats* stats, F&& visit) {
  std::vector<std::pair<Seg, int>> stack{{s, 0}};
  std::size_t visited = 0;
  std::vector<std::size_t> at_depth;  // for the stats only
  while (!stack.empty()) {
    auto [sg, depth] = stack.back();
    stack.pop_back();
    ++visited;
    if (stats) {
      if (at_depth.size() <= std::size_t(depth)) at_depth.resize(std::size_t(depth) + 1, 0);
      ++at_depth[std::size_t(depth)];
    }
    Kept k = place(m, half, sg);
    if (k == Kept::Split && depth < kViewCutDepth && visited + stack.size() + 2 <= kViewCutPieces) {
      auto [l, r] = halve(sg);
      stack.push_back({r, depth + 1});
      stack.push_back({l, depth + 1});
      continue;
    }
    visit(sg, k);
  }
  if (stats) {
    stats->pieces += visited;
    stats->most = std::max(stats->most, visited);
    for (std::size_t n : at_depth) stats->widest = std::max(stats->widest, n);
    stats->deepest = std::max(stats->deepest, int(at_depth.size()) - 1);
  }
}

struct Out {
  EvaluatedPath& path;
  void move(const Pt& p) { put(S::PathVerb::MoveTo, {p}); }
  void put(S::PathVerb v, std::initializer_list<Pt> pts) {
    path.verbs.push_back(std::uint8_t(v));
    for (const Pt& p : pts) path.points.insert(path.points.end(), {p[0], p[1]});
  }
  void seg(const Seg& s) {
    if (s.n == 2) put(S::PathVerb::LineTo, {s.p[1]});
    if (s.n == 3) put(S::PathVerb::QuadTo, {s.p[1], s.p[2]});
    if (s.n == 4) put(S::PathVerb::CubicTo, {s.p[1], s.p[2], s.p[3]});
  }
};

/// A stroke's subpath: runs of the segments' parts in the box, welded across a closed subpath's start.
void stroke(const Affine& m, const std::array<double, 2>& half, const Subpath& sp, Out& out, ViewCutStats* stats) {
  if (sp.segs.empty()) {  // a lone point: kept where it lies in the box
    if (finite(sp.start[0], sp.start[1]) && inside(m.x(sp.start[0], sp.start[1]), m.y(sp.start[0], sp.start[1]), half))
      out.move(sp.start);
    return;
  }
  struct Run {
    Pt start;
    std::vector<Seg> segs;
  };
  std::vector<Run> runs;
  bool open = false;          // the last run takes the next part that starts where it ends
  bool broken = false;        // something of the subpath was cut or left out
  bool first_at_start = false;  // the first run starts at the subpath's start
  auto extend = [&](const Seg& s, bool cut_start) {
    if (!open || cut_start) {
      if (open) broken = true;
      if (runs.empty() && !cut_start && s.p[0] == sp.start) first_at_start = true;
      runs.push_back({s.p[0], {}});
    }
    runs.back().segs.push_back(s);
    open = true;
  };
  auto line = [&](const Pt& a, const Pt& b, bool closing) {
    const auto c = cut_line(m, half, a[0], a[1], b[0], b[1], nullptr);
    if (!c) {
      broken = true;
      open = false;
      return;
    }
    Seg s;
    s.p[0] = c->p0;
    s.p[1] = c->p1;
    s.closing = closing && !c->cut0 && !c->cut1;
    if (c->cut0 || c->cut1) broken = true;
    extend(s, c->cut0);
    if (c->cut1) open = false;
  };
  for (const Seg& sg : sp.segs) {
    if (sg.n == 2) {
      line(sg.p[0], sg.p[1], sg.closing);
      continue;
    }
    pieces(m, half, sg, stats, [&](const Seg& pc, Kept k) {
      switch (k) {
        case Kept::Inside:
        case Kept::Small: extend(pc, false); break;
        case Kept::Split: line(pc.p[0], pc.p[pc.n - 1], false); break;  // at the depth or the budget: its chord
        case Kept::Beyond:
        case Kept::NotFinite:
          broken = true;
          open = false;
          break;
      }
    });
  }
  if (sp.closed && !broken && runs.size() == 1) {  // nothing cut: the subpath as it was, its Close kept
    out.move(sp.start);
    for (const Seg& s : runs.front().segs)
      if (!s.closing) out.seg(s);
    out.put(S::PathVerb::Close, {});
    return;
  }
  // A closed subpath's last run, open at its end (the closing line's end, the start), takes the
  // first run, which starts there: the start keeps its join.
  if (sp.closed && open && first_at_start && runs.size() > 1) {
    Run& last = runs.back();
    last.segs.insert(last.segs.end(), runs.front().segs.begin(), runs.front().segs.end());
    runs.erase(runs.begin());
  }
  for (const Run& r : runs) {
    out.move(r.start);
    for (const Seg& s : r.segs) out.seg(s);
  }
}

/// A fill's subpath: closed, its curves split (a piece beyond an edge or small across one becomes
/// its chord), then Sutherland-Hodgman against the box's four half-planes.
void fill(const Affine& m, const std::array<double, 2>& half, const Subpath& sp, Out& out, ViewCutStats* stats,
          std::size_t* refused) {
  {  // wholly in the box: the subpath as it was, closed
    bool all_in = finite(sp.start[0], sp.start[1]) && inside(m.x(sp.start[0], sp.start[1]), m.y(sp.start[0], sp.start[1]), half);
    for (const Seg& sg : sp.segs)
      for (std::size_t k = 1; all_in && k < sg.n; ++k)
        all_in = finite(sg.p[k][0], sg.p[k][1]) && inside(m.x(sg.p[k][0], sg.p[k][1]), m.y(sg.p[k][0], sg.p[k][1]), half);
    if (all_in) {
      if (sp.segs.empty()) return;
      out.move(sp.start);
      for (const Seg& sg : sp.segs)
        if (!sg.closing) out.seg(sg);
      out.put(S::PathVerb::Close, {});
      return;
    }
  }
  // The ring: edges in order, each ending at its last point; the start is the last edge's end.
  std::vector<Seg> ring;
  bool ok = finite(sp.start[0], sp.start[1]) && finite(m.x(sp.start[0], sp.start[1]), m.y(sp.start[0], sp.start[1]));
  auto chord = [&](const Seg& s) {
    Seg c;
    c.p[0] = s.p[0];
    c.p[1] = s.p[s.n - 1];
    return c;
  };
  for (const Seg& sg : sp.segs) {
    for (std::size_t k = 0; k < sg.n; ++k)
      ok = ok && finite(sg.p[k][0], sg.p[k][1]) && finite(m.x(sg.p[k][0], sg.p[k][1]), m.y(sg.p[k][0], sg.p[k][1]));
    if (!ok) break;
    if (sg.n == 2) {
      ring.push_back(sg);
      continue;
    }
    pieces(m, half, sg, stats, [&](const Seg& pc, Kept k) {
      if (k == Kept::NotFinite) ok = false;
      ring.push_back(k == Kept::Inside ? pc : chord(pc));
    });
  }
  if (!ok || ring.empty()) return;  // a subpath with a point or image that is not finite is left out whole
  {
    const Pt last = ring.back().p[ring.back().n - 1];
    if (last != sp.start) {  // the implied closing edge
      Seg c;
      c.p[0] = last;
      c.p[1] = sp.start;
      ring.push_back(c);
    }
  }
  for (int side = 0; side < 4 && !ring.empty(); ++side) {
    const int axis = side / 2;
    const double lim = side % 2 ? half[std::size_t(axis)] : -half[std::size_t(axis)];
    auto img = [&](const Pt& p) { return axis == 0 ? m.x(p[0], p[1]) : m.y(p[0], p[1]); };
    auto in = [&](const Pt& p) { return side % 2 ? img(p) <= lim : img(p) >= lim; };
    // The edge's crossing, as clip_curve places a cut (span_in_box, at): solved once in
    // double-double from the end nearer the edge. Both ends far, or either extreme, and the
    // crossing is not held to the bound: the subpath is left out (curve_clip.h).
    auto cross = [&](const Pt& a, const Pt& b) {
      if ((far(m.x(a[0], a[1]), m.y(a[0], a[1]), half) && far(m.x(b[0], b[1]), m.y(b[0], b[1]), half)) ||
          extreme(m.x(a[0], a[1]), m.y(a[0], a[1]), half) || extreme(m.x(b[0], b[1]), m.y(b[0], b[1]), half)) {
        ok = false;
        return a;
      }
      const DD ia = image(m, axis, a[0], a[1]), ib = image(m, axis, b[0], b[1]), d = sub(ib, ia);
      if (d.hi == 0) return a;
      const DD na = sub({lim, 0}, ia), nb = sub({lim, 0}, ib);
      return at(a, b, std::abs(na.hi) <= std::abs(nb.hi) ? Param{false, div(na, d)} : Param{true, div(nb, {-d.hi, -d.lo})});
    };
    std::vector<Seg> next;
    Pt prev = ring.back().p[ring.back().n - 1];
    auto to = [&](const Pt& from, const Pt& p) {
      Seg s;
      s.p[0] = from;
      s.p[1] = p;
      next.push_back(s);
    };
    for (const Seg& e : ring) {
      const Pt cur = e.p[e.n - 1];
      const bool a = in(prev), b = in(cur);
      if (e.n > 2) {  // a curve kept wholly in the box: in every half-plane
        next.push_back(e);
      } else if (a && b) {
        to(prev, cur);
      } else if (a) {
        to(prev, cross(prev, cur));
      } else if (b) {
        const Pt c = cross(prev, cur);
        to(next.empty() ? c : next.back().p[next.back().n - 1], c);
        to(c, cur);
      }
      prev = cur;
    }
    ring = std::move(next);
  }
  // A crossing the cut does not place, or a point it would write beyond the grown box: the subpath
  // is refused (the writer then keeps the whole draw plain); so is a far subpath outside the box
  // whose ring meets such a crossing before it empties (x is clipped before y).
  if (!ok) {
    if (refused) ++*refused;
    return;
  }
  if (ring.empty()) return;
  for (const Seg& e : ring)
    for (std::size_t k = 1; k < e.n; ++k)
      if (!within_grown(m, e.p[k], half)) {
        if (refused) ++*refused;
        return;
      }
  out.move(ring.back().p[ring.back().n - 1]);
  for (const Seg& e : ring) out.seg(e);
  out.put(S::PathVerb::Close, {});
}

}  // namespace

EvaluatedPath view_cut(const EvaluatedPath& path, const Mat4& world, const std::array<double, 2>& half, ViewCut what,
                       ViewCutStats* stats, std::size_t* refused) {
  EvaluatedPath result;
  if (!path.drawable()) return result;  // never made drawable here
  const Affine m(world);
  Out out{result};
  for (const Subpath& sp : subpaths(path)) {
    if (what == ViewCut::Stroke)
      stroke(m, half, sp, out, stats);
    else
      fill(m, half, sp, out, stats, refused);
  }
  return result;
}

}  // namespace palladion::eval
