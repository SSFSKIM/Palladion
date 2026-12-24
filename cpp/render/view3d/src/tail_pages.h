#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace palladion::render::view3d::tail {
using U = std::uint32_t;
using Time = std::uint64_t;
using Counts = std::array<U, 4>;

// One start per ticket queue, following two pixel planes. On a very
// small raster allow at least one large-class group to use those words.
inline constexpr std::uint64_t key_words = 5 * 4096;
inline std::uint64_t scratch_words(std::uint64_t pixels) { return std::max(2 * pixels, key_words); }

struct Rates {
  Time fixed;
  std::array<Time, 4> group;
  Time visit = 0;  // one link

  // Both limits are in ps, including one dispatch's fixed cost; zero is unbounded.
  Time groups_within(Time limit, U k) const {
    if (!limit) return UINT64_MAX;
    return limit > fixed ? (limit - fixed) / group[k] : 0;
  }
};

// Provisional envelopes: one visit per link for gather and fold, plus
// two reads per pair in each sorting stage. A visit bundles four samples.
// Throughput is NOT a bound on a lone dependent chain; calibrate both.
inline Rates rates(bool apple) {
  const Time visit = apple ? 3000 : 600;
  Rates result{apple ? 6'500'000u : 8'000'000u, {}, visit};
  constexpr U levels[] = {5, 7, 9, 12};
  for (U k = 0; k < 4; ++k) {
    const U n = levels[k];
    result.group[k] = visit * (1u << n) * (2 + n * (n + 1) / 2);
  }
  return result;
}

// One sparse first page, also charged when a forecast omits a class.
inline U initial(const Rates& cost, Time bound, U limit, std::uint64_t pixels, U k) {
  const Time cold = bound > cost.fixed ? (bound - cost.fixed) / cost.group[k] : limit;
  constexpr U shift[] = {5, 9, 13, 17};
  return U(std::min<Time>({limit, std::max<Time>(1, cold), 1 + ((pixels - 1) >> shift[k])}));
}

// The tickets of lists of at most eight links, eight pixels to a group, in a queue and pages of their own.
inline constexpr U lists_a_group = 8;
// First as many as a quarter of the pixels: a train behind glass covers a fifth at every size of the picture.
inline std::uint64_t initial_lists(std::uint64_t pixels) { return 1 + (pixels - 1) / 4; }

// All offsets and counts are tickets, NOT bump words. The caller checks
// the combined ticket store fits 32-bit word addressing before recording.
struct Page { U bucket, first, count; };
struct Reservation {
  Counts tickets{}, quantum{};
  Time max_ps = 0;

  U pages(U k) const { return tickets[k] ? 1 + (tickets[k] - 1) / quantum[k] : 0; }

  U pages() const {
    U n = 0;
    for (U k = 0; k < tickets.size(); ++k) n += pages(k);
    return n;
  }
  U bands() const { return std::max(1u, pages()); }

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

struct ListPages {
  U tickets = 0, quantum = 0;

  static constexpr U bucket = 4;  // after the classes
  // Eight links a pixel, and as much again as one for the pixel itself.
  static Time group_ps(const Rates& r) { return r.visit * lists_a_group * 9; }
  U pages() const { return tickets ? 1 + (tickets - 1) / quantum : 0; }
  Page page(U rep) const { return {bucket, rep * quantum, std::min(quantum, tickets - rep * quantum)}; }
  Time work_ps(const Rates& r) const { return (quantum + lists_a_group - 1) / lists_a_group * group_ps(r); }
};
inline ListPages list_pages(const Rates& rates, Time target, U device_limit, std::uint64_t tickets) {
  Time groups = device_limit;
  if (target) groups = std::clamp<Time>(target > rates.fixed ? (target - rates.fixed) / ListPages::group_ps(rates) : 0, 1, groups);
  return {U(tickets), U(std::min<std::uint64_t>(tickets, groups * lists_a_group))};
}

// Every page of a view, as the argument writer numbers them: the classes' and then the short lists', of which there is
// always one. Classes without a ticket have no page here, not Reservation::bands' empty one.
struct Tickets {
  Reservation deep;
  ListPages lists;

  U bands() const { return deep.pages() + lists.pages(); }
  Page page(U rep) const {
    const U before = deep.pages();
    if (rep < before) return deep.page(rep);
    auto page = lists.page(rep - before);
    for (const U n : deep.tickets) page.first += n;
    return page;
  }
};

// The target sets page length, not whether a requested class may run.
// A single indivisible group can exceed the target but not the ceiling.
inline Reservation reserve(const Rates& rates, Time target, U device_limit, Counts requested,
                           Time ceiling, U large_limit = UINT32_MAX) {
  Reservation r;
  r.max_ps = rates.fixed;
  for (U k = 0; k < requested.size(); ++k) {
    U q = std::min(device_limit, requested[k]);
    if (k == 3) q = std::min(q, large_limit);
    q = U(std::min<Time>({q, rates.groups_within(ceiling, k), std::max<Time>(1, rates.groups_within(target, k))}));
    r.quantum[k] = q;
    r.tickets[k] = q ? requested[k] : 0;
    r.max_ps = std::max(r.max_ps, rates.fixed + q * rates.group[k]);
  }
  return r;
}

}  // namespace palladion::render::view3d::tail
