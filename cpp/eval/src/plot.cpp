#include "palladion/eval/plot.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

#include "expr_line.h"
#include "polyline.h"

namespace palladion::eval {

namespace {

/// At the end of the search's budget, this many ranges in a row that hold a discontinuity are one
/// break: a discontinuity at the end two ranges share marks them both.
constexpr std::size_t kBreakCells = 2;

struct Mark {
  bool undefined = false, marked = false;
};
/// plot_breaks, its interval evaluation given: `look(ranges, marks)` sets the marks of each range.
PlotBreaks break_search(double t0, double t1, const PlotBreakOptions& options, auto&& look) {
  PlotBreaks out;
  const double resolution = options.resolution > 0 ? options.resolution : (t1 - t0) * 0x1p-32;
  std::size_t left = options.budget;
  std::vector<PlotPiece> level{{t0, t1}}, next, kept, cells;
  std::vector<Mark> marks;
  // Level by level, so that where the budget ends, it ends everywhere at one width. The ranges it
  // leaves are looked at once more, which most of them need no more than.
  for (bool last = false; !level.empty() && !last; std::swap(level, next)) {
    last = level.size() > left;
    if (last && options.budget == 0) {
      out.truncated = true;
      return out;
    }
    left -= std::min(left, level.size());
    marks.assign(level.size(), {});
    look(std::span<const PlotPiece>(level), std::span<Mark>(marks));
    next.clear();
    for (std::size_t i = 0; i < level.size(); ++i) {
      const PlotPiece& r = level[i];
      if (marks[i].undefined) continue;
      if (!marks[i].marked) {
        kept.push_back(r);
        continue;
      }
      if (r.t1 - r.t0 <= resolution) continue;  // a break
      const double mid = r.t0 + (r.t1 - r.t0) * 0.5;
      if (!(r.t0 < mid && mid < r.t1)) continue;  // no double between: a break at this width
      if (last) {
        cells.push_back(r);
        continue;
      }
      next.push_back({r.t0, mid});
      next.push_back({mid, r.t1});
    }
  }
  // Ranges in a row with a discontinuity in every one: more of them than are told apart.
  out.truncated = !cells.empty();
  for (std::size_t from = 0, to; from < cells.size(); from = to) {
    for (to = from + 1; to < cells.size() && cells[to].t0 == cells[to - 1].t1;) ++to;
    (to - from > kBreakCells ? kept : out.wide).push_back({cells[from].t0, cells[to - 1].t1});
  }
  std::sort(kept.begin(), kept.end(), [](const PlotPiece& a, const PlotPiece& b) { return a.t0 < b.t0; });
  for (const PlotPiece& r : kept) {
    if (!out.pieces.empty() && out.pieces.back().t1 == r.t0) out.pieces.back().t1 = r.t1;
    else out.pieces.push_back(r);
  }
  return out;
}

void mark(const Interval& v, Mark& to) {
  to.undefined |= v.empty();
  to.marked |= v.may_jump || v.may_be_nan;
}

}  // namespace

PlotBreaks plot_breaks(const Program& program, double t0, double t1, const Box& context,
                       const PlotBreakOptions& options) {
  std::vector<Interval> params(context.params.begin(), context.params.end());
  if (params.empty()) params.resize(1);
  std::vector<Interval> values(program.output_count());
  return break_search(t0, t1, options, [&](std::span<const PlotPiece> ranges, std::span<Mark> marks) {
    for (std::size_t i = 0; i < ranges.size(); ++i) {
      params[0] = Interval::of(ranges[i].t0, ranges[i].t1);
      program.evaluate(Box{context.time, params, context.reads}, values);
      for (const Interval& v : values) mark(v, marks[i]);
    }
  });
}

namespace {

/// Sample i of n uniform steps from a to b (i = n is b only up to rounding: callers pass b itself).
double lerp(double a, double b, std::uint32_t i, std::uint32_t n) { return a + (b - a) * (double(i) / double(n)); }

constexpr std::uint32_t kCurveSegments = 64;      // uniform segments per continuous piece
constexpr std::size_t kManyPieces = 1u << 16;     // such segments of a curve with more breaks than were resolved
constexpr int kCurveDepth = 60;                   // bisections of a segment at most: deeper than a pole needs
constexpr std::size_t kCurveBudget = 1u << 17;    // segment visits per piece before the last round
constexpr std::size_t kLeastBudget = 1u << 10;    // of a piece after others that stayed unresolved
constexpr double kThin = 6;                      // tolerances: a strip that nobody sees is one, a tenth of such a pixel (draw_loose)
constexpr double kStrip = 16;                     // tolerances: a quarter of a pixel, of 1080 lines (thin)

/// How far g strays from 0 over an interval of length h where g is 0 at both ends
/// and its slope lies in the finite interval `slope`: below the tent
/// min((t - a) hi, (b - t) (-lo)), whose peak is h hi (-lo) / (hi - lo) (0 when the
/// slope keeps one sign: then g is 0 throughout). Formed as h m / (1 + m / M), m and
/// M the lesser and greater of hi and -lo, so tiny slopes do not underflow to 0.
double tent(const Interval& slope, double h) {
  const double up = slope.hi, down = -slope.lo;
  if (!(up > 0 && down > 0)) return 0;
  const double m = std::min(up, down), big = std::max(up, down);
  return h * (m / (1 + m / big));
}

/// {k lo, k hi} ordered, for a finite interval and a finite k.
Interval scaled(const Interval& a, double k) {
  return k >= 0 ? Interval::of(k * a.lo, k * a.hi) : Interval::of(k * a.hi, k * a.lo);
}
Interval sum(const Interval& a, const Interval& b) { return Interval::of(a.lo + b.lo, a.hi + b.hi); }

struct Sample {
  double t, xy[2];
  double slope[2] = {0, 0};  // of a curve drawn in cubics
};
struct Segment {
  Sample a, b;
  bool corner_a = false, corner_b = false;  // of a curve drawn in cubics: a known corner lies at that end
};
struct Vertex {
  Sample at;           // `slope`, where `curved`: as the curve comes to it
  bool apart = false;  // nothing is drawn from the vertex before it
  bool loose = false;  // what is drawn from the vertex before it is not certified
  bool curved = false;  // it is the cubic of both vertices' points and of the slopes between them, not their chord
  double leaves[2] = {0, 0};  // the slope as the curve leaves the vertex before it, where `curved`: a corner has two
};

/// Writes a curve's vertices as a path, and each one's parameter where `params` is given and the path keeps the
/// point (one that is not finite is left out, and starts a new run).
class VertexWriter {
 public:
  VertexWriter(EvaluatedPath& out, std::vector<double>* params) : writer_{out}, params_(params) {}
  /// Joined to the vertex before it by their chord, or by the cubic of both points and of the slopes from the one, `leaves`,
  /// and to the other.
  void operator()(const Sample& s, const double* leaves = nullptr) {
    const std::size_t before = writer_.out.verbs.size();
    if (leaves) {
      const double third = (s.t - last_.t) / 3;
      const Sample& p = last_;
      writer_.cubic({p.xy[0] + third * leaves[0], p.xy[1] + third * leaves[1]},
                    {s.xy[0] - third * s.slope[0], s.xy[1] - third * s.slope[1]}, s.xy);
    } else {
      writer_.point(s.xy[0], s.xy[1]);
    }
    last_ = s;
    if (params_ && writer_.out.verbs.size() != before) params_->push_back(s.t);
  }
  void operator()(const Vertex& v) { (*this)(v.at, v.curved ? v.leaves : nullptr); }
  /// The next vertex starts a run.
  void lift() { writer_.lift(); }

