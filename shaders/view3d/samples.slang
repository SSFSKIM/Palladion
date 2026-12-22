// The resolve of an opaque view with four threads a pixel, one a sample, eight pixels to a group: Apple's, where
// pixels.slang's one thread a pixel has not been timed.
groupshared uint groupWords[8 * kPixelWords];
#include "resolve_store.slang"

void resolveGroup(uint2 gid, uint lane, uint width) {
    uint s = lane & 3u, localPixel = lane >> 2;
    int2 p = int2(gid.x * 8 + localPixel, gid.y);
    // One owner per pixel even if subgroups are partial. Every thread reaches the barrier, including padding.
    const bool ours = uint(p.x) < width;
    uint front = kNoDraw;
    if (ours) front = finishSample(localPixel * kPixelWords, p, s, emptyAcc(), 0);
    GroupMemoryBarrierWithGroupSync();
    if (ours && s == 0) finishPixel(localPixel * kPixelWords, p, front);
}

[shader("compute")]
[numthreads(32, 1, 1)]
void csResolve(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    // The dispatch covers only what is needed of the view: its origin is packed as abi.h says.
    resolveGroup(gid.xy + uint2(gRes.firstRow >> 16, gRes.firstRow & 0xffffu), lane, gRes.width & 0xffffu);
}

// Only the tiles listed after the step's record (view.cpp's listed_tiles), a tile's eight rows in eight groups and
// kTilesPerRow tiles to a row of groups. firstRow is the first one's place in the list; width is the chunk's first row
// and, in the high half, its end.
[shader("compute")]
[numthreads(32, 1, 1)]
void csTiles(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint width = gScene.step[0].size.x, across = (width + 7) / 8;
    const uint tile = ((uint*)(gRes.step + 1))[gRes.firstRow + kTilesPerRow * gid.y + gid.x / 8];
    const uint2 group = uint2(tile % across, tile / across * 8 + gid.x % 8);
    const bool ours = group.y >= (gRes.width & 0xffffu) && group.y < gRes.width >> 16;
    resolveGroup(group, lane, ours ? width : 0);
}

// Same chunk and cost, one dispatch. Only small group limits need
// another iteration; keep the group-word reuse barrier off the hot path.
[shader("compute")]
[numthreads(32, 1, 1)]
void csLimited(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    uint width = gScene.step[0].size.x;
    uint stride = gScene.step[0].size.z;
    for (uint y = gid.y + gRes.firstRow; y < gRes.width; y += stride)
        for (uint x = gid.x; x < (width + 7) / 8; x += stride) {
            resolveGroup(uint2(x, y), lane, width);
            GroupMemoryBarrierWithGroupSync();
        }
}
