#include "common.slang"
// The lens as places to ask from (walk.slang), made fast: the picture's tiles of 16 px by what reaches into them. A tile that nothing soft reaches
// is copied; one where all that reaches in is soft is asked at every 2nd or 4th pixel each way, and the discs are made smaller by what the wider
// mean adds; the others are asked at every pixel. A place first finds what its line meets, then reads its light, so that a group's threads stay together.
//
// Images as in walk.slang: b near, far, discs, bounds; c.x mirrored light, c.y its matrix, c.z whose surface, c.w the tiles.
#ifndef STEP
#define STEP 0                                                  // the pixel's side as a power of two
#endif
static const float kLess[3] = { 0.0, 21.0, 101.0 };              // what the wider mean adds to a disc's square, beyond the 6 px that csTake took off
uint2 all_() { return (p.size + 63u) & ~63u; }                                 // the view goes on to whole cells of 64 px, so that every smaller copy is exact
int2 last_(uint l) { return int2(all_() >> l) - 1; }
float tight(float c) { if (STEP == 0) return c; const float s = max(c * c - kLess[STEP], 0.0); return c < 0.0 ? -sqrt(s) : sqrt(s); }
float4 tight(float4 c) { if (STEP == 0) return c; return sign(c) * sqrt(max(c * c - kLess[STEP], 0.0)); }