 private:
  PolylineWriter writer_;
  std::vector<double>* params_;
  Sample last_{};
};

/// A program's two outputs along Param 0 at one instant: written out as a line (expr_line.h),
/// or the program itself where that would be too long.
class Curve {
 public:
  Curve(const Program& program, double t0, double t1, double seconds, std::span<const double> reads)
      : program_(program), line_(LineProgram::make(program, seconds, reads, t0, t1)), seconds_(seconds), reads_(reads) {
    if (!line_)
      for (double v : reads) read_box_.push_back(Interval::point(v));  // a read at an instant is a point (AD6)
  }
  /// x at out[i] and y at out[t.size() + i], for each t[i].
  void points(std::span<const double> t, double* out) {
    if (line_) return line_->points(t, out);
    for (std::size_t i = 0; i < t.size(); ++i) {
      double xy[2];
      program_.evaluate(Point{seconds_, t.subspan(i, 1), reads_}, std::span<double>(xy, 2));
      out[i] = xy[0], out[t.size() + i] = xy[1];
    }
  }
  /// `points`' numbers, then each point's slopes: dx at out[2 t.size() + i], dy at out[3 t.size() + i].
  void knots(std::span<const double> t, double* out) {
    if (line_) return line_->knots(t, out);
    points(t, out);
    std::fill_n(out + 2 * t.size(), 2 * t.size(), Interval::kNaN);
  }
  /// The same for the enclosures over each [lo[i], hi[i]].
  void enclose(std::span<const double> lo, std::span<const double> hi, IntervalDual* out) {
    if (line_) return line_->enclose(lo, hi, out);
    for (std::size_t i = 0; i < lo.size(); ++i) {
      const Interval range[1] = {Interval::of(lo[i], hi[i])};
      IntervalDual xy[2];
      program_.evaluate(Box{Interval::point(seconds_), range, read_box_}, std::span<IntervalDual>(xy, 2));
      out[i] = xy[0], out[lo.size() + i] = xy[1];
    }
  }
  /// Where it is known to have corners within (lo, hi).
  std::vector<double> corners(double lo, double hi) const { return line_ ? line_->corners_between(lo, hi) : std::vector<double>{}; }
  /// The same with their higher orders: none of a program too long to write out.
  void jets(std::span<const double> lo, std::span<const double> hi, Jet* out) {
    if (line_) return line_->jets(lo, hi, out);
    std::vector<IntervalDual> e(2 * lo.size());
    enclose(lo, hi, e.data());
    constexpr double kInf = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < e.size(); ++i) out[i] = {e[i], kInf, kInf};
  }

