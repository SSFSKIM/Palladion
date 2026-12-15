// A fixed-width signed integer for the calibration fit's exact linear program (exact_lp.h): L 64-bit limbs of
// magnitude and a sign. Every operation is exact or throws: an overflow of the width throws exact::Overflow naming the
// operation, never wrapping; a division by zero, or an exact division whose quotient does not multiply back to its
// dividend, throws exact::Inexact. The width a caller needs is its own derivation (exact_lp.h derives its two).
#pragma once
#include <array>
#include <bit>
#include <cmath>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace palladion::graph::check::exact {

/// A result beyond the width: the operation is named, nothing wraps.
struct Overflow : std::overflow_error {
  using std::overflow_error::overflow_error;
};
/// A division by zero, or an exact division with a remainder or whose quotient does not multiply back.
struct Inexact : std::domain_error {
  using std::domain_error::domain_error;
};

template <std::size_t L>
class Int {
  static_assert(L >= 2, "at least 128 bits");
  using u64 = std::uint64_t;
  using u128 = unsigned __int128;

 public:
  static constexpr std::size_t kLimbs = L;
  static constexpr std::size_t kBits = 64 * L;  // of magnitude: |value| < 2^kBits

  constexpr Int() = default;
  /// Any built-in integer up to 64 bits, its value kept.
  template <std::integral T>
    requires(sizeof(T) <= 8)
  constexpr explicit Int(T v) {
    if constexpr (std::is_signed_v<T>) {
      neg_ = v < 0;
      mag_[0] = neg_ ? u64(0) - u64(std::int64_t(v)) : u64(v);
    } else {
      mag_[0] = u64(v);
    }
  }
  static constexpr Int from_u128(u128 v) {
    Int r;
    r.mag_[0] = u64(v), r.mag_[1] = u64(v >> 64);
    return r;
  }
  static constexpr Int from_i128(__int128 v) {
    Int r = from_u128(v < 0 ? u128(0) - u128(v) : u128(v));
    r.neg_ = v < 0;
    return r;
  }
  /// The same value at another width: throws Overflow where it does not fit.
  template <std::size_t M>
  static Int from(const Int<M>& o) {
    Int r;
    for (std::size_t i = 0; i < M; ++i) {
      if (i < L) r.mag_[i] = o.limb(i);
      else if (o.limb(i) != 0) throw Overflow("a " + std::to_string(64 * M) + "-bit value narrowed to " + std::to_string(kBits) + " bits");
    }
    r.neg_ = o.negative();
    return r;
  }

  constexpr bool is_zero() const {
    for (u64 v : mag_)
      if (v) return false;
    return true;
  }
  constexpr bool negative() const { return neg_; }
  constexpr int sign() const { return neg_ ? -1 : is_zero() ? 0 : 1; }
  constexpr u64 limb(std::size_t i) const { return mag_[i]; }
  /// Bits of the magnitude (0 for zero).
  constexpr std::size_t bit_length() const {
    const std::size_t n = used();
    return n == 0 ? 0 : 64 * (n - 1) + (64 - std::size_t(std::countl_zero(mag_[n - 1])));
  }

  /// The value as __int128: throws Overflow where it does not fit.
  __int128 to_i128() const {
    for (std::size_t i = 2; i < L; ++i)
      if (mag_[i]) throw Overflow("a value beyond __int128");
    const u128 m = (u128(mag_[1]) << 64) | mag_[0];
    const u128 lim = u128(1) << 127;
    if (neg_ ? m > lim : m >= lim) throw Overflow("a value beyond __int128");
    return neg_ ? __int128(u128(0) - m) : __int128(m);
  }
  /// The value rounded to a double (display only: no exact decision reads it).
  double to_double() const {
    double r = 0;
    for (std::size_t i = used(); i-- > 0;) r = r * 18446744073709551616.0 + double(mag_[i]);
    return neg_ ? -r : r;
  }
  /// The value as m x 2^e (m from the top three limbs, a double's precision whatever the width; display only).
  double to_double_scaled(int& e) const {
    const std::size_t n = used();
    const std::size_t lo = n > 3 ? n - 3 : 0;
    double m = 0;
    for (std::size_t i = n; i-- > lo;) m = m * 18446744073709551616.0 + double(mag_[i]);
    e = int(64 * lo);
    return neg_ ? -m : m;
  }
  std::string to_string() const {
    if (is_zero()) return "0";
    std::string digits;
    Int q = abs();
    const Int ten19(u64(10'000'000'000'000'000'000ull));
    while (!q.is_zero()) {
      Int r;
      divmod(q, ten19, q, r);
      std::string chunk = std::to_string(r.mag_[0]);
      if (!q.is_zero()) chunk.insert(0, 19 - chunk.size(), '0');
      digits.insert(0, chunk);
    }
    return (neg_ ? "-" : "") + digits;
  }

