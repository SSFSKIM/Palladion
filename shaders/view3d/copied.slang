// Where a copy (copies.slang) stands at other steps of the shutter than the one that a view shows, for a kernel that has a
// surface's triangle and the product of engine.copies.
#pragma once
struct CopiedPlaces {  // view3d::Copies::seen_at; `chunks`, `now` and `then` are words from the start of the product
    uint first, bits;  // the scene's own chunks, which come before the copies'; and how many bits number a chunk's triangles
    uint chunks, now;  // the places at the view's own step
    uint then[8];      // and at the others
    float originHigh[3], originLow[3];  // of the space that the kernel's points are in
    uint pad0, pad1;
};
struct CopiedPlace { float turn[9], high[3], low[3]; uint word; };  // copies.slang's Place
static const uint kCopyMoves = 2u;  // of `word`: its places are not all the same
static const uint kCopyBends = 4u;  // and its shape is not: no place says where a point of it goes

// Which copy a triangle past the scene's own is of; and where that one is.
uint copyOf(uint* product, CopiedPlaces* c, uint triangle) { return product[c->chunks + 8u * (((triangle - 1u) >> c->bits) - c->first) + 1u]; }
CopiedPlace* copyAt(uint* product, uint places, uint copy) { return (CopiedPlace*)(product + places) + copy; }

// Three rows that take a point of the copy from where it is by `now` to where it is by `then`. False where there is no way
// back from the first, or it is not there by the second.
bool copyCarried(uint* product, CopiedPlaces* c, uint copy, uint then, out float4 rows[3]) {
    const CopiedPlace a = *copyAt(product, c->now, copy), b = *copyAt(product, then, copy);
    const float3 x = float3(a.turn[0], a.turn[1], a.turn[2]), y = float3(a.turn[3], a.turn[4], a.turn[5]), z = float3(a.turn[6], a.turn[7], a.turn[8]);
    const float3 u = cross(y, z), v = cross(z, x), w = cross(x, y);
    const float volume = dot(x, u);
    rows = {};
    float most = 0.0;
    [ForceUnroll] for (uint r = 0; r < 3; ++r) most = max(most, max(abs(b.turn[r]), max(abs(b.turn[3 + r]), abs(b.turn[6 + r]))));
    if (volume == 0.0 || most == 0.0) return false;
    const float3 high = float3(c->originHigh[0], c->originHigh[1], c->originHigh[2]), low = float3(c->originLow[0], c->originLow[1], c->originLow[2]);
    const float3 from = (float3(a.high[0], a.high[1], a.high[2]) - high) + (float3(a.low[0], a.low[1], a.low[2]) - low);
    [ForceUnroll] for (uint r = 0; r < 3; ++r) {
        const float3 row = (u * b.turn[r] + v * b.turn[3 + r] + w * b.turn[6 + r]) / volume;
        rows[r] = float4(row, (b.high[r] - high[r]) + (b.low[r] - low[r]) - dot(row, from));
    }
    return true;
}