 private:
  const Program& program_;
  std::optional<LineProgram> line_;
  double seconds_;
  std::span<const double> reads_;
  std::vector<Interval> read_box_;
};

/// A point's distance from the line through a chord ab (from a when the chord is a point).
double off(const Sample& a, const Sample& b, const Sample& q) {
  const double dx = b.xy[0] - a.xy[0], dy = b.xy[1] - a.xy[1];
  const double ex = q.xy[0] - a.xy[0], ey = q.xy[1] - a.xy[1];
  const double length = std::hypot(dx, dy);
  return length > 0 ? std::abs(dx * ey - dy * ex) / length : std::hypot(ex, ey);
}

double apart(const Sample& a, const Sample& b) { return std::hypot(b.xy[0] - a.xy[0], b.xy[1] - a.xy[1]); }
/// A point's distance from the chord ab, a segment.
double near(const Sample& a, const Sample& b, const Sample& q) {
  const double dx = b.xy[0] - a.xy[0], dy = b.xy[1] - a.xy[1], l2 = dx * dx + dy * dy;
  const double along = l2 > 0 ? std::clamp(((q.xy[0] - a.xy[0]) * dx + (q.xy[1] - a.xy[1]) * dy) / l2, 0.0, 1.0) : 0.0;
  return std::hypot(q.xy[0] - a.xy[0] - along * dx, q.xy[1] - a.xy[1] - along * dy);
}

/// The farthest the curve between a and b can be from the chord ab, of finite ends, by the
/// enclosures of x and y over that range (above sample_curve): infinite where they bound nothing.
/// The first bound at or below `enough` is returned, else the least; or, where `kCertify`, any above
/// `enough`: a bound is then left as soon as it is seen to be (`above`, by more than its rounding).
template <bool kCertify>
[[gnu::always_inline]] inline double farthest(const Sample& a, const Sample& b, const IntervalDual (&enclosure)[2], double enough) {
  constexpr double kUnbounded = std::numeric_limits<double>::infinity();
  const double above = enough * (1 + 1e-9);
  double least = kUnbounded;
  const double h = std::max(a.t, b.t) - std::min(a.t, b.t);
  bool jumps = false;
  for (const IntervalDual& e : enclosure) {
    if (e.v.empty() || e.v.may_be_nan) return least;
    jumps |= e.v.may_jump;
  }
  // The chord, from the lower parameter's end.
  const Sample &p = a.t < b.t ? a : b, &q = a.t < b.t ? b : a;
  const double cx = q.xy[0] - p.xy[0], cy = q.xy[1] - p.xy[1], length = std::hypot(cx, cy);
  // The value box: the curve lies in the box the value enclosures span, and a
  // box's farthest point from the chord (a convex set) is one of its corners.
  const Interval &bx = enclosure[0].v, &by = enclosure[1].v;
  if (std::isfinite(bx.lo) && std::isfinite(bx.hi) && std::isfinite(by.lo) && std::isfinite(by.hi)) {
    least = 0;
    for (int corner = 0; corner < 4; ++corner) {
      const double ex = (corner & 2 ? bx.hi : bx.lo) - p.xy[0], ey = (corner & 1 ? by.hi : by.lo) - p.xy[1];
      const double along = length > 0 ? std::clamp((ex * cx + ey * cy) / (length * length), 0.0, 1.0) : 0.0;
      const double fx = ex - along * cx, fy = ey - along * cy;
      if (kCertify && std::max(std::abs(fx), std::abs(fy)) > above) {
        least = kUnbounded;
        break;
      }
      least = std::max(least, std::hypot(fx, fy));
    }
    if (least <= enough) return least;
  }
  if (jumps) return least;  // the box alone holds a curve that jumps
  // The derivative-based certificates need a derivative enclosure; the value box
  // above does not (a length through the origin holds 0 x inf in its derivative).
  for (const IntervalDual& e : enclosure)
    if (e.d.empty() || e.d.may_be_nan) return least;
  const Interval &dx = enclosure[0].d, &dy = enclosure[1].d;
  // The mean-value bound, where the derivative's enclosure is finite.
  double mean_value = kUnbounded;
  const bool bounded = std::isfinite(dx.lo) && std::isfinite(dx.hi) && std::isfinite(dy.lo) && std::isfinite(dy.hi);
  if (bounded && length > 0) {
    const double ux = cx / length, uy = cy / length;
    const double across = tent(sum(scaled(dx, -uy), scaled(dy, ux)), h);
    const Interval speed = sum(scaled(dx, ux), scaled(dy, uy));
    const double along = speed.lo >= 0 ? 0 : tent(Interval::of(speed.lo - length / h, speed.hi - length / h), h);
    mean_value = along == 0 ? across : std::hypot(across, along);
  } else if (bounded) {
    mean_value = std::hypot(tent(dx, h), tent(dy, h));
  }
  if (mean_value <= enough) return mean_value;
  least = std::min(least, mean_value);
  auto monotone = [](const Interval& d) { return d.lo >= 0 || d.hi <= 0; };
  if (monotone(dx) && monotone(dy)) {
    const double w = std::abs(cx), v = std::abs(cy);  // w v / hypot(w, v) is at least min(w, v) / sqrt(2)
    if (!kCertify || std::min(w, v) * 0.7 <= above) least = std::min(least, w == 0 || v == 0 ? 0 : w * v / std::hypot(w, v));
  }
  return least;
}

constexpr std::uint32_t kCubicParts = 8;   // cubics of equal steps that one enclosure may answer for
constexpr std::uint32_t kCubicSplit = 4;   // parts a segment is cut into whose enclosures answer for too many
constexpr double kBeside = 0x1p-32;          // of a segment, what is left out of it beside a known corner: plot_breaks' resolution
constexpr std::size_t kNothing = 1u << 12;  // segment visits of a piece none of whose points so far is finite
constexpr double kCubicSpan = 0x1p19;      // tolerances a cubic reaches along an axis, about 8 frames: a renderer cuts one into equal steps, and only some show

/// Equal steps of a segment whose chords, or whose cubics where `curved`, are each certified.
struct Steps {
  double count = std::numeric_limits<double>::infinity();
  bool curved = false;
};
/// The known corners between a and b, a < b, that are not at either end.
std::span<const double> corners_between(const std::vector<double>& corners, double a, double b) {
  const double beside = (b - a) * kBeside;
  const auto from = std::upper_bound(corners.begin(), corners.end(), a + beside);
  return {from, std::lower_bound(from, corners.end(), b - beside)};
}
/// Whether one lies within `beside` of t.
bool corner_by(const std::vector<double>& corners, double t, double beside) {
  const auto k = std::lower_bound(corners.begin(), corners.end(), t - beside);
  return k != corners.end() && *k <= t + beside;
}
/// The fewest steps of a segment of length `h` that the enclosures of x and y over all of it certify, of
/// chords or of the cubics through the curve's points with its slopes (expr_line.h, Jet). At an end that is a `corner` the
/// slope is taken `kBeside` of the segment inside it: as good as at it, unless the segment bends by that much more.
Steps fewest_steps(const Jet& x, const Jet& y, double h, double tolerance, bool corner) {
  const double bend = std::hypot(x.bend, y.bend), twist = std::hypot(x.twist, y.twist);
  if (!(std::isfinite(bend) && std::isfinite(twist))) return {};
  // Of n steps a chord strays bend / (4 n^2) at most from the point at the same parameter, and a cubic
  // twist / (16 n^4).
  constexpr double kUp = 1 + 1e-9;
  double chords = std::max(1.0, std::ceil(0.5 * std::sqrt(bend / tolerance) * kUp));
  double cubics = std::max(1.0, std::ceil(0.5 * std::sqrt(std::sqrt(twist / tolerance)) * kUp));
  // The slopes, over the segment's length.
  const Interval &dx = x.e.d, &dy = y.e.d;
  const auto most = [h](const Interval& d) { return std::max(std::abs(d.lo), std::abs(d.hi)) * h; };
  const auto least = [h](const Interval& d) { return d.lo > 0 ? d.lo * h : d.hi < 0 ? -d.hi * h : 0.0; };
  const double x_most = most(dx), y_most = most(dy), x_least = least(dx), y_least = least(dy);
  // A steep run (beside a pole) is much nearer across it than at the same parameter: where y is
  // monotone on both, what is drawn meets the curve's height within off_y / |y'| of the parameter, and is
  // no farther than that times |x'| from it (and x for y). Its slope is the curve's within `turn` times
  // the coordinate's own bound: a chord's is one of the curve's, a cubic's within 0.19246 twist / n^3.
  const auto across = [&](double off_x, double off_y, double turn_x, double turn_y) {
    return (y_least > turn_y && (off_x + (x_most + turn_x) * off_y / (y_least - turn_y)) * kUp <= tolerance) ||
           (x_least > turn_x && (off_y + (y_most + turn_y) * off_x / (x_least - turn_x)) * kUp <= tolerance);
  };
  if (x_least > 0 || y_least > 0) {
    constexpr double kCounts[] = {1, 2, 3, 4, 6, 8};
    for (const double n : kCounts) {
      if (n >= cubics) break;
      const double s3 = 1 / (n * n * n), s4 = s3 / (16 * n);
      if (across(s4 * x.twist, s4 * y.twist, 0.19246 * s3 * x.twist, 0.19246 * s3 * y.twist)) cubics = n;
    }
    for (const double n : kCounts) {
      if (n >= chords) break;
      const double s2 = 0.25 / (n * n);
      if (across(s2 * x.bend, s2 * y.bend, 0, 0)) chords = n;
    }
  }
  cubics = std::max(cubics, std::ceil(std::max(x_most, y_most) / (kCubicSpan * tolerance)));
  const bool turns = corner && bend * (8 * kBeside) > tolerance * 0x1p-10;
  return turns || chords <= cubics ? Steps{chords, false} : Steps{cubics, true};
}

/// Fewer vertices for the stretches of `line` that nothing certifies, for the same picture: of those that
/// go to and fro in a strip no wider than `width`, along x or along y, only the two farthest apart along the
/// strip are kept, and of runs apart from each other in it none that lies beside what is kept. What is drawn
/// then covers what `line` does within twice that width, and holds no line that `line` does not join.
void thin(std::vector<Vertex>& line, double width) {
  const auto finite = [](const Vertex& v) { return std::isfinite(v.at.xy[0]) && std::isfinite(v.at.xy[1]); };
  std::size_t out = 0;
  for (std::size_t i = 0; i < line.size();) {
    if (!line[i].loose || !finite(line[i])) {
      line[out++] = line[i++];
      continue;
    }
    // The strip from i on.
    double lo[2] = {line[i].at.xy[0], line[i].at.xy[1]}, hi[2] = {lo[0], lo[1]};
    std::size_t end = i + 1;
    for (; end < line.size() && line[end].loose && finite(line[end]); ++end) {
      double l[2], h[2];
      for (int k = 0; k < 2; ++k) l[k] = std::min(lo[k], line[end].at.xy[k]), h[k] = std::max(hi[k], line[end].at.xy[k]);
      if (h[0] - l[0] > width && h[1] - l[1] > width) break;
      for (int k = 0; k < 2; ++k) lo[k] = l[k], hi[k] = h[k];
    }
    const int along = hi[0] - lo[0] > hi[1] - lo[1] ? 0 : 1;
    // What follows the last vertex of a stretch is certified from there.
    const bool closes = end == line.size() || !line[end].loose;
    double from = 0, to = -1;  // along the strip, what is kept of it covers
    for (std::size_t a = i, b; a < end; a = b) {
      std::size_t least = a, most = a;
      for (b = a + 1; b < end && !line[b].apart; ++b) {
        if (line[b].at.xy[along] < line[least].at.xy[along]) least = b;
        if (line[b].at.xy[along] > line[most].at.xy[along]) most = b;
      }
      const double l = line[least].at.xy[along], h = line[most].at.xy[along];
      const bool goes_on = b == end && end < line.size() && !line[end].apart, comes_in = !line[a].apart;
      const bool alone = !goes_on && !comes_in && !(b == end && closes);
      if (alone && (l == h || (from <= l && h <= to))) continue;
      if (l <= to && from <= h) from = std::min(from, l), to = std::max(to, h);
      else if (h - l >= to - from) from = l, to = h;
      const bool apart = line[a].apart;
      const std::size_t first = std::min(least, most), second = std::max(least, most), last = b - 1;
      const std::size_t begins = out;
      line[out++] = line[first];
      if (second != first) line[out++] = line[second];
      if (b == end && closes && last != second) line[out++] = line[last];
      line[begins].apart = apart;
    }
    i = end;
  }
  line.resize(out);
}

}  // namespace

