// The cards of a view of engine.shutter that are read as pictures, in its transparent layer (glass_pixel.slang): a pixel
// without a list has them folded and stored here; where it has one they join it first, one node each.
#include "tier1_list.slang"
#include "glass_pixel.slang"
#include "flat_walk.slang"

[shader("compute")]
[numthreads(8, 8, 1)]
void csJoinCards(uint3 t : SV_DispatchThreadID) {
    const uint2 p = t.xy;
    if (any(p >= gRes.view)) return;
    const uint2 size = gScene.step[0].size.xy;
    const uint pixels = size.x * size.y, pixel = p.y * size.x + p.x;
    const uint links = gRes.heads[pixels + pixel];
    if (links == 0u) return;
    const uint more = flatsJoin(int2(p), pixel);
    if (more != 0u) gRes.heads[pixels + pixel] = links + more;
}

// By tiles of the view, which name those that have something of the layer (motion.slang's `seen`); a list has done it.
groupshared uint groupShown, groupListed;
[shader("compute")]
[numthreads(16, 16, 1)]
void csCards(uint3 gid : SV_GroupID, uint3 at : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    if (lane == 0u) groupShown = 0u, groupListed = 0u;
    GroupMemoryBarrierWithGroupSync();
    const uint2 p = gid.xy * 16u + at.xy;
    if (all(p < gRes.view)) {
        const uint2 size = gScene.step[0].size.xy;
        if (gRes.heads != nullptr && gRes.heads[size.x * size.y + p.y * size.x + p.x] != 0u) {
            InterlockedOr(groupListed, 1u);
        } else {
            FlatFold fold;
            if (flatsFold(int2(p), fold)) {
                uint4 words[4];
                [ForceUnroll] for (uint s = 0; s < 4; ++s)
                    words[s] = uint4(packHalf2(fold.light[s].r, fold.light[s].g), packHalf2(fold.light[s].b, 1.0 - fold.left[s]), 0u, 0u);
                storePixel(words, int2(p), fold.front);
                InterlockedOr(groupShown, 1u);
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane != 0u || groupShown == 0u || groupListed != 0u) return;
    uint n;
    InterlockedAdd(gRes.seen[0], 1u, n);
    gRes.seen[1] = 1u;
    gRes.seen[2] = 1u;
    gRes.seen[4u + n] = gid.y * ((gRes.view.x + 15u) / 16u) + gid.x;
}
