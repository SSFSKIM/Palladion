// Exact float32 primitives for kernels that reproduce CPU arithmetic (spikes/tier0n): division and square
// root correctly rounded (IEEE round to nearest, ties to even) with integer arithmetic only, so they hold on
// any device whatever its native division and sqrt precision (Vulkan allows 2.5 ulp for division; Metal has
// no binary64). Every other float op the kernels use (+ - * and comparisons) is correctly rounded on every
// device; contraction is prevented by spv_tool.py's NoContraction pass (and on Metal by the compile option).
#pragma once

// |x| as m * 2^(e - 150) with m in [2^23, 2^24) (subnormals normalised); x finite and nonzero.
void unpack_f32(float x, out uint m, out int e) {
  uint bits = asuint(x) & 0x7fffffffu;
  int be = int(bits >> 23);
  m = bits & 0x7fffffu;
  if (be == 0) {
    uint s = firstbithigh(m);  // m != 0
    m = m << (23u - s);
    be = 1 - int(23u - s);
  } else {
    m |= 0x800000u;
  }
  e = be;
}

// sign | (Q + f) * 2^s correctly rounded to a float, Q in [2^23, 2^24), f in [0, 1): `hc` compares f with 1/2
// (-1 below, 0 equal, +1 above) and `fnz` says f != 0 (both needed: the subnormal range rounds at a coarser bit).
float pack_f32(uint sign, uint Q, int s, int hc, bool fnz) {
  int be = s + 150;
  if (be >= 1) {
    if (hc > 0 || (hc == 0 && (Q & 1u) != 0u)) Q += 1u;
    if (Q == 0x1000000u) { Q = 0x800000u; be += 1; }
    if (be >= 255) return asfloat(sign | 0x7f800000u);
    return asfloat(sign | (uint(be) << 23) | (Q & 0x7fffffu));
  }
  int d = 1 - be;  // shift into the subnormal range
  if (d >= 26) return asfloat(sign);
  uint low = Q & ((1u << uint(d)) - 1u), half = 1u << uint(d - 1);
  uint q = Q >> uint(d);
  if (low > half || (low == half && (fnz || (q & 1u) != 0u))) q += 1u;
  return asfloat(sign | q);
}

float div_rn(float a, float b) {
  uint sign = (asuint(a) ^ asuint(b)) & 0x80000000u;
  if (isnan(a) || isnan(b)) return asfloat(0x7fc00000u);
  if (isinf(a)) return isinf(b) ? asfloat(0x7fc00000u) : asfloat(sign | 0x7f800000u);
  if (isinf(b)) return asfloat(sign);
  if (b == 0.0) return a == 0.0 ? asfloat(0x7fc00000u) : asfloat(sign | 0x7f800000u);
  if (a == 0.0) return asfloat(sign);
  uint ma, mb;
  int ea, eb;
  unpack_f32(a, ma, ea);
  unpack_f32(b, mb, eb);
  uint sh = ma >= mb ? 23u : 24u;  // the quotient of the scaled mantissas lies in [2^23, 2^24)
  uint64_t N = uint64_t(ma) << sh;
  uint64_t Q64 = N / uint64_t(mb);
  uint r = uint(N - Q64 * uint64_t(mb));
  uint64_t r2 = uint64_t(r) * 2u;
  int hc = r2 > uint64_t(mb) ? 1 : (r2 == uint64_t(mb) ? 0 : -1);
  return pack_f32(sign, uint(Q64), ea - eb - int(sh), hc, r != 0u);
}