// How sample_curve certifies its chords (plot.h states its contract). Each piece
// between the discontinuities plot_breaks finds is sampled uniformly and bisected
// until each segment's chord is certified: shown to stay within `tolerance` (local
// units) of the curve. A certificate reads the interval evaluator's enclosure of the
// curve's derivative over the segment (expr_ops.h, IntervalDual), where it marks the
// curve continuous and defined:
//
// - mean value: with g the curve's offset from the point moving uniformly along the
//   chord (0 at both ends), each component of g' lies in the derivative's
//   enclosure less the chord's own slope, so g stays below the tent of that
//   interval (`tent`). Across the chord: n . g' = n . f'. Along it: none where the
//   curve advances along the chord throughout (it cannot pass an end), else the
//   tent of u . f' less the chord's speed. Smooth curves certify in a few
//   bisections: the enclosure's width, and so the tent, shrinks with the segment.
// - a monotone box: where neither component's derivative changes sign, the curve
//   stays in the box its ends span, within w h / hypot(w, h) of its diagonal, the
//   chord (a steep run beside a pole, where the derivative grows without bound).
// - the value box: the curve stays in the box the interval evaluator encloses its
//   values in, whose farthest point from the chord is a corner (a vertical end
//   tangent, sqrt or arcsin at an end, where the derivative's enclosure is
//   unbounded and its sign unknown).
//
// A segment certified by neither is bisected while a double lies strictly between
// its parameters, to a depth no pole reaches (beside a pole only the monotone box
// holds, and only on a segment no wider than the tolerance), within a budget of
// kCurveBudget segment visits per piece (what 64 segments bisected 10 deep can
// visit) before its last round. A segment still uncertified when one of these stops it (an
// oscillation finer than the budget reaches) leaves the path incomplete and is drawn as
// `draw_loose` says. A piece is bisected round by round, each round's points and enclosures
// asked for together (expr_line.h), so where the sampling stops is a function of the
// curve and the tolerance alone. A probe of the
// midpoint off the chord by more than the tolerance splits at once: no certificate
// can hold there.
EvaluatedPath sample_curve(const Program& program, double t0, double t1, double seconds,
                           std::span<const double> reads, double tolerance, std::vector<double>* params,
                           std::span<const double> cuts, CurveForm form) {
  EvaluatedPath out;
  if (params) params->clear();
  Curve curve(program, t0, t1, seconds, reads);
  // A descending range is drawn in its own direction, as a SampledCurve's is.
  const bool descending = t1 < t0;
  PlotBreaks breaks;
  std::vector<double> from, to;  // the ends of the ranges enclosed at once
  std::vector<IntervalDual> enclosures;
  retained_spans(t0, t1, cuts, [&](double lo, double hi) {
    auto part = break_search(lo, hi, {}, [&](std::span<const PlotPiece> ranges, std::span<Mark> marks) {
      const std::size_t n = ranges.size();
      from.resize(n), to.resize(n), enclosures.resize(2 * n);
      for (std::size_t i = 0; i < n; ++i) from[i] = ranges[i].t0, to[i] = ranges[i].t1;
      curve.enclose(from, to, enclosures.data());
      for (std::size_t i = 0; i < 2 * n; ++i) mark(enclosures[i].v, marks[i % n]);
    });
    // A declared endpoint belongs to the drawing even when the break search
    // stops short of it. Keep it separate from the neighboring run; the
    // writer drops a nonfinite point. Domain and trim ends get no such override.
    if (!cuts.empty()) {
      auto& pieces = part.pieces;
      if ((pieces.empty() || pieces.front().t0 != lo) && std::binary_search(cuts.begin(), cuts.end(), lo))
        pieces.insert(pieces.begin(), PlotPiece{lo, lo});
      if ((pieces.empty() || pieces.back().t1 != hi) && std::binary_search(cuts.begin(), cuts.end(), hi))
        pieces.push_back({hi, hi});
    }
    if (breaks.pieces.empty())
      breaks.pieces = std::move(part.pieces);
    else
      breaks.pieces.insert(breaks.pieces.end(), part.pieces.begin(), part.pieces.end());
    breaks.truncated |= part.truncated;
    breaks.wide.insert(breaks.wide.end(), part.wide.begin(), part.wide.end());
  });

  VertexWriter put(out, params);
  std::vector<double> ts, xy;
  auto probe = [&](std::span<const double> t, std::vector<Sample>& to) {
    xy.resize(2 * t.size());
    curve.points(t, xy.data());
    to.resize(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) to[i] = {t[i], {xy[i], xy[t.size() + i]}};
  };
  auto probe_knots = [&](std::span<const double> t, std::vector<Sample>& to) {
    const std::size_t n = t.size();
    xy.resize(4 * n);
    curve.knots(t, xy.data());
    to.resize(n);
    for (std::size_t i = 0; i < n; ++i) to[i] = {t[i], {xy[i], xy[n + i]}, {xy[2 * n + i], xy[3 * n + i]}};
  };
  std::vector<Sample> middles;
  std::vector<Vertex> kept, line;  // a piece's certified vertices; all of them, where some of it is loose
  std::vector<Segment> level, next, loose;
  std::vector<std::uint32_t> asked_at;
  std::vector<std::uint8_t> holds;
  const auto unresolved = [&](double t0, double t1, double bound, double seen) {
    auto& all = out.loose;
    if (out.complete) all = {false, 0, 0, t0, t1};
    out.complete = false;
    all = {false, std::max(all.bound, bound), std::max(all.seen, seen), std::min(all.t0, t0), std::max(all.t1, t1)};
  };
  // The segments of a piece that nothing certified when their bisection stopped. Each is drawn through
  // one more point of the curve, at another share of each: on the grid of the bisections alone, or at one
  // share throughout, an oscillation whose period divides the step is drawn as a line that looks like a
  // graph, or at a height that is not its own. How far the curve may be from what is drawn comes from the
  // enclosures; how far it is seen to be, from the middle of each longer half. Of a stretch of them, one
  // beside the other, the enclosures also bound the whole: where they lie in a strip (sin(1/t) beside 0) the
  // curve is as near what is drawn as the strip is wide and as they reach beyond it along the strip. In a strip
  // as thin as a line its two farthest points are drawn for all of it. Nothing is said of a stretch as narrow
  // as a break: the curve goes off beside a pole there (log |t| at 0). Whether what is drawn is all certified.
  const double narrowest = std::abs(t1 - t0) * 0x1p-32;  // plot_breaks' resolution
  struct Stretch {
    std::size_t first = 0;  // of its vertices in `line`
    double t0 = std::numeric_limits<double>::infinity(), t1 = -t0;  // what nothing certifies of it
    double most = 0, seen = 0;
    bool whole = true;  // every part is drawn
    double lo[2], hi[2], least[2], greatest[2];  // its enclosures' box, and its vertices'
    void begin(const Sample& a, std::size_t at) {
      *this = Stretch{at};
      for (int k = 0; k < 2; ++k) least[k] = greatest[k] = lo[k] = hi[k] = a.xy[k];
    }
  };
  auto draw_loose = [&] {
    bool resolved = true;
    Stretch stretch;
    const auto settle = [&] {
      Stretch& s = stretch;
      if (!(s.t0 <= s.t1)) return;
      double bound = s.most;
      if (s.whole)
        for (int k = 0; k < 2; ++k) {
          const int along = 1 - k;
          const double beyond = std::max(s.least[along] - s.lo[along], s.hi[along] - s.greatest[along]);
          const double strip = std::hypot(s.hi[k] - s.lo[k], beyond);
          if (!(strip < bound)) continue;
          bound = strip;
          if (strip > kThin * tolerance) continue;
          const auto from = line.begin() + std::ptrdiff_t(s.first), last = line.end() - 1;
          const auto [low, high] = std::minmax_element(from, line.end(), [along](const Vertex& a, const Vertex& b) {
            return a.at.xy[along] < b.at.xy[along];
          });
          const Vertex kept[3] = {{std::min(low, high)->at}, {std::max(low, high)->at}, {last->at}};
          line.erase(from, line.end());
          for (const Vertex& v : kept)
            if (line.size() == s.first || line.back().at.t != v.at.t) line.push_back(v);
          break;
        }
      if (bound <= tolerance || s.t1 - s.t0 <= narrowest) return;
      resolved = false;
      unresolved(s.t0, s.t1, bound, std::min(s.seen, bound));
    };
    const std::size_t n = loose.size();
    ts.resize(2 * n);
    const auto share = [](std::size_t i) {
      const double u = double(i) * 0.6180339887498949;
      return 0.25 + 0.5 * (u - std::floor(u));
    };
    for (std::size_t i = 0; i < n; ++i) {
      const double a = loose[i].a.t, h = loose[i].b.t - a, u = share(i);
      ts[i] = a + h * u, ts[n + i] = a + h * (u < 0.5 ? 0.5 + 0.5 * u : 0.5 * u);
    }
    probe(ts, middles);
    const auto finite = [](const Sample& s) { return std::isfinite(s.xy[0]) && std::isfinite(s.xy[1]); };
    const auto halves = [&](auto&& visit) {
      for (std::size_t i = 0; i < n; ++i) {
        const bool drawn = finite(middles[i]), later = share(i) < 0.5;
        visit(loose[i].a, middles[i], drawn && finite(loose[i].a), later ? nullptr : &middles[n + i]);
        visit(middles[i], loose[i].b, drawn && finite(loose[i].b), later ? &middles[n + i] : nullptr);
      }
    };
    from.clear(), to.clear();
    halves([&](const Sample& a, const Sample& b, bool drawn, const Sample*) {
      if (drawn) from.push_back(std::min(a.t, b.t)), to.push_back(std::max(a.t, b.t));
    });
    const std::size_t lines = from.size();
    enclosures.resize(2 * lines);
    if (lines > 0) curve.enclose(from, to, enclosures.data());
    std::size_t next = 0;
    halves([&](const Sample& a, const Sample& b, bool drawn, const Sample* seen) {
      if (line.empty() || line.back().at.t != a.t) {
        if (!line.empty()) settle();
        stretch.begin(a, line.size());
      }
      double most = std::numeric_limits<double>::infinity(), off = 0;
      bool pole = false;
      if (drawn) {
        const IntervalDual e[2] = {enclosures[next], enclosures[lines + next]};
        ++next;
        most = farthest<false>(a, b, e, tolerance);
        // A pole may lie between the two: a line across it would look like the graph.
        pole = !std::isfinite(most) && (e[0].v.may_jump || e[1].v.may_jump);
        if (seen && finite(*seen)) off = pole ? std::min(apart(a, *seen), apart(*seen, b)) : near(a, b, *seen);
        for (int k = 0; k < 2; ++k) {
          stretch.whole = stretch.whole && !e[k].v.empty() && !e[k].v.may_be_nan;
          stretch.lo[k] = std::min(stretch.lo[k], e[k].v.lo), stretch.hi[k] = std::max(stretch.hi[k], e[k].v.hi);
          stretch.least[k] = std::min(stretch.least[k], b.xy[k]), stretch.greatest[k] = std::max(stretch.greatest[k], b.xy[k]);
        }
      }
      line.push_back({b, pole, true});
      stretch.whole = stretch.whole && drawn && !pole;
      if (most <= tolerance) return;
      stretch.t0 = std::min({stretch.t0, a.t, b.t}), stretch.t1 = std::max({stretch.t1, a.t, b.t});
      stretch.most = std::max(stretch.most, most), stretch.seen = std::max(stretch.seen, off);
    });
    if (!line.empty()) settle();
    return resolved;
  };
  // What a break left out that is wider than the search was to make it: as far as the curve goes on
  // beside the one jump taken to be in it (its derivative over the range), without end beside a pole.
  if (const std::size_t n = breaks.wide.size(); n > 0) {
    from.resize(n), to.resize(n), enclosures.resize(2 * n), ts.resize(3 * n);
    for (std::size_t i = 0; i < n; ++i) {
      const PlotPiece& w = breaks.wide[i];
      ts[i] = from[i] = w.t0, ts[n + i] = to[i] = w.t1, ts[2 * n + i] = w.t0 + (w.t1 - w.t0) * 0.3819660112501051;
    }
    curve.enclose(from, to, enclosures.data());
    probe(ts, middles);
    for (std::size_t i = 0; i < n; ++i) {
      double most = 0;
      for (int k = 0; k < 2; ++k) {
        const IntervalDual& e = enclosures[k * n + i];
        const double slope = e.d.empty() || e.d.may_be_nan ? std::numeric_limits<double>::infinity()
                                                           : std::max(std::abs(e.d.lo), std::abs(e.d.hi));
        const double by_slope = slope * (to[i] - from[i]), by_box = e.v.empty() ? 0 : e.v.hi - e.v.lo;
        most = std::hypot(most, std::min(by_slope, by_box));
      }
      if (most <= tolerance) continue;
      const double off = std::min(apart(middles[i], middles[2 * n + i]), apart(middles[2 * n + i], middles[n + i]));
      unresolved(from[i], to[i], most, std::isfinite(off) ? off : 0);
    }
  }
  // The segments of a piece from `first` to `last`, its first point put, drawn in cubics and, where they
  // do, chords: the enclosures over a segment say in how many equal steps it is certified. Where that is
  // more than one enclosure should answer for, or none is known to do, it is cut and each part enclosed.
  // It is cut at the corners that are known in it, all of them where they are few, else at some of them; what is
  // enclosed of a segment from a corner on begins just past it, so that it is as smooth there as between.
  const std::vector<double> corners = form == CurveForm::Cubics ? curve.corners(std::min(t0, t1), std::max(t0, t1)) : std::vector<double>{};
  const auto corners_in = [&](double a, double b) { return corners_between(corners, std::min(a, b), std::max(a, b)); };
  // Appends to `ts` where a segment from a to b is cut into `most` parts, or fewer where the doubles between them are
  // too few, and gives their number (0: none lies between).
  const auto cut_at = [&](double a, double b, std::uint32_t most, std::span<const double> in) -> std::uint32_t {
    if (const std::size_t m = in.size(); m > 0) {
      const std::size_t k = m < kCubicParts ? m + 1 : most;
      for (std::size_t j = 1; j < k; ++j) {
        const std::size_t at = m < kCubicParts ? j - 1 : j * m / k;
        ts.push_back(in[a < b ? at : m - 1 - at]);
      }
      return std::uint32_t(k);
    }
    for (std::uint32_t k = most; k > 1; k /= 2) {
      const auto step = [&](std::uint32_t j) { return j == k ? b : lerp(a, b, j, k); };
      bool apart = true;
      for (std::uint32_t j = 0; j < k && apart; ++j) apart = step(j) != step(j + 1);
      if (!apart) continue;
      for (std::uint32_t j = 1; j < k; ++j) ts.push_back(step(j));
      return k;
    }
    return 0;
  };
  std::vector<Jet> jets;
  std::vector<Steps> plan;  // what is made of each segment: its certified steps, or the parts it is cut into (`parts`)
  std::vector<std::uint32_t> parts;
  std::vector<std::uint8_t> at_corners;  // whether those parts meet at corners
  // As cut_curve does over a box of reads (below).
  const auto refine = [&](double first, double last, std::size_t budget) {
    const double beside = std::abs(last - first) * kBeside / kCubicSplit;
    const std::span<const double> in = corners_in(first, last);
    ts.assign(1, first);
    cut_at(first, last, kCubicSplit, in);
    ts.push_back(last);
    probe_knots(ts, middles);
    put(middles[0]);
    level.clear();
    for (std::size_t i = 0; i + 1 < middles.size(); ++i) level.push_back({middles[i], middles[i + 1], !in.empty(), !in.empty()});
    level.front().corner_a = corner_by(corners, first, beside), level.back().corner_b = corner_by(corners, last, beside);
    // A segment whose higher orders are known is answered for by up to `kCubicParts` cubics at once, and has the
    // smaller part of the budget; one with a corner in it, or an operation without a rule, is no better off than in
    // chords (`rough`), and has as much as there.
    std::size_t known = 0, rough = 0;
    bool found = false;  // a finite point
    for (int depth = 0; !level.empty(); ++depth) {
      const std::size_t n = level.size();
      for (const Sample& s : middles) found = found || (std::isfinite(s.xy[0]) && std::isfinite(s.xy[1]));
      from.resize(n), to.resize(n), jets.resize(2 * n);
      for (std::size_t i = 0; i < n; ++i) {
        const Segment& s = level[i];
        const bool up = s.a.t < s.b.t;
        from[i] = std::min(s.a.t, s.b.t), to[i] = std::max(s.a.t, s.b.t);
        const double beside = (to[i] - from[i]) * kBeside;
        if (up ? s.corner_a : s.corner_b) from[i] += beside;
        if (up ? s.corner_b : s.corner_a) to[i] -= beside;
      }
      curve.jets(from, to, jets.data());
      const auto is_known = [&](std::size_t i) { return std::isfinite(jets[i].twist) && std::isfinite(jets[n + i].twist); };
      std::size_t here = 0;
      for (std::size_t i = 0; i < n; ++i) here += is_known(i);
      known += here, rough += n - here;
      // Into how many parts one of either kind is cut: none any more once its budget is spent.
      const auto parts_within = [&](std::size_t used, std::size_t more, std::size_t limit) -> std::uint32_t {
        if (used > (found ? limit : std::min(limit, kNothing))) return 0;
        return used + more * kCubicSplit > limit ? 2 : kCubicSplit;
      };
      const std::uint32_t cut_known = parts_within(known, here, budget / 4), cut_rough = parts_within(rough, n - here, budget);
      plan.assign(n, {}), parts.assign(n, 0), at_corners.assign(n, 0), ts.clear();
      for (std::size_t i = 0; i < n; ++i) {
        const Segment& s = level[i];
        const auto finite = [](const Sample& p) { return std::isfinite(p.xy[0]) && std::isfinite(p.xy[1]); };
        const auto step = [&](std::uint32_t j, std::uint32_t of) { return lerp(s.a.t, s.b.t, j, of); };
        if (finite(s.a) && finite(s.b)) {
          Steps steps = fewest_steps(jets[i], jets[n + i], to[i] - from[i], tolerance, s.corner_a || s.corner_b);
          if (steps.count > 1 && farthest<true>(s.a, s.b, {jets[i].e, jets[n + i].e}, tolerance) <= tolerance) steps = {1, false};
          // Steps between two doubles too close to hold them are not steps.
          const std::uint32_t k = std::uint32_t(std::min(steps.count, 2.0 * kCubicParts));
          if (k <= kCubicParts && (k == 1 || std::abs(to[i] - from[i]) > 0x1p-40 * std::max(std::abs(from[i]), std::abs(to[i])))) {
            plan[i] = steps;
            const bool up = s.a.t < s.b.t;
            if (steps.curved && s.corner_a) ts.push_back(up ? from[i] : to[i]);
            for (std::uint32_t j = 1; j < k; ++j) ts.push_back(step(j, k));
            if (steps.curved && s.corner_b) ts.push_back(up ? to[i] : from[i]);
            continue;
          }
        }
        if (depth >= kCurveDepth) continue;
        if (const std::uint32_t most = is_known(i) ? cut_known : cut_rough) {
          const std::span<const double> in = corners_in(s.a.t, s.b.t);
          parts[i] = cut_at(s.a.t, s.b.t, most, in), at_corners[i] = !in.empty();
        }
      }
      probe_knots(ts, middles);
      next.clear();
      const Sample* m = middles.data();
      for (std::size_t i = 0; i < n; ++i) {
        const Segment& s = level[i];
        if (parts[i]) {
          const bool corner = at_corners[i];
          Sample a = s.a;
          bool corner_a = s.corner_a;
          for (std::uint32_t j = 1; j < parts[i]; ++j, ++m) next.push_back({a, *m, corner_a, corner}), a = *m, corner_a = corner;
          next.push_back({a, s.b, corner_a, s.corner_b});
        } else if (std::isfinite(plan[i].count)) {
          const bool curved = plan[i].curved;
          const double* leaves = s.a.slope;
          if (curved && s.corner_a) leaves = (m++)->slope;
          for (std::uint32_t j = 1; j < std::uint32_t(plan[i].count); leaves = m->slope, ++j, ++m)
            kept.push_back({*m, false, false, curved, {leaves[0], leaves[1]}});
          kept.push_back({s.b, false, false, curved, {leaves[0], leaves[1]}});
          if (curved && s.corner_b) std::copy_n((m++)->slope, 2, kept.back().at.slope);
        } else {
          loose.push_back(s);
        }
      }
      std::swap(level, next);
    }
  };
  // The same in chords alone.
  const std::uint32_t segments =
      breaks.truncated ? std::uint32_t(std::clamp<std::size_t>(kManyPieces / std::max<std::size_t>(breaks.pieces.size(), 1), 2, kCurveSegments))
                       : kCurveSegments;
  const auto bisect = [&](double first, double last, std::size_t budget) {
    ts.resize(segments + 1);
    for (std::uint32_t i = 0; i <= segments; ++i) ts[i] = i == segments ? last : lerp(first, last, i, segments);
    probe(ts, middles);
    put(middles[0]);
    level.clear();
    for (std::uint32_t i = 0; i < segments; ++i) level.push_back({middles[i], middles[i + 1]});
    // Level by level: every segment not yet certified is probed at its middle, then those whose
    // middle is near the chord are certified, then the rest are cut at it. Each segment's end is
    // a vertex once the segment is done with; their parameters put them in order.
    std::size_t visits = 0;
    for (int depth = 0; !level.empty(); ++depth) {
      const bool spent = visits + level.size() > budget;  // no segment is cut any more
      visits += level.size();
      ts.resize(level.size());
      for (std::size_t i = 0; i < level.size(); ++i) ts[i] = level[i].a.t + (level[i].b.t - level[i].a.t) * 0.5;
      probe(ts, middles);
      asked_at.clear(), from.clear(), to.clear();
      for (std::size_t i = 0; i < level.size(); ++i) {
        const Segment& s = level[i];
        if (off(s.a, s.b, middles[i]) > tolerance) continue;
        if (!std::isfinite(s.a.xy[0]) || !std::isfinite(s.a.xy[1]) || !std::isfinite(s.b.xy[0]) || !std::isfinite(s.b.xy[1]))
          continue;
        asked_at.push_back(static_cast<std::uint32_t>(i));
        from.push_back(std::min(s.a.t, s.b.t)), to.push_back(std::max(s.a.t, s.b.t));
      }
      enclosures.resize(2 * from.size());
      if (!from.empty()) curve.enclose(from, to, enclosures.data());
      holds.assign(level.size(), 0);
      for (std::size_t j = 0; j < asked_at.size(); ++j) {
        const Segment& s = level[asked_at[j]];
        holds[asked_at[j]] = farthest<true>(s.a, s.b, {enclosures[j], enclosures[from.size() + j]}, tolerance) <= tolerance;
      }
      next.clear();
      for (std::size_t i = 0; i < level.size(); ++i) {
        const Segment& s = level[i];
        const Sample& m = middles[i];
        if (!holds[i] && !spent && depth < kCurveDepth && s.a.t != m.t && m.t != s.b.t) {
          next.push_back({s.a, m});
          next.push_back({m, s.b});
          continue;
        }
        if (holds[i]) kept.push_back({s.b});
        else loose.push_back(s);
      }
      std::swap(level, next);
    }
  };
  bool thinned = false;
  std::size_t budget = kCurveBudget;
  for (std::size_t k = 0; k < breaks.pieces.size(); ++k) {
    const PlotPiece& piece = breaks.pieces[descending ? breaks.pieces.size() - 1 - k : k];
    if (!(piece.t0 < piece.t1)) {
      // A declared endpoint isolated by a trim or automatic break: a dot, as in undashed_cut.
      // The uncut degenerate domain keeps its original empty sampling.
      if (!cuts.empty()) {
        put.lift();
        std::vector<Sample> dot;
        probe({&piece.t0, 1}, dot);
        put(dot[0]);
        put(dot[0]);
      }
      continue;
    }
    const double first = descending ? piece.t1 : piece.t0, last = descending ? piece.t0 : piece.t1;
    kept.clear(), loose.clear();
    put.lift();
    if (form == CurveForm::Cubics) refine(first, last, budget);
    else bisect(first, last, budget);
    const auto before = [&](const Sample& a, const Sample& b) { return descending ? b.t < a.t : a.t < b.t; };
    const auto in_order = [&](const Vertex& a, const Vertex& b) { return before(a.at, b.at); };
    if (!std::is_sorted(kept.begin(), kept.end(), in_order)) std::sort(kept.begin(), kept.end(), in_order);
    if (loose.empty()) {
      for (const Vertex& v : kept) put(v);
      continue;
    }
    std::sort(loose.begin(), loose.end(), [&](const Segment& a, const Segment& b) { return before(a.a, b.a); });
    line.clear();
    if (!draw_loose()) budget = std::max(budget / 2, kLeastBudget);
    const auto drawn = std::ptrdiff_t(line.size());
    line.insert(line.end(), kept.begin(), kept.end());
    std::inplace_merge(line.begin(), line.begin() + drawn, line.end(), in_order);
    // Where the curve is off by many such strips, one more is nothing to it; where it is off by less, each
    // point counts.
    if (out.loose.bound > 8 * kStrip * tolerance) {
      thin(line, kStrip * tolerance);
      thinned = true;
    }
    for (const Vertex& v : line) {
      if (v.apart) put.lift();
      put(v);
    }
  }
  if (thinned) out.loose.bound += 2 * kStrip * tolerance;
  return out;
}

