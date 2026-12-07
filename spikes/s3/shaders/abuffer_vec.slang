// s3-samples: 4 (the follow-up variants assume four samples: 4-bit masks, 4 lanes per pixel; not built for other counts)
// Follow-up round (gen-transp): list resolves that read a node with two 16-byte loads instead of eight 4-byte loads.
// The node buffers are the same; only the view differs (StructuredBuffer<uint4> over the same binding). Profile of the
// first-round per-pixel resolve on the L4 (nsys GPU metrics, W-3d): issue active 16%, L2 throughput 72%, L1 hit 69% —
// it is bound by the number of memory requests, not by arithmetic or DRAM bandwidth.
#pragma once
#include "scene.slang"

struct AResolveVParams {
    StructuredBuffer<uint> heads;
    StructuredBuffer<uint4> nodes;   // per-pixel nodes: 2 x uint4 = (next, zc, dz.x, dz.y), (key, rg, ba, mask); per-sample nodes are 5 words, not viewable
};
ParameterBlock<AResolveVParams> gAResV;

static const int kLocalV = 16;
static const int kMaxWalkV = 4096;

struct FragV { float z; uint id; uint rg; uint ba; };
bool inFrontV(FragV a, FragV b) {
    if (a.z != b.z) return a.z > b.z;
    if (a.id != b.id) return a.id > b.id;
    if (a.ba != b.ba) return a.ba > b.ba;
    return a.rg > b.rg;
}
bool sameKeyV(FragV a, FragV b) { return a.z == b.z && a.id == b.id; }

struct AOutV {
    float4 scene : SV_Target0;
    float4 display : SV_Target1;
    uint2 frontKey : SV_Target2;
};
void underV(inout AOutV o, FragV f) {
    float4 c = float4(f16tof32(f.rg & 0xFFFFu), f16tof32(f.rg >> 16), f16tof32(f.ba & 0xFFFFu), f16tof32(f.ba >> 16));
    uint draw = f.id >> 16;
    if ((gScene.draws[draw].meta.y & kFlagDisplayReferred) != 0) o.display += (1.0 - o.display.a) * c;
    else o.scene += (1.0 - o.scene.a) * c;
    if (o.frontKey.x == 0xFFFFu) o.frontKey = uint2(draw, f.id & 0xFFFFu);
}

AOutV resolvePixelV(int2 p, uint s, out uint layers) {
    AOutV o;
    o.scene = float4(0);
    o.display = float4(0);
    o.frontKey = uint2(0xFFFFu, 0);
    layers = 0;
    uint head = gAResV.heads[uint(p.y) * gScene.step.size.x + uint(p.x)];
    if (head == 0) return o;
    FragV local[kLocalV];
    int n = 0;
    bool overflow = false;
    uint cur = head;
    for (int guard = 0; guard < kMaxWalkV && cur != 0; ++guard) {
        uint4 a = gAResV.nodes[cur * 2], b = gAResV.nodes[cur * 2 + 1];
        cur = a.x;
        if (((b.w >> s) & 1u) == 0) continue;
        FragV f;
        f.z = planeSample(asfloat(a.y), float2(asfloat(a.z), asfloat(a.w)), int(s));
        f.id = b.x; f.rg = b.y; f.ba = b.z;
        if (n == kLocalV) { overflow = true; break; }
        int j = n;
        while (j > 0 && inFrontV(f, local[j - 1])) { local[j] = local[j - 1]; --j; }
        local[j] = f;
        ++n;
    }
    if (!overflow) {
        for (int k = 0; k < n; ++k) {
            if (k > 0 && sameKeyV(local[k], local[k - 1])) continue;
            underV(o, local[k]);
            ++layers;
        }
        return o;
    }
    FragV last;
    last.z = 2.0; last.id = 0xFFFFFFFFu; last.rg = 0xFFFFFFFFu; last.ba = 0xFFFFFFFFu;
    for (int layer = 0; layer < kMaxWalkV; ++layer) {
        FragV best;
        bool found = false;
        cur = head;
        for (int guard = 0; guard < kMaxWalkV && cur != 0; ++guard) {
            uint4 a = gAResV.nodes[cur * 2], b = gAResV.nodes[cur * 2 + 1];
            cur = a.x;
            if (((b.w >> s) & 1u) == 0) continue;
            FragV f;
            f.z = planeSample(asfloat(a.y), float2(asfloat(a.z), asfloat(a.w)), int(s));
            f.id = b.x; f.rg = b.y; f.ba = b.z;
            if (!inFrontV(last, f) || (layer > 0 && sameKeyV(f, last))) continue;
            if (!found || inFrontV(f, best)) { best = f; found = true; }
        }
        if (!found) break;
        underV(o, best);
        ++layers;
        last = best;
    }
    return o;
}

[shader("fragment")]
AOutV fsAResolvePixelV(FSQOut i, uint s : SV_SampleIndex) { uint n; return resolvePixelV(int2(i.pos.xy), s, n); }
