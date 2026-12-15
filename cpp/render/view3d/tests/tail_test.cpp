#include <gtest/gtest.h>
#include "../src/tail_pages.h"

#include <algorithm>
#include <array>
#include <bit>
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
void under(Acc& a, Frag f) { a.seen.push_back(f); }
float asfloat(uint u) { return std::bit_cast<float>(u); }
uint asuint(float f) { return std::bit_cast<uint>(f); }
struct float2 { float x, y; };
float sampleDepthAt(float centre, float2 slope, uint s) {
  constexpr float2 offsets[] = {{-.125f,-.375f}, {.375f,-.125f}, {-.375f,.125f}, {.125f,.375f}};
  return std::clamp(centre + slope.x * offsets[s].x + slope.y * offsets[s].y, 0.f, 1.f);
}

struct { std::vector<uint> nodes; } gRes;
uint groupWords[4096];
uint tailKeys[5 * 4096 * 2];
#define TAIL_ACC Acc&
#include "tail_order.slang"
#include "tail_route.slang"
#undef TAIL_ACC

// The relight variant sees only a fresh half4 per hit. Depth, link,
// orientation and coverage stay in the immutable capture. Two contenders
// for the same draw and depth exchange their colour order between edits.
namespace linked {
struct { std::vector<uint> nodes, hits; } gRes;
#define VIEW_REPLAY
#define TAIL_ACC Acc&
#include "tail_order.slang"
#undef TAIL_ACC
#undef VIEW_REPLAY

TEST(ViewTail, RelightingChangesTheWinnerButNotTheRetainedLinks) {
  constexpr uint n = 64;
  gRes.hits.assign(n * 11, 0xdeadbeefu);
  gRes.nodes.assign(n * 2, 0);
  for (uint j = 0; j < n; ++j) {
    uint* hit = gRes.hits.data() + 11 * j;
    hit[0] = j + 1 == n ? 0 : j + 2;
    hit[1] = asuint(j < 2 ? .75f : .25f);
    hit[2] = hit[3] = 0;
    hit[4] = (j < 2 ? 5u : 6u) << 16 | (j == 0 ? 17u : 15u);
    gRes.nodes[2 * j + 1] = j == 0 ? 3u : 1u;
  }
  const auto immutable = gRes.hits;
  for (uint edit : {0u, 1u}) {
    gRes.nodes[3] = edit ? 5u : 1u;
    const uint count = tailGather(1, n);
    ASSERT_EQ(count, n);
    ASSERT_EQ(tailExtent(count), n);
    for (uint i = 0; i < n; ++i) tailDepths(i, 0);
    for (uint s = 0; s < 4; ++s) {
      for (uint span = 2; span <= n; span *= 2)
        for (uint step = span / 2; step; step /= 2)
          for (uint pair = 0; pair < n / 2; ++pair) tailCompare(pair, span, step, s);
      Acc acc;
      ASSERT_EQ(linked::tailFold(s, n, acc), 2u);
      EXPECT_EQ(acc.seen[0], (Frag{.75f, 5u << 16, 0, edit ? 5u : s == 0 ? 3u : 1u}));
      EXPECT_EQ(acc.seen[1], (Frag{.25f, 6u << 16, 0, 1}));
    }
    EXPECT_EQ(gRes.hits, immutable);
  }
}
}  // namespace linked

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

void check(uint n, uint limit, uint seed, bool coincident) {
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
  const auto plan = tail::reserve(rate, 1000, 32, {65, 31, 11, 9});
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

TEST(ViewTail, EmptyAndTooExpensiveClassesNeverGenerateUnboundedPages) {
  namespace tail = palladion::render::view3d::tail;
  const tail::Rates rate{100, {10, 30, 100, 200}};
  const auto tight = tail::reserve(rate, 200, 32, {1, 0, 2, 4096});
  EXPECT_EQ(tight.tickets, (tail::Counts{1, 0, 2, 0}));
  EXPECT_EQ(tight.bands(), 3u);
  EXPECT_EQ(tight.max_ps, 200u);
  const auto empty = tail::reserve(rate, 100, 32, {1, 1, 1, 1});
  EXPECT_EQ(empty.bands(), 1u);  // N3 emits at least one repetition
  EXPECT_EQ(empty.page(0).count, 0u);
  EXPECT_EQ(empty.max_ps, 100u);
  const auto unbounded = tail::reserve(rate, 0, 32, {2, 0, 0, 65});
  EXPECT_EQ(unbounded.bands(), 4u);
  EXPECT_EQ(unbounded.max_ps, 6500u);
}

TEST(ViewTail, LargestGroupsCannotReachTicketsEvenOnATinyRaster) {
  namespace tail = palladion::render::view3d::tail;
  const tail::Rates cost{100, {10, 30, 100, 200}};
  for (uint pixels : {1, 100, 10239, 10240, 10241, 320 * 180, 3840 * 2160}) {
    const auto start = tail::scratch_words(pixels);
    const auto plan = tail::reserve(cost, 0, 65535, {0, 0, 0, 1000}, false, uint(start / tail::key_words));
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