namespace {
constexpr std::size_t kCellBreaks = 1u << 10;    // interval evaluations of the break search over a box of reads
constexpr std::size_t kCellSegments = 1u << 12;  // segments enclosed of a curve over one
constexpr double kCellVertices = 1.5;            // times the vertices of one instant that cuts over a box may have
}  // namespace

// The second to certify cubics, beside sample_curve's `refine`: over a box of reads, and without a point of the curve. Both
// go by fewest_steps, corners_between and corner_by; a rule that changes in one of them changes in the other.
std::optional<CurveCuts> cut_curve(const Program& program, double t0, double t1, std::span<const Interval> around,
                                   double tolerance, std::span<const double> cuts) {
  std::vector<double> middle;
  for (const Interval& r : around) {
    if (!std::isfinite(r.lo) || !std::isfinite(r.hi) || r.may_jump || r.may_be_nan) return std::nullopt;
    middle.push_back(r.lo + (r.hi - r.lo) * 0.5);
  }
  std::optional<LineProgram> all = LineProgram::make(program, 0, middle, t0, t1, around), one;
  if (!all) return std::nullopt;
  const bool descending = t1 < t0;
  std::vector<double> from, to;
  std::vector<IntervalDual> enclosures;
  std::vector<PlotPiece> pieces;
  std::vector<std::array<double, 2>> gaps;
  bool told = true;
  retained_spans(t0, t1, cuts, [&](double lo, double hi) {
    if (!told) return;
    if (lo == hi) {
      pieces.push_back({lo, hi});
      return;
    }
    const PlotBreaks part = break_search(lo, hi, {0, kCellBreaks}, [&](std::span<const PlotPiece> ranges, std::span<Mark> marks) {
      const std::size_t n = ranges.size();
      from.resize(n), to.resize(n), enclosures.resize(2 * n);
      for (std::size_t i = 0; i < n; ++i) from[i] = ranges[i].t0, to[i] = ranges[i].t1;
      all->enclose(from, to, enclosures.data());
      for (std::size_t i = 0; i < 2 * n; ++i) mark(enclosures[i].v, marks[i % n]);
    });
    // A declared end that a break leaves out is a point of its own (sample_curve), which one instant answers for.
    told = !part.truncated && part.wide.empty() &&
           (cuts.empty() || (!part.pieces.empty() && part.pieces.front().t0 == lo && part.pieces.back().t1 == hi));
    for (std::size_t i = 0; i + 1 < part.pieces.size(); ++i) gaps.push_back({part.pieces[i].t1, part.pieces[i + 1].t0});
    pieces.insert(pieces.end(), part.pieces.begin(), part.pieces.end());
  });
  if (!told || pieces.empty()) return std::nullopt;

  const std::vector<double> corners = all->corners_between(std::min(t0, t1), std::max(t0, t1));
  // Segments in ascending order; what is enclosed of one begins just past a corner at its end (sample_curve).
  struct Part {
    double a, b;
    bool corner_a, corner_b;
    Steps steps;
  };
  CurveCuts out;
  out.gaps = std::move(gaps);
  std::vector<Part> level, next, done;
  std::vector<Jet> jets;
  const auto enclose = [&](LineProgram& line, std::span<const Part> parts) {
    const std::size_t n = parts.size();
    from.resize(n), to.resize(n), jets.resize(2 * n);
    for (std::size_t i = 0; i < n; ++i) {
      const double beside = (parts[i].b - parts[i].a) * kBeside;
      from[i] = parts[i].a + (parts[i].corner_a ? beside : 0), to[i] = parts[i].b - (parts[i].corner_b ? beside : 0);
    }
    line.jets(from, to, jets.data());
  };
  const auto steps_of = [&](const Part& p, std::size_t i, std::size_t n) {
    const Jet &x = jets[i], &y = jets[n + i];
    const double h = to[i] - from[i];
    Steps s = fewest_steps(x, y, h, tolerance, p.corner_a || p.corner_b);
    // Where no slope is known, at a corner or a root's end, the box that holds the curve holds the chord as well; and where
    // neither slope changes its sign, the curve stays in the box of its ends, whose diagonal is the chord.
    const auto monotone = [](const Interval& d) { return !d.empty() && !d.may_be_nan && (d.lo >= 0 || d.hi <= 0); };
    const auto across = [](const Interval& v) { return v.empty() || v.may_jump || v.may_be_nan ? std::numeric_limits<double>::infinity() : v.hi - v.lo; };
    const double wide = across(x.e.v), high = across(y.e.v);
    if (s.count > 1 && (std::hypot(wide, high) <= tolerance ||
                        (monotone(x.e.d) && monotone(y.e.d) && std::min(wide, high) <= tolerance && std::isfinite(wide + high))))
      s = {1, false};
    return s;
  };
  const auto cut = [&](const Part& p) {
    const std::span<const double> in = corners_between(corners, p.a, p.b);
    const std::size_t m = in.size(), k = m == 0 ? kCubicSplit : std::min<std::size_t>(m + 1, kCubicParts);
    double a = p.a;
    bool corner = p.corner_a;
    for (std::size_t j = 1; j < k; ++j) {
      const double b = m == 0 ? lerp(p.a, p.b, std::uint32_t(j), kCubicSplit) : in[m < kCubicParts ? j - 1 : j * m / k];
      if (!(a < b && b < p.b)) return false;  // two doubles too close to hold it
      next.push_back({a, b, corner, m > 0, {}});
      a = b, corner = m > 0;
    }
    next.push_back({a, p.b, corner, p.corner_b, {}});
    return true;
  };
  std::size_t asked = 0;
  for (std::size_t k = 0; k < pieces.size(); ++k) {
    const PlotPiece& piece = pieces[descending ? pieces.size() - 1 - k : k];
    if (!(piece.t0 < piece.t1)) {
      if (cuts.empty()) continue;
      out.t.insert(out.t.end(), 2, piece.t0);
      out.reached.insert(out.reached.end(), {CurveCuts::Reached::Starts, CurveCuts::Reached::Chord});
      continue;
    }
    const double beside = (piece.t1 - piece.t0) * kBeside;
    done.clear(), next.clear();
    if (!cut({piece.t0, piece.t1, corner_by(corners, piece.t0, beside), corner_by(corners, piece.t1, beside), {}})) return std::nullopt;
    while (!next.empty()) {
      std::swap(level, next);
      next.clear();
      const std::size_t n = level.size();
      if ((asked += n) > kCellSegments) return std::nullopt;
      enclose(*all, level);
      for (std::size_t i = 0; i < n; ++i) {
        level[i].steps = steps_of(level[i], i, n);
        // Steps between two doubles too close to hold them are not steps.
        const Part& p = level[i];
        if (p.steps.count > 1 && p.b - p.a <= 0x1p-40 * std::max(std::abs(p.a), std::abs(p.b))) return std::nullopt;
        if (p.steps.count <= kCubicParts) done.push_back(p);
        else if (!cut(p)) return std::nullopt;
      }
    }
    std::sort(done.begin(), done.end(), [](const Part& a, const Part& b) { return a.a < b.a; });
    // What the box costs: the steps that one value in it needs of the same segments.
    double here = 0, alone = 0;
    for (const Part& p : done) here += p.steps.count;
    if (!one) one = LineProgram::make(program, 0, middle, t0, t1);
    enclose(*one, done);
    for (std::size_t i = 0; i < done.size(); ++i) alone += std::min(done[i].steps.count, steps_of(done[i], i, done.size()).count);
    if (here > kCellVertices * alone + kCubicParts) return std::nullopt;
    if (descending) std::reverse(done.begin(), done.end());
    out.t.push_back(descending ? piece.t1 : piece.t0);
    out.reached.push_back(CurveCuts::Reached::Starts);
    for (const Part& p : done) {
      const double a = descending ? p.b : p.a, b = descending ? p.a : p.b;
      const std::uint32_t count = std::uint32_t(p.steps.count);
      if (p.steps.curved && (p.corner_a || p.corner_b)) {
        // Where a cubic's end is a corner, its slope is taken as far inside as what was enclosed begins.
        const double beside = (p.b - p.a) * kBeside, low = p.a + beside, high = p.b - beside;
        const std::uint32_t first = std::uint32_t(out.t.size()), last = first + count - 1;
        if (descending ? p.corner_b : p.corner_a) out.corners.push_back({first, false, descending ? high : low});
        if (descending ? p.corner_a : p.corner_b) out.corners.push_back({last, true, descending ? low : high});
      }
      for (std::uint32_t j = 1; j <= count; ++j) out.t.push_back(j == count ? b : lerp(a, b, j, count));
      out.reached.insert(out.reached.end(), count, p.steps.curved ? CurveCuts::Reached::Cubic : CurveCuts::Reached::Chord);
    }
  }
  return out;
}

