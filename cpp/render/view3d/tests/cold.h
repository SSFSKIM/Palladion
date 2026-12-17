#pragma once
#include "forecast.h"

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
}  // namespace palladion::render::view3d::testing
