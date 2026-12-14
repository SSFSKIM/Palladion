#include <gtest/gtest.h>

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
uint tailOrder[4096];
#define TAIL_ACC Acc&
#include "tail_order.slang"
#undef TAIL_ACC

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
  std::fill_n(tailOrder, limit, UINT32_MAX);
  const uint count = tailGather(order.front(), limit);
  ASSERT_EQ(count, n <= limit ? n : 0u);
  EXPECT_EQ(gRes.nodes, before);
  if (n > limit) return;
  limit = tailExtent(count);
  ASSERT_EQ(limit, std::bit_ceil(n));
  for (uint i = 0; i < limit; ++i) {
    if (i < count) tailDepths(tailOrder[i]);
    else tailOrder[i] = 0;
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

TEST(ViewTail, RefuseBeforeDestructiveReuse) {
  check(33, 32, 1, false);
  check(4097, 4096, 2, false);
  gRes.nodes.assign(8, 0);
  gRes.nodes[0] = 1;
  EXPECT_FALSE(tailGather(1, 4096));
}
}  // namespace
