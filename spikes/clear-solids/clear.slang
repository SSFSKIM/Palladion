// Clear solids that bend light: the exact picture, and the forms that are tried against it (clear.cpp).
//
// A clear body is a closed surface. A ray keeps a short list of the bodies it is in; where several hold a place the one of the highest rank counts, and a face
// between two places of the same body is none. So bodies may overlap where they touch, and what touches has one face with the ratio of the two indices.
#include "one.slang"

static const uint kMid = 63u;                 // the slot of the structure for the shutter's middle: moment 0 meets all, by mask:
static const uint kSolid = 0x40u, kClear = 0x80u, kAll = 1u;
static const uint kInner = 62u;               // the clear bodies and what stands in them, alone
Hit castMid(uint mask, float3 from, float3 way, float least, float most, bool eye = false, uint slot = kMid) {
    RayDesc r;
    r.Origin = from, r.Direction = way, r.TMin = least, r.TMax = most;
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(tlas[NonUniformResourceIndex(slot)], eye ? RAY_FLAG_CULL_BACK_FACING_TRIANGLES : RAY_FLAG_NONE, mask, r);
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
// A polished clear face is smooth: the least width that a lobe has (0.002) is for lamps on opaque things, and would blur what one sees through four faces by a pixel or two.
static const float kSmooth = 0.00201;
float3 slopeOf(Surface s, float2 u) { if (s.s.width <= kSmooth) return s.n; Surface m = s; m.s.gloss = 1.0; return normalize(directionFrom(m, 0.0, u) + s.v); }

// Which bodies hold a place: those whose faces a straight way out of it leaves without having entered.
Inside holding(float3 at, float3 way, float far, uint instant) {
    Inside o = inNothing(), entered = inNothing();
    float t = 0.0;
    [loop] for (uint k = 0; k < 24u; ++k) {
        const Hit h = castMid(kClear, at, way, t, far);
        if (!h.any()) break;
        t = h.t * 1.000001 + 1e-6;
        if ((materialOf(instant, h.body)->flags & 1u) != 0u) continue;
        const Surface s = surfaceOf(S, instant, h.body, h.prim, h.bary, -way);
        if (!s.within) entered.add(h.body); else if (entered.holds(h.body)) entered.drop(h.body); else o.add(h.body);
    }
    return o;
}

// How much of a light comes straight on through the clear bodies on its way, unbent, by the faces' shares and what the bodies absorb; nothing through a solid. The cheapest form of their shadow.
float3 straightThrough(float3 from, float3 way, float reach, uint instant) {
    if (castMid(kSolid, from, way, 0.0, reach).any()) return 0.0;
    float3 left = 1.0;
    float t = 0.0, before = 0.0;
    Inside in = inNothing();
    [loop] for (uint k = 0; k < 12u; ++k) {
        const Hit h = castMid(kClear, from, way, t, reach);
        if (!h.any()) break;
        const Surface s = surfaceOf(S, instant, h.body, h.prim, h.bary, -way);
        if (s.within && (materialOf(instant, h.body)->flags & 1u) == 0u) in.add(h.body);
        left *= exp(-absorbedIn(in, instant) * (h.t - before));
        const Face f = faceOf(in, s, instant);
        if (!f.none) { const float a = mirroredShare(dot(s.g, s.v), min(f.eta, 1.0 / f.eta)); left *= f.thin ? (1.0 - a) / (1.0 + a) : 1.0 - a; }
        in = f.next, before = h.t, t = h.t * 1.000001 + 1e-6;
    }
    return left;
}
float3 lampThrough(Lamp l, Surface at, float2 u, uint instant) {
    const Towards t = towardsLamp(l, at.at, u);
    if (dot(t.way, at.n) <= 0.0) return 0.0;
    const float gl = dot(t.way, at.g);
    return straightThrough(leaving(at, at.g), gl > 0.0 ? t.way : normalize(t.way - at.g * (gl - 1e-4)), t.reach * 0.9999, instant);
}

#ifndef CAUST  // 0: without the light that lamps send through clear things onto what is matte (thrown.slang lays it there)
#define CAUST 1
#endif
// ---- the exact light that a surface sends to its viewer, by one path (as light.slang's pathFrom, with bodies in one another) ----------------------------------------
Parts pathOf(Surface at, Inside in, uint slot, uint instant, uint moment, uint most, inout Rng rng) {
    Parts o = {};
    const Sky sky = S->skies[instant];
    float3 firstMatte = 1.0, firstMirrored = 1.0, through = 1.0;
    bool caused = false;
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
            way = directionFrom(at, which, rng.two()), caused = which >= at.s.gloss;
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
            if (!meetsLamp(S->lamps[instant * S->nlamps + k], from, way, t) || t.reach > h.t || (CAUST == 0 && caused && !asked)) continue;
            const float3 c = t.light * (asked ? density / (density + chanceOf(k, at, instant) * t.density) : 1.0);
            if (b == 0u) o.lampMatte += firstMatte * c, o.lampMirrored += firstMirrored * c;
            else o.roundMatte += firstMatte * through * c, o.roundMirrored += firstMirrored * through * c;
        }
        if (b == 0u) o.reach = h.t;
        if (!h.any()) {
            if ((S->choices & kSkyLight) != 0u) { const float3 c = through * skyFrom(sky, way); o.roundMatte += firstMatte * c, o.roundMirrored += firstMirrored * c; }
            break;
        }
        at = surfaceOf(S, instant, h.body, h.prim, h.bary, -way);
        if (at.clear > 0.0 && at.within && (materialOf(instant, h.body)->flags & 1u) == 0u) in.add(h.body);  // it was in it all along
        through *= exp(-absorbedIn(in, instant) * h.t);
        if (b + 1u >= most) break;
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
struct Settled { float3 lamps; float n; float3 mirrored; float z; uint body, normal; float3 round, colour, share; };  // exposed sums: what the lamps bring to its matte part and what comes from all round, the thing's own colour out; what it mirrors, the colour in; what the pixel's middle sees; how much of the lamps' light arrives there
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
    o.normal = toOctahedral(middle.n), o.colour = middle.s.matte;
    const Inside in = holding(leaving(middle, middle.g), -mid.way / mids, m.t, instant);
    [loop] for (uint k = 0; k < p.n; ++k) {
        Rng rng = rngOf(px, p.seed + k, p.frame ^ 0x77u);
        const Eye e = eyeOf(c, float2(px) + rng.two(), float2(0.0));
        const float size = length(e.way);
        Surface at = middle;
        const Hit h = castMid(kSolid, e.from, e.way / size, c.near * size, 1e30, true);
        if (h.body == m.body) { const Surface s = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size); if (dot(s.n, middle.n) > 0.7) at = s; }
        const Parts q = pathOf(at, in, kMid, instant, 0u, S->bounces, rng);
        const float3 l = without(q.lampMatte, at.s.matte) * c.exposure, m_ = without(q.roundMatte, at.s.matte) * c.exposure, b = (q.lampMirrored + q.roundMirrored) * c.exposure;
        if (all(l + m_ + b < 1e9)) o.lamps += l, o.round += m_, o.mirrored += b, o.n += 1.0;
    }
    Gives g;
    Surface white = middle;
    white.s.matte = 1.0;
    lampsGive(white, 1.0, instant, g);
    float all_ = 0.0;
    float3 some = 0.0;
    [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) {
        all_ += luminance(g.matte[k]);
        [loop] for (uint j = 0; j < 32u; ++j) some += luminance(g.matte[k]) / 32.0 * lampThrough(S->lamps[instant * S->nlamps + k], middle, evenly(j, pcg(pixelOf(px) + k)), instant);
    }
    o.share = all_ > 0.0 ? some / all_ : 0.0;
}

