#pragma once
#include "palladion/gpu/gpu.h"
#include "palladion/graph/registry.h"
#include "tail_pages.h"

namespace palladion::render::view3d {

struct PoolLimits {
  using A = std::uint64_t;
  using Records = std::array<A, 7>;  // in the order of the stored view's capacities

  A pixels, slot_bytes, bound_ps, dispatch_limit;
  bool apple;
  std::array<bool, 4> demanded{};
  bool heads_kept = false;  // read after the tail

  static PoolLimits for_view(const graph::SizeContext& c, bool apple) {
    PoolLimits limits{A(c.width) * c.height, c.slot_bytes_limit, c.dispatch_bound_ps, c.dispatch_limit, apple};
    for (unsigned k = 0; k < 4; ++k) limits.demanded[k] = c.demanded(2 + k);
    return limits;
  }

  static constexpr A ceiling_ps(bool apple) {
    return 1000 * graph::hard_dispatch_ns(apple ? gpu::DeviceClass::AppleTile : gpu::DeviceClass::VulkanCore);
  }

  tail::U groups() const { return tail::U(std::min<A>(65535, dispatch_limit ? dispatch_limit : 65535)); }

  Records ceilings() const {
    const A bytes = slot_bytes ? slot_bytes : UINT64_MAX;
    const auto cap = [bytes](A words) {
      return std::min<A>(UINT32_MAX / words - gpu::kBumpInFlight, bytes / (4 * words));
    };
    const A tickets = std::min(pixels, cap(2));
    return {cap(8), std::min(pixels, cap(16)), tickets, tickets, tickets, tickets, tickets};
  }

  tail::Reservation pages(tail::Counts requested) const {
    const auto rates = tail::rates(apple);
    // A speculative over-target page would raise the estimate of every
    // repetition. Only this frame's own demand justifies it on Apple.
    if (apple)
      for (unsigned k = 0; k < 4; ++k)
        if (!demanded[k] && !rates.groups_within(bound_ps, k)) requested[k] = 0;
    return tail::reserve(rates, bound_ps, groups(), requested, ceiling_ps(apple),
                         tail::U(large_groups()));
  }

  // As many of the largest class at once as the dead planes have room for.
  A large_groups() const { return (heads_kept ? tail::kept_scratch_words(pixels) - pixels : tail::scratch_words(pixels)) / tail::key_words; }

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
    const auto lists = tail::list_pages(tail::rates(apple), bound_ps, groups(),
                                        effective[6] ? effective[6] : tail::initial_lists(pixels));
    A words = tail::scratch_words(pixels) + 2ull * lists.tickets;
    for (unsigned k = 0; k < 4; ++k) {
      if (demanded[k] && effective[k + 2] && !q.tickets[k]) return false;
      words += 2ull * q.tickets[k];
    }
    const A bands = A(q.bands()) + lists.pages();
    if (words > UINT32_MAX || bands > UINT32_MAX / 3) return false;
    return !slot_bytes || std::max(4 * words, bands * 12) <= slot_bytes;
  }
};

}  // namespace palladion::render::view3d
