// Where a copy (copies.slang) stands at other steps of the shutter than the one that a view shows, for a kernel that has a
// surface's triangle and the product of engine.copies.
#pragma once
struct CopiedPlaces {  // view3d::Copies::seen_at; `chunks`, `now` and `then` are words from the start of the product
    uint first, bits;  // the scene's own chunks, which come before the copies'; and how many bits number a chunk's triangles
    uint chunks, now;  // the places at the view's own step
    uint then[8];      // and at the others; with `between` the first three are at a quarter, a half and three quarters of the shutter
    float originHigh[3], originLow[3];  // of the space that the kernel's points are in
    uint between, pad;
};
struct CopiedPlace { float turn[9], high[3], low[3]; uint word; };  // copies.slang's Place
static const uint kCopyMoves = 2u;  // of `word`: its places are not all the same

// Which copy a triangle past the scene's own is of; and where that one is.
uint copyOf(uint* product, CopiedPlaces* c, uint triangle) { return product[c->chunks + 7u * (((triangle - 1u) >> c->bits) - c->first) + 1u]; }
CopiedPlace* copyAt(uint* product, uint places, uint copy) { return (CopiedPlace*)(product + places) + copy; }

// A copy's axes, and where it stands from the points' space's origin.
struct CopyStand { float turn[9]; float3 at; };
CopyStand standAt(uint* product, CopiedPlaces* c, uint places, uint copy) {
    CopiedPlace* p = copyAt(product, places, copy);
    CopyStand o;
    [ForceUnroll] for (uint k = 0; k < 9; ++k) o.turn[k] = p->turn[k];
    [ForceUnroll] for (uint r = 0; r < 3; ++r) o.at[r] = (p->high[r] - c->originHigh[r]) + (p->low[r] - c->originLow[r]);
    return o;
}
// At the k-th of `then`, or with `between` at the moment k: by the parabola through the three, as rays meet it there (rays.h's share_between).
CopyStand standThen(uint* product, CopiedPlaces* c, uint k, uint copy) {
    if (c->between == 0u) return standAt(product, c, c->then[k], copy);
    const float x = 0.5 * float(k) - 1.75;
    const float share[3] = {0.5 * x * (x - 1.0), 1.0 - x * x, 0.5 * x * (x + 1.0)};
    CopyStand o;
    [ForceUnroll] for (uint i = 0; i < 9; ++i) o.turn[i] = 0.0;
    o.at = float3(0.0);
    [ForceUnroll] for (uint j = 0; j < 3; ++j) {
        const CopyStand s = standAt(product, c, c->then[j], copy);
        [ForceUnroll] for (uint i = 0; i < 9; ++i) o.turn[i] += share[j] * s.turn[i];
        o.at += share[j] * s.at;
    }
    return o;
}
// Three rows that take a point of the copy from where it is by `now` to where it is by standThen's `k`. False where there is no way
// back from the first, or it is not there by the second.
bool copyCarried(uint* product, CopiedPlaces* c, uint copy, uint k, out float4 rows[3]) {
    const CopyStand a = standAt(product, c, c->now, copy), b = standThen(product, c, k, copy);
    const float3 x = float3(a.turn[0], a.turn[1], a.turn[2]), y = float3(a.turn[3], a.turn[4], a.turn[5]), z = float3(a.turn[6], a.turn[7], a.turn[8]);
    const float3 u = cross(y, z), v = cross(z, x), w = cross(x, y);
    const float volume = dot(x, u);
    rows = {};
    float most = 0.0;
    [ForceUnroll] for (uint r = 0; r < 3; ++r) most = max(most, max(abs(b.turn[r]), max(abs(b.turn[3 + r]), abs(b.turn[6 + r]))));
    if (volume == 0.0 || most == 0.0) return false;
    [ForceUnroll] for (uint r = 0; r < 3; ++r) {
        const float3 row = (u * b.turn[r] + v * b.turn[3 + r] + w * b.turn[6 + r]) / volume;
        rows[r] = float4(row, b.at[r] - dot(row, a.at));
    }
    return true;
}
