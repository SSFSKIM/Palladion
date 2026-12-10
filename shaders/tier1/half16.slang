// IEEE binary16 <-> binary32 for every value Tier 1 and the frame store as halves (C1 FD10, Rounding).
// Encoding (f2h) is integer code, rounded to nearest with ties to even and subnormals kept (the rule of
// Y5, shaders/tier0/half.slang, ported from S1 at 5197ba0): what a stored half holds is that rule's
// value, whatever the device's own conversion would round to. Values beyond the largest half clamp to
// it (65504): radiance is pre-exposed (tier1_scene.slang), so only a degenerate highlight reaches it,
// and an infinity would turn the resolve's S / W into NaN.
// Decoding (h2f, unpackHalf2) goes through the device: a half's value as a float is exact by any means,
// and the integer decode was most of the resolve's cost (K6.d: 37 ms of 85 on W-3d at 8 steps on the
// mini). On SPIR-V it is GLSL.std.450 UnpackHalf2x16, which needs no 16-bit capability (Slang's own
// f16tof32 there goes through a half type and declares Float16 and Int16); on Metal, as_type<half>.
// FrameGpuTest.HalfDecodeIsTheExactValueOfEveryHalf (pld_render_frame_gpu_test, every GPU host) checks it
// against the exact value of all 65,536 halves.
#pragma once

// [ForceInline] on what a tile fragment computes: Slang inlines it, so no call of it is left for the
// Metal compiler to keep, and the tile variant shades at pixel rate (tier1_tile.slang, "Inlining").
[ForceInline]
uint f2h(float f) {
    {   // K6.f arm a2 (measurement only): the device's conversion
        float c = clamp(f, -65504.0, 65504.0);
        __target_switch {
        case spirv:
            float2 v = float2(c, 0.0);
            return spirv_asm { result:$$uint = OpExtInst glsl450 PackHalf2x16 $v };
        default:
            return f32tof16(c);
        }
    }
    uint x = asuint(min(abs(f), 65504.0)) | (asuint(f) & 0x80000000u);
    uint sign = (x >> 16) & 0x8000u;
    int e = int((x >> 23) & 0xFFu) - 112;
    uint m = x & 0x7FFFFFu;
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

// Both halves of a word as floats, through the device's conversion (exact).
[ForceInline]
float2 unpackHalf2(uint w) {
    __target_switch {
    case spirv:
        return spirv_asm { result:$$float2 = OpExtInst glsl450 UnpackHalf2x16 $w };
    default:
        return float2(f16tof32(w & 0xFFFFu), f16tof32(w >> 16));
    }
}

// The low half of h as a float (the high 16 bits are ignored).
[ForceInline]
float h2f(uint h) { return unpackHalf2(h & 0xFFFFu).x; }

// The integer decode the device's is checked against (HalfDecode); no pass calls it.
float h2fInteger(uint h) {
    uint sign = (h & 0x8000u) << 16;
    uint e = (h >> 10) & 0x1Fu, m = h & 0x3FFu;
    if (e == 0u) { float v = float(m) * 5.9604644775390625e-8; return sign != 0u ? -v : v; }
    if (e == 31u) return asfloat(sign | 0x7F800000u | (m << 13));
    return asfloat(sign | ((e + 112u) << 23) | (m << 13));
}

// The value a half keeps of x: what every stored target of Tier 1 and the frame holds, written
// already representable so that no attachment store or storage write rounds it again.
float roundHalf(float x) { return h2f(f2h(x)); }
float3 roundHalf3(float3 v) { return float3(roundHalf(v.x), roundHalf(v.y), roundHalf(v.z)); }
float4 roundHalf4(float4 v) { return float4(roundHalf(v.x), roundHalf(v.y), roundHalf(v.z), roundHalf(v.w)); }

[ForceInline]
uint packHalf2(float a, float b) { return f2h(a) | (f2h(b) << 16); }
