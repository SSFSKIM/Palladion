// A pixel's light from its surfaces, each shaded once: the two pictures that a stored view keeps, display-linear light with
// the weight of what is lit, and radiance.
#include "scene.slang"
struct Push { Scene* scene; Rest* rest;
#ifdef SHOWN
    uint2* ranges;   // the least and the most that a tile's pixels show, for apart.slang; each pixel's own goes where `more` was
#elif defined(CONTRAST)
    uint2* several;  // a tile's pixels whose surfaces' shown colours are more than CONTRAST apart (OKLab x 100)
#elif defined(AGAIN)
    uint* pixels; uint* counts;  // those whose surfaces swift.slang has listed since
#endif
};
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

#if defined(CONTRAST) || defined(SHOWN)
groupshared uint gApart[2];
groupshared uint gLeast[3], gMost[3];
static float3 shownHere;
// About how a colour shows, in OKLab times 100: the look only bends what is near white or above it, so it is cut there.
float3 shownLab(float3 c) {
    c = saturate(c);
    const float3 m = pow(float3(dot(c, float3(.4122, .5363, .0514)), dot(c, float3(.2119, .6807, .1074)), dot(c, float3(.0883, .2817, .6300))), 1 / 3.0);
    return float3(dot(m, float3(21.05, 79.36, -.41)), dot(m, float3(197.8, -242.86, 45.06)), dot(m, float3(2.59, 78.28, -80.87)));
}
#endif
bool shade(uint2 at) {

    Scene* s = g.scene;
    if (any(at >= s->size)) return false;
    const int2 p = int2(at);
    float3 lo = 1e9, hi = -1e9;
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
#ifdef CONTRAST
            const float3 c1 = shownLab(c.rgb);
            lo = min(lo, c1), hi = max(hi, c1);
#endif
            if (c.a != 0) ow.a += share, l += c.rgb * share;
            else ow.rgb += c.rgb * share;
        }
        ow.rgb += s->step.background.rgb * max(left, 0);
#ifdef CONTRAST
        if (left > .01) { const float3 c1 = shownLab(s->step.background.rgb); lo = min(lo, c1), hi = max(hi, c1); }
#endif
    }
    outOW[p] = ow, outL[p] = float4(l, 0);
#ifdef SHOWN
    shownHere = shownLab(ow.rgb + l);
#endif
#ifdef CONTRAST
    return dot(hi - lo, hi - lo) > float(CONTRAST) * float(CONTRAST) && hi.x >= lo.x;
#else
    return false;
#endif
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csShade(uint3 t : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
#ifdef SHOWN
    if (lane < 3) gLeast[lane] = ~0u, gMost[lane] = 0;
    GroupMemoryBarrierWithGroupSync();
    if (all(t.xy < g.scene->size)) {
        shade(t.xy);
        const uint3 v = labBits(shownHere);
        inMore[t.xy] = v.x | v.y << 10 | v.z << 21;
        [ForceUnroll] for (uint c = 0; c < 3; ++c) InterlockedMin(gLeast[c], v[c]), InterlockedMax(gMost[c], v[c]);
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0) g.ranges[gid.x + gid.y * g.scene->tiles.x] = uint2(gLeast[0] | gLeast[1] << 10 | gLeast[2] << 21, gMost[0] | gMost[1] << 10 | gMost[2] << 21);
#elif defined(CONTRAST)
    if (lane < 2) gApart[lane] = 0;
    GroupMemoryBarrierWithGroupSync();
    const bool apart = shade(t.xy);
    if (apart) InterlockedOr(gApart[lane >> 5], 1u << (lane & 31));
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0) g.several[gid.x + gid.y * g.scene->tiles.x] = uint2(gApart[0], gApart[1]);
#else
    shade(t.xy);
#endif
}
#ifdef AGAIN
#include "../../../cpp/render/coverage2d/include/palladion/render/coverage2d/sample_layout.h"
float2 middleOf(uint2 mask) {
    float2 sum = 0;
    [ForceUnroll] for (uint k = 0; k < 32; ++k) sum += (mask.x >> k & 1) != 0 ? float2(kG2SampleX[k], kG2SampleY[k]) : 0;
    [ForceUnroll] for (uint k = 0; k < 32; ++k) sum += (mask.y >> k & 1) != 0 ? float2(kG2SampleX[k + 32], kG2SampleY[k + 32]) : 0;
    return sum / (128.0 * float(countbits(mask.x) + countbits(mask.y)));
}
// The pixels whose edges were cleaned after the light: each surface shaded at its own middle, by its share of the 64 places.
[shader("compute")]
[numthreads(64, 1, 1)]
void csAgain(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.counts[7]) return;
    Scene* s = g.scene;
    const uint q = g.pixels[t.x];
    const int2 p = int2(q & 0xffff, q >> 16);
    const uint from = inMore[p];
    if (from == ~0u) return;  // as it was
    float4 ow = 0;
    float3 l = 0;
    float left = 1;
    const uint count = from == ~0u - 1 ? 0 : g.rest[from].count;
    for (uint i = 0; i < count; ++i) {
        const Rest r = g.rest[from + i];
        const Tri v = triangleOf(s, r.triangle, p);
        Seen f;
        f.place = middleOf(r.mask);
        const float3 w = v.shares(f.place);
        f.depth = depthOf(s, worldOf(v.r, v.point(w))), f.flat = 0, f.normal = (r.flat & 4) != 0 ? fromOctahedral(r.normal, 11) : shadingNormal(v, w), f.triangle = r.triangle;
        const float share = float(countbits(r.mask.x) + countbits(r.mask.y)) / 64;
        const float4 c = light(f, p);
        left -= share;
        if (c.a != 0) ow.a += share, l += c.rgb * share;
        else ow.rgb += c.rgb * share;
    }
    ow.rgb += s->step.background.rgb * max(left, 0);
    outOW[p] = ow, outL[p] = float4(l, 0);
}
#endif
