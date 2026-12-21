#include "palladion/eval/plot.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

#include "polyline.h"

namespace palladion::eval {

PlotBreaks plot_breaks(const Program& program, double t0, double t1, const Box& context,
                       const PlotBreakOptions& options) {
  PlotBreaks out;
  const double resolution = options.resolution > 0 ? options.resolution : (t1 - t0) * 0x1p-32;
  std::vector<Interval> params(context.params.begin(), context.params.end());
  if (params.empty()) params.resize(1);
  std::vector<Interval> values(program.output_count());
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
    params[0] = Interval::of(r.t0, r.t1);
    program.evaluate(Box{context.time, context.inputs, params, context.reads}, values);
    ++evaluations;
    bool undefined = false, marked = false;
    for (const Interval& v : values) {
      undefined |= v.empty();
      marked |= v.may_jump || v.may_be_nan;
    }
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
// finer than the budget reaches) leaves the path incomplete, as does one met after
// the budget is spent, which is not probed, and a break search that ran out of
// budget. The visits are depth-first in a fixed order, so where the
// sampling stops is a function of the curve and the tolerance alone. A probe of the
// midpoint off the chord by more than the tolerance splits at once: no certificate
// can hold there.
EvaluatedPath sample_curve(const Program& program, double t0, double t1, double seconds,
                           std::span<const double> inputs, std::span<const double> reads, double tolerance,
                           std::vector<double>* params, std::span<const double> cuts) {
  EvaluatedPath out;
  if (params) params->clear();
  auto at = [&](double t, double xy[2]) {
    const double param[1] = {t};
    program.evaluate(Point{seconds, inputs, param, reads}, std::span<double>(xy, 2));
  };
  std::vector<Interval> input_box, read_box;
  for (double v : inputs) input_box.push_back(Interval::point(v));
  for (double v : reads) read_box.push_back(Interval::point(v));  // a read at an instant is a point (AD6)
  const Interval none[1] = {};
  // A descending range is drawn in its own direction, as a SampledCurve's is.
  const bool descending = t1 < t0;
  const Box box{Interval::point(seconds), input_box, none, read_box};
  PlotBreaks breaks;
  retained_spans(t0, t1, cuts, [&](double lo, double hi) {
    auto part = plot_breaks(program, lo, hi, box);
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

  struct Sample {
    double t, xy[2];
  };
  auto probe = [&](double t) {
    Sample x;
    x.t = t;
    at(t, x.xy);
    return x;
  };
  // A point's distance from the chord ab (from a when the chord is a point).
  auto off = [](const Sample& a, const Sample& b, const Sample& q) {
    const double dx = b.xy[0] - a.xy[0], dy = b.xy[1] - a.xy[1];
    const double ex = q.xy[0] - a.xy[0], ey = q.xy[1] - a.xy[1];
    const double length = std::hypot(dx, dy);
    return length > 0 ? std::abs(dx * ey - dy * ex) / length : std::hypot(ex, ey);
  };
  Interval range[1];
  IntervalDual enclosure[2];
  // Whether the chord ab is within the tolerance of the curve between a and b.
  auto certified = [&](const Sample& a, const Sample& b) {
    for (int j = 0; j < 2; ++j)
      if (!std::isfinite(a.xy[j]) || !std::isfinite(b.xy[j])) return false;
    const double lo = std::min(a.t, b.t), hi = std::max(a.t, b.t), h = hi - lo;
    range[0] = Interval::of(lo, hi);
    program.evaluate(Box{Interval::point(seconds), input_box, range, read_box}, std::span<IntervalDual>(enclosure, 2));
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
  };
  PolylineWriter writer{out};
  // A vertex and its parameter, where the writer keeps the point (a point that is not finite
  // is left out, and starts a new run).
  auto put = [&](const Sample& s) {
    const std::size_t before = out.verbs.size();
    writer.point(s.xy[0], s.xy[1]);
    if (params && out.verbs.size() != before) params->push_back(s.t);
  };
  std::uint32_t visits = 0;  // segments visited in the current piece
  std::function<void(const Sample&, const Sample&, int)> segment = [&](const Sample& a, const Sample& b, int depth) {
    if (visits == kCurveBudget) {  // the piece's budget is spent: nothing more is probed
      out.complete = false;
      put(b);
      return;
    }
    ++visits;
    const Sample m = probe(a.t + (b.t - a.t) * 0.5);
    if (!(off(a, b, m) > tolerance) && certified(a, b)) {
      put(b);
      return;
    }
    if (depth < kCurveDepth && a.t != m.t && m.t != b.t) {
      segment(a, m, depth + 1);
      segment(m, b, depth + 1);
      return;
    }
    out.complete = false;
    put(b);
  };
  for (std::size_t k = 0; k < breaks.pieces.size(); ++k) {
    const PlotPiece& piece = breaks.pieces[descending ? breaks.pieces.size() - 1 - k : k];
    if (!(piece.t0 < piece.t1)) {
      // A declared endpoint isolated by a trim or automatic break: a dot, as in undashed_cut.
      // The uncut degenerate domain keeps its original empty sampling.
      if (!cuts.empty()) {
        writer.lift();
        const Sample dot = probe(piece.t0);
        put(dot);
        put(dot);
      }
      continue;
    }
    const double from = descending ? piece.t1 : piece.t0, to = descending ? piece.t0 : piece.t1;
    std::vector<Sample> samples(kCurveSegments + 1);
    for (std::uint32_t i = 0; i <= kCurveSegments; ++i) {
      samples[i].t = i == kCurveSegments ? to : lerp(from, to, i, kCurveSegments);
      at(samples[i].t, samples[i].xy);
    }
    writer.lift();
    put(samples[0]);
    visits = 0;
    for (std::uint32_t i = 0; i < kCurveSegments; ++i) segment(samples[i], samples[i + 1], 0);
  }
  return out;
}

}  // namespace palladion::eval
