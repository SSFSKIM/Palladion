// Exact transparency by front-to-back depth peeling with a per-sample (depth, draw_id) key.
//
// Order: a fragment is in front of another when its depth is nearer (reversed Z: greater), or the depths are
// equal and its (draw id, sub-id) is higher (later content paints over earlier content). Layer n is, per sample, the frontmost
// fragment strictly behind layer n-1's key. Depth is the shader's own per-sample depth (scene.slang, DepthPlane),
// written through SV_Depth, so the value the depth test keeps is bit-identical to the value the next pass
// recomputes for the same fragment. The depth test (GreaterEqual, write) keeps the nearest eligible fragment and,
// among equal depths, the last one rasterised, which is the highest (draw id, sub-id) because draws are submitted
// in draw-id order and sub-ids ascend inside a draw. Fragments with the same draw id and sub-id that coincide in
// depth collapse into one layer.
#pragma once
#include "scene.slang"

struct PeelParams {
    Texture2DMS<float> opaqueDepth;
    Texture2DMS<float> prevDepth;   // key/full passes: previous layer's depth (1 = nearest before layer 0); shade pass: this layer's
    Texture2DMS<uint2> key;         // (draw id, sub-id). key/full passes: previous layer's (0xFFFF,0xFFFF before layer 0); shade pass: this layer's
};
ParameterBlock<PeelParams> gPeel;

bool peelEligible(float z, uint id, uint sub, int2 p, int s) {
    if (z < loadMS(gPeel.opaqueDepth, p, s)) return false;          // behind the opaque surface
    float pz = loadMS(gPeel.prevDepth, p, s);
    uint2 pk = loadMS(gPeel.key, p, s);
    return z < pz || (z == pz && (id < pk.x || (id == pk.x && sub < pk.y)));   // strictly behind the previous layer
}

struct LayerOut {
    float4 scene : SV_Target0;     // RGBA16F layer colour, scene-referred, premultiplied
    float4 display : SV_Target1;   // RGBA16F layer colour, display-referred, premultiplied
    uint2 key : SV_Target2;        // RG16Uint (draw id, sub-id)
    float depth : SV_Depth;
};

// Plain depth peeling: one geometry pass per layer, shaded at sample rate.
[shader("fragment")]
LayerOut fsPeelFull(VSOut i, bool front : SV_IsFrontFace, uint s : SV_SampleIndex) {
    float2 ems = fwidth(i.uv);
    DepthPlane dp = depthPlane(i.clip);
    int2 p = int2(i.pos.xy);
    float z = sampleDepth(dp, p, int(s));
    if (!peelEligible(z, i.drawIdx, subIdOf(i.aux), p, int(s))) discard;
    Shaded sh = shadeFragment(surfaceOf(i), front, ems);
    LayerOut o;
    o.scene = sh.scene;
    o.display = sh.display;
    o.key = uint2(i.drawIdx, subIdOf(i.aux));
    o.depth = z;
    return o;
}

// Key pre-pass: the same selection without shading.
struct KeyOut {
    uint2 key : SV_Target0;
    float depth : SV_Depth;
};
[shader("fragment")]
KeyOut fsPeelKey(VSOut i, uint s : SV_SampleIndex) {
    DepthPlane dp = depthPlane(i.clip);
    int2 p = int2(i.pos.xy);
    float z = sampleDepth(dp, p, int(s));
    if (!peelEligible(z, i.drawIdx, subIdOf(i.aux), p, int(s))) discard;
    KeyOut o;
    o.key = uint2(i.drawIdx, subIdOf(i.aux));
    o.depth = z;
    return o;
}

// Shading pass after the key pre-pass: pixel-rate shading, no depth test. A fragment owns the samples whose key
// is its (draw id, sub-id) and whose stored depth is its own depth there. The two depths come from two different
// shaders (sample-rate and pixel-rate), so they agree to rounding, not bit for bit: the match allows 16 ulp. Two
// fragments with one key closer than that at a sample (a fold of one surface seen edge-on) both match, and the
// later one is kept, where plain peeling keeps the nearer one.
struct ShadeOut {
    float4 scene : SV_Target0;
    float4 display : SV_Target1;
    uint mask : SV_Coverage;
};
[shader("fragment")]
ShadeOut fsPeelShade(VSOut i, bool front : SV_IsFrontFace) {
    float2 ems = fwidth(i.uv);
    DepthPlane dp = depthPlane(i.clip);
    int2 p = int2(i.pos.xy);
    uint m = 0;
    for (int s = 0; s < S3_SAMPLES; ++s) {
        float z = sampleDepth(dp, p, s), stored = loadMS(gPeel.prevDepth, p, s);
        uint2 k = loadMS(gPeel.key, p, s);
        if (k.x == i.drawIdx && k.y == subIdOf(i.aux) && abs(z - stored) <= 1.9e-6 * max(z, stored)) m |= 1u << uint(s);
    }
    ShadeOut o;
    o.scene = float4(0);
    o.display = float4(0);
    o.mask = m;
    if (m != 0) {
        Shaded sh = shadeFragment(surfaceOf(i), front, ems);
        o.scene = sh.scene;
        o.display = sh.display;
    }
    return o;
}
