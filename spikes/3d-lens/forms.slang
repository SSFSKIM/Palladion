#include "common.slang"
// b: the view's near part, far part, discs
struct Texel { float4 near; float3 far; float cn, cf; };
Texel at(float2 q) { const int2 i = clamp(int2(floor(q)), int2(0), int2(p.size) - 1); const float4 d = img[p.b.z][i]; return { img[p.b.x][i], img[p.b.y][i].rgb, d.x, d.y }; }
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
        if (x.near.a > 0.0 && abs(x.cn - c) < p.f.x) {
            float3 l = x.near.rgb / x.near.a;
            if (p.c.w != 0u) {                                                                    // what it mirrors, from where this point of the lens sees it
                const float2 at_ = px + o * c; const int3 s = int3(clamp(int2(floor(at_)), int2(0), int2(p.size) - 1), 0); const float4 mine = img[p.c.z][s.xy];
                float4 D = img[p.c.y][s.xy]; float2 g = at_, q = at_ + D.xy * o.x + D.zw * o.y;     // the place that shows what this point of the lens sees in it
                for (uint j = 0; j < p.c.w; ++j) {
                    const int3 t = int3(int2(floor(q)), 0); const float4 there = img[p.c.z][t.xy];
                    if (any(q < 0.0) || any(q >= float2(p.size)) || there.x != mine.x || dot(there.yzw, mine.yzw) < p.f.y) break;     // off the mirror
                    D = img[p.c.y][t.xy]; const float2 next = at_ + D.xy * o.x + D.zw * o.y; const float off = length(next - q);
                    if (off < 1.0 + p.f.z * length(next - at_)) { g = q; break; }                       // it agrees with itself; else as if it lay on the surface
                    q = next;
                }
                const Texel y = at(g);
                const float4 m0 = img[p.c.x][s.xy], m1 = img[p.c.x][clamp(int2(floor(g)), int2(0), int2(p.size) - 1)];
                l += m1.rgb / max(y.near.a, 1e-3) - m0.rgb / x.near.a;
            }
            sum += float4(max(l, 0.0), 1.0);
        }
        else if (abs(x.cf - c) < p.f.x) sum += float4(x.far, 1.0);
        else if (p.a.w == 2u) sum += float4(h.any ? lightAt(w, h, r.from, r.way, seed) : float3(0), 1.0);
    }
    img[p.a.x][i.xy] += sum;
}

