// The 64 sample lanes of a pixel (cpux), a bit each: on which side of an edge they lie, and the windings of one draw there.
// AVX2 on x86 hosts that have it, NEON on Arm, plain loops elsewhere; all give the same bits.
#pragma once
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace palladion::render::coverage2d::cpu {

inline constexpr int kLanes = 64;

struct Lanes {
  // The side tests of one edge in `n` pixels of a row: sample k is right of it when G_k = sx_k * dy - sy_k * dx > nF, with
  // nF = -F, F = (Xp0 - xt) dy - (Yp0 - yt) dx of the pixel. `out`: a word a pixel, for the lanes [ka, kb], the sample rows
  // that the edge spans; one out of that range can have any bit.
  void (*sides)(int32_t dy, int32_t dx, const int32_t* nF, int n, int ka, int kb, uint64_t* out);
};

// Immutable after first use, shared by all worker teams. `plain`: the loops.
const Lanes& lanes(bool plain = false);

// The windings of the lanes in binary, a word a digit: what comes to them comes with one sign to a set of lanes at once.
class Windings {
 public:
  // `all`: that of every lane; `most`: how many calls of `add` follow.
  Windings(int64_t all, size_t most) : digits_(std::bit_width(uint64_t(all < 0 ? -all : all) + most)) {
    for (int p = 0; p < digits_; ++p) bits_[p] = (all >> p) & 1 ? ~0ull : 0;
  }
  Windings(const Windings& o) : digits_(o.digits_) { std::copy_n(o.bits_, digits_, bits_); }
  Windings& operator=(const Windings& o) {
    std::copy_n(o.bits_, digits_ = o.digits_, bits_);
    return *this;
  }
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

}  // namespace palladion::render::coverage2d::cpu
