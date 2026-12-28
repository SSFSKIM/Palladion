// What a cell of glowing pieces is while it is summed, and as a place reads it (cpp/render/glow abi.h).
#pragma once
#include "../tier1/half16.slang"
struct Piece {
    float corner[9];
    float light[3];
};
struct Lit {       // 96 bytes; what is small against the cell's size is kept so, in 16-bit floats
    float mid[3], size;
    float light[3];
    uint spread[3];   // xx yy zz xy xz yz, over size squared
    uint normals[3];
    uint normal[2];   // and in the last half how much sqrt(d normals d) counts
    uint area;        // over size squared
    uint box[3];      // half of its sides, and its middle less `mid`, over size
    uint from, many;
    uint map, to;
    uint name;
};
struct Walk {
    float mid[3], size, weight;
    uint box[3], from, many;
};
float grey(float3 c) { return dot(c, float3(.34, .46, .20)); }
float3 corner(Piece p, uint k) { return float3(p.corner[3 * k], p.corner[3 * k + 1], p.corner[3 * k + 2]); }
float3 light(Piece p) { return float3(p.light[0], p.light[1], p.light[2]); }
float3 facing(Piece p) { return cross(corner(p, 1) - corner(p, 0), corner(p, 2) - corner(p, 0)); }  // twice its area long
uint halves(float a, float b) { return f2h(a) | f2h(b) << 16; }
float2 wholes(uint x) { return unpackHalf2(x); }

// What stands nearer to a cell than so many of its sides, of its own body, is in what the cell sends by direction; what stands further off is found by the
// rays that ask for the cell, and throws a shadow as sharp as it is. (Of other bodies, half a side.)
static const float kClose = 4;
static const uint kWays = 8, kDirections = 64;
float2 octaOf(float3 d) { d /= abs(d.x) + abs(d.y) + abs(d.z); if (d.z < 0) d.xy = (1 - abs(d.yx)) * select(d.xy < 0, float2(-1), float2(1)); return d.xy * .5 + .5; }
float3 octa(float2 u) { u = 2 * u - 1; float3 o = float3(u, 1 - abs(u.x) - abs(u.y)); if (o.z < 0) o.xy = (1 - abs(o.yx)) * select(o.xy < 0, float2(-1), float2(1)); return normalize(o); }
uint hashOf(uint a) { a ^= a >> 16; a *= 0x7feb352du; a ^= a >> 15; a *= 0x846ca68bu; a ^= a >> 16; return a; }
float radical(uint i) { return float(reversebits(i)) * (1.0 / 4294967296.0); }
