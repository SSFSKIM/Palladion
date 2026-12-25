// The 64 sample lanes of a pixel (cpux): the windings of one draw at the pixel's 64 samples, held as int32 lanes,
// and their mask. AVX2 on x86 hosts that have it, plain loops elsewhere; both compute the same integers.
#pragma once
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace palladion::render::coverage2d::cpu {

inline constexpr int kLanes = 64;

// One edge meeting the pixel, for the side tests: sample k (within lanes [ka, kb], the sample rows the edge spans)
// is right of it when G_k = sx_k * dy - sy_k * dx > nF, with nF = -F, F = (Xp0 - xt) dy - (Yp0 - yt) dx; all = 1:
// every lane in range is right of it (F decides alone).
struct LaneEdge {
  int32_t nF, dy, dx, dir, ka, kb, all;
};

struct Lanes {
  // acc[k] += v for k in [ka, kb]
  void (*add_range)(int32_t* acc, int ka, int kb, int32_t v);
  // the mask of the windings acc + the side tests of `n` edges under the fill rule (1: even-odd)
  uint64_t (*mask)(const int32_t* acc, const LaneEdge* e, int n, int rule);
  // Of one edge in `n` pixels of a row, each with its nF: the lanes of [ka, kb] right of it, a bit each. A lane out of that
  // range can have any bit.
  void (*sides)(int32_t dy, int32_t dx, const int32_t* nF, int n, int ka, int kb, uint64_t* out);
};

// The windings of the lanes in binary, a word a digit: what comes to them comes with one sign to a set of lanes at once.
class Windings {
 public:
  // `all`: that of every lane; `most`: how many calls of `add` follow.
  Windings(int64_t all, size_t most) : digits_(std::bit_width(uint64_t(all < 0 ? -all : all) + most)) {
    for (int p = 0; p < digits_; ++p) bits_[p] = (all >> p) & 1 ? ~0ull : 0;
  }
  Windings(const Windings& o) : digits_(o.digits_) { std::copy_n(o.bits_, digits_, bits_); }
  Windings& operator=(const Windings&) = delete;
  void add(uint64_t at, int64_t dir) {
    const uint64_t down = dir < 0 ? ~0ull : 0;
    for (int p = 0; p < digits_; ++p) {
      const uint64_t carry = (bits_[p] ^ down) & at;
      bits_[p] ^= at, at = carry;
    }
  }
  // No winding is as far from zero as the digits reach, so none but zero has all of them zero.
  uint64_t covered(int rule) const {
    if (rule) return digits_ ? bits_[0] : 0;
    uint64_t any = 0;
    for (int p = 0; p < digits_; ++p) any |= bits_[p];
    return any;
  }

 private:
  int digits_;
  uint64_t bits_[64];
};

// Immutable after first use, shared by all worker teams.
const Lanes& lanes();

}  // namespace palladion::render::coverage2d::cpu
