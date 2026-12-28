// An overlay's record at a pixel (cpp/render/regions/.../composite.h): `pixels` row after row under motion.overlay.v1,
// where `tiles` is null, and under motion.overlay.v2 what the pixel's tile says.
#pragma once
static const uint OVERLAY_TILE = 16u, OVERLAY_STORED = 0xffffffffu, OVERLAY_OPAQUE = 0xfffffffeu;
static const uint OVERLAY_WHOLE = 0x3C003C00u;  // two alphas of one

// Of motion.overlay.v2: what the pixel's tile says.
uint4 overlayTile(uint4* tiles, uint2 xy, uint width) {
    const uint2 tile = xy / OVERLAY_TILE;
    return tiles[tile.y * ((width + OVERLAY_TILE - 1u) / OVERLAY_TILE) + tile.x];
}

// One exit: the read is inlined for every texel that a kernel composes, and an early return becomes a loop in each.
uint4 overlayRecord(uint4* pixels, uint4* tiles, uint2 xy, uint width) {
    uint4 record = uint4(0u);
    uint at = xy.y * width + xy.x;
    bool stored = true, opaque = false;
    uint odd = 0u;
    if (tiles != nullptr) {
        const uint2 inside = xy % OVERLAY_TILE;
        record = overlayTile(tiles, xy, width);
        stored = record.x >= OVERLAY_OPAQUE;
        opaque = record.x == OVERLAY_OPAQUE;
        at = inside.y * OVERLAY_TILE + inside.x;
        odd = at & 1u;
        at = record.y + (opaque ? at >> 1 : at);
    }
#ifdef TRIAL_NO_READ  // a trial's bound: what stands in the pixel's place differs from texel to texel, so that no composing is shared
    if (stored) record = uint4(0x34003400u ^ (at & 0x00FF00FFu), 0x38003400u ^ (at & 0xFFu), 0x38003800u, 0x38003800u);
#else
    if (stored) record = pixels[at];
#endif
    if (opaque) record = uint4(odd != 0u ? record.zw : record.xy, OVERLAY_WHOLE, OVERLAY_WHOLE);
    return record;
}