// Lens and shutter together from the one view in the middle of the shutter: a ray for a moment and a point of the lens; the point it meets
// goes back by its thing's own pose to where it stood in the middle, and its light is read there. a: sum, rays, first, 1: mirrored light by
// its matrix, to which a moved eye is another point of the lens; f.x: px of disc by which the depth may differ
[shader("compute")] [numthreads(8, 8, 1)]
void csBoth(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= p.size)) return;
    uint base = seedOf(i.xy, 7u); const float4 turn = float4(rnd(base), rnd(base), rnd(base), rnd(base)); const float when = rnd(base);
    const Eye e0 = eyeAt(0.5); float4 sum = 0.0; const float2 full = float2(p.size);
    for (uint k = 0; k < p.a.y; ++k) {
        const uint n = p.a.z + k; const float4 u = frac(turn + float(n + 1u) * float4(0.8566748838545029, 0.733891856627126, 0.6287067210378087, 0.5385972572236101));
        const uint m = uint(frac(when + float(n) * 0.61803398875) * float(p.s->moments)); const When w = momentOf(m); const Eye e = eyeAt((float(m) + 0.5) / float(p.s->moments));
        const float2 o = disc(u.zw); const Ray r = rayOf(e, float2(i.xy) + u.xy, o); const Hit h = trace(w, r.from, r.way, e.near, 1e6);
        float3 X = r.from + r.way * (h.any ? h.t : 1e6);
        if (h.any) {
            const Draw d = p.s->draws[h.draw]; const MeshAt mesh = p.s->meshes[d.mesh]; const Pose q = p.s->poses[(p.s->steps / 2u) * p.s->ndraws + h.draw]; float3 a = 0.0; const float3 share = float3(1.0 - h.share.x - h.share.y, h.share);
            for (uint c = 0; c < 3u; ++c) { float* v = mesh.v + 6u * mesh.i[3u * h.prim + c]; a += share[c] * float3(v[0], v[1], v[2]); }
            X = float3(dot(q.r[0], float4(a, 1)), dot(q.r[1], float4(a, 1)), dot(q.r[2], float4(a, 1)));
        }
        const float3 to = X - e0.at; const float z = dot(to, e0.ahead), c = discOf(e0, z);
        const float2 v = float2(dot(to, e0.right), -dot(to, e0.up)) / z * scaleOf(e0) + float2(p.s->size) * 0.5 - float2(p.s->from);
        if (z <= 0.0 || any(v < 0.0) || any(v >= full)) continue;
        const Texel x = at(v);
        if (x.near.a > 0.0 && abs(x.cn - c) < p.f.x) {
            float3 l = x.near.rgb / x.near.a;
            if (p.a.w != 0u) {
                const int2 s = int2(floor(v)); const float4 mine = img[p.c.z][s]; const float3 went = e.at - e0.at; const float2 way = o + float2(dot(went, e0.right), -dot(went, e0.up)) / e0.radius;
                float4 D = img[p.c.y][s]; float2 g = v, q = v + D.xy * way.x + D.zw * way.y;
                for (uint j = 0; j < 4u; ++j) {
                    const int2 t = int2(floor(q)); const float4 there = img[p.c.z][t];
                    if (any(q < 0.0) || any(q >= full) || there.x != mine.x || dot(there.yzw, mine.yzw) < p.f.y) break;
                    D = img[p.c.y][t]; const float2 next = v + D.xy * way.x + D.zw * way.y;
                    if (length(next - q) < 1.0 + p.f.z * length(next - v)) { g = q; break; }
                    q = next;
                }
                l += img[p.c.x][clamp(int2(floor(g)), int2(0), int2(p.size) - 1)].rgb / max(at(g).near.a, 1e-3) - img[p.c.x][s].rgb / x.near.a;
            }
            sum += float4(max(l, 0.0), 1.0);
        } else if (abs(x.cf - c) < p.f.x) sum += float4(x.far, 1.0);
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

// ---- ranges of depth, as far as they can reach: every range gathered by itself with many places, then laid in order ---------------
// a: sum, places, first, ranges; f: cuts between them in px of disc (nearest first); g.y: how much of a range before a cut also belongs to the one behind it
[shader("compute")] [numthreads(8, 8, 1)]
void csRanges(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= p.size)) return;
    uint base = seedOf(i.xy, 7u); const float2 turn = float2(rnd(base), rnd(base));
    const Eye e = eyeAt(0.5); const float low = discOf(e, 1e6); const uint ranges = p.a.w;
    float4 sum[5]; for (uint k = 0; k < 5u; ++k) sum[k] = 0.0;
    float cuts[6]; cuts[0] = 1e6; for (uint k = 0; k < 4u; ++k) cuts[k + 1u] = k + 1u < ranges ? p.f[k] : -1e6; cuts[5] = -1e6;
    const uint rings = p.a.y;
    for (uint r = 0; r < ranges; ++r) {
        const float reach = min(max(r == 0u ? 90.0 : abs(cuts[r]), r + 1u == ranges ? abs(low) : abs(cuts[r + 1u])) + 1.0, 0.32 * float(p.s->size.y));
        for (uint k = 0; k < rings; ++k) {
            const float2 u = frac(turn + float(k + 1u) * float2(0.7548776662466927, 0.5698402909980532));
            const float2 o = disc(float2(u.x * u.x, u.y));                                       // denser within: density 1 / (2 pi reach^2 sqrt(u))
            const float2 q = float2(i.xy) + 0.5 + o * reach; const float each = 2.0 * kPi * reach * reach * u.x / float(rings);   // px^2 a place stands for
            const Texel x = at(q); const float far = length(o) * reach;
            const float wide = r + 1u == ranges ? 1e6 : 0.0, front = cuts[r] + (r > 0u ? p.g.y * max(abs(cuts[r]), 4.0) : 0.0);
            if (x.near.a > 0.0 && x.cn <= front && x.cn > cuts[r + 1u]) { const float c = max(abs(x.cn), 0.56); sum[r] += x.near * (saturate(c - far + 0.5) * each / (kPi * c * c)); }
            const float back = x.near.a > 0.0 && x.cn <= front && x.cn > cuts[r + 1u] ? 1.0 - x.near.a : 1.0; if (x.cf <= front && x.cf > cuts[r + 1u]) { const float c = max(abs(x.cf), 0.56); sum[r] += float4(x.far, 1.0) * (back * saturate(c - far + 0.5) * each / (kPi * c * c)); }
        }
    }
    float3 light = 0.0; float through = 1.0;
    for (uint r = 0; r < ranges; ++r) { const float a = sum[r].a, by = a > 1.0 ? 1.0 / a : 1.0; light += through * sum[r].rgb * by; through *= 1.0 - min(a, 1.0); }
    img[p.a.x][i.xy] += float4(light, max(1.0 - through, 1e-4));
}

