// The form of clear.slang as the engine would run it: its passes, for their times and pictures. From the raster's ids at a pixel's middle and its four places: one place a
// pixel, then the four places of the pixels that didn't see what those about them saw.
// DUTY=1: threads that take the next pixel when theirs is done. INNER=1: a ray inside a body meets only clear things and what stands in them. GLOSS=1: what a met thing mirrors of the lamps.
#include "clear.slang"
#ifndef DUTY
#define DUTY 0
#endif
#ifndef INNER
#define INNER 0
#endif
#ifndef GLOSS
#define GLOSS 1
#endif
static const uint kWithin = 0x20u;

struct LeanView { float z; uint body, normal; H3 lamps, round, share; };
struct Missed { uint at; H3 through; uint16_t first; float3 way; uint body, prim; float2 bary; };
struct Lean {
    uint4* lobes;                       // first, as in One
    Vis* vis;                           // five a pixel: its middle, its four places
    LeanView* view; uint* list; uint* counts;   // counts: 0-2 groups of the chain, 3 its pixels; 4-7 the same for the second list; 8-10 groups of the misses, 11 how many
    Atomic<float>* light;               // three for each of a pixel's five: the first is what one place found, for the whole pixel
    Missed* missed; float3* fills; uint* saw;
    uint faces; float least; uint most;
    Settled* settled;
};
#define L_ (*(Lean*)p.h)

// The ids of a pixel's middle (z: 0) or places (1 to 4), all bodies; and the view in its lean form
[shader("compute")]
[numthreads(8, 8, 1)]
void csIds(uint3 t : SV_DispatchThreadID, uint3 group : SV_GroupID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint instant = p.frame * S->moments + p.moment;
    const Camera c = S->cameras[instant];
    const float2 at = float2[5](float2(0.5), float2(0.375, 0.125), float2(0.875, 0.375), float2(0.125, 0.625), float2(0.625, 0.875))[p.z];
    const Eye e = eyeOf(c, float2(t.xy) + at, float2(0.0));
    const float size = length(e.way);
    const Hit h = castMid(kAll, e.from, e.way / size, c.near * size, 1e30, true);
    Vis v;
    v.body = h.body, v.prim = h.prim, v.bary = h.bary;
    L_.vis[pixelOf(t.xy) * 5u + p.z] = v;
    const Settled s = L_.settled[pixelOf(t.xy)];
    LeanView o = {};
    const float by = 1.0 / max(s.n, 1.0);
    o.z = s.z, o.body = s.body, o.normal = s.normal, o.lamps = H3(min(s.lamps * by, 6e4)), o.round = H3(min(s.round * by, 6e4)), o.share = H3(s.share);
    L_.view[pixelOf(t.xy)] = o;
}
// The lists, in tiles' order. y: 0: the pixels that show something clear, each by its middle or the first of its places that does; 1: the places of those that didn't see what
// the eight about them saw. An entry: the pixel times 8 and which of its five.
void listed(uint which, bool want) {
    const uint n = WaveActiveCountBits(want), before = WavePrefixCountBits(want);
    uint from;
    if (n == 0u) return;
    if (WaveIsFirstLane()) InterlockedAdd(L_.counts[p.y * 4u + 3u], n, from);
    from = WaveReadLaneFirst(from);
    if (want) L_.list[p.y * p.x + from + before] = which;
}
bool isClear(uint at) { const uint b = L_.vis[at].body; return b != ~0u && materialOf(p.frame * S->moments, b)->transmission > 0.0; }
[shader("compute")]
[numthreads(8, 8, 1)]
void csList(uint3 t : SV_DispatchThreadID) {
    const bool in = all(t.xy < uint2(S->width, S->height));
    const uint at = pixelOf(t.xy);
    if (p.y == 0u) {
        uint k = 5u;
        if (in) { if (isClear(at * 5u)) k = 0u; else [loop] for (uint j = 1u; j < 5u && k == 5u; ++j) if (isClear(at * 5u + j)) k = j; }
        if (in) L_.saw[at] = 0u;
        listed(at * 8u + k, k < 5u);
        return;
    }
    const uint own = in ? L_.saw[at] : 0u;
    bool again = false;
    if (own != 0u) [loop] for (uint k = 0; k < 8u && !again; ++k) {
        const int2 q = int2(t.xy) + int2[8](int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1), int2(1, 1), int2(-1, -1), int2(1, -1), int2(-1, 1))[k];
        if (all(q >= 0) && all(q < int2(S->width, S->height))) again = L_.saw[pixelOf(uint2(q))] != own;
    }
    [loop] for (uint k = 1u; k < 5u; ++k) listed(at * 8u + k, again && isClear(at * 5u + k));
}

