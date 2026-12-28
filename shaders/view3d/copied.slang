// Where a copy (copies.slang) stands at other steps of the shutter than the one that a view shows, for a kernel that has a
// surface's triangle and the product of engine.copies.
#pragma once
#include "between.slang"
struct CopiedPlaces {  // view3d::Copies::seen_at; `chunks`, `now` and `then` are words from the start of the product
    uint first, bits;  // the scene's own chunks, which come before the copies'; and how many bits number a chunk's triangles
    uint chunks, now;  // the places at the view's own step
    uint then[8];      // and at the others
    float originHigh[3], originLow[3];  // of the space that the kernel's points are in
    uint between;  // 1: `then` are the moments of a shutter of two steps, each the nearer of those, and a copy goes between the two
    uint pad;
};
struct CopiedPlace { float turn[9], high[3], low[3]; uint word; };  // copies.slang's Place
static const uint kCopyMoves = 2u;  // of `word`: its places are not all the same
static const uint kCopyBends = 4u;  // and its shape is not: no place says where a point of it goes

// Which copy a triangle past the scene's own is of; and where that one is.
uint copyOf(uint* product, CopiedPlaces* c, uint triangle) { return product[c->chunks + 8u * (((triangle - 1u) >> c->bits) - c->first) + 1u]; }
CopiedPlace* copyAt(uint* product, uint places, uint copy) { return (CopiedPlace*)(product + places) + copy; }

// Where it is from the origin of the space that the kernel's points are in.
Stand standOf(CopiedPlaces* c, CopiedPlace p) {
    const float3 high = float3(c->originHigh[0], c->originHigh[1], c->originHigh[2]), low = float3(c->originLow[0], c->originLow[1], c->originLow[2]);
    Stand o;
    o.x = float3(p.turn[0], p.turn[1], p.turn[2]), o.y = float3(p.turn[3], p.turn[4], p.turn[5]), o.z = float3(p.turn[6], p.turn[7], p.turn[8]);
    o.at = (float3(p.high[0], p.high[1], p.high[2]) - high) + (float3(p.low[0], p.low[1], p.low[2]) - low);
    return o;
}
bool isThere(Stand p) { return any(p.x != 0.0) || any(p.y != 0.0) || any(p.z != 0.0); }

// Three rows that take a point of the copy from where it is by `now` to where it is by `then[k]`. False where there is no way
// back from the first, or it is not there by the second.
bool copyCarried(uint* product, CopiedPlaces* c, uint copy, uint k, out float4 rows[3]) {
    const Stand a = standOf(c, *copyAt(product, c->now, copy));
    Stand b = standOf(c, *copyAt(product, c->then[k], copy));
    const float3 u = cross(a.y, a.z), v = cross(a.z, a.x), w = cross(a.x, a.y);
    const float volume = dot(a.x, u);
    rows = {};
    if (volume == 0.0 || !isThere(b)) return false;
    if (c->between != 0u) {  // of eight moments, the 2k + 1st sixteenth: the steps are the 4th and the 12th, and the last moments mirror the first
        const Stand other = standOf(c, *copyAt(product, c->then[7u - k], copy));
        const float s = (2.0 * float(k) - 3.0) / 8.0;
        if (isThere(other)) {
            if (k < 4u) b = standBetween(b, other, s);
            else b = standBetween(other, b, s);
        }
    }
    [ForceUnroll] for (uint r = 0; r < 3; ++r) {
        const float3 row = (u * b.x[r] + v * b.y[r] + w * b.z[r]) / volume;
        rows[r] = float4(row, b.at[r] - dot(row, a.at));
    }
    return true;
}
