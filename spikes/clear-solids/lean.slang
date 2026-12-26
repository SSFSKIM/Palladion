// The form of clear.slang as the engine would run it: its passes, for their times and pictures. From the raster's ids at a pixel's middle and its four places: one place a
// pixel, then the four places of the pixels that didn't see what those about them saw.
// DUTY=1: threads that take the next pixel when theirs is done. INNER=1: a ray inside a body meets only clear things and what stands in them, by mask; 2: in a structure of those alone. GLOSS=1: what a met thing mirrors of the lamps.
#include "clear.slang"
#ifndef DUTY
#define DUTY 0
#endif
#ifndef FRONT  // 0: without what the first face mirrors
#define FRONT 1
#endif
#ifndef DULL  // 1: clear faces that aren't polished: a way carries how wide its lobe has grown, and reads the view that much softer
#define DULL 0
#endif
#ifndef CORE   // a lobe of slopes (GGX) as two normal ones: how wide the core and the skirt are, in its width, and the skirt's part
#define CORE 1.0
#define SKIRT 3.5
#define PART 0.4
#endif
#ifndef RING   // where on a dull first face's lobe the four ways lie, and how wide each then is, both in the lobe's width; 0: one way by its middle
#define RING 0.9
#define REST 0.6
#endif
#ifndef CONE   // the pixel's own cone goes along each way, in standard deviations (a pixel is 0.29 of its side wide): curved faces widen it and gather it, and what it meets is taken as broad as it is. In a pixel's side; 0: without. With DULL.
#define CONE 0.0
#define CONES 0
#else
#define CONES 1
#endif
#ifndef BEND   // a face's curvature: 0 the mean of its two, 1 their root mean square
#define BEND 0
#endif
#ifndef WHY    // leaves out a source of light, to see what it brings: 1 lamps met, 2 what the view doesn't show, 3 the view, 4 what is left over
#define WHY 0
#endif
#ifndef WIDER  // how far the shared ways are gathered: 1: 3 x 3 pixels, 2: 5 x 5
#define WIDER 2
#endif
#ifndef CALM   // how much less a bright one counts
#define CALM 4.0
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

typedef vector<float16_t, 4> H4;
// A body as a chain needs it, one load: its place, where its triangles are, what it is made of. csRecs writes them once a frame.
struct Rec { float4 r[3]; uint firstIndex, firstVertex, flags; float rank; float3 base; float ior; float3 absorption; float width; };  // flags: 1 clear, 2 thin; width: the lobe's (GGX's alpha), 0 for a polished one
struct LeanView { float z; uint body, normal; H3 lamps, round, share, colour; };
struct Missed { uint at; H3 through; uint16_t first; float3 way; uint body, prim; float2 bary; };
struct Lean {
    uint4* lobes;                       // first, as in One
    Vis* vis;                           // five a pixel: its middle, its four places
    LeanView* view; uint* list; uint* counts;   // counts: 0-2 groups of the chain, 3 its pixels; 4-7 the same for the second list; 8-10 groups of the misses, 11 how many
    Atomic<float>* light;               // three for each of a pixel's five: the first is what one place found, for the whole pixel
    Missed* missed; float3* fills; uint* saw;
    uint faces; float least; uint most;
    uint places;                        // most rays for one of a pixel's four places
    float leastThere;                   // least for those
    float shared;                       // a way that brings less than this share is followed by one of four neighbours, for all of them; 0: none
    uint two;                           // 1: two places at an edge beside the middle, which is there already; 0: four
    uint pad;
    Settled* settled;
    Rec* recs;
    uint* bodies;                       // what an engine has as pictures of their own: the view's ids
    H4* lit;          // and its light, as it shows it; w: whether anything is there
    float4* soft;                       // the view's light softer and softer: levels of half the size each, from half the picture's on, and how much of a cell shows anything
    uint* shows;                        // what the raster would say of a pixel: bits 0-4: its middle and places that show something clear
};
uint countsOf(uint y) { return y * 4u; }  // the lists: 0 pixels, 1 the places of those whose neighbours saw other things
// 152 bytes, `settled` at 104: LeanRun::Rec in clear.cpp says the same.
#define L_ (*(Lean*)p.h)

