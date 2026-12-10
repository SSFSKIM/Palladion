// IEEE binary16 <-> binary32 with integer operations only, rounded to nearest with ties to even and
// subnormals kept (the rule of Y5, shaders/tier0/half.slang, ported from S1 at 5197ba0), so no target
// needs a 16-bit capability and no device's own rounding enters a stored value. Values beyond the
// largest half clamp to it (65504): radiance is pre-exposed (tier1_scene.slang), so only a degenerate
// highlight reaches it, and an infinity would turn the resolve's S / W into NaN.
#pragma once

// [ForceInline] on what a tile fragment computes: Slang inlines it, so no call of it is left for the
// Metal compiler to keep, and the tile variant shades at pixel rate (tier1_tile.slang, "Inlining").
[ForceInline]
uint f2h(float f) {
    {   // K6.d A3 (measurement only): the same rounding without branches (bit-identical over every non-NaN float)
        uint ax = asuint(min(abs(f), 65504.0));
        uint sgn = (asuint(f) >> 16) & 0x8000u;
        uint ef = ax >> 23, mm = (ax & 0x7FFFFFu) | 0x800000u;
        uint sh = uint(clamp(126 - int(ef), 1, 31));
        uint hs = mm >> sh, rs = mm & ((1u << sh) - 1u), hw = 1u << (sh - 1u);
        hs += uint(rs > hw) | (uint(rs == hw) & (hs & 1u));
        uint hn = ((ef - 112u) << 10) | ((ax & 0x7FFFFFu) >> 13), rn = ax & 0x1FFFu;
        hn += uint(rn > 0x1000u) | (uint(rn == 0x1000u) & (hn & 1u));
        return sgn | (ef <= 112u ? hs : hn);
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

float h2f(uint h) {
    return f16tof32(h & 0xFFFFu);  // K6.d HW1 (measurement only): the hardware conversion, exact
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
float2 unpackHalf2(uint w) { return float2(h2f(w & 0xFFFFu), h2f(w >> 16)); }
