// What a body of strands is on the GPU (cpp's strands.h): what engine.strands.body finds of it once, in its own space, and
// engine.strands reads for each frame. docs/doperpowers/ledgers/2026-12-27-3d-picture-study-fine-things.md says why it is so.
#pragma once
#include "../light/strand.slang"
#include "../tier1/half16.slang"

// ---- volumes, as pictures ---------------------------------------------------------------------------------------------
// The body's cells: so many along each side, the box round the strands in its middle with three empty cells at least on each side of the longest. Where the box is
// flat or thin the cells are, too (BodyHead::per): a meadow has them as wide as it needs and as low as its blades ask. A volume lies in a picture slice beside slice, kSlices in a row, so that the picture's filter mixes two of the
// three ways; volumes of one picture lie below each other. Of what strands there are and which way they lie, coarser cells lie below
// the finest: level 1 and 2, half as many and a quarter along each side.
static const uint kGrid = 88u, kSlices = 11u;
static const uint2 kVolume = uint2(kGrid * kSlices, kGrid * (kGrid / kSlices));                       // px, of one volume of one level
static const uint kLevels = 3u, kVolumeWithLevels = kVolume.y + kVolume.y / 4u + kVolume.y / 16u;     // px, how high it is with all its levels
// Strands that lie over more places than these all together, tiles of the picture or bins of their cube, are no thin things. They are counted 16 at a time, and once
// there are so many no more are gone through: the frame is refused (the judges in cpp's body.cpp and tiles.cpp), rather than have the device busy for seconds.
static const uint kMostWide = 1u << 26;
uint sideOf(uint level) { return kGrid >> level; }
// Where a cell's texel is; `volume`: which of the picture's; `levels`: they have levels.
uint2 texelOf(uint3 cell, uint volume, uint level = 0u, bool levels = false) {
    const uint side = sideOf(level), top = level == 0u ? 0u : level == 1u ? kVolume.y : kVolume.y + kVolume.y / 4u;
    return uint2(cell.z % kSlices, cell.z / kSlices) * side + cell.xy + uint2(0u, volume * (levels ? kVolumeWithLevels : kVolume.y) + top);
}
// Between cells; `at`: in cells of the level, 0 to side. Beyond the cube it is what the outermost cells have, which is nothing.
float4 volumeAt(DescriptorHandle<Texture2D<float4>> t, DescriptorHandle<SamplerState> s, float2 perTexel, float3 at, uint volume, uint level = 0u, bool levels = false) {
    const float side = float(sideOf(level));
    at = clamp(at, 0.5, side - 0.5);
    const float z = at.z - 0.5, low = min(floor(z), side - 2.0);
    const uint k = uint(low);
    const float2 a = float2(texelOf(uint3(0u, 0u, k), volume, level, levels)) + at.xy, b = float2(texelOf(uint3(0u, 0u, k + 1u), volume, level, levels)) + at.xy;
    return lerp(t.SampleLevel(s, a * perTexel, 0.0), t.SampleLevel(s, b * perTexel, 0.0), z - low);
}