// 0: the view as the forms' textures hold it. a: near, far, discs, mirrored, c.y its matrix, c.w whose (from, 32 bits); to b.xyz, c.x, b.w the matrix, c.z whose, packed
[shader("compute")] [numthreads(8, 8, 1)]
void csTake(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= all_())) return; const uint2 at = min(i.xy, p.size - 1u);
    float4 n = img[p.a.x][at], m = img[p.a.w][at]; const float4 D = img[p.c.y][at]; float2 d = img[p.a.z][at].xy; if (d.y < -1e4) d.y = d.x;
    const float reach = sqrt(max(dot(D.xy, D.xy), dot(D.zw, D.zw))); if (reach < 0.05) m = 0.0; n.rgb = max(n.rgb - m.rgb, 0.0);      // what it mirrors goes apart where it moves
    if (p.g.x > 0.0) { const float2 a = abs(d); d = sign(d) * sqrt(max(a * a - 2.0 * smoothstep(0.6, 1.4, a) - 4.0 * smoothstep(p.f.y, p.f.z, a), 0.0)); }   // the mean over 2 x 2 or 4 x 4 px widens a disc by this much
    img[p.b.x][i.xy] = n, img[p.b.y][i.xy] = img[p.a.y][at], img[p.b.z][i.xy] = float4(n.a > 0.004 ? d.x : d.y, d.y, n.a, reach), img[p.c.x][i.xy] = float4(m.rgb, 0.0);
    img[p.b.w][i.xy] = D, img[p.c.z][i.xy] = float(packed(img[p.c.w][at]));
}
uint packed(float4 own) {                                                                    // the draw's number (10 bits) and the normal on an octahedron (7 and 7)
    if (own.x == 0.0) return 0u; float3 n = own.yzw / max(dot(abs(own.yzw), float3(1)), 1e-6); if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * select(n.xy >= 0.0, float2(1), float2(-1));
    const uint2 q = uint2(saturate(n.xy * 0.5 + 0.5) * 127.0 + 0.5); return (uint(own.x) & 1023u) << 14 | q.x << 7 | q.y;
}
bool same(float a, float b, float least) {                                                   // one draw, and normals within an angle whose cosine is `least`
    const uint x = uint(a), y = uint(b); if (x == 0u || x >> 14 != y >> 14) return false; if (x == y) return true;
    const float2 u = float2(x >> 7 & 127u, x & 127u) / 63.5 - 1.0, v = float2(y >> 7 & 127u, y & 127u) / 63.5 - 1.0; float3 s = float3(u, 1.0 - abs(u.x) - abs(u.y)), t = float3(v, 1.0 - abs(v.x) - abs(v.y));
    if (s.z < 0.0) s.xy = (1.0 - abs(s.yx)) * select(s.xy >= 0.0, float2(1), float2(-1)); if (t.z < 0.0) t.xy = (1.0 - abs(t.yx)) * select(t.xy >= 0.0, float2(1), float2(-1));
    const float d = dot(s, t); return d > 0.0 && d * d > least * least * dot(s, s) * dot(t, t);
}
// 1: a smaller copy: each 2 x 2 told apart again into what is near and what is far; and the bounds. a.x: the level to make
[shader("compute")] [numthreads(8, 8, 1)]
void csLess(uint3 i : SV_DispatchThreadID) {
    const uint l = p.a.x; const uint2 size = all_() >> l; if (any(i.xy >= size)) return;
    if (l < 6u) {
        float4 near[4], m[4]; float3 far[4]; float c[8], w[8], D4[4];
        for (uint k = 0; k < 4u; ++k) {
            const int3 q = int3(int2(2u * i.xy + uint2(k & 1u, k >> 1u)), l - 1u); const float4 d = tex[p.b.z].Load(q);
            near[k] = tex[p.b.x].Load(q), far[k] = tex[p.b.y].Load(q).rgb, m[k] = tex[p.c.x].Load(q), D4[k] = d.w;
            c[2u * k] = d.x, w[2u * k] = near[k].a, c[2u * k + 1u] = d.y, w[2u * k + 1u] = 1.0 - near[k].a;
        }
        float cut = -1e9, gap = 0.5 * float(1u << l);                                  // a gap in depth that moves things apart by half a cell of this level
        for (uint a = 0; a < 8u; ++a) {
            if (w[a] < 0.02) continue;
            float next = -1e9;
            for (uint b = 0; b < 8u; ++b) if (w[b] >= 0.02 && c[b] < c[a] && c[b] > next) next = c[b];
            if (next > -1e8 && c[a] - next > gap) gap = c[a] - next, cut = (c[a] + next) * 0.5;
        }
        float4 n = 0.0, f = 0.0; float3 mirror = 0.0; float cn = 0.0, cf = 0.0, D = 0.0;
        for (uint k = 0; k < 4u; ++k) {
            const float a = w[2u * k], v = w[2u * k + 1u], ca = c[2u * k], cb = c[2u * k + 1u]; const bool first = a > 0.0 && ca > cut, second = cb > cut;
            if (first) n += near[k], cn += ca * a, D += D4[k] * a, mirror += m[k].rgb; else if (a > 0.0) f += near[k] + float4(m[k].rgb, 0.0), cf += ca * a;
            if (second) n += float4(far[k] * v, v), cn += cb * v; else f += float4(far[k] * v, v), cf += cb * v;
            if (first && !second || cut < -1e8) f += float4(far[k], 1.0) * (a * 0.01), cf += cb * (a * 0.01);        // what the near part hides, where nothing shows it
        }
        img[p.b.x + l][i.xy] = n * 0.25, img[p.b.y + l][i.xy] = float4(f.rgb / max(f.a, 1e-6), 1.0), img[p.c.x + l][i.xy] = float4(mirror * 0.25, 0.0);
        img[p.b.z + l][i.xy] = float4(n.a > 0.016 ? cn / n.a : cf / max(f.a, 1e-6), f.a > 1e-6 ? cf / f.a : cn / max(n.a, 1e-6), n.a * 0.25, D / max(n.a, 1e-6));
    }
    float4 o = float4(-2e4, 2e4, -2e4, 2e4);
    for (uint k = 0; k < 4u; ++k) {
        const int2 q = int2(2u * i.xy + uint2(k & 1u, k >> 1u)); const float4 b = l == 1u ? tex[p.b.z].Load(int3(q, 0)).xxyy : tex[p.b.w].Load(int3(q, l - 2u));
        o = float4(max(o.x, b.x), min(o.y, b.y), max(o.z, b.z), min(o.w, b.w));
    }
    img[p.b.w + l - 1u][i.xy] = o;                                                        // bounds begin at level 1
}
// 1: of each tile, what is in it: the nearest and the farthest disc, the widest, and the least soft thing (what is mirrored counted). a.x: out
groupshared float gLeast, gMost;
[shader("compute")] [numthreads(16, 16, 1)]
void csHold(uint3 i : SV_DispatchThreadID, uint3 g : SV_GroupID, uint k : SV_GroupIndex) {
    if (k == 0u) gLeast = 1e4, gMost = 0.0;
    GroupMemoryBarrierWithGroupSync();
    float least = 1e4, most = 0.0;
    if (all(i.xy < p.size)) {
        const float4 d = tex[p.b.z].Load(int3(i.xy, 0)); 
        if (d.z > 0.004) {
            least = most = abs(d.x);
            if (d.w > 0.05) {                                                                 // what it mirrors: the matrix d.x I + D takes the lens to an ellipse
                const float4 D = tex[p.c.y].Load(int3(i.xy, 0)); const float2 u = D.xy + float2(d.x, 0), v = D.zw + float2(0, d.x);
                const float a = dot(u, u) + dot(v, v), b = abs(u.x * v.y - u.y * v.x), wide = sqrt(0.5 * (a + sqrt(max(a * a - 4.0 * b * b, 0.0))));
                most = max(most, wide), least = min(least, lerp(b / max(wide, 1e-3), wide, p.f.w));
            }
        }
        if (d.z < 0.996) least = min(least, abs(d.y)), most = max(most, abs(d.y));
    }
    const float a = WaveActiveMin(least), b = WaveActiveMax(most);
    if (WaveIsFirstLane()) { float old; InterlockedMin(gLeast, a, old); InterlockedMax(gMost, b, old); }
    GroupMemoryBarrierWithGroupSync();
    if (k == 0u) { const float4 b = tex[p.b.w].Load(int3(min(int2(g.xy), last_(4u)), 3)); img[p.a.x][g.xy] = float4(b.x, b.w, gMost, gLeast); }
}
// 2: and what reaches into it. a.x: in; a.y: out (first, last, class before its neighbours are asked, -); f.x how far to look; f.yz from which softness on every 2nd, 4th pixel will do
[shader("compute")] [numthreads(8, 8, 1)]
void csReach(uint3 i : SV_DispatchThreadID) {
    const int2 size = int2((p.size + 15u) / 16u), at = int2(i.xy); if (any(at >= size)) return;
    const int most = int(ceil(p.f.x / 16.0)) + 1, wide = 2 * most + 1; float first = -2e4, last = 2e4, widest = 0.0, least = 1e4;
    [loop] for (int k = 0; k < wide * wide; ++k) {
        const int2 by = int2(k % wide, k / wide) - most, q = at + by; const float2 off = max(abs(float2(by)) - 1.0, 0.0);
        const float away = 16.0 * sqrt(dot(off, off)) - 1.0; const float4 b = tex[p.a.x].Load(int3(clamp(q, int2(0), size - 1), 0));
        const bool in = all(q == clamp(q, int2(0), size - 1)) && b.z >= away;
        const float top = abs(b.x) >= away ? b.x : -away;                                 // else only its farther things reach
        first = max(first, in ? top : -2e4), last = min(last, in ? b.y : 2e4), widest = max(widest, in ? b.z : 0.0), least = min(least, in ? max(b.w, away) : 1e4);
    }
    img[p.a.y][i.xy] = float4(first, last, widest < 0.5 ? 0.0 : least < p.f.y ? 1.0 : least < p.f.z ? 2.0 : 3.0, least);
}
// 3: the classes, no two neighbours more than one step apart, and the lists. a.x: in; a.y: out (first, last, class, which sides have the next coarser class; from 512 up the least soft)
// p.list: of each class: groups to run, how many tiles; from 32 on their tiles, p.a.w of each at most
[shader("compute")] [numthreads(8, 8, 1)]
void csClass(uint3 i : SV_DispatchThreadID) {
    const int2 size = int2((p.size + 15u) / 16u), at = int2(i.xy); if (any(at >= size)) return;
    float raw[25]; for (int k = 0; k < 25; ++k) raw[k] = tex[p.a.x].Load(int3(clamp(at + int2(k % 5, k / 5) - 2, int2(0), size - 1), 0)).z;
    uint final[9], sides = 0u, any_ = 0u;
    for (int k = 0; k < 9; ++k) {
        const int m = (k / 3 + 1) * 5 + k % 3 + 1; float c = raw[m];
        if (c > 1.0) for (int y = -1; y < 2; ++y) for (int x = -1; x < 2; ++x) c = min(c, max(raw[m + y * 5 + x], 1.0) + 1.0);
        final[k] = uint(c), any_ |= 1u << final[k];
    }
    const uint mine = final[4]; for (uint k = 0; k < 9u; ++k) if (final[k] == mine + 1u && mine > 0u) sides |= 1u << k;
    const float4 t = tex[p.a.x].Load(int3(at, 0)); img[p.a.y][i.xy] = float4(t.xy, float(mine), float(sides) + 512.0 * floor(min(t.w, 1000.0)));
    const uint where = i.x | i.y << 16;
    if (mine < 2u) put(mine, where);
    if ((any_ & 4u) != 0u && mine > 0u) put(2u, where);            // a coarser class goes one tile on: the mean reads over its border
    if ((any_ & 8u) != 0u && mine > 1u) put(3u, where);
}
void put(uint list, uint tile) { uint n; InterlockedAdd(p.list[4u * list + 3u], 1u, n); p.list[32u + list * p.a.w + n] = tile; }
// 4: groups of 64 threads, from how many tiles; a.x 0: empty the lists
[shader("compute")] [numthreads(1, 1, 1)]
void csCount() {
    if (p.a.x == 0u) *p.glints = 0.0;
    for (uint k = 0; k < 5u; ++k) { const uint per = k < 2u || k == 4u ? 256u : 256u >> (2u * (k - 1u)); if (p.a.x == 0u) p.list[4u * k + 3u] = 0u; p.list[4u * k] = (p.list[4u * k + 3u] * per + 63u) / 64u, p.list[4u * k + 1u] = 1u, p.list[4u * k + 2u] = 1u; }
}
uint apart1(uint v) { v &= 0x55u; v = (v | v >> 1) & 0x33u; return (v | v >> 2) & 0xfu; }                                                    // Morton's order
bool pixel(uint t, uint list, uint side, out uint2 tile, out uint2 xy) {                                                              // the thread's tile and pixel (of `side` to a tile)
    const uint n = t / (side * side), k = t % (side * side); tile = 0u, xy = 0u; if (n >= p.list[4u * list + 3u]) return false;
    const uint w = p.list[32u + list * p.a.w + n]; tile = uint2(w & 0xffffu, w >> 16), xy = tile * side + uint2(apart1(k), apart1(k >> 1)); return true;
}
// 5: what nothing soft reaches. a.xyz: near, far, sharp; step: glow, mid, over; b.w: out
[shader("compute")] [numthreads(64, 1, 1)]
void csSharp(uint3 i : SV_DispatchThreadID) {
    uint2 tile, at; if (!pixel(i.x, 0u, 16u, tile, at) || any(at >= p.size)) return;
    const float4 a = tex[p.b.x].Load(int3(at, 0)); const float3 x = a.rgb + tex[p.c.x].Load(int3(at, 0)).rgb + (1.0 - a.a) * tex[p.b.y].Load(int3(at, 0)).rgb;
    img[p.a.x][at] = 0.0, img[p.a.y][at] = 0.0, img[p.a.z][at] = float4(x, 1.0), img[p.step & 255u][at] = 0.0, img[p.step >> 8 & 255u][at] = 0.0, img[p.step >> 16][at] = 0.0;
}

