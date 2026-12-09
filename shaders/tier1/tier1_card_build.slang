// Tier 1's A-buffer build of cards (variant abuf_px_cs; tier1_card.slang, tier1_abuf.slang). A module
// of its own: its entry points read gCard, which the mesh build's do not bind.
#include "tier1_card.slang"
#include "tier1_abuf.slang"

// A fragment that stores nothing (cardLayerKept) adds no node: it would composite to nothing and is no entity (FD5).
void buildCard(CardVSOut i, bool front, uint coverage, DepthPlane dp, float4 d) {
    int2 p = int2(i.pos.xy);
    uint draw = gCard.glyphs[i.glyph].meta.x;
    uint m = buildMask(p, draw, coverage, dp);
    if (m == 0) return;
    float4 c = cardColour(i.glyph, i.local, d, i.world, front);
    if (!cardLayerKept(c)) return;
    buildWrite(p, (draw << 16) | gCard.glyphs[i.glyph].meta.y, c, dp, m);
}

// Vulkan: pixel-rate, once per fragment.
[shader("fragment")]
void fsCardBuild(CardVSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) {
    DepthPlane dp = depthPlane(i.clip, float2(gScene.step.size.xy));
    float4 d = float4(ddx(i.local), ddy(i.local));
    buildCard(i, front, coverage, dp, d);
}

// Metal: the node is written by the first covered sample only (tier1_build.slang's fsBuildGated).
[shader("fragment")]
void fsCardBuildGated(CardVSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage, uint sid : SV_SampleIndex) {
    DepthPlane dp = depthPlane(i.clip, float2(gScene.step.size.xy));
    float4 d = float4(ddx(i.local), ddy(i.local));
    // K6.d E1 (measurement only): S3's order, the gate before the atomic.
    int2 p = int2(i.pos.xy);
    uint draw = gCard.glyphs[i.glyph].meta.x;
    uint m = buildMask(p, draw, coverage, dp);
    if (m == 0) return;
    float4 c = cardColour(i.glyph, i.local, d, i.world, front);
    if (!cardLayerKept(c)) return;
    if (sid != firstCoveredSample(coverage)) return;
    buildWrite(p, (draw << 16) | gCard.glyphs[i.glyph].meta.y, c, dp, m);
}
