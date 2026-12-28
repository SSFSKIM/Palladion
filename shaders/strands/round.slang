// engine.strands, second: the light that has come round from strand to strand in the bodies' cells, mixed from each cell's answers to light from kWays ways
// (strands.h.slang), which were found once.
//
//   csRound   of so many lamps at once: from the ways next to each one's own, each turned onto it by the shortest way; and with the first of them of what comes from
//             all sides: from every way; and what of it arrives by itself from beyond what is near
import palladion.gpu.push;
#include "lamp.h.slang"
struct Push {
    StrandsHead* head;
    StrandsBody* bodies;
    StrandsWork* work;
    uint2* lists;                 // kListed for each body
    uint body, first;             // of the body's lamps, by how many come before it
    DescriptorHandle<SamplerState> smooth;
    DescriptorHandle<RWTexture2D<float4>> to;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

float3 turnedBy(float3 x, float3 a, float3 b) {  // by the shortest turn that takes a to b
    const float3 n = cross(a, b);
    return x * dot(a, b) + cross(n, x) + n * (dot(n, x) / (1.0 + dot(a, b)));
}
static const uint kAtOnce = 4u;    // lamps
static const float kBeside = 0.8;  // the cosine up to which a way is next to a lamp's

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
void csRound(uint3 t3 : SV_DispatchThreadID) {
    StrandsBody* b = g.bodies + g.body;
    StrandsWork* w = g.work + g.body;
    if (t3.x >= w->wanted) return;
    const BodyOf c = bodyOf(b->head, b->look, b->cells, g.smooth);
    const uint2 row = g.lists[g.body * kListed + t3.x];
    const uint3 cell = cellOf(row.x);
    const float3 at = askedAt(c, cell);
    Answer* answers = b->answers + row.y * kWays;
    // The lamps of this dispatch: the way to each, and what is gathered of it.
    float3 to[kAtOnce], light[kAtOnce], much[kAtOnce];
    float4 ways[kAtOnce];
    float all[kAtOnce], sum[kAtOnce];
    uint lamps = b->lamps;
    [loop] for (uint k = 0; k < g.first; ++k) lamps &= lamps - 1u;
    const uint many = min(countbits(lamps), kAtOnce);
    [ForceUnroll] for (uint j = 0; j < kAtOnce; ++j) {
        to[j] = 0.0, light[j] = 0.0, much[j] = 0.0, ways[j] = 0.0, all[j] = 0.0, sum[j] = 0.0;
        if (j >= many) continue;
        const LampSeen s = lampSeen(g.head->lamp[firstbitlow(lamps)], mapped(b->scene, fromCells(c, at)));
        to[j] = normalize(turned3(b->own, s.way)), light[j] = s.light, lamps &= lamps - 1u;
    }
    float along;
    const float3 t = mainWay(cellAt(c, at, 0u), kGuess, 4u, along);
    const bool sky = g.first == 0u;
    const float3 in = saturate((float3(cell) + 0.5 - c.least) / max(c.most - c.least, 1.0));
    float3 round = 0.0, beyond = 0.0;
    float4 roundWays = 0.0, farWays = 0.0;
    [loop] for (uint k = 0; k < kWays; ++k) {
        const float3 from = g.head->ways[k].xyz;
        bool near = sky;
        float x[kAtOnce];
        [ForceUnroll] for (uint j = 0; j < kAtOnce; ++j) x[j] = j < many ? dot(from, to[j]) - kBeside : 0.0, near = near || x[j] > 0.0;
        if (!near) continue;
        const Told a = toldOf(answers[k]);
        [ForceUnroll] for (uint j = 0; j < kAtOnce; ++j) {
            if (x[j] <= 0.0) continue;
            const float3 way = turnedBy(a.way.xyz, from, to[j]);
            const float before = dot(a.way.xyz, t), after = dot(way, t), y = x[j] * x[j] * skyLuma(a.much);
            much[j] += a.much * (x[j] * x[j]), all[j] += x[j] * x[j];
            ways[j] += y * float4(way, a.way.w - before * before + after * after), sum[j] += y;
        }
        if (!sky) continue;
        const float3 up = normalize(turned3(b->scene, from));
        const float3 open = (up.z < 0.0 ? b->ground : lerp(b->horizon, b->overhead, up.z)) * openAt(w, in, k);
        const float3 comes = max(open + b->sent + 1.5 * (b->sentAlong[0].rgb * up.x + b->sentAlong[1].rgb * up.y + b->sentAlong[2].rgb * up.z), 0.0) * (4.0 * kStrandPi / float(kWays));
        const float3 u = a.much * comes, v = comes * a.own.y;
        round += u, beyond += v;
        roundWays += skyLuma(u) * float4(a.way.xyz, 1.0), farWays += skyLuma(v) * float4(from, 1.0);
    }
    [loop] for (uint j = 0; j < many; ++j) {
        const uint volume = b->volumes + 2u * (g.first + j);
        const uint2 texel = lightTexel(cell, volume);
        g.to[texel] = float4(min(much[j] * light[j] / max(all[j], 1e-9), 65024.0), g.to[texel].w);
        g.to[lightTexel(cell, volume + 1u)] = ways[j] / max(sum[j], 1e-20);
    }
    if (!sky) return;
    const uint volume = b->volumes + 2u * countbits(b->lamps), of = seenIn(w, bitOf(cell));
    const float comes = of == 0u && cellAt(c, float3(cell) + 0.5, 0u).all <= 1e-5 ? 1.0 : float(of) / 255.0;  // to the eye; an empty cell hides nothing
    g.to[lightTexel(cell, volume)] = float4(min(round, 65024.0), comes), g.to[lightTexel(cell, volume + 1u)] = float4(roundWays.xyz / max(roundWays.w, 1e-20), 0.0);
    g.to[lightTexel(cell, volume + 2u)] = float4(min(beyond, 65024.0), 0.0), g.to[lightTexel(cell, volume + 3u)] = float4(farWays.xyz / max(farWays.w, 1e-20), 0.0);
}
