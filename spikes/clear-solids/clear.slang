// Clear solids that bend light: the exact picture, and the forms that are tried against it (clear.cpp).
//
// A clear body is a closed surface. A ray keeps a short list of the bodies it is in; where several hold a place the one of the highest rank counts, and a face
// between two places of the same body is none. So bodies may overlap where they touch, and what touches has one face with the ratio of the two indices.
#include "one.slang"

static const uint kMid = 63u;                 // the slot of the structure for the shutter's middle: moment 0 meets all, by mask:
static const uint kSolid = 0x40u, kClear = 0x80u, kAll = 1u;
Hit castMid(uint mask, float3 from, float3 way, float least, float most, bool eye = false) {
    RayDesc r;
    r.Origin = from, r.Direction = way, r.TMin = least, r.TMax = most;
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(tlas[kMid], eye ? RAY_FLAG_CULL_BACK_FACING_TRIANGLES : RAY_FLAG_NONE, mask, r);
    q.Proceed();
    Hit h;
    h.body = ~0u, h.prim = 0u, h.bary = 0.0, h.t = most;
    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) h.body = q.CommittedInstanceID(), h.prim = q.CommittedPrimitiveIndex(), h.bary = q.CommittedTriangleBarycentrics(), h.t = q.CommittedRayT();
    return h;
}

// ---- which body a ray is in --------------------------------------------------------------------------------------------------------------------------------
struct Inside {
    uint3 b;
    bool holds(uint k) { return any(b == k); }
    [mutating] void add(uint k) { if (holds(k)) return; if (b.x == ~0u) b.x = k; else if (b.y == ~0u) b.y = k; else b.z = k; }
    [mutating] void drop(uint k) { if (b.x == k) b = uint3(b.yz, ~0u); else if (b.y == k) b = uint3(b.x, b.z, ~0u); else if (b.z == k) b.z = ~0u; }
};
Inside inNothing() { Inside i; i.b = uint3(~0u); return i; }
Material* materialOf(uint instant, uint body) { return S->materials + (instant / S->moments) * S->nbodies + S->bodies[body].material; }
uint ruling(Inside i, uint instant) {
    uint best = ~0u;
    float rank = -1.0;
    [ForceUnroll] for (uint k = 0; k < 3u; ++k) if (i.b[k] != ~0u) { const float r = materialOf(instant, i.b[k])->spare0; if (r > rank) rank = r, best = i.b[k]; }
    return best;
}
struct Face { float eta, n1; bool none, thin; Inside next; };  // eta: the index before it over the one behind
Face faceOf(Inside in, Surface s, uint instant) {
    Face f;
    Inside i = in;
    let m = materialOf(instant, s.body);
    f.thin = (m->flags & 1u) != 0u;
    f.next = i, f.none = false;
    if (f.thin) { f.eta = 1.0 / m->ior, f.n1 = 1.0; return f; }
    if (s.within) i.add(s.body), f.next = i, f.next.drop(s.body); else f.next.add(s.body);
    const uint a = ruling(i, instant), b = ruling(f.next, instant);
    f.none = a == b;
    f.n1 = a == ~0u ? 1.0 : materialOf(instant, a)->ior;
    f.eta = f.n1 / (b == ~0u ? 1.0 : materialOf(instant, b)->ior);
    return f;
}
float3 absorbedIn(Inside i, uint instant) { const uint k = ruling(i, instant); return k == ~0u ? float3(0.0) : materialOf(instant, k)->absorption; }
// The two ways light goes on from a face whose small slopes stand along h, and the share that goes the mirrored one.
struct Ways { float3 back, on; float share; };
Ways waysAt(Surface s, Face f, float3 h) {
    Ways w;
    const float c = saturate(dot(s.v, h));
    w.back = reflect(-s.v, h);
    if (dot(w.back, s.g) <= 0.0) w.back = normalize(w.back - s.g * (dot(w.back, s.g) - 1e-4));
    w.share = mirroredShare(c, f.eta);
    if (f.thin) { w.share = 2.0 * w.share / (1.0 + w.share), w.on = -s.v; return w; }
    w.on = normalize(h * (f.eta * c - sqrt(max(1.0 - f.eta * f.eta * (1.0 - c * c), 0.0))) - s.v * f.eta);
    if (dot(w.on, s.g) >= 0.0) w.on = normalize(w.on - s.g * (dot(w.on, s.g) + 1e-4));
    return w;
}
float3 slopeOf(Surface s, float2 u) { Surface m = s; m.s.gloss = 1.0; return normalize(directionFrom(m, 0.0, u) + s.v); }

