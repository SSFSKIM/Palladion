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
// Which solids a ray is inside of: what it enters by a front it leaves by a back, and that back nobody sees. A back that it meets without having gone in by a front is the inner side of something open.
struct Within { uint in_[8]; uint n; };
bool seenBy(inout Within a, uint draw, bool back) { if (!back) { if (a.n < 8u) a.in_[a.n++] = draw; return true; } for (uint j = 0; j < a.n; ++j) if (a.in_[j] == draw) { a.in_[j] = a.in_[--a.n]; return false; } return true; }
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
            float t = h.t; Hit o = h; bool found = false; Within in_; in_.n = 0u; seenBy(in_, h.draw, spotOf(w, h, r.from, r.way).back);
            for (uint j = 0; j < 24u; ++j) {
                o = trace(w, r.from, r.way, t * 1.00001 + 1e-5, 1e6);
                if (!o.any) break;
                t = o.t;
                const Spot x = spotOf(w, o, r.from, r.way);
                const bool open = seenBy(in_, o.draw, x.back); if (c - discOf(e, t) > 1.0 && open) { found = true; break; }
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
// The mirrored ray goes on from mirror to mirror and ends at Y, on what isn't one. Y moves by A with the place in the picture and by R with the way r in which the light leaves
// the first surface, every bend on the way in both; the lens's point o turns r by B o, so D = A^-1 R B. For one flat mirror D = c(z + t) - c(z) in every direction; round things
// have two. Where the first surface itself moves by dX, that is as if r had turned by dX n, n = 1 / t for one mirror. a: D's image, places', whose surface (its number, its normal), whose the far part is and n
struct Move { float3 p, d; };                                     // of a ray's beginning and of its way
Move onto(Move x, float3 way, float t, float3 flat) { const float3 q = x.p + t * x.d; x.p = q - way * (dot(q, flat) / dot(way, flat)); return x; }
float3 turnOf(When w, Hit h, float3 normal, float3 by) {          // how the normal turns with a move over the surface
    const Draw d = p.s->draws[h.draw]; const MeshAt m = p.s->meshes[d.mesh]; const Pose q = p.s->poses[w.step * p.s->ndraws + h.draw]; float3 a[3], n[3];
    [ForceUnroll] for (uint k = 0; k < 3u; ++k) {
        float* v = m.v + 6u * m.i[3u * h.prim + k]; const float3 x = float3(v[0], v[1], v[2]), y = float3(v[3], v[4], v[5]);
        a[k] = float3(dot(q.r[0].xyz, x), dot(q.r[1].xyz, x), dot(q.r[2].xyz, x)), n[k] = float3(dot(q.r[0].xyz, y), dot(q.r[1].xyz, y), dot(q.r[2].xyz, y));
    }
    const float3 e = a[1] - a[0], f = a[2] - a[0], c = cross(e, f), i = n[0] * (1.0 - h.share.x - h.share.y) + n[1] * h.share.x + n[2] * h.share.y; const float all = max(dot(c, c), 1e-30);
    const float3 di = (n[1] - n[0]) * (dot(cross(by, f), c) / all) + (n[2] - n[0]) * (dot(cross(e, by), c) / all); const float3 u = normalize(i), o = (di - u * dot(u, di)) / length(i); return dot(u, normal) < 0.0 ? -o : o;
}
Move mirrored(Move x, When w, Hit h, float3 way, float3 normal) { const float3 dn = turnOf(w, h, normal, x.p); x.d = x.d - 2.0 * ((dot(x.d, normal) + dot(way, dn)) * normal + dot(way, normal) * dn); return x; }
// One ray of the lobe: `way` from `x` where the eye's ray `d` met it, `n` between the two. The matrix (columns: the lens's x and y), 1 / t as above, and how bright what it ends on is
bool chain(When w, Hit h, Spot x, float3 d, float3 n, float3 way, float z, Move onX, Move onY, float3 lensX, float3 lensY, float radius, uint most, bool lit, inout uint seed, out float4 D, out float turns, out float light) {
    const float3x3 across = frameOf(way); Move by[6]; D = 0.0, turns = 0.0, light = 0.0; float3 kept = 1.0;                   // with the picture's x, y; with the way it leaves the surface; with the surface's place
    by[0] = mirrored(onX, w, h, d, n), by[1] = mirrored(onY, w, h, d, n); for (uint k = 0; k < 2u; ++k) by[2u + k] = { float3(0), across[k] }, by[4u + k] = { across[k], float3(0) };
    float3 from = x.at + x.flat * (1e-4 * max(1.0, length(x.at))); float gone = z;
    for (uint m = 0; ; ++m) {
        const Hit o = trace(w, from, way, 0.0, 1e6); float t = o.any ? o.t : 1e6; bool ends = !o.any || m >= most; float3 lamp = -1.0;
        for (uint k = 0; k < p.s->nlamps; ++k) { float s; if (lampChance(p.s->lamps[k], from, way, s) > 0.0 && s < t) t = s, ends = true, lamp = p.s->lamps[k].light; }
        gone += min(t, 1e5);
        if (!ends) {
            const Spot y = spotOf(w, o, from, way); const Material q = p.s->materials[y.material]; ends = q.metal < 0.5 || radius / gone < 1.2 * q.rough * q.rough;
            if (!ends) { for (uint k = 0; k < 6u; ++k) by[k] = mirrored(onto(by[k], way, t, y.flat), w, o, way, y.normal); way = reflect(way, y.normal), from = y.at + y.flat * (1e-4 * max(1.0, length(y.at))), kept *= q.base; continue; }
        }
        if (lit) { if (lamp.x >= 0.0) kept *= lamp; else if (o.any) kept *= 0.5 * (lightAt(w, o, from, way, seed) + lightAt(w, o, from, way, seed)); else kept = 0.0; light = dot(kept, float3(0.2126, 0.7152, 0.0722)); }
        for (uint k = 0; k < 6u; ++k) by[k].p += min(t, 1e5) * by[k].d;
        break;
    }
    const float3x3 f = frameOf(way); float2 v[6]; for (uint k = 0; k < 6u; ++k) v[k] = mul(f, by[k].p).xy;
    turns = (dot(v[2], v[4]) + dot(v[3], v[5])) / max(dot(v[2], v[2]) + dot(v[3], v[3]), 1e-20); const float det = v[0].x * v[1].y - v[1].x * v[0].y; if (abs(det) < 1e-12 * dot(v[0], v[0]) + 1e-30) return false;
    float2 c[2]; const float3 l[2] = { reflect(lensX, n), reflect(lensY, n) };
    for (uint k = 0; k < 2u; ++k) { const float2 o = mul(across, l[k]).xy, y = v[2] * o.x + v[3] * o.y; c[k] = float2(v[1].y * y.x - v[1].x * y.y, v[0].x * y.y - v[0].y * y.x) / det; }
    D = float4(c[0], c[1]); return true;
}
[shader("compute")] [numthreads(8, 8, 1)]
void csShift(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= p.size)) return;
    const Eye e = eyeAt(0.5); const When w = middle(); const float2 px = float2(i.xy) + 0.5; const float4 stands = img[p.a.y][i.xy];
    img[p.a.x][i.xy] = 0.0, img[p.a.z][i.xy] = 0.0, img[p.a.w & 0xffffu][i.xy] = 0.0;
    Ray r; Hit h; float2 at = px; bool found = false;                                                 // a place where the near part is
    for (uint k = 0; k < 9u && !found; ++k) { at = px + (k == 0u ? float2(0) : (float2((k - 1u) % 3u, (k - 1u) / 3u) - 1.0) * 0.4); r = rayOf(e, at, float2(0)), h = trace(w, r.from, r.way, e.near, 1e6); found = h.any && discOf(e, h.t) > stands.z; }
    if (stands.z > -1e8) for (uint k = 0; k < 9u; ++k) {                                             // whose the far part is
        const Ray q = rayOf(e, px + (float2(k % 3u, k / 3u) - 1.0) * 0.4, float2(0)); const Hit g = trace(w, q.from, q.way, e.near, 1e6); if (g.any && discOf(e, g.t) <= stands.z) { img[p.a.w & 0xffffu][i.xy] = float4(float(g.draw + 1u), 0, 0, 0); break; }
    } else if (found) {
        float t = h.t; Within in_; in_.n = 0u; seenBy(in_, h.draw, spotOf(w, h, r.from, r.way).back); for (uint j = 0; j < 24u; ++j) { const Hit g = trace(w, r.from, r.way, t * 1.00001 + 1e-5, 1e6); if (!g.any) break; t = g.t; const bool open = seenBy(in_, g.draw, spotOf(w, g, r.from, r.way).back); if (discOf(e, h.t) - discOf(e, t) > 1.0 && open) { img[p.a.w & 0xffffu][i.xy] = float4(float(g.draw + 1u), 0, 0, 0); break; } }
    }
    if (!found) return;
    const Spot x = spotOf(w, h, r.from, r.way); img[p.a.z][i.xy] = float4(float(h.draw + 1u), x.normal); const float3 d = normalize(r.way), m = reflect(d, x.normal); const float size = length(r.way), z = size * h.t, k = 1.0 / (scaleOf(e) * size);
    const float3 right = e.right * k, down = -e.up * k, lensX = -e.right * e.radius / z, lensY = e.up * e.radius / z; const uint rays = max(p.b.x, 1u); uint seed = seedOf(i.xy, 77u);
    const Material q = p.s->materials[x.material]; const float gate = smoothstep(0.25, 1.0, e.radius / z / max(2.0 * q.rough * q.rough, 1e-4));       // where the lobe is wider than the lens looks from the surface, what is mirrored stays with it
    const Move onX = onto({ float3(0), right - d * dot(d, right) }, d, z, x.flat), onY = onto({ float3(0), down - d * dot(d, down) }, d, z, x.flat);
    Surface lobe; lobe.n = x.normal, lobe.metal = 1.0, lobe.a = max(q.rough * q.rough, 0.002), lobe.base = lobe.f0 = 1.0; float4 sum = 0.0; float turns = 0.0, all = 0.0;
    for (uint ray = 0; ray < rays; ++ray) {                                                         // each ray of the lobe says where what it shows stands, and the bright ones count for more
        const float3 way = rays == 1u ? m : along(lobe, -d, seed), n = rays == 1u ? x.normal : normalize(way - d); if (dot(way, x.flat) <= 0.0) continue;
        float4 D; float one, light; const bool can = chain(w, h, x, d, n, way, z, onX, onY, lensX, lensY, e.radius, p.a.w >> 16, rays > 1u, seed, D, one, light); const float by = light + 1e-4; if (!can) continue;
        const float big = max(length(D.xy), length(D.zw)); if (big > 200.0) D *= 200.0 / big; sum += D * by, turns += one * by, all += by;
    }
    if (all > 0.0) img[p.a.x][i.xy] = sum / all * gate, img[p.a.w & 0xffffu][i.xy].y = turns / all;
}
