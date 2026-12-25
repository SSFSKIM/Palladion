#include "common.slang"
// The lens and the shutter as places to ask from (walk.slang), made fast: the picture's tiles of 16 px by what reaches into them. A tile that
// nothing soft or moving reaches is copied; one where all that reaches in is soft is asked at every 2nd or 4th pixel each way, and the discs are made
// smaller by what the wider mean adds; the others are asked at every pixel. A place is a point of the lens and a moment: for each motion that comes
// to the tile it is one straight line over the view (lineOf), and along it what stands nearest is found first and its light read afterwards, so that
// a group's threads stay together.
//
// Images as in walk.slang: b near, far, discs, bounds; c.x mirrored light, c.y its matrix, c.z whose surface and motion, c.w the tiles.
#ifndef STEP
#define STEP 0                                                  // the pixel's side as a power of two
#endif
#ifndef COUNT
#define COUNT 0                                                 // 1: with `steps`: of the mirrored light, how much was found nowhere, how much was asked
#endif
#ifndef RAYS
#define RAYS 0                                                  // paths of light at what a place's own ray meets, where the view shows nothing on its line; 0: such places are left to the pixel's others
#endif
#ifndef SURE
#define SURE 1e9                                                // px of disc that a place's line may go behind all that the view knows there before a ray asks what it met on the way
#endif
#ifndef LONG
#define LONG 0.15                                               // how wide (its deviation, in radii of its disc) a bright thing may be to be drawn as one figure of light; twice that: none
#endif
#ifndef TESTS
#define TESTS 1                                                 // lines by which a bright thing's pixel finds whether it is hidden
#endif
#ifndef LEFT
#define LEFT 0.3                                                // and from which share on that things thinner than a cell leave open
#endif
#ifndef MOVES
#define MOVES 1                                                 // 0: nothing moves while the shutter is open: the lens alone
#endif
static const float kLess[3] = { 0.0, 21.0, 101.0 };              // what the wider mean adds to a disc's square, beyond the 6 px that csTake took off
uint2 all_() { return (p.size + 63u) & ~63u; }                   // the view goes on to whole cells of 64 px, so that every smaller copy is exact
int2 last_(uint l) { return int2(all_() >> l) - 1; }
// The mean over 4 x 4 px widens a disc: its square by 6, or less where the thing is nearly sharp and the mean is of fewer. The view keeps discs less that (`kept`), and the thing itself stands at `whole` of it.
static const float kSoft = 0.3;
float whole(float c) { return c * sqrt(1.0 + 6.0 / (c * c + kSoft)); }
float keptOf(float c) { const float a = c * c, b = a - kSoft - 6.0; return sign(c) * sqrt(max(0.5 * (b + sqrt(b * b + 4.0 * kSoft * a)), 0.0)); }
float loose(float c) { return STEP == 0 ? c : sign(c) * sqrt(c * c + kLess[STEP]); }                 // `tight` undone
float tight(float c) { if (STEP == 0) return c; const float s = max(c * c - kLess[STEP], 0.0); return c < 0.0 ? -sqrt(s) : sqrt(s); }
float4 tight(float4 c) { if (STEP == 0) return c; return sign(c) * sqrt(max(c * c - kLess[STEP], 0.0)); }

// ---- the buffers ----
struct Go { float first, last, group, of; float4 box; };           // of a tile and a motion in it: its nearest and farthest disc, and where to it goes over the picture while the shutter is open (px, least and most); `of` the tile itself: in its first the least soft of what is hidden in it, in its second the farthest disc that shows
#ifndef OWN
#define OWN 8
#endif
#ifndef FEW
#define FEW 32
#endif
static const uint kOwn = OWN, kFew = FEW;                              // motions of a tile's own; of those that come to it
struct Come { uint n, group[kFew]; float2 range[kFew]; };                // its number, and the nearest and farthest disc of what comes
struct Moment { float3 across, down, corner, eye; float lens, focus; float2 pad; float4 then[3], from, side, below; };   // a motion at a moment (lineOf); where what goes with it is then, from where it was in the middle of the shutter, and the lens's middle and its two radii (right, up, ahead of the middle's camera)
struct Boxes {
    uint* list; float4* places; float4* glints; uint* groupOf; Moment* moments; Go* goes; Come* comes;
    uint many; float kr, focus, k; float2 mid; float r, pad;          // moments; of the middle of the shutter: K R, 1 / its focus, K, the picture's middle in px, R
};
Boxes* box() { return (Boxes*)p.box; }
uint tilesAcross() { return (p.size.x + 15u) / 16u; }
Come* comesTo(uint2 tile) { return box()->comes + tile.y * tilesAcross() + tile.x; }
Go* goesFrom(uint2 tile) { return box()->goes + kOwn * (tile.y * tilesAcross() + tile.x); }

// A pixel sees through the lens's point `o` at a moment along a ray. What goes with a motion `g` is where it was in the middle of the shutter, so the
// ray is taken there with it; and there it is a line of the view, straight and even in 1 / depth, so in the disc c too: at a + b c. For what rests
// before a camera that rests a = px, b = o.
struct Line { float2 a, b; };
Line lineOf(uint g, uint moment, float2 px, float2 o) {
    const Moment m = box()->moments[g * box()->many + moment];
    const float3 on = m.lens * (o.x * m.across + o.y * m.down), eye = m.eye + on, way = m.corner + px.x * m.across + px.y * m.down - on * m.focus;       // of the picture, times depth
    const float2 far = way.xy / way.z, by = eye.xy - eye.z * far; Line l; l.a = far + by * box()->focus, l.b = by / box()->kr; return l;
}
// The same over the view's kept discs: what the lens does goes by the kept disc and what the motion does by the thing's own place, which for what stands about `mid` is so much farther on
float farther(float c) { return whole(loose(c)) - c; }
Line keptLine(Line l, float2 o, float mid) { l.a += (l.b - o) * farther(mid); return l; }

// The place X (right, up, ahead of the middle's camera) of what the view shows at `h` with the disc `c`; the normal kept in `packed`.
float3 placeOf(float2 h, float c) { Boxes* b = box(); return float3((h.x - b.mid.x) / b.k, (b.mid.y - h.y) / b.k, 1.0) / max(c / b.kr + b.focus, 1e-6); }
float3 normalOf(float kept) { const uint x = uint(kept); const float2 u = float2(x >> 7 & 127u, x & 127u) / 63.5 - 1.0; float3 s = float3(u, 1.0 - abs(u.x) - abs(u.y)); if (s.z < 0.0) s.xy = (1.0 - abs(s.yx)) * select(s.xy >= 0.0, float2(1), float2(-1)); return normalize(s); }
float3x3 basisOf(float3 n) { const float s = n.z >= 0.0 ? 1.0 : -1.0, a = -1.0 / (s + n.z), b = n.x * n.y * a; return float3x3(float3(1.0 + s * n.x * n.x * a, s * b, -s * n.x), float3(b, s + n.y * n.y * a, -n.y), n); }
// Through which point of a resting lens the middle of the shutter would show in the mirror at X what the lens's point `o` sees in it at another moment, wherever the mirror and
// the eye are by then. What it mirrors stands at Y = X + t r; it moves by dY = X' - X + t (r' - r), and a matrix D is made for the moves of Y that the lens's points make. `near`: 1 / t
float2 pointOf(float3 X, float3 n, float near, uint group, uint moment, float2 o) {
#if MOVES == 0
    return o;
#else
    if (dot(n, X) > 0.0) n = -n;
    const Moment m = box()->moments[group * box()->many + moment]; const float4 at = float4(X, 1.0);
    const float3 to = float3(dot(m.then[0], at), dot(m.then[1], at), dot(m.then[2], at)), n1 = float3(dot(m.then[0].xyz, n), dot(m.then[1].xyz, n), dot(m.then[2].xyz, n));
    const float dist = length(X); const float3 r = reflect(X / dist, n), by = (to - X) * near + reflect(normalize(to - m.from.xyz - o.x * m.side.xyz - o.y * m.below.xyz), n1) - r;
    const float3x3 f = basisOf(r); const float e = box()->r / dist; const float2 d = mul(f, by).xy, u = mul(f, reflect(float3(-e, 0, 0), n)).xy, v = mul(f, reflect(float3(0, e, 0), n)).xy;
    const float det = u.x * v.y - v.x * u.y; return abs(det) > 1e-3 * e * e ? float2(v.y * d.x - v.x * d.y, u.x * d.y - u.y * d.x) / det : 0.0;
#endif
}

