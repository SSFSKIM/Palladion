// The surfaces of a pixel from the triangles that its samples see: view3d/find_surfaces.slang for 4, 8 or 16 samples
// (SAMPLES; 16 are four of each of 2 x 2 pixels of a picture drawn twice as large).
#include "scene.slang"
struct Push { Scene* scene; Rest* rest; uint* counter; uint capacity, pad; };
[[vk::push_constant]] ConstantBuffer<Push> g;
[[vk::binding(0, 0)]] Texture2DMS<uint> ids;
[[vk::binding(1, 0)]] [[vk::image_format("rg32ui")]] RWTexture2D<uint2> outK;
[[vk::binding(2, 0)]] [[vk::image_format("rg32ui")]] RWTexture2D<uint2> outS;
[[vk::binding(3, 0)]] [[vk::image_format("r32ui")]] RWTexture2D<uint> outMore;

uint idOf(int2 p, uint s) {
#if SAMPLES == 16
    return ids.Load(p * 2 + int2(s >> 2 & 1, s >> 3), s & 3);
#else
    return ids.Load(p, s);
#endif
}
float2 placeOf(uint s) {
#if SAMPLES == 4
    return kFour[s];
#elif SAMPLES == 8
    return kEight[s];
#else
    return (kFour[s & 3] + float2(s >> 2 & 1, s >> 3)) / 2;
#endif
}
float2 middle(uint samples) {
    float2 sum = 0;
    [ForceUnroll] for (uint i = 0; i < SAMPLES; ++i) if ((samples >> i & 1) != 0) sum += placeOf(i);
    return sum / float(countbits(samples));
}
struct Found { float3 at, normal, flat; uint samples, draw, triangle; };

[shader("compute")]
[numthreads(8, 8, 1)]
void csFind(uint3 t : SV_DispatchThreadID) {
    const int2 p = int2(t.xy);
    Scene* s = g.scene;
    if (any(t.xy >= s->size)) return;
    uint id[SAMPLES], covered = 0, other = 0;
    [ForceUnroll] for (uint i = 0; i < SAMPLES; ++i) {
        id[i] = idOf(p, i);
        covered |= (id[i] != 0 ? 1u : 0u) << i;
    }
    if (covered == 0) { outK[p] = 0; return; }
    const uint one = id[firstbitlow(covered)];
    [ForceUnroll] for (uint i = 0; i < SAMPLES; ++i) other |= id[i] ^ one;
    const uint all = (1u << SAMPLES) - 1;
    if (other == 0) {
        const Tri v = triangleOf(s, one);
        const float2 at = middle(all);
        const float3 w = v.shares(float2(p) + at, s);
        Seen f;
        f.depth = depthOf(s, worldOf(v.r, v.point(w))), f.flat = flatOf(s, v), f.normal = shadingNormal(v, w), f.place = at, f.triangle = one;
        const uint3 k = packSurface(f);
        outK[p] = uint2(asuint(f.depth), k.x | 1u << 28), outS[p] = k.yz;
        return;
    }
    Found found[SAMPLES];
    uint count = 0, todo = covered;
    while (todo != 0) {
        const uint which = id[firstbitlow(todo)];
        const Tri v = triangleOf(s, which);
        Found n;
        n.samples = 0, n.draw = v.draw, n.triangle = which;
        [ForceUnroll] for (uint i = 0; i < SAMPLES; ++i) if (id[i] == which) n.samples |= 1u << i;
        todo &= ~n.samples;
        const float3 w = v.shares(float2(p) + middle(n.samples), s);
        const float many = float(countbits(n.samples));
        const float3 mean = worldOf(v.r, v.point(w)), normal = shadingNormal(v, w);
        n.at = mean * many, n.normal = normal * many, n.flat = flatOf(s, v) * many;
        const float near = 1.5 * s->across.w * (s->origin.w != 0 ? depthOf(s, mean) : 1);
        uint k = 0;
        for (; k < count; ++k)
            if (found[k].draw == n.draw && dot(normalize(found[k].normal), normal) > .9 &&
                abs(dot(mean - found[k].at / float(countbits(found[k].samples)), normalize(found[k].flat))) < near) break;
        if (k == count) { found[count++] = n; continue; }
        found[k].at += n.at, found[k].normal += n.normal, found[k].flat += n.flat, found[k].samples |= n.samples;
    }
    const bool more = count > 1 || covered != all;
    uint from = 0;
    if (more) { InterlockedAdd(*g.counter, count, from); outMore[p] = from; }
    for (uint k = 0; k < count; ++k) {
        const Found n = found[k];
        Seen f;
        f.place = middle(n.samples), f.flat = normalize(n.flat), f.normal = normalize(n.normal), f.triangle = n.triangle;
        f.depth = depthOf(s, n.at / float(countbits(n.samples)));
        const uint3 w = packSurface(f);
        if (k == 0) outK[p] = uint2(asuint(f.depth), w.x | (more ? 2u : 1u) << 28), outS[p] = w.yz;
        if (more && from + k < g.capacity) { Rest r = { asuint(f.depth), w.x, w.y, w.z, uint2(n.samples, 0), count, SAMPLES }; g.rest[from + k] = r; }
    }
}
