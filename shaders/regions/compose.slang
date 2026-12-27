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
    uint rest;     // where the runs' other places lie (compose_common.slang)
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
            storeRun<single>(slot, noRun());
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
    const View view = {g.samples, g.records, g.flags & HAS_VIEW, g.ow, g.s, g.edge};
    const Places step = contribution(view, xy, liesEven(unpackOverlay(raw)));
    Open run;
    if (first || held) run = opened(step, raw);
    else {
        run = loadRun<single>(slot, raw, 1u);
        next(run, step, raw, single);
    }
    // Where all inputs hold, as many additions as elsewhere.
    if (held)
        for (uint j = 1u; j < steps(); ++j) next(run, step, raw, true);
    if (last) g.picture[xy] = float4(finished(run), 1);
    else storeRun<single>(slot, run);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csComposite(uint3 tid : SV_DispatchThreadID, uint3 gid : SV_GroupID) {
    compose<false>(tid, gid);
}

// The same of an exposure of one step, which has no runs and holds nothing: a frame without blur. Without the code for those
// a group keeps far less at once.
[shader("compute")]
[numthreads(8, 8, 1)]
void csOneStep(uint3 tid : SV_DispatchThreadID) {
    const uint2 extent = halvesOf(g.extent), lo = halvesOf(g.lo), xy = (lo / 8u) * 8u + tid.xy;
    if (any(xy < lo) || any(xy >= min(halvesOf(g.hi), extent))) return;
    if ((g.flags & IDS) != 0u) {
        uint id = 0u;
        if ((g.flags & HAS_OVERLAY) != 0u) id = g.overlayIds.Load(int3(xy, 0));
        if (id == 0u && (g.flags & HAS_VIEW) != 0u) id = g.viewIds.Load(int3(xy, 0));
        g.ids[xy.y * extent.x + xy.x] = id;
    }
    uint4 raw = uint4(0u);
    if ((g.flags & HAS_OVERLAY) != 0u) raw = overlayRecord(g.overlay, g.overlayTiles, xy, extent.x);
    const View view = {g.samples, g.records, g.flags & HAS_VIEW, g.ow, g.s, g.edge};
    g.picture[xy] = float4(oneStep(view, xy, raw), 1);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csSingleRun(uint3 tid : SV_DispatchThreadID, uint3 gid : SV_GroupID) {
    compose<true>(tid, gid);
}
