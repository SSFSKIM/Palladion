// The forms' rounding functions (C12 N3, contract NX6, "Product types and forms"): what a kernel that writes a component
// of a form stores, and what a fused kernel that elides the component uses in its place. Shared by every fused kernel of
// the engine (N4's, N5's) and by N3's test kernels; imported as palladion.graph.forms.
//
// The rule they keep: the rounding to a form is the SAME function in the fused kernel and in the unfused chain on a
// device, and not one the device or a compiler may drop or choose (C12's writer's ruling, after graph-check found both
// Vulkan drivers dropping the binary16 cast's round trip; a store to a binary16 texture rounds toward zero on Metal as on
// both Vulkan drivers, so only the dropped round trip was Vulkan's, and Metal passed by keeping it). It has two halves:
//  - a fused kernel that elides a product applies the form's function here where the unfused chain would have stored
//    and loaded it (fusion's second condition), and that function is built from integer operations on the bits, which
//    no compiler may fold away;
//  - every kernel that writes a component of the form applies the same function before its store, so the value that
//    reaches the store is already exactly representable and the device's own conversion has nothing left to choose; a
//    load gives it back exactly.
// Whether this holds per executor is what graph-check's fusion arm shows (fused equals unfused, bit for bit).
//
// Every function is straight-line: no loop, no table, no index taken from data.
module forms;

// ---- binary16 (RGBA16Float, R16Float, RG16Float) ------------------------------------------------------------------
// A float as the binary16 value a half-float format holds, as a binary32: clamped to the largest finite half (65504),
// then rounded to nearest even at binary16's precision, subnormal halves kept (no flush) and the sign kept (both zeros),
// built from integer operations on the float's bits as unorm8Value is: no device cast, no pack or unpack, no target
// switch, so the same bits on every device and target. A NaN is outside the contract (clamp is undefined on one in
// SPIR-V). Its CPU model is cpp/graph/check/exact.cpp's round_half, the same integer steps.
//
// With e the biased binary32 exponent and m the significand with its leading bit (2^23 <= m < 2^24): a normal half
// (e >= 113, |x| >= 2^-14) keeps 11 significant bits, so the low s = 13 bits are rounded off; a subnormal half keeps
// the multiples of 2^-24, so s = 126 - e, capped at 25 (every bit, and m < 2^24 is below the half-way point: zero).
// The rounded m is a multiple of 2^s that is 0 or at least 2^23 (a carry to 2^24 moves the exponent up by one, which
// adding m - 2^23 to e << 23 does by itself).
public float roundHalf(float x) {
    const uint b = asuint(clamp(x, -65504.0, 65504.0));
    const uint e = (b >> 23) & 0xFFu;
    const uint s = e >= 113u ? 13u : min(126u - e, 25u);
    const uint m = (b & 0x7FFFFFu) | 0x800000u;
    const uint q = m >> s;
    const uint r = m & ((1u << s) - 1u);
    const uint h = 1u << (s - 1u);
    const uint up = (r > h || (r == h && (q & 1u) != 0u)) ? 1u : 0u;
    const uint mag = (q + up) << s;
    const uint bits = mag == 0u ? 0u : (e << 23) + (mag - 0x800000u);
    return asfloat((b & 0x80000000u) | bits);
}
public float4 roundHalf4(float4 v) { return float4(roundHalf(v.x), roundHalf(v.y), roundHalf(v.z), roundHalf(v.w)); }
// The same by a name that shaders/tier1/half16.slang doesn't have: its roundHalf goes by the device's cast, which a driver may
// drop, and hides this one from a file that includes both.
public float formHalf(float x) { return roundHalf(x); }

// ---- 8-bit unsigned normalized (RGBA8Unorm, R8Unorm, RG8Unorm) -----------------------------------------------------

// The 8-bit code of a float: clamp to [0, 1], scale by 255, add a half, floor; two binary32 roundings (the product and
// the sum), the same code in every kernel that uses the form. It is round-half-up of the real c * 255 at every binary32
// value of [0, 1] but 128: at each of those (the value just below the half-code point (k + 1/2) / 255, for k = 0 and
// for k = 128 to 254, among them 0x3f010101, whose exact product is 128.49999994...) the sum rounds up to the next
// integer and the code is k + 1. The CPU model (cpp/graph/check/exact.cpp's unorm8_code) computes the same two
// roundings, and graph-check's Unorm8EncodeEqualsTheModel checks per executor that the device's code and value equal it
// at the binary32 neighbours of every half-code point. Measured, not assumed: one rounding (a contracted fma(c, 255,
// 0.5)) gives the same code at every binary32 value of [0, 1] (a sweep of all of them, 2026-12-12; check_test's
// Unorm8EncodeAtEveryHalfCodePoint repeats it near every half-code point and on a stride), so the contraction mark does
// not decide this function's result; what the device check holds is that its multiply and add each round as IEEE
// binary32.
public uint unorm8Code(float x) {
    const float c = clamp(x, 0.0, 1.0);
    return min(uint(floor(c * 255.0 + 0.5)), 255u);
}

// The float a load of code k gives: k / 255 rounded to nearest even, built exactly from integers (division is not
// correctly rounded on every GPU, and a constant 1/255 times k is not k / 255), with no division: 1/255 is
// 2^-8 + 2^-16 + 2^-24 + ..., so for 1 <= k <= 254 the binary expansion of k / 255 is the byte k repeated without end.
// Its first 32 bits are k * 0x01010101; shifted left by z, the leading zeros of k in its byte (z <= 7), into n, the
// leading bit sits at bit 31, the value is in [2^-(z+1), 2^-z), and n's bits 31..8 are the 24-bit significand with its
// leading bit. Bit 7 is the first bit dropped, still one of k's own (z <= 7); the bits after it are not all zero (the
// byte repeats without end), so there is no tie and rounding to nearest adds bit 7. No carry out of the significand:
// its 24 bits are all ones only for k = 255. The result is what the formats' rule of conversion gives (Vulkan's and
// Metal's c / (2^8 - 1)) when the device rounds it correctly; whether it does is what the fusion arm shows. The
// division form it replaced gives the same bits at every code (check_test's
// Unorm8ValueWithoutTheDivisionGivesTheSameBits). Straight-line: the ends are selected, not branched to.
public float unorm8Value(uint k) {
    const uint c = clamp(k, 1u, 254u);
    const uint z = 8u - uint(firstbithigh((c << 1) | 1u));  // never of 0, so no compiler adds a case for it
    const uint n = (c * 0x01010101u) << z;
    const uint m = (n >> 8) + ((n >> 7) & 1u);
    const float v = asfloat(((126u - z) << 23) + (m - (1u << 23)));
    return k == 0u ? 0.0 : (k >= 255u ? 1.0 : v);
}

// A float as the value an 8-bit unsigned normalized format holds and loads back.
public float roundUnorm8(float x) { return unorm8Value(unorm8Code(x)); }
public float4 roundUnorm84(float4 v) {
    return float4(roundUnorm8(v.x), roundUnorm8(v.y), roundUnorm8(v.z), roundUnorm8(v.w));
}

// ---- exact (R32Float, RGBA32Float, R32Uint) ------------------------------------------------------------------------

// A 32-bit float format holds every float: its rounding is the identity, and a fused kernel that elides such a product
// changes nothing by eliding it.
public float roundExact(float x) { return x; }
public float4 roundExact4(float4 v) { return v; }