// ---- engine.strands.body's product ------------------------------------------------------------------------------------
struct BodyHead {
    float3 from; float cell;        // the cells' lowest corner, and the side of a cell along the box's longest, in the space of the strands' rows
    uint active, room;              // how many cells have something in them or beside them, and how many there is room for
    uint strands, each;             // how many strands, and points of each
    uint3 groups;                   // of 64 active cells: an indirect dispatch's
    float width;                    // the mean of the strands' widths over their points, in the same space
    float3 least; uint pad1;        // the box outside which there is nothing, in cells from the corner
    float3 most; uint pad2;
    float3 per; uint pad3;          // how many cells go to such a side along x, y and z, 1 at least
};
// `cells`: the volumes of its picture, with levels, all but the way of what is solid times how much there is. How much: what share of a line of sight's section
// strands lying across it cover, to the length `cell`.
static const uint CELLS_ALONG = 0u;     // by their ways: xx, yy, zz; and what is solid: the light that comes through a cell's length of it is e^-w
static const uint CELLS_ACROSS = 1u;    // xy, xz, yz
static const uint CELLS_COLOR = 2u;     // the strands' colour
static const uint CELLS_TIPS = 3u;      // the way to their tips
static const uint CELLS_FACES = 4u;     // the way out of what is solid
static const uint CELLS_SKIN = 5u;      // and its colour
static const uint kCellVolumes = 6u;
// `list`: the active cells, x | y << 8 | z << 16.
// `near`, of each point of the strands: what lets light from a way d through within two cells is e^-e^(w - xyz . d). By the strands
// themselves, and as the cells have it; and along which of the 64 ways of wayOf(k, 64) it is open.
struct PointNear { uint lets, cells; uint2 open; };
static const float kNear = 2.0;         // cells, along any way
float4 unpackNear(uint x) { return float4(int4(int(x << 24), int(x << 16), int(x << 8), int(x)) >> 24) * (8.0 / 127.0); }
uint packNear(float4 v) { const int4 i = int4(round(clamp(v * (127.0 / 8.0), -127.0, 127.0))); return uint(i.x & 255) | uint(i.y & 255) << 8 | uint(i.z & 255) << 16 | uint(i.w & 255) << 24; }
float nearLets(float4 near, float3 d) { return exp(-exp(near.w - dot(near.xyz, d))); }
// `answers`, of each active cell and each of kWays ways that light may come from, wayOf(k, kWays): what a light of 1 from there makes of it. The amount that
// has come round, once and more, as a half and two bytes of its colour (red and blue to the most of the three); the mean of its ways, 3 bytes, and of the
// square of their part along the strands, one; what of the light itself arrives there, and what of it from beyond kNear, and the colour's green, a byte each.
static const uint kWays = 48u;
struct Answer { uint a, b, c; };
struct Told { float3 much; float4 way; float2 own; };
uint inBytes(float4 x) { const uint4 v = uint4(round(saturate(x) * 255.0)); return v.x | v.y << 8 | v.z << 16 | v.w << 24; }
float4 ofBytes(uint x) { return float4(x & 255u, x >> 8 & 255u, x >> 16 & 255u, x >> 24) * (1.0 / 255.0); }
Answer answerOf(float3 much, float4 way, float2 own) {
    const float most = max(much.x, max(much.y, much.z)), by = 1.0 / max(most, 1e-9);
    const Answer o = { f2h(most) | uint(round(255.0 * much.x * by)) << 16 | uint(round(255.0 * much.z * by)) << 24, inBytes(float4(way.xyz * 0.5 + 0.5, way.w)), inBytes(float4(own, much.y * by, 0.0)) };
    return o;
}
Told toldOf(Answer x) {
    const float4 b = ofBytes(x.b), c = ofBytes(x.c);
    const float most = h2f(x.a);
    const Told o = { most * float3(float(x.a >> 16 & 255u) / 255.0, c.z, float(x.a >> 24) / 255.0), float4(b.xyz * 2.0 - 1.0, b.w), c.xy };
    return o;
}
// `look`: tables of the look alone (look.slang), LookCell by the spread, the eye's cosine and the turn, then LookRow by the eye's cosine, then LookSides by that
// cosine and the turn.
static const uint kCos = 33u, kTurns = 129u, kSmooth = 5u;
static const float kSpread = 0.15;      // how much farther the turns are spread at each
struct LookCell { float w0, w1, w2, m1, m2; };
struct LookSides { uint a, b, c; };     // of parts 0 to 2, whereabouts over the width they come from: the means of h and of (3 h h - 1) / 2, as halves
struct LookRow { float of[17]; };       // body.slang's Turns, one after another
static const uint kLookCells = kSmooth * kCos * kTurns, kLookBytes = kLookCells * 20u + kCos * 68u + kCos * kTurns * 12u;

// So many ways evenly round a place.
float3 wayOf(uint k, uint n) {
    const float z = 1.0 - (2.0 * float(k) + 1.0) / float(n), a = 2.399963230 * float(k), s = sqrt(max(1.0 - z * z, 0.0));
    return float3(s * cos(a), s * sin(a), z);
}