// ---- the exact light that a surface sends to its viewer, by one path (as light.slang's pathFrom, with bodies in one another) ----------------------------------------
Parts pathOf(Surface at, Inside in, uint slot, uint instant, uint moment, uint most, inout Rng rng) {
    Parts o = {};
    const Sky sky = S->skies[instant];
    float3 firstMatte = 1.0, firstMirrored = 1.0, through = 1.0;
    [loop] for (uint b = 0;; ++b) {
        float3 way, from;
        float density = 0.0;                    // over 0: a lamp that the ray meets was asked for by a ray of its own too
        bool asked = false;
        if (at.clear > 0.0) {
            const Face f = faceOf(in, at, instant);
            if (b == 0u) firstMatte = 0.0;
            if (f.none) way = -at.v, in = f.next;
            else {
                const Ways w = waysAt(at, f, slopeOf(at, rng.two()));
                if (rng.one() < w.share) way = w.back; else way = w.on, in = f.next, through *= at.base;
            }
            from = leaving(at, way);
            if (b >= 8u) { const float stay = min(max(through.r, max(through.g, through.b)), 0.95); if (rng.one() >= stay) break; through /= stay; }
        } else {
            Answer how;
            const float3 light = fromLamps(at, slot, instant, moment, rng, how);
            if (b == 0u) o.lampMatte += light * how.matte, o.lampMirrored += light * how.mirrored;
            else { const float3 c = through * light * how.all(); o.roundMatte += firstMatte * c, o.roundMirrored += firstMirrored * c; }
            const float which = rng.one();
            way = directionFrom(at, which, rng.two());
            const Answer a = answerOf(at, way);
            if (!(a.density > 0.0)) break;
            if (b == 0u) firstMatte = a.matte / a.density, firstMirrored = a.mirrored / a.density;
            else {
                through *= a.all() / a.density;
                if (b >= 2u) { const float stay = min(max(through.r, max(through.g, through.b)), 0.95); if (rng.one() >= stay) break; through /= stay; }
            }
            const float gl = dot(way, at.g);
            if (gl <= 0.0) way = normalize(way - at.g * (gl - 1e-4));
            from = leaving(at, at.g), density = a.density, asked = true;
        }
        const Hit h = closest(S, slot, instant, moment, from, way, 0.0, 1e30, false, rng);
        [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) {
            Towards t;
            if (!meetsLamp(S->lamps[instant * S->nlamps + k], from, way, t) || t.reach > h.t) continue;
            const float3 c = t.light * (asked ? density / (density + chanceOf(k, at, instant) * t.density) : 1.0);
            if (b == 0u) o.lampMatte += firstMatte * c, o.lampMirrored += firstMirrored * c;
            else o.roundMatte += firstMatte * through * c, o.roundMirrored += firstMirrored * through * c;
        }
        if (b == 0u) o.reach = h.t;
        if (!h.any()) {
            if ((S->choices & kSkyLight) != 0u) { const float3 c = through * skyFrom(sky, way); o.roundMatte += firstMatte * c, o.roundMirrored += firstMirrored * c; }
            break;
        }
        through *= exp(-absorbedIn(in, instant) * h.t);
        if (b + 1u >= most) break;
        at = surfaceOf(S, instant, h.body, h.prim, h.bary, -way);
        const float3 e = through * at.emitted;
        o.roundMatte += firstMatte * e, o.roundMirrored += firstMirrored * e;
    }
    return o;
}

