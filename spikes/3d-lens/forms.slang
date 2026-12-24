#include "common.slang"
// b: the view's near part, far part, discs
struct Texel { float4 near; float3 far; float cn, cf; };
Texel at(float2 q) { const int3 i = int3(clamp(int2(floor(q)), int2(0), int2(p.size) - 1), 0); const float4 d = tex[p.b.z].Load(i); return { tex[p.b.x].Load(i), tex[p.b.y].Load(i).rgb, d.x, d.y }; }
float2 lattice2(uint n) { return frac(float(n + 1u) * float2(0.7548776662466927, 0.5698402909980532)); }

// Rays through the lens; the light of what they meet is read from the view where the view shows that point, else made anew.
// a: sum, rays, first, 1: read from the view; f.x: by how many px of disc the depth may differ
[shader("compute")] [numthreads(8, 8, 1)]
void csRays(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= p.size)) return;
    uint base = seedOf(i.xy, 7u); const float4 turn = float4(rnd(base), rnd(base), rnd(base), rnd(base));
    const Eye e = eyeAt(0.5); const When w = middle(); float4 sum = 0.0;
    for (uint k = 0; k < p.a.y; ++k) {
        const uint n = p.a.z + k; uint seed = seedOf(i.xy, n + 1000001u);
        const float4 u = frac(turn + float(n + 1u) * float4(0.8566748838545029, 0.733891856627126, 0.6287067210378087, 0.5385972572236101));
        const float2 o = disc(u.zw), px = float2(i.xy) + u.xy;
        const Ray r = rayOf(e, px, o); const Hit h = trace(w, r.from, r.way, e.near, 1e6);
        if (p.a.w == 0u) { sum += float4(h.any ? lightAt(w, h, r.from, r.way, seed) : float3(0), 1.0); continue; }
        const float c = discOf(e, h.any ? h.t : 1e6); const Texel x = at(px + o * c);
        if (x.near.a > 0.0 && abs(x.cn - c) < p.f.x) sum += float4(x.near.rgb / x.near.a, 1.0);
        else if (abs(x.cf - c) < p.f.x) sum += float4(x.far, 1.0);
        else if (p.a.w == 2u) sum += float4(h.any ? lightAt(w, h, r.from, r.way, seed) : float3(0), 1.0);
    }
    img[p.a.x][i.xy] += sum;
}

// The same without rays: along each line through the lens, from the nearest depth to the farthest, in steps of f.x px.
[shader("compute")] [numthreads(8, 8, 1)]
void csMarch(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= p.size)) return;
    uint base = seedOf(i.xy, 7u); const float4 turn = float4(rnd(base), rnd(base), rnd(base), rnd(base));
    const Eye e = eyeAt(0.5); float4 sum = 0.0; const float most = 0.32 * float(p.s->size.y);
    for (uint k = 0; k < p.a.y; ++k) {
        uint seed = seedOf(i.xy, p.a.z + k + 5000001u);
        const float4 u = frac(turn + float(p.a.z + k + 1u) * float4(0.8566748838545029, 0.733891856627126, 0.6287067210378087, 0.5385972572236101));
        const float2 o = disc(u.zw), px = float2(i.xy) + u.xy;
        const float low = discOf(e, 1e6); float high = p.g.x > 0.0 ? p.g.x : 80.0;
        const float dc = p.f.x / max(length(o), 0.05); const float thick = max(p.f.y * dc, p.f.y);
        bool done = false; Texel x; bool behind = false;
        float c = high;
        for (uint j = 0; j < 4000u && !done; ++j) {
            x = at(px + o * c);
            if (x.near.a > 0.0 && c <= x.cn) {                                     // at or behind the near part
                if (c > x.cn - thick - dc && (x.near.a >= 0.999 || rnd(seed) < x.near.a)) { sum += float4(x.near.rgb / x.near.a, 1.0); done = true; break; }
                if (c <= x.cf && c > x.cf - thick - dc) { sum += float4(x.far, 1.0); done = true; break; }
            } else if (x.near.a < 0.999 && c <= x.cf) { sum += float4(x.far, 1.0); done = true; break; }
            // on to the next depth at which something could stand here: no farther than one step along the picture
            c -= dc; if (c < low) break;
        }
        if (!done) { if (p.f.z > 0.0) { x = at(px + o * low); sum += float4(x.far, 1.0) * 0.001; } }
    }
    img[p.a.x][i.xy] += sum;
}
