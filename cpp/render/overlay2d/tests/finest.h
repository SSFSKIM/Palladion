// The resolve's estimate on the CPU, from a section's Work, as N3's lowering computes it (instance.cpp's cut: PassCut
// over the declared Cost and the node's counts): the finest chunk's estimate (one group, at the heaviest of each count),
// the most groups one chunk holds within a bound, and the chunk count. Test-only: pld-overlay2d-strips --estimate reads
// it over the corpus, and the tests check it against the instance.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>

#include "palladion/graph/exec.h"
#include "palladion/graph/instance.h"
#include "palladion/render/overlay2d/cost.h"

namespace palladion::render::overlay2d::test {

struct Cut {
  graph::PassCut cut;
  std::uint64_t finest_ps = 0;  // one dispatch of one group (N3's single(1)): what apple_tile refuses above the bound
  std::uint64_t most = 1;       // groups one chunk holds within the bound
  std::uint64_t chunks = 1;     // the lowering's chunk count (1 for an empty section: one chunk of nothing)
  bool over = false;            // finest_ps above the bound
  std::string error;            // a count the Cost names that counts() does not give
};

inline Cut cut_of(const graph::Cost& cost, const Work& w, std::uint64_t bound_ps) {
  Cut r;
  const auto all = counts(w);
  const std::uint64_t extent = all.front().total;
  graph::PassCut& c = r.cut;
  c.axis = graph::PassCut::Axis::Own;
  c.extent = extent;
  c.estimated = true;
  c.fixed_ps = cost.fixed_ps;
  c.unit_ps = cost.unit_ps;
  c.dispatches = cost.dispatches;
  for (const auto& [name, ps] : cost.counts) {
    const auto n = std::find_if(all.begin(), all.end(), [&](const graph::Count& k) { return k.name == name; });
    if (n == all.end()) {
      r.error = "the cost names '" + name + "', which counts() does not give";
      return r;
    }
    const std::uint64_t e = std::max<std::uint64_t>(extent, 1);
    using U = unsigned __int128;
    const std::uint64_t per_unit =
        n->worst ? *n->worst
                 : std::uint64_t(std::min<U>((U(n->total) * graph::kCostMargin + e - 1) / e, U(UINT64_MAX)));
    c.terms.push_back({ps, n->total, per_unit, n->per_dispatch});
  }
  const std::uint64_t ext = std::max<std::uint64_t>(extent, 1);
  r.finest_ps = c.single(std::min<std::uint64_t>(1, extent));
  r.over = r.finest_ps > bound_ps;
  if (r.over) return r;
  std::uint64_t lo = 1, hi = ext;  // at(lo) is within the bound
  while (lo < hi) {
    const std::uint64_t mid = lo + (hi - lo + 1) / 2;
    if (c.single(std::min(mid, extent)) <= bound_ps) lo = mid;
    else hi = mid - 1;
  }
  r.most = lo;
  r.chunks = (ext + lo - 1) / lo;
  return r;
}

}  // namespace palladion::render::overlay2d::test