// ---- how a small change at the eye goes on through the faces (Igehy 1999) -----------------------------------------------------------------------------------------
// Four of them: a pixel to the right and down; a unit of the lens to the right and down, the pixel's place on the first face held.
#ifndef DIFFS
#define DIFFS 4
#endif
struct Change { float3 p, d; };              // of the place, of the way
struct Bend { float3 e1, e2, g, n1, n2; float a; };  // a triangle's edges, their product, how its normal changes along them
Bend bendAt(uint instant, uint body, uint prim, bool within) {
    const Shape sh = S->shapes[S->wears[instant * S->nbodies + body]];
    const Pose m = S->poses[instant * S->nbodies + body];
    uint* i = S->indices + sh.firstIndex + 3u * prim;
    float3 at[3], n[3];
    [ForceUnroll] for (uint k = 0; k < 3u; ++k) { const Vertex v = S->vertices[sh.firstVertex + i[k]]; at[k] = placed(m, v.p), n[k] = normalize(turned(m, octahedral(v.normal))) * (within ? -1.0 : 1.0); }
    Bend b;
    b.e1 = at[1] - at[0], b.e2 = at[2] - at[0], b.g = cross(b.e1, b.e2), b.n1 = n[1] - n[0], b.n2 = n[2] - n[0], b.a = max(dot(b.g, b.g), 1e-30);
    return b;
}
float3 turnOf(Bend b, float3 n, float3 along) {
    const float3 d = (b.n1 * dot(cross(along, b.e2), b.g) + b.n2 * dot(cross(b.e1, along), b.g)) / b.a;
    return d - n * dot(d, n);
}
Change arrived(Change c, float3 way, float t, float3 g) { c.p += t * c.d, c.p -= way * (dot(c.p, g) / min(dot(way, g), -1e-4)); return c; }
Change mirroredOff(Change c, float3 way, float3 n, float3 dn) { const float dv = dot(way, n), ddv = dot(c.d, n) + dot(way, dn); c.d -= 2.0 * (dv * dn + ddv * n); return c; }
Change bentThrough(Change c, float3 way, float3 on, float3 n, float3 dn, float eta) {
    const float dv = dot(way, n), ddv = dot(c.d, n) + dot(way, dn), out_ = min(dot(on, n), -1e-3), mu = eta * dv - out_;
    c.d = eta * c.d - mu * dn - (eta - eta * eta * dv / out_) * ddv * n;
    return c;
}

