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
    float4 near = 0.0, far = 0.0, discs = 0.0, mirror = 0.0;
    for (uint k = 0; k < p.a.y; ++k) {
        const uint n = p.a.z + k; uint seed = seedOf(i.xy, n + 1u);
        const Ray r = rayOf(e, float2(i.xy) + frac(turn + float(n + 1u) * float2(0.7548776662466927, 0.5698402909980532)), float2(0));
        const Hit h = trace(w, r.from, r.way, e.near, 1e6);
        const float c = discOf(e, h.any ? h.t : 1e6); float3 shown = 0.0; const float3 l = h.any ? lightAt(w, h, r.from, r.way, seed, shown) : float3(0);
        if (c > stands.z) near += float4(l, 1.0), mirror += float4(shown, 1.0), discs.xy += float2(c, 1.0); else far += float4(l, 1.0), discs.zw += float2(c, 1.0);
        if (stands.z < -1e8 && h.any && (n & 3u) == 0u) {             // behind: the next thing that faces the eye and lies a disc's px farther
            float t = h.t; Hit o = h; bool found = false;
            for (uint j = 0; j < 24u; ++j) {
                o = trace(w, r.from, r.way, t * 1.00001 + 1e-5, 1e6);
                if (!o.any) break;
                t = o.t;
                const Spot x = spotOf(w, o, r.from, r.way);
                if (c - discOf(e, t) > 1.0 && !x.back) { found = true; break; }
            }
            far += float4(o.any && found ? lightAt(w, o, r.from, r.way, seed) : float3(0), 1.0), discs.zw += float2(discOf(e, o.any && found ? t : 1e6), 1.0);
        }
    }
    img[p.b.x][i.xy] += near, img[p.b.y][i.xy] += far, img[p.b.z][i.xy] += discs, img[p.b.w][i.xy] += mirror;
}
// 3: the sums as the forms read them. c: near (light times share, share), far (light, 1), discs (near's, far's)
[shader("compute")] [numthreads(8, 8, 1)]
void csRest(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= p.size)) return;
    const float4 near = img[p.b.x][i.xy], far = img[p.b.y][i.xy], d = img[p.b.z][i.xy]; const bool whole = img[p.a.x][i.xy].z < -1e8;
    const float all = whole ? near.w : near.w + far.w, back = max(far.w, 1.0);
    img[p.c.x][i.xy] = near / all, img[p.c.y][i.xy] = float4(far.xyz / back, 1.0), img[p.c.z][i.xy] = float4(d.x / max(d.y, 1.0), d.w > 0.0 ? d.z / d.w : -1e6, 0, 0);
    img[p.c.w][i.xy] = img[p.b.w][i.xy] / all;
}
// 4: what the near part mirrors is seen elsewhere by another point of the lens than its surface is: at q + D o for a place q of the surface.
// The mirrored ray ends at Y = X + t r. Y moves by A with the place in the picture (the surface's own bend is in it) and by B with the
// point of the lens, so D = A^-1 B. For a flat mirror D = c(z + t) - c(z) in every direction; round things have two. a: D's image, places', whose surface (its number, its normal), whose the far part is
[shader("compute")] [numthreads(8, 8, 1)]
void csShift(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= p.size)) return;
    const Eye e = eyeAt(0.5); const When w = middle(); const float2 px = float2(i.xy) + 0.5; const float4 stands = img[p.a.y][i.xy];
    img[p.a.x][i.xy] = 0.0, img[p.a.z][i.xy] = 0.0, img[p.a.w][i.xy] = 0.0;
    Ray r; Hit h; float2 at = px; bool found = false;                                                 // a place where the near part is
    for (uint k = 0; k < 9u && !found; ++k) { at = px + (k == 0u ? float2(0) : (float2((k - 1u) % 3u, (k - 1u) / 3u) - 1.0) * 0.4); r = rayOf(e, at, float2(0)), h = trace(w, r.from, r.way, e.near, 1e6); found = h.any && discOf(e, h.t) > stands.z; }
    if (stands.z > -1e8) for (uint k = 0; k < 9u; ++k) {                                             // whose the far part is
        const Ray q = rayOf(e, px + (float2(k % 3u, k / 3u) - 1.0) * 0.4, float2(0)); const Hit g = trace(w, q.from, q.way, e.near, 1e6); if (g.any && discOf(e, g.t) <= stands.z) { img[p.a.w][i.xy] = float(g.draw + 1u); break; }
    } else if (found) {
        float t = h.t; for (uint j = 0; j < 24u; ++j) { const Hit g = trace(w, r.from, r.way, t * 1.00001 + 1e-5, 1e6); if (!g.any) break; t = g.t; if (discOf(e, h.t) - discOf(e, t) > 1.0 && !spotOf(w, g, r.from, r.way).back) { img[p.a.w][i.xy] = float(g.draw + 1u); break; } }
    }
    if (!found) return;
    const Spot x = spotOf(w, h, r.from, r.way); img[p.a.z][i.xy] = float4(float(h.draw + 1u), x.normal); const float3 d = normalize(r.way), m = reflect(d, x.normal), off = x.at + x.flat * (1e-4 * max(1.0, length(x.at)));
    const Hit o = trace(w, off, m, 0.0, 1e6); float t = o.any ? o.t : 1e6;
    for (uint k = 0; k < p.s->nlamps; ++k) { float s; if (lampChance(p.s->lamps[k], off, m, s) > 0.0) t = min(t, s); }
    t = min(t, 1e5);
    float3 dx[2];                                                                                      // how Y moves with the place in the picture
    for (uint a = 0; a < 2u; ++a) {
        float3 sum = 0.0; float n = 0.0;
        for (uint b = 0; b < 2u; ++b) {
            const float s = b == 0u ? 0.35 : -0.35; const Ray q = rayOf(e, at + (a == 0u ? float2(s, 0) : float2(0, s)), float2(0)); const Hit g = trace(w, q.from, q.way, e.near, 1e6);
            if (!g.any || g.draw != h.draw || abs(discOf(e, g.t) - discOf(e, h.t)) > 0.5) continue;
            const Spot y = spotOf(w, g, q.from, q.way); if (dot(y.normal, x.normal) < 0.7) continue;
            const float3 dm = (reflect(normalize(q.way), y.normal) - m) / s; sum += (y.at - x.at) / s + t * dm, n += 1.0;
        }
        if (n == 0.0) return;
        dx[a] = sum / n;
    }
    const float3x3 f = frameOf(m); const float far = length(r.way) * h.t;
    const float2 a0 = mul(f, dx[0]).xy, a1 = mul(f, dx[1]).xy;
    const float3 br = t * reflect(-e.right * e.radius / far, x.normal), bu = t * reflect(e.up * e.radius / far, x.normal);      // o: x right, y down
    const float2 b0 = mul(f, br).xy, b1 = mul(f, bu).xy; const float det = a0.x * a1.y - a1.x * a0.y;
    if (abs(det) < 1e-12 * dot(a0, a0) + 1e-30) return;
    const float2 d0 = float2(a1.y * b0.x - a1.x * b0.y, a0.x * b0.y - a0.y * b0.x) / det, d1 = float2(a1.y * b1.x - a1.x * b1.y, a0.x * b1.y - a0.y * b1.x) / det;   // the columns of D
    const Material m_ = p.s->materials[x.material]; const float lobe = 2.0 * m_.rough * m_.rough, eye = e.radius / h.t;       // where the lobe is wider than the lens looks from the surface, what is mirrored stays with it
    float4 D = float4(d0, d1) * smoothstep(0.25, 1.0, eye / max(lobe, 1e-4)); const float big = max(length(d0), length(d1)); if (big > 200.0) D *= 200.0 / big;
    img[p.a.x][i.xy] = D;
}
