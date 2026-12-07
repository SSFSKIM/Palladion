// The A-buffer build passes with the forward shading done in half precision (renderer option halfShading,
// `s3 render --half`): an experiment in what binary16 arithmetic buys. Everything that decides order or coverage
// stays binary32 (positions, the depth plane, the opaque-depth test, the key); the shading arithmetic (directions,
// dot products, GGX, Fresnel, sky, colour, premultiplication) runs in half, and the colour is packed from the half
// values directly (the float build rounds its binary32 colour to half when it packs the node).
//
// Two rules keep binary16 safe on every backend (each was a failure on the L4 first): denominators are clamped to the
// smallest normal half (2^-14), not below, since 1/x of a smaller value overflows; and a product that can overflow
// is bounded with min(), because Vulkan lets the compiler reassociate it.
// GGX's D term uses the form 1 - (n.h)^2 = |n x h|^2 (Filament's mediump formulation): written as
// a2 / (pi * ((n.h)^2 (a2 - 1) + 1)^2) it cancels catastrophically in binary16 near the highlight. D is clamped to the
// largest half (65504), which a binary32 D exceeds only for alpha below about 0.004; W-3d's lit translucent draws have
// alpha = 0.1225.
#include "abuffer.slang"

static const half kHalfMax = half(65504.0);
static const half kPiH = half(3.14159265);

half ggxDHalf(half3 n, half3 h, half nh, half a) {
    half3 nxh = cross(n, h);
    half k = a / (dot(nxh, nxh) + (nh * a) * (nh * a));
    return min(k * k * (half(1.0) / kPiH), kHalfMax);
}
half smithVHalf(half nv, half nl, half a) {
    half a2 = a * a;
    half gv = nl * sqrt(nv * nv * (half(1.0) - a2) + a2);
    half gl = nv * sqrt(nl * nl * (half(1.0) - a2) + a2);
    return half(0.5) / max(gv + gl, half(6.103515625e-5));   // the smallest normal half, so that 1 / eps is finite
}

// Same result layout as shadeFragment (scene.slang), in half: the premultiplied colour of the one domain it belongs to.
half4 shadeFragmentHalf(Surface i, bool frontFacing, float2 emsPerPixel, out bool display) {
    DrawRec d = gScene.draws[i.drawIdx];
    float alpha = d.baseColor.a;
    half3 rgb;
    if (d.meta.x == kKindText) {
        alpha *= slugRender(gScene.slugCurves, gScene.slugBands, i.uv, emsPerPixel, gScene.glyphs[i.aux & 0xFFFFu]);
        rgb = half3(d.baseColor.rgb);
    } else if ((d.meta.y & kFlagUnlit) != 0) {
        rgb = half3(d.baseColor.rgb);
    } else {
        half3 n = half3(normalize(i.nrm));   // binary32: an interpolated normal can be short enough that |n|^2 underflows binary16 (NaN)
        if (!frontFacing) n = -n;
        half3 v = normalize(half3(gScene.step.cameraPos.xyz - i.worldPos));   // the difference of positions stays binary32
        half3 l = half3(gScene.step.lightDir.xyz);
        half3 h = normalize(v + l);
        half nl = saturate(dot(n, l));
        half nv = max(dot(n, v), half(1e-4));
        half nh = saturate(dot(n, h));
        half vh = saturate(dot(v, h));
        half r = half(d.emissiveRough.a);
        half a = max(r * r, half(0.002));
        half x = half(1.0) - vh, x2 = x * x;
        half f = half(0.04) + half(0.96) * (x2 * x2 * x);
        // Overflow-safe under any reassociation: Vulkan assumes AllowReassoc/AllowRecip for operations not decorated
        // NoContraction (Vulkan spec, "Precision and Operation of SPIR-V Instructions"), and the L4's compiler reorders
        // D * F * (V * n.l) so that D * V overflows binary16 (inf * (n.l = 0) = NaN: 2,122 black pixels on W-3d).
        // min() is a barrier no reassociation crosses; V * n.l <= 0.5 / alpha holds exactly, so it changes nothing else.
        half visNl = min(smithVHalf(nv, nl, a) * nl, half(0.5) / a);
        half specNl = ggxDHalf(n, h, nh, a) * f * visNl;
        const half3 sun = half3(3.0, 2.9, 2.7);
        half3 sky = lerp(half3(0.10, 0.09, 0.08), half3(0.35, 0.45, 0.60), n.z * half(0.5) + half(0.5));
        rgb = half3(d.baseColor.rgb) * (sun * nl * (half(1.0) - f) / kPiH + sky) + sun * specNl;
    }
    display = (d.meta.y & kFlagDisplayReferred) != 0;
    half ha = half(alpha);
    if (display) return half4(rgb * ha, ha);
    return half4((rgb + half3(d.emissiveRough.rgb)) * ha, ha);
}