// ---- the scene's own fill about a clear body: what comes to its surface from outside, a + b . d for each colour, whatever the camera sees ---------------------------------
// a: float4[4] out: what a ray brings for the least squares, by thread; x: the body
struct Came { float3 way, light; };
[shader("compute")]
[numthreads(64, 1, 1)]
void csFill(uint3 t : SV_DispatchThreadID) {
    const uint instant = p.frame * S->moments + p.moment;
    Rng rng = rngOf(uint2(t.x, p.x), p.seed, 0x91u);
    const Shape sh = S->shapes[S->wears[instant * S->nbodies + p.x]];
    const float2 u = rng.two();
    const Surface q = surfaceOf(S, instant, p.x, min(uint(rng.one() * float(sh.triangles)), sh.triangles - 1u), u.x + u.y > 1.0 ? 1.0 - u : u, float3(0.0, 0.0, 1.0));
    const float3 g = q.within ? -q.g : q.g;
    const float z = rng.one(), a = 2.0 * kPi * rng.one();
    const float3 way = basisOf(g).outOf(float3(sqrt(1.0 - z * z) * float2(cos(a), sin(a)), z));
    const Hit h = castMid(kSolid, q.at + g * offsetSlack(q.at).x * 2.0, way, 0.0, 1e30);
    Came o;
    o.way = way, o.light = skyFrom(S->skies[instant], way);
    if (h.any()) {
        const Surface y = surfaceOf(S, instant, h.body, h.prim, h.bary, -way);
        o.light = 0.0;
        [loop] for (uint k = 0; k < 16u; ++k) { const Parts w = pathOf(y, inNothing(), kMid, instant, 0u, S->bounces, rng); const float3 l = y.emitted + w.lampMatte + w.lampMirrored + w.roundMatte + w.roundMirrored; if (all(l < 1e9)) o.light += l / 16.0; }
    }
    o.light *= S->cameras[instant].exposure;
    ((Came*)p.a)[t.x] = o;
}

