// The form of clear.slang as the engine would run it: its passes, for their times and pictures. From the raster's ids at a pixel's middle and its four places: one place a
// pixel, then the four places of the pixels that didn't see what those about them saw.
// DUTY=1: threads that take the next pixel when theirs is done. INNER=1: a ray inside a body meets only clear things and what stands in them, by mask; 2: in a structure of those alone. GLOSS=1: what a met thing mirrors of the lamps.
#include "clear.slang"
#ifndef DUTY
#define DUTY 0
#endif
#ifndef TWICE
#define TWICE 0
#endif
#ifndef INNER
#define INNER 0
#endif
#ifndef GLOSS
#define GLOSS 1
#endif
static const uint kWithin = 0x20u;

// A body as a chain needs it, one load: its place, where its triangles are, what it is made of. csRecs writes them once a frame.
struct Rec { float4 r[3]; uint firstIndex, firstVertex, flags; float rank; float3 base; float ior; float3 absorption; float pad; };  // flags: 1 clear, 2 thin
struct LeanView { float z; uint body, normal; H3 lamps, round, share, colour; };
// Where a pixel's main way ends in the view, what share of the light there it brings (the thing's colour left out), and the light that it brings; body ~0: not in the view
struct Main { float2 at; uint body, front; H3 through, light; };
struct Missed { uint at; H3 through; uint16_t first; float3 way; uint body, prim; float2 bary; };
struct Lean {
    uint4* lobes;                       // first, as in One
    Vis* vis;                           // five a pixel: its middle, its four places
    LeanView* view; uint* list; uint* counts;   // counts: 0-2 groups of the chain, 3 its pixels; 4-7 the same for the second list; 8-10 groups of the misses, 11 how many
    Atomic<float>* light;               // three for each of a pixel's five: the first is what one place found, for the whole pixel
    Missed* missed; float3* fills; uint* saw;
    uint faces; float least; uint most;
    float stop;                         // a chain ends when all that is left to follow brings less than this share
    float contrast;                     // a pixel gets its four places only where it differs from one beside it by so many codes of 255; 0: wherever they saw different things
    uint places;                        // most rays for one of a pixel's four places
    float leastThere;                   // least for those
    float shared;                       // a way that brings less than this share is followed by one of four neighbours, for all of them; 0: none
    Settled* settled;
    Rec* recs;
    Main* mains;
    float apart;                        // over 0: chains for one pixel of four; the others take the main way's place from those about them, where these saw the same, and their other light, where it differs by less than so many codes of 255
    uint pad;
    uint* shows;                        // what the raster would say of a pixel: bits 0-4: its middle and places that show something clear
};
uint countsOf(uint y) { return y < 2u ? y * 4u : 16u; }  // the lists: 0 pixels (or one of four), 1 those between that need their own, 2 places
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
    const uint clear_ = h.any() && materialOf(instant, h.body)->transmission > 0.0 ? 1u << p.z : 0u;
    if (p.z == 0u) L_.shows[pixelOf(t.xy)] = clear_; else L_.shows[pixelOf(t.xy)] |= clear_;
    const Settled s = L_.settled[pixelOf(t.xy)];
    LeanView o = {};
    const float by = 1.0 / max(s.n, 1.0);
    o.z = s.z, o.body = s.body, o.normal = s.normal, o.lamps = H3(min(s.lamps * by, 6e4)), o.round = H3(min(s.round * by, 6e4)), o.share = H3(s.share), o.colour = H3(s.colour);
    L_.view[pixelOf(t.xy)] = o;
}
// The lists, in tiles' order. y: 0: the pixels that show something clear, each by its middle or the first of its places that does; 1: the places of those that didn't see what
// the eight about them saw. An entry: the pixel times 8 and which of its five.
void listed(uint which, bool want) {
    const uint n = WaveActiveCountBits(want), before = WavePrefixCountBits(want);
    uint from;
    if (n == 0u) return;
    if (WaveIsFirstLane()) InterlockedAdd(L_.counts[countsOf(p.y) + 3u], n, from);
    from = WaveReadLaneFirst(from);
    if (want) L_.list[p.y * p.x + from + before] = which;
}
// About what the eye is shown of it: enough to say whether an edge is seen.
float3 shownBy(uint at) { float* l = (float*)L_.light + at * 15u; const float3 c = float3(l[0], l[1], l[2]); return pow(c / (c + 0.4), 1.0 / 1.6); }
bool isClear(uint at) { const uint b = L_.vis[at].body; return b != ~0u && materialOf(p.frame * S->moments, b)->transmission > 0.0; }
[shader("compute")]
[numthreads(8, 8, 1)]
void csList(uint3 t : SV_DispatchThreadID) {
    const bool in = all(t.xy < uint2(S->width, S->height));
    const uint at = pixelOf(t.xy);
    if (p.y == 0u) {
        uint k = 5u;
        if (in) { const uint shows = L_.shows[at]; if (shows != 0u) k = firstbitlow(shows); }
        if (in) L_.saw[at] = 0u;
        listed(at * 8u + k, k < 5u && (L_.apart <= 0.0 || all((t.xy & 1u) == 0u)));
        return;
    }
    const uint own = in ? L_.saw[at] : 0u;
    bool again = false;
    const float3 shown = own != 0u && L_.contrast > 0.0 ? shownBy(at) : 0.0;
    if (own != 0u) [loop] for (uint k = 0; k < 8u && !again; ++k) {
        const int2 q = int2(t.xy) + int2[8](int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1), int2(1, 1), int2(-1, -1), int2(1, -1), int2(-1, 1))[k];
        if (all(q >= 0) && all(q < int2(S->width, S->height))) {
            const uint o = pixelOf(uint2(q));
            again = L_.saw[o] != own;
            // Beside a pixel without anything clear the edge is the raster's: its places count.
            if (again && L_.contrast > 0.0 && L_.saw[o] != 0u) { const float3 d = abs(shownBy(o) - shown); again = max(d.r, max(d.g, d.b)) * 255.0 > L_.contrast; }
        }
    }
    [loop] for (uint k = 1u; k < 5u; ++k) listed(at * 8u + k, again && (L_.shows[at] >> k & 1u) != 0u);
}

