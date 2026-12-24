#include "common.slang"
// The exact picture: rays through the pixel, the lens and the shutter, `a.y` a pixel a dispatch, added up.
// a: the sum's image, rays, the first ray's number, 1: with the lens, 2: with the shutter
[shader("compute")] [numthreads(8, 8, 1)]
void csExact(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= p.size)) return;
    uint base = seedOf(i.xy, 0u); const float4 turn = float4(rnd(base), rnd(base), rnd(base), rnd(base)); const float when = rnd(base);
    float4 sum = 0.0;
    for (uint k = 0; k < p.a.y; ++k) {
        const uint n = p.a.z + k; uint seed = seedOf(i.xy, n + 1u);
        const float4 u = frac(turn + float(n + 1u) * float4(0.8566748838545029, 0.733891856627126, 0.6287067210378087, 0.5385972572236101));    // a lattice of golden ratios
        const uint m = uint(frac(when + float(n) * 0.61803398875) * float(p.s->moments));
        const bool shut = (p.a.w & 2u) == 0u;
        const When w = shut ? middle() : momentOf(m);
        const Eye e = eyeAt(shut ? 0.5 : (float(m) + 0.5) / float(p.s->moments));
        const Ray r = rayOf(e, float2(i.xy) + u.xy, (p.a.w & 1u) != 0u ? disc(u.zw) : float2(0));
        const Hit h = trace(w, r.from, r.way, e.near, 1e6);
        sum += float4(h.any ? lightAt(w, h, r.from, r.way, seed) : float3(0), 1.0);
    }
    img[p.a.x][i.xy] += sum;
}

// The view from the middle of the lens in the middle of the shutter, 1: what stands in each pixel. a: places' image (out: the
// nearest and the farthest disc met by 64 places, and where the near part ends: below it, a surface belongs to the far part), 
[shader("compute")] [numthreads(8, 8, 1)]
void csStands(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= p.size)) return;
    const Eye e = eyeAt(0.5); const When w = middle();
    float c[64];
    for (uint k = 0; k < 64u; ++k) {
        const Ray r = rayOf(e, float2(i.xy) + (float2(k % 8u, k / 8u) + 0.5) / 8.0, float2(0));
        const Hit h = trace(w, r.from, r.way, e.near, 1e6);
        const float x = discOf(e, h.any ? h.t : 1e6);
        uint j = k; for (; j > 0u && c[j - 1u] < x; --j) c[j] = c[j - 1u];
        c[j] = x;
    }
    float gap = 0.0, cut = -1e9;                                   // the widest gap between two neighbours in depth
    for (uint k = 1; k < 64u; ++k) if (c[k - 1u] - c[k] > gap) gap = c[k - 1u] - c[k], cut = (c[k - 1u] + c[k]) * 0.5;
    if (gap < 0.35) cut = -1e9;
    img[p.a.x][i.xy] = float4(c[0], c[63], cut, gap);
}
// 2: its light, in two parts: near (colour times share, share) and far; and their discs. Where one thing fills the pixel, the far part is what lies behind it.
// a: places' image, rays, the first's number; b: near, far, discs (near's sum, near's count, far's sum, far's count)
[shader("compute")] [numthreads(8, 8, 1)]
void csView(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= p.size)) return;
    const Eye e = eyeAt(0.5); const When w = middle(); const float4 stands = img[p.a.x][i.xy];
    uint base = seedOf(i.xy, 0u); const float2 turn = float2(rnd(base), rnd(base));
    float4 near = 0.0, far = 0.0, discs = 0.0;
    for (uint k = 0; k < p.a.y; ++k) {
        const uint n = p.a.z + k; uint seed = seedOf(i.xy, n + 1u);
        const Ray r = rayOf(e, float2(i.xy) + frac(turn + float(n + 1u) * float2(0.7548776662466927, 0.5698402909980532)), float2(0));
        const Hit h = trace(w, r.from, r.way, e.near, 1e6);
        const float c = discOf(e, h.any ? h.t : 1e6); const float3 l = h.any ? lightAt(w, h, r.from, r.way, seed) : float3(0);
        if (c > stands.z) near += float4(l, 1.0), discs.xy += float2(c, 1.0); else far += float4(l, 1.0), discs.zw += float2(c, 1.0);
        if (stands.z < -1e8 && h.any && (n & 3u) == 0u) {             // behind: the next thing that faces the eye and lies a disc's px farther
            float t = h.t; Hit o = h; bool found = false;
            for (uint j = 0; j < 24u; ++j) {
                o = trace(w, r.from, r.way, t * 1.00001 + 1e-5, 1e6);
                if (!o.any) break;
                t = o.t;
                const Spot x = spotOf(w, o, r.from, r.way);
                if (c - discOf(e, t) > 1.0) { found = true; break; }
            }
            far += float4(o.any && found ? lightAt(w, o, r.from, r.way, seed) : float3(0), 1.0), discs.zw += float2(discOf(e, o.any && found ? t : 1e6), 1.0);
        }
    }
    img[p.b.x][i.xy] += near, img[p.b.y][i.xy] += far, img[p.b.z][i.xy] += discs;
}
// 3: the sums as the forms read them. c: near (light times share, share), far (light, 1), discs (near's, far's)
[shader("compute")] [numthreads(8, 8, 1)]
void csRest(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= p.size)) return;
    const float4 near = img[p.b.x][i.xy], far = img[p.b.y][i.xy], d = img[p.b.z][i.xy]; const bool whole = img[p.a.x][i.xy].z < -1e8;
    const float all = whole ? near.w : near.w + far.w, back = max(far.w, 1.0);
    img[p.c.x][i.xy] = near / all, img[p.c.y][i.xy] = float4(far.xyz / back, 1.0), img[p.c.z][i.xy] = float4(d.x / max(d.y, 1.0), d.w > 0.0 ? d.z / d.w : -1e6, 0, 0);
}
