#ifdef VIEW_GLASS
#include "draw_code.slang"
#endif
#ifdef VIEW_REQUESTED_LINKS
#include "request_count.slang"
#endif
// The A-buffer build of variant abuf_px_cs (tier1_opaque.slang states the whole path), shared by its
// two build modules: tier1_build (meshes) and tier1_card_build (cards, tier1_card.slang).
#pragma once
#include "tier1_list.slang"



// Whether a translucent sample at depth zs of draw `draw` lies in front of the opaque surface at
// that sample: nearer (reversed Z: greater), or at equal depth the later draw (snapshot.fbs: at equal
// depth the later draw is in front). The one comparison between the two kinds of surface: the
// resolve puts the opaque surface behind every fragment the build kept.
bool inFrontOfOpaque(float zs, uint draw, int2 p, int s) {
#ifdef VIEW_GLASS
    const float code = loadMS(gBuild.opaqueDraw, p, s).w;
    uint od = code == 0.0 ? 0u : drawOf(code) + 1u;
#else
    uint od = loadMS(gBuild.opaqueDraw, p, s);
#endif
    float zo = loadMS(gBuild.opaqueDepth, p, s);
    if (od == 0u) return zo == 0.0;  // elsewhere the view is not drawn: engine.surfaces.wide's `open`
#ifdef VIEW_IDS
    return zs > zo || (zs == zo && draw > drawn(od));
#else
    return zs > zo || (zs == zo && draw + 1u > od);
#endif
}

// The samples of `coverage` at pixel p where a fragment of `draw` with depth plane dp is in front of
// the opaque surface.
uint buildMask(int2 p, uint draw, uint coverage, DepthPlane dp) {
    float zc = depthAt(dp, float2(p) + 0.5);
    uint m = 0;
    for (int s = 0; s < 4; ++s) {
        float zs = sampleDepthAt(zc, dp.slope, uint(s));
        if (((coverage >> uint(s)) & 1u) != 0 && inFrontOfOpaque(zs, draw, p, s)) m |= 1u << uint(s);
    }
    return m;
}

#ifdef VIEW_PLACES
#include "place_build.slang"
#ifdef VIEW_AIR
#include "air.slang"
BodyAt* viewBodies() { return (BodyAt*)((uint64_t*)gScene.meshes + ((AirHead*)(gScene.step + 1))->bodies); }
#endif
void buildWrite(int2 p, uint key, float4 c, DepthPlane dp, uint m) {
    uint alpha = f2h(c.a);
    if (alpha == 0u) return;
    const float z = depthAt(dp, float2(p) + 0.5);
    float3 straight = c.rgb / h2f(alpha);
#ifdef VIEW_AIR
    // As see_through.slang's keepSeen.
    AirHead* air = (AirHead*)(gScene.step + 1);
    const AirSum before = airSum(air, float2(p) + 0.5, airDistance(air, z));
    if (displayReferred(key >> 16)) straight = airOnShown(air, before).over(straight);
    else {
        const AirFragment a = throughFragment(airOver(before), straight, h2f(alpha));
        const uint other = packOpacity(a.opacity);
        const float behind = z - abs(z) * 0x1p-20;
        if (other != 0u) keepFragment(p, uint4(air->own << 16 | other | m, asuint(behind), packSlopes(behind, dp.slope), packLight(a.other)));
        alpha = f2h(h2f(alpha) * a.share), straight = a.colour;
        if (alpha == 0u) return;
    }
#endif
    uint fine, light;
    packCardLight(straight, fine, light);
    keepFragment(p, uint4((key & 0xffff0000u) | fine | kCard | m, asuint(z), (key & 0xffffu) | alpha << 16, light));
}
#else
// Appends the node of a fragment (key, premultiplied colour c) at the samples m of pixel p.
void buildWrite(int2 p, uint key, float4 c, DepthPlane dp, uint m) {
#ifdef VIEW_REQUESTED_LINKS
    uint pixels = gScene.step[0].size.x * gScene.step[0].size.y;
    countRequest(gBuild.heads + pixels, uint(p.y) * gScene.step[0].size.x + uint(p.x));
#endif
    uint idx = takeNode();
    if (idx == 0) return;  // out of nodes: counter[1] shows the overflow
    uint cell = uint(p.y) * gScene.step[0].size.x + uint(p.x);
    uint prev = gBuild.heads[cell].exchange(idx);
#ifdef VIEW_COUNT_LINKS
    gBuild.heads[gScene.step[0].size.x * gScene.step[0].size.y + cell].add(1u);
#endif
    uint b = (idx - 1u) * 8u;
    gBuild.nodes[b + 0] = prev;
    gBuild.nodes[b + 1] = asuint(depthAt(dp, float2(p) + 0.5));
    gBuild.nodes[b + 2] = asuint(dp.slope.x);
    gBuild.nodes[b + 3] = asuint(dp.slope.y);
    gBuild.nodes[b + 4] = key;
    gBuild.nodes[b + 5] = packHalf2(c.r, c.g);
    gBuild.nodes[b + 6] = packHalf2(c.b, c.a);
    gBuild.nodes[b + 7] = m;
}
#endif
