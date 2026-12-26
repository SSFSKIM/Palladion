// A formula's arithmetic in binary32, to the bit, for the processor and for a kernel: one text that C++ and Slang both
// compile. A curve of a formula can then be made by either and have the same points.
//
// The operations of a GPU that round as the processor's do are + - *, comparisons, conversions of integers and what is
// done to bits. Division and the root have a text for each side, f32_div and f32_sqrt, and give IEEE's number on both
// (exact_f32.slang builds it from integers). Everything else here is made of these, so nothing calls the driver's sin,
// exp or pow, whose last bits are each driver's own. Neither side may fuse a product with a sum, or take (1 - (1 - x)) - x
// for 0: the C++ is compiled with -ffp-contract=off, and a shader library that reads this is one AS_WRITTEN.
//
// Small numbers and zeros. Apple's GPUs make 0 of a denormal and the others keep it. So a number of at most 2^-126 in size
// is 0 here, wherever an operation may leave one: f32_tidy, which a constant or an input goes through too. (At most, and
// not below: some devices round before they look and some after.) Inside a function an operation may still meet a
// denormal, but only as a term that vanishes beside another. A zero's sign means nothing: no result here depends on it,
// and f32_tidy takes it away from what leaves a kernel. Of a NaN only that it is one is kept.
//
// A formula made of these lies within the operation table's bound on an evaluation in binary32 wherever it has one, or
// within 2^-100 of that (f32_bound; expr_ops.h, cpp/eval/tests/expr_line_test.cpp).
//
// Accuracy, against the exact value, over every input of one and samples of two (cpp/eval/tests/f32_test.cpp), in units of
// the last place:
//   exp, log, pow                  1.03
//   sin, cos                       1.03 up to 12800 in size, and beyond, where an input's own last bit is a thousandth of a
//                                  radian and more, 1.9 of 2^-24
//   sinh, cosh, tanh               1.7
//   asin, acos, atan, atan2, tan   2.5 (tan up to 12800)
//   mod                            exact where it is a remainder, rounded once where b is added; a NaN past a quotient of 2^22
#pragma once
#ifdef __cplusplus
#include <bit>
#include <cmath>
#include <cstdint>
#define PLD_F32 inline
namespace palladion::formula {
using uint = std::uint32_t;
inline uint asuint(float x) { return std::bit_cast<uint>(x); }
inline int asint(float x) { return std::bit_cast<int>(x); }
inline float asfloat(uint x) { return std::bit_cast<float>(x); }
inline float floor(float x) { return std::floor(x); }
inline float ceil(float x) { return std::ceil(x); }
inline float f32_quotient(float a, float b) { return a / b; }
inline float f32_root(float x) { return std::sqrt(x); }
#else
#define PLD_F32
#include "exact_f32.slang"
#endif

PLD_F32 float f32_inf() { return asfloat(0x7f800000u); }
PLD_F32 float f32_nan() { return asfloat(0x7fc00000u); }
PLD_F32 bool f32_is_nan(float x) { return (asuint(x) & 0x7fffffffu) > 0x7f800000u; }
PLD_F32 bool f32_is_finite(float x) { return (asuint(x) & 0x7f800000u) != 0x7f800000u; }
PLD_F32 float f32_abs(float x) { return asfloat(asuint(x) & 0x7fffffffu); }
// x with its sign turned where `turn`'s highest bit is set.
PLD_F32 float f32_turn(float x, uint turn) { return asfloat(asuint(x) ^ (turn & 0x80000000u)); }
PLD_F32 float f32_tidy(float x) { return (asuint(x) & 0x7fffffffu) <= 0x00800000u ? 0.0f : x; }

PLD_F32 float f32_add(float a, float b) { return f32_tidy(a + b); }
PLD_F32 float f32_sub(float a, float b) { return f32_tidy(a - b); }
PLD_F32 float f32_mul(float a, float b) { return f32_tidy(a * b); }
PLD_F32 float f32_div(float a, float b) {
  if (b == 0.0f) return a == 0.0f || f32_is_nan(a) ? f32_nan() : f32_turn(f32_inf(), asuint(a));
  return f32_tidy(f32_quotient(a, b));
}
PLD_F32 float f32_sqrt(float x) { return x < 0.0f ? f32_nan() : f32_root(x); }
PLD_F32 float f32_min(float a, float b) { return f32_is_nan(a) ? a : f32_is_nan(b) || b < a ? b : a; }
PLD_F32 float f32_max(float a, float b) { return f32_is_nan(a) ? a : f32_is_nan(b) || a < b ? b : a; }
PLD_F32 float f32_floor(float x) { return floor(x); }
PLD_F32 float f32_ceil(float x) { return ceil(x); }
// The nearest integer, for |x| < 2^23. A half goes away from zero.
PLD_F32 int f32_nearest(float x) { return int(x + (x < 0.0f ? -0.5f : 0.5f)); }

// The binary digits of 2 / pi, 32 to a word, after a word of zeros.
PLD_F32 uint f32_two_over_pi(uint word) {
  switch (word) {
    case 0u: return 0u;
    case 1u: return 0xa2f9836eu;
    case 2u: return 0x4e441529u;
    case 3u: return 0xfc2757d1u;
    case 4u: return 0xf534ddc0u;
    case 5u: return 0xdb629599u;
    case 6u: return 0x3c439041u;
    default: return 0xfe5163abu;
  }
}
// |x| = k pi/2 + r + tail, with k modulo 4 and |r| at most pi/4.
struct F32Turn {
  float r, tail;
  uint k;
};
// Of an x up to 12800 in size, k has at most 13 bits, and the first three parts of pi/2 at most 11, so each product with
// k is exact, and the first two differences are.
PLD_F32 F32Turn f32_turn_near(float x) {
  F32Turn o;
  const int k = f32_nearest(x * 0.636619747f);
  const float n = float(k), a = (x - n * 1.5703125f) - n * 4.83751297e-4f, b = n * 7.54953362e-8f;
  o.r = a - b;
  o.tail = ((a - o.r) - b) - n * 2.56334407e-12f;
  o.k = uint(k);
  return o;
}
// Of any finite x of 12800 or more: x is a whole number m times a power of 2, so of m times the digits of 2 / pi those that
// stand for whole turns can be left out, and integers hold the rest.
PLD_F32 F32Turn f32_turn_far(float x) {
  F32Turn o;
  const uint i = asuint(x) & 0x7fffffffu, m = (i & 0x007fffffu) | 0x00800000u;
  const uint at = (i >> 23) - 120u, word = at >> 5, shift = 32u - (at & 31u);
  const uint64_t d0 = f32_two_over_pi(word), d1 = f32_two_over_pi(word + 1u), d2 = f32_two_over_pi(word + 2u), d3 = f32_two_over_pi(word + 3u);
  const uint64_t low = uint64_t(m) * uint64_t(uint(((d2 << 32) | d3) >> shift));
  const uint64_t mid = uint64_t(m) * uint64_t(uint(((d1 << 32) | d2) >> shift)) + (low >> 32);
  const uint turns = m * uint(((d0 << 32) | d1) >> shift) + uint(mid >> 32);  // x / (2 pi), what is after the point
  const int part = int((turns << 2) | (uint(mid) >> 30));                       // what is left of a quarter, from -1/2 to 1/2
  const float r = float(part >> 7) * 4.68133798e-8f;
  const uint k = (turns >> 30) + (part < 0 ? 1u : 0u);
  o.r = x < 0.0f ? -r : r;
  o.tail = 0.0f;
  o.k = x < 0.0f ? 0u - k : k;
  return o;
}
// The sine and the cosine of x.
struct F32SinCos {
  float s, c;
};
PLD_F32 F32SinCos f32_sincos(float x) {
  F32SinCos o;
  if (!f32_is_finite(x)) {
    o.s = f32_nan();
    o.c = f32_nan();
    return o;
  }
  F32Turn t;
  if (f32_abs(x) < 12800.0f) t = f32_turn_near(x);
  else t = f32_turn_far(x);
  const float r = t.r, tail = t.tail, z = r * r;
  const float s = r + (tail + r * z * (-1.66666546e-1f + z * (8.33216087e-3f + z * -1.95152959e-4f)));
  const float h = 0.5f * z, w = 1.0f - h;
  const float c = w + (((1.0f - w) - h) + (z * z * (4.16666456e-2f + z * (-1.38873163e-3f + z * 2.44331571e-5f)) - r * tail));
  const bool odd = (t.k & 1u) != 0u;
  o.s = f32_turn(odd ? c : s, t.k << 30);
  o.c = f32_turn(odd ? s : c, (t.k + 1u) << 30);
  return o;
}
PLD_F32 float f32_sin(float x) { return f32_sincos(x).s; }
PLD_F32 float f32_cos(float x) { return f32_sincos(x).c; }
PLD_F32 float f32_tan(float x) {
  const F32SinCos t = f32_sincos(x);
  return f32_div(t.s, t.c);
}

// 2^n e^(r + tail), for |r| at most ln 2 / 2, n of at least -150, and a value that is a finite number.
PLD_F32 float f32_exp_scaled(float r, float tail, int n) {
  const float z = r * r;
  const float p = r + (tail + z * (4.99999940e-1f + r * (1.66665196e-1f + r * (4.16683927e-2f + r * (8.36878084e-3f + r * 1.38144672e-3f)))));
  if (n < -120) return f32_tidy(asfloat(asuint(1.0f + p) + (uint(n + 64) << 23)) * 5.42101086e-20f);  // 2^-64
  return asfloat(asuint(1.0f + p) + (uint(n) << 23));
}
PLD_F32 float f32_exp_halved(float x, int times) {
  const int n = f32_nearest(x * 1.44269502f);
  const float m = float(n), a = x - m * 6.93359375e-1f, b = m * -2.12194442e-4f, r = a - b;
  return f32_exp_scaled(r, (a - r) - b, n - times);
}
PLD_F32 float f32_exp(float x) {
  if (!(x <= 88.7228317f)) return f32_is_nan(x) ? x : f32_inf();
  if (x < -88.0f) return 0.0f;
  return f32_exp_halved(x, 0);
}
PLD_F32 float f32_log(float x) {
  if (!(x > 0.0f)) return x == 0.0f ? -f32_inf() : f32_nan();
  if (!f32_is_finite(x)) return x;
  const uint i = asuint(x) + (0x3f800000u - 0x3f3504f3u);  // x = 2^k (1 + f), with 1 + f from sqrt(1/2) to sqrt 2
  const float k = float(int(i >> 23) - 127), f = asfloat((i & 0x007fffffu) + 0x3f3504f3u) - 1.0f, z = f * f;
  const float p = -2.49999940e-1f + f * (2.00007141e-1f + f * (-1.66680574e-1f + f * (1.42493233e-1f + f * (-1.24201410e-1f +
                  f * (1.16769984e-1f + f * (-1.15146101e-1f + f * 7.03768358e-2f))))));
  const float y = f * z * (3.33333313e-1f + f * p) + k * -2.12194442e-4f;
  return (f + (y - 0.5f * z)) + k * 6.93359375e-1f;
}

// a^b as C has it. After FreeBSD's e_powf.c, which works in binary32 alone: log2 a in two parts, times b in two parts,
// and 2 to that. It is changed in what is around the arithmetic, and in the last step, which is f32_exp_scaled here.
//   Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
//   Developed at SunPro, a Sun Microsystems, Inc. business. Permission to use, copy, modify, and distribute this
//   software is freely granted, provided that this notice is preserved.
PLD_F32 float f32_high(float x) { return asfloat(asuint(x) & 0xfffff000u); }
PLD_F32 float f32_pow(float a, float b) {
  if (b == 0.0f || a == 1.0f) return 1.0f;
  if (f32_is_nan(a) || f32_is_nan(b)) return f32_nan();
  if (b == 1.0f) return a;
  if (b == 2.0f) return f32_mul(a, a);
  const float x = f32_abs(a), y = f32_abs(b);
  const bool whole = y >= 8388608.0f || f32_floor(y) == y;
  const bool odd = whole && y < 16777216.0f && (uint(y) & 1u) != 0u;
  const uint sign = a < 0.0f && odd ? 0x80000000u : 0u;
  if (x == 0.0f || !f32_is_finite(x) || !f32_is_finite(y)) {
    if (x == 1.0f) return 1.0f;
    return f32_turn((x > 1.0f) == (b > 0.0f) ? f32_inf() : 0.0f, sign);
  }
  if (a < 0.0f && !whole) return f32_nan();
  if (x == 1.0f) return f32_turn(1.0f, sign);
  // The nearest x to 1 is 2^-24 from it, so past 2^31 every power is out of the range.
  if (y > 2147483648.0f) return f32_turn((x > 1.0f) == (b > 0.0f) ? f32_inf() : 0.0f, sign);

  // log2 x = n + (0 or log2 1.5) + zh + zl, by the series in s = (m - p) / (m + p), p being 1 or 1.5.
  uint bits = asuint(x);
  int n = int(bits >> 23) - 127;
  const uint j = bits & 0x007fffffu;
  bits = j | 0x3f800000u;
  const bool upper = j > 0x1cc471u && j < 0x5db3d7u;
  if (j >= 0x5db3d7u) {
    n += 1;
    bits -= 0x00800000u;
  }
  const float m = asfloat(bits), p = upper ? 1.5f : 1.0f, dh = upper ? 5.84960938e-1f : 0.0f, dl = upper ? 1.56322085e-6f : 0.0f;
  const float u = m - p, d = m + p;
  const float v = f32_quotient(1.0f, d);
  const float s = u * v, sh = f32_high(s);
  float th = f32_high(d), tl = m - (th - p);
  const float sl = v * ((u - sh * th) - sh * tl);
  const float q = s * s, qh = sh * sh;
  const float r = q * q * (6.00000024e-1f + q * (4.28571433e-1f + q * (3.33333343e-1f + q * (2.72728115e-1f + q * (2.30660751e-1f +
                  q * 2.06975013e-1f))))) + sl * (sh + s);
  th = f32_high(3.0f + qh + r);
  tl = r - ((th - 3.0f) - qh);
  const float g = sh * th, h = sl * th + tl * s;
  const float ph = f32_high(g + h), pl = h - (ph - g);
  const float zh = 9.61914062e-1f * ph, zl = -1.17368574e-4f * ph + pl * 9.61796701e-1f + dl;
  const float e = float(n);
  const float l1 = f32_high(((zh + zl) + dh) + e), l2 = zl - (((l1 - e) - dh) - zh);

  const float b1 = f32_high(b);
  const float lo = (b - b1) * l1 + b * l2, hi = b1 * l1, z = lo + hi;
  if (z >= 128.0f) return f32_turn(f32_inf(), sign);
  if (z < -127.0f) return 0.0f;
  const int k = f32_nearest(z);
  const float f = hi - float(k), t = asfloat(asuint(lo + f) & 0xffff8000u);
  const float c = t * 6.93145752e-1f, w = (lo - (t - f)) * 6.93147182e-1f + t * 1.42860654e-6f, y0 = c + w;
  return f32_turn(f32_exp_scaled(y0, w - (y0 - c), k), sign);
}

// atan of n / d for 0 <= n <= d, and what is added to it: with n past 0.41 d, atan(n/d) = pi/4 + atan((n - d) / (n + d)).
PLD_F32 float f32_atan_of(float n, float d) {
  const bool far = n > 0.414213568f * d;
  const float x = f32_div(far ? f32_sub(n, d) : n, far ? f32_add(n, d) : d), z = x * x;
  const float y = x + x * z * (-3.33329499e-1f + z * (1.99777111e-1f + z * (-1.38776854e-1f + z * 8.05374458e-2f)));
  return far ? 7.85398185e-1f + (y - 2.18556941e-8f) : y;
}
PLD_F32 float f32_atan(float x) {
  if (f32_is_nan(x)) return x;
  const float a = f32_abs(x);
  if (!f32_is_finite(x)) return f32_turn(1.57079637f, asuint(x));
  const float y = a > 1.0f ? 1.57079637f - (f32_atan_of(1.0f, a) + 4.37113883e-8f) : f32_atan_of(a, 1.0f);
  return f32_tidy(f32_turn(y, asuint(x)));
}
// The angle of the point (x, y), from above -pi to pi; 0 for a point at the origin.
PLD_F32 float f32_atan2(float y, float x) {
  if (f32_is_nan(x) || f32_is_nan(y)) return f32_nan();
  float a = f32_abs(x), b = f32_abs(y);
  if (a == 0.0f && b == 0.0f) return 0.0f;
  if (!f32_is_finite(a) || !f32_is_finite(b)) {  // a corner of the plane, as C has it
    const bool wide = !f32_is_finite(a), tall = !f32_is_finite(b);
    a = wide ? 1.0f : 0.0f;
    b = tall ? 1.0f : 0.0f;
  }
  // So that their sum is a finite number, and their difference no denormal.
  const float scale = a > 1.0e+30f || b > 1.0e+30f ? 0.25f : a < 1.0e-30f && b < 1.0e-30f ? 1.07374182e+09f : 1.0f;
  a = f32_mul(a, scale);
  b = f32_mul(b, scale);
  const float t = b > a ? 1.57079637f - (f32_atan_of(a, b) + 4.37113883e-8f) : f32_atan_of(b, a);
  const float r = x < 0.0f ? 3.14159274f - (t + 8.74227766e-8f) : t;
  return f32_tidy(y < 0.0f ? -r : r);
}

// asin x = x + x^3 f(x^2) up to a half; beyond, pi/2 - 2 asin sqrt((1 - x) / 2).
PLD_F32 float f32_asin_of(float x, float z) {
  return x + x * z * (1.66667521e-1f + z * (7.49530047e-2f + z * (4.54700254e-2f + z * (2.41813120e-2f + z * 4.21631992e-2f))));
}
PLD_F32 float f32_asin(float x) {
  const float a = f32_abs(x);
  if (!(a <= 1.0f)) return f32_nan();
  if (a <= 0.5f) return f32_tidy(f32_asin_of(x, x * x));
  const float z = 0.5f * (1.0f - a), s = f32_sqrt(z);
  return f32_turn(1.57079637f - (2.0f * f32_asin_of(s, z) + 4.37113883e-8f), asuint(x));
}
PLD_F32 float f32_acos(float x) {
  const float a = f32_abs(x);
  if (!(a <= 1.0f)) return f32_nan();
  if (a <= 0.5f) return 1.57079637f - (f32_asin_of(x, x * x) + 4.37113883e-8f);
  const float z = 0.5f * (1.0f - a), y = 2.0f * f32_asin_of(f32_sqrt(z), z);
  return x < 0.0f ? 3.14159274f - (y + 8.74227766e-8f) : y;
}

// e^a / 2 for a not below 0: a finite number for as long as sinh and cosh are.
PLD_F32 float f32_half_exp(float a) {
  if (!(a <= 89.4159851f)) return f32_is_nan(a) ? a : f32_inf();
  return f32_exp_halved(a, 1);
}
PLD_F32 float f32_sinh(float x) {
  const float a = f32_abs(x), z = x * x;
  if (a < 1.0f) return f32_tidy(x + x * z * (1.66667163e-1f + z * (8.33028369e-3f + z * 2.03721909e-4f)));
  const float h = f32_half_exp(a);
  return f32_turn(h - f32_div(0.25f, h), asuint(x));
}
PLD_F32 float f32_cosh(float x) {
  const float h = f32_half_exp(f32_abs(x));
  return h + f32_div(0.25f, h);
}
PLD_F32 float f32_tanh(float x) {
  const float a = f32_abs(x), z = x * x;
  if (f32_is_nan(x)) return x;
  if (a < 0.625f) return f32_tidy(x + x * z * (-3.33332819e-1f + z * (1.33314422e-1f + z * (-5.37397154e-2f + z * (2.06390887e-2f + z * -5.70498872e-3f)))));
  if (a > 10.0f) return f32_turn(1.0f, asuint(x));
  return f32_turn(1.0f - f32_div(2.0f, f32_exp(2.0f * a) + 1.0f), asuint(x));
}

// a mod b with b's sign, as the operation table has it (cpp/eval/include/palladion/eval/expr_ops.h): the remainder of
// the sizes is exact, from integers whose difference fits 32 bits though the products don't.
PLD_F32 float f32_mod(float a, float b) {
  if (!f32_is_finite(a) || f32_is_nan(b) || b == 0.0f) return f32_nan();
  if (a == 0.0f) return 0.0f;
  const float x = f32_abs(a), y = f32_abs(b);
  float r = x;
  if (x >= y) {
    const float quotient = f32_quotient(x, y);
    if (!(quotient < 4194304.0f)) return f32_nan();
    const uint i = asuint(x), j = asuint(y), ex = i >> 23, ey = j >> 23;
    const uint mx = (i & 0x007fffffu) | 0x00800000u, my = (j & 0x007fffffu) | 0x00800000u;
    int left = int((mx << (ex - ey)) - uint(f32_floor(quotient)) * my);
    if (left < 0) left += int(my);  // the quotient was rounded up to a whole number
    if (ey > 23u) r = f32_tidy(float(left) * asfloat((ey - 23u) << 23));
    else r = f32_tidy((float(left) * asfloat((ey + 41u) << 23)) * 5.42101086e-20f);  // 2^-64
  }
  const bool apart = (a < 0.0f) != (b < 0.0f);
  if (apart && r != 0.0f) r = f32_sub(y, r);
  return b < 0.0f ? -r : r;
}
#ifdef __cplusplus
}  // namespace palladion::formula
#endif
#undef PLD_F32