// 0: the view as the forms' textures hold it. a: near, far, discs, mirrored, c.y its matrix, c.w whose, seed whose the far part is (from, 32 bits); to b.xyz, c.x, b.w the matrix, c.z (whose, packed; the motions of near and far)
[shader("compute")] [numthreads(8, 8, 1)]
void csTake(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= all_())) return; const uint2 at = min(i.xy, p.size - 1u);
    float4 n = img[p.a.x][at], m = img[p.a.w][at]; const float4 D = img[p.c.y][at]; float2 d = img[p.a.z][at].xy; if (d.y < -1e4) d.y = d.x;
    const float reach = sqrt(max(dot(D.xy, D.xy), dot(D.zw, D.zw))); if (reach < 0.05) m = 0.0; n.rgb = max(n.rgb - m.rgb, 0.0);      // what it mirrors goes apart where it moves
    d = float2(keptOf(d.x), keptOf(d.y));
    img[p.b.x][i.xy] = n, img[p.b.y][i.xy] = img[p.a.y][at], img[p.b.z][i.xy] = float4(n.a > 0.004 ? d.x : d.y, d.y, n.a, reach), img[p.c.x][i.xy] = float4(m.rgb, 0.0);
    img[p.b.w][i.xy] = D; float4 whose = img[p.c.w][at]; const float4 behind = img[p.seed][at]; const Eye eye = eyeAt(0.5); whose.yzw = float3(dot(whose.yzw, eye.right), dot(whose.yzw, eye.up), dot(whose.yzw, eye.ahead)); const uint near_ = uint(whose.x), far_ = uint(behind.x); uint* of = box()->groupOf;
    img[p.c.z][i.xy] = float4(float(packed(whose)), float(near_ > 0u ? of[near_ - 1u] : 0u), float(far_ > 0u ? of[far_ - 1u] : 0u), behind.y);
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
        float4 near[4], m[4], kin[4]; float3 far[4]; float c[8], w[8], D4[4];
        for (uint k = 0; k < 4u; ++k) {
            const int3 q = int3(int2(2u * i.xy + uint2(k & 1u, k >> 1u)), l - 1u); const float4 d = tex[p.b.z].Load(q);
            near[k] = tex[p.b.x].Load(q), far[k] = tex[p.b.y].Load(q).rgb, m[k] = tex[p.c.x].Load(q), D4[k] = d.w, kin[k] = tex[p.c.z].Load(q);
            c[2u * k] = d.x, w[2u * k] = near[k].a, c[2u * k + 1u] = d.y, w[2u * k + 1u] = 1.0 - near[k].a;
        }
        float cut = -1e9, gap = 0.5 * float(1u << l);                                  // a gap in depth that moves things apart by half a cell of this level
        for (uint a = 0; a < 8u; ++a) {
            if (w[a] < 0.02) continue;
            float next = -1e9;
            for (uint b = 0; b < 8u; ++b) if (w[b] >= 0.02 && c[b] < c[a] && c[b] > next) next = c[b];
            if (next > -1e8 && c[a] - next > gap) gap = c[a] - next, cut = (c[a] + next) * 0.5;
        }
        float4 n = 0.0, f = 0.0; float3 mirror = 0.0; float cn = 0.0, cf = 0.0, D = 0.0, mostN = 0.0, mostF = 0.0; float3 who = 0.0;
        for (uint k = 0; k < 4u; ++k) {
            const float a = w[2u * k], v = w[2u * k + 1u], ca = c[2u * k], cb = c[2u * k + 1u]; const bool first = a > 0.0 && ca > cut, second = cb > cut;
            if (first) n += near[k], cn += ca * a, D += D4[k] * a, mirror += m[k].rgb; else if (a > 0.0) f += near[k] + float4(m[k].rgb, 0.0), cf += ca * a;
            if (second) n += float4(far[k] * v, v), cn += cb * v; else f += float4(far[k] * v, v), cf += cb * v;
            if (first && a > mostN) mostN = a, who.xy = kin[k].xy; if (second && v > mostN) mostN = v, who.xy = float2(0.0, kin[k].z);          // the motion of the most of it
            if (!first && a > mostF) mostF = a, who.z = kin[k].y; if (!second && v > mostF) mostF = v, who.z = kin[k].z;
            if (first && !second || cut < -1e8) f += float4(far[k], 1.0) * (a * 0.01), cf += cb * (a * 0.01);        // what the near part hides, where nothing shows it
        }
        img[p.b.x + l][i.xy] = n * 0.25, img[p.b.y + l][i.xy] = float4(f.rgb / max(f.a, 1e-6), 1.0), img[p.c.x + l][i.xy] = float4(mirror * 0.25, 0.0);
        img[p.b.z + l][i.xy] = float4(n.a > 0.016 ? cn / n.a : cf / max(f.a, 1e-6), f.a > 1e-6 ? cf / f.a : cn / max(n.a, 1e-6), n.a * 0.25, D / max(n.a, 1e-6)), img[p.c.z + l][i.xy] = float4(who, 0.0);
    }
    float4 o = float4(-2e4, 2e4, -2e4, 2e4);
    for (uint k = 0; k < 4u; ++k) {
        const int2 q = int2(2u * i.xy + uint2(k & 1u, k >> 1u)); const float4 b = l == 1u ? tex[p.b.z].Load(int3(q, 0)).xxyy : tex[p.b.w].Load(int3(q, l - 2u));
        o = float4(max(o.x, b.x), min(o.y, b.y), max(o.z, b.z), min(o.w, b.w));
    }
    img[p.b.w + l - 1u][i.xy] = o;                                                        // bounds begin at level 1
}
// 1: of each tile, what is in it: the nearest and the farthest disc, the widest, and the least soft thing (what is mirrored counted). a.x: out
groupshared float gLeast, gMost, gHidden, gLast;
[shader("compute")] [numthreads(16, 16, 1)]
void csHold(uint3 i : SV_DispatchThreadID, uint3 g : SV_GroupID, uint k : SV_GroupIndex) {
    if (k == 0u) gLeast = gHidden = gLast = 1e4, gMost = 0.0;
    GroupMemoryBarrierWithGroupSync();
    float least = 1e4, most = 0.0, hidden = 1e4, shows = 1e4;
    if (all(i.xy < p.size)) {
        const float4 d = tex[p.b.z].Load(int3(i.xy, 0)); 
        if (d.z > 0.004) {
            least = most = abs(d.x), shows = d.x;
            if (d.w > 0.05) {                                                                 // what it mirrors: the matrix d.x I + D takes the lens to an ellipse
                const float4 D = tex[p.c.y].Load(int3(i.xy, 0)); const float2 u = D.xy + float2(d.x, 0), v = D.zw + float2(0, d.x);
                const float a = dot(u, u) + dot(v, v), b = abs(u.x * v.y - u.y * v.x), wide = sqrt(0.5 * (a + sqrt(max(a * a - 4.0 * b * b, 0.0))));
                most = max(most, wide), least = min(least, lerp(b / max(wide, 1e-3), wide, p.f.w));
            }
        }
        if (d.z < 0.996) least = min(least, abs(d.y)), most = max(most, abs(d.y)), shows = min(shows, d.y); else hidden = abs(d.y);
    }
    const float a = WaveActiveMin(least), b = WaveActiveMax(most), h = WaveActiveMin(hidden), f = WaveActiveMin(shows);
    if (WaveIsFirstLane()) { float old; InterlockedMin(gLeast, a, old); InterlockedMax(gMost, b, old); InterlockedMin(gHidden, h, old); InterlockedMin(gLast, f, old); }
    GroupMemoryBarrierWithGroupSync();
    if (k == 0u) { const float4 b = tex[p.b.w].Load(int3(min(int2(g.xy), last_(4u)), 3)); img[p.a.x][g.xy] = float4(b.x, b.w, gMost, gLeast); if (all(g.xy < (p.size + 15u) / 16u)) { Go* to = goesFrom(g.xy); to[0].of = gHidden, to[1].of = gLast; } }
}
// 2: the motions in it, and where each goes. No images; to box()->goes
[shader("compute")] [numthreads(8, 8, 1)]
void csGo(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= (p.size + 15u) / 16u)) return;
    float3 own[kOwn]; uint n = 0u;
    for (uint k = 0; k < 128u; ++k) {
        const int3 q = int3(int2(i.xy) * 8 + int2(k & 7u, k >> 3 & 7u), 1); const float4 d = tex[p.b.z].Load(q); const bool far = k > 63u; if (!far && d.z < 0.004) continue;                       // what is hidden counts: another point of the lens sees it
        const float g = far ? tex[p.c.z].Load(q).z : tex[p.c.z].Load(q).y, c = far ? d.y : d.x; uint j = 0u;
        for (; j < n; ++j) if (own[j].z == g) break;
        if (j < n) own[j] = float3(max(own[j].x, c), min(own[j].y, c), g); else if (n < kOwn) own[n++] = float3(c, c, g);
    }
    Go* to = goesFrom(i.xy); const float2 mid = float2(i.xy) * 16.0 + 8.0;
    for (uint j = 0; j < kOwn; ++j) {
        Go g; g.first = g.last = 0.0, g.group = -1.0, g.of = to[j].of, g.box = 0.0;
        if (j < n) {
            g.first = own[j].x + 0.3, g.last = own[j].y - 0.3, g.group = own[j].z; float2 lo = 1e6, hi = -1e6;
            for (uint m = 0; m < box()->many; ++m) { const Line l = lineOf(uint(g.group), m, mid, float2(0)); for (uint e = 0; e < 2u; ++e) { const float2 by = mid - (l.a + l.b * whole(clamp(e == 0u ? g.first : g.last, -400.0, 400.0))); lo = min(lo, by), hi = max(hi, by); } }
            const float2 more = 0.1 * (abs(lo) + abs(hi)); g.box = float4(lo - more, hi + more);
        }
        to[j] = g;
    }
}
// 3: and what reaches into it. a.x: in; a.y: out (first, last, class before its neighbours are asked, least); f.x how far to look; f.yz from which softness on every 2nd, 4th pixel will do
[shader("compute")] [numthreads(8, 8, 1)]
void csReach(uint3 i : SV_DispatchThreadID) {
    const int2 size = int2((p.size + 15u) / 16u), at = int2(i.xy); if (any(at >= size)) return;
    const int most = int(ceil(p.f.x / 16.0)) + 1, wide = 2 * most + 1; float first = -2e4, last = 2e4, widest = 0.0, least = 1e4, goes = 0.0, open = 1e4; Come o; o.n = 0u; for (uint j = 0; j < kFew; ++j) o.group[j] = 0u, o.range[j] = float2(-2e4, 2e4);
    const float4 own = tex[p.a.x].Load(int3(at, 0));
    [loop] for (int k = 0; k < wide * wide; ++k) {
        const int2 by = int2(k % wide, k / wide) - most, q = at + by; if (any(q != clamp(q, int2(0), size - 1))) continue;
        const float4 b = tex[p.a.x].Load(int3(q, 0)); Go* its = goesFrom(uint2(q));
        { const float2 off = max(abs(float2(by)) * 16.0 - 16.0, 0.0); if (dot(off, off) < own.x * own.x) open = min(open, its[1].of); }
        for (uint j = 0; j < (MOVES == 1 ? kOwn : 1u); ++j) {
            float4 box = 0.0; float top = b.x, low = b.y, group = 0.0;
#if MOVES == 1
            const Go g = its[j]; if (g.group < 0.0) break; box = g.box, top = g.first, low = g.last, group = g.group;
#endif
            const float2 off = max(abs(float2(by) * 16.0 + 0.5 * (box.xy + box.zw)) - 16.0 - 0.5 * (box.zw - box.xy), 0.0); const float away = sqrt(dot(off, off)) - 1.0, reach = max(abs(top), abs(low));
            if (reach < away) continue;
            first = max(first, abs(top) >= away ? top : -away), last = min(last, low), widest = max(widest, max(reach, b.z)), least = min(least, max(b.w, away)), goes = max(goes, max(max(abs(box.x), abs(box.y)), max(abs(box.z), abs(box.w))));
            uint m = 0u; for (; m < o.n; ++m) if (o.group[m] == uint(group)) break;
            if (m == o.n && o.n < kFew) o.group[o.n++] = uint(group); if (m < kFew) o.range[m] = float2(max(o.range[m].x, abs(top) >= away ? top : -away), min(o.range[m].y, low));
        }
    }
    for (uint j = 1; j < min(o.n, kFew); ++j) { const uint g = o.group[j]; const float2 r = o.range[j]; uint k = j; for (; k > 0u && o.range[k - 1u].x < r.x; --k) o.group[k] = o.group[k - 1u], o.range[k] = o.range[k - 1u]; o.group[k] = g, o.range[k] = r; }          // the nearest first: what they show ends the search among the others
    { Go* its = goesFrom(i.xy); if (own.x > 2.0 && open < its[1].of - 1.0) least = min(least, its[0].of); }          // what is near ends within its disc: some of the lens sees past it what it hides here
    img[p.a.y][i.xy] = float4(first, last, widest < 0.5 && goes < 0.2 ? 0.0 : least < p.f.y ? 1.0 : least < p.f.z ? 2.0 : 3.0, least); *comesTo(i.xy) = o;
}
// 4: the classes, no two neighbours more than one step apart, and the lists. a.x: in; a.y: out (first, last, class, which sides have the next coarser class; from 512 up the least soft)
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
void put(uint list, uint tile) { uint n; InterlockedAdd(box()->list[4u * list + 3u], 1u, n); box()->list[32u + list * (p.a.w & 0xffffu) + n] = tile; }
// 5: groups of 64 threads, from how many tiles; a.x 0: empty the lists
[shader("compute")] [numthreads(1, 1, 1)]
void csCount() {
    if (p.a.x == 0u) *box()->glints = 0.0;
    if (p.a.x == 1u) box()->list[23] = min(*(uint*)box()->glints, kGlints);
    for (uint k = 0; k < 6u; ++k) { const uint per = k == 5u ? 1u : k < 2u || k == 4u ? 256u : 256u >> (2u * (k - 1u)); if (p.a.x == 0u) box()->list[4u * k + 3u] = 0u; box()->list[4u * k] = (box()->list[4u * k + 3u] * per + 63u) / 64u, box()->list[4u * k + 1u] = 1u, box()->list[4u * k + 2u] = 1u; }
}
uint apart1(uint v) { v &= 0x55u; v = (v | v >> 1) & 0x33u; return (v | v >> 2) & 0xfu; }                                                    // Morton's order
bool pixel(uint t, uint list, uint side, out uint2 tile, out uint2 xy) {                                                              // the thread's tile and pixel (of `side` to a tile)
    const uint n = t / (side * side), k = t % (side * side); tile = 0u, xy = 0u; if (n >= box()->list[4u * list + 3u]) return false;
    const uint w = box()->list[32u + list * (p.a.w & 0xffffu) + n]; tile = uint2(w & 0xffffu, w >> 16), xy = tile * side + uint2(apart1(k), apart1(k >> 1)); return true;
}
// 6: what nothing soft or moving reaches. a.xyz: near, far, sharp; step: glow, mid, over; b.w: out
[shader("compute")] [numthreads(64, 1, 1)]
void csSharp(uint3 i : SV_DispatchThreadID) {
    uint2 tile, at; if (!pixel(i.x, 0u, 16u, tile, at) || any(at >= p.size)) return;
    const float4 a = tex[p.b.x].Load(int3(at, 0)); const float3 x = a.rgb + tex[p.c.x].Load(int3(at, 0)).rgb + (1.0 - a.a) * tex[p.b.y].Load(int3(at, 0)).rgb;
    img[p.a.x][at] = 0.0, img[p.a.y][at] = 0.0, img[p.a.z][at] = float4(x, 1.0), img[p.step & 255u][at] = 0.0, img[p.step >> 8 & 255u][at] = 0.0, img[p.step >> 16 & 255u][at] = 0.0;
    const float4 far = float4(tex[p.b.y].Load(int3(at, 0)).rgb, 1.0) * (1.0 - a.a); img[p.a.w >> 16][at] = a.a > 0.004 ? far : 0.0;
}

