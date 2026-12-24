// Adds one shutter step in each pass.
import palladion.gpu.push;
#include "compose_common.slang"

struct CompositePush {
    [MayBeNull] Run* runs;  // not read with FIRST, nor written with LAST
    float* tables;
    uint* tiles;
    [MayBeNull] uint4* samples;  // HAS_VIEW
    [MayBeNull] uint4* overlay;  // HAS_OVERLAY
    [MayBeNull] uint4* overlayTiles;  // of a tiled one (overlay_record.slang)
    [MayBeNull] uint* ids;  // IDS
    uint extent;   // this, lo and hi: x in the low half, y in the high one
    uint records;  // in every view's store: a larger edge names none
    uint flags;    // eight bits of flags, eight of view transform, sixteen of shutter steps
    uint lo;
    uint hi;
    uint pad;
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
    DescriptorHandle<Texture2D<uint>> viewIds;
    DescriptorHandle<Texture2D<uint>> overlayIds;
    DescriptorHandle<RWTexture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<CompositePush> g;

uint2 halvesOf(uint v) { return uint2(v & 0xffffu, v >> 16); }

void compose<let single : bool>(uint3 tid, uint3 gid) {
    bool first = (g.flags & FIRST) != 0u, last = (g.flags & LAST) != 0u;
    bool sparse = (g.flags & LOCAL) != 0u;
    bool compact = (g.flags & COMPACT) != 0u;
    const uint2 extent = halvesOf(g.extent), lo = halvesOf(g.lo), hi = halvesOf(g.hi);
    uint2 xy = (lo / 8u) * 8u + tid.xy;
    uint cols = (extent.x + 7u) / 8u;
    if (compact) {
        // Both pointers are advanced to the first group of this batch.
        uint index = g.tiles[gid.x];
        xy = uint2(index % cols, index / cols) * 8u + tid.xy % 8u;
    }
    // Assign padding to the rectangle of the nearest in-frame pixel. Even a
    // one-row band initializes exactly its share of a ragged run tile.
    uint2 owner = min(xy, extent - 1u);
    if (any(owner < lo) || any(owner >= hi)) return;
    uint i = xy.y * extent.x + xy.x;
    uint slot = i;
    bool held = false;
    if (sparse) {
        uint block = gid.x + 1u;
        if (!compact) block = g.tiles[(xy.y / 8u) * cols + xy.x / 8u];
        held = block == 0u;
        slot = held ? 0u : (block - 1u) * 64u + (xy.y % 8u) * 8u + xy.x % 8u;
        if (first && ((!held && any(xy >= extent)) || ((g.flags & EMPTY) != 0u && all(xy == 0u))))
            storeRun<single>(slot, (Run)0);
    }
    if (any(xy >= extent)) return;
    if (first && (g.flags & IDS) != 0u) {
        uint id = 0u;
        if ((g.flags & HAS_OVERLAY) != 0u) id = g.overlayIds.Load(int3(xy, 0));
        if (id == 0u && (g.flags & HAS_VIEW) != 0u) id = g.viewIds.Load(int3(xy, 0));
        g.ids[i] = id;
    }
    if (held && !last) return;
    uint4 raw = uint4(0u);
    if ((g.flags & HAS_OVERLAY) != 0u) raw = overlayRecord(g.overlay, g.overlayTiles, xy, extent.x);
    OverlayRec ov = unpackOverlay(raw);
    float4 ow;
    float3 s;
    View view = {g.samples, g.records, g.flags & HAS_VIEW, g.ow, g.s, g.edge};
    contribution(view, xy, ov, ow, s);

    Run run;
    run.ow = ow;
    run.s = float4(s, 1);
    run.closed = float4(0);
    run.overlay = raw;
    if (held) {
        // All inputs hold here. Keep the order of additions, even across repeated views.
        for (uint j = 1u; j < steps(); ++j) {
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
            run.closed.xyz += (prev.s.w / float(steps())) * closeRun(prev.ow, prev.s, unpackOverlay(prev.overlay));
        } else {
            run.ow = prev.ow + ow;
            run.s = prev.s + float4(s, 1);
        }
    }
    if (last) {
        float3 color = run.closed.xyz + (run.s.w / float(steps())) * closeRun(run.ow, run.s, ov);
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
