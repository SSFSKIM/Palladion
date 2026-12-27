// N5: the function's integer arithmetic on the GPU, the same bits as the
// CPU's (cpp/render/tier0/include/palladion/render/tier0/fixed.h and
// coverage2d's oracle). Colours are premultiplied, in units of 2^-24, at most
// 2^24. Compiled without contraction.
#pragma once

static const uint kOne = 1u << 24;

// a b / 2^24, rounded half up, for a <= 2^30, b <= 2^24. NVIDIA multiplies to 64 bits in one operation (a fifth of the compose
// kernels' time, L4); elsewhere from 12-bit halves: no partial passes 2^31, so 32-bit products are enough.
uint mulFixed(uint a, uint b) {
    __target_switch {
    case spirv: return uint((uint64_t(a) * uint64_t(b) + (uint64_t(1) << 23)) >> 24);
    default: {
        const uint ah = a >> 12, al = a & 0xFFFu, bh = b >> 12, bl = b & 0xFFFu;
        const uint low = al * bl + (1u << 23), mid = ah * bl + al * bh;
        return ah * bh + ((mid + (low >> 12)) >> 12);
    }
    }
}
uint4 mulFixed4(uint4 a, uint b) {
    return uint4(mulFixed(a.x, b), mulFixed(a.y, b), mulFixed(a.z, b), mulFixed(a.w, b));
}
uint4 over(uint4 dst, uint4 c) { return c + mulFixed4(dst, kOne - c.w); }
// cov in 2^-16
uint4 scaled(uint4 c, uint cov) { return cov >= 65536u ? c : mulFixed4(c, cov << 8); }

uint4 meanFixed(uint4 a, uint na, uint4 b, uint nb) {
    const uint n = na + nb;
    return (a * na + b * nb + n / 2u) / n;
}
uint distanceFixed(uint4 a, uint4 b) {
    const uint4 e = (max(a, b) - min(a, b)) >> 10;
    return e.x * e.x + e.y * e.y + e.z * e.z + e.w * e.w;
}

uint bitsOf(uint2 m) { return countbits(m.x) + countbits(m.y); }
bool any2(uint2 m) { return (m.x | m.y) != 0u; }

// binary16 of v 2^-24, v <= 2^24, to nearest, ties to even. Below 2^-13 a
// half's unit is 2^-24 or finer than v's, so v is the code itself.
uint halfOfFixed(uint v) {
    if (v < 2048u) return v;
    const uint s = firstbithigh(v) - 10u;
    // The leading bit adds one to the exponent, and so does a carry.
    return (s << 10) + ((v + (1u << (s - 1u)) - 1u + ((v >> s) & 1u)) >> s);
}
// binary16 of x in [0, 1], the same rule.
uint halfOfUnit(float x) {
    const uint b = asuint(x), e = b >> 23;
    const uint s = e >= 113u ? 13u : min(126u - e, 25u);
    const uint m = (b & 0x7FFFFFu) | 0x800000u;
    const uint q = (m + (1u << (s - 1u)) - 1u + ((m >> s) & 1u)) >> s;
    return e >= 113u ? ((e - 113u) << 10) + q : q;
}

// motion.overlay.v1: halves R,G; B,A; point alphas 0,1; 2,3. `keep` is the
// product of 1 - alpha over the draws that cover each point.
uint4 packUnits(float4 c, float4 keep) {
    return uint4(halfOfUnit(c.x) | (halfOfUnit(c.y) << 16), halfOfUnit(c.z) | (halfOfUnit(c.w) << 16),
                 halfOfUnit(1.0f - keep.x) | (halfOfUnit(1.0f - keep.y) << 16),
                 halfOfUnit(1.0f - keep.z) | (halfOfUnit(1.0f - keep.w) << 16));
}
// A cell of a blurred picture instead (C_CELLS): R,G; B,A of sixteen bits, (65535 c + 2^23) / 2^24. The one in the last
// word says that these are a value, whatever the first is.
uint4 packCells(uint4 c) {
    const uint4 v = (c >> 8) + uint4((int4((c & 255u) << 16) + (1 << 23) - int4(c)) >> 24);
    return uint4(v.x | (v.y << 16), v.z | (v.w << 16), 0u, 1u);
}
uint4 packY5(uint4 c, float4 keep) {
    return uint4(halfOfFixed(c.x) | (halfOfFixed(c.y) << 16), halfOfFixed(c.z) | (halfOfFixed(c.w) << 16),
                 halfOfUnit(1.0f - keep.x) | (halfOfUnit(1.0f - keep.y) << 16),
                 halfOfUnit(1.0f - keep.z) | (halfOfUnit(1.0f - keep.w) << 16));
}