std::optional<EvaluatedPath> draw_cuts(const Program& program, double t0, double t1, const CurveCuts& at,
                                       std::span<const double> reads, std::vector<double>* params) {
  EvaluatedPath out;
  // Points and slopes at the cuts, then slopes beside the corners.
  std::vector<double> t(at.t);
  for (const CurveCuts::Corner& c : at.corners) t.push_back(c.t);
  const std::size_t n = t.size();
  std::vector<double> xy(4 * n);
  Curve curve(program, t0, t1, 0, reads);
  if (const std::size_t m = at.gaps.size()) {
    std::vector<double> lo, hi;
    for (const auto& gap : at.gaps) lo.push_back(gap[0]), hi.push_back(gap[1]);
    std::vector<IntervalDual> over(2 * m);
    curve.enclose(lo, hi, over.data());
    for (std::size_t i = 0; i < m; ++i) {
      Mark here;
      mark(over[i].v, here), mark(over[m + i].v, here);
      if (!here.marked && !here.undefined) return std::nullopt;
    }
  }
  curve.knots(t, xy.data());
  VertexWriter put(out, params);
  const auto wild = [&](std::size_t i, std::size_t k) { return !std::isfinite(xy[k * n + i] + xy[(k + 1) * n + i]); };
  auto corner = at.corners.begin();
  for (std::size_t i = 0; i < at.t.size(); ++i) {
    const bool curved = at.reached[i] == CurveCuts::Reached::Cubic;
    // Where the slopes that it leaves the cut before it with, and comes to this one with, are.
    std::size_t from = i - 1, to = i;
    for (; corner != at.corners.end() && corner->cubic == i; ++corner)
      (corner->comes ? to : from) = at.t.size() + std::size_t(corner - at.corners.begin());
    if (wild(i, 0) || (curved && (wild(from, 2) || wild(to, 2)))) return std::nullopt;
    if (at.reached[i] == CurveCuts::Reached::Starts) put.lift();
    const double leaves[2] = {curved ? xy[2 * n + from] : 0, curved ? xy[3 * n + from] : 0};
    put({at.t[i], {xy[i], xy[n + i]}, {xy[2 * n + to], xy[3 * n + to]}}, curved ? leaves : nullptr);
  }
  return out;
}

}  // namespace palladion::eval
