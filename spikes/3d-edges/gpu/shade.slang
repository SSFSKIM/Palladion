// A pixel's light from its surfaces, each shaded once: the two pictures that a stored view keeps, display-linear light with
// the weight of what is lit, and radiance.
#include "scene.slang"
struct Push { Scene* scene; Rest* rest; };
[[vk::push_constant]] ConstantBuffer<Push> g;
[[vk::binding(1, 0)]] [[vk::image_format("rg32ui")]] RWTexture2D<uint2> inK;
[[vk::binding(2, 0)]] [[vk::image_format("rg32ui")]] RWTexture2D<uint2> inS;
[[vk::binding(3, 0)]] [[vk::image_format("r32ui")]] RWTexture2D<uint> inMore;
[[vk::binding(4, 0)]] [[vk::image_format("rgba16f")]] RWTexture2D<float4> outOW;
[[vk::binding(5, 0)]] [[vk::image_format("rgba16f")]] RWTexture2D<float4> outL;
static const float kPi = 3.14159265358979;

float4 light(Seen f, int2 p) {
    Scene* s = g.scene;
    const Chunk c = s->chunks[(f.triangle - 1) >> kChunkBits];
    Record* r = s->records + c.draw;
    float3 base = r->base.rgb;
    if (r->meta.w != 0) {
        const Tri t = triangleOf(s, f.triangle, p);
        float3 w = max(t.shares(f.place), 0);
        w /= w.x + w.y + w.z;
        const float at = saturate(dot(base, t.point(w)) + r->params.y) * 255;
        const uint i = min(uint(at), 254u);
        base = lerp(s->records[r->meta.w + (i >> 2)].mvp[i & 3].rgb, s->records[r->meta.w + ((i + 1) >> 2)].mvp[(i + 1) & 3].rgb, at - float(i));
    }
    if ((r->meta.x & 2) != 0) return float4(base, 0);
    const float2 q = float2(p) + f.place;
    const float3 aside = s->across.xyz * q.x + s->down.xyz * q.y;
    const float3 at = s->origin.xyz + s->ahead.xyz * f.depth + aside * (s->origin.w != 0 ? f.depth : 1);
    const float3 v = s->step.camPos.w > .5 ? normalize(s->step.camPos.xyz - at) : s->step.camBack.xyz, n = f.normal;
    const float metal = r->params.x, a = max(r->emission.w * r->emission.w, .002), a2 = a * a, nv = max(dot(n, v), 1e-4);
    const float3 diffuse = base * (1 - metal), f0 = lerp(float3(.04), base, metal);
    float3 L = r->emission.rgb + s->step.env.rgb * (diffuse * (1 - f0) + f0);
    for (uint k = 0; k < s->step.band.y; ++k) {
        const float3 l = s->step.lightDir[k].xyz;
        const float nl = dot(n, l);
        if (nl <= 2e-3) continue;  // container_port has faces at right angles to its sun, which a rounded normal lights or not
        const float3 h = normalize(v + l);
        const float nh = saturate(dot(n, h)), vh = saturate(dot(v, h)), d = nh * nh * (a2 - 1) + 1;
        const float3 F = f0 + (1 - f0) * pow(1 - vh, 5);
        const float V = .5 / max(nl * sqrt(nv * nv * (1 - a2) + a2) + nv * sqrt(nl * nl * (1 - a2) + a2), 1e-7);
        L += ((1 - F) * diffuse / kPi + F * (a2 / (kPi * d * d) * V)) * s->step.lightE[k].rgb * nl;
    }
    return float4(L, 1);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csShade(uint3 t : SV_DispatchThreadID) {
    Scene* s = g.scene;
    if (any(t.xy >= s->size)) return;
    const int2 p = int2(t.xy);
    const uint2 k = inK[p];
    const uint kind = k.y >> 28;
    float4 ow = float4(s->step.background.rgb, 0);
    float3 l = 0;
    if (kind == 1) {
        const uint2 w = inS[p];
        const float4 c = light(unpackSurface(k.x, uint3(k.y, w)), p);
        ow = c.a != 0 ? float4(0, 0, 0, 1) : float4(c.rgb, 0), l = c.a != 0 ? c.rgb : 0;
    } else if (kind > 1) {
        const uint from = inMore[p], count = g.rest[from].count;
        float left = 1;
        ow = 0;
        for (uint i = 0; i < count; ++i) {
            const Rest r = g.rest[from + i];
            const float share = float(countbits(r.mask.x) + countbits(r.mask.y)) / float(r.places);
            const float4 c = light(unpackSurface(r.depth, uint3(r.flat, r.normal, r.triangle)), p);
            left -= share;
            if (c.a != 0) ow.a += share, l += c.rgb * share;
            else ow.rgb += c.rgb * share;
        }
        ow.rgb += s->step.background.rgb * max(left, 0);
    }
    outOW[p] = ow, outL[p] = float4(l, 0);
}
