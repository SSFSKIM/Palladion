#pragma once
#include "palladion/gpu/gpu.h"
#include "tail_pages.h"

namespace palladion::render::view3d {

struct PoolLimits {
  using A = std::uint64_t;
  using Records = std::array<A, 6>;

  A pixels, slot_bytes, bound_ps, dispatch_limit;
  bool apple;

  tail::U groups() const { return tail::U(std::min<A>(65535, dispatch_limit ? dispatch_limit : 65535)); }

  Records ceilings() const {
    const A bytes = slot_bytes ? slot_bytes : UINT64_MAX;
    const auto cap = [bytes](A words) {
      return std::min<A>(UINT32_MAX / words - gpu::kBumpInFlight, bytes / (4 * words));
    };
    const A tickets = std::min(pixels, cap(2));
    return {cap(8), std::min(pixels, cap(16)), tickets, tickets, tickets, tickets};
  }

  tail::Reservation pages(tail::Counts requested) const {
    return tail::reserve(tail::rates(apple), bound_ps, groups(), requested, apple,
                         tail::U(tail::scratch_words(pixels) / tail::key_words));
  }

  // Without a time bound the dispatch grid could make the floor huge.
  // Cap that floor at 8 KiB per active class, not the demand itself.
  tail::Counts active_pages() const {
    if (!pixels || pixels > UINT32_MAX / 2) return {};
    tail::Counts requested;
    requested.fill(bound_ps ? pixels : std::min<A>(pixels, 1024));
    return pages(requested).quantum;
  }

  // Check the merged proposal (current demands first); 0 means cold.
  // Reject only the advice, not the frame. The allocator still decides
  // whether the frame as a whole can be admitted.
  bool fit(Records effective) const {
    if (!pixels || pixels > UINT32_MAX / 2) return false;
    if (!effective[0]) effective[0] = pixels;
    if (!effective[1]) effective[1] = std::max<A>(1, pixels / 16);
    const auto limits = ceilings();
    for (unsigned i = 0; i < effective.size(); ++i)
      if (effective[i] > limits[i]) return false;
    tail::Counts requested;
    for (unsigned k = 0; k < 4; ++k)
      requested[k] = effective[k + 2] ? tail::U(effective[k + 2])
          : tail::initial(tail::rates(apple), bound_ps, groups(), pixels, k);
    const auto q = pages(requested);
    A words = tail::scratch_words(pixels);
    for (unsigned k = 0; k < 4; ++k) {
      if (effective[k + 2] && !q.tickets[k]) return false;
      words += 2ull * q.tickets[k];
    }
    if (words > UINT32_MAX || q.bands() > UINT32_MAX / 3) return false;
    return !slot_bytes || std::max(4 * words, A(q.bands()) * 12) <= slot_bytes;
  }
};

}  // namespace palladion::render::view3d
