// Whether two blocks' changes can cancel in a cell's sum (shaders/loop/row_cells.slang): over 2^24 random blocks, how often
// the difference that one change of one word makes to a part comes up more than once. For 64 random bits: about 0.00002
// pairs. ./mix ROUNDS (after the last word; the shader has 2)
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
using U = std::uint32_t;
struct V { U x, y; };
V mix(V v) {
  v.x = v.x * 1664525u + 1013904223u, v.y = v.y * 1664525u + 1013904223u;
  v.x += v.y * 1664525u, v.y += v.x * 1664525u;
  v.x ^= v.x >> 16, v.y ^= v.y >> 16;
  v.x += v.y * 1664525u, v.y += v.x * 1664525u;
  return {v.x ^ v.x >> 16, v.y ^ v.y >> 16};
}
std::uint64_t of(V v) { return std::uint64_t(v.y) << 32 | v.x; }
int main(int, char** a) {
  const int rounds = std::atoi(a[1]);
  double worst = 0;
  for (int half = 0; half < 2; ++half)
    for (int bit = 0; bit < 32; ++bit) {
      std::mt19937_64 r(bit * 2 + half);
      std::vector<std::uint64_t> d(1 << 24);
      for (auto& x : d) {  // the state before the last word is another block's each time; the change is the same
        const std::uint64_t s = r();
        V p{U(s), U(s >> 32)}, q = p;
        (half ? q.y : q.x) ^= 1u << bit;
        for (int k = 0; k < rounds; ++k) p = mix(p), q = mix(q);
        x = of(p) - of(q);
        x = std::min(x, 0 - x);  // cancelling is d1 = -d2
      }
      std::sort(d.begin(), d.end());
      double pairs = 0;
      for (std::size_t i = 0, j; i < d.size(); i = j) {
        for (j = i; j < d.size() && d[j] == d[i];) ++j;
        pairs += double(j - i) * double(j - i - 1) / 2;
      }
      worst = std::max(worst, pairs);
      if (pairs > 0) std::printf("rounds %d word %d bit %d: %.0f pairs of 2^47\n", rounds, half, bit, pairs);
    }
  std::printf("rounds %d: worst %.0f\n", rounds, worst);
}
