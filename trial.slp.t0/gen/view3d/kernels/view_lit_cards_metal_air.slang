#define VIEW_AIR
#define VIEW_IDS
#define VIEW_PLACES
#define VIEW_LIT_THROUGH
// Tier 1's A-buffer build of cards (variant abuf_px_cs; tier1_card.slang, tier1_abuf.slang). A module
// of its own: its entry points read gCard, which the mesh build's do not bind.
#include "tier1_card.slang"
#include "tier1_abuf.slang"

// A fragment that stores nothing (cardLayerKept) adds no node: it would composite to nothing and is no entity (FD5).
// Its depth is the card's plane's (tier1_card.slang's cardDepth), as a depth plane at the pixel's
// centre, which buildMask and buildWrite evaluate there exactly (an offset of 0).
void buildCard(CardVSOut i, bool front, uint coverage) {
    int2 p = int2(i.pos.xy);
    uint draw = gCard.glyphs[i.glyph].meta.x;
    float3 z = cardDepth(draw, p);
    DepthPlane dp;
    dp.at = float3(float2(p) + 0.5, z.x);
    dp.slope = z.yz;
    uint m = buildMask(p, draw, coverage, dp);
    if (m == 0) return;
    CardMap cm = cardMapIn(i.xa, i.xb, i.ya, i.yb, i.wa, i.wb, i.cxy, i.cw);
    float4 c = cardColour<kLightsDynamic>(i.glyph, p, cm, i.anchor, i.world, front);  // cards are few pixels: one entry point
    if (!cardLayerKept(c)) return;
    buildWrite(p, (draw << 16) | gCard.glyphs[i.glyph].meta.y, c, dp, m);
}

// Vulkan: pixel-rate, once per fragment.
[shader("fragment")]
void fsCardBuild(CardVSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) { buildCard(i, front, coverage); }

// Metal: the node is written by the first covered sample only (tier1_build.slang's fsBuildGated).
[shader("fragment")]
void fsCardBuildGated(CardVSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage, uint sid : SV_SampleIndex) {
    if (sid != firstCoveredSample(coverage)) return;
    buildCard(i, front, coverage);
}