struct Face2 { float3 at, n, g; bool within; float3 base; uint facet; };
Face2 face2(uint instant, uint body, uint prim, float2 bary, float3 v) {
    const Shape sh = S->shapes[S->wears[instant * S->nbodies + body]];
    const Pose m = S->poses[instant * S->nbodies + body];
    uint* i = S->indices + sh.firstIndex + 3u * prim;
    Vertex* a = S->vertices + sh.firstVertex + i[0];
    Vertex* b = S->vertices + sh.firstVertex + i[1];
    Vertex* c = S->vertices + sh.firstVertex + i[2];
    const float3 pa = a->p, pb = b->p, pc = c->p;
    Face2 o;
    o.at = placed(m, pa + (pb - pa) * bary.x + (pc - pa) * bary.y);
    o.g = normalize(turned(m, cross(pb - pa, pc - pa)));
    o.n = normalize(turned(m, octahedral(a->normal) * (1.0 - bary.x - bary.y) + octahedral(b->normal) * bary.x + octahedral(c->normal) * bary.y));
    o.facet = a->normal == b->normal && b->normal == c->normal ? pcg(toOctahedral(o.g) & 0xfff8fff8u) : 0u;
    o.within = dot(o.g, v) < 0.0;
    if (o.within) o.g = -o.g, o.n = -o.n;
    o.base = materialOf(instant, body)->base;
    return o;
}
struct Going { float3 from; uint in_; float3 way; uint seen; float3 through; };
static const uint kStack = 5u, kAsked = 1u << 30;  // kAsked, in in_: the lamps on this way have been asked for
uint packed(Inside i) { return min(i.b.x, 1023u) | min(i.b.y, 1023u) << 10 | min(i.b.z, 1023u) << 20; }
Inside unpacked(uint w) { Inside i; i.b = uint3(w, w >> 10, w >> 20) & 1023u; i.b = select(i.b == 1023u, uint3(~0u), i.b); return i; }