  constexpr Int abs() const {
    Int r = *this;
    r.neg_ = false;
    return r;
  }
  constexpr Int operator-() const {
    Int r = *this;
    r.neg_ = !neg_ && !is_zero();
    return r;
  }

  friend Int operator+(const Int& a, const Int& b) {
    if (a.neg_ == b.neg_) {
      Int r;
      u64 carry = 0;
      for (std::size_t i = 0; i < L; ++i) {
        const u128 s = u128(a.mag_[i]) + b.mag_[i] + carry;
        r.mag_[i] = u64(s), carry = u64(s >> 64);
      }
      if (carry) throw Overflow("an addition beyond " + std::to_string(kBits) + " bits");
      r.neg_ = a.neg_ && !r.is_zero();
      return r;
    }
    // Opposite signs: the larger magnitude less the smaller, with the larger's sign.
    const int c = cmp_mag(a, b);
    if (c == 0) return Int();
    const Int& big = c > 0 ? a : b;
    const Int& small = c > 0 ? b : a;
    Int r = sub_mag(big, small);
    r.neg_ = big.neg_;
    return r;
  }
  friend Int operator-(const Int& a, const Int& b) { return a + (-b); }
  friend Int operator*(const Int& a, const Int& b) {
    const std::size_t na = a.used(), nb = b.used();
    Int r;
    if (na == 0 || nb == 0) return r;
    if (na + nb - 1 > L) throw Overflow("a product beyond " + std::to_string(kBits) + " bits");
    // Schoolbook into L limbs; a carry out of the top limb is an overflow.
    for (std::size_t i = 0; i < na; ++i) {
      u64 carry = 0;
      for (std::size_t j = 0; j < nb; ++j) {
        if (i + j >= L) {
          if (a.mag_[i] && b.mag_[j]) throw Overflow("a product beyond " + std::to_string(kBits) + " bits");
          continue;
        }
        const u128 t = u128(a.mag_[i]) * b.mag_[j] + r.mag_[i + j] + carry;
        r.mag_[i + j] = u64(t), carry = u64(t >> 64);
      }
      if (carry) {
        if (i + nb >= L) throw Overflow("a product beyond " + std::to_string(kBits) + " bits");
        r.mag_[i + nb] = carry;  // the row's top limb: untouched by earlier rows' carries, which stop below i + nb
      }
    }
    r.neg_ = a.neg_ != b.neg_;
    return r;
  }
  Int& operator+=(const Int& b) { return *this = *this + b; }
  Int& operator-=(const Int& b) { return *this = *this - b; }
  Int& operator*=(const Int& b) { return *this = *this * b; }

  /// Truncating division, as C++'s / and % on built-in integers: q rounds toward zero, r takes a's sign, and
  /// a == q * b + r. Throws Inexact on a zero divisor. `q` or `r` may alias `a` or `b`.
  static void divmod(const Int& a, const Int& b, Int& q, Int& r) {
    if (b.is_zero()) throw Inexact("a division by zero");
    const bool qneg = a.neg_ != b.neg_, rneg = a.neg_;
    Int qm, rm;
    divmod_mag(a, b, qm, rm);
    qm.neg_ = qneg && !qm.is_zero();
    rm.neg_ = rneg && !rm.is_zero();
    q = qm, r = rm;
  }
  friend Int operator/(const Int& a, const Int& b) {
    Int q, r;
    divmod(a, b, q, r);
    return q;
  }
  friend Int operator%(const Int& a, const Int& b) {
    Int q, r;
    divmod(a, b, q, r);
    return r;
  }
  /// a / b where b divides a: the remainder must be 0 and the quotient times b must give a back (multiplied, not
  /// assumed), each otherwise Inexact by name.
  static Int exact_div(const Int& a, const Int& b, const char* what = "an exact division") {
    Int q, r;
    divmod(a, b, q, r);
    if (!r.is_zero()) throw Inexact(std::string(what) + " left a remainder");
    if (q * b != a) throw Inexact(std::string(what) + "'s quotient does not multiply back");
    return q;
  }
  /// The least integer at or above a / b, b > 0.
  static Int ceil_div(const Int& a, const Int& b) {
    if (b.sign() <= 0) throw Inexact("a ceiling division by a divisor not positive");
    Int q, r;
    divmod(a, b, q, r);
    return r.sign() > 0 ? q + Int(1) : q;
  }

