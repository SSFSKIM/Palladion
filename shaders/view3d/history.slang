// Private fixed-extent control. Archive = two bump headers, frame roots,
// immutable 64-entry pages, then immutable 4x4 tiles. Non-solid references
// are word offsets in their own pool. There are no links to earlier frames.
import palladion.gpu.bump;
#include "pack.slang"

struct HistoryArgs {
    uint* archive;
    uint* output;
    uint frame;
    uint tileWords;
    uint pageWords;
    uint rootWords;
    DescriptorHandle<Texture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<HistoryArgs> g;

static const uint solid = 0xff000000u;
static const uint invalid = 0xfeffffffu;
static const uint cols = 10, roots = 60;
groupshared uint entries[64];

uint* directory() { return g.archive + 8 + g.rootWords; }
uint* tiles() { return directory() + g.pageWords; }

uint encodeTile(uint2 origin, uint old) {
    if (origin.y >= 180u) return solid;
    uint values[16];
    bool constantTile = true;
    [ForceUnroll] for (uint i = 0; i < 16; ++i) {
        uint2 p = origin + uint2(i % 4, i / 4);
        float4 v = g.picture.Load(int3(p, 0));
        values[i] = code(v.r) | (code(v.g) << 8) | (code(v.b) << 16) | solid;
        constantTile = constantTile && values[i] == values[0];
    }
    if (constantTile) return values[0];
    if (old <= g.tileWords - 16u) {
        bool same = true;
        [ForceUnroll] for (uint j = 0; j < 16; ++j)
            same = same && values[j] == tiles()[old + j];
        if (same) return old;
    }
    uint base = bumpTakeGuarded((BumpCounter*)g.archive, 16u);
    if (bumpRefused(base)) return invalid;
    [ForceUnroll] for (uint k = 0; k < 16; ++k) tiles()[base + k] = values[k];
    return base;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csSave(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    uint root = 8 + g.frame * roots + gid.y * cols + gid.x;
    uint prior = invalid;
    if (g.frame != 0u) prior = g.archive[root - roots];
    uint old = invalid;
    if (prior <= g.pageWords - 64u) old = directory()[prior + lane];
    entries[lane] = encodeTile(gid.xy * 32 + uint2(lane % 8, lane / 8) * 4, old);
    GroupMemoryBarrierWithGroupSync();
    if (lane != 0u) return;
    if (prior <= g.pageWords - 64u) {
        bool same = true;
        for (uint j = 0; j < 64; ++j) same = same && entries[j] == directory()[prior + j];
        if (same) {
            g.archive[root] = prior;
            return;
        }
    }
    uint base = bumpTakeGuarded((BumpCounter*)g.archive + 1, 64u);
    if (bumpRefused(base)) {
        g.archive[root] = invalid;
        return;
    }
    for (uint k = 0; k < 64; ++k) directory()[base + k] = entries[k];
    g.archive[root] = base;
}

// One direct lookup even on a long run of identical tiles. Decode a
// single arbitrary position per pass, after the source pictures are gone.
[shader("compute")]
[numthreads(8, 8, 1)]
void csRestore(uint3 t : SV_DispatchThreadID) {
    if (t.x >= 320 || t.y >= 180) return;
    uint root = 8 + g.frame * roots + t.y / 32 * cols + t.x / 32;
    uint page = g.archive[root];
    uint result = 0; // invalid references fail the opaque-pixel comparison
    if (page <= g.pageWords - 64u) {
        uint tile = directory()[page + (t.y / 4 % 8) * 8 + t.x / 4 % 8];
        if (tile >= solid) result = tile;
        else if (tile <= g.tileWords - 16u) result = tiles()[tile + (t.y % 4) * 4 + t.x % 4];
    }
    g.output[t.y * 320 + t.x] = result;
}
