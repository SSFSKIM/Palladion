#define VIEW_IMAGES
#define VIEW_UNDER
// Tier 1's shared path (C1 FD10, gate K6.a): the opaque forward pass at 4x with reversed Z, the
// per-pixel A-buffer build, and its list resolve fused with the per-step 3D resolve in one compute
// pass (the variant `abuf_px_cs`: S3's `abufpix+cs+nc`, spike/s3 at 516e22b, findings F3). The
// output is contract Y10 (palladion/render/tier1/tier1.h).
//
// A 3D sample s of a pixel resolves front to back with one transmittance T over every layer (root
// I4): a DisplayReferred layer adds T x its premultiplied display-linear colour to O; a
// SceneReferred layer adds T x its premultiplied radiance to S and T x its alpha to W; the opaque
// surface ends the stack the same way with alpha 1; where nothing opaque is drawn the background,
// display-referred, adds T x its colour to O. So o_s = O, a_s = 1 - W and (1 - a_s) L_s = S in root
// I4's terms: the background is never light, and scene content over it is tone-mapped on its own
// coverage (FD10's reading). Radiance is pre-exposed: every scene-referred value here is radiance
// in nits times 1 / (1.2 x 2^EV100), scaled on the CPU, so halves hold it and the composite's view
// transform takes it as is.
//
// Every value a target or the unresolved-sample store keeps is rounded to half here (half16.slang,
// nearest even), so no store rounds it again and the arithmetic is the same on every device and
// in any later variant that keeps the values in registers.
//
// This module: the opaque pass.
#include "tier1_geometry.slang"

// ---- opaque pass ------------------------------------------------------------------------------

struct OpaqueOut {
    float4 color : SV_Target0;  // rgba16f
};

[ForceInline]
OpaqueOut opaque<let NL : int>(VSOut i, bool front) {
    Look d = lookAt(i);
    d.base.rgb = surfaceColour(d, i.value);
    wearAt(d, i);
    holdMaterial(d);
    if (culled(i.faces, front)) discard;
    if (drawOf(gScene.nearest.Load(int3(int2(i.pos.xy), 0)).y) == i.draw) discard;
    OpaqueOut o;
    if ((d.meta.x & kFlagDisplay) != 0) o.color = float4(roundHalf3(d.base.rgb), ownLight(d.meta.x) ? 1.0 : 0.0);
    else o.color = float4(roundHalf3(sceneRadiance<NL>(d, i.world, i.nrm, front)), 1.0);
    o.color.a = drawCode(i.draw, (d.meta.x & (kFlagDisplay | kFlagGlass)) == kFlagDisplay);
    return o;
}

// One entry point per light count (tier1_geometry.slang, kLightsSpecialised): fsOpaque loops over the
// step's count, fsOpaqueL<n> is compiled for n lights.
#define T1_OPAQUE(NAME, NL) \
    [shader("fragment")] OpaqueOut NAME(VSOut i, bool front : SV_IsFrontFace) { return opaque<NL>(i, front); }
T1_OPAQUE(fsOpaque, kLightsDynamic)
T1_OPAQUE(fsOpaqueL0, 0)
T1_OPAQUE(fsOpaqueL1, 1)
T1_OPAQUE(fsOpaqueL2, 2)


struct CutOut {
    float4 color : SV_Target0;
    uint cover : SV_Coverage;
};
[shader("fragment")]
CutOut fsCut(VSOut i, bool front : SV_IsFrontFace) {
    CutOut o;
    o.cover = coverAt(i.triangle, i.pos);
    if (o.cover == 0u) discard;
    const OpaqueOut c = opaque<kLightsDynamic>(i, front);
    o.color = c.color;
    return o;
}

#include "draw_code.slang"