uint packHalf2H(half a, half b) { return uint(bit_cast<uint16_t>(a)) | (uint(bit_cast<uint16_t>(b)) << 16); }

[shader("fragment")]
void fsABuildSampleHalf(VSOut i, bool front : SV_IsFrontFace, uint s : SV_SampleIndex) {
    float2 ems = fwidth(i.uv);
    DepthPlane dp = depthPlane(i.clip);
    int2 p = int2(i.pos.xy);
    float z = sampleDepth(dp, p, int(s));
    if (z < loadMS(gABuf.opaqueDepth, p, int(s))) return;
    bool display;
    half4 c = shadeFragmentHalf(surfaceOf(i), front, ems, display);
    uint idx = gABuf.counter[0].add(1) + 1;
    if (idx >= gScene.step.limits.x) return;
    uint cell = (uint(p.y) * gScene.step.size.x + uint(p.x)) * 4 + s;
    uint prev = gABuf.heads[cell].exchange(idx);
    uint b = idx * 5;
    gABuf.nodes[b + 0] = prev;
    gABuf.nodes[b + 1] = asuint(z);
    gABuf.nodes[b + 2] = (i.drawIdx << 16) | subIdOf(i.aux);
    gABuf.nodes[b + 3] = packHalf2H(c.r, c.g);
    gABuf.nodes[b + 4] = packHalf2H(c.b, c.a);
}

[shader("fragment")]
void fsABuildPixelHalf(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) {
    float2 ems = fwidth(i.uv);
    DepthPlane dp = depthPlane(i.clip);
    int2 p = int2(i.pos.xy);
    float zc = depthAt(dp, float2(p) + 0.5);
    float2 dz = dp.slope;
    uint m = 0;
    for (int s = 0; s < 4; ++s) {
        float zs = planeSample(zc, dz, s);
        if (((coverage >> uint(s)) & 1u) != 0 && zs >= loadMS(gABuf.opaqueDepth, p, s)) m |= 1u << uint(s);
    }
    if (m == 0) return;
    bool display;
    half4 c = shadeFragmentHalf(surfaceOf(i), front, ems, display);
    uint idx = gABuf.counter[0].add(1) + 1;
    if (idx >= gScene.step.limits.x) return;
    uint cell = uint(p.y) * gScene.step.size.x + uint(p.x);
    uint prev = gABuf.heads[cell].exchange(idx);
    uint b = idx * 8;
    gABuf.nodes[b + 0] = prev;
    gABuf.nodes[b + 1] = asuint(zc);
    gABuf.nodes[b + 2] = asuint(dz.x);
    gABuf.nodes[b + 3] = asuint(dz.y);
    gABuf.nodes[b + 4] = (i.drawIdx << 16) | subIdOf(i.aux);
    gABuf.nodes[b + 5] = packHalf2H(c.r, c.g);
    gABuf.nodes[b + 6] = packHalf2H(c.b, c.a);
    gABuf.nodes[b + 7] = m;
}