// ---- the exact picture. a: Exact, one for each of a pixel's places() x places(), added to; n paths a pixel. x: 1: only pixels that show something clear. y: 1: no lens, the shutter's middle ---------------------------
struct Exact { float4 solid, clear; float4 shown; };  // light and count of the paths whose first thing is a solid, a clear one; what is shown as it is and the count of all
[shader("compute")]
[numthreads(8, 8, 1)]
void csExact(uint3 t : SV_DispatchThreadID) {
    const uint2 px = t.xy + uint2(0u, p.z);
    if (any(px >= uint2(S->width, S->height))) return;
    if (p.x != 0u) {
        const uint n = places() * places();
        bool any_ = false;
        [loop] for (uint k = 0; k < n && !any_; ++k) any_ = ((Exact*)p.a)[pixelOf(px) * n + k].clear.w > 0.0;
        if (!any_) return;
    }
    [loop] for (uint k = 0; k < p.n; ++k) {
        Rng rng = rngOf(px, p.seed + k, p.frame);
        const uint moment = p.y != 0u ? p.moment : min(uint(rng.one() * float(S->moments)), S->moments - 1u), instant = p.frame * S->moments + moment;
        const Camera c = S->cameras[instant];
        const float2 within = rng.two();
        Exact* sum = (Exact*)p.a + sumOf(pixelOf(px), within) / 2u;
        const Eye e = eyeOf(c, float2(px) + within, p.y != 0u ? float2(0.0) : rng.two());
        const float size = length(e.way);
        const uint slot = p.y != 0u ? kMid : p.slot, mask = p.y != 0u ? 0u : moment;
        const Hit h = closest(S, slot, instant, mask, e.from, e.way / size, c.near * size, 1e30, true, rng);
        sum.shown.w += 1.0;
        if (!h.any()) { sum.shown.rgb += S->skies[instant].background.rgb; continue; }
        const Surface at = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size);
        if (at.unlit) { sum.shown.rgb += at.base; continue; }
        const Parts q = pathOf(at, inNothing(), slot, instant, mask, S->bounces, rng);
        float3 whole = (at.emitted + q.lampMatte + q.lampMirrored + q.roundMatte + q.roundMirrored) * c.exposure;
        if (!all(whole < 1e9)) whole = 0.0;
        if (at.clear > 0.0) sum.clear += float4(whole, 1.0); else sum.solid += float4(whole, 1.0);
    }
}
// The same, developed: b: float3 a pixel, encoded; c: 0, or float4 a pixel and place out of the form, 1, 4 or 16 (x) to a pixel, which take the clear things' place; d: float a pixel: their share
[shader("compute")]
[numthreads(8, 8, 1)]
void csDevelop(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), n = places();
    float3 o = 0.0;
    float clear_ = 0.0;
    [loop] for (uint k = 0; k < n * n; ++k) {
        const Exact s = ((Exact*)p.a)[i * n * n + k];
        if (s.shown.w <= 0.0) continue;
        float3 light = s.solid.rgb + s.clear.rgb;
        if (p.c != nullptr && s.clear.w > 0.0) {
            const uint2 q = uint2(k % n, k / n);
            const uint own = p.x == 16u ? k : p.x == 1u ? 0u : q.x / 2u + 2u * (q.y / 2u);
            const float4 f = ((float4*)p.c)[i * p.x + own];
            light = s.solid.rgb + f.rgb * s.clear.w;
        }
        const float w = s.solid.w + s.clear.w;
        o += (s.shown.rgb + w * agxFilm(light / max(w, 1.0))) / s.shown.w;
        clear_ += s.clear.w / s.shown.w;
    }
    ((float3*)p.b)[i] = encoded(o / float(n * n));
    if (p.d != nullptr) ((float*)p.d)[i] = clear_ / float(n * n);
}