struct Walk {
    Going q[kStack];
    uint n, at, body, done, saw, seen;
    uint last;              // what the strongest way ended on
    float main;
    float3 light;
    [mutating] void push(float3 at_, float3 g, float3 way, float3 through, uint in_) {
        uint k = n;
        if (n >= kStack) {                  // full: the weakest of all gives way
            float least = luminance(through);
            [loop] for (uint m = 0; m < kStack; ++m) { const float l = luminance(q[m].through); if (l < least) least = l, k = m; }
            if (k == n) { light += through * fillAt(way); return; }
            light += q[k].through * fillAt(q[k].way);
        } else ++n;
        q[k].from = at_ + g * ((dot(way, g) >= 0.0 ? 1.0 : -1.0) * offsetSlack(at_).x), q[k].way = way, q[k].through = through, q[k].in_ = in_, q[k].seen = seen;
    }
    float3 fillAt(float3 way) { float3* f = L_.fills + 4u * body; return max(f[0] + f[1] * way.x + f[2] * way.y + f[3] * way.z, 0.0); }
    [mutating] void met(Face2 s, uint which, float3 v, uint in_, float3 through, uint instant, bool first) {
        Surface u;
        u.v = v, u.n = s.n, u.g = s.g, u.within = s.within, u.body = which;
        const Face f = faceOf(unpacked(in_), u, instant);
        if (f.none) { push(s.at, s.g, -v, through, packed(f.next)); return; }
        const Ways w = waysAt(u, f, s.n);
        const uint next = packed(f.next);
        const float3 a = through * w.share, b = through * s.base * (1.0 - w.share);
        const float la = luminance(a), lb = luminance(b);
        const uint before = pcg(seen + pcg(which * 2u + uint(s.within) + s.facet));
        seen = pcg(before + 1u);
        if (first || la > L_.least) push(s.at, s.g, w.back, a, in_); else light += a * fillAt(w.back);
        seen = pcg(before);
        if (first || lb > L_.least) push(s.at, s.g, w.on, b, next); else if (lb > 0.0) light += b * fillAt(w.on);
    }
    [mutating] void begins(uint which, uint instant, Camera c) {
        const Vis h = L_.vis[which / 8u * 5u + which % 8u];
        at = which / 8u * 5u + (p.y == 0u ? 0u : which % 8u), n = 0u, done = 0u, light = 0.0, saw = seen = last = 0u, main = 0.0;
        body = h.body;
        Face2 s = face2(instant, h.body, h.prim, h.bary, float3(0.0, 0.0, 1.0));
        const float3 v = toEye(c, s.at);
        if (dot(s.g, v) < 0.0) s.g = -s.g, s.n = -s.n;
        s.within = false;
        met(s, h.body, v, packed(inNothing()), 1.0, instant, true);
    }
    // One ray. false: nothing is left.
    [mutating] bool step(uint instant, Camera c) {
        if (n == 0u) return false;
        uint best = 0u;
        float most = luminance(q[0].through);
        [loop] for (uint m = 1; m < n; ++m) { const float l = luminance(q[m].through); if (l > most) most = l, best = m; }
        Going b = q[best];
        q[best] = q[--n];
        if (done++ >= L_.faces) { light += b.through * fillAt(b.way); [loop] for (uint m = 0; m < n; ++m) light += q[m].through * fillAt(q[m].way); n = 0u; return false; }
        seen = b.seen;
        const float strength = most;
        const Inside in = unpacked(b.in_);
        const uint inner = ruling(in, instant);
        const bool asked = (b.in_ & kAsked) != 0u;
        b.in_ &= ~kAsked;
        const Hit x = castMid(INNER != 0 && inner != ~0u ? kWithin : kAll, b.from, b.way, 0.0, 1e30);
        if (x.any() && inner != ~0u) b.through *= exp(-materialOf(instant, inner)->absorption * x.t);
        if (inner == ~0u && !asked) [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) { Towards t; if (meetsLamp(S->lamps[instant * S->nlamps + k], b.from, b.way, t) && t.reach <= x.t) { const float3 l = b.through * t.light * c.exposure; light += l; if (luminance(l) > 0.02) saw += pcg(seen + 77u + k); } }
        if (!x.any()) { if (strength > main) main = strength, last = pcg(seen + 5u); light += b.through * skyFrom(S->skies[instant], b.way) * c.exposure; return n > 0u; }
        if (materialOf(instant, x.body)->transmission > 0.0) { met(face2(instant, x.body, x.prim, x.bary, -b.way), x.body, -b.way, b.in_, b.through, instant, false); return n > 0u; }
        const Surface y = surfaceOf(S, instant, x.body, x.prim, x.bary, -b.way);
        light += b.through * y.emitted * c.exposure;
        if (strength > main) main = strength, last = pcg(seen + pcg(x.body + 9u));
        // A thing that mostly mirrors: the chain goes on from it. Its lamps are asked below by the closed form.
        const bool metal = y.s.gloss > 0.5;
        if (metal) push(y.at, y.g, reflect(b.way, y.n), b.through * y.s.mirrored, b.in_ | kAsked);
        {
            const float3 at_ = pixelAndDepth(c, y.at);
            if (at_.z > c.near && all(at_.xy >= 0.0) && all(at_.xy < float2(S->width, S->height))) {
                const float2 g = at_.xy - 0.5, f = frac(g);
                const int2 low = int2(floor(g));
                float3 lamps = 0.0, round = 0.0;
                float3 share = 0.0;
                float sum = 0.0;
                [ForceUnroll] for (uint k = 0; k < 4u; ++k) {
                    const int2 o = clamp(low + int2(int(k & 1u), int(k >> 1)), int2(0), int2(S->width, S->height) - 1);
                    const LeanView w = L_.view[pixelOf(uint2(o))];
                    if (w.body != x.body || abs(w.z - at_.z) > 0.01 * at_.z || dot(octahedral(w.normal), y.n) < 0.6) continue;
                    const float by = ((k & 1u) != 0u ? f.x : 1.0 - f.x) * ((k >> 1) != 0u ? f.y : 1.0 - f.y) + 1e-4;
                    lamps += float3(w.lamps) * by, round += float3(w.round) * by, share += float3(w.share) * by, sum += by;
                }
                if (sum > 0.2) {
                    light += b.through * ((lamps + round) * y.s.matte + (metal ? 0.0 : round * y.s.mirrored)) / sum;
#if GLOSS
                    if (y.s.width < 0.5 && any(share > 0.0)) {
                        Gives give;
                        lampsGive(y, y.s.width, instant, give);
                        [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) light += b.through * give.mirrored[k] * (share / sum * c.exposure);
                    }
#endif
                    return n > 0u;
                }
            }
        }
        uint to;
        InterlockedAdd(L_.counts[11], 1u, to);
        if (to < L_.most) { Missed o; o.at = at, o.through = H3(b.through), o.first = uint16_t(body), o.way = b.way, o.body = x.body, o.prim = x.prim, o.bary = x.bary; L_.missed[to] = o; }
        return n > 0u;
    }
    void ends() { const uint k = at * 3u; L_.light[k].add(light.x), L_.light[k + 1u].add(light.y), L_.light[k + 2u].add(light.z); if (p.y == 0u) L_.saw[at / 5u] = (saw + last) | 1u; }
};
[shader("compute")]
[numthreads(32, 1, 1)]
void csChain(uint3 t : SV_DispatchThreadID) {
    const uint instant = p.frame * S->moments + p.moment, all_ = L_.counts[p.y * 4u + 3u];
    const Camera c = S->cameras[instant];
    Walk w;
#if DUTY
    bool busy = false;
    w.n = 0u;
    [loop] for (uint turn = 0; turn < 4096u; ++turn) {
        if (!busy) {
            uint next;
            InterlockedAdd(L_.counts[12u + p.y], 1u, next);
            if (next >= all_) break;
            w.begins(L_.list[p.y * p.x + next], instant, c), busy = true;
        }
        if (!w.step(instant, c)) w.ends(), busy = false;
    }
#else
    if (t.x >= all_) return;
    w.begins(L_.list[p.y * p.x + t.x], instant, c);
    while (w.step(instant, c)) {}
    w.ends();
#endif
}
// The indirect groups for what was counted. z: where the count is; y: where the groups go; n: a group's threads
[shader("compute")]
[numthreads(1, 1, 1)]
void csGroups() { L_.counts[p.y] = (min(L_.counts[p.z], L_.most) + p.n - 1u) / p.n, L_.counts[p.y + 1u] = 1u, L_.counts[p.y + 2u] = 1u; }
// What the view doesn't show, or shows otherwise than from here: the lamps by the closed form, a ray to each that brings over a fiftieth, and the scene's fill
[shader("compute")]
[numthreads(32, 1, 1)]
void csMissed(uint3 t : SV_DispatchThreadID) {
    if (t.x >= min(L_.counts[11], L_.most)) return;
    const Missed m = L_.missed[t.x];
    const uint instant = p.frame * S->moments + p.moment;
    const Surface y = surfaceOf(S, instant, m.body, m.prim, m.bary, -m.way);
    Gives g;
    lampsGive(y, y.s.width, instant, g);
    // The fill where the met thing stands: here each thing's own, in the engine that of the place (3d-light's measured fill, or the kept cells).
    float3* f = L_.fills + 4u * m.body;
    const float3 mirror = reflect(m.way, y.n);
    float3 light = (max(f[0] + (f[1] * y.n.x + f[2] * y.n.y + f[3] * y.n.z) * (2.0 / 3.0), 0.0) * y.s.matte + (y.s.gloss > 0.5 ? 0.0 : max(f[0] + f[1] * mirror.x + f[2] * mirror.y + f[3] * mirror.z, 0.0) * y.s.mirrored));
    [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) {
        const float3 all_ = g.matte[k] + g.mirrored[k];
        if (luminance(all_) < 0.02 * g.whole) continue;
        const Lamp a = S->lamps[instant * S->nlamps + k];
        light += all_ * S->cameras[instant].exposure * (lampThrough(a, y, luminance(g.mirrored[k]) > luminance(g.matte[k]) ? nearestOf(a, y.at, mirror) : float2(0.5), instant));
    }
    light *= float3(m.through);
    const uint k = m.at * 3u;
    L_.light[k].add(light.x), L_.light[k + 1u].add(light.y), L_.light[k + 2u].add(light.z);
}
// For the picture (the fold's part): a: float4, four a pixel: what each place shows, or the whole pixel's
[shader("compute")]
[numthreads(8, 8, 1)]
void csJoin(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint at = pixelOf(t.xy);
    float* l = (float*)L_.light;
    float3 sum = 0.0, own[4];
    float n = 0.0;
    const uint saw = L_.saw[at];
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) { const uint j = (at * 5u + k + 1u) * 3u; own[k] = float3(l[j], l[j + 1u], l[j + 2u]); if (any(own[k] > 0.0)) sum += own[k], n += 1.0; }
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) ((float4*)p.a)[at * 4u + k] = float4(n == 0.0 ? float3(l[at * 15u], l[at * 15u + 1u], l[at * 15u + 2u]) : any(own[k] > 0.0) ? own[k] : sum / n, saw != 0u ? 1.0 : 0.0);
}
