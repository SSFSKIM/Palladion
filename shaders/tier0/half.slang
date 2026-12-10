// Y5's halves (palladion/render/tier0/gpu_resolve.h, Rounding; C1 FD10, Rounding).
// f2h is the device's cast: on SPIR-V GLSL.std.450 PackHalf2x16, which needs no 16-bit capability
// (Slang's f32tof16 there goes through a half type and declares Float16 and Int16); on Metal, a
// conversion to half. The CPU's to_half (gpu_resolve.cpp) is the rule it must equal: round to
// nearest, ties to even, subnormals kept, a magnitude from 65520 up an infinity (below that it rounds
// to at most 65504). tier0-gpu's mirror row (b_s identical) and tier0-xbackend (b_s hashes equal
// across the hosts) fail if a device's cast moves off it; the reported HalfEncode
// (cpp/render/tier1/tests/half_encode_test.cpp) runs it over every finite float and both infinities.
// A NaN is outside the rule.
uint f2h(float f) {
  __target_switch {
  case spirv:
    float2 v = float2(f, 0.0);
    return spirv_asm { result:$$uint = OpExtInst glsl450 PackHalf2x16 $v };
  default:
    return f32tof16(f);
  }
}
// Ported from S1 (spike/s1 at 5197ba0, shaders/half.slang): a half's value with integer ops only.
float h2f(uint h) {
  uint sign = (h & 0x8000u) << 16;
  uint e = (h >> 10) & 0x1Fu, m = h & 0x3FFu;
  if (e == 0u) { float v = float(m) * 5.9604644775390625e-8; return sign != 0u ? -v : v; }
  if (e == 31u) return asfloat(sign | 0x7F800000u | (m << 13));
  return asfloat(sign | ((e + 112u) << 23) | (m << 13));
}
