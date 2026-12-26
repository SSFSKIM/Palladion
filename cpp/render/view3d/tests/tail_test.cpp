#include <gtest/gtest.h>
#include "../src/tail_pages.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <random>
#include <tuple>
#include <vector>

// Drive the tail's actual per-lane operations in barrier order. A serial
// sort of the original fragments supplies the complete sequence of calls
// to under() for each sample, not a hash or just the front id.
namespace {
using uint = std::uint32_t;
struct Frag {
  float z;
  uint id, rg, ba;
  bool operator==(const Frag&) const = default;
};
struct Acc { std::vector<Frag> seen; };
bool inFront(Frag a, Frag b) {
  return std::tie(a.z, a.id, a.ba, a.rg) > std::tie(b.z, b.id, b.ba, b.rg);
}
bool sameKey(Frag a, Frag b) { return a.z == b.z && a.id == b.id; }
void layerOn(Acc& a, Frag f) { a.seen.push_back(f); }
float asfloat(uint u) { return std::bit_cast<float>(u); }
uint asuint(float f) { return std::bit_cast<uint>(f); }
struct float2 { float x, y; };
float sampleDepthAt(float centre, float2 slope, uint s) {
  constexpr float2 offsets[] = {{-.125f,-.375f}, {.375f,-.125f}, {-.375f,.125f}, {.125f,.375f}};
  return std::clamp(centre + slope.x * offsets[s].x + slope.y * offsets[s].y, 0.f, 1.f);
}

float touching(float centre, float2 slope) { return (std::fabs(slope.x) + std::fabs(slope.y)) * 0x1p-8f + std::fabs(centre) * 0x1p-20f; }
using std::min;
#define HELD Held&
#include "tier1_held.slang"

struct { std::vector<uint> nodes; } gRes;
uint groupWords[4096];
uint tailKeys[5 * 4096 * 2];
#define TAIL_ACC Acc&
#include "tail_order.slang"
#include "tail_route.slang"
namespace fours {
constexpr uint kLinks = 128, kPixels = 4;
uint groupNode[kLinks * kPixels], groupDepth[4 * kLinks * kPixels], groupOrder[kLinks * kPixels];
uint groupId[kLinks * kPixels], groupRg[kLinks * kPixels], groupBa[kLinks * kPixels];
#include "fours_order.slang"
}
#undef TAIL_ACC

template<class T> struct Atomic {
  T n = 0;
  T add(T i) { const auto before = n; n += i; return before; }
  T exchange(T v) { const auto before = n; n = v; return before; }
};
#include "request_count.slang"

TEST(ViewTail, RequestCountSaturatesAtTruncationEvenWhenAllNodesFail) {
  Atomic<uint> counter[1];
  for (uint i = 0; i < 4096; ++i) countRequest(counter, 0);
  EXPECT_EQ(counter[0].n, 4096u);
  EXPECT_EQ(tailClass(counter[0].n), 4u);
  for (uint i = 0; i < 10000; ++i) {
    countRequest(counter, 0);
    ASSERT_EQ(counter[0].n, 4097u);
  }
  EXPECT_EQ(tailClass(counter[0].n), 5u);
  counter[0].n += (1u << 24) - 1;  // all other in-flight increments before a clamp
  countRequest(counter, 0);
  EXPECT_EQ(counter[0].n, 4097u);
  EXPECT_EQ(requestedGroups(2, 2, 1, 0, 0, 0), 1u);
  EXPECT_EQ(requestedGroups(2, 2, 1, 0, 8, 0), 0u);
  EXPECT_EQ(requestedGroups(2, 2, 1, 0, 0, 1), 0u);  // node demand crossed 2^32 words
}

void check(uint n, uint limit, uint seed, bool coincident, bool four = false) {
  std::mt19937 rng(seed);
  std::vector<uint> order(n);
  std::iota(order.begin(), order.end(), 1u);
  std::shuffle(order.begin(), order.end(), rng);
  std::array<std::vector<Frag>, 4> ref;
  gRes.nodes.assign(n * 8, 0);
  for (uint i = 0; i < n; ++i) {
    const float z = coincident ? .5f : float(rng() % 17) / 16;
    const float dx = coincident ? 0 : float(int(rng() % 3) - 1) / 8;
    const float dy = coincident ? 0 : float(int(rng() % 3) - 1) / 8;
    const uint id = coincident ? 0 : rng() % 37;
    const uint rg = rng(), ba = rng() % 4, mask = 1 + rng() % 15;
    const uint next = i + 1 == n ? 0 : order[i + 1];
    uint* dst = &gRes.nodes[(order[i] - 1) * 8];
    const uint node[] = {next, asuint(z), asuint(dx), asuint(dy), id, rg, ba, mask};
    std::copy_n(node, 8, dst);
    for (uint s = 0; s < 4; ++s)
      if (mask & (1u << s)) ref[s].push_back({sampleDepthAt(z, {dx, dy}, s), id, rg, ba});
  }
  const auto before = gRes.nodes;
  if (four) {
    // Shuffle insertion order, keeping every logical key and payload fixed.
    for (uint pass = 0; pass < 3; ++pass) {
      if (pass) {
        std::shuffle(order.begin(), order.end(), rng);
        for (uint i = 0; i < n; ++i) gRes.nodes[(order[i] - 1) * 8] = i + 1 == n ? 0 : order[i + 1];
      }
      const auto pool = gRes.nodes;
      // The group's last pixel, sorted by sample 0 and by another only where that one's order is wrong.
      const uint start = 3 * fours::kLinks, extent = tailExtent(n);
      for (uint i = 0, at = order.front(); i < n; ++i, at = gRes.nodes[(at - 1) * 8]) fours::groupNode[start + i] = at;
      for (uint i = 0; i < extent; ++i) fours::takeFragment(start, i, n);
      const auto sort = [&](uint s) {
        for (uint span = 2; span <= extent; span *= 2)
          for (uint step = span / 2; step; step /= 2)
            for (uint pair = 0; pair < extent / 2; ++pair) fours::exchange(start, pair, span, step, s);
      };
      sort(0);
      uint wrong = 0;
      for (uint i = 0; i + 1 < n; ++i) wrong |= fours::misplaced(start, i);
      ASSERT_EQ(wrong & ~14u, 0u);
      if (coincident) ASSERT_EQ(wrong, 0u);
      const auto folds = [&](uint s) {
        auto& want = ref[s];
        std::sort(want.begin(), want.end(), inFront);
        want.erase(std::unique(want.begin(), want.end(), sameKey), want.end());
        Acc acc;
        ASSERT_EQ(fours::foldOrder(start, n, s, acc), want.size());
        ASSERT_EQ(acc.seen, want) << "sample " << s;
      };
      for (uint s = 0; s < 4; ++s)
        if (!(wrong >> s & 1)) ASSERT_NO_FATAL_FAILURE(folds(s));
      for (uint s = 1; s < 4; ++s)
        if (wrong >> s & 1) {
          sort(s);
          ASSERT_NO_FATAL_FAILURE(folds(s));
        }
      ASSERT_EQ(gRes.nodes, pool);
    }
    return;
  }
  std::fill_n(groupWords, limit, UINT32_MAX);
  const uint count = tailGather(order.front(), limit);
  ASSERT_EQ(count, n <= limit ? n : 0u);
  EXPECT_EQ(gRes.nodes, before);
  if (n > limit) return;
  limit = tailExtent(count);
  ASSERT_EQ(limit, std::bit_ceil(n));
  for (uint i = 0; i < limit; ++i) {
    if (i < count) tailDepths(i, n > 512 ? 5 * 4096 : 0);
    else groupWords[i] = 0;
  }
  for (uint s = 0; s < 4; ++s) {
    for (uint span = 2; span <= limit; span *= 2) {
      for (uint step = span / 2; step; step /= 2) {
        for (uint pair = 0; pair < limit / 2; ++pair) tailCompare(pair, span, step, s);
      }
    }
    Acc acc;
    const auto layers = tailFold(s, limit, acc);
    auto& want = ref[s];
    std::sort(want.begin(), want.end(), inFront);
    want.erase(std::unique(want.begin(), want.end(), sameKey), want.end());
    ASSERT_EQ(layers, want.size()) << "sample " << s;
    ASSERT_EQ(acc.seen, want) << "sample " << s;
    ASSERT_EQ(gRes.nodes, before) << "node pool is read-only during resolve";
  }
}

// Fragments of one plane with these slopes, `at` so many times apart what touches from the plane, in the order of the depth sort.
std::vector<uint> laid(std::vector<std::pair<uint, float>> those, float2 slope = {1e-3f, 2e-3f}) {
  const float near = touching(.5f, slope);
  Held held;
  held.count = 0;
  std::vector<Frag> all, out;
  for (const auto& [draw, at] : those) all.push_back({.5f + at * near, draw << 16, uint(all.size()), 0});
  std::ranges::sort(all, inFront);
  for (std::size_t k = 0; k <= all.size(); ++k) {
    const uint gone = k == all.size() ? held.count : leaves(held, all[k]);
    out.insert(out.end(), held.all, held.all + gone);
    if (k < all.size()) hold(held, gone, all[k], touchingAt(sampleDepthAt(all[k].z, slope, 0), sampleDepthAt(all[k].z, slope, 1), sampleDepthAt(all[k].z, slope, 2), sampleDepthAt(all[k].z, slope, 3)));
  }
  std::vector<uint> names;
  for (const Frag& f : out) names.push_back((f.id >> 16) * 10 + f.rg);  // the draw, and which of `those`
  return names;
}

TEST(ViewTail, OfThoseThatTouchTheLaterDrawIsInFront) {
  using Names = std::vector<uint>;
  EXPECT_EQ(laid({{1, .4f}, {2, -.4f}}), (Names{21, 10}));  // nearer by less than what touches
  EXPECT_EQ(laid({{1, -.4f}, {2, .4f}}), (Names{21, 10}));
  EXPECT_EQ(laid({{1, .8f}, {2, -.8f}}), (Names{10, 21}));  // and by more
  EXPECT_EQ(laid({{3, .3f}, {3, -.3f}}), (Names{30, 31}));  // two faces of one thin plate
  EXPECT_EQ(laid({{3, .3f}, {3, -.3f}, {1, 0}}), (Names{30, 31, 12}));
  EXPECT_EQ(laid({{3, .3f}, {3, -.3f}, {5, 0}}), (Names{52, 30, 31}));
  // Each touches the next, and the last not the first: the group is what touches the nearest.
  EXPECT_EQ(laid({{1, .9f}, {2, .1f}, {3, -.7f}}), (Names{21, 10, 32}));
  EXPECT_EQ(laid({{1, .9f}, {2, .1f}, {3, -.7f}, {4, -1.5f}}), (Names{21, 10, 43, 32}));
  // Whichever way rounding turns them, one order.
  for (uint seed = 0; seed < 64; ++seed) {
    std::mt19937 rng(seed);
    std::vector<std::pair<uint, float>> those;
    for (uint draw = 1; draw <= kHeld; ++draw) those.emplace_back(draw, float(rng() % 900) / 1000 - .45f);
    EXPECT_EQ(laid(those), (Names{43, 32, 21, 10})) << seed;
  }
  // More than are held: each still once.
  std::vector<std::pair<uint, float>> many;
  for (uint draw = 1; draw <= 9; ++draw) many.emplace_back(draw, .05f * float(draw % 3));
  auto all = laid(many);
  std::ranges::sort(all);
  EXPECT_EQ(all, (Names{10, 21, 32, 43, 54, 65, 76, 87, 98}));
}

TEST(ViewTail, OneOrderServesTheSamplesItIsRightForAndTheOthersAreSortedAgain) {
  for (uint n = 9; n <= 128; ++n) {
    SCOPED_TRACE(n);
    ASSERT_NO_FATAL_FAILURE(check(n, 128, n, false, true));
    ASSERT_NO_FATAL_FAILURE(check(n, 128, n + 200, true, true));
  }
}

TEST(ViewTail, CrossingsMasksAndPackedColourTies) {
  for (uint n : {9, 15, 16, 17, 31, 32, 33, 63, 64, 65, 127, 128, 129, 511, 512, 513, 4095, 4096}) {
    SCOPED_TRACE(n);
    check(n, n <= 32 ? 32 : n <= 128 ? 128 : n <= 512 ? 512 : 4096, n, false);
  }
  // One key straddles every sort partition. The largest colour may
  // be uncovered at a sample; the first covered colour wins there.
  check(4096, 4096, 7, true);
}

TEST(ViewTail, RawLengthsPickAClassBeforeMaskOrCoincidentKeyRemoval) {
  constexpr uint limits[] = {8, 32, 128, 512, 4096};
  for (uint n = 0; n <= 4097; ++n)
    ASSERT_EQ(tailClass(n), uint(std::lower_bound(std::begin(limits), std::end(limits), n) - limits));
  EXPECT_EQ(tailClass(UINT32_MAX), 5u);
}

TEST(ViewTail, IndirectPagesCoverOnlyGrantedPairsEvenWhenCounterOvershoots) {
  for (uint tickets : {1, 2, 31, 128, 179, 2251, 65536}) {
    for (uint quantum : {1, 3, 32, 65535}) {
      for (uint used : {0u, 2u, 14u, 256u, 392u, 65536u, UINT32_MAX}) {
        uint next = 0;
        for (uint page = 0; page < tailPages(2 * tickets, quantum); ++page) {
          const uint groups = tailGroups(used, 2 * tickets, quantum, page);
          ASSERT_LE(groups, quantum);
          if (groups) ASSERT_EQ(page * quantum, next);
          next += groups;
        }
        ASSERT_EQ(next, std::min(used / 2, tickets));
      }
    }
  }
  EXPECT_EQ(tailPages(0, 32), 0u);
  EXPECT_EQ(tailGroups(UINT32_MAX, 0, 32, 0), 0u);
  EXPECT_EQ(tailGroups(256, 256, 32, UINT32_MAX), 0u);
}

struct BumpCounter {
  uint used, capacity, refused;
};
uint bumpTakeGuarded(BumpCounter* q, uint words) {
  if (q->capacity - q->used < words) {
    q->refused += words;
    return UINT32_MAX;
  }
  const uint old = q->used;
  q->used += words;
  return old;
}
bool bumpRefused(uint n) { return n == UINT32_MAX; }
#include "tail_enqueue.slang"
void tailEnqueue(BumpCounter* queues, uint* tickets, uint bucket, uint pixel, uint head) {
  const uint ticket = tailTicket(queues, bucket);
  if (!bumpRefused(ticket)) putTicket(tickets, ticket, pixel, head);
}

TEST(ViewTail, ParallelQueuesDoNotOverlapAndOverflowDoesNotWrite) {
  BumpCounter queues[4] = {{0, 4, 0}, {0, 2, 0}, {0, 0, 0}, {0, 4, 0}};
  std::array<uint, 12> dst{};
  tailEnqueue(queues, dst.data(), 3, 17, 9);
  tailEnqueue(queues, dst.data(), 1, 41, 2);
  tailEnqueue(queues, dst.data(), 2, 33, 8);
  tailEnqueue(queues, dst.data(), 0, 21, 4);
  tailEnqueue(queues, dst.data(), 1, 19, 1);
  tailEnqueue(queues, dst.data(), 3, 99, 10);
  tailEnqueue(queues, dst.data(), 0, 22, 3);
  tailEnqueue(queues, dst.data(), 3, 100, 5);
  EXPECT_EQ(dst, (std::array<uint, 12>{21,4,22,3,41,2,17,9,99,10,0,0}));
  EXPECT_EQ(queues[0].refused, 0u);
  EXPECT_EQ(queues[1].refused, 2u);
  EXPECT_EQ(queues[2].refused, 2u);
  EXPECT_EQ(queues[3].refused, 2u);
}

TEST(ViewTail, ReservePagesByTheLargestPermittedWorkAndTheDeviceLimit) {
  namespace tail = palladion::render::view3d::tail;
  const tail::Rates rate{100, {10, 30, 100, 200}};
  // 1,000 ps less 100 fixed: at most 90,30,9,4 groups respectively;
  // the device additionally limits a dispatch to 32. All last pages ragged.
  const auto plan = tail::reserve(rate, 1000, 32, {65, 31, 11, 9}, 1000);
  EXPECT_EQ(plan.quantum, (tail::Counts{32, 30, 9, 4}));
  EXPECT_EQ(plan.bands(), 10u);
  EXPECT_EQ(plan.max_ps, 1000u);
  uint global = 0, rep = 0;
  for (uint k = 0; k < 4; ++k) {
    const uint words = plan.tickets[k] * 2;
    uint covered = 0;
    for (uint j = 0; j < tailPages(words, plan.quantum[k]); ++j) {
      const auto page = plan.page(rep++);
      EXPECT_EQ(page.bucket, k);
      EXPECT_EQ(page.first, global);
      EXPECT_EQ(page.count, tailGroups(UINT32_MAX, words, plan.quantum[k], j));
      EXPECT_LE(rate.fixed + page.count * rate.group[k], plan.max_ps);
      covered += page.count;
      global += page.count;
    }
    EXPECT_EQ(covered, plan.tickets[k]);
  }
  EXPECT_EQ(rep, plan.bands());
  EXPECT_EQ(global, 116u);
}

// tail_args.slang flattens the five queues in this order, an empty one having no page. Each page recorded must be the one
// whose arguments are at its place, or its tickets are never drawn and nothing says so.
TEST(ViewTail, ThePagesRecordedAreTheOnesTheArgumentsAreWrittenFor) {
  namespace tail = palladion::render::view3d::tail;
  const tail::Rates rate{100, {10, 30, 100, 200}, 1};
  for (const tail::Counts deep : {tail::Counts{0, 0, 0, 0}, {5, 0, 0, 0}, {0, 0, 3, 0}, {40, 7, 0, 2}})
    for (const uint lists : {1u, 9u, 500u}) {
      const tail::Tickets t{tail::reserve(rate, 400, 32, deep, 400), tail::list_pages(rate, 400, 2, lists)};
      ASSERT_EQ(t.lists.quantum, std::min(16u, lists));
      uint rep = 0, first = 0;
      for (uint queue = 0; queue < 5; ++queue) {
        const uint tickets = queue < 4 ? t.deep.tickets[queue] : t.lists.tickets;
        const uint quantum = queue < 4 ? t.deep.quantum[queue] : t.lists.quantum;
        for (uint page = 0; page < tailPages(2 * tickets, quantum); ++page, ++rep) {
          const auto got = t.page(rep);
          EXPECT_EQ(got.bucket, queue);
          EXPECT_EQ(got.first, first);
          EXPECT_EQ(got.count, tailGroups(UINT32_MAX, 2 * tickets, quantum, page));
          first += got.count;
        }
      }
      EXPECT_EQ(rep, t.bands());
      EXPECT_EQ(first, t.lists.tickets + t.deep.tickets[0] + t.deep.tickets[1] + t.deep.tickets[2] + t.deep.tickets[3]);
    }
}

TEST(ViewTail, EmptyAndTooExpensiveClassesNeverGenerateUnboundedPages) {
  namespace tail = palladion::render::view3d::tail;
  const tail::Rates rate{100, {10, 30, 100, 200}};
  const auto tight = tail::reserve(rate, 200, 32, {1, 0, 2, 4096}, 200);
  EXPECT_EQ(tight.tickets, (tail::Counts{1, 0, 2, 0}));
  EXPECT_EQ(tight.bands(), 3u);
  EXPECT_EQ(tight.max_ps, 200u);
  const auto empty = tail::reserve(rate, 100, 32, {1, 1, 1, 1}, 100);
  EXPECT_EQ(empty.bands(), 1u);  // N3 emits at least one repetition
  EXPECT_EQ(empty.page(0).count, 0u);
  EXPECT_EQ(empty.max_ps, 100u);
  const auto unbounded = tail::reserve(rate, 0, 32, {2, 0, 0, 65}, 0);
  EXPECT_EQ(unbounded.bands(), 4u);
  EXPECT_EQ(unbounded.max_ps, 6500u);
}

TEST(ViewTail, ARequestedPageMayExceedTheTargetButNotTheHardCeiling) {
  namespace tail = palladion::render::view3d::tail;
  const tail::Rates rate{100, {10, 30, 100, 200}};
  const tail::Counts demand{0, 0, 0, 3};
  // Each group requires 300 ps including the dispatch's fixed cost.
  const auto exact = tail::reserve(rate, 200, 32, demand, 300);
  EXPECT_EQ(exact.tickets[3], 3u);
  EXPECT_EQ(exact.quantum[3], 1u);
  EXPECT_EQ(exact.bands(), 3u);
  EXPECT_EQ(exact.max_ps, 300u);
  const auto above = tail::reserve(rate, 200, 32, demand, 299);
  EXPECT_EQ(above.tickets[3], 0u);
  EXPECT_EQ(above.quantum[3], 0u);
}

TEST(ViewTail, LargestGroupsCannotReachTicketsEvenOnATinyRaster) {
  namespace tail = palladion::render::view3d::tail;
  const tail::Rates cost{100, {10, 30, 100, 200}};
  for (uint pixels : {1, 100, 10239, 10240, 10241, 320 * 180, 3840 * 2160}) {
    const auto start = tail::scratch_words(pixels);
    const auto plan = tail::reserve(cost, 0, 65535, {0, 0, 0, 1000}, 0, uint(start / tail::key_words));
    ASSERT_GE(start, 2ull * pixels);
    ASSERT_GT(plan.quantum[3], 0u);
    ASSERT_LE(5ull * 4096 * plan.quantum[3], start);
    EXPECT_EQ(plan.tickets[3], 1000u);
  }
}

TEST(ViewTail, RefuseBeforeDestructiveReuse) {
  check(33, 32, 1, false);
  check(4097, 4096, 2, false);
  gRes.nodes.assign(8, 0);
  gRes.nodes[0] = 1;
  EXPECT_FALSE(tailGather(1, 4096));
}
}  // namespace
