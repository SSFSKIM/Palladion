// Runs layers.slang on cases a test states (cpp/render/light/tests/layers_gpu_test.cpp).
#include "layers.slang"

struct Case {
    float3 position;
    float metal;
    float3 normal;
    float roughness;
    float3 eye;
    float anisotropy;
    float3 base;
    float coat;
    float3 along;
    float coatRoughness;
    float3 coatNormal;
    float sheenRoughness;
    float3 sheen;
    uint pad;
    Lamp lamp;
};
struct Result {
    float4 own;    // what the surface's own gloss sends of the lamp; w: what is left for it under the layers
    float4 above;  // what the layers send; w: what is left for the coat under the sheen
    float4 back;   // in red: what one bounce of its own gloss sends back of an even light, its bounces, what the coat does with
                   // all of its bounces, and what the sheen does
    float4 even;   // the lobe that stands for its own gloss: the ways to its middle, and the length of its mean direction
};
struct Push {
    Case* cases;
    Result* results;
    uint4* lobes;
    DrawnCell* drawn;
    uint count, pad;
};
[[vk::push_constant]] ConstantBuffer<Push> gCases;

[shader("compute")]
[numthreads(64, 1, 1)]
void csLayers(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gCases.count) return;
    const Case c = gCases.cases[t.x];
    const LobeTableAt table = { gCases.lobes };
    const float3 n = normalize(c.normal);
    Layers y;
    y.coat = c.coat, y.coatRoughness = c.coatRoughness, y.coatNormal = normalize(c.coatNormal);
    y.sheen = c.sheen, y.sheenRoughness = c.sheenRoughness, y.anisotropy = c.anisotropy, y.turns = 0.0, y.apart = 0.0;
    y.along = normalize(c.along - n * dot(n, c.along));
    const Scattering s = drawnOut(metalRough(c.base, c.metal, c.roughness, float3(0.0), c.position, n, normalize(c.eye - c.position), 1.0), y);
    Lobe lobe = lobeOf(s, table);
    if (s.widthAlong > 0.0) lobe = drawnLobe(s, gCases.drawn);
    Over over = layersOver(s, y);
    shapeLobe(over.coatLobe, over.coat, table);
    Result r;
    const LampLight light = lampLight<kLampAll>(s, lobe, c.lamp);
    r.own = float4(light.cosine > 0.0 ? light.mirroredPart() : 0.0, over.under);
    r.above = float4(layersLight<kLampAll>(over, s, c.lamp, pointOn()), over.between);
    r.back = float4(lobe.reflected.x, lobe.bounces.x, over.coatLobe.reflected.x * over.coatLobe.bounces.x, over.fibres.reflected.x);
    // The lobe's middle: where the rows send (0, 0, 1).
    r.even = float4(normalize(cross(lobe.row0, lobe.row1)), lobe.mean);
    gCases.results[t.x] = r;
}
