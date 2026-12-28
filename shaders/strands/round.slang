// engine.strands, second: the light that has come round from strand to strand in the bodies' cells, mixed from each cell's answers to light from kWays ways
// (strands.h.slang), which were found once.
//
//   csLamp   of a lamp: from the ways next to its own, each turned onto it by the shortest way
//   csSky    of what comes from all sides: from every way; and what of it arrives by itself from beyond what is near
import palladion.gpu.push;
#include "lamp.h.slang"
struct Push {
    StrandsHead* head;
    StrandsBody* bodies;
    StrandsWork* work;
    uint2* lists;                 // kListed for each body
    uint body, lamp;
    DescriptorHandle<SamplerState> smooth;
    DescriptorHandle<RWTexture2D<float4>> to;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

float3 turnedBy(float3 x, float3 a, float3 b) {  // by the shortest turn that takes a to b
    const float3 n = cross(a, b);
    return x * dot(a, b) + cross(n, x) + n * (dot(n, x) / (1.0 + dot(a, b)));
}
static const float kBeside = 0.8;  // the cosine up to which a way is next to a lamp's

[shader("compute")]
[numthreads(64, 1, 1)]
void csLamp(uint3 t3 : SV_DispatchThreadID) {
    StrandsBody* b = g.bodies + g.body;
    StrandsWork* w = g.work + g.body;
    if (t3.x >= w->wanted) return;
    const BodyOf c = bodyOf(b->head, b->look, b->cells, g.smooth);
    const uint2 row = g.lists[g.body * kListed + t3.x];
    const uint3 cell = cellOf(row.x);
    const float3 at = askedAt(c, cell);
    const LampSeen s = lampSeen(g.head->lamp[g.lamp], mapped(b->scene, fromCells(c, at)));
    const float3 to = normalize(turned3(b->own, s.way));
    float along;
    const float3 t = mainWay(cellAt(c, at, 0u), kGuess, 4u, along);
    Answer* answers = b->answers + row.y * kWays;
    float3 much = 0.0;
    float4 ways = 0.0;
    float all = 0.0, sum = 0.0;
    [loop] for (uint k = 0; k < kWays; ++k) {
        const float3 from = g.head->ways[k].xyz;
        const float x = dot(from, to) - kBeside;
        if (x <= 0.0) continue;
        const Told a = toldOf(answers[k]);
        const float3 way = turnedBy(a.way.xyz, from, to);
        const float before = dot(a.way.xyz, t), after = dot(way, t), y = x * x * skyLuma(a.much);
        much += a.much * (x * x), all += x * x;
        ways += y * float4(way, a.way.w - before * before + after * after), sum += y;
    }
    const uint volume = b->volumes + 2u * countbits(b->lamps & ((1u << g.lamp) - 1u));
    const uint2 texel = lightTexel(cell, volume);
    g.to[texel] = float4(min(much * s.light / max(all, 1e-9), 65024.0), g.to[texel].w);
    g.to[lightTexel(cell, volume + 1u)] = ways / max(sum, 1e-20);
}

// How much of the scene's sky comes there by way k: between the places that csOpen asked at.
float openAt(StrandsWork* w, float3 at, uint k) {
    const float3 x = clamp(at * float(kProbes) - 0.5, 0.0, float(kProbes) - 1.001), low = floor(x), f = x - low;
    float sum = 0.0;
    [ForceUnroll] for (uint j = 0; j < 8u; ++j) {
        const uint3 up = uint3(j, j >> 1, j >> 2) & 1u, p = uint3(low) + up;
        const float3 r = select(up != 0u, f, 1.0 - f);
        sum += (w->open[2u * (p.x + kProbes * (p.y + kProbes * p.z)) + (k >> 5)] >> (k & 31u) & 1u) != 0u ? r.x * r.y * r.z : 0.0;
    }
    return sum;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csSky(uint3 t3 : SV_DispatchThreadID) {
    StrandsBody* b = g.bodies + g.body;
    StrandsWork* w = g.work + g.body;
    if (t3.x >= w->wanted) return;
    const BodyHead h = *b->head;
    const uint2 row = g.lists[g.body * kListed + t3.x];
    const uint3 cell = cellOf(row.x);
    const float3 in = saturate((float3(cell) + 0.5 - h.least) / max(h.most - h.least, 1.0));
    Answer* answers = b->answers + row.y * kWays;
    float3 much = 0.0, beyond = 0.0;
    float4 ways = 0.0, farWays = 0.0;
    [loop] for (uint k = 0; k < kWays; ++k) {
        const float3 d = g.head->ways[k].xyz, up = normalize(turned3(b->scene, d));
        const float3 sky = (up.z < 0.0 ? b->ground : lerp(b->horizon, b->overhead, up.z)) * openAt(w, in, k);
        const float3 light = max(sky + b->sent + 1.5 * (b->sentAlong[0].rgb * up.x + b->sentAlong[1].rgb * up.y + b->sentAlong[2].rgb * up.z), 0.0) * (4.0 * kStrandPi / float(kWays));
        const Told a = toldOf(answers[k]);
        const float3 x = a.much * light, y = light * a.own.y;
        much += x, beyond += y;
        ways += skyLuma(x) * float4(a.way.xyz, 1.0), farWays += skyLuma(y) * float4(d, 1.0);
    }
    const uint volume = b->volumes + 2u * countbits(b->lamps);
    g.to[lightTexel(cell, volume)] = float4(min(much, 65024.0), 0.0), g.to[lightTexel(cell, volume + 1u)] = float4(ways.xyz / max(ways.w, 1e-20), 0.0);
    g.to[lightTexel(cell, volume + 2u)] = float4(min(beyond, 65024.0), 0.0), g.to[lightTexel(cell, volume + 3u)] = float4(farWays.xyz / max(farWays.w, 1e-20), 0.0);
}
