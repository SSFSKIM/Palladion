// Fixture only (view3d/tests/arrived_gpu_test.cpp): what arrived.slang says of light that is known everywhere, kept and read again.
#include "../tier1/half16.slang"
#include "surfaces.slang"
#include "../sky/parts.slang"
#include "arrived.slang"
struct Said {      // of one axis, all of them off by the most
    float4 cells;  // one cell's area over another's; a way from its cell's square and back; what is seen as bright as 1 all round: matte, gloss
    float4 even;   // the same bright field read by another normal, by another eye; twelve words read again, over the brightest; 0
    float4 leant;  // light from one side: matte found, matte by another normal as read, as it is, and as the first has it
    float4 eyes;   // gloss likewise
};
struct Push { Said* out; uint rays, pad; };
[[vk::push_constant]] ConstantBuffer<Push> gCheck;

float2 spread(uint i, uint n) { return float2((float(i) + .5) / float(n), float(reversebits(i)) * 2.3283064e-10); }
float3 cosine(float2 u) { return float3(sqrt(u.x) * float2(cos(6.28318531 * u.y), sin(6.28318531 * u.y)), sqrt(1.0 - u.x)); }
float3 evenly(float2 u) { return float3(sqrt(1.0 - u.x * u.x) * float2(cos(6.28318531 * u.y), sin(6.28318531 * u.y)), u.x); }
float3 from(float3 way, bool all) { return all ? 1.0 : float3(1.0 + .9 * way.x, .6 + .5 * way.y, exp(3.0 * (dot(way, normalize(float3(1, 1, 1))) - 1.0))); }
float worst(float3 v) { return max(max(abs(v.x), abs(v.y)), abs(v.z)); }

// By ways as a finder takes them: half by the cosine, half all about, each weighed as the lobe would have it.
Arrived found(float4 lobe, uint rays, bool all) {
    Arriving a = {};
    for (uint i = 0u; i < rays; ++i) {
        const float3 c = cosine(spread(i, rays)), w = evenly(spread(i, rays));
        a.byCosine(c, from(c, all), 2.0);
        a.byLobe(w, from(w, all), exp(lobe.w * (dot(w, lobe.xyz) - 1.0)));
    }
    return a.mean(lobe);
}
[shader("compute")]
[numthreads(1, 1, 1)]
void csArrived(uint3 id : SV_DispatchThreadID) {
    Said o = (Said)0;
    const uint rays = gCheck.rays;
    const float3 axis = evenly(spread(id.x, 64u)) * float3(1, 1, (id.x & 1u) != 0u ? -1.0 : 1.0);
    const float3x3 axes = openFrame(axis);
    uint in_[kArrivedWays] = {};
    for (uint i = 0u; i < 4u * rays; ++i) {
        const float2 u = spread(i, 4u * rays);
        in_[arrivedCell(evenly(u))] += 1u;
        o.cells.y = max(o.cells.y, max(abs(arrivedAt(arrivedWay(u)).x - u.x), abs(arrivedAt(arrivedWay(u)).y - u.y)));
        o.cells.y = max(o.cells.y, abs(length(arrivedWay(u)) - 1.0));
    }
    for (uint c = 0u; c < kArrivedWays; ++c) o.cells.x = max(o.cells.x, abs(float(in_[c]) * float(kArrivedWays) / float(4u * rays) - 1.0));

    const float4 lobe = float4(normalize(float3(.5, -.3, .8)), 6.0), other = float4(normalize(float3(-.2, .4, .9)), 6.0);
    const float3 leans = normalize(float3(-.35, .25, .9));
    const float4 seen = float4(mul(other.xyz, axes), other.w);
    uint kept[kArrivedWords];
    packArrived(found(lobe, rays, true), 3u, kept);
    const Arrived e = unpackArrived(kept);
    o.cells.z = worst(e.matte - 1.0), o.cells.w = worst(e.gloss - 1.0);
    o.even.x = worst(matteAt(e, axis, mul(leans, axes)) - 1.0), o.even.y = worst(glossAt(e, axis, seen) - 1.0);

    const Arrived a = found(lobe, rays, false);
    packArrived(a, 64u, kept);
    const Arrived b = unpackArrived(kept);
    float top = 0.0;
    for (uint c = 0u; c < kArrivedWays; ++c) top = max(top, max(max(a.way[c].r, a.way[c].g), a.way[c].b));
    for (uint c = 0u; c < kArrivedWays; ++c) o.even.z = max(o.even.z, worst(a.way[c] - b.way[c]) / top);
    o.even.z = max(o.even.z, max(worst(a.matte - b.matte), worst(a.gloss - b.gloss)) / top);
    o.even.w = max(abs(b.close - .5), arrivedPixel(kept[3]) == 64u ? 0.0 : 1.0) + max(1.0 - dot(b.lobe.xyz, lobe.xyz), 0.0) + abs(b.lobe.w - lobe.w);

    float3 matte = 0.0, gloss = 0.0, first = 0.0;
    float m = 0.0, l = 0.0, f = 0.0;
    for (uint i = 0u; i < rays; ++i) {
        const float3 w = evenly(spread(i, rays)), light = from(w, false);
        const float by = max(dot(w, leans), 0.0), eye = exp(other.w * (dot(w, other.xyz) - 1.0)), had = exp(lobe.w * (dot(w, lobe.xyz) - 1.0));
        matte += light * by, m += by, gloss += light * eye, l += eye, first += light * had, f += had;
    }
    matte /= m, gloss /= l, first /= f;
    // How far the reading is off, and how far it would be without the cells; and whether what was found is right.
    o.leant = float4(worst(matteAt(b, axis, mul(leans, axes)) / matte - 1.0), worst(b.matte / matte - 1.0), standsFor(b, axis * .1, axis, axis, .2), standsFor(b, axis, axis, axis, .2));
    o.eyes = float4(worst(glossAt(b, axis, seen) / gloss - 1.0), worst(b.gloss / gloss - 1.0), worst(b.gloss / first - 1.0), worst(matteAt(b, axis, axis) - b.matte));
    gCheck.out[id.x] = o;
}
