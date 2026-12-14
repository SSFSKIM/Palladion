#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace palladion::render::view3d::tail {
using U = std::uint32_t;
using Time = std::uint64_t;
using Counts = std::array<U, 4>;

struct Rates {
  Time fixed;
  std::array<Time, 4> group;
};

// All offsets and counts are tickets, NOT bump words. The caller checks
// the combined ticket store fits 32-bit word addressing before recording.
struct Page { U bucket, first, count; };
struct Reservation {
  Counts tickets{}, quantum{};
  Time max_ps = 0;

  U pages(U k) const { return tickets[k] ? 1 + (tickets[k] - 1) / quantum[k] : 0; }

  U bands() const {
    U n = 0;
    for (U k = 0; k < tickets.size(); ++k) n += pages(k);
    return std::max(1u, n);
  }

  Page page(U rep) const {
    U base = 0;
    for (U k = 0; k < tickets.size(); ++k) {
      if (rep < pages(k)) {
        const U start = rep * quantum[k];
        return {k, base + start, std::min(quantum[k], tickets[k] - start)};
      }
      rep -= pages(k);
      base += tickets[k];
    }
    return {};  // all queues empty: the argument writer emits (0,1,1)
  }
};

// An earlier frame's allocation cannot force a too-expensive dispatch.
// A queue whose single group cannot fit gets zero capacity; a real
// request is then observable at judgement, even when no ticket fit.
// Only Apple has a hard limit. With an advisory bound, keep at least
// one group per live class so N3 reports an overage but can still run.
inline Reservation reserve(const Rates& rates, Time bound, U device_limit, Counts requested, bool hard = true) {
  Reservation r;
  r.max_ps = rates.fixed;
  for (U k = 0; k < requested.size(); ++k) {
    U q = std::min(device_limit, requested[k]);
    if (bound) {
      const Time available = bound > rates.fixed ? bound - rates.fixed : 0;
      q = U(std::min<Time>(q, std::max<Time>(hard ? 0 : 1, available / rates.group[k])));
    }
    r.quantum[k] = q;
    r.tickets[k] = q ? requested[k] : 0;
    r.max_ps = std::max(r.max_ps, rates.fixed + q * rates.group[k]);
  }
  return r;
}

}  // namespace palladion::render::view3d::tail