// ---- the walk ----------------------------------------------------------------------------------------------------------------------------------
// A line over the view: at a depth whose disc is c it is at px + o c. `spread`: how large a cell a place stands for, per px of disc
struct Way { float2 px, o, per, half_, back; float spread, eps; };
struct Met { int2 at; int l; bool one; float hit; };
// What the line meets next beyond `c`, by cells, large ones first; what lies nearer than `gone` has been counted. A cell's four numbers are the
// nearest and the farthest disc in it of the near part and of the far part; at the last level the cell's own two
bool next(Way w, inout float c, inout int l, float gone, float stop, inout float steps, out Met m) {
    m = {};
    [loop] for (uint j = 0; j < 48u; ++j) {
        steps += 1.0;
        const float size = float(1u << l), least = max(w.spread * abs(c), 0.71); const bool leaf = size * 0.70710678 <= least;
        const int2 at = int2(floor((w.px + w.o * c - w.back) / size));
        const float2 to = ((float2(at) + w.half_) * size - w.px) * w.per;                          // where the way leaves the cell
        const float end = min(max(to.x, to.y), c) - w.eps, slack = p.f.w * 1.4 * least + 0.3;
        const float4 b = tight(leaf ? tex[p.b.z].Load(int3(at, l)).xxyy : tex[p.b.w].Load(int3(at, l - 1)));
        const bool near_ = b.x >= end && b.y <= min(c, gone - 2.0 * slack) + slack, far_ = b.z >= end && b.w <= c + slack;
        if (near_ || far_) { if (leaf) { m = { at, l, near_, near_ ? b.x : b.z }; return true; } --l; continue; }
        c = end; if (c < stop) return false;
        l = min(l + 1, 6);
    }
    return false;
}
// What the near part mirrors, from where the lens's point `o` sees it: true where it stands elsewhere than its surface. `widest`: how soft it is
bool mirrored(Way w, float2 h, float hit, float size, out float3 shown, out float widest) {
    shown = 0.0, widest = 0.0; const int2 s = int2(h); float4 D = tex[p.c.y].Load(int3(s, 0)); const float2 by = D.xy * w.o.x + D.zw * w.o.y;
    if (dot(by, by) < 0.09 * size * size) return false;                                             // less than a third of the cell that is read
    const float mine = tex[p.c.z].Load(int3(s, 0)).x; float2 r = h + by;
    for (uint k = 0; k < uint(p.g.y); ++k) {
        const int3 t = int3(int2(floor(r)), 0); if (!same(tex[p.c.z].Load(t).x, mine, 0.95)) return false;               // beyond the picture: nothing, so another's
        D = tex[p.c.y].Load(t); const float2 go = D.xy * w.o.x + D.zw * w.o.y, off = h + go - r;
        if (dot(off, off) < 1.0 + 0.0025 * dot(go, go)) {
            const float2 u = D.xy + float2(hit, 0), v = D.zw + float2(0, hit); widest = sqrt(max(dot(u, u), dot(v, v)));
            const float4 own = tex[p.b.z].Load(t); int e = clamp(int(0.5 + 0.5 * log2(max(w.spread * w.spread * abs(u.x * v.y - u.y * v.x), 1.0))), 0, 5);
            for (; e > 0; --e) {                                                                      // the largest cell that is still the mirror
                const float2 uv = r / (float(1 << e) * float2(last_(e) + 1)); const float4 x = tex[p.b.z].SampleLevel(samplers[1], uv, float(e));
                if (abs(x.x - own.x) < p.f.w * float(1 << e) + 0.3 && abs(x.w - own.w) < 0.2 * own.w + 1.0) { shown = tex[p.c.x].SampleLevel(samplers[1], uv, float(e)).rgb / max(x.z, 1e-3); return true; }
            }
            shown = tex[p.c.x].Load(t).rgb / max(own.z, 1e-3); return true;
        }
        r = h + go;
    }
    return false;
}
// The light of what was met, between the four nearest cells where they all hold it, else its own cell's; `apart`: what it mirrors and how far a mirror's matrix reaches, where that is apart
float4 lightOf(Way w, Met m, float2 h, out float4 apart) {
    const int l = clamp(int(0.5 + log2(max(w.spread * abs(m.hit), 1.0))), 0, 5); const float size = float(1 << l), slack = p.f.w * size + 0.3; apart = 0.0;
    const float2 uv = h / (size * float2(last_(l) + 1)); const float4 v = tex[p.b.z].SampleLevel(samplers[1], uv, float(l));
    if (m.one && abs(tight(v.x) - m.hit) < slack) {
        const float by = 1.0 / max(v.z, 1e-3); if (v.w > 0.05) apart = float4(tex[p.c.x].SampleLevel(samplers[1], uv, float(l)).rgb * by, v.w);
        return float4(tex[p.b.x].SampleLevel(samplers[1], uv, float(l)).rgb * by, v.z);
    }
#ifndef OWN
    const float2 t = h / size, base = floor(t - 0.5), f = t - 0.5 - base; float4 sum = 0.0; const float4 d = tex[p.b.z].Load(int3(m.at, m.l));
    for (uint k = 0; k < 4u; ++k) {
        const int2 by = int2(k & 1u, k >> 1u); const int3 q = int3(int2(base) + by, l); const float4 x = tex[p.b.z].Load(q);
        const float much = (by.x == 1 ? f.x : 1.0 - f.x) * (by.y == 1 ? f.y : 1.0 - f.y) + 1e-3;
        if (x.z > 0.004 && abs(tight(x.x) - m.hit) < slack) { sum += float4(tex[p.b.x].Load(q).rgb, x.z) * much; if (x.w > 0.05) apart += float4(tex[p.c.x].Load(q).rgb, x.w * x.z) * much; } else if (abs(tight(x.y) - m.hit) < slack) sum += float4(tex[p.b.y].Load(q).rgb, 1.0) * much;
    }
    const float a = m.one && d.z > 0.004 ? d.z : 1.0;
#else
    const float4 d = tex[p.b.z].Load(int3(m.at, m.l)); const float a = d.z; float4 sum = 0.0;
#endif
    if (sum.a > 0.0) { const float by = 1.0 / sum.a; apart *= by; return float4(sum.rgb * by, a); }
    if (m.one && d.z > 0.004) { apart = float4(tex[p.c.x].Load(int3(m.at, m.l)).rgb / d.z, d.w); return float4(tex[p.b.x].Load(int3(m.at, m.l)).rgb / d.z, a); }
    return float4(tex[p.b.y].Load(int3(m.at, m.l)).rgb, 1.0);
}
// 6: the places. a: images of near soft light, far soft, sharp; c.w: tiles; f: bias of the level, softness from and to, slack in cells; g.x: places a pixel, g.y mirrors' steps, g.z softness from which half of them do;
// step: images of soft light mirrored by sharp things, of what is a little soft, of what soft near things mirror sharply (8 bits each). p.places: from 16 n on, n for each of 4 x 4 px
[shader("compute")] [numthreads(64, 1, 1)]
void csAsk(uint3 i : SV_DispatchThreadID) {
    uint2 tile_, at; if (!pixel(i.x, STEP + 1u, 16u >> STEP, tile_, at) || any((at << STEP) >= p.size)) return;
    const float4 tile = tex[p.c.w].Load(int3(tile_, 0)); const float2 px = (float2(at) + 0.5) * float(1u << STEP), full = float2(p.size);
    uint n = uint(p.g.x); if (STEP == 0 && tile.w >= 512.0 * p.g.z) n = max(n >> 1, 1u);
    const uint2 e = (at ^ uint2(at.y, 0u)) & 3u; const uint turn = (e.x & 1u) | (at.y & 1u) << 1 | (e.x & 2u) << 1 | (at.y & 2u) << 2;       // which of the common places this pixel asks: each 2 x 2 a run of them
    const float first = tight(tile.x), last = tight(tile.y);
    Way w; w.px = px, w.spread = sqrt(kPi / float(16u * n)) * exp2(p.f.x);
    float4 near = 0.0, far = 0.0, sharp = 0.0, glow = 0.0, mid = 0.0; float3 over = 0.0; float steps = 0.0, met = 0.0;
    for (uint k = 0; k < n; ++k) {
        float2 o = p.places[n * (16u + turn) + k]; o = select(abs(o) < 1e-3, float2(1e-3), o); const bool2 right = o > 0.0;                // as c falls, the place moves against o
        w.o = o, w.per = 1.0 / o, w.half_ = select(right, float2(0), float2(1)), w.back = select(right, float2(1e-3), float2(-1e-3)), w.eps = 2e-3 / max(length(o), 0.02);
        const float2 a = (0.02 - px) * w.per, b = (full - 0.02 - px) * w.per; const float2 in = max(a, b), out_ = min(a, b);                  // the part of the line that lies over the picture
        float left = 1.0, c = min(first + 0.01, min(in.x, in.y)), gone = 1e9; const float stop = max(last - 1.0, max(out_.x, out_.y)); int l = int(p.g.w); Met m;
        if (c < first && tex[p.b.z].Load(int3(int2(px + o * c), 0)).x > c + 1.0) continue;                                                      // it comes in from outside behind what stands at the rim
        for (uint j = 0; j < 5u; ++j) {
            if (!next(w, c, l, gone, stop, steps, m)) break;
            const float2 h = clamp(px + o * m.hit, 0.01, full - 0.01); float4 apart = 0.0;
#ifdef NOLIGHT
            float4 x = float4(m.hit, 0, 0, 1);
#else
            float4 x = lightOf(w, m, h, apart);
#endif
            if (x.a > 0.98) x.a = 1.0;
            float3 shown = 0.0; float widest; bool mirrors = false;
            if (apart.w > 0.2) mirrors = mirrored(w, h, m.hit, max(w.spread * abs(m.hit), 1.0), shown, widest);
            if (!mirrors) x.rgb += apart.rgb;
            const float by = left * x.a; left -= by; const float4 y = float4(x.rgb, 1.0) * by; shown *= by;
            if (STEP > 0) { if (m.hit > 0.0) near += y + float4(shown, 0); else far += y + float4(shown, 0); }
            else {
                const float s = abs(m.hit), soft = smoothstep(p.f.y, p.f.z, s), some = (1.0 - soft) * smoothstep(0.6, 1.4, s);
                if (m.hit > 0.0) near += y * soft; else far += y * soft;
                mid += y * some, sharp += y * (1.0 - soft - some);
                if (mirrors) {                                                                     // as soft as the softer of the two, where that can be shared
                    const float softer = smoothstep(p.f.y, p.f.z, widest), both = min(soft, softer), only = max(softer - soft, 0.0); if (m.hit > 0.0) near.rgb += shown * both; else far.rgb += shown * both;
                    glow += float4(shown, by) * only; if (m.hit > 0.0) over += shown * (1.0 - both - only); else sharp.rgb += shown * (1.0 - both - only);
                }
            }
            if (!m.one || left < 0.004) break;
            gone = m.hit, c = min(c, m.hit) - w.eps;
        }
        if (left < 1.0) met += 1.0;                                                               // what the view doesn't show: the other places stand for it
    }
    const float by = 1.0 / max(met, 1.0);
    img[p.a.x][at] = near * by, img[p.a.y][at] = far * by;
    if (STEP == 0) img[p.a.z][at] = sharp * by, img[p.step & 255u][at] = glow * by, img[p.step >> 8 & 255u][at] = mid * by, img[p.step >> 16][at] = float4(over * by, 0.0);
    if (p.seed != 0u) for (uint y = 0; y < (1u << STEP); ++y) for (uint x = 0; x < (1u << STEP); ++x) img[p.seed][(at << STEP) + uint2(x, y)] = float4(steps / float(n), float(STEP), met / float(n), 1);
}

