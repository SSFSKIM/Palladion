// What every kernel of the study shares: a scene of strands, solids, lamps and a sky.
#pragma once
#include "../../shaders/light/strand.slang"
static const float PI = 3.14159265358979;
struct Lamp { float3 at; uint kind; float3 x; float size; float3 y; uint casts; float3 light; float pad; };
struct Args {
    float3 eye; float tan_;
    float3 right; uint width;
    float3 up; uint height;
    float3 ahead; uint lamps;
    float3 overhead; uint points;     // of a strand
    float3 horizon; uint strands;
    float3 ground; uint seed;
    float3 skin; uint samples;
    float roughness, tilt, specular, exposure;
    uint most, part, rows, row;       // most: bounces
    float scale, spare0, spare1; uint lampPlaces;
};
ConstantBuffer<Args> g;
StructuredBuffer<float4> gP;          // points of all strands, w the radius
StructuredBuffer<float4> gRoot, gTip; // colours
StructuredBuffer<Lamp> gLamps;
StructuredBuffer<float3> gV;
StructuredBuffer<uint3> gF;
RaytracingAccelerationStructure gScene;  // instance 0: the solids' triangles, 1: the strands' pieces

struct Random {
    uint a;
    [mutating] uint word() { a = a * 747796405u + 2891336453u; const uint w = (a >> ((a >> 28) + 4u) ^ a) * 277803737u; return w >> 22 ^ w; }
    [mutating] float one() { return (float(word() >> 8) + .5) * (1.0 / 16777216.0); }
    [mutating] float2 two() { const float x = one(); return float2(x, one()); }
    [mutating] float3 three() { const float x = one(), y = one(); return float3(x, y, one()); }
};
Random randomOf(uint a, uint b, uint c) {
    uint x = a * 0x9E3779B1u ^ (b * 0x85EBCA77u + 0x9E3779B9u) ^ c * 0xC2B2AE3Du;
    x ^= x >> 15, x *= 0x2C1B3C6Du, x ^= x >> 12, x *= 0x297A2D39u, x ^= x >> 15;
    Random r = { x };
    return r;
}
float3 skyAt(float3 way) { return way.z < 0.0 ? g.ground : lerp(g.horizon, g.overhead, way.z); }
float3x3 axesOf(float3 n) {
    const float s = n.z >= 0.0 ? 1.0 : -1.0, a = -1.0 / (s + n.z), b = n.x * n.y * a;
    return float3x3(float3(1.0 + s * n.x * n.x * a, s * b, -s * n.x), float3(b, s + n.y * n.y * a, -n.y), n);
}
float3 colourAt(uint strand, float along) { return lerp(gRoot[strand].rgb, gTip[strand].rgb, along); }
// Two ways across a strand, right-handed with it: e towards `v`, n so that (t, y, z) turns as the light page's frame.
void across(float3 t, float3 v, out float3 e, out float3 b) {
    e = v - t * dot(v, t);
    const float s = dot(e, e);
    e = s > 1e-12 ? e * rsqrt(s) : axesOf(t)[0];
    b = cross(t, e);  // from e by a quarter of a turn about t
}
