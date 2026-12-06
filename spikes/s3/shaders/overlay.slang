// Screen overlay stand-in for Tier 0 (the production overlay comes from the 2D rasteriser S1 chose):
// rectangles and Slug glyphs in pixel space, flattened in sRGB-encoded values, plus the overlay's alpha at
// each 3D sample position.
#include "scene.slang"

struct OverlayItem {
    float4 rect;     // x0, y0, x1, y1 in pixels of the 1080p reference raster, y down
    float4 color;    // straight display-linear RGB, opacity
    float4 uv;       // em coords at bottom-left (x0,y1) and top-right (x1,y0)
    uint4 meta;      // x = glyph record index or 0xFFFFFFFF, y = entity id
};
struct OverlayParams {
    StructuredBuffer<OverlayItem> items;
};
ParameterBlock<OverlayParams> gOv;

static const float2 kSampleOffset[4] = { float2(-0.125, -0.375), float2(0.375, -0.125), float2(-0.375, 0.125), float2(0.125, 0.375) };

struct OvOut {
    float4 pos : SV_Position;
    nointerpolation uint item : ITEM;
};

float4 scaledRect(OverlayItem it) { return it.rect * gScene.step.misc.y; }

// expand = 1: the quad is grown to whole pixels (the colour pass computes area coverage itself).
// expand = 0: the exact rectangle (the sample pass lets the rasteriser decide which sample positions are inside).
OvOut overlayVertex(uint vid, uint iid, float expand) {
    float4 r = scaledRect(gOv.items[iid]);
    float2 lo = lerp(r.xy, floor(r.xy), expand), hi = lerp(r.zw, ceil(r.zw), expand);
    float2 c = float2(((vid == 1) || (vid == 2) || (vid == 4)) ? 1.0 : 0.0, ((vid == 2) || (vid == 4) || (vid == 5)) ? 1.0 : 0.0);
    float2 px = lerp(lo, hi, c);
    OvOut o;
    o.pos = float4(px.x / float(gScene.step.size.x) * 2.0 - 1.0, 1.0 - px.y / float(gScene.step.size.y) * 2.0, 0.0, 1.0);
    o.item = iid;
    return o;
}
[shader("vertex")]
OvOut vsOverlayColor(uint vid : SV_VulkanVertexID, uint iid : SV_VulkanInstanceID) { return overlayVertex(vid, iid, 1.0); }
[shader("vertex")]
OvOut vsOverlaySample(uint vid : SV_VulkanVertexID, uint iid : SV_VulkanInstanceID) { return overlayVertex(vid, iid, 0.0); }

float2 overlayEm(OverlayItem it, float4 r, float2 px) {
    float2 t = (px - r.xy) / (r.zw - r.xy);
    return float2(lerp(it.uv.x, it.uv.z, t.x), lerp(it.uv.w, it.uv.y, t.y));
}
float3 srgbEncode(float3 c) { return lerp(c * 12.92, 1.055 * pow(c, float3(1.0 / 2.4)) - 0.055, float3(c > float3(0.0031308))); }

// Colour pass: premultiplied sRGB-encoded colour with full 2D coverage. Blend: src + dst * (1 - src.alpha).
[shader("fragment")]
float4 fsOverlayColor(OvOut i) : SV_Target0 {
    OverlayItem it = gOv.items[i.item];
    float4 r = scaledRect(it);
    float2 px = i.pos.xy;
    float2 em = overlayEm(it, r, px);
    float2 ems = abs(float2(it.uv.z - it.uv.x, it.uv.w - it.uv.y) / (r.zw - r.xy));   // em per pixel: constant over the item
    float cov;
    if (it.meta.x != 0xFFFFFFFFu) {
        cov = slugRender(gScene.slugCurves, gScene.slugBands, em, ems, gScene.glyphs[it.meta.x]);
    } else {
        float2 c = saturate(min(px + 0.5, r.zw) - max(px - 0.5, r.xy));               // exact area of rectangle ∩ pixel
        cov = c.x * c.y;
    }
    float a = it.color.a * cov;
    return float4(srgbEncode(it.color.rgb) * a, a);
}

// Sample pass into R8Unorm 4x: the overlay's alpha at each 3D sample position. Rectangles: pixel-rate, the
// rasteriser's coverage is the point test. Glyphs: sample-rate, Slug evaluated at the sample position with a
// 1/64-pixel footprint (a point test of the outline).
[shader("fragment")]
float4 fsOverlaySample(OvOut i, uint s : SV_SampleIndex) : SV_Target0 {
    OverlayItem it = gOv.items[i.item];
    float4 r = scaledRect(it);
    float a = it.color.a;
    if (it.meta.x != 0xFFFFFFFFu) {
        float2 px = floor(i.pos.xy) + 0.5 + kSampleOffset[s];
        float2 ems = abs(float2(it.uv.z - it.uv.x, it.uv.w - it.uv.y) / (r.zw - r.xy)) / 64.0;
        a *= slugRender(gScene.slugCurves, gScene.slugBands, overlayEm(it, r, px), ems, gScene.glyphs[it.meta.x]);
    }
    return float4(a, 0.0, 0.0, a);
}