// ---- the walk ----------------------------------------------------------------------------------------------------------------------------------
// A line over the view: at a depth whose disc is c it is at px + o c. `spread`: how large a cell a place stands for, per px of disc
struct Way { float2 px, o, per, half_, back; float spread, eps; };
struct Met { int2 at; int l; bool one; float hit, a, end; };
float2 away(float2 moves, float hit, float mid) { return MOVES == 1 ? moves * (farther(hit) - farther(mid)) : 0.0; }            // from the line for things about `mid` to the one for what was hit
// The way of a line, and the part of it that lies over the picture: c from `in_` down to `out_`
Way wayOf(Line n, float spread, out float in_, out float out_) {
    Way w; const float2 b = select(abs(n.b) < 1e-3, float2(1e-3), n.b); const bool2 right = b > 0.0;                                // as c falls, the place moves against b
    w.px = n.a, w.o = b, w.per = 1.0 / b, w.spread = spread, w.half_ = select(right, float2(0), float2(1)), w.back = select(right, float2(1e-3), float2(-1e-3)), w.eps = 2e-3 / max(length(b), 0.02);
    const float2 u = (0.02 - n.a) * w.per, v = (float2(p.size) - 0.02 - n.a) * w.per, in = max(u, v), on = min(u, v); in_ = min(in.x, in.y), out_ = max(on.x, on.y); return w;
}
// What the line meets next beyond `c`, by cells, large ones first; what lies nearer than `gone` has been counted. A cell's four numbers are the
// nearest and the farthest disc in it of the near part and of the far part; at the last level the cell's own two
static float gBehind;                                            // how far (px of disc) the line has gone behind the farther of the two things that the view knows there
bool next(Way w, inout float c, inout int l, float gone, float stop, inout float steps, out Met m) {
    m = {};
    [loop] for (uint j = 0; j < 48u; ++j) {
        steps += 1.0;
        const float size = float(1u << l), least = max(w.spread * abs(c), 0.71); const bool leaf = size * 0.70710678 <= least;
        const int2 at = int2(floor((w.px + w.o * c - w.back) / size));
        const float2 to = ((float2(at) + w.half_) * size - w.px) * w.per;                          // where the way leaves the cell
        const float end = min(max(to.x, to.y), c) - w.eps, slack = p.f.w * 1.4 * least + 0.3;
        const float4 x = leaf ? tex[p.b.z].Load(int3(at, l)) : tex[p.b.w].Load(int3(at, l - 1)), b = tight(leaf ? x.xxyy : x);
        const bool near_ = b.x >= end && b.y <= min(c, gone - 2.0 * slack) + slack, far_ = b.z >= end && b.w <= c + slack;
        if (near_ || far_) { if (leaf) { m = { at, l, near_, near_ ? b.x : b.z, near_ ? x.z : 1.0, end }; return true; } --l; continue; }
        if (b.w > c + slack) gBehind += c - end;
        c = end; if (c < stop) return false;
        l = min(l + 1, 6);
    }
    return false;
}
// What the near part mirrors, seen from the lens's point `of` (pointOf): true where it stands elsewhere than its surface. It is at the place whose own matrix leads to it from
// `h`; where none does, it is nothing that the view shows. The lens draws it to (c I + D) o; `h` was made with the surface's kept disc, and here all of it is kept as much smaller
// as its own size asks. `widest`: how soft it is
bool mirrored(float2 h, float2 o, float2 of, float spread, float hit, float size, out float3 shown, out float widest, out bool lost) {
    shown = 0.0, widest = 0.0, lost = false; const float c = whole(loose(hit)); const float2 at = h + o * (c - hit); float4 D = tex[p.c.y].Load(int3(int2(h), 0)); float2 go = toOf(D, c, o, of), r = at + go;
    { const float2 by = r - h; if (dot(by, by) < 0.09 * size * size) return false; }                                             // less than a third of the cell that is read
    const float mine = tex[p.c.z].Load(int3(int2(h), 0)).x; lost = true;
    for (uint k = 0; k < uint(p.g.y); ++k) {
        const int3 t = int3(int2(floor(r)), 0); if (!same(tex[p.c.z].Load(t).x, mine, 0.7)) return false;               // beyond the picture: nothing, so another's
        D = tex[p.c.y].Load(t), go = toOf(D, c, o, of); const float2 off = at + go - r;
        if (dot(off, off) < 0.5625 + 0.0025 * dot(go, go)) {
            r = at + go, lost = false; const float2 u = D.xy + float2(c, 0), v = D.zw + float2(0, c); widest = sqrt(max(dot(u, u), dot(v, v)));
            const float4 own = tex[p.b.z].Load(t); int e = clamp(int(0.5 + 0.5 * log2(max(spread * spread * abs(u.x * v.y - u.y * v.x), 1.0))), 0, 5);
            for (; e > 0; --e) {                                                                      // the largest cell that is still the mirror
                const float2 uv = r / (float(1 << e) * float2(last_(e) + 1)); const float4 x = tex[p.b.z].SampleLevel(samplers[1], uv, float(e));
                if (abs(x.x - own.x) < p.f.w * float(1 << e) + 0.3 && abs(x.w - own.w) < 0.2 * own.w + 1.0) { shown = tex[p.c.x].SampleLevel(samplers[1], uv, float(e)).rgb / max(x.z, 1e-3); return true; }
            }
            shown = tex[p.c.x].Load(t).rgb / max(own.z, 1e-3); return true;
        }
        r = k < 3u ? at + go : r + 0.5 * off;
    }
    return false;
}
float2 toOf(float4 D, float c, float2 o, float2 of) {
    const float size = sqrt(max(abs((D.x + c) * (D.w + c) - D.y * D.z), 0.01)), less = 1.0 - abs(tight(keptOf(size))) / size; return D.xy * of.x + D.zw * of.y - less * (D.xy * o.x + D.zw * o.y + c * o);
}
// The light of what was met, between the four nearest cells where they all hold it, else its own cell's; `apart`: what it mirrors and how far a mirror's matrix reaches, where that is apart
struct Shown { float c, a; float2 h; uint at, group; };                          // at: the cell, 13 bits each way, its level, whether it is the near part
float3 lightOf(Shown m, float spread, out float4 apart) {
    const bool one = m.at >> 29 != 0u; const int l = clamp(int(0.5 + log2(max(spread * abs(m.c), 1.0))), 0, 5); const float size = float(1 << l), slack = p.f.w * size + 0.3; apart = 0.0;
    if (one) {
        const float2 uv = m.h / (size * float2(last_(l) + 1)); const float4 v = tex[p.b.z].SampleLevel(samplers[1], uv, float(l));
        if (abs(tight(v.x) - m.c) < slack) {
            const float by = 1.0 / max(v.z, 1e-3); if (v.w > 0.05) apart = float4(tex[p.c.x].SampleLevel(samplers[1], uv, float(l)).rgb * by, v.w);
            return tex[p.b.x].SampleLevel(samplers[1], uv, float(l)).rgb * by;
        }
    }
    const int3 q = int3(m.at & 0x1fffu, m.at >> 13 & 0x1fffu, m.at >> 26 & 7u);
    if (!one) return tex[p.b.y].Load(q).rgb;
    const float4 d = tex[p.b.z].Load(q); const float by = 1.0 / max(d.z, 1e-3); apart = float4(tex[p.c.x].Load(q).rgb * by, d.w); return tex[p.b.x].Load(q).rgb * by;
}
// 7: the places. a: images of near soft light, far soft, sharp; c.w: tiles; f: bias of the level, softness from and to, slack in cells; g.x: places a pixel, g.y mirrors' steps, g.w the level a place begins at;
// step: images of soft light mirrored by sharp things, of what is a little soft, of what soft near things mirror sharply (8 bits each). box()->places: n for each of 4 x 4 px
[shader("compute")] [numthreads(64, 1, 1)]
void csAsk(uint3 i : SV_DispatchThreadID) {
    uint2 tile_, at; if (!pixel(i.x, STEP + 1u, 16u >> STEP, tile_, at) || any((at << STEP) >= p.size)) return;
    const float4 tile = tex[p.c.w].Load(int3(tile_, 0)); const float2 px = (float2(at) + 0.5) * float(1u << STEP); const uint n = uint(p.g.x);
    const uint2 e = (at ^ uint2(at.y, 0u)) & 3u; const uint turn = (e.x & 1u) | (at.y & 1u) << 1 | (e.x & 2u) << 1 | (at.y & 2u) << 2;       // which of the common places this pixel asks: each 2 x 2 a run of them
    const float first = tight(tile.x), last = tight(tile.y), spread = sqrt(kPi / float(16u * n)) * exp2(p.f.x);
#if MOVES == 1
    const Come come = *comesTo(tile_); const uint motions = come.n;
#else
    const uint motions = 1u;
#endif
    float4 near = 0.0, far = 0.0, sharp = 0.0, glow = 0.0, mid = 0.0, edge = 0.0; float3 over = 0.0; float steps = 0.0, met = 0.0, lost = 0.0, asked = 0.0, rays = 0.0, unsure = 0.0;
    for (uint k = 0; k < n; ++k) {
        const float4 place = box()->places[n * turn + k]; const float2 o = place.xy; const uint moment = uint(place.z);
        Shown hit[3]; uint found = 0u; gBehind = 0.0; float shut = last - 1.0;                                       // what is met, the nearest first; nothing beyond `shut` is seen
        for (uint g = 0; g < motions; ++g) {
#if MOVES == 1
            const uint group = come.group[g]; const float2 range = float2(tight(come.range[g].x), tight(come.range[g].y)); if (range.x < shut) break; const float mid_ = clamp(0.5 * (range.x + range.y), -200.0, 200.0); const Line line = keptLine(lineOf(group, moment, px, o), o, mid_);
#else
            const uint group = 0u; const float mid_ = 0.0; const float2 range = float2(first, last); Line line; line.a = px, line.b = o;
#endif
            float in, out_; const Way w = wayOf(line, spread, in, out_); float c = min(range.x + 0.01, in), gone = 1e9; const float stop = max(max(shut, range.y - 1.0), out_); int l = int(p.g.w); Met m;
            if (c < range.x && tex[p.b.z].Load(int3(int2(w.px + w.o * c), 0)).x > c + 1.0) continue;                                          // it comes in from outside behind what stands at the rim
            for (uint j = 0; j < 8u; ++j) {
                if (!next(w, c, l, gone, stop, steps, m)) break;
#if MOVES == 1
                if (motions > 1u) { const float4 kin = tex[p.c.z].Load(int3(m.at, m.l)); if (uint(m.one ? kin.y : kin.z) != group) { c = m.end, l = min(m.l + 1, 6); if (c < stop) break; continue; } }     // another's: it goes elsewhere
#endif
                Shown x; x.c = m.hit, x.a = m.a > 0.98 ? 1.0 : m.a, x.h = clamp(w.px + w.o * m.hit + away(w.o - o, m.hit, mid_), 0.01, float2(p.size) - 0.01), x.at = uint(m.at.x) | uint(m.at.y) << 13 | uint(m.l) << 26 | (m.one ? 1u << 29 : 0u), x.group = group;
                if (found == 0u || x.c <= hit[min(found, 3u) - 1u].c) { if (found < 3u) hit[found++] = x; }
                else if (x.c > hit[0].c) { hit[2] = hit[1], hit[1] = hit[0], hit[0] = x, found = min(found + 1u, 3u); }
                else { hit[2] = hit[1], hit[1] = x, found = min(found + 1u, 3u); }
                if (x.a == 1.0) { shut = max(shut, x.c); break; }
                gone = m.hit, c = min(c, m.hit) - w.eps;
            }
        }
        float3 given = 0.0;
#if RAYS
        { float open = 1.0, after = 0.0; for (uint j = 0; j < found; ++j) open *= 1.0 - hit[j].a, after = hit[j].c;
          const bool unsure_ = gBehind > SURE && found > 0u; if (unsure_) unsure += 1.0;
          if (open > LEFT || unsure_) {
            const float when = MOVES == 1 ? (float(moment) + 0.5) / float(box()->many) : 0.5; const When w = MOVES == 1 ? momentOf(moment) : middle(); const Eye e = eyeAt(when); const Ray r = rayOf(e, px, o);
            const Hit h = trace(w, r.from, r.way, open > LEFT && found > 0u ? 1.02 / max(whole(loose(after)) / box()->kr + box()->focus, 1e-6) : e.near, 1e6); const float disc = discOf(e, h.any ? h.t : 1e6), c = tight(keptOf(disc)); rays += 1.0;
            uint n_ = 0u; for (; n_ < found; ++n_) if (hit[n_].c < c + 0.06 * abs(c) + 0.5) break;                       // the first of those found that isn't nearer than what the ray met
            const bool new_ = open > LEFT || n_ < found && hit[n_].c < c - 0.06 * abs(c) - 0.5;
            if (new_) {
                uint seed = seedOf(at, 91u + k); if (h.any) for (uint j = 0; j < RAYS; ++j) given += lightAt(w, h, r.from, r.way, seed) / float(RAYS);
                Shown x; x.c = c, x.a = 1.0, x.h = px, x.at = ~0u, x.group = 0u; if (open > LEFT) n_ = min(found, 2u); hit[n_] = x, found = n_ + 1u;
            }
          } }
#endif
        float left = 1.0; bool part = false;                                                     // `part`: something sharp lies nearer and fills a part of the pixel
        for (uint j = 0; j < found && left > 0.004; ++j) {
            const Shown x = hit[j]; float4 apart = 0.0; float3 light = x.at == ~0u ? given : lightOf(x, spread, apart);
            float3 shown = 0.0; float widest; bool mirrors = false, astray = false;
            if (apart.w > 0.2) {
                const float4 kin = tex[p.c.z].Load(int3(int2(x.h), 0)); mirrors = mirrored(x.h, o, pointOf(placeOf(x.h, whole(tex[p.b.z].Load(int3(int2(x.h), 0)).x)), normalOf(kin.x), kin.w, x.group, moment, o), spread, x.c, max(spread * abs(x.c), 1.0), shown, widest, astray);
#if COUNT
                if (astray) lost += left * x.a; asked += left * x.a;
#endif
            }
            if (!mirrors) light += apart.rgb;
            const float by = left * x.a; left -= by; const float4 y = float4(light, 1.0) * by; shown *= by;
            if (STEP > 0) { if (x.c > 0.0) near += y + float4(shown, 0); else far += y + float4(shown, 0); }
            else {
                const float s = abs(whole(x.c)), soft = smoothstep(p.f.y, p.f.z, s), some = (1.0 - soft) * smoothstep(0.6, 1.4, s);
                if (x.c > 0.0) near += y * soft; else far += y * soft;
                mid += y * some; { const float4 z = y * (1.0 - soft - some); sharp += z; if (part) edge += z; }
                if (mirrors) {                                                                     // as soft as the softer of the two, where that can be shared
                    const float softer = smoothstep(p.f.y, p.f.z, widest), both = min(soft, softer), only = max(softer - soft, 0.0); if (x.c > 0.0) near.rgb += shown * both; else far.rgb += shown * both;
                    glow += float4(shown, by) * only; if (x.c > 0.0) over += shown * (1.0 - both - only); else { const float3 z = shown * (1.0 - both - only); sharp.rgb += z; if (part) edge.rgb += z; }
                }
                if (x.a < 1.0 && s < 1.0) part = true;
            }
        }
        if (found > 0u) met += 1.0;                                                               // what the view doesn't show: the other places stand for it
    }
    const float by = 1.0 / max(met, 1.0);
    img[p.a.x][at] = near * by, img[p.a.y][at] = far * by;
    if (STEP == 0) img[p.a.z][at] = sharp * by, img[p.step & 255u][at] = glow * by, img[p.step >> 8 & 255u][at] = mid * by, img[p.step >> 16 & 255u][at] = float4(over * by, 0.0), img[p.a.w >> 16][at] = edge * by;
    if (p.seed != 0u) for (uint y = 0; y < (1u << STEP); ++y) for (uint x = 0; x < (1u << STEP); ++x) img[p.seed][(at << STEP) + uint2(x, y)] = COUNT == 1 ? float4(rays, unsure, met, float(n)) : float4(steps / float(n), float(STEP), met / float(n), float(motions));
}

