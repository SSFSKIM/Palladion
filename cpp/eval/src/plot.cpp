#include "palladion/eval/plot.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

#include "expr_line.h"
#include "polyline.h"

namespace palladion::eval {

namespace {

/// plot_breaks, its interval evaluation given: `marks(a, b, undefined, marked)` over [a, b].
PlotBreaks break_search(double t0, double t1, const PlotBreakOptions& options, auto&& marks) {
  PlotBreaks out;
  const double resolution = options.resolution > 0 ? options.resolution : (t1 - t0) * 0x1p-32;
  std::uint32_t evaluations = 0;

  auto keep = [&](double a, double b) {
    if (!out.pieces.empty() && out.pieces.back().t1 == a)
      out.pieces.back().t1 = b;
    else
      out.pieces.push_back({a, b});
  };
  // Depth first, left before right, so pieces come out in order.
  std::vector<PlotPiece> stack{{t0, t1}};
  while (!stack.empty()) {
    if (evaluations >= options.budget) {  // ranges remain unresolved
      out.truncated = true;
      break;
    }
    const PlotPiece r = stack.back();
    stack.pop_back();
    bool undefined = false, marked = false;
    marks(r.t0, r.t1, undefined, marked);
    ++evaluations;
    if (undefined) continue;
    if (!marked) {
      keep(r.t0, r.t1);
      continue;
    }
    if (r.t1 - r.t0 <= resolution) continue;  // a break
    const double mid = r.t0 + (r.t1 - r.t0) * 0.5;
    if (!(r.t0 < mid && mid < r.t1)) continue;  // no double between: a break at this width
    stack.push_back({mid, r.t1});
    stack.push_back({r.t0, mid});
  }
  return out;
}

void mark(const Interval& v, bool& undefined, bool& marked) {
  undefined |= v.empty();
  marked |= v.may_jump || v.may_be_nan;
}

}  // namespace

PlotBreaks plot_breaks(const Program& program, double t0, double t1, const Box& context,
                       const PlotBreakOptions& options) {
  std::vector<Interval> params(context.params.begin(), context.params.end());
  if (params.empty()) params.resize(1);
  std::vector<Interval> values(program.output_count());
  return break_search(t0, t1, options, [&](double a, double b, bool& undefined, bool& marked) {
    params[0] = Interval::of(a, b);
    program.evaluate(Box{context.time, params, context.reads}, values);
    for (const Interval& v : values) mark(v, undefined, marked);
  });
}

namespace {

/// Sample i of n uniform steps from a to b (i = n is b only up to rounding: callers pass b itself).
double lerp(double a, double b, std::uint32_t i, std::uint32_t n) { return a + (b - a) * (double(i) / double(n)); }

constexpr std::uint32_t kCurveSegments = 64;      // uniform segments per continuous piece
constexpr int kCurveDepth = 60;                   // bisections of a segment at most: deeper than a pole needs
constexpr std::uint32_t kCurveBudget = 1u << 17;  // segment visits per piece at most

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
};
struct Segment {
  Sample a, b;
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

