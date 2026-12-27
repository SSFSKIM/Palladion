// Numbers from 0 to 1 for a sum over samples that lie evenly however many of them there are: Sobol's first two dimensions, scrambled
// in Owen's way by a seed, and for each further pair of numbers a sample needs the same points in another order (Burley,
// "Practical Hash-based Owen Scrambling", 2020; the constants of the permutation are Vegdahl's). A sum over the first n samples
// is right in the mean for every n, and nearer to it than one over n at random; every 2^k samples that follow one another from
// a multiple of 2^k on lie evenly by themselves.
#pragma once

uint scatterBits(uint x) {
    x ^= x >> 16, x *= 0x7feb352du, x ^= x >> 15, x *= 0x846ca68bu;
    return x ^ x >> 16;
}
uint seedOf(uint a, uint b) { return scatterBits(a ^ (scatterBits(b + 0x9e3779b9u) + 0x9e3779b9u + (a << 6) + (a >> 2))); }
// A permutation in which each bit hangs on those above it alone: of numbers whose first bits are their highest.
uint owenScrambled(uint x, uint seed) {
    x = reversebits(x);
    x ^= x * 0x3d20adeau, x += seed, x *= (seed >> 16) | 1u, x ^= x * 0x05526c56u, x ^= x * 0x53a22864u;
    return reversebits(x);
}
uint2 sobolPair(uint i) {
    uint y = i;  // Pascal's triangle by its evenness, applied to the bits
    y ^= y >> 1 & 0x55555555u, y ^= y >> 2 & 0x33333333u, y ^= y >> 4 & 0x0f0f0f0fu, y ^= y >> 8 & 0x00ff00ffu, y ^= y >> 16;
    return uint2(reversebits(i), reversebits(y));
}
float unitOf(uint x) { return float(x >> 8) * (1.0 / 16777216.0); }

// The numbers of sample `index` of one row of samples, by pairs.
struct EvenNumbers {
    uint index, seed;
    float2 pair(uint k) {
        const uint of = seedOf(seed, k);
        const uint2 p = sobolPair(owenScrambled(index, of));
        return float2(unitOf(owenScrambled(p.x, seedOf(of, 1u))), unitOf(owenScrambled(p.y, seedOf(of, 2u))));
    }
};
