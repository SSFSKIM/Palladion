// IEEE binary16 <-> binary32 for every value Tier 1 and the frame store as halves (C1 FD10, Rounding).
// Encoding (f2h) is the device's cast, after a clamp to the largest half (65504): radiance is
// pre-exposed (tier1_scene.slang), so only a degenerate highlight reaches it, and an infinity would
// turn the resolve's S / W into NaN. A stored value is made representable in the shader before any
// store, so no attachment store or storage write rounds it again; what binds is that one host and
// preset give the same bits every time, not which rounding the cast uses. On SPIR-V the cast is
// GLSL.std.450 PackHalf2x16, which needs no 16-bit capability (Slang's f32tof16 there goes through a
// half type and declares Float16 and Int16); on Metal, a conversion to half. A NaN is outside the
// contract: clamp and min are undefined on one in SPIR-V.
// The integer encode this replaced (round to nearest, ties to even, subnormals kept, after Y5's
// shaders/tier0/half.slang) stays on the CPU as detail::half_bits (cpp/render/tier1/src/tier1.cpp),
// the oracle of HalfEncode (pld_render_tier1_half_encode: every finite float and both infinities
// through this f2h, reported by the gate's gpu-smoke on each GPU host and failing nothing). On every
// hashed frame of W-3d on both gate hosts the cast stored the same bits as that rule (K6.f).
// One thing depends on the cast keeping half subnormals: tier1_card.slang's cardLayerKept decides on
// an encoded alpha being non-zero, so a device that flushes them drops the faintest card layers;
// HalfEncode's report is where such a device shows.
// Decoding (h2f, unpackHalf2) goes through the device: a half's value as a float is exact by any means.
// On SPIR-V it is GLSL.std.450 UnpackHalf2x16; on Metal, as_type<half>.
// FrameGpuTest.HalfDecodeIsTheExactValueOfEveryHalf (pld_render_frame_gpu_test, every GPU host) checks it
// against the exact value of all 65,536 halves.
#pragma once

// [ForceInline] on what a tile fragment computes: Slang inlines it, so no call of it is left for the
// Metal compiler to keep, and the tile variant shades at pixel rate (tier1_tile.slang, "Inlining").
[ForceInline]
uint f2h(float f) {
    float c = clamp(f, -65504.0, 65504.0);
    __target_switch {
    case spirv:
        float2 v = float2(c, 0.0);
        return spirv_asm { result:$$uint = OpExtInst glsl450 PackHalf2x16 $v };
    default:
        return f32tof16(c);
    }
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
