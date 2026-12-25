// What is seen through a clear solid, by lens and shutter, from one record a pixel of the sharp view: where the bent way ends in the scene, what it brings, and how that place moves
// while the eye moves over the lens (Igehy's differentials through the faces). The eye's and the solid's motion in the shutter are the same thing: in the solid's own frame only the
// eye moves; the world that the way leaves to moves against it, and the end slides along the way to where the thing met stands.
#include "lean.slang"

struct Bent { float3 at; uint body; float3 through; uint front; float3 dx; uint glass; float3 dy; uint n; float3 way; float pad; float3 rest; float pad1; float3 whole; float pad2; };
struct Lens { uint4* lobes; Bent* bent; uint mode; uint pad; };  // mode: 0 as if painted on the solid; 1 the lens; 2 and the eye's, the solid's and the met thing's motion; 3 every sample's own way, traced
#define N_ (*(Lens*)p.b)

float3 homeTo(Pose m, float3 q) {  // the place in the body's own frame
    const float3 a = float3(m.r[0].x, m.r[1].x, m.r[2].x), b = float3(m.r[0].y, m.r[1].y, m.r[2].y), c = float3(m.r[0].z, m.r[1].z, m.r[2].z), d = q - float3(m.r[0].w, m.r[1].w, m.r[2].w), bc = cross(b, c);
    return float3(dot(d, bc), dot(d, cross(c, a)), dot(d, cross(a, b))) / dot(a, bc);
}
float3 straightOf(Pose m, float3 v) { return float3(dot(m.r[0].xyz, v), dot(m.r[1].xyz, v), dot(m.r[2].xyz, v)); }
// From where a body stands at `a` to where it stands at `b`: a place, or a way.
float3 carried(uint body, uint a, uint b, float3 q) { return placed(S->poses[b * S->nbodies + body], homeTo(S->poses[a * S->nbodies + body], q)); }
float3 carriedWay(uint body, uint a, uint b, float3 v) { const Pose m = S->poses[a * S->nbodies + body]; const float3 o = float3(m.r[0].w, m.r[1].w, m.r[2].w); return straightOf(S->poses[b * S->nbodies + body], homeTo(m, o + v)); }

struct End { float3 through, light, way; bool any; Surface y; uint prim; float2 bary; Change c[4]; };
// The stronger way at every face until it leaves to something that isn't clear.
End mainWay(float3 from, float3 way, Inside in, float3 through, uint slot, uint instant, uint moment, Change c[4], inout Rng rng) {
    End o;
    o.light = 0.0, o.any = false, o.through = through, o.way = way, o.c = c, o.prim = 0u, o.bary = 0.0;
    const float exposure = S->cameras[instant].exposure;
    [loop] for (uint j = 0; j < 32u; ++j) {
        Hit h;
        if (slot == kMid) h = castMid(kAll, from, o.way, 0.0, 1e30); else h = closest(S, slot, instant, moment, from, o.way, 0.0, 1e30, false, rng);
        o.through *= exp(-absorbedIn(in, instant) * min(h.t, 1e6));
        if (all(in.b == ~0u)) [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) { Towards t; if (meetsLamp(S->lamps[instant * S->nlamps + k], from, o.way, t) && t.reach <= h.t) o.light += o.through * t.light * exposure; }
        if (!h.any()) { o.light += o.through * skyFrom(S->skies[instant], o.way) * exposure; return o; }
        const Surface y = surfaceOf(S, instant, h.body, h.prim, h.bary, -o.way);
        [ForceUnroll] for (uint d = 0; d < 4u; ++d) o.c[d] = arrived(o.c[d], o.way, h.t, y.g);
        if (!(y.clear > 0.0)) { o.any = true, o.y = y, o.prim = h.prim, o.bary = h.bary; return o; }
        const Face f = faceOf(in, y, instant);
        if (f.none) { in = f.next, from = leaving(y, o.way); continue; }
        const Ways w = waysAt(y, f, y.n);
        const Bend bend = bendAt(instant, y.body, h.prim, y.within);
        const bool mirror = w.share >= 0.5;
        [ForceUnroll] for (uint d = 0; d < 4u; ++d) { const float3 dn = turnOf(bend, y.n, o.c[d].p); if (mirror) o.c[d] = mirroredOff(o.c[d], o.way, y.n, dn); else if (!f.thin) o.c[d] = bentThrough(o.c[d], o.way, w.on, y.n, dn, f.eta); }
        if (mirror) o.way = w.back, o.through *= w.share; else o.way = w.on, in = f.next, o.through *= y.base * (1.0 - w.share);
        from = leaving(y, o.way);
    }
    return o;
}
// The light that a place of the view shows, all round: what arrives times its colour. body: ~0 for whatever stands there.
bool shownAt(float2 q, uint body, out float3 l) {
    l = 0.0;
    if (any(q < 0.0) || any(q >= float2(S->width, S->height))) return false;
    const float2 g = q - 0.5, f = frac(g);
    float sum = 0.0;
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) {
        const int2 x = clamp(int2(floor(g)) + int2(int(k & 1u), int(k >> 1)), int2(0), int2(S->width, S->height) - 1);
        const LeanView w = L_.view[pixelOf(uint2(x))];
        if (w.body == ~0u || (body != ~0u && w.body != body)) continue;
        const float by = ((k & 1u) != 0u ? f.x : 1.0 - f.x) * ((k >> 1) != 0u ? f.y : 1.0 - f.y) + 1e-4;
        l += (float3(w.lamps) + float3(w.round)) * float3(w.colour) * by, sum += by;
    }
    l /= max(sum, 1e-4);
    return sum > 0.2;
}
float3 stoodFor(Surface y) { float3* f = L_.fills + 4u * y.body; return max(f[0] + (f[1] * y.n.x + f[2] * y.n.y + f[3] * y.n.z) * (2.0 / 3.0), 0.0) * (y.s.matte + y.s.mirrored); }
uint frontOf(uint instant, uint body, uint prim, float2 bary) { const Face2 s = face2(instant, body, prim, bary, float3(0.0)); return pcg(pcg(body * 2u + s.facet)); }
// The light of what a traced way ends on: the view's, where that shows it.
float3 endOf(End x, uint mid) {
    if (!x.any) return x.light;
    const Camera c0 = S->cameras[mid];
    const Surface y = surfaceOf(S, mid, x.y.body, x.prim, x.bary, -x.way);
    float3 l;
    if (!shownAt(pixelAndDepth(c0, y.at).xy, y.body, l)) l = stoodFor(y);
    return x.light + x.through * (y.emitted * c0.exposure + l);
}