// ---- the one view without the clear things: what the engine has when it comes to them. a: Settled, added to; n paths a pixel -----------------------------------------
struct Settled { float3 matte; float n; float3 mirrored; float z; uint body, normal; };  // its light, exposed, the surface's own colour in it; what the pixel's middle sees
[shader("compute")]
[numthreads(8, 8, 1)]
void csSettle(uint3 t : SV_DispatchThreadID) {
    const uint2 px = t.xy + uint2(0u, p.z);
    if (any(px >= uint2(S->width, S->height))) return;
    const uint instant = p.frame * S->moments + p.moment;
    const Camera c = S->cameras[instant];
    Settled* o = (Settled*)p.a + pixelOf(px);
    const Eye mid = eyeOf(c, float2(px) + 0.5, float2(0.0));
    const float mids = length(mid.way);
    const Hit m = castMid(kSolid, mid.from, mid.way / mids, c.near * mids, 1e30, true);
    o.body = m.body, o.z = m.any() ? m.t / mids : 1e30;
    if (!m.any()) return;
    const Surface middle = surfaceOf(S, instant, m.body, m.prim, m.bary, -mid.way / mids);
    o.normal = toOctahedral(middle.n);
    [loop] for (uint k = 0; k < p.n; ++k) {
        Rng rng = rngOf(px, p.seed + k, p.frame ^ 0x77u);
        const Eye e = eyeOf(c, float2(px) + rng.two(), float2(0.0));
        const float size = length(e.way);
        Surface at = middle;
        const Hit h = castMid(kSolid, e.from, e.way / size, c.near * size, 1e30, true);
        if (h.body == m.body) { const Surface s = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size); if (dot(s.n, middle.n) > 0.7) at = s; }
        const Parts q = pathOf(at, inNothing(), kMid, instant, 0u, S->bounces, rng);
        const float3 a = (at.emitted + q.lampMatte + q.roundMatte) * c.exposure, b = (q.lampMirrored + q.roundMirrored) * c.exposure;
        if (all(a + b < 1e9)) o.matte += a, o.mirrored += b, o.n += 1.0;
    }
}

