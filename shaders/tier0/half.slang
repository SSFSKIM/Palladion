// Ported from S1 (spike/s1 at 5197ba0, shaders/half.slang).
// IEEE binary16 <-> binary32 with integer ops only (round to nearest even), so no target needs
// a 16-bit-float or 16-bit-int capability (slangc lowers f32tof16 to OpFConvert via half on SPIR-V,
// which requires shaderFloat16 + shaderInt16).
uint f2h(float f) {
    {   // K6.f arm t0d (measurement only): the device's conversion
        float c = f;
        __target_switch {
        case spirv:
            float2 v = float2(c, 0.0);
            return spirv_asm { result:$$uint = OpExtInst glsl450 PackHalf2x16 $v };
        default:
            return f32tof16(c);
        }
    }
  uint x = asuint(f);
  uint sign = (x >> 16) & 0x8000u;
  int e = int((x >> 23) & 0xFFu) - 112;
  uint m = x & 0x7FFFFFu;
  if (e >= 31) return sign | 0x7C00u;
  if (e <= 0) {
    if (e < -10) return sign;
    m |= 0x800000u;
    uint shift = uint(14 - e);
    uint h = m >> shift, rem = m & ((1u << shift) - 1u), halfway = 1u << (shift - 1u);
    if (rem > halfway || (rem == halfway && (h & 1u) != 0u)) h++;
    return sign | h;
  }
  uint h = (uint(e) << 10) | (m >> 13);
  uint rem = m & 0x1FFFu;
  if (rem > 0x1000u || (rem == 0x1000u && (h & 1u) != 0u)) h++;
  return sign | h;
}
float h2f(uint h) {
  uint sign = (h & 0x8000u) << 16;
  uint e = (h >> 10) & 0x1Fu, m = h & 0x3FFu;
  if (e == 0u) { float v = float(m) * 5.9604644775390625e-8; return sign != 0u ? -v : v; }
  if (e == 31u) return asfloat(sign | 0x7F800000u | (m << 13));
  return asfloat(sign | ((e + 112u) << 23) | (m << 13));
}