// The record. After csChain -DFRONT=0: the light by all the bent ways of a pixel's middle.
[shader("compute")]
[numthreads(8, 8, 1)]
void csBent(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint at = pixelOf(t.xy), instant = p.frame * S->moments + p.moment;
    Bent o = {};
    o.glass = ~0u, o.body = ~0u;
    if ((L_.shows[at] & 1u) != 0u) {
        const Camera c = S->cameras[instant];
        const Vis h = L_.vis[at * 5u];
        const Eye e = eyeOf(c, float2(t.xy) + 0.5, float2(0.0));
        const float size = length(e.way);
        const float3 w = e.way / size;
        const Surface s = surfaceOf(S, instant, h.body, h.prim, h.bary, -w);
        const Face f = faceOf(inNothing(), s, instant);
        const Ways v = waysAt(s, f, s.n);
        const Bend bend = bendAt(instant, s.body, h.prim, s.within);
        const float far = length(s.at - e.from);
        Change first[4];
        [ForceUnroll] for (uint d = 0; d < 4u; ++d) {
            const float3 aside = d == 0u ? c.across / float(S->width) : d == 1u ? c.down / float(S->height) : d == 2u ? -normalize(c.across) * size / far : -normalize(c.down) * size / far;
            first[d].p = 0.0, first[d].d = (aside - w * dot(aside, w)) / size;
            if (d < 2u) first[d] = arrived(first[d], w, far, s.g);
            if (!f.thin) first[d] = bentThrough(first[d], w, v.on, s.n, turnOf(bend, s.n, first[d].p), f.eta);
        }
        Rng rng = rngOf(t.xy, 0u, 0u);
        const End x = mainWay(leaving(s, v.on), v.on, f.next, s.base * (1.0 - v.share), kMid, instant, 0u, first, rng);
        o.glass = h.body, o.front = frontOf(instant, h.body, h.prim, h.bary);
        o.whole = float3(((float*)L_.light)[at * 15u], ((float*)L_.light)[at * 15u + 1u], ((float*)L_.light)[at * 15u + 2u]);
        o.rest = o.whole - endOf(x, instant);
        float3 l;
        if (x.any && x.y.s.gloss <= 0.5 && shownAt(pixelAndDepth(c, x.y.at).xy, x.y.body, l)) o.body = x.y.body, o.at = x.y.at, o.through = x.through, o.dx = x.c[2].p, o.dy = x.c[3].p, o.way = x.way, o.n = toOctahedral(x.y.g), o.rest = o.whole - x.through * l;
    }
    N_.bent[at] = o;
}
// a: float4, four places a pixel, added to: light through lens and shutter. n paths a pixel.
[shader("compute")]
[numthreads(8, 8, 1)]
void csBlur(uint3 t : SV_DispatchThreadID) {
    const uint2 px = t.xy + uint2(0u, p.z);
    if (any(px >= uint2(S->width, S->height))) return;
    const uint mid = p.frame * S->moments + p.moment;
    const Camera c0 = S->cameras[mid];
    const Change none[4] = {};
    [loop] for (uint k = 0; k < p.n; ++k) {
        Rng rng = rngOf(px, p.seed + k, p.frame ^ 0x3au);
        const uint moment = min(uint(rng.one() * float(S->moments)), S->moments - 1u), instant = p.frame * S->moments + moment;
        const Camera c = S->cameras[instant];
        const float2 within = rng.two();
        const Eye e = eyeOf(c, float2(px) + within, rng.two());
        const float size = length(e.way);
        const float3 w = e.way / size;
        const Hit h = closest(S, p.slot, instant, moment, e.from, w, c.near * size, 1e30, true, rng);
        if (!h.any()) continue;
        const Surface at = surfaceOf(S, instant, h.body, h.prim, h.bary, -w);
        if (!(at.clear > 0.0)) continue;
        const Face f = faceOf(inNothing(), at, instant);
        const Ways v = waysAt(at, f, at.n);
        // What the first face mirrors is the mirrored rays' work: here by a ray of its own.
        float3 light = endOf(mainWay(leaving(at, v.back), v.back, inNothing(), float3(v.share), p.slot, instant, moment, none, rng), mid), l;
        // The record of the place of the solid that this is.
        const float3 x0 = surfaceOf(S, mid, h.body, h.prim, h.bary, -w).at;
        const uint front = frontOf(mid, h.body, h.prim, h.bary);
        const float2 q = pixelAndDepth(c0, x0).xy;
        uint found_ = ~0u;
        float least = 1e9;
        [loop] for (uint j = 0; j < 9u; ++j) {
            const int2 x = int2(floor(q)) + int2(int(j % 3u), int(j / 3u)) - 1;
            if (any(x < 0) || any(x >= int2(S->width, S->height))) continue;
            const uint i = pixelOf(uint2(x));
            if (N_.bent[i].glass != h.body) continue;
            const float2 d = float2(x) + 0.5 - q;
            const float far = dot(d, d) + (N_.bent[i].front == front ? 0.0 : 100.0);
            if (far < least) least = far, found_ = i;
        }
        if (N_.mode == 3u || found_ == ~0u) {
            light += endOf(mainWay(leaving(at, v.on), v.on, f.next, at.base * (1.0 - v.share), p.slot, instant, moment, none, rng), mid);
            if (found_ != ~0u) light += N_.bent[found_].rest;
        } else {
            const Bent b = N_.bent[found_];
            if (N_.mode == 0u || b.body == ~0u) light += b.whole;
            else {
                const bool moves = N_.mode >= 2u;
                const float3 eye = moves ? carried(h.body, instant, mid, e.from) : e.from;
                float3 d = eye - (moves ? c0.origin : c.origin);
                const float3 to = x0 - c0.origin;
                d -= to * (dot(d, c0.ahead) / dot(to, c0.ahead));    // along the way to the place nothing changes
                float3 y = b.at + b.dx * dot(d, normalize(c0.across)) + b.dy * dot(d, normalize(c0.down));
                if (moves) {
                    y = carried(b.body, instant, mid, carried(h.body, mid, instant, y));
                    const float3 way = carriedWay(b.body, instant, mid, carriedWay(h.body, mid, instant, b.way)), n = octahedral(b.n);
                    const float down = dot(n, way);
                    if (abs(down) > 0.05 * length(way)) y -= way * (dot(n, y - b.at) / down);
                }
                const float2 to_ = pixelAndDepth(c0, y).xy;
                if (!shownAt(to_, b.body, l) && !shownAt(to_, ~0u, l)) l = 0.0;
                light += b.rest + b.through * l;
            }
        }
        const uint2 part = min(uint2(within * 2.0), 1u);
        if (all(light < 1e6)) ((float4*)p.a)[pixelOf(px) * 4u + part.y * 2u + part.x] += float4(light, 1.0);
    }
}
