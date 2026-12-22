// Trial: fold several shutter steps' views in one pass, so the open run stays in registers between them instead of
// going out to memory and back after every step. The additions, their order and the run boundaries are compose.slang's.
#define GROUP_FOLD
#include "compose.slang"

struct ViewRef {
    uint4* samples;
    uint4* overlay;
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
    uint records;
    uint has;
};
static ViewRef v;

struct GroupPush {
    Run* runs;
    float* tables;
    ViewRef* refs;  // of this pass's first step
    DescriptorHandle<RWTexture2D<float4>> picture;
    uint2 extent;
    uint flags;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<GroupPush> g;

// The push is too small for eight views, and only a pass knows their handles: one thread writes each row of the table.
struct RefPush { uint4* row; uint2 pad; uint4 a; uint4 b; uint4 c; };
[[vk::push_constant]] ConstantBuffer<RefPush> r;
[shader("compute")]
[numthreads(1, 1, 1)]
void csRefs() {
    r.row[0] = r.a;
    r.row[1] = r.b;
    r.row[2] = r.c;
}

void fold<let single : bool, let n : uint>(uint2 xy) {
    if (any(xy >= g.extent)) return;
    bool first = (g.flags & FIRST) != 0u;
    uint i = xy.y * g.extent.x + xy.x;
    Run run = (Run)0;
    if (!first && single) {
        OpenRun open = ((OpenRun*)g.runs)[i];
        run.ow = open.ow;
        run.s = open.s;
    } else if (!first) {
        run = g.runs[i];
    }
    uint4 raw = uint4(0u);
    for (uint j = 0; j < n; ++j) {
        v = g.refs[j];
        raw = (v.has & HAS_OVERLAY) != 0u ? v.overlay[i] : uint4(0u);
        float4 ow;
        float3 s;
        contribution(xy, unpackOverlay(raw), ow, s);
        if (first && j == 0u) {
            run.ow = ow;
            run.s = float4(s, 1);
            run.overlay = raw;
        } else if (!single && any(run.overlay != raw)) {
            run.closed.xyz += (run.s.w / float(steps())) * closeRun(run.ow, run.s, unpackOverlay(run.overlay));
            run.ow = ow;
            run.s = float4(s, 1);
            run.overlay = raw;
        } else {
            run.ow = run.ow + ow;
            run.s = run.s + float4(s, 1);
        }
    }
    if ((g.flags & LAST) != 0u) {
        float3 color = run.closed.xyz + (run.s.w / float(steps())) * closeRun(run.ow, run.s, unpackOverlay(raw));
        g.picture[xy] = float4(color, 1);
    } else {
        storeRun<single>(i, run);
    }
}

#define FOLD(name, single, n) [shader("compute")] [numthreads(8, 8, 1)] void name(uint3 t : SV_DispatchThreadID) { fold<single, n>(t.xy); }
FOLD(csGeneral1, false, 1)
FOLD(csGeneral2, false, 2)
FOLD(csGeneral4, false, 4)
FOLD(csGeneral8, false, 8)
FOLD(csSingle1, true, 1)
FOLD(csSingle2, true, 2)
FOLD(csSingle4, true, 4)
FOLD(csSingle8, true, 8)
