// Adds several shutter steps in each pass, so that the open run stays in registers between them instead of going out to
// memory and back after every step. The additions, their order and the run boundaries are compose.slang's.
import palladion.gpu.push;
#include "compose_common.slang"

// One step's inputs, as csViews stores them. `overlay` is null where the frame has none.
struct StepRef {
    uint4* samples;
    uint4* overlay;
    uint4* overlayTiles;  // overlay_record.slang
    uint2 pad;
    uint records;
    uint present;
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
};

struct ViewsPush {
    [MayBeNull] Run* runs;  // not read with FIRST, nor written with LAST
    float* tables;
    uint* tiles;
    StepRef* steps;  // this pass's, in shutter order
    [MayBeNull] uint* ids;  // IDS
    uint2 extent;
    uint count;      // of them
    uint flags;      // compose.slang's; HAS_VIEW and HAS_OVERLAY are the opening step's, for its ids
    uint2 lo;
    uint2 hi;
    DescriptorHandle<Texture2D<uint>> viewIds;
    DescriptorHandle<Texture2D<uint>> overlayIds;
    DescriptorHandle<RWTexture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<ViewsPush> g;

// A push cannot hold the addresses of eight views, and only a pass knows them: one thread stores each step's.
struct StepPush { uint4* to; uint2 pad; uint4 a; uint4 b; uint4 c; uint4 d; };
[[vk::push_constant]] ConstantBuffer<StepPush> ref;
[shader("compute")]
[numthreads(1, 1, 1)]
void csViews() {
    ref.to[0] = ref.a;
    ref.to[1] = ref.b;
    ref.to[2] = ref.c;
    ref.to[3] = ref.d;
}

void add(uint2 xy, StepRef ref, out float4 ow, out float4 s, out uint4 raw) {
    raw = uint4(0u);
    if (ref.overlay != nullptr) raw = overlayRecord(ref.overlay, ref.overlayTiles, xy, g.extent.x);
    View view = {ref.samples, ref.records, ref.present, ref.ow, ref.s, ref.edge};
    float3 radiance;
    contribution(view, xy, unpackOverlay(raw), ow, radiance);
    s = float4(radiance, 1);
}

void compose<let single : bool>(uint3 tid) {
    bool first = (g.flags & FIRST) != 0u, last = (g.flags & LAST) != 0u;
    uint2 xy = (g.lo / 8u) * 8u + tid.xy;
    if (any(xy >= (g.extent + 7u) / 8u * 8u)) return;  // of a group of 16x16, past the last tile's own padding
    // As in compose.slang, padding belongs to the rectangle of the nearest pixel inside the frame.
    uint2 owner = min(xy, g.extent - 1u);
    if (any(owner < g.lo) || any(owner >= g.hi)) return;
    uint i = xy.y * g.extent.x + xy.x, slot = i;
    bool held = false;
    if ((g.flags & LOCAL) != 0u) {
        uint block = g.tiles[(xy.y / 8u) * ((g.extent.x + 7u) / 8u) + xy.x / 8u];
        held = block == 0u;
        slot = held ? 0u : (block - 1u) * 64u + (xy.y % 8u) * 8u + xy.x % 8u;
        // Only a fold of several passes has runs to initialize.
        if (first && !last && ((!held && any(xy >= g.extent)) || ((g.flags & EMPTY) != 0u && all(xy == 0u))))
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

    float4 ow, s;
    uint4 raw;
    add(xy, g.steps[0], ow, s, raw);
    Run run;
    run.ow = ow;
    run.s = s;
    run.closed = float4(0);
    run.overlay = raw;
    if (held) {
        // All inputs hold here, and only this step's view is known to be drawn. Keep the order of additions.
        for (uint j = 1u; j < steps(); ++j) {
            run.ow += ow;
            run.s += s;
        }
    } else {
        if (!first && single) {
            OpenRun open = ((OpenRun*)g.runs)[slot];
            run.ow = open.ow + ow;
            run.s = open.s + s;
        } else if (!first) {
            Run prev = g.runs[slot];
            run.closed = prev.closed;
            if (any(prev.overlay != raw)) {
                run.closed.xyz += (prev.s.w / float(steps())) * closeRun(prev.ow, prev.s, unpackOverlay(prev.overlay));
            } else {
                run.ow = prev.ow + ow;
                run.s = prev.s + s;
            }
        }
        for (uint j = 1u; j < g.count; ++j) {
            add(xy, g.steps[j], ow, s, raw);
            if (!single && any(run.overlay != raw)) {
                run.closed.xyz += (run.s.w / float(steps())) * closeRun(run.ow, run.s, unpackOverlay(run.overlay));
                run.ow = ow;
                run.s = s;
                run.overlay = raw;
            } else {
                run.ow += ow;
                run.s += s;
            }
        }
    }
    if (last) {
        float3 color = run.closed.xyz + (run.s.w / float(steps())) * closeRun(run.ow, run.s, unpackOverlay(run.overlay));
        g.picture[xy] = float4(color, 1);
    } else {
        storeRun<single>(slot, run);
    }
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csCompositeViews(uint3 tid : SV_DispatchThreadID) { compose<false>(tid); }

[shader("compute")]
[numthreads(8, 8, 1)]
void csSingleRunViews(uint3 tid : SV_DispatchThreadID) { compose<true>(tid); }

// For Vulkan (composite.cpp's kWideGroup): on an L4 eight views of Classroom at 4K take 2.85 ms so and 3.11 in groups of
// 8x8. The threads go 8x8 after 8x8, so that the 32 that run together have 8x4 pixels: with 16x2 a mostly empty picture
// took a tenth longer than with small groups.
uint2 inSquare(uint lane) { return uint2(lane & 7u, lane >> 3 & 7u) + 8u * uint2(lane >> 6 & 1u, lane >> 7); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csCompositeViews16(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) { compose<false>(uint3(16u * gid.xy + inSquare(lane), 0u)); }

[shader("compute")]
[numthreads(16, 16, 1)]
void csSingleRunViews16(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) { compose<true>(uint3(16u * gid.xy + inSquare(lane), 0u)); }