// div_rn's result, bit for bit, without its 64-bit division (Apple GPUs and NVIDIA have no hardware 64-bit integer
// divide: it is a software loop). Only the quotient of the mantissas changes how it is found.
// CONTRACT of the inner quotient step (part of the function's definition for every executor that uses it): it is
// valid only for mantissas ma, mb both in [2^23, 2^24), which unpack_f32 guarantees for finite nonzero operands
// (the specials return before it). Outside that range the error bound below does not hold and the result may be
// wrong. tools/fastdiv_check.cpp guards the step with a check that fails on any other input, and shows the guard
// fires on a directed out-of-range call.
//   - The operands of the quotient are always the mantissas ma, mb in [2^23, 2^24), whatever a and b are (exponents
//     and subnormals are unpacked as in div_rn), so one bound covers every caller. Q = floor(N / mb), N = ma 2^sh,
//     sh = 23 (ma >= mb) or 24 (ma < mb), so Q is in [2^23, 2^24) and t = ma / mb is in [1, 2) or [0.5, 1).
//   - The estimate: t' = float(ma) / float(mb) natively (both conversions exact). Vulkan and Metal bound float
//     division by 2.5 ulp of the exact quotient (normal operands), and ulp(t) 2^sh = 1 in both binades, so
//     |t' 2^sh - t 2^sh| <= 2.5 (the scaling by 2^sh is exact), and q = floor(t' 2^sh) is within 3 of Q.
//   - The remainder in 32 bits: r = N - q mb is computed modulo 2^32 (both products' low words). It is exact as an
//     int32 because |r| <= 4 mb < 2^26 when |q - Q| <= 3 (it stays exact for any |q - Q| < 127).
//   - Corrections: up to 4 steps each way (one more than the bound needs) bring r into [0, mb); then q = Q.
// tools/fastdiv_check.cpp mirrors div_rn and this in C++ and compares them bit for bit, with the native quotient
// perturbed by up to 4 ulp either way.
float div_rn_fast(float a, float b) {
  uint sign = (asuint(a) ^ asuint(b)) & 0x80000000u;
  if (isnan(a) || isnan(b)) return asfloat(0x7fc00000u);
  if (isinf(a)) return isinf(b) ? asfloat(0x7fc00000u) : asfloat(sign | 0x7f800000u);
  if (isinf(b)) return asfloat(sign);
  if (b == 0.0) return a == 0.0 ? asfloat(0x7fc00000u) : asfloat(sign | 0x7f800000u);
  if (a == 0.0) return asfloat(sign);
  uint ma, mb;
  int ea, eb;
  unpack_f32(a, ma, ea);
  unpack_f32(b, mb, eb);
  uint sh = ma >= mb ? 23u : 24u;
  const float t = float(ma) / float(mb);
  uint q = uint(floor(t * (sh == 23u ? 8388608.0f : 16777216.0f)));
  int r = int((ma << sh) - q * mb);  // N - q mb modulo 2^32: exact (above)
  [ForceUnroll] for (uint i = 0u; i < 4u; ++i) {
    if (r < 0) { q -= 1u; r += int(mb); }
  }
  [ForceUnroll] for (uint i = 0u; i < 4u; ++i) {
    if (r >= int(mb)) { q += 1u; r -= int(mb); }
  }
  const uint r2 = uint(r) * 2u;  // < 2^25
  int hc = r2 > mb ? 1 : (r2 == mb ? 0 : -1);
  return pack_f32(sign, q, ea - eb - int(sh), hc, r != 0);
}
float sqrt_rn(float x) {
  if (isnan(x) || x < 0.0) return x == 0.0 ? x : asfloat(0x7fc00000u);
  if (x == 0.0 || isinf(x)) return x;
  uint m;
  int e;
  unpack_f32(x, m, e);
  int k = e - 150;
  uint64_t M;
  int t;
  if ((k & 1) != 0) {  // odd: m * 2^k = (2m) * 2^(k-1)
    M = uint64_t(m) << 23;  // (2m) << 22
    t = (k - 1 - 22) / 2;
  } else {
    M = uint64_t(m) << 24;
    t = (k - 24) / 2;
  }
  uint R = uint(sqrt(float(M)));
  [MaxIters(4)] for (int i = 0; i < 4 && uint64_t(R) * uint64_t(R) > M; ++i) R -= 1u;
  [MaxIters(4)] for (int i = 0; i < 4 && uint64_t(R + 1u) * uint64_t(R + 1u) <= M; ++i) R += 1u;
  uint64_t rem = M - uint64_t(R) * uint64_t(R);
  if (rem > uint64_t(R)) R += 1u;
  if (R == 0x1000000u) { R = 0x800000u; t += 1; }
  return asfloat((uint(t + 150) << 23) | (R & 0x7fffffu));
}