// ---- small and bright things, each drawn as the figure of light that the lens makes of it ------------------------------------------------------------
// A cell of 8 px that holds light far above what is around it hands the excess on as a record: how much, where from, its disc and what a mirror's
// matrix adds. Through a pixel p it is seen from the lens's point o = M^-1 (at - p), M = c I + D, if |o| < 1 and nothing nearer stands in that line:
// so its rim is exact and nothing in it is by chance.
struct Glint { float3 light; float disc; float2 at; float whose, much; float4 back; float3 round, wide; float2 pad; };        // back: M^-1 by columns; round: |o|^2 as a form in at - p; wide: how the light is spread about `at`
static const uint kGlints = 8192u, kMost = 31u;                       // records; of a tile
Glint* glint(uint k) { return (Glint*)(p.glints + 1) + k; }
uint* sown(uint2 tile) { return (uint*)(p.glints + 1 + 5u * kGlints) + (kMost + 1u) * (tile.y * ((p.size.x + 15u) / 16u) + tile.x); }
float lum(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
// 8: how bright each 8 x 8 px are. a.x: out
groupshared float gSum[64];
[shader("compute")] [numthreads(8, 8, 1)]
void csMean(uint3 i : SV_DispatchThreadID, uint3 g : SV_GroupID, uint k : SV_GroupIndex) {
    const int3 q = int3(i.xy, 0); const float4 n = tex[p.b.x].Load(q); gSum[k] = lum(n.rgb + tex[p.c.x].Load(q).rgb + (1.0 - n.a) * tex[p.b.y].Load(q).rgb);
    GroupMemoryBarrierWithGroupSync();
    if (k == 0u) { float sum = 0.0; for (uint j = 0; j < 64u; ++j) sum += gSum[j]; img[p.a.x][g.xy] = sum / 64.0; }
}
struct Seen { float3 light; float disc; float4 D; float narrow; };
Seen seen(int2 at, bool mirror) {
    const float4 d = tex[p.b.z].Load(int3(at, 0)); Seen o; o.disc = d.x, o.D = 0.0, o.light = 0.0, o.narrow = 0.0; if (d.z < 0.004 || mirror && d.w < 0.05) return o;
    o.light = tex[mirror ? p.c.x : p.b.x].Load(int3(at, 0)).rgb, o.narrow = abs(d.x);
    if (mirror) { o.D = tex[p.c.y].Load(int3(at, 0)); const float2 u = o.D.xy + float2(d.x, 0), v = o.D.zw + float2(0, d.x); const float a = dot(u, u) + dot(v, v), b = abs(u.x * v.y - u.y * v.x); o.narrow = b / sqrt(max(0.5 * (a + sqrt(max(a * a - 4.0 * b * b, 0.0))), 1e-6)); }
    return o;
}
// 9: the excess of each 8 x 8 px, taken out of the view. a.x: the means; f: how many times the mean stays, from and to which softness, how much its figure must add to the mean
groupshared float gMuch[2][64]; groupshared uint gTop[2]; groupshared float gKeep[2];
[shader("compute")] [numthreads(8, 8, 1)]
void csGlint(uint3 i : SV_DispatchThreadID, uint k : SV_GroupIndex) {
    if (k == 0u) gTop[0] = gTop[1] = 0u, gKeep[0] = gKeep[1] = 0.0;
    GroupMemoryBarrierWithGroupSync();
    const float2 uv = (float2(i.xy) + 0.5) / float2(all_()), by = 8.0 / float2(all_()); float mean = 0.0;
    for (uint j = 0; j < 4u; ++j) mean += 0.25 * tex[p.a.x].SampleLevel(samplers[1], uv + by * (float2(j & 1u, j >> 1u) * 2.0 - 1.0), 0.0).x;
    for (uint m = 0; m < 2u; ++m) {
        gMuch[m][k] = 0.0; if (any(i.xy >= p.size)) continue;
        const float3 x = tex[m == 1u ? p.c.x : p.b.x].Load(int3(i.xy, 0)).rgb; const float l = lum(x); if (l <= p.f.x * mean) continue;
        const Seen s = seen(int2(i.xy), m == 1u); const float w = (1.0 - p.f.x * mean / l) * smoothstep(p.f.y, p.f.z, s.narrow);
        if (w > 0.0) { gMuch[m][k] = w; uint old; InterlockedMax(gTop[m], uint(min(l * w * 16.0, 6e7)) << 6 | k, old); }
    }
    GroupMemoryBarrierWithGroupSync();
    if (k == 0u) for (uint m = 0; m < 2u; ++m) {
        if (gTop[m] == 0u) continue;
        const int2 corner = int2(i.xy), top = corner + int2(gTop[m] & 7u, gTop[m] >> 3 & 7u); const Seen t = seen(top, m == 1u);          // what the brightest pixel shows, and what stands and turns as it does
        float3 light = 0.0; float2 at = 0.0; float3 wide = 0.0; float all = 0.0, disc = 0.0; float4 D = 0.0;
        for (uint j = 0; j < 64u; ++j) {
            if (gMuch[m][j] <= 0.0) continue;
            const int2 q = corner + int2(j & 7u, j >> 3); const Seen s = seen(q, m == 1u); const float4 e = s.D - t.D;
            gMuch[m][j] *= saturate(2.0 - abs(s.disc - t.disc) / (0.05 * abs(t.disc) + 0.5)) * saturate(2.0 - sqrt(dot(e, e)) / (0.1 * sqrt(dot(t.D, t.D)) + 0.5));
            const float3 x = s.light * gMuch[m][j]; const float l = lum(x); const float2 y = float2(q - corner) + 0.5;
            light += x, all += l, at += l * y, wide += l * float3(y.x * y.x, y.x * y.y, y.y * y.y), disc += l * s.disc, D += l * s.D;
        }
        if (all <= 0.0) continue;
        at /= all, wide = wide / all - float3(at.x * at.x, at.x * at.y, at.y * at.y) + float3(1.0, 0.0, 1.0) / 12.0, disc /= all, D /= all;
        const float2 u = D.xy + float2(disc, 0), v = D.zw + float2(0, disc); const float det = u.x * v.y - u.y * v.x;              // M = (u v) by columns
        const float3 r = float3(u.x * u.x + v.x * v.x, u.x * u.y + v.x * v.y, u.y * u.y + v.y * v.y); const float area = kPi * abs(det);  // M M^T
        const float keep = smoothstep(p.f.w, 2.0 * p.f.w, all / max(area, 1.0) / max(mean, 1e-6)); if (keep <= 0.0 || area < 1.0) continue;
        uint n; InterlockedAdd(*(uint*)p.glints, 1u, n); if (n >= kGlints) continue;
        const float whose = tex[p.c.z].Load(int3(top, 0)).x; const float dd = 1.0 / (r.x * r.z - r.y * r.y);
        Glint g; g.light = light * keep / area, g.disc = disc, g.at = float2(corner) + at, g.whose = m == 1u ? whose : 0.0, g.much = all, g.back = float4(v.y, -u.y, -v.x, u.x) / det, g.round = float3(r.z, -r.y, r.x) * dd, g.wide = wide, g.pad = 0.0;
        *glint(n) = g; gKeep[m] = keep;
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint m = 0; m < 2u; ++m) { const float w = gMuch[m][k] * gKeep[m]; if (w > 0.0) { const uint at = m == 1u ? p.c.x : p.b.x; const float4 x = img[at][i.xy]; img[at][i.xy] = float4(x.rgb * (1.0 - w), x.a); } }
}
// 10: which tiles each reaches, by way of tiles of 128 px (a.x 1: these); list 4: the tiles that have any
static const uint kWide = 1023u;                                                                       // of a tile of 128 px
bool reaches(uint k, float2 mid, float half_) {
    const Glint g = *glint(k); const float3 r = g.round; const float2 reach = sqrt(float2(r.z, r.x) / (r.x * r.z - r.y * r.y)) + 0.5 + 1.8 * sqrt(g.wide.xz);
    return all(abs(g.at - mid) - half_ <= reach);
}
uint* wide_(uint2 at) { return (uint*)(p.glints + 1 + 5u * kGlints) + (kMost + 1u) * ((p.size.x + 15u) / 16u) * ((p.size.y + 15u) / 16u) + (kWide + 1u) * (at.y * ((p.size.x + 127u) / 128u) + at.x); }
[shader("compute")] [numthreads(8, 8, 1)]
void csSow(uint3 i : SV_DispatchThreadID) {
    const uint size = p.a.x == 1u ? 128u : 16u; if (any(i.xy >= (p.size + size - 1u) / size)) return;
    const float2 mid = (float2(i.xy) + 0.5) * float(size); uint n = 0u;
    if (size == 128u) { uint* to = wide_(i.xy); const uint all = min(*(uint*)p.glints, kGlints); for (uint k = 0; k < all; ++k) if (reaches(k, mid, 64.0)) { if (n < kWide) to[1u + n] = k; ++n; } to[0] = min(n, kWide); return; }
    uint* from = wide_(i.xy / 8u); uint* to = sown(i.xy); const uint all = from[0];
    for (uint j = 0; j < all; ++j) { const uint k = from[1u + j]; if (reaches(k, mid, 8.0)) { if (n < kMost) to[1u + n] = k; ++n; } }
    to[0] = n; if (n > 0u) put(4u, i.x | i.y << 16);
}
// 11: their light. a.x: out; c.w: tiles
[shader("compute")] [numthreads(64, 1, 1)]
void csLit(uint3 i : SV_DispatchThreadID) {
    uint2 tile_, at; if (!pixel(i.x, 4u, 16u, tile_, at) || any(at >= p.size)) return;
    const float4 tile = tex[p.c.w].Load(int3(tile_, 0)); uint* mine = sown(tile_); const uint n = min(mine[0], kMost); const float2 px = float2(at) + 0.5; float3 sum = 0.0; float steps = 0.0;
    for (uint k = 0; k < n; ++k) {
        const Glint g = *glint(mine[1u + k]); const float2 d = g.at - px, h = float2(g.round.x * d.x + g.round.y * d.y, g.round.y * d.x + g.round.z * d.y); const float u = sqrt(max(dot(d, h), 1e-8)); const float2 up = h / u;
        const float across = dot(up, up), spread = 12.0 * (g.wide.x * up.x * up.x + 2.0 * g.wide.y * up.x * up.y + g.wide.z * up.y * up.y);          // the rim is as soft as the pixel and the thing itself are wide across it
        const float much = saturate(0.5 + (1.0 - u) / sqrt(across + spread)); if (much <= 0.0) continue;
        float2 o = g.back.xy * d.x + g.back.zw * d.y; o *= 0.999 / max(length(o), 1.0); o = select(abs(o) < 1e-3, float2(1e-3), o);
        const float2 from = px + o * g.disc; float open = 1.0;
        if (g.whose > 0.0) { if (any(from < 0.0) || any(from >= float2(p.size))) continue; if (!same(tex[p.c.z].Load(int3(int2(from), 0)).x, g.whose, 0.8)) continue; }
        const float slack = 0.03 * abs(g.disc) + 1.0;
        if (tile.x > g.disc + slack) {
            const bool2 right = o > 0.0; Way w; w.px = px, w.spread = p.g.x, w.o = o, w.per = 1.0 / o, w.half_ = select(right, float2(0), float2(1)), w.back = select(right, float2(1e-3), float2(-1e-3)), w.eps = 2e-3 / max(length(o), 0.02);
            const float2 a = (0.02 - px) * w.per, b = (float2(p.size) - 0.02 - px) * w.per; const float2 in = max(a, b); float c = min(tile.x + 0.01, min(in.x, in.y)), gone = 1e9; int l = 3; Met m;
            for (uint j = 0; j < 4u; ++j) {
                if (!next(w, c, l, gone, g.disc + slack, steps, m) || m.hit <= g.disc + slack) break;
                const float a_ = m.one ? tex[p.b.z].Load(int3(m.at, m.l)).z : 1.0; open *= a_ > 0.98 ? 0.0 : 1.0 - a_; if (open < 0.01) break;
                gone = m.hit, c = min(c, m.hit) - w.eps;
            }
        }
        sum += g.light * much * open;
    }
    img[p.a.x][at] = float4(sum, float(mine[0]));
}

// 7: together. a, step: as in 6; b: near and far of every 2nd pixel, of every 4th; c.z whose surface, c.w tiles; seed: out
void shared(float2 at, uint near_, uint far_, inout float4 near, inout float4 far) {                      // the mean over 4 x 4 of the image's pixels: every part of the places once, wherever `at` lies
    const float2 size = float2(tex_size(near_)), b = floor(at - 0.5), f = at - 0.5 - b;
    const float2 where[3] = { b - 0.5 - (1.0 - f) / (3.0 - 2.0 * f), b + 1.0, b + 2.5 + f / (1.0 + 2.0 * f) }, much[3] = { (3.0 - 2.0 * f) / 8.0, float2(0.5), (1.0 + 2.0 * f) / 8.0 };
    for (uint y = 0; y < 3u; ++y) for (uint x = 0; x < 3u; ++x) { const float2 uv = float2(where[x].x, where[y].y) / size; const float w = much[x].x * much[y].y; near += tex[near_].SampleLevel(samplers[1], uv, 0.0) * w, far += tex[far_].SampleLevel(samplers[1], uv, 0.0) * w; }
}
uint2 tex_size(uint k) { uint2 s; tex[k].GetDimensions(s.x, s.y); return s; }
float3 soft_(float2 at, uint near_, uint far_) { float4 near = 0.0, far = 0.0; shared(at, near_, far_, near, far); return far.a > 0.0 ? near.rgb + (1.0 - near.a) * far.rgb / far.a : near.rgb / max(near.a, 1e-3); }
[shader("compute")] [numthreads(8, 8, 1)]
void csTogether(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= p.size)) return;
    const float4 tile = tex[p.c.w].Load(int3(i.xy / 16u, 0)); const uint kind = uint(tile.z), sides = uint(tile.w) & 511u; const float2 at = float2(i.xy) + 0.5;
    if (kind == 0u) { img[p.seed][i.xy] = float4(img[p.a.z][i.xy].rgb, 1.0); return; }
    float coarser = 0.0;                                                                                  // how much the next coarser mean counts here
    if (sides != 0u) { const float2 in = float2(i.xy % 16u) + 0.5; float away = 99.0; for (int k = 0; k < 9; ++k) if ((sides >> k & 1u) != 0u) { const int2 by = int2(k % 3, k / 3) - 1; away = min(away, length(select(by < 0, in, select(by > 0, 16.0 - in, float2(0))))); } coarser = saturate(kind == 1u ? (7.5 - away) / 5.0 : (12.0 - away) / 10.0); }
    float3 o = 0.0, rough = 0.0; if (coarser > 0.0 || kind == 3u) { if (kind == 1u) rough = soft_(at / 2.0, p.b.x, p.b.y); else rough = soft_(at / 4.0, p.b.z, p.b.w); }
    if (kind == 3u) o = rough;
    else if (kind == 2u) o = coarser < 1.0 ? soft_(at / 2.0, p.b.x, p.b.y) : 0.0;
    else if (coarser < 1.0) {
        float4 near = 0.0, far = 0.0, mid = 0.0; const float4 own = img[p.step & 255u][i.xy]; shared(at, p.a.x, p.a.y, near, far);
        for (int k = 0; k < 4; ++k) mid += 0.25 * tex[p.step >> 8 & 255u].SampleLevel(samplers[1], (float2(i.xy) + float2(k & 1, k >> 1)) / float2(p.size), 0.0);
        const float4 sharp = img[p.a.z][i.xy]; const float back = img[p.a.y][i.xy].a, all = sharp.a + mid.a + back; float3 rest = sharp.rgb + mid.rgb;
        if (own.a > 0.0) {
            const float mine = tex[p.c.z].Load(int3(i.xy, 0)).x; float4 glow = 0.0;
            for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) { const int2 q = clamp(int2(i.xy) + int2(x, y) - 2, int2(0), int2(p.size) - 1); if (same(tex[p.c.z].Load(int3(q, 0)).x, mine, 0.9)) glow += img[p.step & 255u][q]; }
            rest += glow.a > 0.0 ? glow.rgb / glow.a * own.a : own.rgb;
        }
        if (far.a > 0.0) rest += far.rgb / far.a * back;
        if (all > 1e-3) rest /= all; else if (far.a > 0.0) rest = far.rgb / far.a;
        o = (all > 1e-3 || far.a > 0.0 ? near.rgb + (1.0 - near.a) * rest : near.rgb / max(near.a, 1e-3)) + img[p.step >> 16][i.xy].rgb;
    }
    o = lerp(o, rough, coarser); if (p.a.w != 0u && sown(i.xy / 16u)[0] > 0u) o += img[p.a.w][i.xy].rgb;
    img[p.seed][i.xy] = float4(o, 1.0);
}
