#include "common.slang"
// The lens as places to ask from, as it would be built. Each point `o` of the lens sees, through a pixel p, the place p + o c of the view at the
// depth whose disc is c: a line through two height fields (the view's near part and its far part), walked cell by cell from near to far. What
// it meets is read at a size that all places together cover the disc with. Neighbouring pixels ask from different points and share what is soft.
//
// The view, with smaller copies: b.x near (light times share, share), b.y far (light, -), b.z discs (near's, far's, near's share, how far a mirror's
// matrix reaches at most), b.w bounds of the discs; c.x what the near part mirrors (times share), c.y its matrix D, c.z whose surface it is.
int2 last_(uint l) { return int2(max(p.size >> l, uint2(1))) - 1; }

// 0: the view as the forms' textures hold it. a: near, far, discs (from, 32 bits); the rest as above
[shader("compute")] [numthreads(8, 8, 1)]
void csTake(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= p.size)) return;
    const float4 n = img[p.a.x][i.xy], D = img[p.c.y][i.xy]; float2 d = img[p.a.z][i.xy].xy; if (d.y < -1e4) d.y = d.x;
    if (p.g.x > 0.0) { const float2 a = abs(d); d = sign(d) * sqrt(max(a * a - 2.0 * smoothstep(0.6, 1.4, a) - 4.0 * smoothstep(p.f.y, p.f.z, a), 0.0)); }   // the mean over 2 x 2 or 4 x 4 px widens a disc by this much
    img[p.b.x][i.xy] = n, img[p.b.y][i.xy] = img[p.a.y][i.xy], img[p.b.z][i.xy] = float4(n.a > 0.0 ? d.x : d.y, d.y, n.a, sqrt(max(dot(D.xy, D.xy), dot(D.zw, D.zw))));
}
// 1: a smaller copy: each 2 x 2 told apart again into what is near and what is far; and the bounds. a.x: the level to make
[shader("compute")] [numthreads(8, 8, 1)]
void csLess(uint3 i : SV_DispatchThreadID) {
    const uint l = p.a.x; const uint2 size = max(p.size >> l, uint2(1)); if (any(i.xy >= size)) return;
    const int2 most = last_(l - 1u);
    if (l < 6u) {
        float4 near[4], m[4]; float3 far[4]; float c[8], w[8], D4[4];
        for (uint k = 0; k < 4u; ++k) {
            const int3 q = int3(min(int2(2u * i.xy + uint2(k & 1u, k >> 1u)), most), l - 1u); const float4 d = tex[p.b.z].Load(q);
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
            if (first) n += near[k], cn += ca * a, D += D4[k] * a, mirror += m[k].rgb; else if (a > 0.0) f += near[k], cf += ca * a;
            if (second) n += float4(far[k] * v, v), cn += cb * v; else f += float4(far[k] * v, v), cf += cb * v;
            if (first && !second || cut < -1e8) f += float4(far[k], 1.0) * (a * 0.01), cf += cb * (a * 0.01);        // what the near part hides, where nothing shows it
        }
        img[p.b.x + l][i.xy] = n * 0.25, img[p.b.y + l][i.xy] = float4(f.rgb / max(f.a, 1e-6), 1.0), img[p.c.x + l][i.xy] = float4(mirror * 0.25, 0.0);
        img[p.b.z + l][i.xy] = float4(cn / max(n.a, 1e-6), f.a > 1e-6 ? cf / f.a : cn / max(n.a, 1e-6), n.a * 0.25, D / max(n.a, 1e-6));
    }
    const bool2 odd = (most & 1) == 0; float4 o = float4(-2e4, 2e4, -2e4, 2e4);              // a level of odd size: its last cell takes three
    for (int y = 0; y < 3; ++y) for (int x = 0; x < 3; ++x) {
        const bool in = (x < 2 || odd.x && i.x == size.x - 1u) && (y < 2 || odd.y && i.y == size.y - 1u); const int3 q = int3(min(int2(2u * i.xy) + int2(x, y), most), l - 1u);
        const float4 b = l == 1u ? tex[p.b.z].Load(q).xxyy : tex[p.b.w].Load(int3(q.xy, l - 2u));
        if (in) o = float4(max(o.x, b.x), min(o.y, b.y), max(o.z, b.z), min(o.w, b.w));
    }
    img[p.b.w + l - 1u][i.xy] = o;                                                        // bounds begin at level 1
}
// 2: for each tile of 16 px the nearest disc that reaches into it, the farthest, the widest. a.x: tiles' image; f.x: how far to look, px
[shader("compute")] [numthreads(8, 8, 1)]
void csFirst(uint3 i : SV_DispatchThreadID) {
    const int2 size = int2((p.size + 15u) / 16u), at = int2(i.xy), have = last_(4u); if (any(at >= size)) return;
    const int most = int(ceil(p.f.x / 16.0)) + 1, wide = 2 * most + 1; float first = -2e4, last = 2e4, widest = 0.0;
    [loop] for (int k = 0; k < wide * wide; ++k) {
        const int2 by = int2(k % wide, k / wide) - most, q = at + by;
        const float2 off = max(abs(float2(by)) - 1.0, 0.0); const float away = 16.0 * sqrt(dot(off, off)); const float4 b = tex[p.b.w].Load(int3(clamp(q, int2(0), have), 3));
        const bool in = all(q >= 0) && all(q < size) && max(abs(b.x), abs(b.w)) + 1.0 >= away;
        const float top = abs(b.x) + 1.0 >= away ? b.x : -away;                             // else only its farther things reach
        first = max(first, in ? top : -2e4), last = min(last, in ? b.w : 2e4), widest = max(widest, in ? max(abs(b.x), abs(b.w)) : 0.0);
    }
    img[p.a.x][i.xy] = float4(first, last, widest, 0);
}
float2 round_(float2 u) {                                                               // the square onto the disc, evenly, rings staying rings
    const float2 q = 2.0 * u - 1.0; if (all(q == 0.0)) return 0.0;
    const bool x = abs(q.x) > abs(q.y); const float r = x ? q.x : q.y, a = x ? (kPi / 4.0) * (q.y / q.x) : (kPi / 2.0) - (kPi / 4.0) * (q.x / q.y);
    return r * float2(cos(a), sin(a));
}
// What was met at h, a surface with the disc `hit`: its light read between the four nearest cells, of those the ones that hold it, in whichever
// part. `x`: as its own cell has it. Where all four hold it, one read tells (their mean is what it is) and one more takes the light.
float3 between(float2 h, int l, float hit, bool one, float4 x, float slack, uint image) {
    const float size = float(1 << l); const int2 last = last_(l); const float2 t = h / size, uv = clamp(t / float2(last + 1), 0.5 / float2(last + 1), 1.0 - 0.5 / float2(last + 1));
    const float4 mean = tex[p.b.z].SampleLevel(samplers[1], uv, float(l));
    if (one && abs(mean.x - hit) < slack) { const float4 v = tex[image].SampleLevel(samplers[1], uv, float(l)); return v.rgb / max(mean.z, 1e-3); }
    if (image != p.b.x) return x.rgb;
    const float2 base = floor(t - 0.5), f = t - 0.5 - base; float4 sum = float4(x.rgb, 1.0) * 1e-3;
    for (uint k = 0; k < 4u; ++k) {
        const int2 by = int2(k & 1u, k >> 1u); const int3 q = int3(clamp(int2(base) + by, int2(0), last), l); const float4 d = tex[p.b.z].Load(q);
        const float w = (by.x == 1 ? f.x : 1.0 - f.x) * (by.y == 1 ? f.y : 1.0 - f.y);
        if (d.z > 0.004 && abs(d.x - hit) < slack) sum += tex[p.b.x].Load(q) * w; else if (abs(d.y - hit) < slack) sum += float4(tex[p.b.y].Load(q).rgb, 1.0) * w;
    }
    return sum.rgb / sum.a;
}
float noise_(uint2 xy) { return frac(52.9829189 * frac(dot(float2(xy), float2(0.06711056, 0.00583715)))); }
// 3: the walk. a: images of near soft light, far soft, sharp, soft light mirrored by sharp things; c.w: tiles, and above 16 bits the image of what soft near things mirror sharply
// f: bias of the level, softness from and to, slack in cells; g: places a pixel, how far places wander in their own cell of the lens, mirrors' steps, how soft everything must be for half the places; step: pixels a side that share, and above 8 bits the image of what is a little soft
[shader("compute")] [numthreads(8, 8, 1)]
void csWalk(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= p.size)) return;
    const float4 tile = img[p.c.w & 0xffffu][i.xy / 16u]; const uint side = p.step & 255u, among = side * side; const float2 full = float2(p.size), px = float2(i.xy) + 0.5;
    if (tile.z < 0.5) { img[p.a.x][i.xy] = 0.0, img[p.a.y][i.xy] = 0.0, img[p.a.w][i.xy] = 0.0, img[p.step >> 8u][i.xy] = 0.0, img[p.c.w >> 16u][i.xy] = 0.0; const float4 a = tex[p.b.x].Load(int3(i.xy, 0)); img[p.a.z][i.xy] = float4(a.rgb + (1.0 - a.a) * tex[p.b.y].Load(int3(i.xy, 0)).rgb, 1.0); return; }
    const float nearest = tile.x * tile.y > 0.0 ? min(abs(tile.x), abs(tile.y)) : 0.0;
    const uint n = nearest > p.g.w ? uint(p.g.x + 1.0) / 2u : uint(p.g.x);                     // nothing nearly sharp in reach: half as many do
    const uint2 cell = i.xy % side; uint turn = 0u;                                          // which of the common places this pixel asks: each 2 x 2 a run of them
    for (uint b = 1u, k = 0u; b < side; b <<= 1u, k += 2u) turn |= (((cell.x ^ cell.y) & b) != 0u ? 1u : 0u) << k | ((cell.y & b) != 0u ? 2u : 0u) << k;
    const float all = float(n * among), foot = kPi / all * exp2(2.0 * p.f.x); const float2 wander = p.g.y * (float2(noise_(i.xy), noise_(i.xy + 37u)) - 0.5) / sqrt(all);
    float4 near = 0.0, far = 0.0, sharp = 0.0, glow = 0.0, mid = 0.0; float3 over = 0.0; float steps = 0.0;
    for (uint k = 0; k < n; ++k) {
        const float2 o = round_(frac(0.5 + float(turn * n + k) * float2(0.7548776662466927, 0.5698402909980532) + wander));
        const float2 per = 1.0 / max(abs(o), 1e-4), way = float2(o.x > 0.0 ? 1.0 : -1.0, o.y > 0.0 ? 1.0 : -1.0);      // as c falls, the place moves against o
        const float len = max(length(o), 0.02);
        float left = 1.0, c = tile.x + 0.01, gone = 1e9; int l = 3;                                // what lies nearer than `gone` has been counted
        for (uint j = 0; j < 40u && left > 0.004; ++j) {
            steps += 1.0;
            const float2 out0 = px + o * c, q = clamp(out0, 0.01, full - 0.01);
            const int least = clamp(int(0.5 + 0.5 * log2(max(foot * c * c, 1.0))), 0, 5);
            l = clamp(l, least, 7);
            const float size = float(1 << l); const int2 at = clamp(int2(floor((q - way * 1e-3) / size)), int2(0), last_(l));
            const float2 edge = (float2(at) + (0.5 - 0.5 * way)) * size, gone_ = max((q - edge) * way * per, 0.0);        // where the way leaves the cell
            const float end = c - max(min(gone_.x, gone_.y), any(q != out0) ? 1.0 : 0.0) - 2e-3 / len;                       // outside the picture its rim goes on
            if (l > least) {
                const float4 b = tex[p.b.w].Load(int3(at, l - 1)); const float slack = p.f.w * float(1 << least) + 0.3;
                if (b.x >= end && b.y <= min(c, gone - 2.0 * slack) + slack || b.z >= end && b.w <= c + slack) { l -= 1; continue; }
                c = end, l += 1; if (c < tile.y - 1.0) break; continue;
            }
            const float slack = p.f.w * size + 0.3; const float4 d = tex[p.b.z].Load(int3(at, l));
            const bool one = d.z > 0.004 && d.x >= end && d.x <= min(c, gone - 2.0 * slack) + slack, two = d.y >= end && d.y <= c + slack && (d.z < 0.996 || !(d.x >= end && d.x <= c + slack));
            if (!one && !two) { c = end, l += 1; if (c < tile.y - 1.0) break; continue; }
            const float hit = one ? d.x : d.y; float4 x = one ? tex[p.b.x].Load(int3(at, l)) : float4(tex[p.b.y].Load(int3(at, l)).rgb, 1.0);
            const float2 h = clamp(px + o * hit, 0.01, full - 0.01);
            if (l > 0) x.rgb = between(h, l, hit, one, x / max(x.a, 1e-3), slack, p.b.x) * x.a;
            if (one && x.a > 0.98) x /= x.a;
            const float soft = smoothstep(p.f.y, p.f.z, abs(hit)), some = (1.0 - soft) * smoothstep(0.6, 1.4, abs(hit)); float softer = soft; float3 shown = 0.0; bool mirrored = false;
            if (one && p.g.z > 0.0) {                                                          // what it mirrors, from where this point of the lens sees it
                const int3 s = int3(int2(floor(h)), 0); float4 D = tex[p.c.y].Load(s);
                if (max(dot(D.xy, D.xy), dot(D.zw, D.zw)) > 0.06) {
                    const float4 mine = tex[p.c.z].Load(s); float2 r = h + D.xy * o.x + D.zw * o.y;
                    for (uint m = 0; m < uint(p.g.z); ++m) {
                        const int3 t = int3(int2(floor(r)), 0); const float4 there = tex[p.c.z].Load(t);
                        if (any(r < 0.0) || any(r >= full) || there.x != mine.x || dot(there.yzw, mine.yzw) < 0.95) break;
                        D = tex[p.c.y].Load(t); const float2 next = h + D.xy * o.x + D.zw * o.y; const float off = length(next - r);
                        if (off < 1.0 + 0.05 * length(next - h)) {
                            const float area = abs((hit + D.x) * (hit + D.w) - D.y * D.z), widest = max(length(D.xy + float2(hit, 0)), length(D.zw + float2(0, hit)));
                            const float4 there_ = tex[p.b.z].Load(t); int e = clamp(int(0.5 + 0.5 * log2(max(foot * area, 1.0))), 0, 5); int3 g; float4 v;
                            for (;; --e) { g = int3(clamp(int2(floor(r / float(1 << e))), int2(0), last_(e)), e), v = tex[p.b.z].Load(g); if (e == 0 || abs(v.x - there_.x) < p.f.w * float(1 << e) + 0.3 && abs(v.w - there_.w) < 0.2 * there_.w + 1.0) break; }     // a cell that is still the mirror
                            shown = tex[p.c.x].Load(g).rgb / max(v.z, 1e-3); if (e > 0) shown = between(r, e, v.x, true, float4(shown, 1.0), p.f.w * float(1 << e) + 0.3, p.c.x);
                            shown *= x.a; const float3 lost = l > 0 ? between(h, l, hit, true, float4(tex[p.c.x].Load(int3(at, l)).rgb / max(d.z, 1e-3), 1.0), slack, p.c.x) : tex[p.c.x].Load(int3(at, l)).rgb / max(d.z, 1e-3);
                            x.rgb = max(x.rgb - lost * x.a, 0.0);
                            softer = smoothstep(p.f.y, p.f.z, widest), mirrored = true; break;
                        }
                        r = next;
                    }
                }
            }
            x *= left, shown *= left, left -= x.a;
            if (hit > 0.0) near += x * soft; else far += x * soft;
            mid += x * some, sharp += x * (1.0 - soft - some);
            if (mirrored) {                                                                     // as soft as the softer of the two, where that can be shared
                const float both = min(soft, softer); if (hit > 0.0) near.rgb += shown * both; else far.rgb += shown * both;
                const float only = max(softer - soft, 0.0); glow += float4(shown * only, x.a * only); if (hit > 0.0) over += shown * (1.0 - both - only); else sharp.rgb += shown * (1.0 - both - only);
            }
            if (one) gone = hit;
            c = min(c, hit) - 2e-3 / len;
            if (!one) break;
        }
        if (left > 0.004) steps += 100.0;                                                         // what the view doesn't show: the other places stand for it
    }
    const float by = 1.0 / float(n);
    img[p.a.x][i.xy] = near * by, img[p.a.y][i.xy] = far * by, img[p.a.z][i.xy] = sharp * by, img[p.a.w][i.xy] = glow * by, img[p.step >> 8u][i.xy] = mid * by, img[p.c.w >> 16u][i.xy] = float4(over * by, 0.0);
    if (p.seed != 0u) img[p.seed][i.xy] = float4(fmod(steps, 100.0) * by, floor(steps / 100.0) * by, 0, 1);
}
// 4: together. What is soft: the mean over the pixels that share their places. a: as in 3; c.z whose surface; seed: out
[shader("compute")] [numthreads(8, 8, 1)]
void csTogether(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= p.size)) return;
    const int side = int(p.step & 255u); float4 near = 0.0, far = 0.0, glow = 0.0; const float4 own = img[p.a.w][i.xy];
    if (side == 4) for (int k = 0; k < 9; ++k) {                                               // 1 2 2 2 1 each way, in nine reads: every part of the places once, and even about the pixel
        const int2 at = int2(k % 3, k / 3) - 1; const float2 uv = (float2(i.xy) + 0.5 + float2(at) * (4.0 / 3.0)) / float2(p.size); const float w = (at.x == 0 ? 0.25 : 0.375) * (at.y == 0 ? 0.25 : 0.375);
        near += tex[p.a.x].SampleLevel(samplers[1], uv, 0.0) * w, far += tex[p.a.y].SampleLevel(samplers[1], uv, 0.0) * w;
    } else { near = img[p.a.x][i.xy], far = img[p.a.y][i.xy]; }
    float4 mid = 0.0; for (int k = 0; k < 4; ++k) mid += 0.25 * tex[p.step >> 8u].SampleLevel(samplers[1], (float2(i.xy) + float2(k & 1, k >> 1)) / float2(p.size), 0.0);
    const float4 sharp = img[p.a.z][i.xy]; const float back = img[p.a.y][i.xy].a, all = sharp.a + mid.a + back; float3 rest = sharp.rgb + mid.rgb;
    if (own.a > 0.0) {
        const float4 mine = tex[p.c.z].Load(int3(i.xy, 0));
        for (int y = 0; y < side; ++y) for (int x = 0; x < side; ++x) { const int2 q = clamp(int2(i.xy) + int2(x, y) - side / 2, int2(0), int2(p.size) - 1); const float4 there = tex[p.c.z].Load(int3(q, 0)); if (there.x == mine.x && dot(there.yzw, mine.yzw) > 0.9) glow += img[p.a.w][q]; }
        rest += glow.a > 0.0 ? glow.rgb / glow.a * own.a : own.rgb;
    }
    if (far.a > 0.0) rest += far.rgb / far.a * back;
    if (all > 1e-3) rest /= all; else if (far.a > 0.0) rest = far.rgb / far.a;
    const float3 over = img[p.c.w >> 16u][i.xy].rgb;
    img[p.seed][i.xy] = float4((all > 1e-3 || far.a > 0.0 ? near.rgb + (1.0 - near.a) * rest : near.rgb / max(near.a, 1e-3)) + over, 1.0);
}
