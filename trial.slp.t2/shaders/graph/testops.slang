// What N3's test kernels share (not a kernel module: imported by those under shaders/graph). The CPU twins of the
// integer functions are in cpp/graph/check/kinds.h (`mix`, `unit`); a change here changes them.
module testops;

// ---- Integers ---------------------------------------------------------------------------------------------------

public uint gMix(uint a, uint b, uint c, uint d) {
    uint x = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + d * 0xC2B2AE3Du);
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

// A 24-bit fraction of a hash, as a float in [0, 1): exact (a 24-bit integer times 2^-24).
public float gUnit(uint h) { return float(h >> 8) * (1.0 / 16777216.0); }

// ---- The pointwise operations of the fusion arm (contraction would change each: a product feeds a sum) -----------

// a * b + c
public float4 opMad(float4 a, float4 p0, float4 p1) { return a * p0 + p1; }
// c + (1 - a) * b, the shape of the composite's `over`
public float4 opOver(float4 a, float4 p0, float4 p1) { return p1 + (1.0 - a) * p0; }
// an interpolation from a toward p0 by p1
public float4 opLerp(float4 a, float4 p0, float4 p1) { return a + (p0 - a) * p1; }
