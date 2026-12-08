#include "palladion/eval/plot.h"

#include <cmath>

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

}  // namespace palladion::eval