 private:
  const Program& program_;
  std::optional<LineProgram> line_;
  double seconds_;
  std::span<const double> reads_;
  std::vector<Interval> read_box_;
};

/// A point's distance from the chord ab (from a when the chord is a point).
double off(const Sample& a, const Sample& b, const Sample& q) {
  const double dx = b.xy[0] - a.xy[0], dy = b.xy[1] - a.xy[1];
  const double ex = q.xy[0] - a.xy[0], ey = q.xy[1] - a.xy[1];
  const double length = std::hypot(dx, dy);
  return length > 0 ? std::abs(dx * ey - dy * ex) / length : std::hypot(ex, ey);
}

/// Whether the chord ab, of finite ends, is within `tolerance` of the curve between a and b, by the
/// enclosures of x and y over that range (above sample_curve).
bool certified(const Sample& a, const Sample& b, const IntervalDual (&enclosure)[2], double tolerance) {
  const double h = std::max(a.t, b.t) - std::min(a.t, b.t);
  for (const IntervalDual& e : enclosure)
    if (e.v.empty() || e.v.may_jump || e.v.may_be_nan) return false;
  // The chord, from the lower parameter's end.
  const Sample &p = a.t < b.t ? a : b, &q = a.t < b.t ? b : a;
  const double cx = q.xy[0] - p.xy[0], cy = q.xy[1] - p.xy[1], length = std::hypot(cx, cy);
  // The value box: the curve lies in the box the value enclosures span, and a
  // box's farthest point from the chord (a convex set) is one of its corners.
  const Interval &bx = enclosure[0].v, &by = enclosure[1].v;
  if (std::isfinite(bx.lo) && std::isfinite(bx.hi) && std::isfinite(by.lo) && std::isfinite(by.hi)) {
    double farthest = 0;
    for (double x : {bx.lo, bx.hi})
      for (double y : {by.lo, by.hi}) {
        const double ex = x - p.xy[0], ey = y - p.xy[1];
        const double along = length > 0 ? std::clamp((ex * cx + ey * cy) / (length * length), 0.0, 1.0) : 0.0;
        farthest = std::max(farthest, std::hypot(ex - along * cx, ey - along * cy));
      }
    if (farthest <= tolerance) return true;
  }
  // The derivative-based certificates need a derivative enclosure; the value box
  // above does not (a length through the origin holds 0 x inf in its derivative).
  for (const IntervalDual& e : enclosure)
    if (e.d.empty() || e.d.may_be_nan) return false;
  const Interval &dx = enclosure[0].d, &dy = enclosure[1].d;
  // The mean-value bound, where the derivative's enclosure is finite.
  double mean_value = std::numeric_limits<double>::infinity();
  const bool bounded = std::isfinite(dx.lo) && std::isfinite(dx.hi) && std::isfinite(dy.lo) && std::isfinite(dy.hi);
  if (bounded && length > 0) {
    const double ux = cx / length, uy = cy / length;
    const double across = tent(sum(scaled(dx, -uy), scaled(dy, ux)), h);
    const Interval speed = sum(scaled(dx, ux), scaled(dy, uy));
    const double along = speed.lo >= 0 ? 0 : tent(Interval::of(speed.lo - length / h, speed.hi - length / h), h);
    mean_value = std::hypot(across, along);
  } else if (bounded) {
    mean_value = std::hypot(tent(dx, h), tent(dy, h));
  }
  if (mean_value <= tolerance) return true;
  auto monotone = [](const Interval& d) { return d.lo >= 0 || d.hi <= 0; };
  if (monotone(dx) && monotone(dy)) {
    const double w = std::abs(cx), v = std::abs(cy);
    return w == 0 || v == 0 || w * v / std::hypot(w, v) <= tolerance;
  }
  return false;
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
// visit). A segment still uncertified when one of these stops it (an oscillation
// finer than the budget reaches) leaves the path incomplete, as do those of a round of
// bisection that would pass the budget, which are not probed, and a break search that ran
// out of budget. A piece is bisected round by round, each round's points and enclosures
// asked for together (expr_line.h), so where the sampling stops is a function of the
// curve and the tolerance alone. A probe of the
// midpoint off the chord by more than the tolerance splits at once: no certificate
// can hold there.
EvaluatedPath sample_curve(const Program& program, double t0, double t1, double seconds,
                           std::span<const double> reads, double tolerance, std::vector<double>* params,
                           std::span<const double> cuts) {
  EvaluatedPath out;
  if (params) params->clear();
  Curve curve(program, t0, t1, seconds, reads);
  // A descending range is drawn in its own direction, as a SampledCurve's is.
  const bool descending = t1 < t0;
  PlotBreaks breaks;
  retained_spans(t0, t1, cuts, [&](double lo, double hi) {
    auto part = break_search(lo, hi, {}, [&](double a, double b, bool& undefined, bool& marked) {
      IntervalDual e[2];
      curve.enclose({&a, 1}, {&b, 1}, e);
      for (const IntervalDual& v : e) mark(v.v, undefined, marked);
    });
    if (part.truncated) out.complete = false;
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
  });

  PolylineWriter writer{out};
  // A vertex and its parameter, where the writer keeps the point (a point that is not finite
  // is left out, and starts a new run).
  auto put = [&](const Sample& s) {
    const std::size_t before = out.verbs.size();
    writer.point(s.xy[0], s.xy[1]);
    if (params && out.verbs.size() != before) params->push_back(s.t);
  };
  std::vector<double> ts, xy, lo, hi;
  std::vector<IntervalDual> enclosures;
  auto probe = [&](std::span<const double> t, std::vector<Sample>& to) {
    xy.resize(2 * t.size());
    curve.points(t, xy.data());
    to.resize(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) to[i] = {t[i], {xy[i], xy[t.size() + i]}};
  };
  std::vector<Sample> middles, kept;
  std::vector<Segment> level, next, asked;
  std::vector<std::uint32_t> asked_at;
  std::vector<std::uint8_t> holds;
  for (std::size_t k = 0; k < breaks.pieces.size(); ++k) {
    const PlotPiece& piece = breaks.pieces[descending ? breaks.pieces.size() - 1 - k : k];
    if (!(piece.t0 < piece.t1)) {
      // A declared endpoint isolated by a trim or automatic break: a dot, as in undashed_cut.
      // The uncut degenerate domain keeps its original empty sampling.
      if (!cuts.empty()) {
        writer.lift();
        std::vector<Sample> dot;
        probe({&piece.t0, 1}, dot);
        put(dot[0]);
        put(dot[0]);
      }
      continue;
    }
    const double from = descending ? piece.t1 : piece.t0, to = descending ? piece.t0 : piece.t1;
    ts.resize(kCurveSegments + 1);
    for (std::uint32_t i = 0; i <= kCurveSegments; ++i)
      ts[i] = i == kCurveSegments ? to : lerp(from, to, i, kCurveSegments);
    probe(ts, middles);
    writer.lift();
    put(middles[0]);
    level.clear();
    for (std::uint32_t i = 0; i < kCurveSegments; ++i) level.push_back({middles[i], middles[i + 1]});
    kept.clear();
    // Level by level: every segment not yet certified is probed at its middle, then those whose
    // middle is near the chord are certified, then the rest are cut at it. Each segment's end is
    // a vertex once the segment is done with; their parameters put them in order.
    std::size_t visits = 0;
    for (int depth = 0; !level.empty(); ++depth) {
      if (visits + level.size() > kCurveBudget) {  // the piece's budget is spent: nothing more is probed
        out.complete = false;
        for (const Segment& s : level) kept.push_back(s.b);
        break;
      }
      visits += level.size();
      ts.resize(level.size());
      for (std::size_t i = 0; i < level.size(); ++i) ts[i] = level[i].a.t + (level[i].b.t - level[i].a.t) * 0.5;
      probe(ts, middles);
      asked_at.clear(), lo.clear(), hi.clear();
      for (std::size_t i = 0; i < level.size(); ++i) {
        const Segment& s = level[i];
        if (off(s.a, s.b, middles[i]) > tolerance) continue;
        if (!std::isfinite(s.a.xy[0]) || !std::isfinite(s.a.xy[1]) || !std::isfinite(s.b.xy[0]) || !std::isfinite(s.b.xy[1]))
          continue;
        asked_at.push_back(static_cast<std::uint32_t>(i));
        lo.push_back(std::min(s.a.t, s.b.t)), hi.push_back(std::max(s.a.t, s.b.t));
      }
      enclosures.resize(2 * lo.size());
      if (!lo.empty()) curve.enclose(lo, hi, enclosures.data());
      holds.assign(level.size(), 0);
      for (std::size_t j = 0; j < asked_at.size(); ++j)
        holds[asked_at[j]] = certified(level[asked_at[j]].a, level[asked_at[j]].b, {enclosures[j], enclosures[lo.size() + j]}, tolerance);
      next.clear();
      for (std::size_t i = 0; i < level.size(); ++i) {
        const Segment& s = level[i];
        const Sample& m = middles[i];
        if (!holds[i] && depth < kCurveDepth && s.a.t != m.t && m.t != s.b.t) {
          next.push_back({s.a, m});
          next.push_back({m, s.b});
          continue;
        }
        if (!holds[i]) out.complete = false;
        kept.push_back(s.b);
      }
      std::swap(level, next);
    }
    std::sort(kept.begin(), kept.end(),
              [&](const Sample& a, const Sample& b) { return descending ? b.t < a.t : a.t < b.t; });
    for (const Sample& s : kept) put(s);
  }
  return out;
}

}  // namespace palladion::eval