// ---- the lens as places to ask from, as it would be built ------------------------------------------------------------------------------
// Smaller copies of the view: each 2 x 2 told apart again into what is near and what is far. b: near, far, discs (all with mips); c.x: the level to make
[shader("compute")] [numthreads(8, 8, 1)]
void csLess(uint3 i : SV_DispatchThreadID) {
    const uint2 size = max(p.size >> p.c.x, uint2(1)); if (any(i.xy >= size)) return;
    const uint2 most = max(p.size >> (p.c.x - 1u), uint2(1)) - 1u;
    float4 near[4]; float3 far[4]; float2 d[4]; float c[8], w[8];
    for (uint k = 0; k < 4u; ++k) {
        const int3 q = int3(min(2u * i.xy + uint2(k & 1u, k >> 1u), most), p.c.x - 1u);
        near[k] = tex[p.b.x].Load(q), far[k] = tex[p.b.y].Load(q).rgb, d[k] = tex[p.b.z].Load(q).xy;
        c[2u * k] = d[k].x, w[2u * k] = near[k].a, c[2u * k + 1u] = d[k].y, w[2u * k + 1u] = 1.0 - near[k].a;
    }
    float cut = -1e9, gap = 0.5 * float(1u << p.c.x);                             // a gap in depth that moves things apart by half a cell of this level
    for (uint a = 0; a < 8u; ++a) {                                                // the widest gap below each of what can be seen
        if (w[a] < 0.02) continue;
        float next = -1e9;
        for (uint b = 0; b < 8u; ++b) if (w[b] >= 0.02 && c[b] < c[a] && c[b] > next) next = c[b];
        if (next > -1e8 && c[a] - next > gap) gap = c[a] - next, cut = (c[a] + next) * 0.5;
    }
    float4 n = 0.0, f = 0.0; float cn = 0.0, cf = 0.0;
    for (uint k = 0; k < 4u; ++k) {
        const bool first = w[2u * k] > 0.0 && c[2u * k] > cut, second = c[2u * k + 1u] > cut;
        if (first) n += near[k], cn += c[2u * k] * w[2u * k]; else if (w[2u * k] > 0.0) f += near[k], cf += c[2u * k] * w[2u * k];
        const float v = w[2u * k + 1u];
        if (second) n += float4(far[k] * v, v), cn += c[2u * k + 1u] * v; else f += float4(far[k] * v, v), cf += c[2u * k + 1u] * v;
        if (first && c[2u * k + 1u] <= cut || cut < -1e8) f += float4(far[k], 1.0) * w[2u * k], cf += c[2u * k + 1u] * w[2u * k];   // what the near part hides
    }
    img[p.b.x + p.c.x][i.xy] = n * 0.25, img[p.b.y + p.c.x][i.xy] = float4(f.rgb / max(f.a, 1e-6), 1.0);
    img[p.b.z + p.c.x][i.xy] = float4(cn / max(n.a, 1e-6), f.a > 1e-4 ? cf / f.a : -1e6, 0.0, 0.0);
}
// Which depths each tile of 16 px holds, a bit for each step of disc (32, finer near the focus), and which can reach into it. c: tiles' image, reached's image; f.x: the widest reach in px
int stepOf(float c) { return clamp(16 + int(floor(sign(c) * 2.2 * log2(1.0 + abs(c)) + 0.5)), 0, 31); }
float discAt(float s) { const float x = s - 16.0; return sign(x) * (exp2(abs(x) / 2.2) - 1.0); }
[shader("compute")] [numthreads(8, 8, 1)]
void csTiles(uint3 i : SV_DispatchThreadID) {
    const uint2 size = (p.size + 15u) / 16u; if (any(i.xy >= size)) return;
    uint has = 0;
    for (uint y = 0; y < 16u; ++y) for (uint x = 0; x < 16u; ++x) {
        const uint2 q = min(i.xy * 16u + uint2(x, y), p.size - 1u); const float2 d = tex[p.b.z].Load(int3(q, 0)).xy;
        if (tex[p.b.x].Load(int3(q, 0)).a > 0.0) has |= 1u << stepOf(d.x);
        has |= 1u << stepOf(max(d.y, -1e5));
    }
    img[p.c.x][i.xy] = float4(float(has & 0xffffu), float(has >> 16), 0, 0);
}
[shader("compute")] [numthreads(8, 8, 1)]
void csReach(uint3 i : SV_DispatchThreadID) {
    const int2 size = int2((p.size + 15u) / 16u), at = int2(i.xy); if (any(at >= size)) return;
    const int most = int(ceil(p.f.x / 16.0)) + 1; uint has = 0;
    for (int y = -most; y <= most; ++y) for (int x = -most; x <= most; ++x) {
        const int2 q = at + int2(x, y); if (any(q < 0) || any(q >= size)) continue;
        const float away = 16.0 * length(max(float2(abs(int2(x, y))) - 1.0, 0.0));
        const float4 h = img[p.c.x][q]; uint b = uint(h.x) | uint(h.y) << 16;
        [loop] while (b != 0u) { const uint k = firstbithigh(b); b &= ~(1u << k); if (max(abs(discAt(float(k) - 0.5)), abs(discAt(float(k) + 0.5))) + 1.0 >= away) has |= 1u << k; }
    }
    img[p.c.y][i.xy] = float4(float(has & 0xffffu), float(has >> 16), 0, 0);
}
float2 round_(float2 u) {                                                        // the square onto the disc, evenly, rings staying rings
    const float2 q = 2.0 * u - 1.0; if (all(q == 0.0)) return 0.0;
    const bool x = abs(q.x) > abs(q.y); const float r = x ? q.x : q.y, a = x ? (kPi / 4.0) * (q.y / q.x) : (kPi / 2.0) - (kPi / 4.0) * (q.x / q.y);
    return r * float2(cos(a), sin(a));
}
// a: near soft's image, places, share (1, 4 or 8 px a side), far soft's image; b: the view; c: sharp's image, reached, mips; f: bias of the level, where softness begins and is whole
[shader("compute")] [numthreads(8, 8, 1)]
void csSeek(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= p.size)) return;
    const float4 h = img[p.c.y][i.xy / 16u]; const uint has = uint(h.x) | uint(h.y) << 16;
    const uint n = p.a.y, side = p.a.z, among = side * side;
    const uint2 cell = i.xy % side; uint turn = 0u;                                // which part of the common places this pixel asks: neighbours far apart
    for (uint b = side >> 1u, k = 0u; b > 0u; b >>= 1u, k += 2u) turn |= (((cell.x ^ cell.y) & b) != 0u ? 1u : 0u) << k | ((cell.y & b) != 0u ? 2u : 0u) << k;
    float4 near = 0.0, far = 0.0, sharp = 0.0; const float2 px = float2(i.xy) + 0.5; float steps = 0.0;
    for (uint k = 0; k < n; ++k) {
        const float2 o = round_(frac(0.5 + float(turn * n + k) * float2(0.7548776662466927, 0.5698402909980532)));
        float left = 1.0; uint b = has;
        [loop] while (b != 0u && left > 0.004) {
            const uint top = firstbithigh(b); const uint gaps = ~b & ((top == 31u ? 0u : 1u << (top + 1u)) - 1u); const uint end = gaps == 0u ? 0u : firstbithigh(gaps) + 1u;
            b &= end == 0u ? 0u : (1u << end) - 1u;
            const float hi = discAt(float(top) + 0.5) + 0.01, lo = end == 0u ? -1e9 : discAt(float(end) - 0.5) - 0.01;
            float c = min(hi, discAt(float(top)));
            float level = 0.0;
            for (uint j = 0; j < 6u; ++j) {
                steps += 1.0;
                level = max(0.0, 0.5 * log2(kPi * c * c / float(n * among)) + p.f.x);
                const uint l = min(uint(level + 0.5), p.c.z - 1u); const float2 q = px + o * c;
                const int2 most = int2(max(p.size >> l, uint2(1))) - 1; const float2 d = tex[p.b.z].Load(int3(clamp(int2(floor(q / float(1u << l))), int2(0), most), l)).xy;
                const float2 uv = clamp(q / float2(p.size), 0.5 / float2(p.size), 1.0 - 0.5 / float2(p.size));
                const bool one = d.x <= hi && d.x >= lo, two = d.y <= hi && (d.y >= lo);
                const float ok = max(0.5 * float(1u << l), 0.35);
                const float4 a = l == 0u ? tex[p.b.x].Load(int3(clamp(int2(floor(q)), int2(0), most), 0)) : tex[p.b.x].SampleLevel(samplers[1], uv, level);
                float next = one && a.a > 0.01 ? d.x : two ? d.y : 1e9;
                if (one && a.a > 0.01 && two && a.a < 0.999 && abs(d.y - c) < abs(d.x - c) && j > 0u) next = d.y;
                if (next > 1e8) { if (lo > -1e8 && c > lo + 0.5 * (hi - lo)) { c = lo + 0.3 * (hi - lo); continue; } break; }
                if (abs(next - c) * length(o) <= ok || j == 5u) {
                    const bool first = next == d.x && one;
                    float4 x = first ? a : float4(l == 0u ? tex[p.b.y].Load(int3(clamp(int2(floor(q)), int2(0), most), 0)).rgb : tex[p.b.y].SampleLevel(samplers[1], uv, level).rgb, 1.0);
                    if (first && x.a > 0.98) x /= x.a;
                    x *= left; left -= x.a;
                    const float soft = smoothstep(p.f.y, p.f.z, abs(next));
                    if (next > 0.0) near += x * soft; else far += x * soft;
                    sharp += x * (1.0 - soft);
                    if (first && left > 0.004 && two) { c = d.y; continue; }                                // through its open part to what is behind it here
                    break;
                }
                c = next;
            }
        }
    }
    img[p.a.x][i.xy] = near / float(n), img[p.a.w][i.xy] = far / float(n), img[p.c.x][i.xy] = sharp / float(n);
    img[p.b.w][i.xy] = float4(steps / float(n), 0, 0, 0);
}
// The parts put together; what is soft by the mean over the pixels that share their places. a: near, -, share, far; c.x: sharp; b.w: out
[shader("compute")] [numthreads(8, 8, 1)]
void csTogether(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= p.size)) return;
    const int side = int(p.a.z); float4 near = 0.0, far = 0.0;
    for (int y = 0; y < side; ++y) for (int x = 0; x < side; ++x) { const int2 q = clamp(int2(i.xy) + int2(x, y) - side / 2, int2(0), int2(p.size) - 1); near += img[p.a.x][q], far += img[p.a.w][q]; }
    near /= float(side * side), far /= float(side * side);
    const float4 sharp = img[p.c.x][i.xy]; const float back = img[p.a.w][i.xy].a, all = sharp.a + back;
    float3 rest = far.a > 0.0 ? far.rgb / far.a : float3(0);
    if (all > 1e-3) rest = (sharp.rgb + rest * back) / all;
    const bool any_ = all > 1e-3 || far.a > 0.0;
    img[p.b.w][i.xy] = any_ ? float4(near.rgb + (1.0 - near.a) * rest, 1.0) : float4(near.rgb / max(near.a, 1e-3), 1.0);
}
[shader("compute")] [numthreads(8, 8, 1)]
void csCopy(uint3 i : SV_DispatchThreadID) { if (any(i.xy >= p.size)) return; for (uint k = 0; k < 3u; ++k) img[p.c[k]][i.xy] = img[p.b[k]][i.xy]; }

