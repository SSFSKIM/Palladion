#pragma once
#include "forecast.h"
#include "../src/pool_bounds.h"

namespace palladion::render::view3d::testing {
using Count = std::uint64_t;

// Only for an initial node miss. No edge verdict follows from this.
inline Count cold_edges(Count pixels, Count nodes, Count deferred) {
  // Both signals describe the same missing work: pixels in queues
  // that overflowed, and refused links expressed in minimum deep
  // stacks. Take the larger, not their sum. Cap by the original
  // projection for very long lists concentrated in a few pixels.
  const Count spill = nodes > pixels ? (nodes - pixels + 8) / 9 : 0;
  const Count allowance = std::min({pixels, (nodes + 15) / 16 + deferred, std::max(spill, deferred)});
  return std::max(pixels / 16, testing::forecast_records(allowance, 0, 1, pixels));
}

// Requested-count control, before merging into the sizing table. Both
// inputs use 0 for absent. A retry verdict wins over table history by
// role; in particular, a real edge demand cannot be enlarged by a hint.
// An earlier frame can disqualify a proposal but never supply evidence
// for one. Return 0 to omit this hint, not to clear any existing value.
inline Count edge_hint(PoolLimits limits, PoolLimits::Records observed, PoolLimits::Records history) {
  if (observed[1] || observed[0] <= limits.pixels || observed[0] > UINT32_MAX / 8) return 0;
  Count deferred = 0;
  for (unsigned i = 2; i < observed.size(); ++i)
    deferred = std::min(limits.pixels, deferred + std::min(limits.pixels, observed[i]));
  const Count hint = cold_edges(limits.pixels, observed[0], deferred);
  if (history[1] >= hint) return 0;
  auto effective = history;
  for (unsigned i = 0; i < observed.size(); ++i)
    if (observed[i]) effective[i] = observed[i];
  effective[1] = hint;
  return limits.fit(effective) ? hint : 0;
}
}  // namespace palladion::render::view3d::testing
