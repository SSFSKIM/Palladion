#pragma once
#include <algorithm>
#include <cstdint>

namespace palladion::render::view3d::testing {

// Advisory records, never retry evidence. n is a position's accepted
// maximum, prior the adjacent earlier one (0 if absent), lag the positive
// distance to the target. Only cheap ticket roles supply an active page
// minimum and grow their base margin with lag. Zero means omit the hint.
inline std::uint64_t forecast_records(std::uint64_t n, std::uint64_t prior, std::uint64_t lag,
                                      std::uint64_t limit, std::uint64_t page = 0) {
  if (!n || !lag || n > limit) return 0;
  // A position gap can be much larger than the in-flight window.
  // Bound the rise before doubling; each other product is 64 x 64.
  using Wide = unsigned __int128;
  const Wide rise = prior && prior < n ? n - prior : 0;
  const Wide base = (Wide(n) * (page ? lag : 1) + 15) / 16;
  const Wide trend = 2 * std::min<Wide>(limit, rise * lag);
  const Wide margin = std::max(base, std::min((Wide(n) * lag + 3) / 4, trend));
  return std::uint64_t(std::min<Wide>(limit, std::max<Wide>(page, n + margin)));
}

}  // namespace palladion::render::view3d::testing
