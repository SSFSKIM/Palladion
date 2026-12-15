#include "palladion/render/exprnodes/cost.h"

#include <algorithm>

namespace palladion::render::exprnodes {

namespace bound {
std::uint64_t estimate_ps(const Cost& cost, const std::vector<Count>& counts, std::uint64_t extent, std::uint64_t e) {
  std::uint64_t t = cost.fixed_ps + cost.unit_ps * e;
  for (const auto& [name, ps] : cost.counts) {
    auto it = std::find_if(counts.begin(), counts.end(), [&](const Count& c) { return c.name == name; });
    if (it == counts.end()) continue;
    const std::uint64_t per = it->worst ? *it->worst
                                        : (extent ? (it->total + extent - 1) / extent * kCostMargin : it->total);
    t += ps * std::min(it->total, e * per);
  }
  return t;
}
}  // namespace bound

namespace {
std::uint64_t main_groups(const StreamsLayout& l) { return (std::uint64_t(l.count) + expr::abi::kGroupSize - 1) / expr::abi::kGroupSize; }
std::uint64_t seam_groups(const StreamsLayout& l) {
  // The seam's dispatches are recorded where there is a seam word (abi.h): (u + v) pairs a step, one word a group.
  return l.seam_words;
}
std::uint64_t per_step(Pass p, const StreamsLayout& l) { return main_groups(l) + (p == Pass::Evaluate ? 0 : seam_groups(l)); }
}  // namespace

Coefficients coefficients(gpu::DeviceClass, Evaluator) {
  // Unmeasured on every class (the table's rows, until the mini's timed sweep fills apple_tile's).
  return Coefficients{};
}

bound::Cost cost_of(Pass p, const Coefficients& c) {
  bound::Cost k;
  k.fixed_ps = c.fixed_ps;
  k.unit_ps = c.group_ps[int(p)];
  if (p == Pass::Evaluate) k.counts = {{kEvaluations, c.operation_ps}};
  return k;
}

bound::CutAxis axis_of(Pass p) { return {p == Pass::Evaluate ? kGroups : kGroupsSeam, 1, std::nullopt}; }

std::vector<bound::Count> counts_of(const StreamsLayout& l, std::uint64_t operations) {
  const std::uint64_t g = main_groups(l), s = seam_groups(l);
  return {{kGroups, g * l.steps, std::nullopt},
          {kGroupsSeam, (g + s) * l.steps, std::nullopt},
          {kEvaluations, std::uint64_t(l.count) * l.steps * operations, expr::abi::kGroupSize * operations}};
}

std::uint64_t extent(Pass p, const StreamsLayout& l) { return per_step(p, l) * l.steps; }

std::vector<Rect> rects(Pass p, const StreamsLayout& l, std::uint64_t begin, std::uint64_t end) {
  std::vector<Rect> out;
  const std::uint64_t n = per_step(p, l), g = main_groups(l);
  end = std::min(end, n * l.steps);
  if (n == 0 || begin >= end) return out;
  // One dispatch's range [lo, hi) of a grid with `width` groups a step, offset `at` inside each step's units.
  const auto cover = [&](bool seam, std::uint64_t at, std::uint64_t width) {
    if (width == 0) return;
    // Per step s, the units [s n + at, s n + at + width) intersected with [begin, end).
    const std::uint64_t s0 = begin / n, s1 = (end - 1) / n;
    std::uint64_t run_first = 0, run_steps = 0;  // a run of steps whose whole grid row is covered
    const auto flush = [&] {
      if (run_steps) out.push_back({seam, 0, std::uint32_t(width), std::uint32_t(run_first), std::uint32_t(run_steps)});
      run_steps = 0;
    };
    for (std::uint64_t s = s0; s <= s1; ++s) {
      const std::uint64_t lo = std::max(begin, s * n + at), hi = std::min(end, s * n + at + width);
      if (lo >= hi) {
        flush();
        continue;
      }
      if (lo == s * n + at && hi == s * n + at + width) {
        if (!run_steps) run_first = s;
        ++run_steps;
        continue;
      }
      flush();
      out.push_back({seam, std::uint32_t(lo - s * n - at), std::uint32_t(hi - lo), std::uint32_t(s), 1});
    }
    flush();
  };
  cover(false, 0, g);
  if (p != Pass::Evaluate) cover(true, g, seam_groups(l));
  return out;
}

CutPlan cut(Pass p, const StreamsLayout& l, const std::vector<bound::Count>& counts, Cut how, const Coefficients& c,
            std::uint64_t bound_ps) {
  CutPlan plan;
  const std::uint64_t e = extent(p, l);
  if (e == 0) return plan;
  std::uint64_t step = e;
  if (how == Cut::Finest) {
    step = 1;
  } else if (how == Cut::Bound) {
    const bound::Cost k = cost_of(p, c);
    if (bound::estimate_ps(k, counts, e, 1) > bound_ps) {
      static const char* names[] = {"evaluate", "fix-up", "flags"};
      plan.error = std::string("the expression ") + names[int(p)] +
                   " pass is estimated over the bound on one dispatch at its finest chunk (one workgroup of one step)";
      return plan;
    }
    // The largest chunk within the bound, by bisection on the monotone estimate.
    std::uint64_t lo = 1, hi = e;
    while (lo < hi) {
      const std::uint64_t mid = lo + (hi - lo + 1) / 2;
      if (bound::estimate_ps(k, counts, e, mid) <= bound_ps) lo = mid;
      else hi = mid - 1;
    }
    step = lo;
  }
  const std::uint64_t n = (e + step - 1) / step;
  for (std::uint64_t b = 0, i = 0; b < e; b += step, ++i)
    plan.chunks.push_back({b, std::min(e, b + step), std::uint32_t(i), std::uint32_t(n)});
  return plan;
}

}  // namespace palladion::render::exprnodes
