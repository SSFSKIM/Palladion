// A package paint (design 4.12, "What generality costs"): the author's Slang type for a paint, as an interface the
// engine knows. The test paint is a two-octave value noise between two colours (a "grain" fill), with the float
// arithmetic a real paint has (interpolation, smoothstep, a weighted sum), so contraction can show.
#pragma once

interface IPaint {
    associatedtype Params;
    // The paint's colour at a pixel centre: premultiplied, sRGB-encoded, in [0, 1].
    static float4 eval(Params p, float2 pos);
}

struct GrainParams {  // 48 bytes
    float4 colorA;    // premultiplied, sRGB-encoded
    float4 colorB;
    float scale;      // the lattice's period, in pixels
    uint seed;
    uint pad0, pad1;
};

uint grainHash(uint2 q, uint seed) {
    uint h = (q.x * 0x8da6b343u) ^ (q.y * 0xd8163841u) ^ (seed * 0xcb1ab31fu);
    h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
    return h;
}
float grainLattice(int2 q, uint seed) { return float(grainHash(uint2(q), seed) >> 8) * (1.0 / 16777216.0); }
float grainNoise(float2 x, uint seed) {
    float2 i = floor(x);
    float2 f = x - i;
    float2 w = f * f * (3.0 - 2.0 * f);
    int2 q = int2(i);
    float a = grainLattice(q, seed), b = grainLattice(q + int2(1, 0), seed);
    float c = grainLattice(q + int2(0, 1), seed), d = grainLattice(q + int2(1, 1), seed);
    return lerp(lerp(a, b, w.x), lerp(c, d, w.x), w.y);
}

struct Grain : IPaint {
    typealias Params = GrainParams;
    static float4 eval(GrainParams p, float2 pos) {
        float2 x = pos / p.scale;
        float n = 0.625 * grainNoise(x, p.seed) + 0.375 * grainNoise(x * 2.03, p.seed + 1u);
        return lerp(p.colorA, p.colorB, n);
    }
};

// The paint's product (form (i)) is stored as binary16, like Y5 (gpu_resolve.h): the engine rounds with Y5's own cast
// (half.slang's f2h, round to nearest even) before the store, so an RGBA16Float store holds the value exactly whatever
// the device's own conversion rounding is, and the specialised form (ii) applies the same rounding (fusion condition 2).
float4 pglRoundHalf(float4 c) {
    return float4(h2f(f2h(c.x)), h2f(f2h(c.y)), h2f(f2h(c.z)), h2f(f2h(c.w)));
}