// ---- small and bright things, each drawn as the figure of light that the lens makes of it ------------------------------------------------------------
// A cell of 8 px that holds light far above what is around it hands the excess on as a record: how much, where from, its disc and what a mirror's
// matrix adds. Through a pixel p it is seen from the lens's point o = M^-1 (at - p), M = c I + D, if |o| < 1 and nothing nearer stands in that line:
// so its rim is exact and nothing in it is by chance.
struct Glint { float3 light; float disc; float2 at; float whose, group; float4 back; float3 round, wide; float2 way; };        // back: M^-1 by columns; round: |o|^2 as a form in at - p; wide: how the light is spread about `at`; way: how far it goes over the picture while the shutter is open
static const uint kGlints = 8192u, kMost = 31u;                       // records; of a tile
Glint* glint(uint k) { return (Glint*)(box()->glints + 1) + k; }
uint* sown(uint2 tile) { return (uint*)(box()->glints + 1 + 5u * kGlints) + (kMost + 1u) * (tile.y * ((p.size.x + 15u) / 16u) + tile.x); }
float lum(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
// 9: how bright each 8 x 8 px are. a.x: out
groupshared float gSum[64];
[shader("compute")] [numthreads(8, 8, 1)]
void csMean(uint3 i : SV_DispatchThreadID, uint3 g : SV_GroupID, uint k : SV_GroupIndex) {
    const int3 q = int3(i.xy, 0); const float4 n = tex[p.b.x].Load(q); gSum[k] = lum(n.rgb + tex[p.c.x].Load(q).rgb + (1.0 - n.a) * tex[p.b.y].Load(q).rgb);
    GroupMemoryBarrierWithGroupSync();
    if (k == 0u) { float sum = 0.0; for (uint j = 0; j < 64u; ++j) sum += gSum[j]; img[p.a.x][g.xy] = sum / 64.0; }
}
// 9b: a smaller copy of the means. a.x, a.y: from which level to which
[shader("compute")] [numthreads(8, 8, 1)]
void csMeans(uint3 i : SV_DispatchThreadID) { const uint2 size = all_() / 8u >> p.a.w; if (any(i.xy >= size)) return; const float2 uv = (float2(i.xy) + 0.5) / float2(size); img[p.a.y][i.xy] = tex[p.a.x].SampleLevel(samplers[1], uv, float(p.a.w - 1u)); }
float meanAbout(float2 uv, float disc) {                                                        // over about a disc's width
    const float level = clamp(log2(max(p.g.x * disc, 1.0) / 8.0) , 0.0, 5.0); const float2 by = 0.5 * 8.0 * exp2(level) / float2(all_()); float mean = 0.0;
    for (uint j = 0; j < 4u; ++j) mean += 0.25 * tex[p.a.x].SampleLevel(samplers[1], uv + by * (float2(j & 1u, j >> 1u) * 2.0 - 1.0), level).x; return mean;
}
struct Seen { float3 light; float disc; float4 D; float narrow; };
Seen seen(int2 at, uint which) {                                                          // which: 0 the near part, 1 what it mirrors, 2 the far part: a lamp behind a leaf is as bright as beside it
    const bool mirror = which == 1u; const float4 d = tex[p.b.z].Load(int3(at, 0)); Seen o; if (which == 2u) { o.disc = whole(d.y), o.D = 0.0, o.narrow = abs(o.disc), o.light = d.z > 0.004 && d.y > -1e4 ? tex[p.b.y].Load(int3(at, 0)).rgb : float3(0); return o; }
    o.disc = whole(d.x), o.D = 0.0, o.light = 0.0, o.narrow = 0.0; if (d.z < 0.004 || mirror && d.w < 0.05) return o;
    o.light = tex[mirror ? p.c.x : p.b.x].Load(int3(at, 0)).rgb, o.narrow = abs(o.disc);
    if (mirror) { o.D = tex[p.c.y].Load(int3(at, 0)); const float2 u = o.D.xy + float2(o.disc, 0), v = o.D.zw + float2(0, o.disc); const float a = dot(u, u) + dot(v, v), b = abs(u.x * v.y - u.y * v.x); o.narrow = b / sqrt(max(0.5 * (a + sqrt(max(a * a - 4.0 * b * b, 0.0))), 1e-6)); }
    return o;
}
// 10: the excess of each 8 x 8 px, taken out of the view. a.x: the means; f: how many times the mean stays, from and to which softness, how much its figure must add to the mean
groupshared float gMuch[3][64]; groupshared uint gTop[3]; groupshared float gKeep[3];
[shader("compute")] [numthreads(8, 8, 1)]
void csGlint(uint3 i : SV_DispatchThreadID, uint k : SV_GroupIndex) {
    if (k == 0u) gTop[0] = gTop[1] = gTop[2] = 0u, gKeep[0] = gKeep[1] = gKeep[2] = 0.0;
    GroupMemoryBarrierWithGroupSync();
    const float2 uv = (float2(i.xy) + 0.5) / float2(all_()); for (uint m = 0; m < 3u; ++m) {
        gMuch[m][k] = 0.0; if (any(i.xy >= p.size)) continue;
        const Seen s = seen(int2(i.xy), m); const float l = lum(s.light) / (m == 2u ? 1.0 : max(tex[p.b.z].Load(int3(i.xy, 0)).z, 0.02)); if (l < 1e-4 || s.narrow < p.f.y) continue;
        const float mean = meanAbout(uv, s.narrow); if (l <= p.f.x * mean) continue; const float w = smoothstep(1.0, 2.0, l / max(p.f.x * mean, 1e-6)) * smoothstep(p.f.y, p.f.z, s.narrow);          // all of it goes: a rest would still be too bright for few places. `l`: how bright the thing is, however little of the pixel it fills
        if (w > 0.0) { gMuch[m][k] = w; uint old; InterlockedMax(gTop[m], uint(min(l * w * 16.0, 6e7)) << 6 | k, old); }
    }
    GroupMemoryBarrierWithGroupSync();
    if (k == 0u) for (uint m = 0; m < 3u; ++m) {
        if (gTop[m] == 0u) continue;
        const int2 corner = int2(i.xy), top = corner + int2(gTop[m] & 7u, gTop[m] >> 3 & 7u); const Seen t = seen(top, m);          // what the brightest pixel shows, and what stands and turns as it does
        float3 light = 0.0; float2 at = 0.0; float3 wide = 0.0; float all = 0.0, disc = 0.0; float4 D = 0.0;
        for (uint j = 0; j < 64u; ++j) {
            if (gMuch[m][j] <= 0.0) continue;
            const int2 q = corner + int2(j & 7u, j >> 3); const Seen s = seen(q, m); const float4 e = s.D - t.D;
            gMuch[m][j] *= saturate(2.0 - abs(s.disc - t.disc) / (0.05 * abs(t.disc) + 0.5)) * saturate(2.0 - sqrt(dot(e, e)) / (0.1 * sqrt(dot(t.D, t.D)) + 0.5));
            const float3 x = s.light * gMuch[m][j]; const float l = lum(x); const float2 y = float2(q - corner) + 0.5;
            light += x, all += l, at += l * y, wide += l * float3(y.x * y.x, y.x * y.y, y.y * y.y), disc += l * s.disc, D += l * s.D;
        }
        if (all <= 0.0) continue; const float mean = meanAbout((float2(top) + 0.5) / float2(all_()), t.narrow);
        at /= all, wide = wide / all - float3(at.x * at.x, at.x * at.y, at.y * at.y) + float3(1.0, 0.0, 1.0) / 12.0, disc /= all, D /= all;
        const float2 u = D.xy + float2(disc, 0), v = D.zw + float2(0, disc); const float det = u.x * v.y - u.y * v.x;              // M = (u v) by columns
        const float3 r = float3(u.x * u.x + v.x * v.x, u.x * u.y + v.x * v.y, u.y * u.y + v.y * v.y); const float area = kPi * abs(det);  // M M^T
        const float2 half_ = float2(0.5 * (wide.x + wide.z), 0.5 * length(float2(wide.x - wide.z, 2.0 * wide.y))); const float long_ = sqrt(half_.x + half_.y) / max(t.narrow, 0.1);          // a part of a line or of an edge, longer than its disc is wide, stays in the view
        const float keep = smoothstep(p.f.w, 2.0 * p.f.w, all / max(area, 1.0) / max(mean, 1e-6)) * (1.0 - smoothstep(LONG, 2.0 * LONG, long_)); if (keep <= 0.0 || area < 1.0) continue;
        uint n; InterlockedAdd(*(uint*)box()->glints, 1u, n); if (n >= kGlints) continue;
        const float whose = tex[p.c.z].Load(int3(top, 0)).x; const float dd = 1.0 / (r.x * r.z - r.y * r.y);
        Glint g; g.light = light * keep / area, g.disc = disc, g.at = float2(corner) + at, g.whose = m == 1u ? whose : 0.0, g.group = 0.0, g.back = float4(v.y, -u.y, -v.x, u.x) / det, g.round = float3(r.z, -r.y, r.x) * dd, g.wide = wide, g.way = 0.0;
#if MOVES == 1
        const float4 kin = tex[p.c.z].Load(int3(top, 0)); g.group = m == 2u ? kin.z : kin.y; const uint group = uint(g.group), n_ = box()->many;
        if (n_ > 1u) {                                                                                   // from where the shutter's first moment shows it to where its last does
            const Line a = lineOf(group, 0u, g.at, float2(0)), b = lineOf(group, n_ - 1u, g.at, float2(0)); float2 by = a.a - b.a + (a.b - b.b) * disc;
            if (m == 1u) { const float3 X = placeOf(g.at, disc), n = normalOf(kin.x); const float2 o = pointOf(X, n, kin.w, group, 0u, float2(0)) - pointOf(X, n, kin.w, group, n_ - 1u, float2(0)); by += D.xy * o.x + D.zw * o.y; }
            g.way = by * float(n_) / float(n_ - 1u);
        }
#endif
        *glint(n) = g; gKeep[m] = keep;
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint m = 0; m < 3u; ++m) { const float w = gMuch[m][k] * gKeep[m]; if (w > 0.0) { const uint at = m == 0u ? p.b.x : m == 1u ? p.c.x : p.b.y; const float4 x = img[at][i.xy]; img[at][i.xy] = float4(x.rgb * (1.0 - w), x.a); } }
}
// 11: which tiles each reaches. A thread a record, list 5; then (a.x 1) a thread a tile: its records in order, whatever thread came first; list 4: the tiles that have any
[shader("compute")] [numthreads(64, 1, 1)]
void csSow(uint3 i : SV_DispatchThreadID) {
    if (i.x >= min(*(uint*)box()->glints, kGlints)) return;
    const Glint g = *glint(i.x); const float3 r = g.round; const float2 reach = sqrt(float2(r.z, r.x) / (r.x * r.z - r.y * r.y)) + 0.5 + 1.8 * sqrt(g.wide.xz) + 0.5 * abs(g.way);
    const int2 most = int2((p.size + 15u) / 16u) - 1, from = clamp(int2(floor((g.at - reach) / 16.0)), int2(0), most), to = clamp(int2(floor((g.at + reach) / 16.0)), int2(0), most);
    for (int y = from.y; y <= to.y; ++y) for (int x = from.x; x <= to.x; ++x) {
        const float2 d = max(abs(g.at - (float2(x, y) * 16.0 + 8.0)) - 8.0, 0.0); const float2 h = d - min(d, 0.5 + 1.8 * sqrt(g.wide.xz) + 0.5 * abs(g.way)); if (h.x * h.x / (reach.x * reach.x) + h.y * h.y / (reach.y * reach.y) > 1.0) continue;
        uint* its = sown(uint2(x, y)); uint n; InterlockedAdd(its[0], 1u, n); if (n < kMost) its[1u + n] = i.x;
    }
}
[shader("compute")] [numthreads(8, 8, 1)]
void csSown(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= (p.size + 15u) / 16u)) return;
    uint* its = sown(i.xy); if (p.a.x == 0u) { its[0] = 0u; return; }
    if (its[0] > 0u) put(4u, i.x | i.y << 16);
}
// 12: their light: a.x: what is seen of it, by one line a pixel, 16 that differ for each 4 x 4; a.y: all of it, were nothing before them; c.w: tiles
static const uint kTurn[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
[shader("compute")] [numthreads(64, 1, 1)]
void csLit(uint3 i : SV_DispatchThreadID) {
    uint2 tile_, at; if (!pixel(i.x, 4u, 16u, tile_, at) || any(at >= p.size)) return;
    const float4 tile = tex[p.c.w].Load(int3(tile_, 0)); uint* mine = sown(tile_); const uint n = min(mine[0], kMost); const float2 px = float2(at) + 0.5; float3 sum = 0.0, all_l = 0.0; const uint turn = (at.x & 3u) ^ (at.y & 3u) * 5u & 15u; float steps = 0.0;
    for (uint k = 0; k < n; ++k) {
        const Glint g = *glint(mine[1u + k]); float2 d = g.at - px; float when = 0.0, much = 0.0, span = 0.0;
        {   // how much of the shutter's time it is seen from within the lens: |M^-1 (d + way t)| < 1, t from -1/2 to 1/2; twice, for the rim is as soft as the pixel and the thing itself are wide across it
            const float2 h = float2(g.round.x * d.x + g.round.y * d.y, g.round.y * d.x + g.round.z * d.y), v = float2(g.round.x * g.way.x + g.round.y * g.way.y, g.round.y * g.way.x + g.round.z * g.way.y);
            const float A = dot(g.way, v), B = dot(d, v), C = dot(d, h), near_ = A > 1e-8 ? clamp(-B / A, -0.5, 0.5) : 0.0; d += g.way * near_, when = near_;
            const float2 on = float2(g.round.x * d.x + g.round.y * d.y, g.round.y * d.x + g.round.z * d.y); const float u = sqrt(max(dot(d, on), 1e-8)); const float2 up = on / u;
            const float soft = sqrt(dot(up, up) + 12.0 * (g.wide.x * up.x * up.x + 2.0 * g.wide.y * up.x * up.y + g.wide.z * up.y * up.y));
            if (A < 0.01) { const float x = clamp((1.0 - u) * 1.7320508 / soft, -1.0, 1.0); much = 0.5 + (x * sqrt(1.0 - x * x) + asin(x)) / kPi; }                                      // a round thing's own rim
            else for (uint j = 0; j < 6u; ++j) { const float at_ = kPi * float(j + 1u) / 7.0, r = max(1.0 + soft * 0.57735 * cos(at_), 0.0), D = B * B - A * (C - r * r); if (D > 0.0) { const float s = sqrt(D); much += sin(at_) * sin(at_) * 2.0 / 7.0 * max(min((-B + s) / A, 0.5) - max((-B - s) / A, -0.5), 0.0); } }
            if (much <= 0.0) continue;
            if (A >= 0.01) { const float D = B * B - A * (C - 1.0); if (D > 0.0) { const float s = sqrt(D), a = max((-B - s) / A, -0.5), b = min((-B + s) / A, 0.5); if (b > a) d += g.way * (0.5 * (a + b) - when), when = 0.5 * (a + b), span = b - a; } } else span = 1.0;
        }
        float seen_ = 0.0; const float slack = 0.03 * abs(g.disc) + 1.0, disc = keptOf(g.disc); const uint tests = tile.x > disc + slack ? TESTS : 1u;
        for (uint t = 0; t < tests; ++t) {                                                          // is it hidden: at some moments of those in which the lens shows it, each a little elsewhere in the pixel
            const float q_ = float(t * 16u + kTurn[turn]) + 0.5; const float2 in_ = frac(float2(0.7548776662, 0.5698402910) * q_ + 0.25) - 0.5; const float at_ = when + span * (frac(q_ * 0.61803399) - 0.5);
            const float2 e = d + g.way * (at_ - when) - in_; float2 o = g.back.xy * e.x + g.back.zw * e.y; o *= 0.999 / max(length(o), 1.0); float open = 1.0; const uint moment = min(uint(saturate(at_ + 0.5) * float(box()->many)), box()->many - 1u);
#if MOVES == 1
            const Line rests = lineOf(uint(g.group), moment, px + in_, o); const float2 from = rests.a + rests.b * g.disc; const Come come = *comesTo(tile_); const uint motions = come.n;
#else
            const float2 from = px + in_ + o * g.disc; const uint motions = 1u;
#endif
            if (g.whose > 0.0) { if (any(from < 0.0) || any(from >= float2(p.size))) continue; if (!same(tex[p.c.z].Load(int3(int2(from), 0)).x, g.whose, 0.8)) continue; }
            if (tile.x > disc + slack) for (uint q = 0; q < motions && open > 0.01; ++q) {
#if MOVES == 1
                const uint group = come.group[q]; if (tight(come.range[q].x) < disc + slack) break; const Line line = keptLine(lineOf(group, moment, px + in_, o), o, clamp(0.5 * (come.range[q].x + come.range[q].y), -200.0, 200.0));
#else
                const uint group = 0u; Line line; line.a = px + in_, line.b = o;
#endif
                float in, out_; const Way w = wayOf(line, p.g.x, in, out_); float c = min(tile.x + 0.01, in), gone = 1e9; const float stop = max(disc + slack, out_); int l = 3; Met m;
                for (uint j = 0; j < 8u; ++j) {
                    if (!next(w, c, l, gone, stop, steps, m) || m.hit <= disc + slack) break;
#if MOVES == 1
                    if (motions > 1u) { const float4 kin = tex[p.c.z].Load(int3(m.at, m.l)); if (uint(m.one ? kin.y : kin.z) != group) { c = m.end, l = min(m.l + 1, 6); if (c < stop) break; continue; } }
#endif
                    open *= m.a > 0.98 ? 0.0 : 1.0 - m.a; if (open < 0.01) break;
                    gone = m.hit, c = min(c, m.hit) - w.eps;
                }
            }
            seen_ += open / float(tests);
        }
        sum += g.light * much * seen_, all_l += g.light * much;
    }
    img[p.a.x][at] = float4(sum, 0.0), img[p.a.y][at] = float4(all_l, 0.0);
}

// 8: together. a, step: as in 6; b: near and far of every 2nd pixel, of every 4th; c.z whose surface, c.w tiles; seed: out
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
    const float4 edge = kind < 2u ? img[p.b.w >> 16][i.xy] : 0.0; float4 all_ = float4(img[p.a.z][i.xy].rgb, 1.0);
    if (kind == 0u) { two(i.xy, all_.rgb, all_, edge); return; }
    float coarser = 0.0;                                                                                  // how much the next coarser mean counts here
    if (sides != 0u) { const float2 in = float2(i.xy % 16u) + 0.5; float away = 99.0; for (int k = 0; k < 9; ++k) if ((sides >> k & 1u) != 0u) { const int2 by = int2(k % 3, k / 3) - 1; away = min(away, length(select(by < 0, in, select(by > 0, 16.0 - in, float2(0))))); } coarser = saturate(kind == 1u ? (7.5 - away) / 5.0 : (12.0 - away) / 10.0); }
    float3 o = 0.0, rough = 0.0; if (coarser > 0.0 || kind == 3u) { if (kind == 1u) rough = soft_(at / 2.0, p.b.x, p.b.y); else rough = soft_(at / 4.0, p.b.z, p.b.w & 0xffffu); }
    if (kind == 3u) o = rough;
    else if (kind == 2u) o = coarser < 1.0 ? soft_(at / 2.0, p.b.x, p.b.y) : 0.0;
    else if (coarser < 1.0) {
        float4 near = 0.0, far = 0.0, mid = 0.0; const float4 own = img[p.step & 255u][i.xy]; shared(at, p.a.x, p.a.y, near, far);
        for (int k = 0; k < 4; ++k) mid += 0.25 * tex[p.step >> 8 & 255u].SampleLevel(samplers[1], (float2(i.xy) + float2(k & 1, k >> 1)) / float2(p.size), 0.0);
        const float4 sharp = img[p.a.z][i.xy]; all_ = sharp; const float back = img[p.a.y][i.xy].a, all = sharp.a + mid.a + back; float3 rest = sharp.rgb + mid.rgb;
        if (own.a > 0.0) {
            const float mine = tex[p.c.z].Load(int3(i.xy, 0)).x; float4 glow = 0.0;
            for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) { const int2 q = clamp(int2(i.xy) + int2(x, y) - 2, int2(0), int2(p.size) - 1); if (same(tex[p.c.z].Load(int3(q, 0)).x, mine, 0.9)) glow += img[p.step & 255u][q]; }
            rest += glow.a > 0.0 ? glow.rgb / glow.a * own.a : own.rgb;
        }
        if (far.a > 0.0) rest += far.rgb / far.a * back;
        bool known = all > 1e-3; if (known) rest /= all; else if (far.a > 0.0) rest = far.rgb / far.a, known = true;
        else if (near.a < 0.996) {                                                                        // none of its own places passed what is near: what lies behind is the neighbours'
            float4 others = 0.0; for (int y = -2; y < 3; ++y) for (int x = -2; x < 3; ++x) { const int2 q = clamp(int2(i.xy) + int2(x, y), int2(0), int2(p.size) - 1); others += (img[p.a.z][q] + img[p.step >> 8 & 255u][q]) * exp2(-float(x * x + y * y)); }
            if (others.a > 1e-3) rest = others.rgb / others.a, known = true;
        }
        o = (known ? near.rgb + (1.0 - near.a) * rest : near.rgb / max(near.a, 1e-3)) + img[p.step >> 16 & 255u][i.xy].rgb;
    }
    all_ *= 1.0 - coarser; o = lerp(o, rough, coarser); if (p.a.w != 0u && sown(i.xy / 16u)[0] > 0u) {                                                   // how much of a bright thing is hidden is the mean of 4 x 4 lines; its figure, whose rim is sharp, the pixel's own
        float3 seen_ = 0.0, whole_ = 0.0; for (int y = -2; y < 2; ++y) for (int x = -2; x < 2; ++x) { const int2 q = clamp(int2(i.xy) + int2(x, y), int2(0), int2(p.size) - 1); if (sown(uint2(q) / 16u)[0] == 0u) continue; seen_ += img[p.a.w & 0xffffu][q].rgb, whole_ += img[p.a.w >> 16][q].rgb; }
        o += img[p.a.w >> 16][i.xy].rgb * seen_ / max(whole_, 1e-9);
    }
    two(i.xy, o, all_, edge * (1.0 - coarser));
}
// A pixel that an edge goes through is two pictures: what lies before the edge and what lies behind it, each a mean over the lens and the shutter; the look goes over each, and the pixel is the
// mean of the two. o: the pixel's light; sharp: the part of it that is sharp; edge: of that, what lies behind the edge. Out: one picture with its share, and the other
void two(uint2 at, float3 o, float4 sharp, float4 edge) {
    float share = sharp.a > 1e-3 ? saturate(edge.a / sharp.a) : 0.0; float3 a = o, b = o;
    if (share > 0.004 && share < 0.996) { const float3 rest = o - sharp.rgb, front = (sharp.rgb - edge.rgb) / (1.0 - share), back = edge.rgb / share; a = max(rest + front, 0.0), b = max(rest + back, 0.0); } else share = 0.0;
    img[p.seed][at] = float4(a, 1.0 - share), img[p.step >> 24][at] = float4(b, share);
}
