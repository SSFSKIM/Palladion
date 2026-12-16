// N4's display-linear picture. Y10 stores exactly rounded samples at edges; the
// summary averages are not an equivalent source when overlay coverage varies.
#include "composite_pixel.slang"

struct Run {
    float4 ow;
    float4 s;             // xyz: scene radiance, w: length of open run
    float4 closed;
    uint4 overlay;
};

// One fixed overlay implies no closed prefix and no previous record to compare.
struct OpenRun { float4 ow; float4 s; };

struct CompositePush {
    Run* runs;
    float* tables;
    uint* tiles;
    uint4* samples;
    uint4* overlay;
    uint* ids;
    uint2 extent;
    uint count;
    uint flags;
    uint2 lo;
    uint2 hi;
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
    DescriptorHandle<Texture2D<uint>> viewIds;
    DescriptorHandle<Texture2D<uint>> overlayIds;
    DescriptorHandle<RWTexture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<CompositePush> g;

static const uint IDS = 4u, LOCAL = 8u;
static const uint FIRST = 16u, LAST = 32u, EMPTY = 64u, COMPACT = 128u;
void storeRun<let single : bool>(uint slot, Run run) {
    if (single) {
        OpenRun r;
        r.ow = run.ow;
        r.s = run.s;
        ((OpenRun*)g.runs)[slot] = r;
    } else {
        g.runs[slot] = run;
    }
}

void compose<let single : bool>(uint3 tid, uint3 gid) {
    bool first = (g.flags & FIRST) != 0u, last = (g.flags & LAST) != 0u;
    bool sparse = (g.flags & LOCAL) != 0u;
    bool compact = (g.flags & COMPACT) != 0u;
    uint2 xy = (g.lo / 8u) * 8u + tid.xy;
    uint cols = (g.extent.x + 7u) / 8u;
    if (compact) {
        // Both pointers are advanced to the first group of this batch.
        uint index = g.tiles[gid.x];
        xy = uint2(index % cols, index / cols) * 8u + tid.xy % 8u;
    }
    // Assign padding to the rectangle of the nearest in-frame pixel. Even a
    // one-row band initializes exactly its share of a ragged run tile.
    uint2 owner = min(xy, g.extent - 1u);
    if (any(owner < g.lo) || any(owner >= g.hi)) return;
    uint i = xy.y * g.extent.x + xy.x;
    uint slot = i;
    bool held = false;
    if (sparse) {
        uint block = gid.x + 1u;
        if (!compact) block = g.tiles[(xy.y / 8u) * cols + xy.x / 8u];
        held = block == 0u;
        slot = held ? 0u : (block - 1u) * 64u + (xy.y % 8u) * 8u + xy.x % 8u;
        if (first && ((!held && any(xy >= g.extent)) || ((g.flags & EMPTY) != 0u && all(xy == 0u))))
            storeRun<single>(slot, (Run)0);
    }
    if (any(xy >= g.extent)) return;
    if (first && (g.flags & IDS) != 0u) {
        uint id = 0u;
        if ((g.flags & HAS_OVERLAY) != 0u) id = g.overlayIds.Load(int3(xy, 0));
        if (id == 0u && (g.flags & HAS_VIEW) != 0u) id = g.viewIds.Load(int3(xy, 0));
        g.ids[i] = id;
    }
    if (held && !last) return;
    uint4 raw = uint4(0u);
    if ((g.flags & HAS_OVERLAY) != 0u) raw = g.overlay[i];
    OverlayRec ov = unpackOverlay(raw);
    float4 ow;
    float3 s;
    contribution(PLD_COMPOSITE_INPUTS(g), xy, ov, ow, s);

    Run run;
    run.ow = ow;
    run.s = float4(s, 1);
    run.closed = float4(0);
    run.overlay = raw;
    if (held) {
        // All inputs hold here. Keep the order of additions, even across repeated views.
        for (uint j = 1u; j < g.count; ++j) {
            run.ow += ow;
            run.s += float4(s, 1);
        }
    } else if (!first && single) {
        OpenRun open = ((OpenRun*)g.runs)[slot];
        run.ow = open.ow + ow;
        run.s = open.s + float4(s, 1);
    } else if (!first) {
        Run prev = g.runs[slot];
        run.closed = prev.closed;
        if (any(prev.overlay != raw)) {
            run.closed.xyz += (prev.s.w / float(g.count)) * closeRun(PLD_COMPOSITE_INPUTS(g), prev.ow, prev.s, unpackOverlay(prev.overlay));
        } else {
            run.ow = prev.ow + ow;
            run.s = prev.s + float4(s, 1);
        }
    }
    if (last) {
        float3 color = run.closed.xyz + (run.s.w / float(g.count)) * closeRun(PLD_COMPOSITE_INPUTS(g), run.ow, run.s, ov);
        g.picture[xy] = float4(color, 1);
    } else {
        storeRun<single>(slot, run);
    }
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csComposite(uint3 tid : SV_DispatchThreadID, uint3 gid : SV_GroupID) {
    compose<false>(tid, gid);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csSingleRun(uint3 tid : SV_DispatchThreadID, uint3 gid : SV_GroupID) {
    compose<true>(tid, gid);
}