  friend constexpr bool operator==(const Int& a, const Int& b) { return a.neg_ == b.neg_ && a.mag_ == b.mag_; }
  friend constexpr std::strong_ordering operator<=>(const Int& a, const Int& b) {
    if (a.neg_ != b.neg_) return a.neg_ ? std::strong_ordering::less : std::strong_ordering::greater;
    const int c = cmp_mag(a, b);
    const int s = a.neg_ ? -c : c;
    return s < 0 ? std::strong_ordering::less : s > 0 ? std::strong_ordering::greater : std::strong_ordering::equal;
  }

 private:
  std::array<u64, L> mag_{};  // little-endian
  bool neg_ = false;          // never set on zero

  constexpr std::size_t used() const {
    std::size_t n = L;
    while (n > 0 && mag_[n - 1] == 0) --n;
    return n;
  }
  static constexpr int cmp_mag(const Int& a, const Int& b) {
    for (std::size_t i = L; i-- > 0;)
      if (a.mag_[i] != b.mag_[i]) return a.mag_[i] < b.mag_[i] ? -1 : 1;
    return 0;
  }
  /// |a| - |b| where |a| >= |b|, non-negative.
  static Int sub_mag(const Int& a, const Int& b) {
    Int r;
    u64 borrow = 0;
    for (std::size_t i = 0; i < L; ++i) {
      const u64 x = a.mag_[i], y = b.mag_[i];
      const u64 d = x - y - borrow;
      borrow = (x < y || (x == y && borrow)) ? 1 : 0;
      r.mag_[i] = d;
    }
    return r;
  }
  /// |a| = q |b| + r, 0 <= r < |b| (Knuth's algorithm D, 64-bit digits; Hacker's Delight's divmnu with 128-bit steps).
  static void divmod_mag(const Int& a, const Int& b, Int& q, Int& r) {
    q = Int(), r = Int();
    const std::size_t m = a.used(), n = b.used();
    if (cmp_mag(a, b) < 0) {
      r = a.abs();
      return;
    }
    if (n == 1) {
      const u64 d = b.mag_[0];
      u64 rem = 0;
      for (std::size_t i = m; i-- > 0;) {
        const u128 cur = (u128(rem) << 64) | a.mag_[i];
        q.mag_[i] = u64(cur / d), rem = u64(cur % d);
      }
      r.mag_[0] = rem;
      return;
    }
    // Normalise: the divisor's top digit's top bit set.
    const int s = std::countl_zero(b.mag_[n - 1]);
    std::array<u64, L> vn{};
    std::array<u64, L + 1> un{};
    for (std::size_t i = n - 1; i > 0; --i) vn[i] = (b.mag_[i] << s) | (s ? b.mag_[i - 1] >> (64 - s) : 0);
    vn[0] = b.mag_[0] << s;
    un[m] = s ? a.mag_[m - 1] >> (64 - s) : 0;
    for (std::size_t i = m - 1; i > 0; --i) un[i] = (a.mag_[i] << s) | (s ? a.mag_[i - 1] >> (64 - s) : 0);
    un[0] = a.mag_[0] << s;
    const u128 base = u128(1) << 64;
    for (std::size_t j = m - n + 1; j-- > 0;) {
      // The quotient digit's estimate from the top two digits, corrected at most twice against the third.
      const u128 num = (u128(un[j + n]) << 64) | un[j + n - 1];
      u128 qhat = num / vn[n - 1];
      u128 rhat = num % vn[n - 1];
      while (qhat >= base || qhat * vn[n - 2] > ((rhat << 64) | un[j + n - 2])) {
        --qhat;
        rhat += vn[n - 1];
        if (rhat >= base) break;
      }
      // Multiply and subtract qhat * v from the window un[j .. j + n].
      u64 borrow = 0, carry = 0;
      for (std::size_t i = 0; i < n; ++i) {
        const u128 p = qhat * vn[i] + carry;
        carry = u64(p >> 64);
        const u64 lo = u64(p), x = un[i + j];
        const u64 d = x - lo - borrow;
        borrow = (x < lo || (x == lo && borrow)) ? 1 : 0;
        un[i + j] = d;
      }
      {
        const u64 x = un[j + n];
        const u64 d = x - carry - borrow;
        borrow = (x < carry || (x == carry && borrow)) ? 1 : 0;
        un[j + n] = d;
      }
      if (borrow) {  // qhat was one too large: add v back
        --qhat;
        u64 c = 0;
        for (std::size_t i = 0; i < n; ++i) {
          const u128 t = u128(un[i + j]) + vn[i] + c;
          un[i + j] = u64(t), c = u64(t >> 64);
        }
        un[j + n] += c;
      }
      q.mag_[j] = u64(qhat);
    }
    for (std::size_t i = 0; i < n; ++i) r.mag_[i] = (un[i] >> s) | (s ? un[i + 1] << (64 - s) : 0);
  }
};

}  // namespace palladion::graph::check::exact
