// What a pixel of a stored view keeps, from its four samples' words. Every resolve ends here: pixels.slang's one thread a
// pixel, a list's four, and a long list's group.
#pragma once
#ifdef VIEW_GLASS
#include "resolve_glass.slang"
#else
static const uint kPixelWords = 20u;  // of a pixel in groupWords: four samples' words and their layers
// A sample's stack ended by its opaque surface or the background.
uint4 endSample(inout Acc acc, int2 p, uint s) {
    uint od = loadMS(gRes.opaqueDraw, p, int(s));
    float4 oc = od != 0u ? loadMS(gRes.opaqueColor, p, int(s)) : float4(0);
    return endStack(acc, od, oc.rgb, oc.a > 0.5, gScene.step[0].background.rgb);
}

// The products of a pixel whose four samples end as `words`.
void storePixel(uint4 words[4], int2 p, uint front) {
    float4 ow;
    float3 sm;
    bool differ;
    combineSamples(words[0], words[1], words[2], words[3], ow, sm, differ);
    uint edge = 0;
    if (differ) {
        uint base = bumpTakeGuarded((BumpCounter*)gRes.report, 16u);
        if (!bumpRefused(base)) {
            [ForceUnroll] for (uint s = 0; s < 4; ++s)
                [ForceUnroll] for (uint k = 0; k < 4; ++k) gRes.store[base + 4 * s + k] = words[s][k];
            edge = base / 16 + 1;
        }
    }
    gRes.outOW.Store(p, ow);
    gRes.outS.Store(p, float4(sm, 0.0));
    gRes.outEdge.Store(p, edge);
    if (gRes.entities != nullptr)
        gRes.outEntity.Store(p, front != kNoDraw ? gRes.entities[entitySlot(front)] : 0u);
    gRes.outDepth.Store(p, loadMS(gRes.opaqueDepth, p, 0));
}

#ifdef VIEW_SHADE
#include "shading.slang"
struct Entry { float* vertices; uint* indices; };
float3 fetch3(float* v, uint at) { return float3(v[at], v[at + 1], v[at + 2]); }
// The radiance at the pixel's centre of the triangle that `id` names, or its display colour.
float4 shadeId(uint id, int2 p) {
    const uint bits = uint(uint64_t(gRes.nodes)), draw = (id >> bits) - 1u, tri = id & ((1u << bits) - 1u);
    DrawRec d = gScene.draws[draw];
    if ((d.meta.x & kFlagDisplay) != 0) return float4(roundHalf3(d.base.rgb), 0.0);
    const Entry e = ((Entry*)gRes.heads)[draw];
    const uint a = 6u * e.indices[3u * tri], b = 6u * e.indices[3u * tri + 1u], c = 6u * e.indices[3u * tri + 2u];
    const float3 pa = fetch3(e.vertices, a), pb = fetch3(e.vertices, b), pc = fetch3(e.vertices, c);
    const float3 ca = mulCols(d.mvp, pa, 1.0).xyw, cb = mulCols(d.mvp, pb, 1.0).xyw, cc = mulCols(d.mvp, pc, 1.0).xyw;
    const float2 size = float2(gScene.step[0].size.xy);
    const float3 at = float3((float2(p) + 0.5) / size * float2(2.0, -2.0) + float2(-1.0, 1.0), 1.0);
    float3 w = float3(dot(cross(cb, cc), at), dot(cross(cc, ca), at), dot(cross(ca, cb), at));
    const float det = dot(ca, cross(cb, cc));
    w /= w.x + w.y + w.z;
    const float3 world = mulCols(d.model, pa * w.x + pb * w.y + pc * w.z, 1.0).xyz;
    const float3 n = fetch3(e.vertices, a + 3u) * w.x + fetch3(e.vertices, b + 3u) * w.y + fetch3(e.vertices, c + 3u) * w.z;
    const float3 nrm = (d.normal[0] * n.x + d.normal[1] * n.y + d.normal[2] * n.z).xyz;
    return float4(roundHalf3(sceneRadiance<kLightsDynamic>(d, world, nrm, det > 0.0)), 1.0);
}
void resolvePixel(int2 p) {
    uint id[4];
    [ForceUnroll] for (uint s = 0; s < 4; ++s) id[s] = loadMS(gRes.opaqueDraw, p, int(s));
    float4 c[4];
    uint4 words[4];
    uint front = kNoDraw;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        uint same = s;
        [ForceUnroll] for (int k = 3; k >= 0; --k) if (k < int(s) && id[k] == id[s]) same = uint(k);
        c[s] = float4(0);
        if (same != s) {
            [ForceUnroll] for (uint k = 0; k < 4; ++k) if (k == same) c[s] = c[k];
        } else if (id[s] != 0u) c[s] = shadeId(id[s], p);
        Acc acc = emptyAcc();
        words[s] = endStack(acc, id[s] >> uint(uint64_t(gRes.nodes)), c[s].rgb, c[s].a > 0.5, gScene.step[0].background.rgb);
        if (s == 0) front = acc.front;
    }
    storePixel(words, p, front);
}
#else
// Those of a pixel without a list.
void resolvePixel(int2 p) {
    uint4 words[4];
    uint front = kNoDraw;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        Acc acc = emptyAcc();
        words[s] = endSample(acc, p, s);
        if (s == 0) front = acc.front;
    }
    storePixel(words, p, front);
}
#endif
// Defined placeholders.
void storeNothing(int2 p) {
    gRes.outOW.Store(p, float4(0));
    gRes.outS.Store(p, float4(0));
    gRes.outEdge.Store(p, 0u);
    if (gRes.entities != nullptr) gRes.outEntity.Store(p, 0u);
    gRes.outDepth.Store(p, 0.0);
}
#endif