// What a thing shows, with what it mirrors to the eye: of a metal there is nothing else.
void lay(uint at) {
    const LeanView v = L_.view[at];
    const Settled s = L_.settled[at];
    L_.bodies[at] = v.body, L_.lit[at] = v.body == ~0u ? H4(float4(0.0)) : H4(float4(min((float3(v.lamps) + float3(v.round)) * float3(v.colour) + s.mirrored / max(s.n, 1.0), 6e4), 1.0));
}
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
    if (p.z == 4u) lay(pixelOf(t.xy));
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
        listed(at * 8u + k, k < 5u);
        return;
    }
    const uint own = in ? L_.saw[at] : 0u;
    bool again = false;
    if (own != 0u) [loop] for (uint k = 0; k < 8u && !again; ++k) {
        const int2 q = int2(t.xy) + int2[8](int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1), int2(1, 1), int2(-1, -1), int2(1, -1), int2(-1, 1))[k];
        if (all(q >= 0) && all(q < int2(S->width, S->height))) {
            const uint o = pixelOf(uint2(q));
            again = L_.saw[o] != own;
        }
    }
    [loop] for (uint k = 1u; k < 5u; ++k) {
        // With two: the first and the last, and another only where neither of them nor the middle shows anything clear.
        if (L_.two != 0u && (k == 2u || k == 3u) && (L_.shows[at] & 0x13u) != 0u) { listed(at * 8u + k, false); continue; }
        const bool wants = again && (L_.shows[at] >> k & 1u) != 0u;
        listed(at * 8u + k, wants);
    }
}

struct Face2 { float3 at, n, g; bool within; float3 base; uint facet; float bend; };  // bend: its curvature, over 0 where it bulges towards the viewer
// The curvature of a triangle whose corners' normals lean apart: half the trace of the map from steps on it to the normal's.
float bendOf(float3 e, float3 f, float3 na, float3 nb, float3 nc) {
    const float3 g = cross(e, f), de = nb - na, df = nc - na;
    const float all_ = max(dot(g, g), 1e-24), mean = 0.5 * (dot(g, cross(de, f)) + dot(g, cross(e, df))) / all_;
#if BEND
    return sign(mean) * sqrt(max(2.0 * mean * mean - dot(g, cross(de, df)) / all_, 0.0));
#else
    return mean;
#endif
}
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
    o.bend = 0.0;
#if CONES
    if (o.facet == 0u) o.bend = bendOf(placed(m, pb) - placed(m, pa), placed(m, pc) - placed(m, pa), normalize(turned(m, octahedral(a->normal))), normalize(turned(m, octahedral(b->normal))), normalize(turned(m, octahedral(c->normal)))) * (o.within ? -1.0 : 1.0);
#endif
#if !PACKED
    o.base = materialOf(instant, body)->base;
