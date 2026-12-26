// IEEE's quotient and root in binary32 on any device. A driver's own may be some units off in the last place (Vulkan
// allows 2.5 for a quotient), so each is taken as a guess of the 24-bit result, and the remainder, which integers of 32
// bits hold exactly though not the products it is the difference of, says which way and how far to go. The steps are enough
// for a quotient 3 units off and a root 8.
#pragma once

// a / b for finite a and b that are zero or at least 2^-126 in size; b not zero. A quotient below 2^-126 is 0.
float f32_quotient_finite(float a, float b) {
  const uint i = asuint(a), j = asuint(b), sign = (i ^ j) & 0x80000000u;
  const uint m = (i & 0x007fffffu) | 0x00800000u, d = (j & 0x007fffffu) | 0x00800000u;
  const bool less = m < d;
  uint q = uint(float(m) / float(d) * (less ? 16777216.0f : 8388608.0f));
  int r = int((m << (less ? 24 : 23)) - q * d);
  [ForceUnroll] for (uint n = 0u; n < 5u; ++n) {
    const bool under = r < 0, over = r >= int(d);
    q += under ? 0xffffffffu : over ? 1u : 0u;
    r += under ? int(d) : over ? -int(d) : 0;
  }
  if (2 * r > int(d) || (2 * r == int(d) && (q & 1u) != 0u)) q += 1u;
  const int e = int((i >> 23) & 255u) - int((j >> 23) & 255u) + (less ? 126 : 127);
  if (a == 0.0f || e < 1) return asfloat(sign);
  const uint size = (uint(e - 1) << 23) + q;  // q's leading bit, or a carry, steps the exponent
  return asfloat(sign | (e > 254 || size > 0x7f800000u ? 0x7f800000u : size));
}
// The same of any; what an infinity or a NaN gives.
float f32_quotient(float a, float b) {
  const uint i = asuint(a) & 0x7fffffffu, j = asuint(b) & 0x7fffffffu;
  if (i < 0x7f800000u && j < 0x7f800000u) return f32_quotient_finite(a, b);
  if (i > 0x7f800000u || j > 0x7f800000u || i == j) return asfloat(0x7fc00000u);
  return asfloat(((asuint(a) ^ asuint(b)) & 0x80000000u) | (j < 0x7f800000u ? 0x7f800000u : 0u));
}

// The root of x, zero or at least 2^-126: with x = m 2^(2 t) and m from 2^46 to 2^48, the whole root R of m has 24 bits.
float f32_root(float x) {
  const uint i = asuint(x);
  if (x == 0.0f || i >= 0x7f800000u) return x;
  const uint e = i >> 23, m = (i & 0x007fffffu) | 0x00800000u;
  const uint s = (e & 1u) != 0u ? 23u : 24u;  // m 2^(e - 150), with e - 150 - s even
  uint q = min(uint(sqrt(float(m) * (s == 23u ? 1.19209290e-7f : 2.38418579e-7f)) * 8388608.0f), 0x00ffffffu);
  int r = int((m << s) - q * q);
  [ForceUnroll] for (uint n = 0u; n < 8u; ++n) {
    const bool under = r < 0, over = r > int(2u * q);
    r += under ? int(2u * q - 1u) : over ? -int(2u * q + 1u) : 0;
    q += under ? 0xffffffffu : over ? 1u : 0u;
  }
  if (r > int(q)) q += 1u;
  return asfloat((((e + 148u - s) / 2u) << 23) + q);  // q's leading bit steps the exponent
}
