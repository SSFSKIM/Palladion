// Include after the generated OCIO views. No bindings, no entry points.
// xy is full-frame; the caller guards the extent. One shutter step only.
// HAS_VIEW enables OW, S, edge and samples; HAS_OVERLAY enables the packed
// Y5 buffer. tables always starts with float4 background; LUT follows.
#pragma once
#include "../tier1/half16.slang"

// Metal reflection drops the layout of a nested struct containing handles.
// Flatten just the push ABI; the arithmetic takes the typed value on both APIs.
#define PLD_COMPOSITE_FIELDS \
    float* tables; \
    uint4* samples; \
    uint4* overlay; \
    uint2 extent; \
    uint count; \
    uint flags; \
    DescriptorHandle<Texture2D<float4>> ow; \
    DescriptorHandle<Texture2D<float4>> s; \
    DescriptorHandle<Texture2D<uint>> edge;

struct CompositeInputs {
    PLD_COMPOSITE_FIELDS
};

#define PLD_COMPOSITE_INPUTS(P) \
    CompositeInputs(P.tables, P.samples, P.overlay, P.extent, P.count, P.flags, P.ow, P.s, P.edge)

static const uint HAS_VIEW = 1u, HAS_OVERLAY = 2u;
// OCIO's generated texture helpers call a free function. The pointer is
// invocation-private, assigned immediately before each view transform.
static float* compositeTables;
float ocioTableAt(uint i) { return compositeTables[4u + i]; }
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
float3 toneMap(CompositeInputs c, float3 x) {
    if ((c.flags >> 8) == 1u) return float3(reinhardW4(x.x), reinhardW4(x.y), reinhardW4(x.z));
    compositeTables = c.tables;
    return srgbDecode(ocioViewTransform(c.flags >> 8, x));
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
float3 closeRun(CompositeInputs c, float4 ow, float4 s, OverlayRec ov) {
    if (ov.a == 1.0) return srgbDecode(ov.o);
    float m = s.w;
    float3 B = ow.xyz / m;
    if (ow.w > 0.0) B += (ow.w / m) * toneMap(c, s.xyz / ow.w);
    if (ov.a == 0.0) return B;
    return srgbDecode(ov.o + (1.0 - ov.a) * srgbEncode(B));
}

// A float4 prefix before the LUT supplies the linear background when there is no view.
void contribution(CompositeInputs c, uint2 xy, OverlayRec ov, out float4 ow, out float3 s) {
    if ((c.flags & HAS_VIEW) == 0u) {
        ow = float4(c.tables[0], c.tables[1], c.tables[2], 0);
        s = float3(0);
        return;
    }
    uint edge = c.edge.Load(int3(xy, 0));
    if (edge == 0u) {
        ow = c.ow.Load(int3(xy, 0));
        s = c.s.Load(int3(xy, 0)).xyz;
        return;
    }
    float4 q = float4(1) - ov.b;
    float total = q.x + q.y + q.z + q.w;
    q = total > 0.0 ? q / total : float4(0.25);
    ow = float4(0); s = float3(0);
    for (uint j = 0; j < 4; ++j) {
        uint4 v = c.samples[(edge - 1u) * 4u + j];
        ow += q[j] * float4(unpackHalf2(v.x), unpackHalf2(v.y));
        s += q[j] * float3(unpackHalf2(v.z), unpackHalf2(v.w).x);
    }
}

float4 compositePixel(CompositeInputs c, uint2 xy) {
    uint4 raw = uint4(0u);
    if ((c.flags & HAS_OVERLAY) != 0u) raw = c.overlay[xy.y * c.extent.x + xy.x];
    OverlayRec ov = unpackOverlay(raw);
    float4 ow;
    float3 s;
    contribution(c, xy, ov, ow, s);
    // Keep the standalone last-step arithmetic, including its zero prefix.
    return float4(float3(0) + (1.0 / float(c.count)) * closeRun(c, ow, float4(s, 1), ov), 1);
}