#endif
    return o;
}
static const uint kSoft = 8u;
uint softAt(uint l) { uint at = 0u; [loop] for (uint k = 1; k < l; ++k) at += ((S->width >> k) + 1u) * ((S->height >> k) + 1u); return at; }
uint2 softSize(uint l) { return uint2((S->width >> l) + 1u, (S->height >> l) + 1u); }
float4 softCell(uint l, int2 x) {
    if (l == 0u) { x = clamp(x, int2(0), int2(S->width, S->height) - 1); return float4(L_.lit[pixelOf(uint2(x))]); }
    const int2 n = int2(softSize(l));
    x = clamp(x, int2(0), n - 1);
    return L_.soft[softAt(l) + uint(x.y * n.x + x.x)];
}
// z: the level that is made, from the one before
[shader("compute")]
[numthreads(8, 8, 1)]
void csSoft(uint3 t : SV_DispatchThreadID) {
    const uint2 n = softSize(p.z);
    if (any(t.xy >= n)) return;
    float4 sum = 0.0;
    // Two by two of the finer ones; the reading between cells smooths them.
    [ForceUnroll] for (int y = 0; y < 2; ++y) [ForceUnroll] for (int x = 0; x < 2; ++x) sum += 0.25 * softCell(p.z - 1u, int2(t.xy) * 2 + int2(x, y));
    L_.soft[softAt(p.z) + t.y * n.x + t.x] = sum;
}
// The view's light about a place, as a normal lobe of `r` pixels sees it.
float4 softly(float2 q, float r) {
    // A cell and the reading between cells together hold a spread of half a cell's size.
    const float l = clamp(log2(max(r, 0.5) / 0.5), 0.0, float(kSoft - 1u));
    const uint low = uint(l);
    float4 o = 0.0;
    [ForceUnroll] for (uint k = 0; k < 2u; ++k) {
        const uint at = min(low + k, kSoft - 1u);
        const float2 g = q / float(1u << at) - 0.5, f = frac(g);
        const int2 x = int2(floor(g));
        o += lerp(lerp(softCell(at, x), softCell(at, x + int2(1, 0)), f.x), lerp(softCell(at, x + int2(0, 1)), softCell(at, x + int2(1, 1)), f.x), f.y) * (k == 0u ? 1.0 - frac(l) : frac(l));
    }
    return o;
}
float erf_(float x) { const float a = abs(x), t = 1.0 / (1.0 + a * (0.278393 + a * (0.230389 + a * (0.000972 + a * 0.078108)))); return sign(x) * (1.0 - t * t * t * t); }
// How much of a normal lobe about a way falls on a lamp, and how far off that is.
float lobeOnLamp(Lamp l, float3 at, float3 way, float foot, float wide, out float reach) {
    reach = 1e30;
    if (l.kind == 0.0) {
        const float c = dot(way, l.at), r = max(l.size, 1e-3) * 0.5;
        return c <= 0.0 ? 0.0 : r * r / (r * r + 2.0 * wide * wide) * exp(-(1.0 - c * c) / (r * r + 2.0 * wide * wide));
    }
    const float c = -dot(way, l.way);
    if (abs(c) < 1e-3 || (c < 0.0 && (uint(l.flags) & 1u) == 0u)) return 0.0;
    reach = -dot(l.at - at, l.way) / c;
    if (reach <= 0.0) return 0.0;
    const float3 q = at + way * reach - l.at;
    const float s = max(foot + wide * reach, 1e-5) * sqrt(2.0), x = length(l.x), y = length(l.y), u = dot(q, l.x) / x, v = dot(q, l.y) / y;
    return 0.25 * (erf_((x - u) / s) + erf_((x + u) / s)) * (erf_((y - v) / s) + erf_((y + v) / s));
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
    o.base = m.base, o.ior = m.ior, o.absorption = m.absorption, o.width = m.rough * m.rough <= kSmooth ? 0.0 : m.rough * m.rough;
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
struct Going { float3 from; uint in_; float3 way; uint seen; float3 through; uint tree;
#if DULL
    float foot, wide;                   // how far about the way its light is gathered here, and how fast that grows
#endif
#if CONES
    float2 cone;                        // the same of the pixel's own; below 0 past a focus
#endif
};  // tree: the ways taken since the first face, a bit each; kOwn: one that this pixel follows for its neighbours
static const uint kOwn = 1u << 31;
static const uint kStack = 5u, kAsked = 1u << 30;  // kAsked, in in_: the lamps on this way have been asked for
uint packed(Inside i) { return min(i.b.x, 1023u) | min(i.b.y, 1023u) << 10 | min(i.b.z, 1023u) << 20; }
Inside unpacked(uint w) { Inside i; i.b = uint3(w, w >> 10, w >> 20) & 1023u; i.b = select(i.b == 1023u, uint3(~0u), i.b); return i; }

struct Walk {
    Going q[kStack];
    uint n, at, body, done, saw, seen;
    uint last;              // what the strongest way ended on
    float main;
#if DULL
    float foot, wide;
#endif
#if CONES
    float2 cone;
#endif
    float3 light, side;                         // side: what the ways that are shared brought
    uint tree, phase;
    [mutating] void add(float3 l) { if ((tree & kOwn) != 0u) side += l; else light += l; }
    [mutating] void push(float3 at_, float3 g, float3 way, float3 through, uint in_, uint tree_) {
        if (L_.shared > 0.0 && (tree_ & kOwn) == 0u && tree_ >= 4u && luminance(through) < L_.shared) {
            if ((pcg(tree_) >> 7 & (p.y != 0u && L_.two != 0u ? 1u : 3u)) != phase) return;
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
#if DULL
        q[k].foot = foot, q[k].wide = wide;
#endif
#if CONES
        q[k].cone = cone;
#endif
    }
    float3 fillAt(float3 way) { if (WHY == 4) return 0.0; float3* f = L_.fills + 4u * body; return max(f[0] + f[1] * way.x + f[2] * way.y + f[3] * way.z, 0.0); }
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
        float3 h = s.n;
#if DULL
        // Four ways over a dull first face's lobe, on a ring of slopes; each of four neighbours follows one, for all of them.
        const bool ring = first && r.width > 0.0 && L_.shared > 0.0 && RING > 0.0;
        if (ring) { const Basis o = basisOf(s.n); const float2 q = float2((phase & 1u) != 0u ? 1.0 : -1.0, (phase >> 1) != 0u ? 1.0 : -1.0) * (0.7071 * RING * r.width); h = normalize(s.n + o.x * q.x + o.y * q.y); if (dot(h, v) < 0.02) h = s.n; through *= 0.25, tree |= kOwn, saw += pcg(which + 3u); }
        const float width = ring ? REST * r.width : r.width;
#endif
        const Ways w = waysAt(u, f, h);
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
#if DULL
        const float into = f.thin ? 1.0 : f.eta, before_ = wide;
        wide = sqrt(before_ * before_ + 4.0 * width * width);
#endif
#if CONES
        const float2 cone_ = cone;
        cone.y = cone_.y + 2.0 * s.bend * cone_.x;
#endif
        seen = pcg(before + 1u);
        const float least = p.y == 0u ? L_.least : L_.leastThere;
        if (first && FRONT == 0) {} else if (first || la > least) push(s.at, s.g, w.back, a, in_, (tree & kOwn) | (tree << 1 & 0x3fffffffu)); else add(a * fillAt(w.back));
#if DULL
        // A slope of the face turns what goes through by 1 - eta of itself, and what came in spread out leaves spread by eta. A thin wall bends in and out again.
        const float turn = f.thin ? 2.0 * abs(1.0 - 1.0 / r.ior) * width : abs(1.0 - into) * width;
        wide = sqrt(before_ * before_ * into * into + turn * turn);
#endif
#if CONES
        cone.y = f.thin ? cone_.y : into * cone_.y - (1.0 - into) * s.bend * cone_.x;
#endif
        seen = pcg(before);
        if (first || lb > least) push(s.at, s.g, w.on, b, next, (tree & kOwn) | (tree << 1 & 0x3fffffffu) | 1u); else if (lb > 0.0) add(b * fillAt(w.on));
    }
    [mutating] void begins(uint which, uint instant, Camera c) {
        const Vis h = L_.vis[which / 8u * 5u + which % 8u];
        at = which / 8u * 5u + (p.y == 0u ? 0u : which % 8u),  n = 0u, done = 0u, light = side = 0.0,
#if DULL
        foot = wide = 0.0;
        light = 0.0,
#endif
        tree = 1u, phase = p.y != 0u ? (L_.two != 0u ? uint(which % 8u > 2u) : which % 8u - 1u) : (which / 8u % S->width & 1u) | (which / 8u / S->width & 1u) << 1, saw = seen = last = 0u, main = 0.0;
        body = h.body;
        Face2 s = face2(instant, h.body, h.prim, h.bary, float3(0.0, 0.0, 1.0));
        const float3 v = toEye(c, s.at);
        if (dot(s.g, v) < 0.0) s.g = -s.g, s.n = -s.n, s.bend = -s.bend;
#if CONES
        cone.y = CONE * (p.y == 0u ? 0.29 : 0.17) * length(c.across) / float(S->width), cone.x = cone.y * pixelAndDepth(c, s.at).z;
#endif
        s.within = false;
        met(s, h.body, v, packed(inNothing()), 1.0, instant, true);
    }
    // One ray. false: nothing is left.
    [mutating] bool step(uint instant, Camera c) {
        if (n == 0u) return false;
        uint best = 0u;
        float most = luminance(q[0].through);
                if (done > 0u) [loop] for (uint m = 1; m < n; ++m) { const float l = luminance(q[m].through); if (l > most) most = l, best = m; }
        Going b = q[best];
        q[best] = q[--n];
        if (done++ >= (p.y == 0u ? L_.faces : L_.places)) { tree = b.tree, add(b.through * fillAt(b.way)); [loop] for (uint m = 0; m < n; ++m) tree = q[m].tree, add(q[m].through * fillAt(q[m].way)); n = 0u; return false; }
        seen = b.seen, tree = b.tree;
#if DULL
        foot = b.foot, wide = b.wide;
#if CONES
        cone = b.cone;
        const bool dull = true;
#else
        const bool dull = wide > 0.0;
#endif
#else
        const bool dull = false;
#endif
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
#if DULL
        if (dull && inner == ~0u && !asked) [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) {
            const Lamp a = S->lamps[instant * S->nlamps + k];
            float reach;
#if CONES
            // As broad as both together: at the lamp, so by how far it is.
            const float d = a.kind == 0.0 ? 1e30 : max(dot(a.at - b.from, a.way) / (abs(dot(b.way, a.way)) < 1e-3 ? 1e-3 : dot(b.way, a.way)), 0.0), own_ = a.kind == 0.0 ? abs(cone.y) : abs(cone.x + cone.y * d);
            float on;
            if (wide <= 0.0) on = a.kind == 0.0 ? lobeOnLamp(a, b.from, b.way, 0.0, own_, reach) : lobeOnLamp(a, b.from, b.way, own_, 0.0, reach);
            else {
                const float core = a.kind == 0.0 ? wide * CORE : (foot + wide * d) * CORE, skirt = core * (SKIRT / CORE), c_ = sqrt(core * core + own_ * own_), s_ = sqrt(skirt * skirt + own_ * own_);
                on = a.kind == 0.0 ? lerp(lobeOnLamp(a, b.from, b.way, 0.0, c_, reach), lobeOnLamp(a, b.from, b.way, 0.0, s_, reach), PART) : lerp(lobeOnLamp(a, b.from, b.way, c_, 0.0, reach), lobeOnLamp(a, b.from, b.way, s_, 0.0, reach), PART);
            }
#else
            const float on = lerp(lobeOnLamp(a, b.from, b.way, foot * CORE, wide * CORE, reach), lobeOnLamp(a, b.from, b.way, foot * SKIRT, wide * SKIRT, reach), PART);
#endif
            if (WHY != 1 && on > 0.0 && reach <= x.t) add(b.through * (on * c.exposure) * (a.kind == 0.0 ? a.light / (kPi * pow(sin(max(a.size, 1e-3) * 0.5), 2.0)) : a.light));
        }
        foot += wide * min(x.t, 1e4);
#endif
#if CONES
        cone.x += cone.y * min(x.t, 1e4);
#endif
        if (!dull && inner == ~0u && !asked) [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) { Towards t; if (meetsLamp(S->lamps[instant * S->nlamps + k], b.from, b.way, t) && t.reach <= x.t) { const float3 l = b.through * t.light * c.exposure; add(l); if (!own && luminance(l) > 0.02) saw += pcg(seen + 77u + k); } }
        if (!x.any()) { if (strength > main) main = strength, last = pcg(seen + 5u); add(b.through * skyFrom(S->skies[instant], b.way) * c.exposure); return n > 0u; }
        if ((L_.recs[x.body].flags & 1u) != 0u) { met(face2(instant, x.body, x.prim, x.bary, -b.way), x.body, -b.way, b.in_, b.through, instant, false); return n > 0u; }
#if !VIEW
        add(b.through * 0.2); return n > 0u;
#endif
        const Surface y = surfaceOf(S, instant, x.body, x.prim, x.bary, -b.way);
#if DULL
        if (dull) {
            const float3 at_ = pixelAndDepth(c, y.at);
            const float pixel = at_.z * length(c.across) / float(S->width), r = foot / pixel;
#if CONES
            // A pixel's cone that is broader than a pixel by now, on a thing that the view shows there.
            const float r_ = abs(cone.x) / pixel;
            if (wide <= 0.0 && r_ > 0.5 && at_.z > c.near && all(at_.xy >= 0.0) && all(at_.xy < float2(S->width, S->height))) {
                const LeanView w = L_.view[pixelOf(uint2(at_.xy))];
                if (w.body == x.body && abs(w.z - at_.z) < 0.02 * at_.z + 2.0 * abs(cone.x)) {
                    const float4 v = softly(at_.xy, r_);
                    if (v.w > 0.3) { if (strength > main) main = strength, last = pcg(seen + (r_ > 1.0 ? 9u : pcg(x.body + 9u))); add(b.through * (y.emitted * c.exposure + v.rgb / v.w)); return n > 0u; }
                }
            }
#else
            const float r_ = 0.0;
#endif
            if (r > 0.7) {
                if (strength > main) main = strength, last = pcg(seen + 9u);    // what lies behind is soft: its edges are none of the pixel's
                float4 v = 0.0;
                if (at_.z > c.near && all(at_.xy > -r) && all(at_.xy < float2(S->width, S->height) + r)) v = lerp(softly(at_.xy, sqrt(r * r * CORE * CORE + r_ * r_)), softly(at_.xy, sqrt(r * r * SKIRT * SKIRT + r_ * r_)), PART);
                add(b.through * (y.emitted * c.exposure + (v.w > 0.3 ? v.rgb / v.w : fillAt(b.way))));
                return n > 0u;
            }
        }
#endif
        add(b.through * y.emitted * c.exposure);
        if (strength > main) main = strength, last = pcg(seen + pcg(x.body + 9u));
        // A thing that mostly mirrors: the chain goes on from it. Its lamps are asked below by the closed form.
        const bool metal = y.s.gloss > 0.5;
#if DULL
        if (metal && y.s.width > kSmooth) wide = sqrt(wide * wide + 4.0 * y.s.width * y.s.width);
#endif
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
                if (WHY == 3 && sum > 0.2) return n > 0u;
                if (sum > 0.2) {
                    add(b.through * ((lamps + round) * y.s.matte + (metal ? 0.0 : round * y.s.mirrored)) / sum);   // a metal's way goes on and finds the lamps itself: what they throw there isn't counted again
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
        if (WHY != 2 && to < L_.most) { Missed o; o.at = own ? p.x * (5u + p.y) + at / 5u : at, o.through = H3(b.through), o.first = uint16_t(body), o.way = b.way, o.body = x.body, o.prim = x.prim, o.bary = x.bary; L_.missed[to] = o; }
        return n > 0u;
    }
    [mutating] void ends() { const uint k = at * 3u; L_.light[k].add(light.x), L_.light[k + 1u].add(light.y), L_.light[k + 2u].add(light.z); if (L_.shared > 0.0) { const uint j = p.x * (15u + 3u * p.y) + at / 5u * 3u; L_.light[j].add(side.x), L_.light[j + 1u].add(side.y), L_.light[j + 2u].add(side.z); } if (p.y == 0u) { L_.saw[at / 5u] = (saw + last) | 1u; } }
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
    [loop] for (uint turn = 0; turn < 80u && w.step(instant, c); ++turn) {}  // a fixed end, whatever the budget says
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
// What the neighbours followed for this pixel: each of the four kinds of ways from the nearest pixels that follow it (itself; both beside; both above; the four across).
[shader("compute")]
[numthreads(8, 8, 1)]
void csShare(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height)) || L_.saw[pixelOf(t.xy)] == 0u) return;
    float* l = (float*)L_.light + p.x * 15u;
    float3 sum[4];
    float n[4];
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) sum[k] = 0.0, n[k] = 0.0;
    [ForceUnroll] for (int y = -WIDER; y <= WIDER; ++y) [ForceUnroll] for (int x = -WIDER; x <= WIDER; ++x) {
        const int2 q = int2(t.xy) + int2(x, y);
        if (any(q < 0) || any(q >= int2(S->width, S->height))) continue;
        const uint at = pixelOf(uint2(q));
        if (L_.saw[at] == 0u) continue;
        const uint k = uint(x & 1) | uint(y & 1) << 1;
        const float3 v = float3(l[at * 3u], l[at * 3u + 1u], l[at * 3u + 2u]);
        // A lamp that one of them found alone counts for less among several.
        const float w = (WIDER == 1 ? 1.0 : float((3 - abs(x)) * (3 - abs(y)))) / (1.0 + CALM * luminance(v));
        sum[k] += v * w, n[k] += w;
    }
    float3 all_ = 0.0;
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) all_ += sum[k] / max(n[k], 1e-6);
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
    // What the places' shared ways brought is every place's.
    const uint side = p.x * 18u + at * 3u, saw = L_.saw[at], all_ = L_.shows[at], shows = all_ >> 1;
    const bool two = L_.two != 0u && (all_ & 0x13u) != 0u;
    const uint asked = two ? shows & 9u : shows;        // the places that were followed, if the pixel was on the second list
    const float3 middle = float3(l[at * 15u], l[at * 15u + 1u], l[at * 15u + 2u]);
    float3 sum = 0.0, own[4], shared = float3(l[side], l[side + 1u], l[side + 2u]) * ((two ? 2.0 : 4.0) / max(float(countbits(asked)), 1.0));
    float n = 0.0;
    bool ran = any(shared > 0.0);
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) { const uint j = (at * 5u + k + 1u) * 3u; own[k] = float3(l[j], l[j + 1u], l[j + 2u]); ran = ran || any(own[k] > 0.0); }
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) if ((asked >> k & 1u) != 0u) own[k] += shared, sum += own[k], n += 1.0;
    // A place that wasn't followed shows what the middle found, where that shows something clear.
    const float3 rest = two && (all_ & 1u) != 0u ? middle : sum / max(n, 1.0);
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) ((float4*)p.a)[at * 4u + k] = float4(!ran ? middle : (asked >> k & 1u) != 0u ? own[k] : rest, saw != 0u ? 1.0 : 0.0);
}
