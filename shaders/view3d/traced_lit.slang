// Places that a lamp shines on, for the paths of a picture to look at (traced.slang): most of a room's light comes from where its lamps
// fall first, on some patches of floor or on the inside of a shade, and few ways taken by chance end there.
//
// Before the paths of a node, rays go out from the lamps, and what they meet first is a list of places in no order. From each thing that a path
// meets it looks at a few of them in a row, takes one by what it would send, and asks whether it is seen. A path's own way may end on such
// a place too: each counts by how surely it finds it.
// Where the rays go is learned as well: a lamp's light is cut in beams, squares across its way that are wider further from the
// eye, and a beam gets rays by what the paths before found where it falls. One that no path has met gets none, and what falls in
// it is found by the paths' ways alone. So neither a roof nor the fields about a house take rays from its rooms.
#pragma once
static const uint kBeams = 1u << 15, kLit = 1u << 19;
static const float kBeamUnit = 256.0, kBeamMost = 16.0;
struct Beams {             // each at the place in the table that its name is scattered to; of two on one place the higher name has it
    uint light[kBeams], name[kBeams];
};
struct LitPlace {               // a place that a ray found, as much of it as says whether to look at it
    float3 at;
    uint normal;           // its triangle's, on the lamp's side: 16 bits each of an octahedron
    float over;            // 1 over how thickly rays lie there, to the unit of area across them
    uint look;             // how bright its matte colour is, what it mirrors of light from straight ahead, and how wide: 8, 8 and 16 bits
    uint from;             // the way to where on the lamp's disc the ray began, as `normal`
    uint smooth;           // the normal that it is shaded by
};
struct LitHit {            // and all of it
    float4 placed[3];      // by rows
    uint draw, triangle;
    float2 corner;
    uint instance, pad[3];
};
struct Beam {
    uint name;             // 0: none
    float side;
};
uint placeOf(uint name) { return scatterBits(name) & (kBeams - 1u); }
Beam beamOf(float2 across) {
    static const float kLeast = 1.0;
    const float2 to = abs(across);
    const float wide = floor(log2(max(max(to.x, to.y), kLeast)));
    Beam o;
    o.side = exp2(wide - 5.0);
    const int2 at = int2(floor(across / o.side)) + 128;
    o.name = uint(at.x) | uint(at.y) << 8u | uint(int(wide) + 64) << 16u | 1u << 24u;
    return o;
}
float2 inBeam(uint name, float2 of) { return (float2(float(name & 255u), float(name >> 8u & 255u)) - 128.0 + of) * exp2(float(int(name >> 16u & 255u) - 64) - 5.0); }
uint packedNormal(float3 n) {
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    const float2 e = n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * select(n.xy >= 0.0, 1.0, -1.0);
    const uint2 u = uint2(saturate(e * .5 + .5) * 65535.0 + .5);
    return u.x | u.y << 16u;
}
float3 normalIn(uint word) {
    const float2 e = float2(float(word & 0xffffu), float(word >> 16u)) / 65535.0 * 2.0 - 1.0;
    float3 n = float3(e, 1.0 - abs(e.x) - abs(e.y));
    if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * select(n.xy >= 0.0, 1.0, -1.0);
    return normalize(n);
}
