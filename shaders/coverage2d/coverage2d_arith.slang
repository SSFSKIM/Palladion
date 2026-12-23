// N5: the function's integer arithmetic on the GPU, the same bits as the
// CPU's (cpp/render/tier0/include/palladion/render/tier0/fixed.h and
// coverage2d's oracle). Colours are premultiplied, in units of 2^-24, at most
// 2^24. Compiled without contraction.
#pragma once

static const uint kOne = 1u << 24;

// a b / 2^24, rounded half up, for a, b <= 2^24. From 12-bit halves: no
// partial passes 2^26, so 32-bit products are enough.
uint mulFixed(uint a, uint b) {
    const uint ah = a >> 12, al = a & 0xFFFu, bh = b >> 12, bl = b & 0xFFFu;
    const uint low = al * bl + (1u << 23), mid = ah * bl + al * bh;
    return ah * bh + ((mid + (low >> 12)) >> 12);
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
uint4 packY5(uint4 c, float4 keep) {
    return uint4(halfOfFixed(c.x) | (halfOfFixed(c.y) << 16), halfOfFixed(c.z) | (halfOfFixed(c.w) << 16),
                 halfOfUnit(1.0f - keep.x) | (halfOfUnit(1.0f - keep.y) << 16),
                 halfOfUnit(1.0f - keep.z) | (halfOfUnit(1.0f - keep.w) << 16));
}

// A complex pixel: 64 samples in at most six fragments. Loops over the
// fragments are unrolled and a chosen one is written through a compare, so
// they stay in registers.
static const uint kFragments = 6u;
struct Fragments {
    uint2 mask[kFragments];
    uint4 color[kFragments];

    [mutating] void reset() {
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) {
            mask[f] = uint2(0u, 0u);
            color[f] = uint4(0u, 0u, 0u, 0u);
        }
        mask[0] = uint2(0xFFFFFFFFu, 0xFFFFFFFFu);
    }

    [mutating] void opaque(uint2 m, uint4 c) {
        int same = -1, free = -1;
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) {
            mask[f] &= ~m;
            const bool used = any2(mask[f]);
            if (used && same < 0 && all(color[f] == c)) same = int(f);
            if (!used && free < 0) free = int(f);
        }
        const bool fresh = same < 0;
        int g = fresh ? free : same;
        if (g < 0) {
            uint best = 0xFFFFFFFFu;
            [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) {
                const uint d = distanceFixed(color[f], c);
                if (d < best) {
                    best = d;
                    g = int(f);
                }
            }
            const uint n = bitsOf(m);
            [ForceUnroll] for (uint f = 0u; f < kFragments; ++f)
                if (int(f) == g) {
                    color[f] = meanFixed(color[f], bitsOf(mask[f]), c, n);
                    mask[f] |= m;
                }
            return;
        }
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f)
            if (int(f) == g) {
                if (fresh) color[f] = c;
                mask[f] |= m;
            }
    }

    [mutating] void translucent(uint2 m, uint4 c) {
        uint taken = 0u;
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f)
            if (any2(mask[f])) taken |= 1u << f;
        const uint before = taken;
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) {
            const uint2 inside = mask[f] & m, outside = mask[f] & ~m;
            if (((before >> f) & 1u) == 0u || !any2(inside)) continue;
            const uint4 blended = over(color[f], c);
            if (!any2(outside)) {
                color[f] = blended;
                continue;
            }
            const uint spare = ~taken & ((1u << kFragments) - 1u);
            if (spare != 0u) {
                const uint g = firstbitlow(spare);
                taken |= 1u << g;
                [ForceUnroll] for (uint k = 0u; k < kFragments; ++k)
                    if (k == g) {
                        mask[k] = inside;
                        color[k] = blended;
                    }
                mask[f] = outside;
            } else {
                color[f] = meanFixed(color[f], bitsOf(outside), blended, bitsOf(inside));
            }
        }
    }

    [mutating] void apply(uint2 m, uint4 c) {
        if (!any2(m)) return;
        if (c.w == kOne) opaque(m, c);
        else translucent(m, c);
    }

    // Every sample.
    [mutating] void applyAll(uint4 c) {
        if (c.w == kOne) {
            [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) mask[f] = uint2(0u, 0u);
            mask[0] = uint2(0xFFFFFFFFu, 0xFFFFFFFFu);
            color[0] = c;
            return;
        }
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) color[f] = over(color[f], c);
    }

    uint4 mean() {
        uint4 sum = uint4(0u, 0u, 0u, 0u);
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) sum += bitsOf(mask[f]) * color[f];
        return (sum + 32u) >> 6;
    }
};