struct Face2 { float3 at, n, g; bool within; float3 base; uint facet; };
Face2 face2(uint instant, uint body, uint prim, float2 bary, float3 v) {
#if PACKED
    const Rec sh = L_.recs[body];
    Pose m;
    m.r = sh.r;
#else
    const Shape sh = S->shapes[S->wears[instant * S->nbodies + body]];
    const Pose m = S->poses[instant * S->nbodies + body];
#endif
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
#if !PACKED
    o.base = materialOf(instant, body)->base;
#endif
    return o;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csRecs(uint3 t : SV_DispatchThreadID) {
    if (t.x >= S->nbodies) return;
    const uint instant = p.frame * S->moments + p.moment, wears = S->wears[instant * S->nbodies + t.x];
    if (wears == ~0u) return;
    const Material m = *materialOf(instant, t.x);
    const Pose q = S->poses[instant * S->nbodies + t.x];
    Rec o;
    o.r = q.r, o.firstIndex = S->shapes[wears].firstIndex, o.firstVertex = S->shapes[wears].firstVertex, o.flags = uint(m.transmission > 0.0) | (m.flags & 1u) << 1, o.rank = m.spare0;
    o.base = m.base, o.ior = m.ior, o.absorption = m.absorption, o.pad = 0.0;
    L_.recs[t.x] = o;
}
#ifndef PACKED
#define PACKED 1
#endif
#ifndef VIEW
#define VIEW 1
#endif
// The bodies that a ray is in, ten bits each, the ruling one lowest.
static const uint kNone = 0x3fffffffu;
struct Held {
    uint w;
    uint rules() { return w & 1023u; }  // 1023: nothing
    bool holds(uint k) { return (w & 1023u) == k || (w >> 10 & 1023u) == k || (w >> 20 & 1023u) == k; }
    Held without(uint k) {
        Held o;
        o.w = (w & 1023u) == k ? w >> 10 | 1023u << 20 : (w >> 10 & 1023u) == k ? (w & 1023u) | (w >> 10 & 0xffc00u) | 1023u << 20 : (w >> 20 & 1023u) == k ? w | 1023u << 20 : w;
        return o;
    }
    Held with(uint k, float rank) {
        if (holds(k)) return this;
        const uint a = w & 1023u, b = w >> 10 & 1023u;
        Held o;
        if (a == 1023u || rank > L_.recs[a].rank) o.w = k | (w & 0xfffffu) << 10;
        else if (b == 1023u || rank > L_.recs[b].rank) o.w = a | k << 10 | b << 20;
        else o.w = (w & 0xfffffu) | k << 20;
        return o;
    }
};
struct Going { float3 from; uint in_; float3 way; uint seen; float3 through; uint tree; };  // tree: the ways taken since the first face, a bit each; kOwn: one that this pixel follows for its neighbours
static const uint kOwn = 1u << 31;
static const uint kStack = 5u, kAsked = 1u << 30;  // kAsked, in in_: the lamps on this way have been asked for
uint packed(Inside i) { return min(i.b.x, 1023u) | min(i.b.y, 1023u) << 10 | min(i.b.z, 1023u) << 20; }
Inside unpacked(uint w) { Inside i; i.b = uint3(w, w >> 10, w >> 20) & 1023u; i.b = select(i.b == 1023u, uint3(~0u), i.b); return i; }

struct Walk {
    Going q[kStack];
    uint n, at, body, done, saw, seen;
    uint last;              // what the strongest way ended on
    float main;
    float3 light, side;                         // side: what the ways that are shared brought
    uint tree, phase;
    Main where;
    float3 brought;
    [mutating] void add(float3 l) { if ((tree & kOwn) != 0u) side += l; else light += l; }
    [mutating] void push(float3 at_, float3 g, float3 way, float3 through, uint in_, uint tree_) {
        if (L_.shared > 0.0 && p.y != 2u && (tree_ & kOwn) == 0u && tree_ >= 4u && luminance(through) < L_.shared) {
            if ((pcg(tree_) >> 7 & 3u) != phase) return;
            tree_ |= kOwn;
        }
        uint k = n;
        if (n >= kStack) {                  // full: the weakest of all gives way
            float least = luminance(through);
            [loop] for (uint m = 0; m < kStack; ++m) { const float l = luminance(q[m].through); if (l < least) least = l, k = m; }
            if (k == n) { if ((tree_ & kOwn) != 0u) side += through * fillAt(way); else light += through * fillAt(way); return; }
            const float3 l_ = q[k].through * fillAt(q[k].way);
            if ((q[k].tree & kOwn) != 0u) side += l_; else light += l_;
        } else ++n;
        q[k].from = at_ + g * ((dot(way, g) >= 0.0 ? 1.0 : -1.0) * offsetSlack(at_).x), q[k].way = way, q[k].through = through, q[k].in_ = in_, q[k].seen = seen, q[k].tree = tree_;
    }
    float3 fillAt(float3 way) { float3* f = L_.fills + 4u * body; return max(f[0] + f[1] * way.x + f[2] * way.y + f[3] * way.z, 0.0); }
    [mutating] void met(Face2 s, uint which, float3 v, uint in_, float3 through, uint instant, bool first) {
#if PACKED
        const Rec r = L_.recs[which];
        const Held held = { in_ & kNone };
        const bool thin = (r.flags & 2u) != 0u;
        Held here = held, then = held;
        float eta = 1.0 / r.ior;
        if (!thin) {
            if (s.within) here = held.with(which, r.rank), then = here.without(which); else then = held.with(which, r.rank);
            const uint a_ = here.rules(), b_ = then.rules();
            if (a_ == b_) { push(s.at, s.g, -v, through, then.w, tree); return; }
            eta = (a_ == 1023u ? 1.0 : a_ == which ? r.ior : L_.recs[a_].ior) / (b_ == 1023u ? 1.0 : b_ == which ? r.ior : L_.recs[b_].ior);
        }
        Surface u;
        u.v = v, u.g = s.g;
        Face f;
        f.eta = eta, f.thin = thin;
        const Ways w = waysAt(u, f, s.n);
        const uint next = then.w;
        const float3 a = through * w.share, b = through * r.base * (1.0 - w.share);
#else
        Surface u;
        u.v = v, u.n = s.n, u.g = s.g, u.within = s.within, u.body = which;
        const Face f = faceOf(unpacked(in_), u, instant);
        if (f.none) { push(s.at, s.g, -v, through, packed(f.next), tree); return; }
        const Ways w = waysAt(u, f, s.n);
        const uint next = packed(f.next);
        const float3 a = through * w.share, b = through * s.base * (1.0 - w.share);
#endif
        const float la = luminance(a), lb = luminance(b);
        const uint before = pcg(seen + pcg(which * 2u + uint(s.within) + s.facet));
        if (first) where.front = before;
        seen = pcg(before + 1u);
        const float least = p.y != 2u ? L_.least : L_.leastThere;
        if (first || la > least) push(s.at, s.g, w.back, a, in_, (tree & kOwn) | (tree << 1 & 0x3fffffffu)); else add(a * fillAt(w.back));
        seen = pcg(before);
        if (first || lb > least) push(s.at, s.g, w.on, b, next, (tree & kOwn) | (tree << 1 & 0x3fffffffu) | 1u); else if (lb > 0.0) add(b * fillAt(w.on));
    }
    [mutating] void begins(uint which, uint instant, Camera c) {
        const Vis h = L_.vis[which / 8u * 5u + which % 8u];
        at = which / 8u * 5u + (p.y != 2u ? 0u : which % 8u), where.body = ~0u, where.front = 0u, brought = 0.0, n = 0u, done = 0u, light = side = 0.0, tree = 1u, phase = (which / 8u % S->width & 1u) | (which / 8u / S->width & 1u) << 1, saw = seen = last = 0u, main = 0.0;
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
        float all_ = most;
        if (done > 0u) [loop] for (uint m = 1; m < n; ++m) { const float l = luminance(q[m].through); all_ += l; if (l > most) most = l, best = m; }
        Going b = q[best];
        q[best] = q[--n];
        if (done++ >= (p.y != 2u ? L_.faces : L_.places) || (done > 2u && all_ < L_.stop)) { tree = b.tree, add(b.through * fillAt(b.way)); [loop] for (uint m = 0; m < n; ++m) tree = q[m].tree, add(q[m].through * fillAt(q[m].way)); n = 0u; return false; }
        seen = b.seen, tree = b.tree;
        const bool own = (tree & kOwn) != 0u;
        const float strength = own ? 0.0 : most;
#if PACKED
        const uint inner_ = b.in_ & 1023u, inner = inner_ == 1023u ? ~0u : inner_;
#else
        const uint inner = ruling(unpacked(b.in_), instant);
#endif
        const bool asked = (b.in_ & kAsked) != 0u;
        b.in_ &= ~kAsked;
        Hit x = castMid(INNER != 0 && inner != ~0u ? kWithin : kAll, b.from, b.way, 0.0, 1e30, false, INNER == 2 && inner != ~0u ? kInner : kMid);
#if TWICE  // what a ray costs: every one is sent twice
        { const Hit o = castMid(kAll, b.from + 1e-6 * b.way, b.way, 0.0, 1e30); if (o.t < 0.5 * x.t && o.t < 1e-9) x.t = o.t; }
#endif
        if (x.any() && inner != ~0u) b.through *= exp(-L_.recs[inner].absorption * x.t);
        if (inner == ~0u && !asked) [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) { Towards t; if (meetsLamp(S->lamps[instant * S->nlamps + k], b.from, b.way, t) && t.reach <= x.t) { const float3 l = b.through * t.light * c.exposure; add(l); if (!own && luminance(l) > 0.02) saw += pcg(seen + 77u + k); } }
        if (!x.any()) { if (strength > main) main = strength, last = pcg(seen + 5u), where.body = ~0u, brought = 0.0; add(b.through * skyFrom(S->skies[instant], b.way) * c.exposure); return n > 0u; }
        if ((L_.recs[x.body].flags & 1u) != 0u) { met(face2(instant, x.body, x.prim, x.bary, -b.way), x.body, -b.way, b.in_, b.through, instant, false); return n > 0u; }
#if !VIEW
        add(b.through * 0.2); return n > 0u;
#endif
        const Surface y = surfaceOf(S, instant, x.body, x.prim, x.bary, -b.way);
        add(b.through * y.emitted * c.exposure);
        const bool strongest = strength > main;
        if (strongest) main = strength, last = pcg(seen + pcg(x.body + 9u)), where.body = ~0u, brought = 0.0;
        // A thing that mostly mirrors: the chain goes on from it. Its lamps are asked below by the closed form.
        const bool metal = y.s.gloss > 0.5;
        if (metal) push(y.at, y.g, reflect(b.way, y.n), b.through * y.s.mirrored, b.in_ | kAsked, tree);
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
                    if (strongest && !metal) where.body = x.body, where.at = at_.xy, where.through = H3(b.through), brought = b.through * (lamps + round) * y.s.matte / sum;
                    add(b.through * ((lamps + round) * y.s.matte + (metal ? 0.0 : round * y.s.mirrored)) / sum);
#if GLOSS
                    if (y.s.width < 0.5 && any(share > 0.0)) {
                        Gives give;
                        lampsGive(y, y.s.width, instant, give);
                        [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) add(b.through * give.mirrored[k] * (share / sum * c.exposure));
                    }
#endif
                    return n > 0u;
                }
            }
        }
        uint to;
        InterlockedAdd(L_.counts[11], 1u, to);
        if (to < L_.most) { Missed o; o.at = own ? p.x * 5u + at / 5u : at, o.through = H3(b.through), o.first = uint16_t(body), o.way = b.way, o.body = x.body, o.prim = x.prim, o.bary = x.bary; L_.missed[to] = o; }
        return n > 0u;
    }
    [mutating] void ends() { const uint k = at * 3u; L_.light[k].add(light.x), L_.light[k + 1u].add(light.y), L_.light[k + 2u].add(light.z); if (p.y != 2u && L_.shared > 0.0) { const uint j = p.x * 15u + at / 5u * 3u; L_.light[j].add(side.x), L_.light[j + 1u].add(side.y), L_.light[j + 2u].add(side.z); } if (p.y != 2u) { L_.saw[at / 5u] = (saw + last) | 1u; if (L_.apart > 0.0) where.light = H3(brought), L_.mains[at / 5u] = where; } }
};
[shader("compute")]
[numthreads(32, 1, 1)]
void csChain(uint3 t : SV_DispatchThreadID) {
    const uint instant = p.frame * S->moments + p.moment, all_ = L_.counts[countsOf(p.y) + 3u];
    const Camera c = S->cameras[instant];
    Walk w;
#if DUTY
    bool busy = false;
    w.n = 0u;
    [loop] for (uint turn = 0; turn < 4096u; ++turn) {
        if (!busy) {
            uint next;
            InterlockedAdd(L_.counts[20u + p.y], 1u, next);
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
// The pixels between the chains (apart): by those about them, or onto the second list.
float3 codes(float3 c) { return pow(max(c, 0.0) / (max(c, 0.0) + 0.4), 1.0 / 1.6); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csBetween(uint3 t : SV_DispatchThreadID) {
    const bool in = all(t.xy < uint2(S->width, S->height));
    const uint at = pixelOf(t.xy);
    const uint2 odd = t.xy & 1u;
    uint k = 5u;
    if (in && any(odd != 0u)) { const uint shows = L_.shows[at]; if (shows != 0u) k = firstbitlow(shows); }
    bool own = k < 5u;
    if (k == 0u) {
        const int2 a = odd.x == 0u ? int2(0, 1) : int2(1, 0), b = all(odd == 1u) ? int2(0, 1) : int2(0);
        const int2 q[4] = { int2(t.xy) - a - b, int2(t.xy) + a + b, int2(t.xy) - a + b, int2(t.xy) + a - b };
        const uint n = all(odd == 1u) ? 4u : 2u;
        bool same = true;
        [loop] for (uint j = 0; j < n; ++j) same = same && all(q[j] >= 0) && all(q[j] < int2(S->width, S->height));
        if (same) {
            uint g[4];
            [loop] for (uint j = 0; j < 4u; ++j) g[j] = pixelOf(uint2(q[j < n ? j : j - 2u]));
            const uint saw = L_.saw[g[0]];
            same = saw != 0u && L_.saw[g[1]] == saw && L_.saw[g[2]] == saw && L_.saw[g[3]] == saw;
            if (same) {
                const uint instant = p.frame * S->moments + p.moment;
                Main m[4];
                [ForceUnroll] for (uint j = 0; j < 4u; ++j) m[j] = L_.mains[g[j]];
                const Vis h = L_.vis[at * 5u];
                const Face2 s = face2(instant, h.body, h.prim, h.bary, float3(0.0));
                same = pcg(pcg(h.body * 2u + s.facet)) == m[0].front && all(uint3(m[1].body, m[2].body, m[3].body) == m[0].body) && all(uint3(m[1].front, m[2].front, m[3].front) == m[0].front);
                if (same) {
                    float3 rest[4], whole = 0.0;
                    [ForceUnroll] for (uint j = 0; j < 4u; ++j) { const uint l = g[j] * 15u; const float3 w = float3(((float*)L_.light)[l], ((float*)L_.light)[l + 1u], ((float*)L_.light)[l + 2u]); rest[j] = w - float3(m[j].light), whole += 0.25 * w; }
                    const float3 mean = 0.25 * (rest[0] + rest[1] + rest[2] + rest[3]);
                    const float3 half_ = 0.5 * (max(max(rest[0], rest[1]), max(rest[2], rest[3])) - min(min(rest[0], rest[1]), min(rest[2], rest[3])));
                    const float3 d = codes(whole + half_) - codes(whole - half_);
                    same = max(d.r, max(d.g, d.b)) * 255.0 < L_.apart;
                    float3 light = mean;
                    if (same && m[0].body != ~0u) {
                        const float2 c = 0.25 * (m[0].at + m[1].at + m[2].at + m[3].at), bend = n == 4u ? 0.5 * (m[0].at + m[1].at - m[2].at - m[3].at) : float2(0.0), wide = m[0].at - m[1].at;
                        same = dot(bend, bend) < 1.0 && dot(wide, wide) < 256.0;
                        const float2 f = frac(c - 0.5);
                        const int2 low = int2(floor(c - 0.5));
                        float3 l = 0.0;
                        float sum = 0.0, z = 0.0;
                        [ForceUnroll] for (uint j = 0; j < 4u; ++j) {
                            const int2 o = clamp(low + int2(int(j & 1u), int(j >> 1)), int2(0), int2(S->width, S->height) - 1);
                            const LeanView w = L_.view[pixelOf(uint2(o))];
                            if (w.body != m[0].body) continue;
                            const float by = ((j & 1u) != 0u ? f.x : 1.0 - f.x) * ((j >> 1) != 0u ? f.y : 1.0 - f.y) + 1e-4;
                            l += (float3(w.lamps) + float3(w.round)) * float3(w.colour) * by, sum += by;
                        }
                        same = same && sum > 0.2;
                        light += l / max(sum, 1e-4) * 0.25 * (float3(m[0].through) + float3(m[1].through) + float3(m[2].through) + float3(m[3].through));
                    }
                    if (same) { own = false; L_.saw[at] = saw; L_.light[at * 15u].add(light.x), L_.light[at * 15u + 1u].add(light.y), L_.light[at * 15u + 2u].add(light.z); }
                }
            }
        }
    }
    listed(at * 8u + k, own);
}
// What the neighbours followed for this pixel: each of the four kinds of ways from the nearest pixels that follow it (itself; both beside; both above; the four across).
[shader("compute")]
[numthreads(8, 8, 1)]
void csShare(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height)) || L_.saw[pixelOf(t.xy)] == 0u) return;
    float* l = (float*)L_.light + p.x * 15u;
    float3 sum[4];
    float n[4];
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) sum[k] = 0.0, n[k] = 0.0;
    [ForceUnroll] for (int y = -1; y <= 1; ++y) [ForceUnroll] for (int x = -1; x <= 1; ++x) {
        const int2 q = int2(t.xy) + int2(x, y);
        if (any(q < 0) || any(q >= int2(S->width, S->height))) continue;
        const uint at = pixelOf(uint2(q));
        if (L_.saw[at] == 0u) continue;
        const uint k = uint(x & 1) | uint(y & 1) << 1;
        sum[k] += float3(l[at * 3u], l[at * 3u + 1u], l[at * 3u + 2u]), n[k] += 1.0;
    }
    float3 all_ = 0.0;
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) all_ += sum[k] / max(n[k], 1.0);
    const uint k = pixelOf(t.xy) * 15u;
    L_.light[k].add(all_.x), L_.light[k + 1u].add(all_.y), L_.light[k + 2u].add(all_.z);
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
