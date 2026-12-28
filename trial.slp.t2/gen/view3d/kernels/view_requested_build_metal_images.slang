#define VIEW_IMAGES
#define VIEW_REQUESTED_LINKS
#define VIEW_WHOLE_LAMPS
// Tier 1's A-buffer build of meshes (variant abuf_px_cs; tier1_opaque.slang states the whole path).
#include "tier1_geometry.slang"
#include "tier1_abuf.slang"

// Leaves by `return`, never `discard` (rhi.h: no storage write after discard).
[ForceInline]
void buildNode<let NL : int>(VSOut i, bool front, uint coverage, DepthPlane dp) {
    if (culled(i.faces, front)) return;
    if (isCut(chunkAt(i.triangle).looks)) coverage &= coverAt(i.triangle, i.pos);
    int2 p = int2(i.pos.xy);
    uint m = buildMask(p, i.draw, coverage, dp);
    if (m == 0) return;
    buildWrite(p, i.draw << 16, shade<NL>(i, front), dp, m);  // a mesh has no sub-elements
}

// Per light count (tier1_geometry.slang, kLightsSpecialised), two entry points: fsBuild<suffix> for
// Vulkan, pixel-rate, once per fragment; fsBuildGated<suffix> for Metal, where Apple GPUs run a
// multisampled fragment function once per covered sample from its first device atomic on (S3 F3), so
// the node is written by the first covered sample only (rhi.h). No suffix: the step's count, looped.
#define T1_BUILD(SUFFIX, NL) \
    [shader("fragment")] void fsBuild##SUFFIX(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) { \
        DepthPlane dp = depthPlane(i.clip, float2(gScene.step[0].size.xy)); \
        buildNode<NL>(i, front, coverage, dp); \
    } \
    [shader("fragment")] void fsBuildGated##SUFFIX(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage, \
                                                   uint sid : SV_SampleIndex) { \
        DepthPlane dp = depthPlane(i.clip, float2(gScene.step[0].size.xy)); \
        if (sid != firstCoveredSample(coverage)) return; \
        buildNode<NL>(i, front, coverage, dp); \
    }
T1_BUILD(, kLightsDynamic)
T1_BUILD(L0, 0)
T1_BUILD(L1, 1)
T1_BUILD(L2, 2)
