// N4's display-linear picture. Y10 stores exactly rounded samples at edges; the
// summary averages are not an equivalent source when overlay coverage varies.
#include "../tier1/half16.slang"

struct Run {
    float4 ow;
    float4 s;             // xyz: scene radiance, w: length of open run
    float4 closed;
    uint4 overlay;
};

// One fixed overlay implies no closed prefix and no previous record to compare.
struct OpenRun { float4 ow; float4 s; };

#ifdef BROADCAST_FOLD
struct Pair { uint4* even; uint4* odd; };
struct BroadcastPush {
    float* tables;
    uint4* samples;
    Pair overlay[4];
    uint2 lo;
    uint2 hi;
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
    DescriptorHandle<RWTexture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<BroadcastPush> g;
uint info(uint i) { return ((uint*)g.tables)[4u + i]; }
uint flags() { return info(2u); }
float ocioTableAt(uint i) { return g.tables[8u + i]; }
#else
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

uint flags() { return g.flags; }
float ocioTableAt(uint i) { return g.tables[4u + i]; }
#endif

static const uint HAS_VIEW = 1u, HAS_OVERLAY = 2u, IDS = 4u, LOCAL = 8u;
static const uint FIRST = 16u, LAST = 32u, EMPTY = 64u, COMPACT = 128u;
float srgbEncode1(float x) {
    float a = abs(x);
    float e = a <= 0.0031308 ? 12.92 * a : 1.055 * pow(a, 1.0 / 2.4) - 0.055;
    return x < 0.0 ? -e : e;
}
float srgbDecode1(float x) {
    float a = abs(x);
    float d = a <= 0.04045 ? a / 12.92 : pow((a + 0.055) / 1.055, 2.4);
    return x < 0.0 ? -d : d;
}
float3 srgbEncode(float3 v) { return float3(srgbEncode1(v.x), srgbEncode1(v.y), srgbEncode1(v.z)); }
float3 srgbDecode(float3 v) { return float3(srgbDecode1(v.x), srgbDecode1(v.y), srgbDecode1(v.z)); }

float reinhardW4(float x) { return clamp(x * (1.0 + x / 16.0) / (1.0 + x), 0.0, 1.0); }
float3 toneMap(float3 x) {
    if ((flags() >> 8) == 1u) return float3(reinhardW4(x.x), reinhardW4(x.y), reinhardW4(x.z));
    return srgbDecode(ocioViewTransform(flags() >> 8, x));
}

struct OverlayRec {
    uint4 raw;
    float3 o;  // premultiplied, sRGB-encoded
    float a;
    float4 b;  // alpha at the four 3D sample positions
};
OverlayRec unpackOverlay(uint4 words) {
    OverlayRec r;
    r.raw = words;
    float2 rg = unpackHalf2(r.raw.x), ba = unpackHalf2(r.raw.y), b01 = unpackHalf2(r.raw.z), b23 = unpackHalf2(r.raw.w);
    r.o = float3(rg, ba.x);
    r.a = ba.y;
    r.b = float4(b01, b23);
    return r;
}

// One run's contribution before its share: B, then the encoded overlay composite with its two identities.
// An opaque overlay returns before the backdrop is computed, and the view runs only where the run
// has scene weight (W' > 0; elsewhere its term is 0 times the view, which is 0): the same values.
float3 closeRun(float4 ow, float4 s, OverlayRec ov) {
    if (ov.a == 1.0) return srgbDecode(ov.o);
    float m = s.w;
    float3 B = ow.xyz / m;
    if (ow.w > 0.0) B += (ow.w / m) * toneMap(s.xyz / ow.w);
    if (ov.a == 0.0) return B;
    return srgbDecode(ov.o + (1.0 - ov.a) * srgbEncode(B));
}

// A float4 prefix before the LUT supplies the linear background when there is no view.
void contribution(uint2 xy, OverlayRec ov, out float4 ow, out float3 s) {
    if ((flags() & HAS_VIEW) == 0u) {
        ow = float4(g.tables[0], g.tables[1], g.tables[2], 0);
        s = float3(0);
        return;
    }
    uint edge = g.edge.Load(int3(xy, 0));
    if (edge == 0u) {
        ow = g.ow.Load(int3(xy, 0));
        s = g.s.Load(int3(xy, 0)).xyz;
        return;
    }
    float4 q = float4(1) - ov.b;
    float total = q.x + q.y + q.z + q.w;
    q = total > 0.0 ? q / total : float4(0.25);
    ow = float4(0); s = float3(0);
    for (uint j = 0; j < 4; ++j) {
        uint4 v = g.samples[(edge - 1u) * 4u + j];
        ow += q[j] * float4(unpackHalf2(v.x), unpackHalf2(v.y));
        s += q[j] * float3(unpackHalf2(v.z), unpackHalf2(v.w).x);
    }
}

// Match the stored fold's run boundary, association and averaging order.
Run appendRun(Run prev, float4 ow, float3 s, uint4 raw, uint count) {
    if (any(prev.overlay != raw)) {
        prev.closed.xyz += (prev.s.w / float(count)) * closeRun(prev.ow, prev.s, unpackOverlay(prev.overlay));
        prev.ow = ow;
        prev.s = float4(s, 1);
        prev.overlay = raw;
    } else {
        prev.ow += ow;
        prev.s += float4(s, 1);
    }
    return prev;
}

#ifdef BROADCAST_FOLD
[shader("compute")]
[numthreads(8, 8, 1)]
void csBroadcast(uint3 tid : SV_DispatchThreadID) {
    uint2 xy = g.lo + tid.xy;
    if (any(xy >= g.hi)) return;
    uint i = xy.y * info(0u) + xy.x;
    uint count = info(1u);
    Run run = (Run)0;
    for (uint k = 0u; k < count; ++k) {
        uint4 raw = uint4(0u);
        if ((info(3u) & (1u << k)) != 0u) {
            Pair pair = g.overlay[k / 2u];
            if ((k & 1u) == 0u) raw = pair.even[i];
            else raw = pair.odd[i];
        }
        float4 ow;
        float3 s;
        contribution(xy, unpackOverlay(raw), ow, s);
        if (k == 0u) {
            run.ow = ow;
            run.s = float4(s, 1);
            run.overlay = raw;
        } else {
            run = appendRun(run, ow, s, raw, count);
        }
    }
    float3 color = run.closed.xyz + (run.s.w / float(count)) * closeRun(run.ow, run.s, unpackOverlay(run.overlay));
    g.picture[xy] = float4(color, 1);
}
#else
void pick(uint2 xy) {
    uint id = 0u;
    if ((g.flags & HAS_OVERLAY) != 0u) id = g.overlayIds.Load(int3(xy, 0));
    if (id == 0u && (g.flags & HAS_VIEW) != 0u) id = g.viewIds.Load(int3(xy, 0));
    g.ids[xy.y * g.extent.x + xy.x] = id;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csPick(uint3 tid : SV_DispatchThreadID) {
    uint2 xy = g.lo + tid.xy;
    if (all(xy < g.hi)) pick(xy);
}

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
    if (first && (g.flags & IDS) != 0u) pick(xy);
    if (held && !last) return;
    uint4 raw = uint4(0u);
    if ((g.flags & HAS_OVERLAY) != 0u) raw = g.overlay[i];
    OverlayRec ov = unpackOverlay(raw);
    float4 ow;
    float3 s;
    contribution(xy, ov, ow, s);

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
        run = appendRun(g.runs[slot], ow, s, raw, g.count);
    }
    if (last) {
        float3 color = run.closed.xyz + (run.s.w / float(g.count)) * closeRun(run.ow, run.s, ov);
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
#endif