// ---- the form ---------------------------------------------------------------------------------------------------------------------------------------------------
struct Form {
    Settled* view;
    Atomic<float>* counts;  // see kSky and below
    uint faces;             // so many rays are followed for a place, all its branches together
    uint splits;            // at so many faces both ways are followed, the first counted
    uint weaker;            // what becomes of the way that isn't followed: 0 lost, 1 the stronger one stands for it, 2 the same but the lamps on it are asked for without a ray, 3 lost but for them, 4 the mean light of the picture
    uint ends;              // 1: the light where a ray ends is the view's where that shows the place; else, and with 0, by `p.n` paths
    uint places;            // of a pixel: 1, 4 or 16
    uint lobes;             // rays for a rough face, a place
    float least;            // a way that brings less than this share isn't followed
    float slack;            // how far off in depth the view may be, as a share
    uint cut;               // what stands for the ways left over at the end: 0 nothing, 1 the sky's mean, 2 the picture's
    float3 around;          // the mean light of the picture
};
#define F_ (*(Form*)p.h)
static const uint kSky = 0u, kLampsMet = 1u, kSeen = 2u, kOff = 3u, kHidden = 4u, kCut = 5u, kLeft = 6u, kRays = 7u, kPlaces = 8u, kAway_ = 9u, kEnds = 10u, kTurned = 11u;
void count(uint which, float by) { if (p.x != 0u) F_.counts[which].add(by); }
bool viewAt(Surface s, uint instant, out float3 light, out uint why) {
    const Camera c = S->cameras[instant];
    const float3 q = pixelAndDepth(c, s.at);
    light = 0.0, why = kOff;
    if (q.z <= c.near || any(q.xy < 0.0) || any(q.xy >= float2(S->width, S->height))) return false;
    if (dot(s.g, c.origin - s.at) <= 0.0) { why = kTurned; return false; }
    const float2 at = q.xy - 0.5, f = frac(at);
    const int2 low = int2(floor(at));
    float sum = 0.0;
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) {
        const int2 x = clamp(low + int2(int(k & 1u), int(k >> 1)), int2(0), int2(S->width, S->height) - 1);
        const Settled v = F_.view[pixelOf(uint2(x))];
        if (v.body != s.body || abs(v.z - q.z) > F_.slack * q.z || dot(octahedral(v.normal), s.n) < 0.6) continue;
        const float w = ((k & 1u) != 0u ? f.x : 1.0 - f.x) * ((k >> 1) != 0u ? f.y : 1.0 - f.y) + 1e-4;
        light += w * (v.matte + v.mirrored) / max(v.n, 1.0), sum += w;
    }
    why = kHidden;
    if (sum < 0.2) return false;
    light /= sum, why = kSeen;
    return true;
}
struct Branch { float3 from, way, through; Inside in; };
static const uint kBranches = 12u;
struct Chain {
    Branch q[kBranches];
    uint n, splits;
    float3 light;
    float exposure;
    uint instant;
    float3 lampsOn(float3 from, float3 way, float far) {
        float3 l = 0.0;
        [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) { Towards t; if (meetsLamp(S->lamps[instant * S->nlamps + k], from, way, t) && t.reach <= far) l += t.light; }
        return l * exposure;
    }
    [mutating] void push(float3 from, float3 way, float3 through, Inside in) {
        if (n < kBranches) { q[n].from = from, q[n].way = way, q[n].through = through, q[n].in = in, ++n; return; }
        count(kLeft, luminance(through));
    }
    [mutating] void met(Surface s, Inside in, float3 through, float2 u, bool first) {
        const Face f = faceOf(in, s, instant);
        if (f.none) { push(leaving(s, -s.v), -s.v, through, f.next); return; }
        const Ways w = waysAt(s, f, s.s.width > 0.01 ? slopeOf(s, u) : s.n);
        const bool mirror = w.share >= 0.5;
        const float weak = mirror ? 1.0 - w.share : w.share;
        const float3 strong = through * (mirror ? float3(w.share) : (1.0 - w.share) * s.base), lesser = through * (mirror ? (1.0 - w.share) * s.base : float3(w.share));
        const float3 a = mirror ? w.back : w.on, b = mirror ? w.on : w.back;
        const Inside ia = mirror ? in : f.next, ib = mirror ? f.next : in;
        if (weak <= 0.0) { push(leaving(s, a), a, strong, ia); return; }
        if ((first || splits > 0u) && luminance(lesser) > F_.least) {
            if (!first) --splits;
            push(leaving(s, a), a, strong, ia), push(leaving(s, b), b, lesser, ib);
            return;
        }
        count(kCut, luminance(lesser));
        push(leaving(s, a), a, (F_.weaker == 1u || F_.weaker == 2u) ? through * (mirror ? float3(1.0) : s.base) : strong, ia);
        if (F_.weaker == 4u) light += lesser * F_.around;
        else if (F_.weaker >= 2u && all(ib.b == ~0u)) light += lesser * lampsOn(leaving(s, b), b, 1e30);
    }
};
// a: float4 a place out, added to; h: Form; n: paths where a ray ends; x: 1: also count; z: the first row
[shader("compute")]
[numthreads(8, 8, 1)]
void csForm(uint3 t : SV_DispatchThreadID) {
    const uint2 px = t.xy + uint2(0u, p.z);
    if (any(px >= uint2(S->width, S->height))) return;
    const uint instant = p.frame * S->moments + p.moment;
    const Camera c = S->cameras[instant];
    const float mean = luminance(S->skies[instant].horizon.rgb);
    [loop] for (uint k = 0; k < F_.places; ++k) {
        float4* o = (float4*)p.a + pixelOf(px) * F_.places + k;
        // The place is one of the raster's; where the clear thing covers only another part of this quarter, that.
        Hit h;
        Eye e;
        float size = 1.0;
        Surface s;
        bool found_ = false;
        [loop] for (uint j = 0; j < (F_.places == 16u ? 1u : 5u) && !found_; ++j) {
            const float2 grid = F_.places == 1u ? (j == 0u ? float2(0.5) : (float2((j - 1u) & 1u, (j - 1u) >> 1) + 0.5) / 2.0) : F_.places == 16u ? (float2(k % 4u, k / 4u) + 0.5) / 4.0
                              : j == 0u ? float2[4](float2(0.375, 0.125), float2(0.875, 0.375), float2(0.125, 0.625), float2(0.625, 0.875))[k]
                                        : (float2(k & 1u, k >> 1) + (float2((j - 1u) & 1u, (j - 1u) >> 1) + 0.5) / 2.0) / 2.0;
            e = eyeOf(c, float2(px) + grid, float2(0.0)), size = length(e.way);
            h = castMid(kAll, e.from, e.way / size, c.near * size, 1e30, true);
            if (!h.any()) continue;
            s = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size);
            found_ = s.clear > 0.0;
        }
        if (!found_) continue;
        Rng rng = rngOf(px, p.seed + k, p.frame ^ 0x51u);
        count(kPlaces, 1.0);
        const uint lobes = s.s.width > 0.01 ? F_.lobes : 1u;
        float3 all_ = 0.0;
        [loop] for (uint r = 0; r < lobes; ++r) {
            Chain a;
            a.n = 0u, a.splits = F_.splits, a.light = 0.0, a.exposure = c.exposure, a.instant = instant;
            a.met(s, inNothing(), 1.0, evenly(alongZ(px) * F_.places * F_.lobes + k * F_.lobes + r, 0x33u), true);
            [loop] for (uint j = 0; a.n > 0u; ++j) {
                uint best = 0u;
                [loop] for (uint m = 1; m < a.n; ++m) if (luminance(a.q[m].through) > luminance(a.q[best].through)) best = m;
                Branch b = a.q[best];
                a.q[best] = a.q[a.n - 1u], --a.n;
                if (j >= F_.faces) { count(kLeft, luminance(b.through)); if (F_.cut == 1u) a.light += b.through * mean * c.exposure; else if (F_.cut == 2u) a.light += b.through * F_.around; continue; }
                const Hit x = castMid(kAll, b.from, b.way, 0.0, 1e30);
                count(kRays, 1.0);
                b.through *= x.any() ? exp(-absorbedIn(b.in, instant) * x.t) : float3(1.0);
                const float3 lamps = a.lampsOn(b.from, b.way, x.t);
                a.light += b.through * lamps;
                if (any(lamps > 0.0)) count(kLampsMet, luminance(b.through * lamps));
                if (!x.any()) { a.light += b.through * skyFrom(S->skies[instant], b.way) * c.exposure; count(kSky, luminance(b.through)); continue; }
                const Surface y = surfaceOf(S, instant, x.body, x.prim, x.bary, -b.way);
                a.light += b.through * y.emitted * c.exposure;
                if (y.clear > 0.0) { a.met(y, b.in, b.through, rng.two(), false); continue; }
                float3 l;
                uint why;
                const bool shown = viewAt(y, instant, l, why);
                count(why, luminance(b.through)), count(kEnds, 1.0);
                if (!shown || F_.ends == 0u) {
                    l = 0.0;
                    [loop] for (uint m = 0; m < p.n; ++m) { const Parts w = pathOf(y, b.in, kMid, instant, 0u, S->bounces, rng); const float3 g = (w.lampMatte + w.lampMirrored + w.roundMatte + w.roundMirrored) * c.exposure; if (all(g < 1e9)) l += g; }
                    l /= float(p.n);
                } else l -= y.emitted * c.exposure;
                a.light += b.through * l;
            }
            all_ += a.light;
        }
        *o += float4(all_ / float(lobes), 1.0);
    }
}
// a: float4: sums to means. x of them
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwn(uint3 t : SV_DispatchThreadID) {
    const uint i = t.x + t.y * 4096u * 64u;
    if (i >= p.x) return;
    float4* o = (float4*)p.a + i;
    *o = float4((*o).rgb / max((*o).w, 1.0), min((*o).w, 1.0));
}
