// Exact transparency by front-to-back depth peeling with a per-sample (depth, draw_id) key.
//
// Order: a fragment is in front of another when its depth is nearer (reversed Z: greater), or the depths are
// equal and its draw id is higher (later draws paint over earlier ones). Layer n is, per sample, the frontmost
// fragment strictly behind layer n-1's key. The depth test (GreaterEqual, write) keeps the nearest eligible
// fragment and, among equal depths, the last one rasterised, which is the highest draw id because draws are
// submitted in draw-id order. Fragments of one draw that coincide in depth collapse into one layer.
#include "scene.slang"

struct PeelParams {
    Texture2DMS<float> opaqueDepth;
    Texture2DMS<float> prevDepth;   // previous layer's depth (cleared to 1 = nearest before layer 0)
    Texture2DMS<uint2> key;         // key/full passes: previous layer's draw id (0xFFFF before layer 0); shade pass: this layer's
};
ParameterBlock<PeelParams> gPeel;

bool peelEligible(float z, uint id, int2 p, int s) {
    if (z < loadMS(gPeel.opaqueDepth, p, s)) return false;          // behind the opaque surface
    float pz = loadMS(gPeel.prevDepth, p, s);
    uint pid = loadMS(gPeel.key, p, s).x;
    return z < pz || (z == pz && id < pid);                           // strictly behind the previous layer
}

struct LayerOut {
    float4 scene : SV_Target0;     // RGBA16F layer colour, scene-referred, premultiplied
    float4 display : SV_Target1;   // RGBA16F layer colour, display-referred, premultiplied
    uint2 key : SV_Target2;        // RG16Uint draw id
};

// Plain depth peeling: one geometry pass per layer, shaded at sample rate.
[shader("fragment")]
LayerOut fsPeelFull(VSOut i, bool front : SV_IsFrontFace, uint s : SV_SampleIndex) {
    float2 ems = fwidth(i.uv);
    if (!peelEligible(i.pos.z, i.drawIdx, int2(i.pos.xy), int(s))) discard;
    Shaded sh = shadeFragment(surfaceOf(i), front, ems);
    LayerOut o;
    o.scene = sh.scene;
    o.display = sh.display;
    o.key = uint2(i.drawIdx, 0);
    return o;
}

// Key pre-pass: the same selection without shading.
[shader("fragment")]
uint2 fsPeelKey(VSOut i, uint s : SV_SampleIndex) : SV_Target0 {
    if (!peelEligible(i.pos.z, i.drawIdx, int2(i.pos.xy), int(s))) discard;
    return uint2(i.drawIdx, 0);
}

// Shading pass after the key pre-pass: pixel-rate shading; the rasteriser's depth test (Equal against the
// layer's depth) and the key match select the samples this fragment owns.
struct ShadeOut {
    float4 scene : SV_Target0;
    float4 display : SV_Target1;
    uint mask : SV_Coverage;
};
[shader("fragment")]
ShadeOut fsPeelShade(VSOut i, bool front : SV_IsFrontFace) {
    float2 ems = fwidth(i.uv);
    int2 p = int2(i.pos.xy);
    uint m = 0;
    for (int s = 0; s < 4; ++s)
        if (loadMS(gPeel.key, p, s).x == i.drawIdx) m |= 1u << uint(s);
    Shaded sh = shadeFragment(surfaceOf(i), front, ems);
    ShadeOut o;
    o.scene = sh.scene;
    o.display = sh.display;
    o.mask = m;
    return o;
}
