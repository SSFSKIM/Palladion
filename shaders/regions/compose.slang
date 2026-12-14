// N4's display-linear picture. Y10 stores exactly rounded samples at edges; the
// summary averages are not an equivalent source when overlay coverage varies.
#include "../tier1/half16.slang"

struct Run {
    float4 ow;
    float4 s;             // xyz: scene radiance, w: length of open run
#ifndef HELD
    float4 closed;
    uint4 overlay;
#endif
};

struct CompositePush {
    Run* runs;
    float* tables;
    uint* tiles;
    uint4* samples;
    uint4* overlay;
#ifdef MODE_pair
    uint4* samples2;
#else
    uint* ids;
#endif
    uint2 extent;
    uint step;
    uint count;
    uint flags;
    uint view;
    uint firstTile;
    uint active;
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
#ifdef MODE_pair
    DescriptorHandle<Texture2D<float4>> ow2;
    DescriptorHandle<Texture2D<float4>> s2;
    DescriptorHandle<Texture2D<uint>> edge2;
#else
    DescriptorHandle<Texture2D<uint>> viewIds;
    DescriptorHandle<Texture2D<uint>> overlayIds;
    DescriptorHandle<RWTexture2D<float4>> picture;
#endif
};
[[vk::push_constant]] ConstantBuffer<CompositePush> g;

static const uint HAS_VIEW = 1u, HAS_OVERLAY = 2u, IDS = 4u, LOCAL = 8u;
float ocioTableAt(uint i) { return g.tables[4u + i]; }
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
    if (g.view == 1u) return float3(reinhardW4(x.x), reinhardW4(x.y), reinhardW4(x.z));
    return srgbDecode(ocioViewTransform(g.view, x));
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
    if ((g.flags & HAS_VIEW) == 0u) {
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

#ifdef MODE_pair
void second(uint2 xy, OverlayRec ov, out float4 ow, out float3 s) {
    if ((g.flags & HAS_VIEW) == 0u) {
        ow = float4(g.tables[0], g.tables[1], g.tables[2], 0);
        s = float3(0);
        return;
    }
    uint edge = g.edge2.Load(int3(xy, 0));
    if (edge == 0u) {
        ow = g.ow2.Load(int3(xy, 0));
        s = g.s2.Load(int3(xy, 0)).xyz;
        return;
    }
    float4 q = float4(1) - ov.b;
    float total = q.x + q.y + q.z + q.w;
    q = total > 0.0 ? q / total : float4(0.25);
    ow = float4(0); s = float3(0);
    for (uint j = 0; j < 4; ++j) {
        uint4 v = g.samples2[(edge - 1u) * 4u + j];
        ow += q[j] * float4(unpackHalf2(v.x), unpackHalf2(v.y));
        s += q[j] * float3(unpackHalf2(v.z), unpackHalf2(v.w).x);
    }
}

#endif
[shader("compute")]
[numthreads(8, 8, 1)]
void csComposite(uint3 tid : SV_DispatchThreadID, uint3 gid : SV_GroupID) {
    bool first = g.step == 0u, last = g.step + 1u == g.count;
    bool sparse = (g.flags & LOCAL) != 0u;
    uint2 xy = tid.xy;
    uint2 groups = (g.extent + 7u) / 8u;
    if (sparse && !first && !last) {
        uint index = g.tiles[groups.x * groups.y + g.firstTile + gid.x];
        xy = uint2(index % groups.x, index / groups.x) * 8u + tid.xy % 8u;
    }
    uint i = xy.y * g.extent.x + xy.x;
    uint slot = i;
    bool held = false;
    if (sparse) {
        uint block = g.tiles[(xy.y / 8u) * groups.x + xy.x / 8u];
        held = block == 0u;
        slot = held ? 0u : (block - 1u) * 64u + (xy.y % 8u) * 8u + xy.x % 8u;
        // The first use is a whole-slot Write, including partial groups at the frame edge.
        if (first && ((!held && any(xy >= g.extent)) || (g.active == 0u && all(xy == 0u))))
            g.runs[slot] = (Run)0;
    }
    if (any(xy >= g.extent)) return;
#ifndef MODE_pair
    if (first && (g.flags & IDS) != 0u) {
        uint id = 0u;
        if ((g.flags & HAS_OVERLAY) != 0u) id = g.overlayIds.Load(int3(xy, 0));
        if (id == 0u && (g.flags & HAS_VIEW) != 0u) id = g.viewIds.Load(int3(xy, 0));
        g.ids[i] = id;
    }
#endif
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
#ifndef HELD
    run.closed = float4(0);
    run.overlay = raw;
#endif
    if (held) {
        // All inputs hold here. Keep the order of additions, even across repeated views.
        for (uint j = 1u; j < g.count; ++j) {
            run.ow += ow;
            run.s += float4(s, 1);
        }
    } else if (!first) {
        Run prev = g.runs[slot];
#ifdef HELD
        run.ow = prev.ow + ow;
        run.s = prev.s + float4(s, 1);
#else
        run.closed = prev.closed;
        if (any(prev.overlay != raw)) {
            run.closed.xyz += (prev.s.w / float(g.count)) * closeRun(prev.ow, prev.s, unpackOverlay(prev.overlay));
        } else {
            run.ow = prev.ow + ow;
            run.s = prev.s + float4(s, 1);
        }
#endif
    }
#ifdef MODE_pair
    second(xy, ov, ow, s);
    run.ow += ow;
    run.s += float4(s, 1);
    g.runs[slot] = run;
#else
    if (last) {
#ifdef HELD
        float3 color = float3(0) + (run.s.w / float(g.count)) * closeRun(run.ow, run.s, ov);
#else
        float3 color = run.closed.xyz + (run.s.w / float(g.count)) * closeRun(run.ow, run.s, ov);
#endif
        g.picture[xy] = float4(color, 1);
    } else {
        g.runs[slot] = run;
    }
#endif
}