// ---- the form ---------------------------------------------------------------------------------------------------------------------------------------------------
struct Form {
    uint4* lobes;           // first, as in One: the engine's table of lobes
    float4* one;            // 0, or the light by one place a pixel, and what the pixel saw on the way: where its neighbours saw the same it stands for all places
    Settled* view;
    Atomic<float>* counts;  // see kSky and below
    uint faces;             // so many rays are followed for a place, all its branches together
    uint splits;            // at so many faces both ways are followed, the first counted
    uint weaker;            // what becomes of the way that isn't followed: 0 lost, 1 the stronger one stands for it, 2 the same but the lamps on it are asked for without a ray, 3 lost but for them, 4 the mean light of the picture
    uint ends;              // 1: the light where a ray ends is the view's where that shows the place; 2: but of a thing that mostly mirrors; 3: the view's light on the matte part alone, the lamps in what it mirrors by the closed form and a ray, and an even light; 4: the same without the ray, by how much of all lamps' light the view says arrives; else, and with 0, by `p.n` paths
    uint places;            // of a pixel: 1, 4 or 16
    uint dull;              // rays for a rough face, a place
    uint taps;              // of the view, over what a place sees of it: 1 for its middle alone
    uint pad;
    float least;            // a way that brings less than this share isn't followed
    float slack;            // how far off in depth the view may be, as a share
    uint cut;               // what stands for the ways left over at the end: 0 nothing, 1 the sky's mean, 2 the picture's, 4 the scene's own fill in the way's direction, 3 what lies straight on, through all faces, from the strongest of them
    float3 around;          // the mean light of the picture
    float3* fills;          // by body: a, and b's three columns
};
#define F_ (*(Form*)p.h)
static const uint kSky = 0u, kLampsMet = 1u, kSeen = 2u, kOff = 3u, kHidden = 4u, kCut = 5u, kLeft = 6u, kRays = 7u, kPlaces = 8u, kAway_ = 9u, kEnds = 10u, kTurned = 11u, kShadows = 12u;
void count(uint which, float by) { if (p.x != 0u) F_.counts[which].add(by); }
struct Seen { float3 lamps, round, mirrored, share; };
bool viewAt(Surface s, uint instant, float3 moved, out Seen o, out uint why) {
    const Camera c = S->cameras[instant];
    const float3 q = pixelAndDepth(c, s.at + moved);
    o.lamps = o.round = o.mirrored = 0.0, o.share = 0.0, why = kOff;
    if (q.z <= c.near || any(q.xy < 0.0) || any(q.xy >= float2(S->width, S->height))) return false;
    if (dot(s.g, c.origin - s.at - moved) <= 0.0) { why = kTurned; return false; }
    const float2 at = q.xy - 0.5, f = frac(at);
    const int2 low = int2(floor(at));
    float sum = 0.0;
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) {
        const int2 x = clamp(low + int2(int(k & 1u), int(k >> 1)), int2(0), int2(S->width, S->height) - 1);
        const Settled v = F_.view[pixelOf(uint2(x))];
        if (v.body != s.body || abs(v.z - q.z) > F_.slack * q.z || dot(octahedral(v.normal), s.n) < 0.6) continue;
        const float w = (((k & 1u) != 0u ? f.x : 1.0 - f.x) * ((k >> 1) != 0u ? f.y : 1.0 - f.y) + 1e-4), by = w / max(v.n, 1.0);
        o.lamps += v.lamps * by, o.round += v.round * by, o.share += v.share * w, sum += w;
        if (F_.ends < 3u) {
            // What the thing mirrors of a light from all sides changes with where one looks from.
            const float3 way = normalize(c.origin - whereOf(c, float2(x) + 0.5, v.z));
            const Material m = *materialOf(instant, s.body);
            o.mirrored += v.mirrored * by * min(s.s.mirrored / max(scatteringOf(s.base, m.metal, m.rough, m.ior, max(dot(octahedral(v.normal), way), 1e-4)).mirrored, 1e-4), 2.0);
        }
    }
    why = kHidden;
    if (sum < 0.2) return false;
    o.lamps /= sum, o.round /= sum, o.mirrored /= sum, o.share /= sum, why = kSeen;
    return true;
}
// The same over all that the place sees of it: taps evenly over the slanted square that a place's own square becomes there.
bool viewOver(Surface s, uint instant, float3 dx, float3 dy, uint taps, uint salt, out Seen o, out uint why) {
    const Camera c = S->cameras[instant];
    uint how;
    if (taps <= 1u) return viewAt(s, instant, 0.0, o, why);
    const float2 q = pixelAndDepth(c, s.at).xy;
    const float wide = max(length(pixelAndDepth(c, s.at + dx).xy - q), length(pixelAndDepth(c, s.at + dy).xy - q));
    if (!(wide > 1.0) || wide > 1e4) return viewAt(s, instant, 0.0, o, why);
    Seen sum = {}, l;
    float n = 0.0;
    why = kSeen;
    [loop] for (uint k = 0; k < taps; ++k) {
        const float2 u = evenly(k, salt) - 0.5;
        if (viewAt(s, instant, dx * u.x + dy * u.y, l, how)) sum.lamps += l.lamps, sum.round += l.round, sum.mirrored += l.mirrored, sum.share += l.share, n += 1.0;
    }
    n = max(n, 1e-6);
    o.lamps = sum.lamps / n, o.round = sum.round / n, o.mirrored = sum.mirrored / n, o.share = sum.share / n;
    if (n * 2.0 >= float(taps)) return true;
    return viewAt(s, instant, 0.0, o, why);
}
float3 fillFrom(uint body, float3 way) { float3* f = F_.fills + 4u * body; return max(f[0] + f[1] * way.x + f[2] * way.y + f[3] * way.z, 0.0); }
struct Branch { float3 from, way, through; Inside in; uint seen; Change c[DIFFS]; };
static const uint kBranches = 12u;
struct Chain {
    Branch q[kBranches];
    uint n, splits;
    float3 light;
    float exposure;
    uint instant, body;     // the body whose first face the eye meets
    float3 restFrom(float3 way) { return F_.cut == 4u ? fillFrom(body, way) : F_.around; }
    uint seen, saw;         // which faces a way comes over; which ends the strongest way and the lamps' ways had, as one number
    float3 lampsOn(float3 from, float3 way, float far) {
        float3 l = 0.0;
        [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) { Towards t; if (meetsLamp(S->lamps[instant * S->nlamps + k], from, way, t) && t.reach <= far) l += t.light; }
        return l * exposure;
    }
    [mutating] void push(float3 from, float3 way, float3 through, Inside in, Change c[DIFFS]) {
        if (n < kBranches) { q[n].from = from, q[n].way = way, q[n].through = through, q[n].in = in, q[n].seen = seen, q[n].c = c, ++n; return; }
        count(kLeft, luminance(through));
    }
    [mutating] void met(Surface s, uint prim, Inside in, float3 through, float2 u, bool first, Change c[DIFFS]) {
        const Face f = faceOf(in, s, instant);
        if (f.none) { push(leaving(s, -s.v), -s.v, through, f.next, c); return; }
        const float3 h = s.s.width > kSmooth ? slopeOf(s, u) : s.n;
        const Ways w = waysAt(s, f, h);
        const Bend bend = bendAt(instant, s.body, prim, s.within);
        Change cb[DIFFS], co[DIFFS];
        [ForceUnroll] for (uint k = 0; k < DIFFS; ++k) { const float3 dn = turnOf(bend, s.n, c[k].p); cb[k] = mirroredOff(c[k], -s.v, h, dn), co[k] = f.thin ? c[k] : bentThrough(c[k], -s.v, w.on, h, dn, f.eta); }
        const bool mirror = w.share >= 0.5;
        const uint before = pcg(seen + pcg(s.body * 2u + uint(s.within) + (dot(bend.n1, bend.n1) + dot(bend.n2, bend.n2) < 1e-8 ? pcg(toOctahedral(s.g) & 0xfff8fff8u) : 0u)));
        seen = pcg(before + uint(mirror));
        const float weak = mirror ? 1.0 - w.share : w.share;
        const float3 strong = through * (mirror ? float3(w.share) : (1.0 - w.share) * s.base), lesser = through * (mirror ? (1.0 - w.share) * s.base : float3(w.share));
        const float3 a = mirror ? w.back : w.on, b = mirror ? w.on : w.back;
        const Inside ia = mirror ? in : f.next, ib = mirror ? f.next : in;
        Change ca[DIFFS], cc[DIFFS];
        [ForceUnroll] for (uint k = 0; k < DIFFS; ++k) { if (mirror) ca[k] = cb[k], cc[k] = co[k]; else ca[k] = co[k], cc[k] = cb[k]; }
        if (weak <= 0.0) { push(leaving(s, a), a, strong, ia, ca); return; }
        if (first || (splits > 0u && luminance(lesser) > F_.least)) {
            if (!first) --splits;
            push(leaving(s, a), a, strong, ia, ca);
            seen = pcg(before + uint(!mirror)), push(leaving(s, b), b, lesser, ib, cc);
            return;
        }
        count(kCut, luminance(lesser));
        push(leaving(s, a), a, (F_.weaker == 1u || F_.weaker == 2u) ? through * (mirror ? float3(1.0) : s.base) : strong, ia, ca);
        if (F_.weaker == 4u) { light += lesser * restFrom(b); if (all(ib.b == ~0u)) light += lesser * lampsOn(leaving(s, b), b, 1e30); }
        else if (F_.weaker >= 2u && all(ib.b == ~0u)) light += lesser * lampsOn(leaving(s, b), b, 1e30);
    }
};
// The light from the solid that a ray met: the view's where that shows it, else by n paths.
float3 endLight(Surface y, Branch b, uint instant, uint n, uint salt, inout Rng rng) {
    const float exposure = S->cameras[instant].exposure;
    float3 l;
    uint why;
    Seen v;
    const bool shown = viewOver(y, instant, b.c[0].p, b.c[1].p, F_.taps, salt, v, why) && !(F_.ends >= 2u && y.s.gloss > 0.5);
    count(why, luminance(b.through)), count(kEnds, 1.0);
    if (shown && F_.ends >= 3u) {
        // What it mirrors: each lamp by the closed form where a ray to its point nearest the lobe arrives; all else is the even light that comes to the place.
        l = y.emitted * exposure + (v.lamps + v.round) * y.s.matte + v.round * y.s.mirrored;
        Gives g;
        lampsGive(y, y.s.width, instant, g);
        const float3 way = reflect(-y.v, y.n);
        [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) if (F_.ends == 4u) l += g.mirrored[k] * exposure * v.share; else if (luminance(g.mirrored[k]) > 1e-3 * g.whole) { count(kShadows, 1.0); const Lamp a = S->lamps[instant * S->nlamps + k]; l += g.mirrored[k] * exposure * seesLamp(a, y, nearestOf(a, y.at, way), kMid, instant, 0u); }
        return l;
    }
    if (shown && F_.ends != 0u) return y.emitted * exposure + (v.lamps + v.round) * y.s.matte + v.mirrored;
    l = 0.0;
    [loop] for (uint m = 0; m < n; ++m) { const Parts w = pathOf(y, b.in, kMid, instant, 0u, S->bounces, rng); const float3 g = (w.lampMatte + w.lampMirrored + w.roundMatte + w.roundMirrored) * exposure; if (all(g < 1e9)) l += g; }
    return l / float(n) + y.emitted * exposure;
}
// All branches of a chain, the strongest first, by at most F_.faces rays. The strongest that ends is told: where, on what, and how that place moves.
struct Ended { float weight; float3 at; uint body; Change c[DIFFS]; };
Ended follow(inout Chain a, uint n, uint salt, inout Rng rng) {
    Ended e;
    e.weight = 0.0, e.at = 0.0, e.body = ~0u;
    [ForceUnroll] for (uint d = 0; d < DIFFS; ++d) e.c[d].p = 0.0, e.c[d].d = 0.0;
    const uint instant = a.instant;
    float3 rest = 0.0;
    uint main = 0u;
    bool asked = false;
    [loop] for (uint j = 0; a.n > 0u; ++j) {
        uint best = 0u;
        [loop] for (uint m = 1; m < a.n; ++m) if (luminance(a.q[m].through) > luminance(a.q[best].through)) best = m;
        Branch b = a.q[best];
        a.q[best] = a.q[a.n - 1u], --a.n;
        const float strength = luminance(b.through);
        a.seen = b.seen;
        if (j >= F_.faces) {
            count(kLeft, strength);
            if (F_.cut == 1u) a.light += b.through * luminance(S->skies[instant].horizon.rgb) * a.exposure; else if (F_.cut == 2u || F_.cut == 4u) a.light += b.through * a.restFrom(b.way);
            else if (F_.cut == 3u) {
                if (!asked) {
                    asked = true;
                    const Hit x = castMid(kSolid, b.from, b.way, 0.0, 1e30);
                    count(kRays, 1.0);
                    rest = a.lampsOn(b.from, b.way, x.t);
                    if (!x.any()) rest += skyFrom(S->skies[instant], b.way) * a.exposure;
                    else { [ForceUnroll] for (uint d = 0; d < DIFFS; ++d) b.c[d].p = 0.0; rest += endLight(surfaceOf(S, instant, x.body, x.prim, x.bary, -b.way), b, instant, n, salt, rng); }
                }
                a.light += b.through * rest;
            }
            continue;
        }
        const Hit x = castMid(kAll, b.from, b.way, 0.0, 1e30);
        count(kRays, 1.0);
        b.through *= x.any() ? exp(-absorbedIn(b.in, instant) * x.t) : float3(1.0);
        const float3 lamps = a.lampsOn(b.from, b.way, x.t);
        a.light += b.through * lamps;
        if (luminance(b.through * lamps) > 0.02) a.saw += pcg(b.seen + 77u), count(kLampsMet, luminance(b.through * lamps));
        const bool ends = !x.any() || any(lamps > 0.0);
        if (!x.any()) a.light += b.through * skyFrom(S->skies[instant], b.way) * a.exposure, count(kSky, strength);
        if (ends) {
            float3 at = b.from + b.way * 1e4;
            [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) { Towards t; if (meetsLamp(S->lamps[instant * S->nlamps + k], b.from, b.way, t) && t.reach < length(at - b.from)) at = b.from + b.way * min(t.reach, 1e4); }
            if (strength > e.weight) { e.weight = strength, e.at = at, e.body = ~0u, main = pcg(b.seen + 5u); [ForceUnroll] for (uint d = 0; d < DIFFS; ++d) e.c[d] = arrived(b.c[d], b.way, length(at - b.from), -b.way); }
            if (!x.any()) continue;
        }
        const Surface y = surfaceOf(S, instant, x.body, x.prim, x.bary, -b.way);
        a.light += b.through * y.emitted * a.exposure;
        [ForceUnroll] for (uint d = 0; d < DIFFS; ++d) b.c[d] = arrived(b.c[d], b.way, x.t, y.g);
        if (y.clear > 0.0) { a.met(y, x.prim, b.in, b.through, rng.two(), false, b.c); continue; }
        if (strength > e.weight) { e.weight = strength, e.at = y.at, e.body = y.body, main = pcg(b.seen + pcg(y.body + 9u)); [ForceUnroll] for (uint d = 0; d < DIFFS; ++d) e.c[d] = b.c[d]; }
        a.light += b.through * (endLight(y, b, instant, n, salt, rng) - y.emitted * a.exposure);
    }
    a.saw += main;
    return e;
}
// a: float4 a place out, added to; h: Form; n: paths where a ray ends; x: 1: also count; z: the first row
[shader("compute")]
[numthreads(8, 8, 1)]
void csForm(uint3 t : SV_DispatchThreadID) {
    const uint2 px = t.xy + uint2(0u, p.z);
    if (any(px >= uint2(S->width, S->height))) return;
    const uint instant = p.frame * S->moments + p.moment;
    const Camera c = S->cameras[instant];
    if (F_.one != nullptr && F_.places > 1u) {
        const float4 own = F_.one[pixelOf(px)];
        bool same = asuint(own.w) != 0u;
        [loop] for (uint k = 0; k < 8u && same; ++k) {
            const int2 q = int2(px) + int2[8](int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1), int2(1, 1), int2(-1, -1), int2(1, -1), int2(-1, 1))[k];
            if (all(q >= 0) && all(q < int2(S->width, S->height))) same = asuint(F_.one[pixelOf(uint2(q))].w) == asuint(own.w);
        }
        if (same) { [loop] for (uint k = 0; k < F_.places; ++k) ((float4*)p.a)[pixelOf(px) * F_.places + k] = float4(own.rgb, 1.0); return; }
        count(kAway_, 1.0);
    }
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
        const uint lobes = s.s.width > kSmooth ? F_.dull : 1u;
        // At the first face: a step of a place's own width, and one of the lens.
        Change first[DIFFS];
        const float part = F_.places == 1u ? 1.0 : F_.places == 4u ? 0.5 : 0.25;
        [ForceUnroll] for (uint d = 0; d < DIFFS; ++d) {
            const float3 aside = d == 0u ? c.across / float(S->width) * part : d == 1u ? c.down / float(S->height) * part : d == 2u ? -normalize(c.across) / (h.t / size) : -normalize(c.down) / (h.t / size), w = e.way / size;
            first[d].p = 0.0, first[d].d = (aside - w * dot(aside, w)) / size;
            if (d < 2u) first[d] = arrived(first[d], w, h.t, s.g);
        }
        float3 all_ = 0.0;
        uint saw = 0u;
        [loop] for (uint r = 0; r < lobes; ++r) {
            Chain a;
            a.n = 0u, a.splits = F_.splits, a.seen = a.saw = 0u, a.light = 0.0, a.exposure = c.exposure, a.instant = instant, a.body = s.body;
            a.met(s, h.prim, inNothing(), 1.0, evenly(alongZ(px) * F_.places * F_.dull + k * F_.dull + r, 0x33u), true, first);
            follow(a, p.n, pcg(pixelOf(px) * 16u + k), rng);
            all_ += a.light, saw += lobes > 1u ? 1u : a.saw;
        }
        *o += float4(all_ / float(lobes), 1.0);
        if (F_.one != nullptr && F_.places == 1u) F_.one[pixelOf(px)].w = asfloat(saw | 1u);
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
    if (p.b != nullptr) ((float4*)p.b)[i].rgb = (*o).rgb;
}
